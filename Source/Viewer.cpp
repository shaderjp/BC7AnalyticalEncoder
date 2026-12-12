#include "Lab.h"
#include <windowsx.h>
namespace
{
constexpr int W = 1920, H = 1080, X = 54, Y = 170, V = 812;
constexpr U ink = 0x10171f, panel = 0x17232e, white = 0xeef4fa, dim = 0x9bb0c3, teal = 0x55e2c1, gold = 0xffbb64;
constexpr U palette[] = {0xfa9b55, 0x51dfc4, 0xb099f9, 0xf2759e, 0x82bcff, 0xe0da75, 0x4175ba, 0xe9534e};
U swapRB(U c)
{
    return (c & 0xff00ff00) | ((c & 255) << 16) | ((c >> 16) & 255);
}
struct View
{
    Image &i;
    Result results[5];
    Metrics scores[5];
    int left = Full, right = Fast, mode = 0, zoom = 1, gain = 8;
    int centerX, centerY, sx, sy, split = 406, drag = 0, prevX = 0, prevY = 0;
    U *pix = nullptr;
    HDC dc;
    HBITMAP bmp;
    HGDIOBJ previous;
    View(Gpu &g, Image &src) : i(src)
    {
        for (auto m : {Fast, Partial, Quick, Default, Full})
        {
            results[m] = g.run(m);
            scores[m] = metrics(i, results[m], false);
        }
        reset();
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
        bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&pix, nullptr, 0);
        if (!bmp)
            throw std::runtime_error("DIB allocation failed");
        previous = SelectObject(dc, bmp);
        SetBkMode(dc, TRANSPARENT);
    }
    ~View()
    {
        SelectObject(dc, previous);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    void reset()
    {
        centerX = sx = i.w / 2;
        centerY = sy = i.h / 2;
        zoom = 1;
        split = V / 2;
    }
    void box(int x, int y, int w, int h, U color)
    {
        RECT rect{x, y, x + w, y + h};
        HBRUSH brush = CreateSolidBrush(swapRB(color));
        FillRect(dc, &rect, brush);
        DeleteObject(brush);
    }
    void label(int x, int y, int sz, U color, std::string str, bool bold = false)
    {
        auto font = CreateFontA(-sz, 0, 0, 0, bold ? 650 : 400, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                                ANTIALIASED_QUALITY, 0, "Segoe UI");
        auto prev = SelectObject(dc, font);
        SetTextColor(dc, swapRB(color));
        TextOutA(dc, x, y, str.c_str(), int(str.size()));
        SelectObject(dc, prev);
        DeleteObject(font);
    }
    double scale() const
    {
        return V * double(zoom) / std::max(i.w, i.h);
    }
    int toX(int x) const
    {
        return int(std::floor(centerX + (x - X - V / 2) / scale()));
    }
    int toY(int y) const
    {
        return int(std::floor(centerY + (y - Y - V / 2) / scale()));
    }
    void paint()
    {
        const char *titles[] = {"Split comparison", "Original", "DirectXTex",   "bc7f",
                                "Absolute error",   "Mode map", "Partition map"};
        box(0, 0, W, H, ink);
        box(0, 0, W, 91, panel);
        box(54, 30, 7, 35, teal);
        label(80, 21, 36, white, "BC7   /   Encoder lab", true);
        label(510, 31, 23, dim, "DIRECT3D 12       COMPUTE     /     RGBA8  >  BC7 UNORM");
        label(1500, 27, 26, teal, std::format("{} x {}    /    {}x", i.w, i.h, zoom), true);
        label(X, 109, 32, white, titles[mode], true);
        label(440, 118, 21, dim, std::format("Error x{}      Block  ({}, {})", gain, sx / 4, sy / 4));
        int b = (sy / 4) * (i.stride / 4) + sx / 4;
        int active = mode == 2 ? left : right;
        Block chosen(&results[active].bc[b * 16]);
        GdiFlush();
        int old = -1;
        Block tile = chosen;
        for (int v = 0; v < V; v++)
            for (int u = 0; u < V; u++)
            {
                int x = toX(X + u), y = toY(Y + v);
                if (x < 0 || x >= int(i.w) || y < 0 || y >= int(i.h))
                    continue;
                int j = y * i.stride + x, k = y / 4 * (i.stride / 4) + x / 4;
                U orig = i.data[j], val = results[right].rgba[j];
                if (mode == 1)
                    val = orig;
                if (mode == 2 || (mode == 0 && u < split))
                    val = results[left].rgba[j];
                U c = 0;
                if (mode >= 5)
                {
                    if (old != k)
                    {
                        old = k;
                        tile = Block(&results[right].bc[k * 16]);
                    }
                    c = mode == 5 ? palette[tile.mode] : palette[tile.sub[y % 4 * 4 + x % 4]];
                }
                else
                {
                    int alpha = val >> 24, back = ((v / 14 + u / 14) % 2) ? 90 : 55;
                    for (int ch = 0; ch < 3; ch++)
                    {
                        int a = (val >> (8 * ch)) & 255, o = (orig >> (8 * ch)) & 255;
                        int out = mode == 4 ? std::min(255, gain * std::max(std::abs(a - o),
                                                                            std::abs(alpha - int(orig >> 24))))
                                            : (a * alpha + back * (255 - alpha)) / 255;
                        c |= U(out) << (16 - 8 * ch);
                    }
                }
                pix[(v + Y) * W + u + X] = c;
            }
        if (!mode)
        {
            box(X + split, Y, 2, V, white);
            box(X + split - 6, Y + V / 2 - 22, 14, 44, white);
            box(X + 12, Y + 12, 245, 42, ink);
            label(X + 22, Y + 16, 22, gold, "DirectXTex  /  " + std::string(names[left]), true);
            box(X + V - 183, Y + 12, 170, 42, ink);
            label(X + V - 172, Y + 16, 22, teal, right ? "bc7f   partial" : "bc7f   analytic", true);
        }
        int px = X + V / 2 + int(((sx & ~3) - centerX) * scale()),
            py = Y + V / 2 + int(((sy & ~3) - centerY) * scale());
        int side = std::max(6, int(4 * scale()));
        if (px >= X && py >= Y && px + side < X + V && py + side < Y + V)
        {
            box(px, py, side, 2, white);
            box(px, py + side, side, 2, white);
            box(px, py, 2, side, white);
            box(px + side, py, 2, side, white);
        }
        label(920, 111, 29, white, "Reconstruction quality", true);
        label(920, 164, 21, dim, "ENCODER");
        label(1285, 164, 21, dim, "RGB PSNR");
        label(1490, 164, 21, dim, "SSIM");
        label(1680, 164, 21, dim, "MAX ERROR");
        int row = 0;
        for (int m : {left, right})
        {
            int y = 203 + row++ * 65;
            auto &s = scores[m];
            box(914, y, 950, 57, panel);
            label(930, y + 10, 25, m == left ? gold : teal,
                  m == left ? "DirectXTex   /   " + std::string(names[m])
                  : m       ? "bc7f   /   Partial"
                            : "bc7f   /   Analytical",
                  true);
            label(1285, y + 10, 25, white, std::format("{:.2f} dB", s.psnr));
            label(1490, y + 10, 25, white, std::format("{:.5f}", s.ssim));
            label(1680, y + 10, 25, white, std::to_string(s.peak));
        }
        label(920, 363, 29, white, "Mode distribution", true);
        for (int m = 0; m < 8; m++)
        {
            box(922 + m * 117, 418, 21, 21, palette[m]);
            label(951 + m * 117, 413, 21, dim, "M" + std::to_string(m));
        }
        row = 0;
        for (int m : {left, right})
        {
            int y = 466 + row++ * 47;
            label(920, y - 2, 20, m == left ? gold : teal, names[m], true);
            int prev = 0;
            double sum = 0;
            for (int j = 0; j < 8; j++)
            {
                sum += scores[m].modes[j];
                int end = int(810 * sum / (((i.w + 3) / 4) * ((i.h + 3) / 4)));
                box(1040 + prev, y, end - prev, 28, palette[j]);
                prev = end;
            }
        }

        box(914, 576, 950, 406, panel);
        label(937, 594, 28, white, "Block inspector   /   " + std::string(names[active]), true);
        label(1370, 602, 20, dim,
              std::format("M{}    Partition {}    Rotation {}    Select {}", chosen.mode, chosen.part, chosen.rot,
                          chosen.sel));
        int err = 0;
        for (U j = 0; j < 16; j++)
        {
            int u = 941 + int(j % 4) * 69, v = 658 + int(j / 4) * 69;
            U c = chosen.pixel(j), o = i.data[((sy & ~3) + j / 4) * i.stride + (sx & ~3) + j % 4];
            for (U k = 0; k < 4; k++)
            {
                int d = int((c >> (k * 8)) & 255) - int((o >> (k * 8)) & 255);
                err += d * d;
            }
            box(u, v, 65, 65, swapRB(c) & 0xffffff);
            box(u, v, 65, 4, palette[chosen.sub[j]]);
            U txt = ((c & 255) * 3 + ((c >> 8) & 255) * 6 + ((c >> 16) & 255)) > 1280 ? ink : white;
            label(u + 9, v + 19, 21, txt,
                  chosen.mode == 4 || chosen.mode == 5 ? std::format("{}/{}", chosen.ix[j], chosen.aux[j])
                                                       : std::to_string(chosen.ix[j]),
                  true);
        }
        label(942, 939, 17, dim, "INDEX   /   SUBSET COLOR");
        label(1254, 654, 20, dim, "ENDPOINTS     R  G  B  A     /     STORED CHANNEL ORDER");
        for (U j = 0; j < chosen.sets; j++)
        {
            const U *a = chosen.ep[2 * j];
            auto b2 = chosen.ep[2 * j + 1];
            box(1254, 704 + j * 45, 11, 20, palette[j]);
            label(1281, 697 + j * 45, 22, white,
                  std::format("({:3}, {:3}, {:3}, {:3})    to    ({:3}, {:3}, {:3}, {:3})", a[0], a[1], a[2], a[3],
                              b2[0], b2[1], b2[2], b2[3]));
        }
        label(1254, 863, 21, dim, "PREDICTED SSE");
        label(1557, 863, 21, dim, "DECODED SSE");
        label(1254, 896, 32, teal,
              results[active].estimates.empty() ? "n/a" : std::format("{:.1f}", results[active].estimates[b]),
              true);
        label(1557, 896, 32, white, std::to_string(err), true);
        label(55, 1015, 22, dim,
              "0-6  View       A  DirectXTex       B  bc7f       +/-  Error gain       Wheel  Zoom       Drag  "
              "Wipe       Right drag  Pan       Click  Inspect       R  Reset       Esc  Exit");
        GdiFlush();
    }
    void capture(const fs::path &dir)
    {
        for (auto v : {0, 4, 5, 6, 1, 2, 3})
        {
            mode = v;
            zoom = v == 0 ? 1 : 8;
            paint();
            std::vector<U> data(W * H);
            for (int j = 0; j < W * H; j++)
                data[j] = swapRB(pix[j]) | 0xff000000;
            savePng(dir / ("view-" + std::to_string(v) + ".png"), W, H, W, data.data());
        }
        savePng(dir / "original.png", i.w, i.h, i.stride, i.data.data());
        for (auto m : {Fast, Full})
        {
            savePng(dir / (std::string(names[m]) + ".png"), i.w, i.h, i.stride, results[m].rgba.data());
            saveDds(dir / (std::string(names[m]) + ".dds"), i, results[m].bc);
        }
    }
};
LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(h, GWLP_USERDATA, LONG_PTR(((CREATESTRUCT *)l)->lpCreateParams));
    auto v = (View *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!v)
        return DefWindowProcW(h, msg, w, l);
    RECT rc{};
    GetClientRect(h, &rc);
    double scale = std::max(.001, std::min(rc.right / double(W), rc.bottom / double(H)));
    int cw = int(W * scale), ch = int(H * scale), ox = (rc.right - cw) / 2, oy = (rc.bottom - ch) / 2;
    int x = int((GET_X_LPARAM(l) - ox) / scale), y = int((GET_Y_LPARAM(l) - oy) / scale);
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        auto dc = BeginPaint(h, &ps);
        v->paint();
        FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetStretchBltMode(dc, HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchBlt(dc, ox, oy, cw, ch, v->dc, 0, 0, W, H, SRCCOPY);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEWHEEL:
        v->zoom = std::clamp(GET_WHEEL_DELTA_WPARAM(w) > 0 ? v->zoom * 2 : v->zoom / 2, 1, 128);
        break;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
        if (x < X || y < Y || x >= X + V || y >= Y + V)
            return 0;
        v->drag = msg == WM_LBUTTONDOWN ? 1 : 2;
        v->prevX = x;
        v->prevY = y;
        SetCapture(h);
        if (v->drag == 1)
        {
            v->sx = std::clamp(v->toX(x), 0, int(v->i.w) - 1);
            v->sy = std::clamp(v->toY(y), 0, int(v->i.h) - 1);
        }
        break;
    case WM_MOUSEMOVE:
        if (!v->drag)
            return 0;
        if (v->drag == 1)
            v->split = std::clamp(x - X, 0, V);
        else
        {
            int dx = int((v->prevX - x) / v->scale()), dy = int((v->prevY - y) / v->scale());
            v->centerX = std::clamp(v->centerX + dx, 0, int(v->i.w));
            v->centerY = std::clamp(v->centerY + dy, 0, int(v->i.h));
            if (dx)
                v->prevX = x;
            if (dy)
                v->prevY = y;
        }
        break;
    case WM_CAPTURECHANGED:
        v->drag = 0;
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        v->drag = 0;
        ReleaseCapture();
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE)
        {
            DestroyWindow(h);
            return 0;
        }
        if (w >= '0' && w <= '6')
            v->mode = int(w - '0');
        if (w == 'A')
            v->left = v->left == Full ? Quick : v->left + 1;
        if (w == 'B')
            v->right = 1 - v->right;
        if (w == 'R')
            v->reset();
        if (w == VK_ADD || w == VK_OEM_PLUS || w == VK_OEM_1)
            v->gain = std::min(128, v->gain * 2);
        if (w == VK_SUBTRACT || w == VK_OEM_MINUS)
            v->gain = std::max(1, v->gain / 2);
        break;
    case WM_SIZE:
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(h, msg, w, l);
    }
    InvalidateRect(h, nullptr, FALSE);
    return 0;
}
} // namespace
void viewer(Gpu &g, Image &i, bool capture, const fs::path &dir)
{
    View v(g, i);
    if (capture)
    {
        v.capture(dir);
        return;
    }
    SetProcessDPIAware();
    WNDCLASS wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandle(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"BC7Lab";
    RegisterClass(&wc);
    RECT r{0, 0, W, H};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND h = CreateWindow(wc.lpszClassName, L"BC7 Encoder Lab | Shader.jp", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                          CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, wc.hInstance, &v);
    if (!h)
        throw std::runtime_error("CreateWindow failed");
    ShowWindow(h, SW_SHOW);
    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}
