#include "popup.h"
#include "popup_internal.h"
#include "settings_window.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shellapi.h>

namespace cv {

namespace popup {

PopupState* S() {
  if (!A().popup) A().popup = new PopupState();
  return (PopupState*)A().popup;
}

// ---------------- layout ----------------
void Layout(HWND hwnd) {
  App& a = A();
  PopupState& s = *S();
  UiCtx& u = a.ui;
  RECT rc;
  GetClientRect(hwnd, &rc);
  int w = rc.right, h = rc.bottom;

  s.rowH = u.rowH;
  s.rcHeader = {0, 0, w, u.headerH};
  s.rcClose = {w - u.pad - u.S(28), (u.headerH - u.S(28)) / 2, w - u.pad,
               (u.headerH + u.S(28)) / 2};
  s.rcGear = {s.rcClose.left - u.S(32), s.rcClose.top, s.rcClose.left - u.S(4),
              s.rcClose.bottom};
  s.rcSearch = {u.pad, u.headerH + u.S(8), w - u.pad, u.headerH + u.S(8) + u.searchH};
  int y = s.rcSearch.bottom + u.S(8);
  s.rcChips = {u.pad, y, w - u.pad, y + u.chipsH};
  y += u.chipsH + u.S(8);
  s.rcFooter = {0, h - u.footerH, w, h};
  s.rcList = {0, y, w, h - u.footerH};
  s.visibleRows = s.rowH ? (s.rcList.bottom - s.rcList.top) / s.rowH : 1;

  // filter chips: one set of rectangles used for both painting and clicking
  {
    static const wchar_t* const labels[4] = {L"All", L"Text", L"Images", L"Pinned"};
    HDC mdc = GetDC(hwnd);
    HFONT old = (HFONT)SelectObject(mdc, u.hUi);
    int cx = s.rcChips.left;
    for (int k = 0; k < 4; k++) {
      SIZE sz;
      GetTextExtentPoint32W(mdc, labels[k], (int)wcslen(labels[k]), &sz);
      int cw = sz.cx + u.S(24);
      s.rcChip[k] = {cx, s.rcChips.top, cx + cw, s.rcChips.bottom};
      cx += cw + u.S(8);
    }
    SelectObject(mdc, old);
    ReleaseDC(hwnd, mdc);
  }

  // search edit sits inside the search panel, right of the magnifier glyph
  int glyphW = u.S(36);
  int editH = u.S(24);
  MoveWindow(a.hwndEdit, s.rcSearch.left + glyphW, s.rcSearch.top + (u.searchH - editH) / 2,
             s.rcSearch.right - s.rcSearch.left - glyphW - u.S(36), editH, TRUE);
}

void EnsureVisible(PopupState& s) {
  if (s.sel < 0) s.sel = 0;
  if (s.sel >= (int)s.view.size()) s.sel = (int)s.view.size() - 1;
  if (s.sel < s.scroll) s.scroll = s.sel;
  if (s.sel >= s.scroll + s.visibleRows) s.scroll = s.sel - s.visibleRows + 1;
  int maxScroll = (int)s.view.size() - s.visibleRows;
  if (maxScroll < 0) maxScroll = 0;
  if (s.scroll > maxScroll) s.scroll = maxScroll;
  if (s.scroll < 0) s.scroll = 0;
}

void RebuildView() {
  App& a = A();
  PopupState& s = *S();
  HidePreview();  // view is about to change: rows shift under the cursor
  a.history.BuildView(s.searchLower, s.chip, s.view);
  EnsureVisible(s);
}

int MaxScroll(PopupState& s) {
  int m = (int)s.view.size() - s.visibleRows;
  return m < 0 ? 0 : m;
}

}  // namespace popup

using namespace popup;

namespace {

constexpr wchar_t kClass[] = L"ClipVaultPopup";

// context menu commands
enum { CM_ACTIVATE = 2001, CM_PIN = 2002, CM_DELETE = 2003, CM_COPY = 2004, CM_OPENIMAGE = 2005, CM_PLAIN = 2006 };

// ---------------- resizing (drag any edge or corner) ----------------
enum { EDGE_L = 1, EDGE_T = 2, EDGE_R = 4, EDGE_B = 8 };

// which edge(s) of the popup the client point (x, y) is on; 0 = not on an edge
int EdgeAt(HWND hwnd, int x, int y) {
  RECT rc;
  GetClientRect(hwnd, &rc);
  UiCtx& u = A().ui;
  int b = u.S(4), c = u.S(12);  // edge thickness, corner grab size
  int e = 0;
  if (x < b) e |= EDGE_L;
  else if (x >= rc.right - b) e |= EDGE_R;
  if (y < b) e |= EDGE_T;
  else if (y >= rc.bottom - b) e |= EDGE_B;
  if (!(e & (EDGE_L | EDGE_R)) && (y < c || y >= rc.bottom - c) && (e & (EDGE_T | EDGE_B))) {
    // along the top/bottom edge near a corner: grab the corner
    if (x < c) e |= EDGE_L;
    else if (x >= rc.right - c) e |= EDGE_R;
  }
  if (!(e & (EDGE_T | EDGE_B)) && (e & (EDGE_L | EDGE_R)) && (y < c || y >= rc.bottom - c))
    e |= (y < c) ? EDGE_T : EDGE_B;
  return e;
}

LPCWSTR EdgeCursor(int e) {
  if (e == (EDGE_L | EDGE_T) || e == (EDGE_R | EDGE_B)) return IDC_SIZENWSE;
  if (e == (EDGE_R | EDGE_T) || e == (EDGE_L | EDGE_B)) return IDC_SIZENESW;
  if (e & (EDGE_L | EDGE_R)) return IDC_SIZEWE;
  if (e & (EDGE_T | EDGE_B)) return IDC_SIZENS;
  return IDC_ARROW;
}

void DoResize(HWND hwnd, PopupState& s) {
  UiCtx& u = A().ui;
  POINT pt;
  GetCursorPos(&pt);
  int dx = pt.x - s.resizeStart.x, dy = pt.y - s.resizeStart.y;
  RECT r = s.resizeRect;
  if (s.resizeEdges & EDGE_L) r.left += dx;
  if (s.resizeEdges & EDGE_R) r.right += dx;
  if (s.resizeEdges & EDGE_T) r.top += dy;
  if (s.resizeEdges & EDGE_B) r.bottom += dy;

  // keep a usable size: at least 320 x 320 DIP, at most the monitor's work area
  HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(mon, &mi);
  int minW = u.S(320), minH = u.S(320);
  int maxW = mi.rcWork.right - mi.rcWork.left, maxH = mi.rcWork.bottom - mi.rcWork.top;
  if (r.right - r.left < minW) { if (s.resizeEdges & EDGE_L) r.left = r.right - minW; else r.right = r.left + minW; }
  if (r.bottom - r.top < minH) { if (s.resizeEdges & EDGE_T) r.top = r.bottom - minH; else r.bottom = r.top + minH; }
  if (r.right - r.left > maxW) { if (s.resizeEdges & EDGE_L) r.left = r.right - maxW; else r.right = r.left + maxW; }
  if (r.bottom - r.top > maxH) { if (s.resizeEdges & EDGE_T) r.top = r.bottom - maxH; else r.bottom = r.top + maxH; }
  SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
               SWP_NOZORDER | SWP_NOACTIVATE);
}

// the drag ended: remember the size (unscaled, so it follows the Size setting)
void FinishResize(HWND hwnd) {
  UiCtx& u = A().ui;
  RECT wr;
  GetWindowRect(hwnd, &wr);
  Settings& st = Settings::I();
  st.popupW = MulDiv(wr.right - wr.left, 96, u.dpi);
  st.popupH = MulDiv(wr.bottom - wr.top, 96, u.dpi);
  u.width = wr.right - wr.left;
  u.height = wr.bottom - wr.top;
  st.Save();
}

// popup height that fits the current result count (capped at the default)
int PopupDesiredHeight() {
  App& a = A();
  PopupState& s = *S();
  UiCtx& u = a.ui;
  int top = u.headerH + u.S(8) + u.searchH + u.S(8) + u.chipsH + u.S(8);
  int rows = (int)s.view.size();
  int maxList = u.height - top - u.footerH;
  int listH = rows ? rows * s.rowH + u.S(4) : u.S(112);
  if (listH > maxList) listH = maxList;
  return top + listH + u.footerH;
}

void PopupUpdateHeight(HWND hwnd) {
  RECT rc;
  GetClientRect(hwnd, &rc);
  int want = PopupDesiredHeight();
  if (rc.bottom != want) {
    RECT wr;
    GetWindowRect(hwnd, &wr);
    SetWindowPos(hwnd, nullptr, wr.left, wr.top, wr.right - wr.left, want,
                 SWP_NOZORDER | SWP_NOACTIVATE);
  }
}


// returns chip index or -1
int ChipAt(PopupState& s, int x, int y) {
  for (int k = 0; k < 4; k++)
    if (InRect(s.rcChip[k], x, y)) return k;
  return -1;
}

void InvalidateRow(HWND hwnd, PopupState& s, int idx) {
  if (idx < 0 || idx >= (int)s.view.size()) return;
  RECT rc = RowRect(s, idx);
  InvalidateRect(hwnd, &rc, FALSE);
}

void TrackHover(HWND hwnd) {
  PopupState& s = *S();
  if (!s.trackMouse) {
    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
    TrackMouseEvent(&tme);
    s.trackMouse = true;
  }
}

}  // namespace

