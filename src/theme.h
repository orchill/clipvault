#pragma once
#include "util.h"

namespace cv {

struct Theme {
  bool dark = true;
  COLORREF bg = 0;
  COLORREF surface = 0;
  COLORREF elevated = 0;
  COLORREF hover = 0;
  COLORREF sel = 0;
  COLORREF stroke = 0;
  COLORREF text = 0;
  COLORREF textDim = 0;
  COLORREF accent = 0;
  COLORREF chipText = 0;
  COLORREF error = 0;
  COLORREF chipIdle = 0;
  COLORREF scrollbar = 0;
  COLORREF sep = 0;
  COLORREF placeholder = 0;
  int ringW = 2;
};

struct UiCtx {
  int dpi = 96;
  Theme th;
  HFONT hUi = nullptr;
  HFONT hUiBold = nullptr;
  HFONT hUiSmall = nullptr;
  HFONT hTitle = nullptr;
  HFONT hIcon = nullptr;
  int rowH = 0;
  int pad = 0;
  int searchH = 0;
  int chipsH = 0;
  int footerH = 0;
  int headerH = 0;
  int rad = 0;
  int radCard = 0;
  int width = 0;
  int height = 0;

  void ApplyDpi(HWND hwnd, int themeMode);
  int S(int dip) const { return MulDiv(dip, dpi, 96); }
};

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
  GLYPH_HISTORY = 0xE81C,
};

COLORREF Mix(COLORREF a, COLORREF b, int pctB);

double ContrastRatio(COLORREF a, COLORREF b);

Theme BuildTheme(int themeMode);

}
