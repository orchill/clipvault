#include "edit_dialog.h"
#include "app.h"
#include "ui_draw.h"

#include <commctrl.h>
#include <windowsx.h>

namespace cv {

namespace {

constexpr wchar_t kClass[] = L"ClipVaultEdit";
constexpr int ID_SAVE = 1;
constexpr int ID_CANCEL = 2;

struct Dlg {
  HWND hwnd = nullptr, edit = nullptr, save = nullptr, cancel = nullptr;
  HBRUSH bg = nullptr;
  COLORREF bgFrom = 0xFFFFFFFF;
  bool done = false, accepted = false;
  wstring text;
};
Dlg* g = nullptr;

UiCtx& U() { return A().ui; }

void Finish(bool ok) {
  if (ok) {
    int n = GetWindowTextLengthW(g->edit);
    std::vector<wchar_t> buf((size_t)n + 1);
    GetWindowTextW(g->edit, buf.data(), n + 1);
    g->text.assign(buf.data(), (size_t)n);
  }
  g->accepted = ok;
  g->done = true;
}

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  if (m == WM_KEYDOWN) {
    if (w == VK_ESCAPE) {
      Finish(false);
      return 0;
    }
    if (w == VK_RETURN && (GetKeyState(VK_CONTROL) & 0x8000)) {
      Finish(true);
      return 0;
    }
    if (w == 'A' && (GetKeyState(VK_CONTROL) & 0x8000)) {
      SendMessageW(h, EM_SETSEL, 0, -1);
      return 0;
    }
  }
  if (m == WM_CHAR && (w == 1 || (w == L'\r' && (GetKeyState(VK_CONTROL) & 0x8000)))) return 0;
  return DefSubclassProc(h, m, w, l);
}

void DrawButton(const DRAWITEMSTRUCT* d, bool primary) {
  Theme& t = U().th;
  Gdiplus::Graphics gr(d->hDC);
  gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  HBRUSH b = CreateSolidBrush(t.surface);
  FillRect(d->hDC, &d->rcItem, b);
  DeleteObject(b);
  RECT r = d->rcItem;
  r.right--;
  r.bottom--;
  bool hot = (d->itemState & (ODS_SELECTED | ODS_FOCUS)) != 0;
  draw::FillRR(gr, r, U().rad, primary ? t.accent : (hot ? t.hover : t.chipIdle));
  wchar_t label[32];
  GetWindowTextW(d->hwndItem, label, 32);
  SelectObject(d->hDC, primary ? U().hUiBold : U().hUi);
  SetBkMode(d->hDC, TRANSPARENT);
  SetTextColor(d->hDC, primary ? t.chipText : t.text);
  DrawTextW(d->hDC, label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
  switch (msg) {
    case WM_CLOSE:
      Finish(false);
      return 0;
    case WM_COMMAND:
      if (LOWORD(w) == ID_SAVE) Finish(true);
      else if (LOWORD(w) == ID_CANCEL) Finish(false);
      return 0;
    case WM_DRAWITEM:
      DrawButton((const DRAWITEMSTRUCT*)l, ((const DRAWITEMSTRUCT*)l)->CtlID == ID_SAVE);
      return TRUE;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
      HDC dc = (HDC)w;
      Theme& t = U().th;
      SetBkColor(dc, t.surface);
      SetTextColor(dc, t.text);
      if (!g->bg || g->bgFrom != t.surface) {
        if (g->bg) DeleteObject(g->bg);
        g->bg = CreateSolidBrush(t.surface);
        g->bgFrom = t.surface;
      }
      return (LRESULT)g->bg;
    }
    case WM_ERASEBKGND: {
      RECT rc;
      GetClientRect(hwnd, &rc);
      HBRUSH b = CreateSolidBrush(U().th.surface);
      FillRect((HDC)w, &rc, b);
      DeleteObject(b);
      return 1;
    }
    default:
      return DefWindowProcW(hwnd, msg, w, l);
  }
}

}  // namespace

bool EditTextDialog(const wchar_t* title, wstring& text) {
  if (g) return false;
  UiCtx& u = U();
  Dlg dlg;
  dlg.text = text;
  g = &dlg;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = DlgProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = kClass;
  RegisterClassExW(&wc);

  int cw = u.S(480), ch = u.S(300);
  RECT wr{0, 0, cw, ch};
  DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
  AdjustWindowRectEx(&wr, style, FALSE, WS_EX_TOPMOST);
  POINT cur;
  GetCursorPos(&cur);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST), &mi);
  int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
  int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - ww) / 2;
  int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - wh) / 3;
  dlg.hwnd = CreateWindowExW(WS_EX_TOPMOST, kClass, title, style, x, y, ww, wh, nullptr, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
  if (!dlg.hwnd) {
    g = nullptr;
    return false;
  }
  draw::ApplyThemedFrame(dlg.hwnd, u.th);

  int pad = u.S(14), btnH = u.S(32), btnW = u.S(96);
  dlg.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                             pad, pad, cw - 2 * pad, ch - 3 * pad - btnH, dlg.hwnd, nullptr, wc.hInstance, nullptr);
  SendMessageW(dlg.edit, WM_SETFONT, (WPARAM)u.hUi, TRUE);
  SendMessageW(dlg.edit, EM_SETLIMITTEXT, (WPARAM)Item::kTextRamCap, 0);
  wstring crlf;
  for (size_t k = 0; k < text.size(); k++) {
    if (text[k] == L'\n' && (k == 0 || text[k - 1] != L'\r')) crlf += L'\r';
    crlf += text[k];
  }
  SetWindowTextW(dlg.edit, crlf.c_str());
  SetWindowSubclass(dlg.edit, EditProc, 1, 0);
  if (u.th.dark) {
    if (HMODULE ux = LoadLibraryW(L"uxtheme.dll")) {
      using Fn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
      if (Fn f = (Fn)(void*)GetProcAddress(ux, "SetWindowTheme")) f(dlg.edit, L"DarkMode_Explorer", nullptr);
      FreeLibrary(ux);
    }
  }
  int by = ch - pad - btnH;
  dlg.cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                               cw - pad - btnW, by, btnW, btnH, dlg.hwnd, (HMENU)(INT_PTR)ID_CANCEL, wc.hInstance, nullptr);
  dlg.save = CreateWindowExW(0, L"BUTTON", L"Save", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                             cw - 2 * pad - 2 * btnW, by, btnW, btnH, dlg.hwnd, (HMENU)(INT_PTR)ID_SAVE, wc.hInstance, nullptr);

  ShowWindow(dlg.hwnd, SW_SHOW);
  SetForegroundWindow(dlg.hwnd);
  SetFocus(dlg.edit);
  SendMessageW(dlg.edit, EM_SETSEL, 0, 0);

  MSG msg;
  while (!dlg.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB && msg.hwnd == dlg.edit) {
      SetFocus(dlg.save);
      continue;
    }
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  if (dlg.accepted) {
    wstring out;
    for (wchar_t c : dlg.text)
      if (c != L'\r') out += c;
    text = out;
  }
  DestroyWindow(dlg.hwnd);
  UnregisterClassW(kClass, wc.hInstance);
  if (dlg.bg) DeleteObject(dlg.bg);
  g = nullptr;
  return dlg.accepted;
}

}  // namespace cv
