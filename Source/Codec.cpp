#include "Lab.h"
#include <wincodec.h>
#pragma warning(push, 0)
#include "basisu_transcoder.h"
#pragma warning(pop)
namespace
{
using uint = U;
using uint2 = std::array<U, 2>;
#include "../Shaders/BC7F/Tables.hlsli"
U mix(U a, U b, U v, U bits)
{
    U w = weights[(1u << bits) - 4 + v];
    return ((64 - w) * a + w * b + 32) >> 6;
}
U rgba(U r, U g, U b, U a = 255)
{
    return r | (g << 8) | (b << 16) | (a << 24);
}
} // namespace
Block::Block(const uint8_t *b)
{
    U cursor = 0;
    auto get = [&](U n) {
        U v = 0;
        for (U j = 0; j < n; j++, cursor++)
            v |= ((b[cursor / 8] >> (cursor % 8)) & 1u) << j;
        return v;
    };
    mode = std::countr_zero(U(*b));
    if (mode > 7)
        throw std::runtime_error("Invalid BC7 prefix");
    cursor = mode + 1;
    sets = nsub[mode];
    part = get(pwidth[mode]);
    bool dp = mode == 4 || mode == 5;
    rot = dp ? get(2) : 0;
    sel = mode == 4 ? get(1) : 0;
    for (U k = 0; k < 4; k++)
        for (U j = 0; j < sets * 2; j++)
            ep[j][k] = get(k == 3 ? abits[mode] : rgbbits[mode]);
    U par = 0;
    for (U j = 0; j < 2 * sets; j++)
    {
        if (hasp[mode] && (mode != 1 || j % 2 == 0))
            par = get(1);
        for (U k = 0; k < 4; k++)
        {
            U bits = k == 3 ? abits[mode] : rgbbits[mode];
            if (!bits)
            {
                ep[j][k] = 255;
                continue;
            }
            U x = (ep[j][k] << hasp[mode]) | par;
            bits += hasp[mode];
            x <<= 8 - bits;
            ep[j][k] = x | (x >> bits);
        }
    }
    for (U i = 0; i < 16; i++)
    {
        sub[i] = subsetAt(sets, part, i);
        ix[i] = get(ibits[mode] - (anchor(sets, part, sub[i]) == i));
        aux[i] = 0;
    }
    if (dp)
        for (U i = 0; i < 16; i++)
            aux[i] = get((mode == 4 ? 3 : 2) - (i == 0));
    if (cursor != 128)
        throw std::runtime_error("BC7 bit count");
}
U Block::pixel(U i) const
{
    U c[4];
    auto s = sub[i] * 2;
    for (U k = 0; k < 4; k++)
    {
        bool second = (mode == 4 || mode == 5) && ((k == 3) != bool(sel));
        c[k] = mix(ep[s][k], ep[s + 1][k], second ? aux[i] : ix[i], second ? (mode == 4 ? 3 : 2) : ibits[mode]);
    }
    if (rot)
        std::swap(c[rot - 1], c[3]);
    return rgba(c[0], c[1], c[2], c[3]);
}
Image makeImage(std::string type, U size, const fs::path &input)
{
    using namespace DirectX;
    ScratchImage raw, converted, resized;
    fs::path file = input;
    if (file.empty() && (type == "wood" || type == "normal" || type == "orm" || type == "photo"))
        file = root / "Assets" / (type == "photo" ? "mountain.jpg" : type + ".png");
    const DirectX::Image *src = nullptr;
    U w = size, h = size;
    if (!file.empty())
    {
        check(LoadFromWICFile(file.c_str(), WIC_FLAGS_IGNORE_SRGB | WIC_FLAGS_FORCE_RGB, nullptr, raw));
        src = raw.GetImage(0, 0, 0);
        if (src->format != DXGI_FORMAT_R8G8B8A8_UNORM)
        {
            check(Convert(*src, DXGI_FORMAT_R8G8B8A8_UNORM, TEX_FILTER_DEFAULT, 0, converted));
            src = converted.GetImage(0, 0, 0);
        }
        if (!size)
        {
            w = U(src->width);
            h = U(src->height);
        }
        else
        {
            auto crop = *src;
            size_t side = std::min(crop.width, crop.height);
            crop.pixels += (crop.height - side) / 2 * crop.rowPitch + (crop.width - side) / 2 * 4;
            Bytes square(side * side * 4);
            for (size_t j = 0; j < side; j++)
                memcpy(square.data() + j * side * 4, crop.pixels + j * crop.rowPitch, side * 4);
            crop.pixels = square.data();
            crop.width = crop.height = side;
            crop.rowPitch = 4 * side;
            crop.slicePitch = crop.rowPitch * side;
            check(Resize(crop, w, h, TEX_FILTER_FANT, resized));
            src = resized.GetImage(0, 0, 0);
        }
    }
    if (!w || !h || w > 16384 || h > 16384)
        throw std::runtime_error("Expected 1..16384 pixels per axis");
    ::Image im(w, h);
    U seed = 0xa532ed;
    for (U y = 0; y < h; y++)
    {
        if (src)
        {
            memcpy(&im.at(0, y), src->pixels + y * src->rowPitch, 4ull * w);
            continue;
        }
        for (U x = 0; x < w; x++)
        {
            float u = (x + .5f) / w, v = (y + .5f) / h;
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            if (type == "alpha")
            {
                float a = std::clamp(
                    .5f + 8 * (.30f - std::hypot(u - .5f, v - .5f)) + .2f * std::sin(105 * u + 60 * v), 0.f, 1.f);
                im.at(x, y) = rgba(U(255 * u), U(196 + 56 * std::cos(45 * v)), U(255 * v), U(255 * a + .5f));
            }
            else if (type == "stress")
                im.at(x, y) = (x < w / 2 ? seed | 0xff000000 : seed);
            else if (type == "synth")
            {
                if (v < .25f)
                    im.at(x, y) = rgba(29, 96, 184);
                else if (v < .5f)
                    im.at(x, y) = rgba(U(255 * u), U(255 * v), U(255 * (1 - u)));
                else if (v < .75f)
                    im.at(x, y) = ((x + 2 * y) / 11) % 2 ? rgba(255, 173, 56) : rgba(41, 63, 179);
                else
                    im.at(x, y) = seed | 0xff000000;
            }
            else
                throw std::runtime_error("Unknown suite");
        }
    }
    for (U y = 0; y < im.height; y++)
        for (U x = y < h ? w : 0; x < im.stride; x++)
            im.at(x, y) = im.at(std::min(x, w - 1), std::min(y, h - 1));
    return im;
}
Result reference(const Image &i, ID3D11Device *dev, Method setting, bool hybrid)
{
    Result r;
    if (dev)
    {
        auto f = setting == Full    ? DirectX::TEX_COMPRESS_BC7_USE_3SUBSETS
                 : setting == Quick ? DirectX::TEX_COMPRESS_BC7_QUICK
                                    : DirectX::TEX_COMPRESS_DEFAULT;
        DirectX::ScratchImage result;
        auto start = Clock::now();
        check(DirectX::Compress(dev, i.view(), DXGI_FORMAT_BC7_UNORM, f, 1.f, result));
        r.wall = ms(start);
        r.bc.assign(result.GetPixels(), result.GetPixels() + result.GetPixelsSize());
    }
    else
    {
        static const bool init = []() {
            basist::basisu_transcoder_init();
            return true;
        }();
        (void)init;
        using namespace basist::bc7f;
        auto start = Clock::now();
        r.bc.resize(i.data.size());
        for (U y = 0; y < i.height; y += 4)
            for (U x = 0; x < i.stride; x += 4)
            {
                basist::color_rgba p[16];
                for (U j = 0; j < 4; j++)
                    memcpy(p + j * 4, &i.data[(y + j) * i.stride + x], 16);
                fast_pack_bc7_auto_rgba(&r.bc[y * i.stride + x * 4], p,
                                        hybrid ? cPackBC7FlagDefaultPartiallyAnalytical : cPackBC7FlagDefault);
            }
        r.wall = ms(start);
    }
    return r;
}
std::vector<U> decode(const Image &i, const Bytes &bc)
{
    DirectX::Image img = {i.stride,        i.height,  DXGI_FORMAT_BC7_UNORM,
                          i.stride * 4ull, bc.size(), const_cast<uint8_t *>(bc.data())};
    DirectX::ScratchImage raw;
    check(DirectX::Decompress(img, DXGI_FORMAT_R8G8B8A8_UNORM, raw));
    std::vector<U> result(i.data.size());
    memcpy(result.data(), raw.GetPixels(), result.size() * 4);
    return result;
}
void savePng(const fs::path &path, U w, U h, U stride, const U *pixels)
{
    DirectX::Image i = {w, h, DXGI_FORMAT_R8G8B8A8_UNORM, stride * 4ull, 4ull * stride * h, (uint8_t *)pixels};
    check(DirectX::SaveToWICFile(i, DirectX::WIC_FLAGS_FORCE_SRGB, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG),
                                 path.c_str(), &GUID_WICPixelFormat32bppBGRA));
}
void saveDds(const fs::path &path, const Image &i, const Bytes &pixels)
{
    DirectX::Image img = {
        i.w, i.h, DXGI_FORMAT_BC7_UNORM, i.stride * 4ull, pixels.size(), const_cast<uint8_t *>(pixels.data())};
    check(DirectX::SaveToDDSFile(img, DirectX::DDS_FLAGS_NONE, path.c_str()));
}

