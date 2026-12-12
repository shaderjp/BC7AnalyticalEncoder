#pragma once
#include <DirectXTex.h>
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <source_location>
#include <vector>
#include <windows.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
using U = uint32_t;
using Bytes = std::vector<uint8_t>;
namespace fs = std::filesystem;
inline fs::path bin, root;
inline void check(HRESULT h, std::source_location loc = std::source_location::current())
{
    if (FAILED(h))
        throw std::runtime_error(std::format("{}({}) HRESULT 0x{:08x}", loc.file_name(), loc.line(), (U)h));
}
using Clock = std::chrono::steady_clock;
inline double ms(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
enum Method
{
    Fast,
    Partial,
    Quick,
    Default,
    Full,
    Before,
    Official,
    CPU
};
inline constexpr const char *names[] = {"bc7f", "partial", "quick", "default", "full", "baseline", "d3d11", "cpu"};
struct Image
{
    U w, h, stride, height;
    std::vector<U> data;
    Image(U x, U y) : w(x), h(y), stride((x + 63) & ~63u), height((y + 3) & ~3u), data(size_t(stride) * height)
    {
    }
    U count() const
    {
        return stride * height / 16;
    }
    U &at(U x, U y)
    {
        return data[y * stride + x];
    }
    DirectX::Image view() const
    {
        return {stride,        height,          DXGI_FORMAT_R8G8B8A8_UNORM,
                stride * 4ull, data.size() * 4, (uint8_t *)data.data()};
    }
};
struct Result
{
    Bytes bc;
    std::vector<U> rgba;
    std::vector<float> estimates;
    double gpu = 0, wall = 0;
};
struct Metrics
{
    double psnr = 0, alpha = 0, ssim = 0, angle = 0;
    U peak = 0;
    std::array<U, 8> modes{};
};
struct Block
{
    U mode, part, rot, sel, sets;
    U ep[6][4], ix[16], aux[16], sub[16];
    explicit Block(const uint8_t *);
    U pixel(U i) const;
};
Image makeImage(std::string type, U size, const fs::path &input = {});
Result reference(const Image &, ID3D11Device *, Method setting = Full, bool hybrid = false);
std::vector<U> decode(const Image &, const Bytes &);
Metrics metrics(const Image &, const Result &, bool normals);
void savePng(const fs::path &, U, U, U, const U *);
void saveDds(const fs::path &, const Image &, const Bytes &);
struct Gpu
{
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::string adapter;
    Gpu();
    ~Gpu();
    void prepare(const Image &);
    Result run(Method, bool read = true, bool transfer = false, bool forced = false);
    Result d11(Method setting = Full);
    void validate();
};
void viewer(Gpu &, Image &, bool capture, const fs::path &);
