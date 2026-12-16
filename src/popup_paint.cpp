// popup_paint.cpp — drawing the popup and hit-testing its rows.
#include "popup_internal.h"
#include "sensitive.h"

#include <windowsx.h>

namespace cv {
namespace popup {

namespace {

bool RowIsHiddenImpl(const Item& it) {
  if (it.type == ItemType::Image || it.type == ItemType::Files) return false;
  if (it.hideRow < 0) const_cast<Item&>(it).hideRow = LooksSensitive(it.text, false) ? 1 : 0;
  return it.hideRow == 1;
}

// first line of text, control chars flattened (emoji/surrogates preserved as-is)
wstring PreviewText(const Item& it) {
  if (it.type == ItemType::Image) {
    wchar_t buf[96];
    swprintf(buf, 96, L"Image %d×%d", it.imgW, it.imgH);
    return buf;
  }
  wstring out;
  out.reserve(it.text.size() < 512 ? it.text.size() : 512);
  for (wchar_t c : it.text) {
    if (c == L'\r') continue;
    if (c == L'\n' || c == L'\t') c = L' ';
    out += c;
    if (out.size() >= 512) break;
  }
  return out;
}

wstring MetaText(const Item& it) {
  wstring m;
  if (it.type != ItemType::Text) m += ItemTypeName(it.type);
  if (!it.srcApp.empty()) {
    if (!m.empty()) m += L" · ";
    m += it.srcApp;
  }
  if (!m.empty()) m += L" · ";
  m += RelativeTime(it.ts);
  m += L" · ";
  m += FormatBytes(it.DisplaySize());
  return m;
}

wchar_t TypeGlyph(const Item& it) {
  switch (it.type) {
    case ItemType::Image: return (wchar_t)GLYPH_PICTURE;
    case ItemType::Html: return (wchar_t)GLYPH_CODE;
    case ItemType::Files: return (wchar_t)GLYPH_FOLDER;
    case ItemType::Rtf: return (wchar_t)GLYPH_DOC;
    default: return (wchar_t)GLYPH_DOC;
  }
}

// ---------------- painting ----------------
void DrawGlyph(HDC dc, int x, int y, int w, int h, wchar_t glyph, COLORREF color, HFONT font) {
  HFONT old = (HFONT)SelectObject(dc, font);
  SetTextColor(dc, color);
  RECT rc = {x, y, x + w, y + h};
  DrawTextW(dc, &glyph, 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dc, old);
}

void DrawRow(HDC dc, Gdiplus::Graphics& g, PopupState& s, int idx, const RECT& rcRow) {
  App& a = A();
  UiCtx& u = a.ui;
  Item* it = s.view[idx];
  Theme& t = u.th;

  bool selected = idx == s.sel;
  bool hovered = idx == s.hover;
  RECT card = {rcRow.left + u.S(8), rcRow.top + u.S(2), rcRow.right - u.S(8),
               rcRow.bottom - u.S(2)};
  if (selected || hovered) {
    // flat row: tinted fill; the selected row also gets the 2 px accent ring
    // (the guide's focus ring) so keyboard position is never color-only
    auto path = RoundPath(card.left, card.top, card.right - card.left,
                          card.bottom - card.top, u.rad);
    Gdiplus::SolidBrush b(Gcol(selected ? t.sel : t.hover));
    g.FillPath(&b, path.get());
    if (selected) {
      int in = t.ringW / 2;  // keeps the ring inside the card for any width
      auto ring = RoundPath(card.left + in, card.top + in, card.right - card.left - 2 * in,
                            card.bottom - card.top - 2 * in, u.rad);
      Gdiplus::Pen p(Gcol(t.stroke), (Gdiplus::REAL)t.ringW);
      g.DrawPath(&p, ring.get());
    }
  }

  // icon / thumbnail box
  int box = u.S(36);
  int bx = card.left + u.S(8);
  int by = rcRow.top + ((rcRow.bottom - rcRow.top) - box) / 2;
  if (it->type == ItemType::Image && it->thumb) {
    auto clip = RoundPath(bx, by, box, box, u.rad);
    Gdiplus::Region rgn(clip.get());
    g.SetClip(&rgn);
    g.DrawImage((Gdiplus::Bitmap*)it->thumb.get(), bx, by, box, box);
    g.ResetClip();
    Gdiplus::Pen pen(Gcol(t.sep));
    g.DrawRectangle(&pen, bx, by, box, box);
  } else {
    DrawGlyph(dc, bx, by, box, box, TypeGlyph(*it), t.textDim, u.hIcon);
  }

  // text block: body font for content, small font for metadata
  int tx = bx + box + u.S(12);
  int tw = card.right - tx - u.S(72);  // room for pin/delete buttons
  COLORREF lineColor = t.text;

  // two lines (20 px body + 16 px metadata) centered in the row
  int blockTop = rcRow.top + ((rcRow.bottom - rcRow.top) - u.S(36)) / 2;
  RECT rcLine1 = {tx, blockTop, tx + tw, blockTop + u.S(20)};
  RECT rcLine2 = {tx, blockTop + u.S(20), tx + tw, blockTop + u.S(36)};

  HFONT old = (HFONT)SelectObject(dc, u.hUi);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, lineColor);
  wstring p1 = RowIsHiddenImpl(*it) ? wstring(L"••••••••••••") : PreviewText(*it);
  if (p1.empty()) p1 = L"(empty)";
  DrawTextW(dc, p1.c_str(), (int)p1.size(), &rcLine1,
            DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE | DT_NOPREFIX);

