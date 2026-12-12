#include "Lab.h"
namespace
{
struct Options
{
    bool bench = false, verify = false, capture = false, transfer = false, exportFiles = false, compare = false;
    int iterations = 100;
    U size = 0;
    fs::path input, dir;
    std::string suite = "photo", encoder;
};
Options args(int argc, wchar_t **argv)
{
    Options o;
    o.dir = root / "Results/local";
    for (int j = 1; j < argc; j++)
    {
        std::wstring k = argv[j];
        auto value = [&]() {
            if (++j >= argc)
                throw std::runtime_error("Missing argument");
            return fs::path(argv[j]);
        };
        if (k == L"--benchmark")
            o.bench = true;
        else if (k == L"--capture-docs")
            o.capture = true;
        else if (k == L"--verify")
            o.verify = true;
        else if (k == L"--compare")
            o.compare = true;
        else if (k == L"--transfer")
            o.transfer = true;
        else if (k == L"--export")
            o.exportFiles = true;
        else if (k == L"--size")
            o.size = U(std::stoul(value().string()));
        else if (k == L"--suite")
            o.suite = value().string();
        else if (k == L"--input")
            o.input = value();
        else if (k == L"--output")
            o.dir = value();
        else if (k == L"--encoder")
            o.encoder = value().string();
        else if (k == L"--iterations")
            o.iterations = std::stoi(value().string());
        else
            throw std::runtime_error("Unknown option");
    }
    if (o.iterations <= 0 || o.iterations > 10000 || o.size > 16384)
        throw std::runtime_error("Invalid iterations or size");
    return o;
}
void require(bool ok, std::string message)
{
    if (!ok)
        throw std::runtime_error(message);
}
void verify(Gpu &g)
{
    for (auto suite : {"stress", "synth", "wood", "alpha", "normal", "orm", "photo"})
    {
        auto i = makeImage(suite, 128);
        g.prepare(i);
        auto cpu = reference(i, nullptr), cpuPart = reference(i, nullptr, Full, true);
        cpu.rgba = decode(i, cpu.bc);
        cpuPart.rgba = decode(i, cpuPart.bc);
        Result fast;
        for (auto m : {Fast, Partial, Before, Quick, Default, Full})
        {
            auto r = g.run(m);
            require(r.rgba == decode(i, r.bc), "GPU != DirectXTex decoder");
            if (m == Fast)
                fast = r;
            if (m == Before)
                require(fast.bc == r.bc, "Optimization changed output");
            if (m == Before)
                continue;
            auto ref = m == Fast ? cpu : m == Partial ? cpuPart : g.d11(m);
            if (ref.rgba.empty())
                ref.rgba = decode(i, ref.bc);
            U same = 0, sameBits = 0;
            for (U j = 0; j < i.count(); j++)
            {
                Block a(&r.bc[j * 16]), b(&ref.bc[j * 16]);
                same += a.mode == b.mode;
                sameBits += memcmp(&r.bc[j * 16], &ref.bc[j * 16], 16) == 0;
                for (U k = 0; k < 16; k++)
                    require(
                        a.pixel(k) ==
                            r.rgba[(j / (i.stride / 4) * 4 + k / 4) * i.stride + (j % (i.stride / 4)) * 4 + k % 4],
                        "Inspector mismatch");
            }
            auto x = metrics(i, r, false), y = metrics(i, ref, false);
            std::cout << std::format("{} {} mode {}/{} bytes {} PSNR {:.3f} ref {:.3f}\n", suite, names[m], same,
                                     i.count(), sameBits, x.psnr, y.psnr);
            require(x.psnr > 12, "Unexpected quality");
            if (m == Partial)
                require(x.psnr + .001 >= metrics(i, fast, false).psnr || std::string(suite) == "alpha" ||
                            std::string(suite) == "stress",
                        "Partial RGB regression");
        }
        auto forced = g.run(Fast, true, false, true);
        require(forced.rgba == decode(i, forced.bc), "Forced-mode decoder mismatch");
        for (U j = 0; j < i.count(); j++)
        {
            Block b(&forced.bc[16 * j]);
            U m = (j / 64) % 8;
            require(b.mode == m && b.part == (m == 0 ? j % 16 : (b.sets > 1 ? j % 64 : 0)), "Partition mismatch");
            if (m == 4 || m == 5)
                require(b.rot == j % 4 && b.sel == (m == 4 ? (j / 4) % 2 : 0), "Dual plane mismatch");
            for (U k = 0; k < 16; k++)
            {
                U t = (j / (i.stride / 4) * 4 + k / 4) * i.stride + (j % (i.stride / 4)) * 4 + k % 4;
                require(b.pixel(k) == forced.rgba[t], "Forced bit layout mismatch");
            }
        }
        g.validate();
    }
    for (auto [w, h] : {std::pair{1u, 1u}, {3u, 7u}, {65u, 9u}, {1025u, 1023u}})
    {
        Image i(w, h);
        std::fill(i.data.begin(), i.data.end(), 0xff996633);
        g.prepare(i);
        for (auto m : {Fast, Partial, Quick, Default, Full})
        {
            auto r = g.run(m);
            require(r.rgba == decode(i, r.bc) && metrics(i, r, false).peak <= 4, "Edge mismatch");
        }
    }
    g.validate();
    std::cout << "All validation cases passed.\n";
}
struct Summary
{
    double median, mean, p95, minimum;
};
Summary summarize(std::vector<double> t)
{
    std::sort(t.begin(), t.end());
    auto n = t.size();
    return {(t[(n - 1) / 2] + t[n / 2]) * .5, std::accumulate(t.begin(), t.end(), 0.) / n,
            t[(95 * n + 99) / 100 - 1], t.front()};
}

void benchmark(Gpu &g, const Options &o)
{
    std::vector<Method> list = {Fast, Partial, Quick, Default, Full, Before};
    if (o.transfer)
        list = {Fast, Full, Official};
    if (!o.encoder.empty())
    {
        list.clear();
        for (auto m : {Fast, Partial, Quick, Default, Full, Before, Official, CPU})
            if (names[m] == o.encoder)
                list.push_back(m);
        require(!list.empty(), "Unknown encoder");
    }
    std::vector<std::string> suites = {o.input.empty() ? o.suite : "input"};
    if (o.suite == "all" && o.input.empty())
        suites = {"photo", "wood", "normal", "orm", "alpha", "synth"};
    std::vector<U> sizes = {o.size ? o.size : o.input.empty() ? 1024u : 0u};
    if (!o.size && o.suite == "all" && o.input.empty())
        sizes = {512, 1024, 2048, 4096};
    std::string base = o.transfer ? "transfer" : "gpu";
    std::ofstream csv(o.dir / (base + ".csv")), raw(o.dir / (base + "-raw.csv")), json(o.dir / (base + ".json"));
    require(csv.good() && raw.good() && json.good(), "Output directory");
    csv << "suite,width,height,method,timer,median_ms,mean_ms,p95_ms,min_ms,MPix_s,GTex_s,speedup_full,RGB_dB,A_"
           "dB,SSIM,max_error,normal_deg,m0,m1,m2,m3,m4,m5,m6,m7\n";
    raw << "suite,width,height,method,iteration,ms\n";
    json << "{\"gpu\":\"" << g.adapter << "\",\"msvc\":" << _MSC_FULL_VER
         << ",\"agility\":\"1.620.1\",\"dxc\":\"1.9.2609.5\",\"warmup\":10,\"iterations\":" << o.iterations
         << ",\"rows\":[";
    bool first = true;
    for (auto &suite : suites)
        for (auto size : sizes)
        {
            auto i = makeImage(suite, size, o.input);
            g.prepare(i);
            std::array<std::vector<double>, 8> times;
            for (int j = -10; j < o.iterations; j++)
            {
                for (auto m : list)
                {
                    auto r = m == Official ? g.d11()
                             : m == CPU    ? reference(i, nullptr)
                                           : g.run(m, false, o.transfer);
                    double t = o.transfer || m == Official || m == CPU ? r.wall : r.gpu;
                    if (j >= 0)
                    {
                        times[m].push_back(t);
                        raw << std::format("{},{},{},{},{},{:.8f}\n", suite, i.w, i.h, names[m], j, t);
                    }
                }
                std::reverse(list.begin(), list.end());
            }
            for (auto m : list)
            {
                auto r = m == Official ? g.d11() : m == CPU ? reference(i, nullptr) : g.run(m);
                if (r.rgba.empty())
                    r.rgba = decode(i, r.bc);
                auto x = metrics(i, r, suite == "normal");
                auto t = summarize(times[m]);
                double rate = double(i.w) * i.h / t.median / 1000;
                auto timer = o.transfer || m == Official || m == CPU ? "wall" : "gpu";
                auto ratio = times[Full].empty() ? std::string("")
                                                 : std::format("{:.5f}", summarize(times[Full]).median / t.median);
                auto row = std::format(
                    "{},{},{},{},{},{:.7f},{:.7f},{:.7f},{:.7f},{:.4f},{:.6f},{},{:.4f},{:.4f},{:.7f},{},{:.6f}",
                    suite, i.w, i.h, names[m], timer, t.median, t.mean, t.p95, t.minimum, rate, rate / 1000, ratio,
                    x.psnr, x.alpha, x.ssim, x.peak, x.angle);
                csv << row;
                for (auto v : x.modes)
                    csv << "," << v;
                csv << std::endl;
                std::cout << row << std::endl;
                if (!first)
                    json << ",";
                first = false;
                json << std::format(
                    "{{\"suite\":\"{}\",\"width\":{},\"height\":{},\"method\":\"{}\",\"timer\":\"{}\",\"median_"
                    "ms\":{:.7f},\"mean_ms\":{:.7f},\"p95_ms\":{:.7f},\"min_ms\":{:.7f},\"RGB_dB\":{},\"A_dB\":{},"
                    "\"SSIM\":{:.7f},\"peak\":{},\"angle\":{:.6f},\"modes\":[",
                    suite, i.w, i.h, names[m], timer, t.median, t.mean, t.p95, t.minimum,
                    std::isfinite(x.psnr) ? std::to_string(x.psnr) : "null",
                    std::isfinite(x.alpha) ? std::to_string(x.alpha) : "null", x.ssim, x.peak, x.angle);
                for (int j = 0; j < 8; j++)
                    json << (j ? "," : "") << x.modes[j];
                json << "]}";
                if (o.exportFiles)
                {
                    auto key = suite + "-" + std::to_string(i.w) + "-" + names[m];
                    saveDds(o.dir / (key + ".dds"), i, r.bc);
                    savePng(o.dir / (key + ".png"), i.w, i.h, i.stride, r.rgba.data());
                }
            }
            raw.flush();
            g.validate();
        }
    json << "]}\n";
}
} // namespace
int wmain(int argc, wchar_t **argv)
{
    try
    {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        wchar_t path[32768];
        GetModuleFileNameW(nullptr, path, 32768);
        bin = fs::path(path).parent_path();
        root = bin.parent_path().parent_path();
        auto o = args(argc, argv);
        fs::create_directories(o.dir);
        Gpu g;
        std::cout << g.adapter << std::endl;
        if (o.verify)
        {
            std::cout << std::unitbuf;
            verify(g);
        }
        if (o.bench)
            benchmark(g, o);
        if (o.capture || o.compare || (!o.verify && !o.bench))
        {
            auto i = makeImage(o.suite, o.size ? o.size : o.input.empty() ? 1024 : 0, o.input);
            g.prepare(i);
            viewer(g, i, o.capture, o.dir);
        }
        g.validate();
    }
    catch (std::exception &e)
    {
        std::cerr << e.what() << std::endl;
        return 1;
    }
    return 0;
}