// ---------------- edit subclass ----------------

static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  switch (m) {
    case WM_CHAR:
      if (w == L'	') return 0;  // Tab is the preview key, not text
      break;
    case WM_SYSKEYDOWN:
      // Alt+1 .. Alt+9 paste the first nine rows
      if (w >= '1' && w <= '9') {
        if (!(l & (1 << 30))) PopupActivateIndex((int)(w - '1'));
        return 0;
      }
      break;
    case WM_PAINT:
    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
      // Placeholder: drawn by us so it follows the theme (the built-in cue banner
      // is a fixed system grey that is hard to read on the dark themes).
      LRESULT r = DefSubclassProc(h, m, w, l);
      if (m == WM_PAINT && GetWindowTextLengthW(h) == 0) {
        if (HDC dc = GetDC(h)) {
          RECT rc;
          SendMessageW(h, EM_GETRECT, 0, (LPARAM)&rc);
          SetBkMode(dc, TRANSPARENT);
          SetTextColor(dc, A().ui.th.textDim);
          HGDIOBJ old = SelectObject(dc, A().ui.hUi);
          DrawTextW(dc, L"Search clipboard", -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
          SelectObject(dc, old);
          ReleaseDC(h, dc);
        }
      }
      if (m != WM_PAINT) InvalidateRect(h, nullptr, FALSE);
      return r;
    }
    case WM_KEYDOWN:
      switch (w) {
        case VK_UP: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Up, 0); return 0;
        case VK_DOWN: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Down, 0); return 0;
        case VK_PRIOR: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::PgUp, 0); return 0;
        case VK_NEXT: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::PgDn, 0); return 0;
        case VK_TAB:  // peek at the whole selected item
          TogglePreviewForSelection(GetParent(h));
          return 0;
        case VK_RETURN:
          PostMessageW(A().hwndMain, WM_APP_KEY,
                       (WPARAM)((GetKeyState(VK_SHIFT) & 0x8000) ? KeyCmd::EnterPlain : KeyCmd::Enter), 0);
          return 0;
        case VK_ESCAPE: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Esc, 0); return 0;
        case VK_DELETE:
          // empty search: Delete removes the selected history item; with
          // search text present it forward-deletes in the field like a
          // normal text editor (was previously swallowed entirely)
          if (GetWindowTextLengthW(h) == 0) {
            // Holding the key must not wipe the history: only a fresh press deletes
            // (bit 30 = key was already down, i.e. auto-repeat). Tapping is never limited.
            if (!(l & (1 << 30))) PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Delete, 0);
            return 0;
          }
          break;
        case 'P':
          if (GetKeyState(VK_CONTROL) & 0x8000) {
            PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Pin, 0);
            return 0;
          }
          break;
        case 'C':
          if (GetKeyState(VK_CONTROL) & 0x8000) {
            DWORD a = 0, b = 0;
            SendMessageW(h, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
            if (a == b) {  // no text selection -> copy the selected history item
              PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Copy, 0);
              return 0;
            }
          }
          break;
        default:
          break;
      }
      break;
    case WM_MOUSEWHEEL: {
      // forward to the popup for scrolling
      HWND main = A().hwndMain;
      return SendMessageW(main, WM_MOUSEWHEEL, w, l);
    }
  }
  return DefSubclassProc(h, m, w, l);
}

