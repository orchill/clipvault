// tutorial.cpp — a short, plain first-run intro: four steps, text only, skippable.
//
// Shown once on the first launch and replayable from Settings. Every page has a
// visible Skip button; Esc and the window's close button also skip. Keyboard:
// Enter / Right = next, Left = back, Esc = skip, Tab moves between the buttons.
#include "tutorial.h"
#include "app.h"
#include "ui_draw.h"
#include "version.h"

#include <windowsx.h>

#include <vector>

namespace cv {

namespace {

using namespace draw;

constexpr wchar_t kClass[] = L"ClipVaultTutorial";
constexpr int kClientW = 400;
constexpr int kClientH = 188;
constexpr int kNewsClientH = 236;
constexpr int kMargin = 24;
constexpr int kPages = 4;

enum Btn { B_NONE = 0, B_SKIP, B_BACK, B_NEXT };

struct State {
  bool news = false;  // "What's new" note instead of the walkthrough
  HWND hwnd = nullptr;
  int page = 0;
  int hover = B_NONE;
  int focus = B_NEXT;
  bool kbd = false;  // focus ring only after keyboard use
  RECT rSkip{}, rBack{}, rNext{}, rCard{};
};
State g;

UiCtx& U() { return A().ui; }
int S(int dip) { return U().S(dip); }

int TW(HDC dc, HFONT f, const std::wstring& s) { return TextW(dc, f, s); }

// Four short steps: a small label, one or two plain sentences.
int Pages() { return g.news ? 1 : kPages; }
int ClientH() { return g.news ? kNewsClientH : kClientH; }

const wchar_t* Label(int page) {
  if (g.news) return L"NEW IN " CV_VERSION;
  static const wchar_t* t[kPages] = {L"LOCAL", L"COPY", L"OPEN", L"PASTE"};
  return t[page];
}

std::wstring Body(int page) {
  if (g.news)
    return L"Long text opens in a preview: hover, or press Tab.\n"
           L"Search also finds app names and forgives typos.\n"
           L"Card numbers and keys show as dots in the list.\n"
           L"Export and import your history in Settings.\n"
           L"Optional: check for updates once a day.";
  switch (page) {
    case 0:
      return L"Your history stays on this PC. Nothing is uploaded.";
    case 1:
      return L"Copy like you always do. Text, images and files go into your history.";
    case 2: {
      Settings& s = Settings::I();
      std::wstring k = HotkeyToString(s.hotkeyMods, s.hotkeyVk);
      if (!A().hotkeyOk) return L"Your shortcut is taken by another app. Pick a new one in Settings.";
      return k + L" opens the history in any app. Start typing to search it.";
    }
    default:
      return L"Enter pastes the selected item, Shift+Enter without formatting. Ctrl+P pins it. Esc closes the list.";
  }
}

// ---------------------------------------------------------------- layout + painting

void Layout() {
  HDC dc = GetDC(g.hwnd);
  UiCtx& u = U();
  int w = S(kClientW), m = S(kMargin);
  int by = S(ClientH()) - S(kMargin) - S(32);
  int nextW = TW(dc, u.hUiBold, L"got it") + S(32);
  if (nextW < S(72)) nextW = S(72);
  g.rNext = {w - m - nextW, by, w - m, by + S(32)};
  int skipW = TW(dc, u.hUi, L"skip") + S(24);
  g.rSkip = g.news ? RECT{} : RECT{g.rNext.left - S(8) - skipW, by, g.rNext.left - S(8), by + S(32)};
  g.rBack = {};
  ReleaseDC(g.hwnd, dc);
}

void Button(HDC dc, Gdiplus::Graphics& gr, RECT r, const wchar_t* label, int id, bool primary) {
  UiCtx& u = U();
  Theme& t = u.th;
  bool hov = g.hover == id;
  if (primary) {
    FillRR(gr, r, u.rad, hov ? Mix(t.accent, t.text, 12) : t.accent);
    Txt(dc, u.hUiBold, t.chipText, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  } else {
    if (hov) FillRR(gr, r, u.rad, t.hover);
    Txt(dc, u.hUi, hov ? t.text : t.textDim, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  }
  if (g.kbd && g.focus == id) StrokeRR(gr, Grow(r, S(2)), u.rad + S(2), t.accent, 2);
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
  HBRUSH bg = CreateSolidBrush(t.surface);
  FillRect(dc, &rc, bg);
  DeleteObject(bg);
  {
    Gdiplus::Graphics gr(dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    int m = S(kMargin);
    RECT label = {m, m, rc.right - m, m + S(18)};
    Txt(dc, u.hUiSmall, t.accent, label, Label(g.page), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RECT body = {m, label.bottom + S(8), rc.right - m, g.rNext.top - S(8)};
    Txt(dc, u.hUi, t.textDim, body, Body(g.page), DT_LEFT | DT_TOP | DT_WORDBREAK);

    if (!g.news) {
      // thin segmented progress bar, filled up to the current step
      int segGap = S(6), barH = S(4);
      int barL = m, barR = g.rSkip.left - S(20);
      int segW = (barR - barL - segGap * (kPages - 1)) / kPages;
      int barY = g.rNext.top + (g.rNext.bottom - g.rNext.top - barH) / 2;
      for (int i = 0; i < kPages; i++) {
        RECT sg = {barL + i * (segW + segGap), barY, barL + i * (segW + segGap) + segW, barY + barH};
        Gdiplus::SolidBrush b(Gc(i <= g.page ? t.accent : t.elevated));
        gr.FillRectangle(&b, (int)sg.left, (int)sg.top, (int)(sg.right - sg.left), (int)(sg.bottom - sg.top));
      }

    }
    if (!g.news) Button(dc, gr, g.rSkip, L"skip", B_SKIP, false);
    Button(dc, gr, g.rNext, g.page == Pages() - 1 ? L"got it" : L"next", B_NEXT, true);
  }
  BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(dc, oldBmp);
  DeleteObject(bmp);
  DeleteDC(dc);
  EndPaint(hwnd, &ps);
}

// ---------------------------------------------------------------- behavior

void Redraw() {
  if (g.hwnd) InvalidateRect(g.hwnd, nullptr, FALSE);
}

void Next() {
  if (g.page >= Pages() - 1) {
    DestroyWindow(g.hwnd);
    return;
  }
  g.page++;
  Redraw();
}

void Back() {
  if (g.page > 0) g.page--;
  Redraw();
}

int HitButton(int x, int y) {
  if (In(g.rSkip, x, y)) return B_SKIP;
  if (In(g.rNext, x, y)) return B_NEXT;
  return B_NONE;
}

void Press(int id) {
  if (id == B_SKIP) DestroyWindow(g.hwnd);
  else if (id == B_BACK) Back();
  else if (id == B_NEXT) Next();
}

void CycleFocus(int dir) {
  if (g.news) return;
  g.focus = (g.focus == B_SKIP) ? B_NEXT : B_SKIP;
  (void)dir;
  g.kbd = true;
  Redraw();
}

LRESULT CALLBACK TutorialProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE: {
      g.hwnd = hwnd;
      g.page = 0;
      g.focus = B_NEXT;
      g.kbd = false;
      draw::ApplyThemedFrame(hwnd, U().th);
      Layout();
      RECT wr{0, 0, S(kClientW), S(ClientH())};
      AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, 0);
      int w = wr.right - wr.left, h = wr.bottom - wr.top;
      RECT work;
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
      int x = work.left + ((work.right - work.left) - w) / 2;
      int y = work.top + ((work.bottom - work.top) - h) / 3;
      SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER);
      return 0;
    }
    case WM_ERASEBKGND:
      return TRUE;
    case WM_PAINT:
      Paint(hwnd);
      return 0;
    case WM_MOUSEMOVE: {
      int h = HitButton(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      if (h != g.hover) {
        g.hover = h;
        Redraw();
      }
      TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&tme);
      return 0;
    }
    case WM_MOUSELEAVE:
      g.hover = B_NONE;
      Redraw();
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT && g.hover != B_NONE) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;
    case WM_LBUTTONDOWN: {
      g.kbd = false;
      int h = HitButton(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
      if (h != B_NONE) Press(h);
      return 0;
    }
    case WM_KEYDOWN:
      switch (wParam) {
        case VK_RETURN:
        case VK_RIGHT:
          g.kbd = true;
          Next();
          return 0;
        case VK_LEFT: g.kbd = true; Back(); return 0;
        case VK_ESCAPE: DestroyWindow(hwnd); return 0;
        case VK_SPACE:
          g.kbd = true;
          Press(g.focus);
          return 0;
        case VK_TAB: CycleFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1); return 0;
      }
      break;
    case WM_GETDLGCODE:
      return DLGC_WANTALLKEYS;
    case WM_SETTINGCHANGE:
      draw::ApplyThemedFrame(hwnd, U().th);
      Redraw();
      return 0;
    case WM_DPICHANGED: {
      RECT* r = (RECT*)lParam;
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      Layout();
      Redraw();
      return 0;
    }
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      g.hwnd = nullptr;
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

static void Open(bool news) {
  if (g.hwnd) {
    SetForegroundWindow(g.hwnd);
    return;
  }
  g.news = news;
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = TutorialProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    wc.hbrBackground = nullptr;
    wc.hIcon = A().hIconApp;
    wc.hIconSm = A().hIconSmall;
    RegisterClassExW(&wc);
    registered = true;
  }
  HWND hw = CreateWindowExW(0, kClass, news ? L"What's new in ClipVault" : L"Welcome to ClipVault",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT,
                            S(kClientW), S(ClientH()), nullptr, nullptr, GetModuleHandleW(nullptr),
                            nullptr);
  if (hw) {
    ShowWindow(hw, SW_SHOW);
    SetForegroundWindow(hw);
    SetFocus(hw);
  }
}

void ShowTutorial() { Open(false); }
void ShowWhatsNew() { Open(true); }

}  // namespace cv
