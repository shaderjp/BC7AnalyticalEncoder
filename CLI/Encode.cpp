#include "../Source/Lab.h"

// Keep compression and resource management identical to the benchmark.
namespace
{
struct Job
{
    std::string key;
    Method encoder;
    Method d11Setting = Full;
};
const Job jobs[] = {{"bc7f", Fast},
                    {"partial", Partial},
                    {"quick", Quick},
                    {"default", Default},
                    {"full", Full},
                    {"baseline", Before},
                    {"d3d11", Official},
                    {"d3d11-quick", Official, Quick},
                    {"d3d11-default", Official, Default}};
void usage()
{
    std::cout << R"(BC7EncodeCLI   /   Shader.jp
Usage: BC7EncodeCLI [--input] image.png [-o output.dds] [--encoder bc7f] [--verify] [--overwrite]
       BC7EncodeCLI image.png -e all -o directory
Input: WIC (PNG, JPEG, TIFF, BMP ...). Output: BC7_UNORM DDS, one mip.
D3D12: bc7f (default), partial, quick, default, full, baseline
D3D11: d3d11 (full), d3d11-quick, d3d11-default
Without -o, writes <stem>.<encoder>.dds next to the input. No GUI.
)";
}
void verifyFile(const fs::path &path, const Image &i, const Result &r)
{
    DirectX::ScratchImage dds;
    check(DirectX::LoadFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, dds));
    const auto *data = dds.GetImage(0, 0, 0);
    if (!data || data->format != DXGI_FORMAT_BC7_UNORM || data->width != i.w || data->height != i.h ||
        dds.GetImageCount() != 1)
        throw std::runtime_error("DDS metadata mismatch");
    for (U y = 0; y < (i.h + 3) / 4; y++)
    {
        if (memcmp(data->pixels + data->rowPitch * y, r.bc.data() + size_t(i.stride) * 4 * y,
                   ((i.w + 3) / 4) * 16))
            throw std::runtime_error("DDS payload mismatch");
    }
    auto decoded = decode(i, r.bc);
    if (!r.rgba.empty() && decoded != r.rgba)
        throw std::runtime_error("Hardware decode mismatch");
}
int execute(int argc, wchar_t **argv)
{
    std::string key = "bc7f";
    fs::path input, output;
    bool force = false, test = false;
    if (argc == 1)
    {
        usage();
        return 2;
    }
    for (int j = 1; j < argc; j++)
    {
        std::wstring k = argv[j];
        auto next = [&]() {
            if (++j == argc)
                throw std::invalid_argument("Missing option value");
            return fs::path(argv[j]);
        };
        if (k == L"--help" || k == L"-h" || k == L"--list")
        {
            usage();
            return 0;
        }
        if (k == L"-o" || k == L"--output")
            output = next();
        else if (k == L"--encoder" || k == L"-e")
            key = next().string();
        else if (k == L"--overwrite")
            force = true;
        else if (k == L"--verify")
            test = true;
        else if ((k == L"-i" || k == L"--input") && input.empty())
            input = next();
        else if (input.empty() && !k.empty() && k.front() != L'-')
            input = k;
        else
            throw std::invalid_argument("Unexpected argument");
    }
    if (!fs::is_regular_file(input))
        throw std::invalid_argument("Choose an existing input file");
    if (key == "all" && !output.empty() &&
        (_wcsicmp(output.extension().c_str(), L".dds") == 0 || (fs::exists(output) && !fs::is_directory(output))))
        throw std::invalid_argument("Use an output directory for all");
    std::vector<std::pair<Job, fs::path>> selected;
    for (const auto &job : jobs)
    {
        if (key != "all" && job.key != key)
            continue;
        auto path = output;
        if (key == "all" || path.empty() || fs::is_directory(path))
        {
            path = output.empty() ? input.parent_path() : output;
            path /= input.stem().wstring() + L"." + fs::path(job.key).wstring() + L".dds";
        }
        if (_wcsicmp(path.extension().c_str(), L".dds"))
            throw std::invalid_argument("Output must end in .dds");
        if (fs::exists(path) && (!force || !fs::is_regular_file(path) || fs::equivalent(path, input)))
        {
            std::wcerr << L"Refusing to replace " << path.wstring() << L"\n";
            throw std::invalid_argument("Use --overwrite for existing DDS files");
        }
        selected.emplace_back(job, path);
    }
    if (selected.empty())
        throw std::invalid_argument("Unknown encoder");
    wchar_t exe[32768];
    GetModuleFileNameW(nullptr, exe, 32768);
    bin = fs::path(exe).parent_path();
    auto image = makeImage("input", 0, input);
    Gpu gpu;
    std::cout << gpu.adapter << " | " << image.w << " x " << image.h << " | BC7_UNORM\n";
    gpu.prepare(image);
    for (auto &[job, path] : selected)
    {
        auto r = job.encoder == Official ? gpu.d11(job.d11Setting) : gpu.run(job.encoder, test, !test);
        gpu.validate();
        if (path.has_parent_path())
            fs::create_directories(path.parent_path());
        auto tmp = path;
        tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        if (fs::exists(tmp))
            throw std::runtime_error("Temporary path already exists");
        try
        {
            saveDds(tmp, image, r.bc);
            if (test)
                verifyFile(tmp, image, r);
            if (!MoveFileExW(tmp.c_str(), path.c_str(), force ? MOVEFILE_REPLACE_EXISTING : 0))
                throw std::system_error(GetLastError(), std::system_category(), "DDS rename");
        }
        catch (...)
        {
            std::error_code ec;
            fs::remove(tmp, ec);
            throw;
        }
        std::cout << job.key << " | " << (job.encoder == Official ? r.wall : r.gpu)
                  << (job.encoder == Official ? " ms API" : " ms GPU") << (test ? " | verified" : "") << " | ";
        auto utf = path.u8string();
        std::cout << reinterpret_cast<const char *>(utf.c_str()) << "\n";
    }
    return 0;
}
} // namespace
int wmain(int argc, wchar_t **argv)
{
    try
    {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        int rc = execute(argc, argv);
        CoUninitialize();
        return rc;
    }
    catch (const std::invalid_argument &e)
    {
        std::cerr << e.what() << "\n";
        usage();
        return 2;
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