// ---------------- popup window proc ----------------

static LRESULT CALLBACK PopupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  App& a = A();
  PopupState& s = *S();
  switch (msg) {
    case WM_ERASEBKGND:
      return 1;

    case WM_PAINT:
      Paint(hwnd);
      return 0;

    case WM_SIZE:
      Layout(hwnd);
      EnsureVisible(s);
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;

    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wParam;
      SetBkColor(dc, a.ui.th.surface);
      SetTextColor(dc, a.ui.th.text);
      static HBRUSH br = nullptr;
      static COLORREF madeFrom = 0xFFFFFFFF;
      if (!br || madeFrom != a.ui.th.surface) {  // theme switch: rebuild, don't reuse
        if (br) DeleteObject(br);
        br = CreateSolidBrush(a.ui.th.surface);
        madeFrom = a.ui.th.surface;
      }
      return (LRESULT)br;
    }

    case WM_ACTIVATE:
      if (LOWORD(wParam) == WA_INACTIVE) {
        // a press on the tray icon hides us here; remember it so the tray's
        // button-up doesn't immediately reopen the popup
        if (IsWindowVisible(hwnd) && a.CursorOverTrayIcon()) a.deactivatedByTrayAt = GetTickCount64();
        HidePreview();
        a.HidePopup(false);
      }
      return 0;

    case WM_TIMER:
      if (wParam == TIMER_PREVIEW) {
        PreviewTimerFired(hwnd);
        return 0;
      }
      return AppWndProc(hwnd, msg, wParam, lParam);  // app-owned timers

    case WM_COMMAND:
      // search-as-you-type: fired by the edit control on every keystroke only
      if (HIWORD(wParam) == EN_CHANGE && (HWND)lParam == a.hwndEdit) {
        int n = GetWindowTextLengthW(a.hwndEdit);
        if (n > 8192) n = 8192;  // sane cap: no unbounded allocation from a paste
        std::vector<wchar_t> buf((size_t)n + 1);
        GetWindowTextW(a.hwndEdit, buf.data(), n + 1);
        s.search.assign(buf.data(), (size_t)n);
        s.searchLower = ToLowerW(s.search);
        s.sel = 0;
        s.scroll = 0;
        RebuildView();
        PopupUpdateHeight(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;

    case WM_MOUSEMOVE: {
      if (s.resizeEdges) {
        DoResize(hwnd, s);
        return 0;
      }
      TrackHover(hwnd);
      int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
      if (s.dragScroll) {
        int track = (s.rcList.bottom - s.rcList.top) - a.ui.S(8);
        int thumbH = track * (s.rcList.bottom - s.rcList.top) / (s.totalRowsPx ? s.totalRowsPx : 1);
        if (thumbH < a.ui.S(24)) thumbH = a.ui.S(24);
        if (track - thumbH > 0) {
          int delta = (y - s.dragY0) * MaxScroll(s) / (track - thumbH);
          int ns = s.dragScroll0 + delta;
          int m = MaxScroll(s);
          if (ns > m) ns = m;
          if (ns < 0) ns = 0;
          if (ns != s.scroll) {
            s.scroll = ns;
            InvalidateRect(hwnd, nullptr, FALSE);
          }
        }
        return 0;
      }
      int row = RowAtY(s, y);
      int newHover = row;
      int newBtn = 0;
      if (row >= 0) {
        RECT pr, dr;
        PinBtnRect(s, row, &pr);
        DelBtnRect(s, row, &dr);
        if (InRect(dr, x, y)) newBtn = 2;
        else if (InRect(pr, x, y)) newBtn = 1;
      }
      if (newHover != s.hover || newBtn != s.hoverBtn) {
        InvalidateRow(hwnd, s, s.hover);
        s.hover = newHover;
        s.hoverBtn = newBtn;
        InvalidateRow(hwnd, s, s.hover);
      }
      UpdatePreviewIntent(hwnd, newHover);
      return 0;
    }

    case WM_MOUSELEAVE:
      s.trackMouse = false;
      InvalidateRow(hwnd, s, s.hover);
      s.hover = -1;
      s.hoverBtn = 0;
      HidePreview();
      return 0;

    case WM_MOUSEWHEEL: {
      HidePreview();  // rows shift under the cursor
      int delta = GET_WHEEL_DELTA_WPARAM(wParam);
      int rows = (delta > 0 ? -3 : 3);  // one notch = 3 rows
      int ns = s.scroll + rows;
      int m = MaxScroll(s);
      if (ns > m) ns = m;
      if (ns < 0) ns = 0;
      if (ns != s.scroll) {
        s.scroll = ns;
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;
    }

    case WM_LBUTTONDOWN: {
      int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
      if (int e = EdgeAt(hwnd, x, y)) {  // start resizing from an edge or corner
        s.resizeEdges = e;
        GetCursorPos(&s.resizeStart);
        GetWindowRect(hwnd, &s.resizeRect);
        HidePreview();
        SetCapture(hwnd);
        return 0;
      }
      SetFocus(a.hwndEdit);
      // scrollbar?
      int listH = s.rcList.bottom - s.rcList.top;
      if (s.totalRowsPx > listH && x >= s.rcList.right - a.ui.S(12)) {
        HidePreview();
        s.dragScroll = true;
        s.dragY0 = y;
        s.dragScroll0 = s.scroll;
        SetCapture(hwnd);
        return 0;
      }
      int chip = ChipAt(s, x, y);
      if (chip >= 0) {
        s.chip = chip;
        RebuildView();
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      // clear-search button
      if (!s.search.empty() &&
          InRect({s.rcSearch.right - a.ui.S(36), s.rcSearch.top, s.rcSearch.right,
                  s.rcSearch.bottom},
                 x, y)) {
        SetWindowTextW(a.hwndEdit, L"");  // EN_CHANGE rebuilds the view
        SetFocus(a.hwndEdit);
        return 0;
      }
      if (InRect(s.rcGear, x, y)) {
        OpenSettingsWindow();
        return 0;
      }
      if (InRect(s.rcClose, x, y)) {
        a.HidePopup(true);
        return 0;
      }
      int row = RowAtY(s, y);
      if (row >= 0) {
        RECT pr, dr;
        PinBtnRect(s, row, &pr);
        DelBtnRect(s, row, &dr);
        if (InRect(dr, x, y)) {
          a.history.Remove(s.view[row]->id);
          a.SchedulePersist();
          PopupRefresh();  // also shrinks the popup to the new row count
          return 0;
        }
        if (InRect(pr, x, y)) {
          a.history.SetPinned(s.view[row]->id, !s.view[row]->pinned);
          a.SchedulePersist();
          PopupRefresh();  // pinning can drop the row from a filtered view
          return 0;
        }
        s.sel = row;
        InvalidateRect(hwnd, nullptr, FALSE);
        if (Settings::I().pasteOnClick) a.RestoreAndPaste(s.view[row]);
      }
      return 0;
    }

    case WM_LBUTTONDBLCLK: {
      // The second press of a double-click arrives here instead of as
      // WM_LBUTTONDOWN. Only a double-click on a row's body pastes. The pin and
      // delete buttons treat every press as a normal click, so deleting
      // quickly works: each click removes one item, with no cooldown.
      int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
      int listH = s.rcList.bottom - s.rcList.top;
      if (s.totalRowsPx > listH && x >= s.rcList.right - a.ui.S(12)) return 0;
      if (!InRect(s.rcList, x, y)) {
        // header/chips/footer: behave like a normal click
        return PopupWndProc(hwnd, WM_LBUTTONDOWN, wParam, lParam);
      }
      int row = RowAtY(s, y);
      if (row >= 0) {
        RECT pr, dr;
        PinBtnRect(s, row, &pr);
        DelBtnRect(s, row, &dr);
        if (InRect(pr, x, y) || InRect(dr, x, y)) return PopupWndProc(hwnd, WM_LBUTTONDOWN, wParam, lParam);
        s.sel = row;
        // with "single click" on, the first press already pasted; don't paste twice
        if (!Settings::I().pasteOnClick) a.RestoreAndPaste(s.view[row]);
      }
      return 0;
    }

    case WM_LBUTTONUP:
      if (s.resizeEdges) {
        s.resizeEdges = 0;
        ReleaseCapture();
        FinishResize(hwnd);
        return 0;
      }
      if (s.dragScroll) {
        s.dragScroll = false;
        ReleaseCapture();
      }
      return 0;

    case WM_RBUTTONUP: {
      int y = GET_Y_LPARAM(lParam);
      int row = RowAtY(s, y);
      if (row < 0) return 0;
      s.sel = row;
      InvalidateRect(hwnd, nullptr, FALSE);
      POINT pt{GET_X_LPARAM(lParam), y};
      ClientToScreen(hwnd, &pt);
      HMENU m = CreatePopupMenu();
      AppendMenuW(m, MF_STRING, CM_ACTIVATE, L"Paste");
      if (s.view[row]->type == ItemType::Rtf || s.view[row]->type == ItemType::Html)
        AppendMenuW(m, MF_STRING, CM_PLAIN, L"Paste as plain text");
      AppendMenuW(m, MF_STRING, CM_COPY, L"Copy again");
      if (s.view[row]->type == ItemType::Image && !s.view[row]->imgFile.empty()) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, CM_OPENIMAGE, L"Open image");
      }
      AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(m, MF_STRING | (s.view[row]->pinned ? MF_CHECKED : 0), CM_PIN,
                  s.view[row]->pinned ? L"Unpin" : L"Pin");
      AppendMenuW(m, MF_STRING, CM_DELETE, L"Delete");
      // stable id captured before the modal menu loop: a clipboard update can
      // mutate/reallocate history while the menu is open, invalidating pointers
      i64 menuItemId = s.view[row]->id;
      int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
                               hwnd, nullptr);
      DestroyMenu(m);
      Item* it = a.history.Find(menuItemId);  // re-resolve; nullptr if deleted meanwhile
      switch (cmd) {
        case CM_ACTIVATE:
          if (it) a.RestoreAndPaste(it);
          break;
        case CM_PLAIN:
          if (it) a.RestoreAndPaste(it, true);
          break;
        case CM_COPY:
          if (it) a.CopyAgain(*it);
          break;
        case CM_PIN:
          if (it) {
            a.history.SetPinned(it->id, !it->pinned);
            a.SchedulePersist();
            RebuildView();
            InvalidateRect(hwnd, nullptr, FALSE);
          }
          break;
        case CM_DELETE:
          if (it) {
            a.history.Remove(it->id);
            a.SchedulePersist();
            RebuildView();
            InvalidateRect(hwnd, nullptr, FALSE);
          }
          break;
        case CM_OPENIMAGE:  // opens with whatever app the user already has for images
          if (it && !it->imgFile.empty())
            ShellExecuteW(nullptr, L"open",
                          (BlobDir() + L"\\" + Utf8ToUtf16(it->imgFile)).c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);
          break;
        default:
          break;
      }
      return 0;
    }

    case WM_DPICHANGED: {
      // The OS-suggested rectangle scales the old pixel size; our size comes from
      // the saved popup size and the new DPI instead, so re-place it ourselves.
      a.ui.ApplyDpi(hwnd, Settings::I().themeMode);
      if (IsWindowVisible(hwnd)) a.PlacePopup(hwnd);
      Layout(hwnd);
      SendMessageW(a.hwndEdit, WM_SETFONT, (WPARAM)a.ui.hUi, TRUE);
      InvalidateRect(hwnd, nullptr, FALSE);
      SettingsWindowRefresh();  // an open Settings window follows the new scale
      return 0;
    }

    case WM_SETTINGCHANGE:
      if (lParam && CompareStringOrdinal((LPCWSTR)lParam, -1, L"ImmersiveColorSet", -1, TRUE) ==
                        CSTR_EQUAL) {
        a.ui.ApplyDpi(hwnd, Settings::I().themeMode);
        SendMessageW(a.hwndEdit, WM_SETFONT, (WPARAM)a.ui.hUi, TRUE);
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      return 0;

    case WM_SETCURSOR: {
      int e = s.resizeEdges;
      if (!e) {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd, &pt);
        e = EdgeAt(hwnd, pt.x, pt.y);
      }
      SetCursor(LoadCursor(nullptr, EdgeCursor(e)));
      return TRUE;
    }

    default:
      // non-UI traffic (clipboard updates, hotkey, timers, tray, imaging) is
      // handled by the app-level proc
      return AppWndProc(hwnd, msg, wParam, lParam);
  }
}

