#include "settings_internal.h"

namespace cv {
namespace sui {

void DrawSwatch(Gdiplus::Graphics& gr, const RECT& c, int mode, const Theme& cur) {
  int w = c.right - c.left, h = c.bottom - c.top;
  if (mode == (int)ThemeMode::System) {
    Theme d = BuildTheme((int)ThemeMode::Dark), l = BuildTheme((int)ThemeMode::Light);
    Gdiplus::SolidBrush bl(Gc(d.bg)), br(Gc(l.bg));
    gr.FillPie(&bl, (int)c.left, (int)c.top, w, h, 90, 180);
    gr.FillPie(&br, (int)c.left, (int)c.top, w, h, 270, 180);
  } else {
    Theme t = BuildTheme(mode);

    COLORREF col = mode == (int)ThemeMode::Dark || mode == (int)ThemeMode::Light ? t.bg : t.accent;
    Gdiplus::SolidBrush b(Gc(col));
    gr.FillEllipse(&b, (int)c.left, (int)c.top, w, h);
  }
  Gdiplus::Pen edge(Gc(cur.scrollbar), 1.0f);
  gr.DrawEllipse(&edge, (int)c.left, (int)c.top, w - 1, h - 1);
}

void PaintControl(HDC dc, Gdiplus::Graphics& gr, int i) {
  UiCtx& u = U();
  Theme& t = u.th;
  Control& c = g.c[i];
  bool hov = g.hover == i;
  bool focused = g.focus == i && g.kbdFocus && GetFocus() == g.hwnd;
  const int rad = u.rad;

  if (!c.label.empty() && c.kind != Kind::Button && c.kind != Kind::Link) {
    Txt(dc, u.hUi, t.text, c.labelR, c.label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  }

  switch (c.kind) {
    case Kind::Toggle: {
      bool on = c.get() != 0;
      RECT r = c.r;
      int rr = (r.bottom - r.top) / 2;
      FillRR(gr, r, rr, on ? t.accent : t.surface);
      if (!on) StrokeRR(gr, r, rr, t.scrollbar, 1);
      int kd = (r.bottom - r.top) - S(8);
      int kx = on ? r.right - S(4) - kd : r.left + S(4);
      Gdiplus::SolidBrush kb(Gc(on ? t.chipText : t.textDim));
      gr.FillEllipse(&kb, kx, (int)r.top + S(4), kd, kd);
      if (focused) StrokeRR(gr, Grow(r, S(3)), rr + S(3), t.accent, 2);
      break;
    }
    case Kind::Swatch: {
      int cur = c.get();
      int shown = hov && g.hoverSub >= 0 ? g.hoverSub : cur;
      Txt(dc, u.hUi, t.textDim, c.nameR, c.opts[shown], DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
      for (int k = 0; k < (int)c.sub.size(); k++) {
        RECT s = c.sub[k];
        DrawSwatch(gr, s, kThemes[k].mode, t);
        if (k == cur) {
          Gdiplus::Pen sel(Gc(t.text), 2.0f);
          RECT o = Grow(s, S(4));
          gr.DrawEllipse(&sel, (int)o.left + 1, (int)o.top + 1, (int)(o.right - o.left) - 2, (int)(o.bottom - o.top) - 2);
        }
        if (focused && k == cur) {
          Gdiplus::Pen f(Gc(t.accent), 2.0f);
          RECT o = Grow(s, S(8));
          gr.DrawEllipse(&f, (int)o.left + 1, (int)o.top + 1, (int)(o.right - o.left) - 2, (int)(o.bottom - o.top) - 2);
        }
      }
      break;
    }
    case Kind::Segment: {
      FillRR(gr, c.r, rad, t.surface);
      StrokeRR(gr, c.r, rad, t.sep, 1);
      int cur = c.get();
      for (size_t k = 0; k < c.sub.size(); k++) {
        bool sel = (int)k == cur;
        bool h = hov && g.hoverSub == (int)k;
        int cr = rad > 2 ? rad - 2 : rad;
        if (sel) FillRR(gr, c.sub[k], cr, t.sel);
        else if (h) FillRR(gr, c.sub[k], cr, t.hover);
        Txt(dc, sel ? u.hUiBold : u.hUi, sel ? t.accent : t.textDim, c.sub[k], c.opts[k],
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      }
      if (focused) StrokeRR(gr, Grow(c.r, S(2)), rad + S(2), t.accent, 2);
      break;
    }
    case Kind::Button: {
      FillRR(gr, c.r, rad, hov ? t.hover : t.surface);
      StrokeRR(gr, c.r, rad, t.sep, 1);
      Txt(dc, u.hUi, t.text, c.r, c.label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      if (focused) StrokeRR(gr, Grow(c.r, S(2)), rad + S(2), t.accent, 2);
      break;
    }
    case Kind::Link: {
      Txt(dc, u.hUi, t.accent, c.r, c.label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
      if (hov) {
        Gdiplus::Pen pen(Gc(t.accent), 1.0f);
        gr.DrawLine(&pen, (int)c.r.left, (int)(c.r.bottom - S(4)), (int)c.r.right,
                    (int)(c.r.bottom - S(4)));
      }
      if (focused) StrokeRR(gr, Grow(c.r, S(4)), rad, t.accent, 2);
      break;
    }
    case Kind::Hotkey: {
      Settings& s = Settings::I();
      FillRR(gr, c.r, rad, hov && !g.capturing ? t.hover : t.surface);
      StrokeRR(gr, c.r, rad, g.capturing ? t.accent : t.sep, g.capturing ? 2 : 1);
      std::wstring txt = g.capturing ? L"Press keys…  (Esc cancels)"
                                     : HotkeyToString(s.hotkeyMods, s.hotkeyVk);
      Txt(dc, g.capturing ? u.hUiSmall : u.hUi, g.capturing ? t.accent : t.text, c.r, txt,
          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      if (focused && !g.capturing) StrokeRR(gr, Grow(c.r, S(2)), rad + S(2), t.accent, 2);
      break;
    }
    case Kind::Edit: {
      FillRR(gr, c.r, rad, t.surface);
      bool editFocus = GetFocus() == g.edit;
      StrokeRR(gr, c.r, rad, editFocus ? t.accent : t.sep, editFocus ? 2 : 1);
      break;
    }
  }
}

void Paint(HWND hwnd) {
  UiCtx& u = U();
  Theme& t = u.th;
  PAINTSTRUCT ps;
  HDC wdc = BeginPaint(hwnd, &ps);
  RECT rc;
  GetClientRect(hwnd, &rc);
  HDC dc = CreateCompatibleDC(wdc);
  HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
  HGDIOBJ oldBmp = SelectObject(dc, bmp);

  HBRUSH bg = CreateSolidBrush(t.bg);
  FillRect(dc, &rc, bg);
  DeleteObject(bg);

  {
    Gdiplus::Graphics gr(dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    for (auto& tb : g.texts) {
      if (tb.heading)
        Txt(dc, u.hUiBold, t.textDim, tb.r, tb.text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      else
        Txt(dc, u.hUiSmall, t.textDim, tb.r, tb.text, DT_LEFT | DT_TOP | DT_WORDBREAK);
    }
    if (!g.status.empty())
      Txt(dc, u.hUiSmall, t.error, g.rcStatus, g.status, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    for (int i = 0; i < (int)g.c.size(); i++) PaintControl(dc, gr, i);

    Gdiplus::SolidBrush line(Gc(t.sep));
    gr.FillRectangle(&line, g.rcFooterLine.left, g.rcFooterLine.top,
                     g.rcFooterLine.right - g.rcFooterLine.left, 1);
    Txt(dc, u.hUiSmall, t.textDim, g.rcVersion, kVersionText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
  }

  BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(dc, oldBmp);
  DeleteObject(bmp);
  DeleteDC(dc);
  EndPaint(hwnd, &ps);
}

void Redraw() {
  if (g.hwnd) InvalidateRect(g.hwnd, nullptr, FALSE);
}

}  // namespace sui
}  // namespace cv
