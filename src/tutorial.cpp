// tutorial.cpp — four-page welcome walkthrough, custom-painted from the theme tokens.
//
// Shown once on the first launch and replayable from Settings. Every page has a
// visible Skip button; Esc and the window's close button also skip. Keyboard:
// Enter / Right = next, Left = back, Esc = skip, Tab moves between the buttons.
#include "tutorial.h"
#include "app.h"
#include "ui_draw.h"

#include <windowsx.h>

#include <vector>

namespace cv {

namespace {

using namespace draw;

constexpr wchar_t kClass[] = L"ClipVaultTutorial";
constexpr int kClientW = 480;
constexpr int kClientH = 392;
constexpr int kMargin = 24;
constexpr int kPages = 4;

enum Btn { B_NONE = 0, B_SKIP, B_BACK, B_NEXT };

struct State {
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

std::vector<std::wstring> SplitKeys(const std::wstring& combo) {
  std::vector<std::wstring> out;
  size_t start = 0;
  while (start <= combo.size()) {
    size_t p = combo.find(L'+', start);
    if (p == std::wstring::npos) p = combo.size();
    if (p > start) out.push_back(combo.substr(start, p - start));
    start = p + 1;
  }
  return out;
}

const wchar_t* Title(int page) {
  static const wchar_t* t[kPages] = {L"Everything you copy, remembered", L"Open it from anywhere",
                                     L"Pick one and press Enter", L"Keep favorites, stay private"};
  return t[page];
}

std::wstring Body(int page) {
  switch (page) {
    case 0:
      return L"ClipVault quietly keeps what you copy — text, pictures and files — so you "
             L"can bring any of it back later.";
    case 1:
      return L"Press the shortcut in any app to see your history. Start typing to search it.";
    case 2:
      return L"Use the arrow keys or the mouse to choose an item. Enter pastes it right where you "
             L"were typing. Esc closes the list.";
    default:
      return L"Press Ctrl+P (or click the pin) to keep an item at the top. Right-click an item "
             L"for more. Everything stays on this computer.";
  }
}

// ---------------------------------------------------------------- illustrations

void DrawKey(HDC dc, Gdiplus::Graphics& gr, RECT r, const std::wstring& label) {
  Theme& t = U().th;
  int rad = U().rad;
  RECT lip = {r.left, r.top + S(3), r.right, r.bottom + S(3)};
  FillRR(gr, lip, rad, t.sep);
  FillRR(gr, r, rad, t.hover);
  StrokeRR(gr, r, rad, t.sep, 1);
  Txt(dc, U().hUiBold, t.text, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void DrawPage(HDC dc, Gdiplus::Graphics& gr) {
  UiCtx& u = U();
  Theme& t = u.th;
  RECT card = g.rCard;
  int cx = (card.left + card.right) / 2;
  int cy = (card.top + card.bottom) / 2;

  switch (g.page) {
    case 0: {  // text / picture / files
      int sz = S(72), gap = S(28);
      int x0 = cx - (3 * sz + 2 * gap) / 2;
      int y0 = cy - sz / 2 - S(10);
      const wchar_t* names[3] = {L"Text", L"Pictures", L"Files"};
      for (int i = 0; i < 3; i++) {
        RECT tile = {x0 + i * (sz + gap), y0, x0 + i * (sz + gap) + sz, y0 + sz};
        FillRR(gr, tile, u.radCard, t.elevated);
        StrokeRR(gr, tile, u.radCard, t.sep, 1);
        int tx = tile.left, ty = tile.top;
        if (i == 0) {
          Txt(dc, u.hTitle, t.text, tile, L"Aa", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        } else if (i == 1) {
          RECT pic = {tx + S(14), ty + S(16), tx + sz - S(14), ty + sz - S(16)};
          FillRR(gr, pic, S(4), t.sel);
          StrokeRR(gr, pic, S(4), t.stroke, 1);
          Gdiplus::SolidBrush sun(Gc(t.accent));
          gr.FillEllipse(&sun, pic.right - S(18), pic.top + S(5), S(8), S(8));
          Gdiplus::SolidBrush hill(Gc(t.stroke));
          Gdiplus::Point hills[3] = {{pic.left + S(3), pic.bottom - S(3)},
                                     {pic.left + S(16), pic.bottom - S(18)},
                                     {pic.left + S(30), pic.bottom - S(3)}};
          gr.FillPolygon(&hill, hills, 3);
        } else {
          RECT body = {tx + S(14), ty + S(26), tx + sz - S(14), ty + sz - S(16)};
          RECT tab = {tx + S(14), ty + S(19), tx + S(32), ty + S(30)};
          FillRR(gr, tab, S(3), t.stroke);
          FillRR(gr, body, S(4), t.accent);
        }
        RECT lab = {tile.left - S(10), tile.bottom + S(8), tile.right + S(10), tile.bottom + S(28)};
        Txt(dc, u.hUiSmall, t.textDim, lab, names[i], DT_CENTER | DT_SINGLELINE);
      }
      break;
    }
    case 1: {  // the shortcut as keycaps
      Settings& s = Settings::I();
      std::vector<std::wstring> keys = SplitKeys(HotkeyToString(s.hotkeyMods, s.hotkeyVk));
      int h = S(52), plus = S(26);
      std::vector<int> w;
      int total = 0;
      for (auto& k : keys) {
        int kw = TW(dc, u.hUiBold, k) + S(32);
        if (kw < S(56)) kw = S(56);
        w.push_back(kw);
        total += kw;
      }
      total += plus * (int)(keys.size() - 1);
      int x = cx - total / 2;
      int y = cy - h / 2 - S(14);
      for (size_t i = 0; i < keys.size(); i++) {
        DrawKey(dc, gr, {x, y, x + w[i], y + h}, keys[i]);
        x += w[i];
        if (i + 1 < keys.size()) {
          RECT pr = {x, y, x + plus, y + h};
          Txt(dc, u.hUi, t.textDim, pr, L"+", DT_CENTER | DT_VCENTER | DT_SINGLELINE);
          x += plus;
        }
      }
      RECT cap = {card.left + S(16), y + h + S(18), card.right - S(16), y + h + S(40)};
      if (A().hotkeyOk)
        Txt(dc, u.hUiSmall, t.textDim, cap, L"in any app", DT_CENTER | DT_SINGLELINE);
      else
        Txt(dc, u.hUiSmall, t.error, cap, L"That shortcut is taken — choose another in Settings",
            DT_CENTER | DT_SINGLELINE);
      break;
    }
    case 2: {  // a list with the second row selected, plus the Enter key
      int rowH = S(36), gap = S(4), listW = S(236);
      int x = cx - (listW + S(20) + S(76)) / 2;
      int y = cy - (3 * rowH + 2 * gap) / 2;
      const wchar_t* rows[3] = {L"Meeting at 3pm", L"https://example.com", L"Quarterly notes"};
      RECT selRow{};
      for (int i = 0; i < 3; i++) {
        RECT r = {x, y + i * (rowH + gap), x + listW, y + i * (rowH + gap) + rowH};
        if (i == 1) {
          selRow = r;
          FillRR(gr, r, u.rad, t.sel);
          StrokeRR(gr, r, u.rad, t.stroke, t.ringW);
        }
        RECT tr = {r.left + S(12), r.top, r.right - S(8), r.bottom};
        Txt(dc, u.hUi, t.text, tr, rows[i], DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
      }
      int kx = x + listW + S(20);
      RECT key = {kx, selRow.top + S(2), kx + S(76), selRow.bottom - S(4)};
      DrawKey(dc, gr, key, L"Enter");
      break;
    }
    default: {  // a pinned item, and a lock
      int rowW = S(210), rowH = S(44);
      int x = card.left + S(30);
      int y = cy - rowH / 2;
      RECT r = {x, y, x + rowW, y + rowH};
      FillRR(gr, r, u.rad, t.sel);
      StrokeRR(gr, r, u.rad, t.stroke, t.ringW);
      RECT tr = {r.left + S(12), r.top, r.right - S(36), r.bottom};
      Txt(dc, u.hUi, t.text, tr, L"Quarterly notes", DT_LEFT | DT_VCENTER | DT_SINGLELINE);
      // pin: a round head and a needle
      int px = r.right - S(22), py = r.top + S(15);
      Gdiplus::Pen needle(Gc(t.accent), 2.0f);
      gr.DrawLine(&needle, px, py + S(5), px - S(4), py + S(16));
      Gdiplus::SolidBrush head(Gc(t.accent));
      gr.FillEllipse(&head, px - S(6), py - S(6), S(12), S(12));

      // lock: shackle + body
      int lx = card.right - S(30) - S(120) / 2 - S(0);
      lx = card.right - S(100);
      int ly = cy - S(30);
      Gdiplus::Pen shackle(Gc(t.accent), 3.0f);
      gr.DrawArc(&shackle, lx + S(8), ly, S(20), S(24), 180, 180);
      RECT body = {lx, ly + S(14), lx + S(36), ly + S(40)};
      FillRR(gr, body, S(5), t.accent);
      Gdiplus::SolidBrush hole(Gc(t.chipText));
      gr.FillEllipse(&hole, lx + S(15), ly + S(23), S(6), S(6));
      RECT cap = {lx - S(30), ly + S(46), lx + S(66), ly + S(66)};
      Txt(dc, u.hUiSmall, t.textDim, cap, L"Stays on this PC", DT_CENTER | DT_SINGLELINE);
      break;
    }
  }
}

// ---------------------------------------------------------------- layout + painting

void Layout() {
  HDC dc = GetDC(g.hwnd);
  UiCtx& u = U();
  int w = S(kClientW), m = S(kMargin);
  g.rCard = {m, S(24), w - m, S(24) + S(152)};
  int by = S(kClientH) - S(24) - S(36);
  int nextW = TW(dc, u.hUiBold, L"Get started") + S(40);
  g.rNext = {w - m - nextW, by, w - m, by + S(36)};
  int backW = TW(dc, u.hUi, L"Back") + S(36);
  g.rBack = {g.rNext.left - S(8) - backW, by, g.rNext.left - S(8), by + S(36)};
  int skipW = TW(dc, u.hUi, L"Skip tutorial") + S(16);
  g.rSkip = {m, by, m + skipW, by + S(36)};
  ReleaseDC(g.hwnd, dc);
}

void Button(HDC dc, Gdiplus::Graphics& gr, RECT r, const wchar_t* label, int id, bool primary,
            bool link) {
  UiCtx& u = U();
  Theme& t = u.th;
  bool hov = g.hover == id;
  if (primary) {
    FillRR(gr, r, u.rad, hov ? Mix(t.accent, t.text, 12) : t.accent);
    Txt(dc, u.hUiBold, t.chipText, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  } else if (link) {
    Txt(dc, u.hUi, hov ? t.text : t.textDim, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  } else {
    FillRR(gr, r, u.rad, hov ? t.hover : t.surface);
    StrokeRR(gr, r, u.rad, t.sep, 1);
    Txt(dc, u.hUi, t.text, r, label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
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
  HBRUSH bg = CreateSolidBrush(t.bg);
  FillRect(dc, &rc, bg);
  DeleteObject(bg);
  {
    Gdiplus::Graphics gr(dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    FillRR(gr, g.rCard, u.radCard, t.surface);
    StrokeRR(gr, g.rCard, u.radCard, t.sep, 1);
    DrawPage(dc, gr);

    int m = S(kMargin);
    RECT title = {m, g.rCard.bottom + S(20), rc.right - m, g.rCard.bottom + S(56)};
    Txt(dc, u.hTitle, t.text, title, Title(g.page), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    RECT body = {m + S(16), title.bottom + S(4), rc.right - m - S(16), title.bottom + S(76)};
    Txt(dc, u.hUi, t.textDim, body, Body(g.page), DT_CENTER | DT_TOP | DT_WORDBREAK);

    // progress dots
    int dots = kPages, d = S(8), gap = S(10);
    int total = dots * d + (dots - 1) * gap;
    int dx = (rc.right - total) / 2;
    int dy = g.rNext.top + (g.rNext.bottom - g.rNext.top - d) / 2;
    for (int i = 0; i < dots; i++) {
      Gdiplus::SolidBrush b(Gc(i == g.page ? t.accent : t.scrollbar));
      gr.FillEllipse(&b, dx + i * (d + gap), dy, d, d);
    }

    Button(dc, gr, g.rSkip, L"Skip tutorial", B_SKIP, false, true);
    if (g.page > 0) Button(dc, gr, g.rBack, L"Back", B_BACK, false, false);
    Button(dc, gr, g.rNext, g.page == kPages - 1 ? L"Get started" : L"Next", B_NEXT, true, false);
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
  if (g.page >= kPages - 1) {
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
  if (g.page > 0 && In(g.rBack, x, y)) return B_BACK;
  if (In(g.rNext, x, y)) return B_NEXT;
  return B_NONE;
}

void Press(int id) {
  if (id == B_SKIP) DestroyWindow(g.hwnd);
  else if (id == B_BACK) Back();
  else if (id == B_NEXT) Next();
}

void CycleFocus(int dir) {
  int order[3] = {B_SKIP, B_BACK, B_NEXT};
  int idx = 2;
  for (int i = 0; i < 3; i++)
    if (order[i] == g.focus) idx = i;
  for (int step = 0; step < 3; step++) {
    idx = (idx + dir + 3) % 3;
    if (order[idx] == B_BACK && g.page == 0) continue;
    g.focus = order[idx];
    break;
  }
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
      RECT wr{0, 0, S(kClientW), S(kClientH)};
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

void ShowTutorial() {
  if (g.hwnd) {
    SetForegroundWindow(g.hwnd);
    return;
  }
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
    wc.hIconSm = A().hIconApp;
    RegisterClassExW(&wc);
    registered = true;
  }
  HWND hw = CreateWindowExW(0, kClass, L"Welcome to ClipVault",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT,
                            S(kClientW), S(kClientH), nullptr, nullptr, GetModuleHandleW(nullptr),
                            nullptr);
  if (hw) {
    ShowWindow(hw, SW_SHOW);
    SetForegroundWindow(hw);
    SetFocus(hw);
  }
}

}  // namespace cv