// ---------------- public API ----------------

bool CreatePopupWindow(HINSTANCE hInst) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW | CS_DBLCLKS;  // double-click pastes
  wc.lpfnWndProc = PopupWndProc;
  wc.hInstance = hInst;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = kClass;
  if (!RegisterClassExW(&wc)) return false;

  App& a = A();
  a.ui.ApplyDpi(nullptr, Settings::I().themeMode);

  a.hwndMain = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"ClipVault",
                               WS_POPUP, 0, 0, a.ui.width, a.ui.height, nullptr, nullptr,
                               hInst, nullptr);
  if (!a.hwndMain) return false;

  // Win11 rounded corners (attribute 33, value 2 = ROUND); ignored by older systems
  HMODULE dwm = GetModuleHandleW(L"dwmapi.dll");
  if (dwm) {
    using Fn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    if (Fn f = (Fn)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute")) {
      DWORD pref = 2;
      f(a.hwndMain, 33, &pref, sizeof(pref));
    }
  }

  a.hwndEdit = CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL,
                               0, 0, 100, 24, a.hwndMain, (HMENU)(INT_PTR)100, hInst, nullptr);
  SetWindowSubclass(a.hwndEdit, EditProc, 1, 0);
  SendMessageW(a.hwndEdit, WM_SETFONT, (WPARAM)a.ui.hUi, TRUE);

  Layout(a.hwndMain);
  RebuildView();
  return true;
}

