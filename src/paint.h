#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <string>

namespace paint {
constexpr COLORREF page = RGB(16, 25, 24), surface = RGB(33, 49, 44), sidebar = RGB(23, 36, 32),
                   sub = RGB(192, 206, 196), ink = RGB(242, 245, 235), line = RGB(74, 89, 82),
                   selected = RGB(47, 65, 56), green = RGB(47, 67, 48);
inline COLORREF accent = RGB(204, 232, 158);
inline void fill(HDC dc, RECT r, COLORREF color) {
    auto b = CreateSolidBrush(color);
    FillRect(dc, &r, b);
    DeleteObject(b);
}
inline void box(HDC dc, RECT r, COLORREF bg, COLORREF edge, int radius = 14) {
    auto b = CreateSolidBrush(bg);
    auto p = CreatePen(PS_SOLID, 1, edge);
    auto ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(p);
}
inline void label(HDC dc, const std::wstring &s, RECT r, HFONT font, COLORREF color, UINT align = DT_LEFT) {
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, s.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
    SelectObject(dc, old);
}
inline void meter(HDC dc, RECT r, int w, int total) {
    box(dc, r, line, line, 6);
    if (w > 0 && total > 0) {
        r.right = r.left + static_cast<int>(1LL * (r.right - r.left) * w / total);
        box(dc, r, accent, accent, 6);
    }
}
inline HFONT font(int size, int weight = FW_NORMAL) {
    return CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}
inline void poster(HDC dc, Gdiplus::Image &img, const RECT &r) {
    auto w = img.GetWidth(), h = img.GetHeight();
    if (!w || !h)
        return;
    int dw = r.right - r.left, dh = r.bottom - r.top;
    double zoom = std::max(static_cast<double>(dw) / w, static_cast<double>(dh) / h);
    int sw = static_cast<int>(dw / zoom), sh = static_cast<int>(dh / zoom);
    Gdiplus::Graphics g(dc);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.DrawImage(&img, Gdiplus::Rect(r.left, r.top, dw, dh), (int(w) - sw) / 2, (int(h) - sh) / 2, sw, sh,
                Gdiplus::UnitPixel);
}
} // namespace paint
