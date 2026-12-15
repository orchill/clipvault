// ui_draw.h — small GDI/GDI+ drawing helpers shared by the custom-painted windows
// (settings, tutorial). Everything takes colors from the Theme; nothing here
// hardcodes a color.
#pragma once
#include "theme.h"

#include <objidl.h>
#include <gdiplus.h>

#include <memory>
#include <string>

namespace cv {
namespace draw {

inline Gdiplus::Color Gc(COLORREF c, int a = 255) {
  return Gdiplus::Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c));
}

inline RECT Grow(RECT r, int d) { return {r.left - d, r.top - d, r.right + d, r.bottom + d}; }

inline bool In(const RECT& r, int x, int y) {
  return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

inline void RoundPath(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float rad) {
  if (w <= 0 || h <= 0) return;
  float d = rad * 2;
  if (d > w) d = w;
  if (d > h) d = h;
  p.AddArc(x, y, d, d, 180, 90);
  p.AddArc(x + w - d, y, d, d, 270, 90);
  p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
  p.AddArc(x, y + h - d, d, d, 90, 90);
  p.CloseFigure();
}

inline void FillRR(Gdiplus::Graphics& gr, RECT r, int rad, COLORREF c) {
  Gdiplus::GraphicsPath p;
  RoundPath(p, (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top),
            (float)rad);
  Gdiplus::SolidBrush b(Gc(c));
  gr.FillPath(&b, &p);
}

// Stroke drawn inside `r` so the outline never leaks past the control bounds.
inline void StrokeRR(Gdiplus::Graphics& gr, RECT r, int rad, COLORREF c, int width) {
  float half = width / 2.0f;
  Gdiplus::GraphicsPath p;
  RoundPath(p, r.left + half, r.top + half, (float)((r.right - r.left) - width),
            (float)((r.bottom - r.top) - width), (float)rad);
  Gdiplus::Pen pen(Gc(c), (Gdiplus::REAL)width);
  gr.DrawPath(&pen, &p);
}

inline void Txt(HDC dc, HFONT f, COLORREF col, RECT r, const std::wstring& s, UINT flags) {
  HFONT old = (HFONT)SelectObject(dc, f);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, col);
  DrawTextW(dc, s.c_str(), (int)s.size(), &r, flags | DT_NOPREFIX);
  SelectObject(dc, old);
}

inline int TextW(HDC dc, HFONT f, const std::wstring& s) {
  HFONT old = (HFONT)SelectObject(dc, f);
  SIZE sz{};
  GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
  SelectObject(dc, old);
  return sz.cx;
}

// Title-bar tint for a themed top-level window (Windows 11; harmlessly ignored before).
void ApplyThemedFrame(HWND hwnd, const Theme& t);

}  // namespace draw
}  // namespace cv