Metrics metrics(const Image &i, const Result &r, bool normals)
{
    Metrics m;
    double rgb = 0, alpha = 0, ss = 0, angles = 0;
    for (U y = 0; y < i.h; y += 4)
        for (U x = 0; x < i.w; x += 4)
        {
            U mode = std::countr_zero(U(r.bc[y * i.stride + x * 4]));
            if (mode > 7)
                throw std::runtime_error("Invalid block");
            ++m.modes[mode];
        }
    for (U v = 0; v < i.h; v += 8)
        for (U u = 0; u < i.w; u += 8)
        {
            double a = 0, b = 0, aa = 0, bb = 0, ab = 0, n = 0;
            for (U y = v; y < std::min(v + 8, i.h); y++)
                for (U x = u; x < std::min(u + 8, i.w); x++)
                {
                    U j = y * i.stride + x, p = i.data[j], q = r.rgba[j];
                    double l = 0, t = 0, d = 0, dp = 0, dq = 0;
                    for (U k = 0; k < 4; k++)
                    {
                        double s = (p >> (k * 8)) & 255, z = (q >> (k * 8)) & 255;
                        m.peak = std::max(m.peak, U(std::abs(s - z)));
                        if (k == 3)
                        {
                            alpha += (s - z) * (s - z);
                            break;
                        }
                        rgb += (s - z) * (s - z);
                        constexpr double weightsY[] = {.2126, .7152, .0722};
                        l += weightsY[k] * s;
                        t += weightsY[k] * z;
                        if (normals)
                        {
                            s -= 127.5;
                            z -= 127.5;
                            d += s * z;
                            dp += s * s;
                            dq += z * z;
                        }
                    }
                    if (normals)
                        angles += std::acos(std::clamp(d / std::sqrt(dp * dq), -1., 1.)) * 57.295779513;
                    a += l;
                    b += t;
                    aa += l * l;
                    bb += t * t;
                    ab += l * t;
                    n++;
                }
            a /= n;
            b /= n;
            ss += n * ((2 * a * b + 6.5025) * (2 * (ab / n - a * b) + 58.5225)) /
                  ((a * a + b * b + 6.5025) * (aa / n - a * a + bb / n - b * b + 58.5225));
        }
    double N = double(i.w) * i.h;
    m.psnr = 10 * std::log10(65025 * N * 3 / rgb);
    m.alpha = 10 * std::log10(65025 * N / alpha);
    m.ssim = ss / N;
    m.angle = angles / N;
    return m;
}