void PopupHidePreview() {
  HidePreview();
}

void PopupReset() {
  PopupState& s = *S();
  App& a = A();
  s.chip = 0;
  s.sel = 0;
  s.scroll = 0;
  s.hover = -1;
  s.search.clear();
  s.searchLower.clear();
  SetWindowTextW(a.hwndEdit, L"");
  RebuildView();
}

void PopupRefresh() {
  RebuildView();
  if (IsWindowVisible(A().hwndMain)) {
    PopupUpdateHeight(A().hwndMain);
    InvalidateRect(A().hwndMain, nullptr, FALSE);
  }
}

void PopupRebuild() {
  Layout(A().hwndMain);
  RebuildView();
  InvalidateRect(A().hwndMain, nullptr, FALSE);
}

void PopupActivateSelection(bool plainText) {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) A().RestoreAndPaste(s.view[s.sel], plainText);
}

void PopupActivateIndex(int index) {
  PopupState& s = *S();
  if (index >= 0 && index < (int)s.view.size()) A().RestoreAndPaste(s.view[index]);
}

void PopupDeleteSelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) {
    A().history.Remove(s.view[s.sel]->id);
    A().SchedulePersist();
    PopupRefresh();  // also shrinks the popup to the new row count
  }
}

void PopupPinSelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) {
    A().history.SetPinned(s.view[s.sel]->id, !s.view[s.sel]->pinned);
    A().SchedulePersist();
    PopupRefresh();  // pinning can drop the row from a filtered view
  }
}

void PopupCopySelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) A().CopyAgain(*s.view[s.sel]);
}

void PopupMoveSelection(KeyCmd cmd) {
  PopupState& s = *S();
  int step = cmd == KeyCmd::Up ? -1 : cmd == KeyCmd::Down ? 1
             : cmd == KeyCmd::PgUp       ? -s.visibleRows
                                         : s.visibleRows;
  HidePreview();  // the peek belongs to the old selection
  s.sel += step;
  EnsureVisible(s);
  InvalidateRect(A().hwndMain, nullptr, FALSE);
}

}  // namespace cv
