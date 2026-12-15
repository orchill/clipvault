// appicon.cpp — the tray / window icon, drawn from the current theme so it
// matches whatever theme is active. (The .ico embedded in the exe is the
// Rose version, used by Explorer and the installer.)
#include "app.h"
#include "ui_draw.h"

namespace cv {

namespace {
using namespace draw;

HICON Render(const Theme& t, int px) {
  Gdiplus::Bitmap bmp(px, px, PixelFormat32bppARGB);
  {
    Gdiplus::Graphics gr(&bmp);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr.Clear(Gdiplus::Color(0, 0, 0, 0));
    auto P = [&](float v) { return (int)(v * px / 100.0f + 0.5f); };
    auto box = [&](float l, float tp, float r, float b) { return RECT{P(l), P(tp), P(r), P(b)}; };

    if (t.dark) {
      // no tile: a light clipboard reads clearly on a dark taskbar or title bar
      FillRR(gr, box(14, 14, 86, 96), P(12), t.text);               // board
      FillRR(gr, box(34, 4, 66, 28), P(8), t.accent);               // clip
      FillRR(gr, box(28, 42, 72, 50), P(4), t.bg);                  // text lines
      FillRR(gr, box(28, 58, 72, 66), P(4), t.bg);
      FillRR(gr, box(28, 74, 54, 82), P(4), t.accent);
    } else {
      FillRR(gr, box(2, 2, 98, 98), P(22), t.bg);                   // tile
      if (px >= 24) StrokeRR(gr, box(2, 2, 98, 98), P(22), t.stroke, 1);
      FillRR(gr, box(22, 20, 78, 86), P(9), t.elevated);            // board
      FillRR(gr, box(36, 10, 64, 28), P(7), t.accent);              // clip
      FillRR(gr, box(32, 42, 68, 48), P(3), t.textDim);             // text lines
      FillRR(gr, box(32, 54, 68, 60), P(3), t.textDim);
      FillRR(gr, box(32, 66, 54, 72), P(3), t.accent);
    }
  }
  HICON h = nullptr;
  bmp.GetHICON(&h);
  return h;
}

}  // namespace

// Rebuilds the icons for the current theme and pushes them to the tray and every window.
void App::RefreshAppIcon() {
  Theme t = BuildTheme(Settings::I().themeMode);
  HICON big = Render(t, GetSystemMetrics(SM_CXICON));
  HICON sm = Render(t, GetSystemMetrics(SM_CXSMICON));
  if (!big || !sm) {
    if (big) DestroyIcon(big);
    if (sm) DestroyIcon(sm);
    return;
  }
  HICON oldBig = hIconApp, oldSmall = hIconSmall;
  hIconApp = big;
  hIconSmall = sm;

  struct Ctx { HICON big, sm; } c{big, sm};
  EnumThreadWindows(GetCurrentThreadId(), [](HWND w, LPARAM l) -> BOOL {
    Ctx* c = (Ctx*)l;
    SendMessageW(w, WM_SETICON, ICON_BIG, (LPARAM)c->big);
    SendMessageW(w, WM_SETICON, ICON_SMALL, (LPARAM)c->sm);
    return TRUE;
  }, (LPARAM)&c);

  if (hwndMain) UpdateTray();
  if (oldBig) DestroyIcon(oldBig);
  if (oldSmall) DestroyIcon(oldSmall);
}

}  // namespace cv
