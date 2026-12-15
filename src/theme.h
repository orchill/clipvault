// theme.h — design tokens: palette, fonts and DPI-scaled metrics.
//
// Follows the "AI for Designers" starter tokens (griffinwooldridge.com/guide):
// one accent used only for primary actions and the current selection, borders
// instead of shadows, 6 px control / 12 px card radius, a 4 px spacing grid,
// two font weights (400/600), text never dimmer than `textDim` (4.5:1).
// The complete palette lives here — no hardcoded colors in rendering code.
#pragma once
#include "util.h"

namespace cv {

struct Theme {
  bool dark = true;
  COLORREF bg = 0;          // window background
  COLORREF surface = 0;     // panels: search box, header, buttons
  COLORREF elevated = 0;    // raised panels
  COLORREF hover = 0;       // hovered row
  COLORREF sel = 0;         // selected row fill
  COLORREF stroke = 0;      // selected row border (accent, may be softened)
  COLORREF text = 0;        // primary text
  COLORREF textDim = 0;     // secondary text (the dimmest allowed for words)
  COLORREF accent = 0;      // the one accent: primary actions + selection
  COLORREF chipText = 0;    // label color on accent fill (accent-text)
  COLORREF error = 0;       // destructive / error indicator (danger)
  COLORREF chipIdle = 0;    // idle filter chip fill
  COLORREF scrollbar = 0;   // scrollbar thumb
  COLORREF sep = 0;         // 1px borders and separators
  COLORREF placeholder = 0; // search cue / empty glyphs
  int ringW = 2;            // px width of the resting rings (search field, selected row)
};

struct UiCtx {
  int dpi = 96;
  Theme th;
  HFONT hUi = nullptr;       // body text: Segoe UI 15 px / 400
  HFONT hUiBold = nullptr;   // 15 px / 600
  HFONT hUiSmall = nullptr;  // metadata, labels, footer: 13 px / 400
  HFONT hTitle = nullptr;    // 22 px / 600, tutorial headings
  HFONT hIcon = nullptr;     // Segoe Fluent Icons / MDL2 glyphs
  int rowH = 0;              // px
  int pad = 0;               // outer padding
  int searchH = 0;
  int chipsH = 0;
  int footerH = 0;
  int headerH = 0;           // app header strip
  int thumb = 0;             // thumbnail box px
  int rad = 0;               // control radius (6 dip)
  int radCard = 0;           // card / panel radius (12 dip)
  int width = 0;             // popup default width
  int height = 0;

  void ApplyDpi(HWND hwnd, int themeMode);
  int S(int dip) const { return MulDiv(dip, dpi, 96); }
};

// icon glyph codepoints (Segoe Fluent Icons / Segoe MDL2 Assets)
enum IconGlyph {
  GLYPH_SEARCH = 0xE721,
  GLYPH_PIN = 0xE718,
  GLYPH_UNPIN = 0xE77A,
  GLYPH_DELETE = 0xE74D,
  GLYPH_GEAR = 0xE713,
  GLYPH_DOC = 0xE8A5,
  GLYPH_PICTURE = 0xE8B9,
  GLYPH_CODE = 0xE943,
  GLYPH_FOLDER = 0xE8B7,
  GLYPH_COPY = 0xE8C8,
  GLYPH_EMOJI = 0xE76E,
  GLYPH_HISTORY = 0xE81C,
  GLYPH_PAUSE = 0xE769,
  GLYPH_CLEAR = 0xE894,
};

COLORREF Mix(COLORREF a, COLORREF b, int pctB);  // blend for pseudo-alpha on GDI fills

// WCAG 2.x relative-luminance contrast ratio (1.0 .. 21.0). Used by the test
// suite to keep both themes readable; exposed for theme work generally.
double ContrastRatio(COLORREF a, COLORREF b);

// Builds the complete palette for a theme mode (Settings::themeMode).
Theme BuildTheme(int themeMode);

}  // namespace cv