  SelectObject(dc, u.hUiSmall);
  SetTextColor(dc, t.textDim);  // never dimmer than text-dim: 4.5:1 on every row fill
  wstring p2 = MetaText(*it);
  DrawTextW(dc, p2.c_str(), (int)p2.size(), &rcLine2,
            DT_LEFT | DT_END_ELLIPSIS | DT_SINGLELINE | DT_NOPREFIX);
  SelectObject(dc, old);

  // right-side buttons: pin (accent when pinned), delete (hover only, error color)
  int btn = u.S(28);
  int delX = card.right - u.S(8) - btn;
  int pinX = delX - btn - u.S(4);
  int btnY = rcRow.top + ((rcRow.bottom - rcRow.top) - btn) / 2;
  bool showButtons = hovered && idx == s.hover;
  if (it->pinned || showButtons) {
    DrawGlyph(dc, pinX, btnY, btn, btn, it->pinned ? (wchar_t)GLYPH_PIN : (wchar_t)GLYPH_UNPIN,
              it->pinned ? t.accent : t.textDim, u.hIcon);
  }
  if (showButtons) {
    COLORREF delColor = s.hoverBtn == 2 ? t.error : t.textDim;
    DrawGlyph(dc, delX, btnY, btn, btn, (wchar_t)GLYPH_DELETE, delColor, u.hIcon);
  }
}

}  // namespace

bool RowIsHidden(const Item& it) { return RowIsHiddenImpl(it); }

void Paint(HWND hwnd) {
  App& a = A();
  PopupState& s = *S();
  UiCtx& u = a.ui;
  Theme& t = u.th;
  PAINTSTRUCT ps;
  HDC wdc = BeginPaint(hwnd, &ps);
  RECT rc;
  GetClientRect(hwnd, &rc);
  int w = rc.right, h = rc.bottom;

  HDC dc = CreateCompatibleDC(wdc);
  HBITMAP bmp = CreateCompatibleBitmap(wdc, w, h);
  HGDIOBJ oldBmp = SelectObject(dc, bmp);

  // cached background brush (recreated only when the theme changes)
  static HBRUSH bgBrush = nullptr;
  static COLORREF bgFrom = 0;
  if (!bgBrush || bgFrom != t.bg) {
    if (bgBrush) DeleteObject(bgBrush);
    bgBrush = CreateSolidBrush(t.bg);
    bgFrom = t.bg;
  }
  FillRect(dc, &rc, bgBrush);
  SetBkMode(dc, TRANSPARENT);

  Gdiplus::Graphics g(dc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

  // outer 1px window border (borders, not shadows)
  Gdiplus::Pen framePen(Gcol(t.sep), 1.0f);
  g.DrawRectangle(&framePen, 0, 0, w - 1, h - 1);

  // header strip: name, monitoring status, gear, close
  {
    Gdiplus::SolidBrush headBrush(Gcol(t.surface));
    g.FillRectangle(&headBrush, 0, 0, w, s.rcHeader.bottom - 1);
    g.DrawLine(&framePen, 0, s.rcHeader.bottom - 1, w, s.rcHeader.bottom - 1);

    HFONT old = (HFONT)SelectObject(dc, u.hUiBold);
    SetTextColor(dc, t.text);
    const wchar_t* appName = L"ClipVault";
    SIZE nameSz;
    GetTextExtentPoint32W(dc, appName, 9, &nameSz);
    RECT rcName = {u.pad, 0, u.pad + nameSz.cx + u.S(4), s.rcHeader.bottom};
    DrawTextW(dc, appName, -1, &rcName, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    // monitoring status is words, never color alone
    SelectObject(dc, u.hUiSmall);
    const wchar_t* status = Settings::I().pauseMonitoring ? L"Paused" : L"Live";
    SetTextColor(dc, Settings::I().pauseMonitoring ? t.error : t.textDim);
    RECT rcStatus = {rcName.right + u.S(8), 0, rcName.right + u.S(120), s.rcHeader.bottom};
    DrawTextW(dc, status, -1, &rcStatus, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
    DrawGlyph(dc, s.rcGear.left, s.rcGear.top, s.rcGear.right - s.rcGear.left,
              s.rcGear.bottom - s.rcGear.top, (wchar_t)GLYPH_GEAR, t.textDim, u.hIcon);
    DrawGlyph(dc, s.rcClose.left, s.rcClose.top, s.rcClose.right - s.rcClose.left,
              s.rcClose.bottom - s.rcClose.top, (wchar_t)0xE8BB /*ChromeClose*/, t.textDim,
              u.hIcon);
  }

  // search panel: the field always has focus while the popup is open, so it
  // carries the guide's 2 px accent focus ring; clear button when active
  {
    auto searchPath = RoundPath(s.rcSearch.left, s.rcSearch.top,
                                s.rcSearch.right - s.rcSearch.left,
                                s.rcSearch.bottom - s.rcSearch.top, u.rad);
    Gdiplus::SolidBrush searchBrush(Gcol(t.surface));
    g.FillPath(&searchBrush, searchPath.get());
    int rin = t.ringW / 2;
    auto ringPath = RoundPath(s.rcSearch.left + rin, s.rcSearch.top + rin,
                              s.rcSearch.right - s.rcSearch.left - 2 * rin,
                              s.rcSearch.bottom - s.rcSearch.top - 2 * rin, u.rad);
    Gdiplus::Pen searchPen(Gcol(t.accent), (Gdiplus::REAL)t.ringW);
    g.DrawPath(&searchPen, ringPath.get());
    DrawGlyph(dc, s.rcSearch.left, s.rcSearch.top, u.S(36),
              s.rcSearch.bottom - s.rcSearch.top, (wchar_t)GLYPH_SEARCH, t.placeholder, u.hIcon);
    if (!s.search.empty()) {
      // clear-search button (top right of the search panel)
      int bx = s.rcSearch.right - u.S(32);
      int by = s.rcSearch.top + (s.rcSearch.bottom - s.rcSearch.top - u.S(24)) / 2;
      DrawGlyph(dc, bx, by, u.S(24), u.S(24), (wchar_t)0xE8BB, t.textDim, u.hIcon);
    }
  }

  // filter chips: active = accent fill with accent-text label
  {
    static const wchar_t* const labels[4] = {L"All", L"Text", L"Images", L"Pinned"};
    for (int k = 0; k < 4; k++) {
      const RECT& cr = s.rcChip[k];
      bool active = k == s.chip;
      auto chipPath = RoundPath(cr.left, cr.top, cr.right - cr.left, cr.bottom - cr.top, u.rad);
      Gdiplus::SolidBrush chipBrush(Gcol(active ? t.accent : t.chipIdle));
      g.FillPath(&chipBrush, chipPath.get());
      Gdiplus::Pen chipPen(Gcol(active ? t.accent : t.sep), 1.0f);
      g.DrawPath(&chipPen, chipPath.get());
      HFONT of = (HFONT)SelectObject(dc, active ? u.hUiBold : u.hUi);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, active ? t.chipText : t.textDim);
      RECT rcTxt = cr;
      DrawTextW(dc, labels[k], -1, &rcTxt, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      SelectObject(dc, of);
    }
  }

  // rows (virtual: only the visible window is drawn)
  if (s.view.empty()) {
    // compact empty states
    const wchar_t* title;
    const wchar_t* sub = L"";
    if (!s.searchLower.empty()) {
      title = L"No matches";
      sub = L"Try a different search.";
    } else if (a.history.TotalCount() == 0) {
      title = L"No clipboard history yet";
      sub = L"Copy something and it will show up here.";
    } else {
      title = L"Nothing here";
      sub = L"No entries match this filter.";
    }
    DrawGlyph(dc, 0, s.rcList.top + (s.rcList.bottom - s.rcList.top) / 2 - u.S(52), w, u.S(40),
              (wchar_t)GLYPH_HISTORY, t.scrollbar, u.hIcon);
    HFONT old = (HFONT)SelectObject(dc, u.hUiBold);
    SetTextColor(dc, t.textDim);
    RECT rc1 = {0, s.rcList.top + (s.rcList.bottom - s.rcList.top) / 2 - u.S(6), w,
                s.rcList.top + (s.rcList.bottom - s.rcList.top) / 2 + u.S(14)};
    DrawTextW(dc, title, -1, &rc1, DT_CENTER | DT_SINGLELINE);
    SelectObject(dc, u.hUiSmall);
    SetTextColor(dc, t.textDim);
    RECT rc2 = {0, rc1.bottom + u.S(4), w, rc1.bottom + u.S(24)};
    DrawTextW(dc, sub, -1, &rc2, DT_CENTER | DT_SINGLELINE);
    SelectObject(dc, old);
  } else {
    int first = s.scroll;
    int last = s.scroll + s.visibleRows + 1;  // +1: partial row peeks at the boundary
    if (last > (int)s.view.size()) last = (int)s.view.size();
    // clip to the list area: a partial row must not paint over the footer
    // (this overlap garbled the footer text in the original build)
    SaveDC(dc);
    IntersectClipRect(dc, s.rcList.left, s.rcList.top, s.rcList.right, s.rcList.bottom);
    for (int idx = first; idx < last; idx++) {
      RECT rcRow = {s.rcList.left, s.rcList.top + (idx - first) * s.rowH, s.rcList.right,
                    s.rcList.top + (idx - first + 1) * s.rowH};
      // separator between pinned and unpinned sections
      if (idx > 0 && s.view[idx]->pinned != s.view[idx - 1]->pinned) {
        Gdiplus::Pen pen(Gcol(t.sep));
        g.DrawLine(&pen, (Gdiplus::REAL)(rcRow.left + u.S(14)), (Gdiplus::REAL)rcRow.top,
                   (Gdiplus::REAL)(rcRow.right - u.S(14)), (Gdiplus::REAL)rcRow.top);
      }
      DrawRow(dc, g, s, idx, rcRow);
    }
    RestoreDC(dc, -1);

    // overlay scrollbar
    s.totalRowsPx = (int)s.view.size() * s.rowH;
    int listH = s.rcList.bottom - s.rcList.top;
    if (s.totalRowsPx > listH) {
      int track = listH - u.S(8);
      int thumbH = track * listH / s.totalRowsPx;
      if (thumbH < u.S(24)) thumbH = u.S(24);
      int maxScroll = MaxScroll(s);
      int ty = s.rcList.top + u.S(4);
      if (maxScroll > 0) ty += (track - thumbH) * s.scroll / maxScroll;
      FillRound(g, s.rcList.right - u.S(6), ty, u.S(4), thumbH, u.S(2), t.scrollbar, 150);
    }
  }

  // footer: separator, shortcut hint / pause status, item counter
  {
    g.DrawLine(&framePen, 0, s.rcFooter.top, w, s.rcFooter.top);
    HFONT old = (HFONT)SelectObject(dc, u.hUiSmall);
    Settings& st = Settings::I();
    const wchar_t* hint = st.pauseMonitoring
                              ? L"Monitoring paused \x2014 new copies are not recorded"
                              : L"Enter paste \xB7 Del delete \xB7 Ctrl+P pin \xB7 Esc close";
    SetTextColor(dc, st.pauseMonitoring ? t.error : t.textDim);
    RECT rcH = {u.pad, s.rcFooter.top, s.rcGear.left - u.S(8), s.rcFooter.bottom};
    DrawTextW(dc, hint, -1, &rcH, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    wchar_t count[32];
    swprintf(count, 32, L"%d/%d", (int)s.view.size(), (int)a.history.TotalCount());
    SetTextColor(dc, t.textDim);
    RECT rcC = {s.rcClose.left - u.S(120), s.rcFooter.top, s.rcClose.right - u.S(4),
                s.rcFooter.bottom};
    DrawTextW(dc, count, -1, &rcC, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
  }

  BitBlt(wdc, 0, 0, w, h, dc, 0, 0, SRCCOPY);
  SelectObject(dc, oldBmp);
  DeleteObject(bmp);
  DeleteDC(dc);
  EndPaint(hwnd, &ps);
}

// ---------------- hit testing ----------------
int RowAtY(PopupState& s, int y) {
  if (y < s.rcList.top || y >= s.rcList.bottom) return -1;
  int idx = s.scroll + (y - s.rcList.top) / s.rowH;
  if (idx >= (int)s.view.size()) return -1;
  return idx;
}

RECT RowRect(PopupState& s, int idx) {
  int y = s.rcList.top + (idx - s.scroll) * s.rowH;
  return {s.rcList.left, y, s.rcList.right, y + s.rowH};
}

int PinBtnRect(PopupState& s, int idx, RECT* out) {
  RECT rcRow = RowRect(s, idx);
  UiCtx& u = A().ui;
  int btn = u.S(28);
  int delX = rcRow.right - u.S(16) - btn;  // card inset + inner pad, matches DrawRow
  int pinX = delX - btn - u.S(4);
  int btnY = rcRow.top + ((rcRow.bottom - rcRow.top) - btn) / 2;
  *out = {pinX, btnY, pinX + btn, btnY + btn};
  return 1;
}

int DelBtnRect(PopupState& s, int idx, RECT* out) {
  RECT rcRow = RowRect(s, idx);
  UiCtx& u = A().ui;
  int btn = u.S(28);
  int delX = rcRow.right - u.S(16) - btn;
  int btnY = rcRow.top + ((rcRow.bottom - rcRow.top) - btn) / 2;
  *out = {delX, btnY, delX + btn, btnY + btn};
  return 1;
}

bool InRect(const RECT& r, int x, int y) {
  return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

}  // namespace popup
}  // namespace cv
