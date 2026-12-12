#include "Lab.h"
#include <map>
extern "C"
{
    __declspec(dllexport) extern const UINT D3D12SDKVersion = 620;
    __declspec(dllexport) extern const char *D3D12SDKPath = ".\\D3D12\\";
}
namespace
{
using Res = ComPtr<ID3D12Resource>;
using State = D3D12_RESOURCE_STATES;
constexpr State SR = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                CS = D3D12_RESOURCE_STATE_COPY_SOURCE, CD = D3D12_RESOURCE_STATE_COPY_DEST;
struct Resource
{
    Res res;
    State state{};
};
} // namespace
struct Gpu::Impl
{
    ComPtr<ID3D12Device> d;
    ComPtr<ID3D11Device> old;
    ComPtr<ID3D12CommandQueue> q;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12RootSignature> sig;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12InfoQueue> info;
    std::map<std::string, ComPtr<ID3D12PipelineState>> pipes;
    UINT64 tick = 0, hz = 0;
    UINT step = 0;
    Resource tex, upload, tmp[2], out, stats, bc, decoded, readback, times;
    const Image *img = nullptr;
    Resource make(UINT64 bytes, State st, D3D12_HEAP_TYPE type = D3D12_HEAP_TYPE_DEFAULT,
                  DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN, UINT height = 1)
    {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = type;
        D3D12_RESOURCE_DESC rd{};
        bool buffer = fmt == DXGI_FORMAT_UNKNOWN;
        rd.Dimension = buffer ? D3D12_RESOURCE_DIMENSION_BUFFER : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = bytes;
        rd.Height = height;
        rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.SampleDesc.Count = 1;
        rd.Format = fmt;
        rd.Layout = buffer ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN;
        if (st == UA)
            rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        if (buffer && type == D3D12_HEAP_TYPE_DEFAULT)
            st = D3D12_RESOURCE_STATE_COMMON;
        Resource r;
        r.state = st;
        check(d->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, st, nullptr, IID_PPV_ARGS(&r.res)));
        return r;
    }
    void transition(Resource &r, State to)
    {
        if (r.state == to)
            return;
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r.res.Get(), 0, r.state, to};
        cmd->ResourceBarrier(1, &b);
        r.state = to;
    }
    void begin()
    {
        check(alloc->Reset());
        check(cmd->Reset(alloc.Get(), nullptr));
        cmd->SetComputeRootSignature(sig.Get());
        ID3D12DescriptorHeap *h = heap.Get();
        cmd->SetDescriptorHeaps(1, &h);
        cmd->SetComputeRootDescriptorTable(1, heap->GetGPUDescriptorHandleForHeapStart());
    }
    void finish()
    {
        auto hr = cmd->Close();
        if (FAILED(hr) && info)
        {
            for (UINT64 i = 0; i < info->GetNumStoredMessages(); i++)
            {
                SIZE_T n = 0;
                info->GetMessage(i, nullptr, &n);
                Bytes b(n);
                auto p = (D3D12_MESSAGE *)b.data();
                info->GetMessage(i, p, &n);
                std::cerr << p->pDescription << "\n";
            }
        }
        check(hr);
        ID3D12CommandList *lists[] = {cmd.Get()};
        q->ExecuteCommandLists(1, lists);
        check(q->Signal(fence.Get(), ++tick));
        check(fence->SetEventOnCompletion(tick, nullptr));
        check(d->GetDeviceRemovedReason());
    }
    void copyTex(Resource &dst, Resource &src, U pitch)
    {
        transition(dst, CD);
        auto rd = dst.res->GetDesc();
        D3D12_TEXTURE_COPY_LOCATION a{}, b{};
        a.pResource = dst.res.Get();
        a.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        b.pResource = src.res.Get();
        b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        b.PlacedFootprint.Footprint = {rd.Format, U(rd.Width), rd.Height, 1, pitch};
        cmd->CopyTextureRegion(&a, 0, 0, 0, &b, nullptr);
        transition(dst, SR);
    }
    void uploadImage()
    {
        void *p;
        D3D12_RANGE empty{};
        check(upload.res->Map(0, &empty, &p));
        memcpy(p, img->data.data(), img->data.size() * 4);
        upload.res->Unmap(0, nullptr);
        copyTex(tex, upload, img->stride * 4);
    }
    void pipeline(const char *key)
    {
        cmd->SetPipelineState(pipes.at(key).Get());
    }
    void output(Resource &r)
    {
        transition(r, UA);
        cmd->SetComputeRootUnorderedAccessView(3, r.res->GetGPUVirtualAddress());
    }
    void encode(Method m, bool collect, bool force)
    {
        U count = img->count(), cols = img->stride / 4;
        cmd->SetComputeRootUnorderedAccessView(4, stats.res->GetGPUVirtualAddress());
        if (m == Fast || m == Partial || m == Before)
        {
            pipeline(m != Fast ? "Baseline" : "Analytical");
            U args[] = {cols, img->height / 4, m == Partial, force, collect};
            cmd->SetComputeRoot32BitConstants(0, 5, args, 0);
            output(out);
            cmd->Dispatch((cols + 7) / 8, (img->height / 4 + 7) / 8, 1);
            return;
        }
        // The original uses 64-block batches. Each dispatch here stays below D3D12's group limit.
        for (U start = 0; start < count; start += 65532)
        {
            U n = std::min(count - start, 65532u);
            int cur = 0;
            auto pass = [&](const char *shader, U mode, U groups, bool final) {
                pipeline(shader);
                U args[] = {img->stride, cols, 98, mode, start, count, std::bit_cast<U>(1.f)};
                cmd->SetComputeRoot32BitConstants(0, 7, args, 0);
                transition(tmp[cur], SR);
                cmd->SetComputeRootShaderResourceView(2, tmp[cur].res->GetGPUVirtualAddress());
                cur ^= 1;
                output(final ? out : tmp[cur]);
                cmd->Dispatch(groups, 1, 1);
            };
            pass("TryMode456CS", 0, n / 4, false);
            if (m != Quick)
                for (U mode : {1u, 3u, 7u})
                    pass("TryMode137CS", mode, n, false);
            if (m == Full)
                for (U mode : {0u, 2u})
                    pass("TryMode02CS", mode, n, false);
            pass("EncodeBlockCS", 0, n / 4, true);
        }
    }
    void prepare(const Image &i)
    {
        img = &i;
        auto n = i.data.size();
        upload = make(n * 4, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
        tex = make(i.stride, CD, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_R8G8B8A8_UNORM, i.height);
        bc = make(i.stride, CD, D3D12_HEAP_TYPE_DEFAULT, DXGI_FORMAT_BC7_UNORM, i.height);
        auto slot = heap->GetCPUDescriptorHandleForHeapStart();
        d->CreateShaderResourceView(tex.res.Get(), nullptr, slot);
        slot.ptr += step;
        d->CreateShaderResourceView(bc.res.Get(), nullptr, slot);
        for (auto &t : tmp)
            t = make(n, UA);
        out = make(n, UA);
        stats = make(n / 4, UA);
        decoded = make(n * 4, UA);
        readback = make(n * 6, CD, D3D12_HEAP_TYPE_READBACK);
        begin();
        uploadImage();
        finish();
    }
    Result run(Method m, bool read, bool transfer, bool forced)
    {
        Result r;
        auto n = img->data.size();
        auto start = Clock::now();
        begin();
        if (transfer)
            uploadImage();
        transition(out, UA);
        transition(stats, UA);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
        encode(m, read && !transfer, forced);
        // Order UAV writes before taking the end timestamp, excluding texture copies.
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        cmd->ResourceBarrier(1, &barrier);
        cmd->EndQuery(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        cmd->ResolveQueryData(queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, times.res.Get(), 0);
        if (read || transfer)
        {
            transition(out, CS);
            cmd->CopyBufferRegion(readback.res.Get(), 0, out.res.Get(), 0, n);
            if (!transfer)
            {
                copyTex(bc, out, img->stride * 4);
                auto slot = heap->GetGPUDescriptorHandleForHeapStart();
                slot.ptr += step;
                cmd->SetComputeRootDescriptorTable(1, slot);
                pipeline("Decode");
                output(decoded);
                U args[] = {img->stride, img->height};
                cmd->SetComputeRoot32BitConstants(0, 2, args, 0);
                cmd->Dispatch(img->stride / 8, (img->height + 7) / 8, 1);
                transition(decoded, CS);
                cmd->CopyBufferRegion(readback.res.Get(), n, decoded.res.Get(), 0, n * 4);
                if (m == Fast || m == Partial || m == Before)
                {
                    transition(stats, CS);
                    cmd->CopyBufferRegion(readback.res.Get(), n * 5, stats.res.Get(), 0, n / 4);
                    r.estimates.resize(n / 16);
                }
            }
        }
        finish();
        if (read || transfer)
        {
            void *p;
            check(readback.res->Map(0, nullptr, &p));
            auto b = (uint8_t *)p;
            r.bc.assign(b, b + n);
            if (!transfer)
            {
                r.rgba.resize(n);
                memcpy(r.rgba.data(), b + n, n * 4);
                if (!r.estimates.empty())
                    memcpy(r.estimates.data(), b + n * 5, n / 4);
            }
            readback.res->Unmap(0, nullptr);
        }
        r.wall = ms(start);
        void *p;
        check(times.res->Map(0, nullptr, &p));
        auto t = (UINT64 *)p;
        r.gpu = double(t[1] - t[0]) * 1000 / double(hz);
        times.res->Unmap(0, nullptr);
        return r;
    }
};

Gpu::Gpu() : impl(std::make_unique<Impl>())
{
    auto &g = *impl;
#if defined(_DEBUG) || defined(TRACE_GPU)
    ComPtr<ID3D12Debug> dbg;
    check(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg)));
    dbg->EnableDebugLayer();
