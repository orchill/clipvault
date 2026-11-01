#include "theme.h"
#include "settings.h"

#include <dwmapi.h>

#include <cmath>

namespace cv {

static COLORREF Rgb(int r, int g, int b) { return RGB(r, g, b); }

static double SrgbChannelLum(int v) {
  double c = v / 255.0;
  return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double ContrastRatio(COLORREF a, COLORREF b) {
  double la = 0.2126 * SrgbChannelLum(GetRValue(a)) + 0.7152 * SrgbChannelLum(GetGValue(a)) +
              0.0722 * SrgbChannelLum(GetBValue(a));
  double lb = 0.2126 * SrgbChannelLum(GetRValue(b)) + 0.7152 * SrgbChannelLum(GetGValue(b)) +
              0.0722 * SrgbChannelLum(GetBValue(b));
  double hi = la > lb ? la : lb;
  double lo = la > lb ? lb : la;
  return (hi + 0.05) / (lo + 0.05);
}

COLORREF Mix(COLORREF a, COLORREF b, int pctB) {
  int r = (int)GetRValue(a) + ((int)GetRValue(b) - (int)GetRValue(a)) * pctB / 100;
  int g = (int)GetGValue(a) + ((int)GetGValue(b) - (int)GetGValue(a)) * pctB / 100;
  int bl = (int)GetBValue(a) + ((int)GetBValue(b) - (int)GetBValue(a)) * pctB / 100;
  return RGB(r, g, bl);
}

static bool SystemPrefersLight() {
  // Light/Dark/System: System reads the OS "apps use light theme" toggle.
  DWORD v = 0, sz = sizeof(v);
  if (RegGetValueW(HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                   L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS)
    return v != 0;
  return false;
}

Theme BuildTheme(int themeMode) {
  bool dark = themeMode == (int)ThemeMode::Dark ||
              (themeMode == (int)ThemeMode::System && !SystemPrefersLight());
  Theme t;
  t.dark = dark;
  if (dark) {
    // Phosphor Dark — default theme
    t.bg          = Rgb(0x11, 0x14, 0x12);
    t.surface     = Rgb(0x18, 0x1D, 0x19);
    t.elevated    = Rgb(0x20, 0x27, 0x20);
    t.hover       = Rgb(0x25, 0x2F, 0x27);
    t.sel         = Rgb(0x20, 0x27, 0x20);   // selected row fill = elevated
    t.stroke      = Rgb(0x8B, 0xCF, 0x9B);   // accent border on the selected row
    t.text        = Rgb(0xE5, 0xEA, 0xE5);
    t.textDim     = Rgb(0x98, 0xA4, 0x9A);
    t.textMuted   = Rgb(0x69, 0x75, 0x6C);
    t.accent      = Rgb(0x8B, 0xCF, 0x9B);
    t.accent2     = Rgb(0x5F, 0xAD, 0x78);
    t.chipText    = Rgb(0x11, 0x14, 0x12);   // near-black label on green chip
    t.error       = Rgb(0xD8, 0x75, 0x75);
    t.chipIdle    = Rgb(0x18, 0x1D, 0x19);
    t.scrollbar   = Rgb(0x69, 0x75, 0x6C);
    t.sep         = Rgb(0x2B, 0x34, 0x2D);   // 1px borders
    t.placeholder = Rgb(0x69, 0x75, 0x6C);
  } else {
    // Phosphor Light — foregrounds tuned for >=4.5:1 contrast on bg #F3F5F1
    // and surface #FFFFFF (see final_report.md contrast table).
    t.bg          = Rgb(0xF3, 0xF5, 0xF1);
    t.surface     = Rgb(0xFF, 0xFF, 0xFF);
    t.elevated    = Rgb(0xE9, 0xEE, 0xE8);
    t.hover       = Rgb(0xDD, 0xE7, 0xDB);
    t.sel         = Rgb(0xE9, 0xEE, 0xE8);
    t.stroke      = Rgb(0x39, 0x7D, 0x50);
    t.text        = Rgb(0x20, 0x28, 0x20);
    t.textDim     = Rgb(0x56, 0x62, 0x59);   // 5.7:1 on bg, 6.4:1 on surface
    t.textMuted   = Rgb(0x66, 0x72, 0x6A);   // 4.5:1 on bg, 5.0:1 on surface
    t.accent      = Rgb(0x39, 0x7D, 0x50);
    t.accent2     = Rgb(0x2F, 0x6B, 0x44);   // deeper green: white label = 6.4:1
    t.chipText    = Rgb(0xFF, 0xFF, 0xFF);
    t.error       = Rgb(0xB7, 0x47, 0x47);   // 4.7:1 on bg
    t.chipIdle    = Rgb(0xE9, 0xEE, 0xE8);
    t.scrollbar   = Rgb(0x7A, 0x86, 0x7C);   // 3.2:1 vs bg (interactive component)
    t.sep         = Rgb(0xCF, 0xD9, 0xCE);   // slightly stronger 1px boundary
    t.placeholder = Rgb(0x66, 0x72, 0x6A);
  }
  return t;
}

static HFONT MakeFont(const wchar_t* face, int pt, int weight, int dpi, bool italic = false) {
  return CreateFontW(-MulDiv(pt, dpi, 72), 0, 0, 0, weight, italic ? TRUE : FALSE, FALSE,
                     FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

static bool GlyphAvailable(const wchar_t* face, wchar_t ch) {
  HFONT f = MakeFont(face, 10, FW_NORMAL, 96);
  if (!f) return false;
  HDC dc = GetDC(nullptr);
  HFONT old = (HFONT)SelectObject(dc, f);
  WORD idx = 0;
  bool ok = GetGlyphIndicesW(dc, &ch, 1, &idx, GGI_MARK_NONEXISTING_GLYPHS) == 1 && idx != 0xFFFF;
  SelectObject(dc, old);
  ReleaseDC(nullptr, dc);
  DeleteObject(f);
  return ok;
}

void UiCtx::ApplyDpi(HWND hwnd, int themeMode) {
  UINT dpiX = 96;
  HMODULE u32 = GetModuleHandleW(L"user32.dll");
  if (u32) {
    using Fn = UINT(WINAPI*)(HWND);
    if (Fn f = (Fn)(void*)GetProcAddress(u32, "GetDpiForWindow")) dpiX = f(hwnd);
  }
  if (!dpiX) {
    HDC dc = GetDC(hwnd);
    dpiX = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(hwnd, dc);
  }
  dpi = (int)dpiX;

  th = BuildTheme(themeMode);

  auto del = [](HFONT& f) {
    if (f) { DeleteObject(f); f = nullptr; }
  };
  del(hUi);
  del(hUiBold);
  del(hUiSmall);
  del(hMono);
  del(hIcon);

  hUi = MakeFont(L"Segoe UI", 9, FW_NORMAL, dpi);
  hUiBold = MakeFont(L"Segoe UI", 9, FW_SEMIBOLD, dpi);
  hUiSmall = MakeFont(L"Segoe UI", 8, FW_NORMAL, dpi);
  // Technical typography: monospaced metadata (timestamps, type labels, status).
  hMono = MakeFont(L"Consolas", 8, FW_NORMAL, dpi);
  // Icon glyphs: prefer Segoe Fluent Icons (Win11), fall back to Segoe MDL2 Assets (Win10).
  const wchar_t* iconFace =
      GlyphAvailable(L"Segoe Fluent Icons", (wchar_t)GLYPH_SEARCH) ? L"Segoe Fluent Icons"
                                                                   : L"Segoe MDL2 Assets";
  hIcon = MakeFont(iconFace, 10, FW_NORMAL, dpi);

  // Blocky geometry: consistent compact metrics, minimal corner radius.
  bool compact = Settings::I().compactRows;
  rowH = compact ? S(44) : S(56);
  rowHImage = compact ? S(52) : S(62);
  pad = S(10);
  searchH = S(36);
  chipsH = S(28);
  footerH = S(28);
  headerH = S(30);
  thumb = S(42);
  rad = S(2);
  width = S(432);
  height = S(560);
}

}  // namespace cv
