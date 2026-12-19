#include "popup.h"
#include "popup_internal.h"
#include "edit_dialog.h"
#include "settings_window.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>

namespace cv {

namespace popup {

PopupState* S() {
  if (!A().popup) A().popup = new PopupState();
  return (PopupState*)A().popup;
}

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

  {
    static const wchar_t* const labels[5] = {L"All", L"Text", L"Images", L"Pinned", L"Snippets"};
    HDC mdc = GetDC(hwnd);
    HFONT old = (HFONT)SelectObject(mdc, u.hUi);
    int cx = s.rcChips.left;
    for (int k = 0; k < 5; k++) {
      SIZE sz;
      GetTextExtentPoint32W(mdc, labels[k], (int)wcslen(labels[k]), &sz);
      int cw = sz.cx + u.S(24);
      s.rcChip[k] = {cx, s.rcChips.top, cx + cw, s.rcChips.bottom};
      cx += cw + u.S(8);
    }
    SelectObject(mdc, old);
    ReleaseDC(hwnd, mdc);
  }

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
  HidePreview();
  a.history.BuildView(s.searchLower, s.chip, s.view);
  EnsureVisible(s);
}

int MaxScroll(PopupState& s) {
  int m = (int)s.view.size() - s.visibleRows;
  return m < 0 ? 0 : m;
}

bool IsMarked(const PopupState& s, i64 id) {
  return std::find(s.marked.begin(), s.marked.end(), id) != s.marked.end();
}

void ToggleMark(PopupState& s, i64 id) {
  auto it = std::find(s.marked.begin(), s.marked.end(), id);
  if (it == s.marked.end()) s.marked.push_back(id);
  else s.marked.erase(it);
}

std::vector<Item*> MarkedItems(PopupState& s) {
  std::vector<Item*> out;
  for (Item* it : s.view)
    if (IsMarked(s, it->id)) out.push_back(it);
  return out;
}

bool CanEdit(const Item& it) {
  if (it.type == ItemType::Image || it.type == ItemType::Files) return false;
  if (it.type == ItemType::Text && !it.blobFile.empty()) return false;
  return !it.text.empty() && it.text.size() < Item::kTextRamCap;
}

}

using namespace popup;

namespace {

constexpr wchar_t kClass[] = L"ClipVaultPopup";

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

}

