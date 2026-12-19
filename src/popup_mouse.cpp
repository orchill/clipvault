#include "popup.h"
#include "popup_internal.h"
#include "settings_window.h"

#include <windowsx.h>
#include <shellapi.h>

namespace cv {
namespace popup {

namespace {

enum { CM_ACTIVATE = 2001, CM_PIN = 2002, CM_DELETE = 2003, CM_COPY = 2004, CM_OPENIMAGE = 2005, CM_PLAIN = 2006, CM_EDIT = 2007, CM_SNIPPET = 2008 };

enum { EDGE_L = 1, EDGE_T = 2, EDGE_R = 4, EDGE_B = 8 };

int EdgeAt(HWND hwnd, int x, int y) {
  RECT rc;
  GetClientRect(hwnd, &rc);
  UiCtx& u = A().ui;
  int b = u.S(4), c = u.S(12);
  int e = 0;
  if (x < b) e |= EDGE_L;
  else if (x >= rc.right - b) e |= EDGE_R;
  if (y < b) e |= EDGE_T;
  else if (y >= rc.bottom - b) e |= EDGE_B;
  if (!(e & (EDGE_L | EDGE_R)) && (y < c || y >= rc.bottom - c) && (e & (EDGE_T | EDGE_B))) {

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

int ChipAt(PopupState& s, int x, int y) {
  for (int k = 0; k < 5; k++)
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

LRESULT OnMouseMove(HWND hwnd, LPARAM lParam) {
  App& a = A();
  PopupState& s = *S();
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

LRESULT OnMouseLeave(HWND hwnd) {
  PopupState& s = *S();
  s.trackMouse = false;
  InvalidateRow(hwnd, s, s.hover);
  s.hover = -1;
  s.hoverBtn = 0;
  HidePreview();
  return 0;
}

LRESULT OnMouseWheel(HWND hwnd, WPARAM wParam) {
  PopupState& s = *S();
  HidePreview();
  int delta = GET_WHEEL_DELTA_WPARAM(wParam);
  int rows = (delta > 0 ? -3 : 3);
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

LRESULT OnLButtonDown(HWND hwnd, LPARAM lParam) {
  App& a = A();
  PopupState& s = *S();
  int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
  if (int e = EdgeAt(hwnd, x, y)) {
    s.resizeEdges = e;
    GetCursorPos(&s.resizeStart);
    GetWindowRect(hwnd, &s.resizeRect);
    HidePreview();
    SetCapture(hwnd);
    return 0;
  }
  SetFocus(a.hwndEdit);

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

  if (!s.search.empty() &&
      InRect({s.rcSearch.right - a.ui.S(36), s.rcSearch.top, s.rcSearch.right,
              s.rcSearch.bottom},
             x, y)) {
    SetWindowTextW(a.hwndEdit, L"");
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
      Storage::DropBackup();
      a.SchedulePersist();
      PopupRefresh();
      return 0;
    }
    if (InRect(pr, x, y)) {
      a.history.SetPinned(s.view[row]->id, !s.view[row]->pinned);
      a.SchedulePersist();
      PopupRefresh();
      return 0;
    }
    if (GetKeyState(VK_CONTROL) & 0x8000) {
      ToggleMark(s, s.view[row]->id);
      s.sel = row;
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    s.marked.clear();
    s.sel = row;
    InvalidateRect(hwnd, nullptr, FALSE);
    if (Settings::I().pasteOnClick) a.RestoreAndPaste(s.view[row]);
  }
  return 0;
}

LRESULT OnLButtonDblClk(HWND hwnd, LPARAM lParam) {
  App& a = A();
  PopupState& s = *S();
  int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
  if (GetKeyState(VK_CONTROL) & 0x8000) return OnLButtonDown(hwnd, lParam);
  int listH = s.rcList.bottom - s.rcList.top;
  if (s.totalRowsPx > listH && x >= s.rcList.right - a.ui.S(12)) return 0;
  if (!InRect(s.rcList, x, y)) {

    return OnLButtonDown(hwnd, lParam);
  }
  int row = RowAtY(s, y);
  if (row >= 0) {
    RECT pr, dr;
    PinBtnRect(s, row, &pr);
    DelBtnRect(s, row, &dr);
    if (InRect(pr, x, y) || InRect(dr, x, y)) return OnLButtonDown(hwnd, lParam);
    s.sel = row;

    if (!Settings::I().pasteOnClick) a.RestoreAndPaste(s.view[row]);
  }
  return 0;
}

LRESULT OnLButtonUp(HWND hwnd) {
  PopupState& s = *S();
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
}

LRESULT OnRButtonUp(HWND hwnd, LPARAM lParam) {
  App& a = A();
  PopupState& s = *S();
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
  if (CanEdit(*s.view[row])) AppendMenuW(m, MF_STRING, CM_EDIT, L"Edit…\tF2");
  if (s.view[row]->type != ItemType::Image)
    AppendMenuW(m, MF_STRING | (s.view[row]->snippet ? MF_CHECKED : 0), CM_SNIPPET,
                s.view[row]->snippet ? L"Remove from snippets" : L"Save as snippet");
  if (s.view[row]->type == ItemType::Image && !s.view[row]->imgFile.empty()) {
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CM_OPENIMAGE, L"Open image");
  }
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | (s.view[row]->pinned ? MF_CHECKED : 0) | (s.view[row]->snippet ? MF_GRAYED : 0), CM_PIN,
              s.view[row]->pinned ? L"Unpin" : L"Pin");
  AppendMenuW(m, MF_STRING, CM_DELETE, L"Delete");

  i64 menuItemId = s.view[row]->id;
  int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0,
                           hwnd, nullptr);
  DestroyMenu(m);
  Item* it = a.history.Find(menuItemId);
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
        Storage::DropBackup();
        a.SchedulePersist();
        RebuildView();
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      break;
    case CM_EDIT:
      if (it) PopupEditItem(it->id);
      break;
    case CM_SNIPPET:
      if (it) {
        a.history.SetSnippet(it->id, !it->snippet);
        a.SchedulePersist();
        RebuildView();
        InvalidateRect(hwnd, nullptr, FALSE);
      }
      break;
    case CM_OPENIMAGE:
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

LRESULT OnSetCursor(HWND hwnd) {
  PopupState& s = *S();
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

}  // namespace popup
}  // namespace cv
