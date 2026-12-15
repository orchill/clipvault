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

// ---- accent themes (all dark): Rose is the default ----
struct AccentPalette {
  COLORREF bg, surface, hover, sel, stroke, text, dim, accent, accentText, error, scrollbar, sep;
};

static const AccentPalette kRose = {
    RGB(0x1C, 0x19, 0x1B), RGB(0x25, 0x21, 0x24), RGB(0x30, 0x2B, 0x2F), RGB(0x40, 0x33, 0x3A),
    RGB(0xB3, 0x81, 0x96), RGB(0xF2, 0xEB, 0xEE), RGB(0xB8, 0xAB, 0xB1), RGB(0xD9, 0x9B, 0xB5),
    RGB(0x2B, 0x16, 0x21), RGB(0xF4, 0x83, 0x7A), RGB(0x85, 0x7A, 0x80), RGB(0x3B, 0x36, 0x39)};
static const AccentPalette kSage = {
    RGB(0x18, 0x1A, 0x18), RGB(0x21, 0x24, 0x21), RGB(0x2B, 0x2F, 0x2B), RGB(0x34, 0x3D, 0x35),
    RGB(0x87, 0xA6, 0x8B), RGB(0xED, 0xF1, 0xED), RGB(0xAE, 0xB9, 0xB0), RGB(0xA3, 0xC9, 0xA8),
    RGB(0x13, 0x20, 0x16), RGB(0xF9, 0x8F, 0x86), RGB(0x7D, 0x8A, 0x80), RGB(0x37, 0x3B, 0x37)};
static const AccentPalette kLavender = {
    RGB(0x19, 0x17, 0x1C), RGB(0x22, 0x1F, 0x27), RGB(0x2D, 0x2A, 0x33), RGB(0x39, 0x33, 0x43),
    RGB(0x99, 0x88, 0xB9), RGB(0xEF, 0xED, 0xF4), RGB(0xB2, 0xAD, 0xBE), RGB(0xB9, 0xA5, 0xE0),
    RGB(0x1F, 0x16, 0x30), RGB(0xF4, 0x83, 0x7A), RGB(0x84, 0x7E, 0x90), RGB(0x38, 0x35, 0x3F)};
static const AccentPalette kSky = {
    RGB(0x16, 0x19, 0x1C), RGB(0x1E, 0x22, 0x26), RGB(0x29, 0x2E, 0x33), RGB(0x2F, 0x38, 0x42),
    RGB(0x76, 0x96, 0xB7), RGB(0xEB, 0xF0, 0xF4), RGB(0xA9, 0xB4, 0xBF), RGB(0x8D, 0xB6, 0xDE),
    RGB(0x0E, 0x1B, 0x29), RGB(0xF4, 0x83, 0x7A), RGB(0x76, 0x82, 0x8D), RGB(0x34, 0x3A, 0x40)};
static const AccentPalette kApricot = {
    RGB(0x1C, 0x1A, 0x18), RGB(0x25, 0x22, 0x20), RGB(0x30, 0x2D, 0x2A), RGB(0x41, 0x36, 0x2E),
    RGB(0xBA, 0x8A, 0x6B), RGB(0xF3, 0xEE, 0xE8), RGB(0xBA, 0xB0, 0xA6), RGB(0xE2, 0xA6, 0x7F),
    RGB(0x2A, 0x17, 0x0A), RGB(0xFB, 0x85, 0x91), RGB(0x85, 0x79, 0x6F), RGB(0x3C, 0x38, 0x35)};

static const AccentPalette* AccentPaletteFor(int mode) {
  switch (mode) {
    case (int)ThemeMode::Rose: return &kRose;
    case (int)ThemeMode::Sage: return &kSage;
    case (int)ThemeMode::Lavender: return &kLavender;
    case (int)ThemeMode::Sky: return &kSky;
    case (int)ThemeMode::Apricot: return &kApricot;
  }
  return nullptr;
}