static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  switch (m) {
    case WM_CHAR:
      if (w == L'	') return 0;
      break;
    case WM_SYSKEYDOWN:

      if (w >= '1' && w <= '9') {
        if (!(l & (1 << 30))) PopupActivateIndex((int)(w - '1'));
        return 0;
      }
      break;
    case WM_PAINT:
    case WM_SETFOCUS:
    case WM_KILLFOCUS: {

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
        case VK_TAB:
          TogglePreviewForSelection(GetParent(h));
          return 0;
        case VK_RETURN:
          PostMessageW(A().hwndMain, WM_APP_KEY,
                       (WPARAM)((GetKeyState(VK_CONTROL) & 0x8000)
                                    ? KeyCmd::EnterQueue
                                    : (GetKeyState(VK_SHIFT) & 0x8000) ? KeyCmd::EnterPlain : KeyCmd::Enter),
                       0);
          return 0;
        case VK_SPACE:
          if (GetKeyState(VK_CONTROL) & 0x8000) {
            PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Mark, 0);
            return 0;
          }
          break;
        case VK_F2:
          PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Edit, 0);
          return 0;
        case 'N':
          if (GetKeyState(VK_CONTROL) & 0x8000) {
            PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::NewSnippet, 0);
            return 0;
          }
          break;
        case VK_ESCAPE: PostMessageW(A().hwndMain, WM_APP_KEY, (WPARAM)KeyCmd::Esc, 0); return 0;
        case VK_DELETE:

          if (GetWindowTextLengthW(h) == 0) {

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
            if (a == b) {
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

      HWND main = A().hwndMain;
      return SendMessageW(main, WM_MOUSEWHEEL, w, l);
    }
  }
  return DefSubclassProc(h, m, w, l);
}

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
      if (!br || madeFrom != a.ui.th.surface) {
        if (br) DeleteObject(br);
        br = CreateSolidBrush(a.ui.th.surface);
        madeFrom = a.ui.th.surface;
      }
      return (LRESULT)br;
    }

    case WM_ACTIVATE:
      if (LOWORD(wParam) == WA_INACTIVE) {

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
      return AppWndProc(hwnd, msg, wParam, lParam);

    case WM_COMMAND:

      if (HIWORD(wParam) == EN_CHANGE && (HWND)lParam == a.hwndEdit) {
        int n = GetWindowTextLengthW(a.hwndEdit);
        if (n > 8192) n = 8192;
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

    case WM_MOUSEMOVE:
      return OnMouseMove(hwnd, lParam);

    case WM_MOUSELEAVE:
      return OnMouseLeave(hwnd);

    case WM_MOUSEWHEEL:
      return OnMouseWheel(hwnd, wParam);

    case WM_LBUTTONDOWN:
      return OnLButtonDown(hwnd, lParam);

    case WM_LBUTTONDBLCLK:
      return OnLButtonDblClk(hwnd, lParam);

    case WM_LBUTTONUP:
      return OnLButtonUp(hwnd);

    case WM_RBUTTONUP:
      return OnRButtonUp(hwnd, lParam);

    case WM_DPICHANGED: {

      a.ui.ApplyDpi(hwnd, Settings::I().themeMode);
      if (IsWindowVisible(hwnd)) a.PlacePopup(hwnd);
      Layout(hwnd);
      SendMessageW(a.hwndEdit, WM_SETFONT, (WPARAM)a.ui.hUi, TRUE);
      InvalidateRect(hwnd, nullptr, FALSE);
      SettingsWindowRefresh();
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

    case WM_SETCURSOR:
      return OnSetCursor(hwnd);

    default:

      return AppWndProc(hwnd, msg, wParam, lParam);
  }
}

bool CreatePopupWindow(HINSTANCE hInst) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW | CS_DBLCLKS;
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
  s.marked.clear();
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
  std::vector<Item*> marked = MarkedItems(s);
  if (marked.size() > 1) {
    s.marked.clear();
    A().PasteJoined(marked);
    return;
  }
  if (marked.size() == 1) s.sel = (int)(std::find(s.view.begin(), s.view.end(), marked[0]) - s.view.begin());
  s.marked.clear();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) A().RestoreAndPaste(s.view[s.sel], plainText);
}

void PopupToggleMark() {
  PopupState& s = *S();
  if (s.sel < 0 || s.sel >= (int)s.view.size()) return;
  ToggleMark(s, s.view[s.sel]->id);
  if (s.sel + 1 < (int)s.view.size()) s.sel++;
  EnsureVisible(s);
  InvalidateRect(A().hwndMain, nullptr, FALSE);
}

void PopupStartQueue() {
  PopupState& s = *S();
  std::vector<Item*> marked = MarkedItems(s);
  if (marked.empty() && s.sel >= 0 && s.sel < (int)s.view.size()) marked.push_back(s.view[s.sel]);
  s.marked.clear();
  if (!marked.empty()) A().StartPasteQueue(marked);
}

void PopupEditItem(i64 id) {
  App& a = A();
  Item* it = a.history.Find(id);
  if (!it || !CanEdit(*it)) return;
  wstring text = it->text;
  a.HidePopup(false);
  if (!EditTextDialog(L"Edit item", text)) return;
  it = a.history.Find(id);
  if (it && text != it->text && a.history.EditText(id, text)) {
    Storage::DropBackup();
    a.SchedulePersist();
  }
  PopupRefresh();
}

void PopupEditSelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) PopupEditItem(s.view[s.sel]->id);
}

void PopupNewSnippet() {
  App& a = A();
  a.HidePopup(false);
  wstring text;
  if (EditTextDialog(L"New snippet", text)) a.AddSnippet(text);
}

void PopupActivateIndex(int index) {
  PopupState& s = *S();
  if (index >= 0 && index < (int)s.view.size()) A().RestoreAndPaste(s.view[index]);
}

void PopupDeleteSelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) {
    A().history.Remove(s.view[s.sel]->id);
    Storage::DropBackup();
    A().SchedulePersist();
    PopupRefresh();
  }
}

void PopupPinSelection() {
  PopupState& s = *S();
  if (s.sel >= 0 && s.sel < (int)s.view.size()) {
    A().history.SetPinned(s.view[s.sel]->id, !s.view[s.sel]->pinned);
    A().SchedulePersist();
    PopupRefresh();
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
  HidePreview();
  s.sel += step;
  EnsureVisible(s);
  InvalidateRect(A().hwndMain, nullptr, FALSE);
}

}