#endif
    ComPtr<IDXGIFactory6> f;
    check(CreateDXGIFactory2(0, IID_PPV_ARGS(&f)));
    ComPtr<IDXGIAdapter1> a;
    check(f->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a)));
    DXGI_ADAPTER_DESC1 desc{};
    check(a->GetDesc1(&desc));
    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
        throw std::runtime_error("Hardware GPU required");
    LARGE_INTEGER driver{};
    a->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver);
    adapter = std::format("{} {}.{}.{}.{}", fs::path(desc.Description).string(), HIWORD(driver.HighPart),
                          LOWORD(driver.HighPart), HIWORD(driver.LowPart), LOWORD(driver.LowPart));
    auto &d = g.d;
    check(D3D12CreateDevice(a.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&d)));
#if defined(_DEBUG) || defined(TRACE_GPU)
    check(d.As(&g.info));
#endif
    check(D3D11CreateDevice(a.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &g.old,
                            nullptr, nullptr));
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    check(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&g.q)));
    check(g.q->GetTimestampFrequency(&g.hz));
    check(d->CreateCommandAllocator(qd.Type, IID_PPV_ARGS(&g.alloc)));
    check(d->CreateCommandList(0, qd.Type, g.alloc.Get(), nullptr, IID_PPV_ARGS(&g.cmd)));
    check(g.cmd->Close());
    check(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)));
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2,
                                     D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    check(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&g.heap)));
    g.step = d->GetDescriptorHandleIncrementSize(hd.Type);
    D3D12_QUERY_HEAP_DESC qh = {D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2};
    check(d->CreateQueryHeap(&qh, IID_PPV_ARGS(&g.queries)));
    g.times = g.make(16, CD, D3D12_HEAP_TYPE_READBACK);
    D3D12_DESCRIPTOR_RANGE range = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[5]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, 8};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {1, &range};
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[2].Descriptor = {1, 0};
    params[3].ParameterType = params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[4].Descriptor = {1, 0};
    D3D12_ROOT_SIGNATURE_DESC rs = {5, params};
    ComPtr<ID3DBlob> blob;
    check(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr));
    check(d->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g.sig)));
    for (auto k :
         {"Analytical", "Baseline", "TryMode456CS", "TryMode137CS", "TryMode02CS", "EncodeBlockCS", "Decode"})
    {
        std::ifstream file(bin / (std::string(k) + ".cso"), std::ios::binary);
        if (!file)
            throw std::runtime_error(k);
        std::vector<char> data((std::istreambuf_iterator<char>(file)), {});
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
        pd.pRootSignature = g.sig.Get();
        pd.CS = {data.data(), data.size()};
        check(d->CreateComputePipelineState(&pd, IID_PPV_ARGS(&g.pipes[k])));
    }
}
Gpu::~Gpu() = default;
void Gpu::prepare(const Image &i)
{
    impl->prepare(i);
}
Result Gpu::run(Method m, bool read, bool transfer, bool force)
{
    return impl->run(m, read, transfer, force);
}
Result Gpu::d11(Method m)
{
    return reference(*impl->img, impl->old.Get(), m);
}
void Gpu::validate()
{
    auto &iq = impl->info;
    if (!iq)
        return;
    bool errors = false;
    for (UINT64 i = 0; i < iq->GetNumStoredMessages(); i++)
    {
        SIZE_T len = 0;
        iq->GetMessage(i, nullptr, &len);
        Bytes b(len);
        auto msg = (D3D12_MESSAGE *)b.data();
        check(iq->GetMessage(i, msg, &len));
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
            std::cerr << msg->pDescription << "\n";
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
            errors = true;
    }
    iq->ClearStoredMessages();
    if (errors)
        throw std::runtime_error("D3D12 validation failed");
    std::cout << "D3D12 debug layer: zero errors\n";
}