Theme BuildTheme(int themeMode) {
  const AccentPalette* ap = AccentPaletteFor(themeMode);
  bool dark = ap || themeMode == (int)ThemeMode::Dark ||
              (themeMode == (int)ThemeMode::System && !SystemPrefersLight());
  Theme t;
  t.dark = dark;
  // Token values come from the design guide's starter tokens.css. Roles the
  // guide does not define (hover, selected fill, scrollbar, dark danger) are
  // derived from its base colors. Enforced by testThemeContrast.
  if (ap) {
    // Accent themes share one recipe: warm/neutral charcoal layers, neutral
    // borders, hover as a neutral lift, selection as the surface tinted 15%
    // toward the accent, and pink/green/... reserved for active states.
    t.bg = ap->bg;
    t.surface = ap->surface;
    t.elevated = ap->hover;
    t.hover = ap->hover;
    t.sel = ap->sel;
    t.stroke = ap->stroke;
    t.text = ap->text;
    t.textDim = ap->dim;
    t.accent = ap->accent;
    t.chipText = ap->accentText;
    t.error = ap->error;
    t.chipIdle = ap->surface;
    t.scrollbar = ap->scrollbar;
    t.sep = ap->sep;
    t.placeholder = ap->dim;
    t.ringW = 1;  // thin rings: understated, not outlined in accent everywhere
  } else if (dark) {
    t.bg          = Rgb(0x0F, 0x12, 0x16);   // --bg
    t.surface     = Rgb(0x17, 0x1B, 0x21);   // --surface
    t.elevated    = Rgb(0x1D, 0x23, 0x2B);
    t.hover       = Rgb(0x1D, 0x23, 0x2B);
    t.sel         = Rgb(0x1F, 0x2A, 0x38);   // surface tinted toward the accent
    t.stroke      = Rgb(0x3B, 0x9B, 0xE6);
    t.text        = Rgb(0xE8, 0xEB, 0xEF);   // --text
    t.textDim     = Rgb(0x9A, 0xA4, 0xB0);   // --text-dim
    t.accent      = Rgb(0x3B, 0x9B, 0xE6);   // --accent
    t.chipText    = Rgb(0x0B, 0x14, 0x20);   // --accent-text
    t.error       = Rgb(0xF0, 0x71, 0x78);   // --danger (dark: guide gives none)
    t.chipIdle    = Rgb(0x17, 0x1B, 0x21);
    t.scrollbar   = Rgb(0x66, 0x72, 0x7F);
    t.sep         = Rgb(0x26, 0x2C, 0x34);   // --border
    t.placeholder = Rgb(0x9A, 0xA4, 0xB0);
  } else {
    t.bg          = Rgb(0xFF, 0xFF, 0xFF);   // --bg
    t.surface     = Rgb(0xF6, 0xF7, 0xF8);   // --surface
    t.elevated    = Rgb(0xED, 0xEF, 0xF2);
    t.hover       = Rgb(0xED, 0xEF, 0xF2);
    t.sel         = Rgb(0xE6, 0xF0, 0xF9);   // surface tinted toward the accent
    t.stroke      = Rgb(0x0B, 0x6C, 0xB5);
    t.text        = Rgb(0x11, 0x14, 0x18);   // --text
    t.textDim     = Rgb(0x5C, 0x65, 0x70);   // --text-dim
    // The guide's #0d7fd0 is only 4.2:1 against white, below its own 4.5:1
    // rule for text/labels; this slightly deeper blue passes (5.5:1).
    t.accent      = Rgb(0x0B, 0x6C, 0xB5);
    t.chipText    = Rgb(0xFF, 0xFF, 0xFF);   // --accent-text
    t.error       = Rgb(0xC6, 0x28, 0x28);   // --danger
    t.chipIdle    = Rgb(0xF6, 0xF7, 0xF8);
    t.scrollbar   = Rgb(0x8A, 0x94, 0xA0);
    t.sep         = Rgb(0xE1, 0xE4, 0xE8);   // --border
    t.placeholder = Rgb(0x5C, 0x65, 0x70);
  }
  return t;
}

// `px` is the CSS-style pixel size at 96 dpi (the guide's type scale is in px).
static HFONT MakeFont(const wchar_t* face, int px, int weight, int dpi, bool italic = false) {
  return CreateFontW(-MulDiv(px, dpi, 96), 0, 0, 0, weight, italic ? TRUE : FALSE, FALSE,
                     FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                     CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

static bool GlyphAvailable(const wchar_t* face, wchar_t ch) {
  HFONT f = MakeFont(face, 14, FW_NORMAL, 96);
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
  // the user's "Size" setting scales the whole UI on top of the system DPI
  // (S(), fonts and the window sizes all derive from `dpi`)
  dpi = (int)MulDiv((int)dpiX, Settings::I().uiScale, 100);

  th = BuildTheme(themeMode);

  auto del = [](HFONT& f) {
    if (f) { DeleteObject(f); f = nullptr; }
  };
  del(hUi);
  del(hUiBold);
  del(hUiSmall);
  del(hTitle);
  del(hIcon);

  // Guide type scale: --text-sm 15px for content, --text-xs 13px for metadata;
  // weights 400 and 600 only. One family (Segoe UI) — no monospace.
  hUi = MakeFont(L"Segoe UI", 15, FW_NORMAL, dpi);
  hUiBold = MakeFont(L"Segoe UI", 15, FW_SEMIBOLD, dpi);
  hUiSmall = MakeFont(L"Segoe UI", 13, FW_NORMAL, dpi);
  hTitle = MakeFont(L"Segoe UI", 22, FW_SEMIBOLD, dpi);  // --text-lg, welcome tutorial
  // Icon glyphs: prefer Segoe Fluent Icons (Win11), fall back to Segoe MDL2 Assets (Win10).
  const wchar_t* iconFace =
      GlyphAvailable(L"Segoe Fluent Icons", (wchar_t)GLYPH_SEARCH) ? L"Segoe Fluent Icons"
                                                                   : L"Segoe MDL2 Assets";
  hIcon = MakeFont(iconFace, 16, FW_NORMAL, dpi);

  // Geometry on the guide's 4 px grid; radius 6 (controls) and 12 (cards).
  bool compact = Settings::I().compactRows;
  rowH = compact ? S(52) : S(64);
  pad = S(12);
  searchH = S(40);
  chipsH = S(32);
  footerH = S(32);
  headerH = S(44);
  thumb = S(40);
  rad = S(6);
  radCard = S(12);
  // popup size: the default, or what the user last dragged it to (stored unscaled)
  width = S(Settings::I().popupW > 0 ? Settings::I().popupW : 440);
  height = S(Settings::I().popupH > 0 ? Settings::I().popupH : 560);
}

}  // namespace cv
