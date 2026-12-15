#include "settings_window.h"
#include "app.h"
#include "popup.h"

#include <objidl.h>
#include <gdiplus.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>

namespace cv {

namespace {

constexpr wchar_t kClass[] = L"ClipVaultSettings";
// Layout tokens (DIP). Everything sits on the guide's 4 px grid.
constexpr int kW = 480;        // default client width
constexpr int kMinW = 460;     // minimum client width
constexpr int kMargin = 16;    // outer margin / card inset
constexpr int kLabelW = 168;   // label column width in "label + control" rows
constexpr int kCtlX = kMargin + 16 + kLabelW + 8;  // control column x
constexpr int kRow = 28;       // checkbox row pitch
constexpr int kFieldRow = 32;  // label + combo row pitch
constexpr int kCtlH = 28;      // combo height
constexpr int kCheckH = 24;    // checkbox height

enum CtrlId {
  ID_STARTWIN = 1000,
  ID_STARTBG,
  ID_TRAY,
  ID_HOTKEY,
  ID_AUTOPASTE,
  ID_MAXITEMS,
  ID_IMAGEBUDGET,
  ID_PERSIST,
  ID_DUP,
  ID_AUTOCLEAN,
  ID_PAUSE,
  ID_CLEAREXIT,
  ID_EXCLUDE,
  ID_THEME,
  ID_HOVERPREVIEW,
  ID_COMPACT,
  ID_CLEARUNPIN,
  ID_CLEARALL,
  ID_SAVE,
  ID_CANCEL,
};

// anchor modes for the layout table
enum { A_LEFT = 0, A_RIGHT = 1, A_STRETCH = 2, A_BOTTOM_L = 3, A_BOTTOM_R = 4 };

struct SettingsUi {
  HWND hwnd = nullptr;
  HWND hotkeyBtn = nullptr;
  HWND statusLabel = nullptr;
  bool hotkeyConflict = false;
  bool capturing = false;
  // Fonts are always read live from A().ui (ApplyDpi may recreate them while
  // this window is open — caching HFONTs here would hold deleted handles).
  HBRUSH bgBrush = nullptr, surfaceBrush = nullptr;
  COLORREF bgFrom = 0, surfaceFrom = 0;
  UiCtx* u = nullptr;
};

SettingsUi g_ui;

struct Pending {
  UINT mods = 0, vk = 0;
  bool hotkeyChanged = false;
};
Pending g_pending;

struct Section {
  const wchar_t* title;
  int top, bottom;  // DIP
};
std::vector<Section> g_sections;

// layout table: every child control, DIP coordinates, anchoring
struct Laid {
  HWND h;
  int xd, yd, wd, hd;
  int anchor;
  int fontKind;  // 0 = regular, 1 = bold (for live WM_SETFONT refresh)
};
std::vector<Laid> g_laid;
int g_contentH = 0;  // total content height, DIP

void RegisterLaid(HWND h, int xd, int yd, int wd, int hd, int anchor, int fontKind = 0) {
  g_laid.push_back({h, xd, yd, wd, hd, anchor, fontKind});
}

// Re-send current fonts after a theme/DPI change recreated them under us.
void RefreshFonts() {
  if (!g_ui.u) return;
  for (auto& L : g_laid)
    SendMessageW(L.h, WM_SETFONT, (WPARAM)(L.fontKind ? g_ui.u->hUiBold : g_ui.u->hUi), TRUE);
  InvalidateRect(g_ui.hwnd, nullptr, TRUE);
}

HBRUSH ThemedBrush(HBRUSH& brush, COLORREF& from, COLORREF now) {
  if (!brush || from != now) {  // theme switch: rebuild, don't reuse
    if (brush) DeleteObject(brush);
    brush = CreateSolidBrush(now);
    from = now;
  }
  return brush;
}

void Reposition() {
  if (!g_ui.hwnd || !g_ui.u) return;
  UiCtx& u = *g_ui.u;
  RECT rc;
  GetClientRect(g_ui.hwnd, &rc);
  int cw = rc.right, ch = rc.bottom;
  for (auto& L : g_laid) {
    int x, y, w, h;
    switch (L.anchor) {
      case A_RIGHT:
        x = cw - u.S(L.xd) - u.S(L.wd); y = u.S(L.yd); w = u.S(L.wd); h = u.S(L.hd); break;
      case A_STRETCH:
        // keep the card's inner padding (16 DIP) on the right side too
        x = u.S(L.xd); y = u.S(L.yd); w = cw - u.S(L.xd) - u.S(kMargin + 16); h = u.S(L.hd); break;
      case A_BOTTOM_L:
        x = u.S(L.xd); y = ch - u.S(L.yd); w = u.S(L.wd); h = u.S(L.hd); break;
      case A_BOTTOM_R:
        x = cw - u.S(L.xd) - u.S(L.wd); y = ch - u.S(L.yd); w = u.S(L.wd); h = u.S(L.hd); break;
      default:
        x = u.S(L.xd); y = u.S(L.yd); w = u.S(L.wd); h = u.S(L.hd);
    }
    SetWindowPos(L.h, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

// ---------------- control helpers ----------------
void UpdateHotkeyStatus();

void SetCtrlTheme(HWND h, const wchar_t* theme = L"DarkMode_Explorer") {
  // Dark visual styles draw their own (white) label text — they must only be
  // applied in the dark theme, otherwise light-mode labels become unreadable.
  if (!g_ui.u || !g_ui.u->th.dark) return;
  SetWindowTheme(h, theme, nullptr);
}

HWND AddCheck(HWND parent, int id, const wchar_t* label, int xd, int yd, int wd) {
  UiCtx& u = *g_ui.u;
  HWND h = CreateWindowExW(0, L"BUTTON", label,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, u.S(xd),
                           u.S(yd), u.S(wd), u.S(kCheckH), parent, (HMENU)(INT_PTR)id, nullptr,
                           nullptr);
  SendMessageW(h, WM_SETFONT, (WPARAM)u.hUi, TRUE);
  SetCtrlTheme(h);
  RegisterLaid(h, xd, yd, wd, kCheckH, A_LEFT);
  return h;
}

HWND AddLabel(HWND parent, const wchar_t* text, int xd, int yd, int wd, int hd, bool bold) {
  UiCtx& u = *g_ui.u;
  HWND h = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE, u.S(xd), u.S(yd),
                           u.S(wd), u.S(hd), parent, nullptr, nullptr, nullptr);
  SendMessageW(h, WM_SETFONT, (WPARAM)(bold ? u.hUiBold : u.hUi), TRUE);
  RegisterLaid(h, xd, yd, wd, hd, A_LEFT, bold ? 1 : 0);
  return h;
}

HWND AddCombo(HWND parent, int id, int xd, int yd, int wd) {
  UiCtx& u = *g_ui.u;
  HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                           u.S(xd), u.S(yd), u.S(wd), u.S(240), parent,
                           (HMENU)(INT_PTR)id, nullptr, nullptr);
  SendMessageW(h, WM_SETFONT, (WPARAM)u.hUi, TRUE);
  SetCtrlTheme(h, L"DarkMode_CFD");
  RegisterLaid(h, xd, yd, wd, kCtlH, A_LEFT);
  return h;
}

HWND AddButton(HWND parent, int id, const wchar_t* label, int xd, int yd, int wd, int hd,
               int anchor) {
  UiCtx& u = *g_ui.u;
  HWND h = CreateWindowExW(0, L"BUTTON", label,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | BS_OWNERDRAW,
                           u.S(xd), u.S(yd), u.S(wd), u.S(hd), parent,
                           (HMENU)(INT_PTR)id, nullptr, nullptr);
  SendMessageW(h, WM_SETFONT, (WPARAM)u.hUi, TRUE);
  RegisterLaid(h, xd, yd, wd, hd, anchor);
  return h;
}

void AddComboItem(HWND h, const wchar_t* text) { SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)text); }

int ComboSel(HWND h) { return (int)SendMessageW(h, CB_GETCURSEL, 0, 0); }
void ComboSetSel(HWND h, int idx) { SendMessageW(h, CB_SETCURSEL, idx, 0); }

// ---------------- owner-drawn buttons ----------------

void PaintButton(HWND hwnd, DRAWITEMSTRUCT* dis) {
  UiCtx& u = *g_ui.u;
  Theme& t = u.th;
  HDC dc = dis->hDC;
  RECT rc = dis->rcItem;
  int id = (int)dis->CtlID;
  bool pressed = (dis->itemState & ODS_SELECTED) != 0;
  bool hotkey = id == ID_HOTKEY;

  wchar_t text[128];
  GetWindowTextW(dis->hwndItem, text, 128);

  // parent-background fill over the whole item rect first, so the corners
  // outside the rounded path are correct regardless of the class brush
  HBRUSH bg = CreateSolidBrush(t.bg);
  FillRect(dc, &rc, bg);
  DeleteObject(bg);

  auto path = [&](int inset) {
    auto p = std::make_unique<Gdiplus::GraphicsPath>();
    int x = rc.left + inset, y = rc.top + inset;
    int w = rc.right - rc.left - inset * 2, h = rc.bottom - rc.top - inset * 2;
    int r = u.rad;  // control radius (6)
    int d = r * 2;
    if (d > w) d = w;
    if (d > h) d = h;
    p->AddArc(x, y, d, d, 180, 90);
    p->AddArc(x + w - d, y, d, d, 270, 90);
    p->AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p->AddArc(x, y + h - d, d, d, 90, 90);
    p->CloseFigure();
    return p;
  };

  Gdiplus::Graphics g(dc);
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  COLORREF fill, border, txt;
  if (hotkey) {
    fill = t.surface;
    border = g_ui.capturing ? t.accent : t.sep;
    txt = g_ui.capturing ? t.accent : t.text;
  } else if (id == ID_SAVE) {
    fill = pressed ? Mix(t.accent, t.bg, 30) : t.accent;  // the one filled primary
    border = fill;
    txt = t.chipText;
  } else if (id == ID_CLEARALL || id == ID_CLEARUNPIN) {
    fill = pressed ? t.hover : t.surface;
    border = t.sep;
    txt = id == ID_CLEARALL ? t.error : t.text;  // danger variant for the destructive one
  } else {
    fill = pressed ? t.hover : t.surface;
    border = t.sep;
    txt = t.text;
  }

  // keyboard focus gets the guide's 2 px accent ring (never removed)
  bool focused = (dis->itemState & ODS_FOCUS) != 0 && !hotkey && id != ID_SAVE;
  if (focused) border = t.accent;
  auto p = path(0);
  Gdiplus::SolidBrush b(Gdiplus::Color(GetRValue(fill), GetGValue(fill), GetBValue(fill)));
  g.FillPath(&b, p.get());
  bool ring = (hotkey && g_ui.capturing) || focused;
  auto pb = path(ring ? 1 : 0);
  Gdiplus::Pen pen(Gdiplus::Color(GetRValue(border), GetGValue(border), GetBValue(border)),
                   ring ? 2.0f : 1.0f);
  g.DrawPath(&pen, pb.get());

  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, txt);
  HFONT old = (HFONT)SelectObject(dc, id == ID_SAVE ? u.hUiBold : u.hUi);
  DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
  SelectObject(dc, old);
}

// ---------------- values ----------------

// Reflect whether the shown shortcut can actually be registered. An unchanged
// combo keeps the app's real registration state; a new combo is probed against
// the system (it cannot collide with our own id-1 registration unless identical).
void UpdateHotkeyStatus() {
  if (!g_ui.statusLabel) return;
  Settings& st = Settings::I();
  UINT mods = g_pending.hotkeyChanged ? g_pending.mods : st.hotkeyMods;
  UINT vk = g_pending.hotkeyChanged ? g_pending.vk : st.hotkeyVk;
  bool unchanged = !g_pending.hotkeyChanged || (mods == st.hotkeyMods && vk == st.hotkeyVk);
  bool ok = unchanged ? A().hotkeyOk
                      : RegisterHotKey(g_ui.hwnd, 0x7FFF, mods | MOD_NOREPEAT, vk) != 0;
  if (!unchanged && ok) UnregisterHotKey(g_ui.hwnd, 0x7FFF);
  g_ui.hotkeyConflict = !ok;
  SetWindowTextW(g_ui.statusLabel,
                 ok ? L"" : L"This shortcut is already in use by another program.");
  InvalidateRect(g_ui.statusLabel, nullptr, TRUE);
}

void LoadValues() {
  Settings& s = Settings::I();
  auto chk = [&](int id, bool v) {
    CheckDlgButton(g_ui.hwnd, id, v ? BST_CHECKED : BST_UNCHECKED);
  };
  chk(ID_STARTWIN, s.startWithWindows);
  chk(ID_STARTBG, s.startInBackground);
  chk(ID_TRAY, s.showTray);
  chk(ID_AUTOPASTE, s.autoPaste);
  chk(ID_PERSIST, s.persist);
  chk(ID_PAUSE, s.pauseMonitoring);
  chk(ID_CLEAREXIT, s.clearOnExit);
  chk(ID_COMPACT, s.compactRows);
  chk(ID_HOVERPREVIEW, s.hoverPreview);

  HWND cb;
  cb = GetDlgItem(g_ui.hwnd, ID_MAXITEMS);
  ComboSetSel(cb, s.maxItems <= 25 ? 0 : s.maxItems <= 50 ? 1 : s.maxItems <= 100 ? 2
                                                     : s.maxItems <= 200          ? 3
                                                                                  : 4);
  cb = GetDlgItem(g_ui.hwnd, ID_IMAGEBUDGET);
  ComboSetSel(cb, s.maxImageMB <= 100 ? 0 : s.maxImageMB <= 200 ? 1
                                              : s.maxImageMB <= 500 ? 2
                                                                    : 3);
  cb = GetDlgItem(g_ui.hwnd, ID_DUP);
  ComboSetSel(cb, s.dupMode);
  cb = GetDlgItem(g_ui.hwnd, ID_AUTOCLEAN);
  ComboSetSel(cb, s.autoCleanDays == 0 ? 0 : s.autoCleanDays <= 1 ? 1
                                                     : s.autoCleanDays <= 3 ? 2
                                                     : s.autoCleanDays <= 7 ? 3 : 4);
  cb = GetDlgItem(g_ui.hwnd, ID_THEME);
  ComboSetSel(cb, s.themeMode);

  SetWindowTextW(g_ui.hotkeyBtn, HotkeyToString(s.hotkeyMods, s.hotkeyVk).c_str());
  InvalidateRect(g_ui.hotkeyBtn, nullptr, TRUE);
  UpdateHotkeyStatus();

  wstring excl;
  for (auto& e : s.excludedApps) {
    excl += e;
    excl += L"\r\n";
  }
  SetWindowTextW(GetDlgItem(g_ui.hwnd, ID_EXCLUDE), excl.c_str());
}

void SaveValues() {
  Settings& s = Settings::I();
  // A new shortcut another program already owns would leave the user with no
  // working shortcut at all: refuse to save until it is changed or reverted.
  bool newCombo = g_pending.hotkeyChanged &&
                  (g_pending.mods != s.hotkeyMods || g_pending.vk != s.hotkeyVk);
  if (newCombo) UpdateHotkeyStatus();  // re-probe: the other app may have exited
  if (newCombo && g_ui.hotkeyConflict) {
    MessageBoxW(g_ui.hwnd,
                L"The shortcut you picked is already used by another program, so it "
                L"would not work.\n\nClick the shortcut box and press a different "
                L"combination, or press Esc there to keep the current one.",
                L"ClipVault", MB_OK | MB_ICONWARNING);
    return;
  }
  auto chk = [&](int id) { return IsDlgButtonChecked(g_ui.hwnd, id) == BST_CHECKED; };
  s.startWithWindows = chk(ID_STARTWIN);
  s.startInBackground = chk(ID_STARTBG);
  s.showTray = chk(ID_TRAY);
  s.autoPaste = chk(ID_AUTOPASTE);
  s.persist = chk(ID_PERSIST);
  s.pauseMonitoring = chk(ID_PAUSE);
  s.clearOnExit = chk(ID_CLEAREXIT);
  s.compactRows = chk(ID_COMPACT);
  s.hoverPreview = chk(ID_HOVERPREVIEW);

  static const int items[5] = {25, 50, 100, 200, 500};
  int sel = ComboSel(GetDlgItem(g_ui.hwnd, ID_MAXITEMS));
  if (sel >= 0 && sel < 5) s.maxItems = items[sel];
  static const int budgets[4] = {100, 200, 500, 1024};
  sel = ComboSel(GetDlgItem(g_ui.hwnd, ID_IMAGEBUDGET));
  if (sel >= 0 && sel < 4) s.maxImageMB = budgets[sel];
  sel = ComboSel(GetDlgItem(g_ui.hwnd, ID_DUP));
  if (sel >= 0) s.dupMode = sel;
  static const int days[5] = {0, 1, 3, 7, 30};
  sel = ComboSel(GetDlgItem(g_ui.hwnd, ID_AUTOCLEAN));
  if (sel >= 0 && sel < 5) s.autoCleanDays = days[sel];
  sel = ComboSel(GetDlgItem(g_ui.hwnd, ID_THEME));
  if (sel >= 0) s.themeMode = sel;

  if (g_pending.hotkeyChanged) {
    s.hotkeyMods = g_pending.mods;
    s.hotkeyVk = g_pending.vk;
  }

  wchar_t buf[4096];
  GetWindowTextW(GetDlgItem(g_ui.hwnd, ID_EXCLUDE), buf, 4096);
  s.excludedApps.clear();
  wchar_t* ctx = nullptr;
  wchar_t* tok = wcstok_s(buf, L"\r\n", &ctx);
  while (tok) {
    wstring t = ToLowerW(tok);
    size_t b = t.find_first_not_of(L" \t");
    if (b != wstring::npos) {
      size_t e = t.find_last_not_of(L" \t");
      s.excludedApps.push_back(t.substr(b, e - b + 1));
    }
    tok = wcstok_s(nullptr, L"\r\n", &ctx);
  }

  s.Save();
  s.ApplyRunKey();
  PostMessageW(A().hwndMain, WM_APP_SETTINGS_SAVED, 0, 0);
  DestroyWindow(g_ui.hwnd);
}

// ---------------- hotkey capture ----------------

LRESULT CALLBACK HotkeyBtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  switch (m) {
    case WM_SYSCHAR:  // Alt+key: no menu here, so DefWindowProc would only beep
      if (g_ui.capturing || (GetKeyState(VK_MENU) & 0x8000)) return 0;
      break;
    case WM_SYSKEYUP:  // releasing Alt after a capture must not enter menu mode
      if (w == VK_MENU || w == VK_F10) return 0;
      break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {  // Alt combinations arrive as WM_SYSKEYDOWN
      if (!g_ui.capturing) break;
      UINT vk = (UINT)w;
      if (vk == VK_ESCAPE) {
        g_ui.capturing = false;
        Settings& s = Settings::I();
        SetWindowTextW(h, HotkeyToString(s.hotkeyMods, s.hotkeyVk).c_str());
        InvalidateRect(h, nullptr, TRUE);
        return 0;
      }
      if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN ||
          vk == VK_RWIN)
        return 0;
      UINT mods = 0;
      if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
      if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
      if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
      if (GetKeyState(VK_LWIN) & 0x8000 || GetKeyState(VK_RWIN) & 0x8000) mods |= MOD_WIN;
      if (!mods) return 0;  // require a modifier so the hotkey cannot eat typing
      g_pending.mods = mods;
      g_pending.vk = vk;
      g_pending.hotkeyChanged = true;
      g_ui.capturing = false;
      SetWindowTextW(h, HotkeyToString(mods, vk).c_str());
      InvalidateRect(h, nullptr, TRUE);
      UpdateHotkeyStatus();
      return 0;
    }
    case WM_SETFOCUS: {
      if (g_ui.capturing) break;
      g_ui.capturing = true;
      SetWindowTextW(h, L"Press keys…  (Esc cancels)");
      InvalidateRect(h, nullptr, TRUE);
      DefSubclassProc(h, m, w, l);
      return 0;
    }
    case WM_KILLFOCUS: {
      if (g_ui.capturing) {
        g_ui.capturing = false;
        Settings& s = Settings::I();
        SetWindowTextW(h, HotkeyToString(s.hotkeyMods, s.hotkeyVk).c_str());
        InvalidateRect(h, nullptr, TRUE);
      }
      break;
    }
  }
  return DefSubclassProc(h, m, w, l);
}

// ---------------- window proc ----------------

// Title bar: dark/light flag plus themed caption, text and border colors.
// The color attributes (34/35/36) are Windows 11; older systems reject them
// harmlessly and keep the standard caption.
void ApplyDwmFrame(HWND hwnd) {
  if (!g_ui.u) return;
  Theme& t = g_ui.u->th;
  BOOL dark = t.dark ? TRUE : FALSE;
  DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
  DWORD pref = 2;
  DwmSetWindowAttribute(hwnd, 33, &pref, sizeof(pref));
  COLORREF caption = t.surface, text = t.text, border = t.sep;
  DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
  DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
  DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
}

LRESULT CALLBACK SettingsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE: {
      g_ui.hwnd = hwnd;
      UiCtx& u = A().ui;
      g_ui.u = &A().ui;
      g_ui.bgBrush = CreateSolidBrush(u.th.bg);
      g_ui.bgFrom = u.th.bg;
      g_ui.surfaceBrush = CreateSolidBrush(u.th.surface);
      g_ui.surfaceFrom = u.th.surface;

      ApplyDwmFrame(hwnd);

      g_sections.clear();
      g_laid.clear();
      int y = 16;

      auto beginSection = [&](const wchar_t* title) {
        g_sections.push_back({title, y, 0});
        y += 32;  // 8 padding + 20 title + 4 gap
      };
      auto endSection = [&] {
        y += 8;
        g_sections.back().bottom = y;
        y += 12;  // gap between cards
      };
      const int kPad = kMargin + 16;  // card content x
      const int kFullW = kW - 2 * kPad;

      // ---- General ----
      beginSection(L"General");
      AddCheck(hwnd, ID_STARTWIN, L"Start with Windows", kPad, y, kFullW); y += kRow;
      AddCheck(hwnd, ID_STARTBG, L"Start minimized (background only)", kPad, y, kFullW); y += kRow;
      AddCheck(hwnd, ID_TRAY, L"Show system tray icon", kPad, y, kFullW); y += kRow;
      AddCheck(hwnd, ID_AUTOPASTE, L"Paste immediately on selection (Ctrl+V)", kPad, y,
               kFullW); y += kRow;
      AddLabel(hwnd, L"Global shortcut", kPad, y + 6, kLabelW, 20, false);
      g_ui.hotkeyBtn = AddButton(hwnd, ID_HOTKEY, L"", kCtlX, y, 176, 32, A_LEFT);
      SetWindowSubclass(g_ui.hotkeyBtn, HotkeyBtnProc, 1, 0);
      y += 36;
      g_ui.statusLabel = AddLabel(hwnd, L"", kPad, y, kFullW, 20, false);
      y += 20;
      endSection();

      // ---- Appearance ----
      beginSection(L"Appearance");
      AddLabel(hwnd, L"Theme", kPad, y + 4, kLabelW, 20, false);
      HWND cb = AddCombo(hwnd, ID_THEME, kCtlX, y, 160);
      AddComboItem(cb, L"System");
      AddComboItem(cb, L"Dark (default)");
      AddComboItem(cb, L"Light");
      y += kFieldRow;
      AddCheck(hwnd, ID_COMPACT, L"Compact item spacing", kPad, y, kFullW); y += kRow;
      AddCheck(hwnd, ID_HOVERPREVIEW, L"Large preview when hovering images", kPad, y,
               kFullW); y += kRow;
      endSection();

      // ---- History & storage ----
      beginSection(L"History && storage");
      AddLabel(hwnd, L"Maximum entries", kPad, y + 4, kLabelW, 20, false);
      cb = AddCombo(hwnd, ID_MAXITEMS, kCtlX, y, 160);
      AddComboItem(cb, L"25 (default)");
      AddComboItem(cb, L"50");
      AddComboItem(cb, L"100");
      AddComboItem(cb, L"200");
      AddComboItem(cb, L"500");
      y += kFieldRow;
      AddLabel(hwnd, L"Image storage budget", kPad, y + 4, kLabelW, 20, false);
      cb = AddCombo(hwnd, ID_IMAGEBUDGET, kCtlX, y, 160);
      AddComboItem(cb, L"100 MB");
      AddComboItem(cb, L"200 MB (default)");
      AddComboItem(cb, L"500 MB");
      AddComboItem(cb, L"1 GB");
      y += kFieldRow;
      AddCheck(hwnd, ID_PERSIST, L"Save clipboard history between restarts", kPad, y,
               kFullW); y += kRow;
      AddLabel(hwnd, L"Duplicate copies", kPad, y + 4, kLabelW, 20, false);
      cb = AddCombo(hwnd, ID_DUP, kCtlX, y, kW - kCtlX - kPad);
      AddComboItem(cb, L"Move existing to top");
      AddComboItem(cb, L"Keep existing in place");
      AddComboItem(cb, L"Allow duplicates");
      y += kFieldRow;
      AddLabel(hwnd, L"Automatic cleanup", kPad, y + 4, kLabelW, 20, false);
      cb = AddCombo(hwnd, ID_AUTOCLEAN, kCtlX, y, kW - kCtlX - kPad);
      AddComboItem(cb, L"Never");
      AddComboItem(cb, L"After 1 day");
      AddComboItem(cb, L"After 3 days");
      AddComboItem(cb, L"After 7 days");
      AddComboItem(cb, L"After 30 days");
      y += kFieldRow + 2;
      AddButton(hwnd, ID_CLEARUNPIN, L"Clear unpinned", kPad, y, 128, 32, A_LEFT);
      AddButton(hwnd, ID_CLEARALL, L"Clear all", kPad + 136, y, 104, 32, A_LEFT);
      y += 36;
      endSection();

      // ---- Privacy ----
      beginSection(L"Privacy");
      AddCheck(hwnd, ID_PAUSE, L"Pause clipboard monitoring", kPad, y, kFullW); y += kRow;
      AddCheck(hwnd, ID_CLEAREXIT, L"Clear history on application exit", kPad, y,
               kFullW); y += kRow;
      // two-line label: full height reserved so nothing overlaps the edit below
      AddLabel(hwnd, L"Excluded apps \x2014 one process name per line. Nothing copied from "
                     L"these is recorded (e.g. keepass.exe):",
               kPad, y + 2, kFullW, 40, false);
      y += 44;
      HWND ex = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                                    ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                                u.S(kPad), u.S(y), u.S(kFullW), u.S(56),
                                hwnd, (HMENU)(INT_PTR)ID_EXCLUDE, nullptr, nullptr);
      SendMessageW(ex, WM_SETFONT, (WPARAM)u.hUi, TRUE);
      SetCtrlTheme(ex, L"DarkMode_CFD");
      RegisterLaid(ex, kPad, y, kFullW, 56, A_STRETCH);
      y += 60;
      endSection();

      // ---- About ----
      beginSection(L"About");
      AddLabel(hwnd, L"ClipVault 1.4.0 \x2014 a lightweight native Windows clipboard manager",
               kPad, y, kFullW, 20, true);
      y += 24;
      AddLabel(hwnd, L"github.com/orchill/clipvault \xB7 MIT License", kPad, y,
               kFullW, 20, false);
      y += 24;
      endSection();

      // ---- action row (bottom anchored) ----
      g_contentH = y + 52;
      AddButton(hwnd, ID_SAVE, L"Save", 128, 44, 104, 32, A_BOTTOM_R);
      AddButton(hwnd, ID_CANCEL, L"Cancel", 16, 44, 104, 32, A_BOTTOM_R);

      RECT wr{0, 0, u.S(kW), u.S(g_contentH)};
      AdjustWindowRectEx(&wr,
                         WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX,
                         FALSE, 0);
      SetWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                   SWP_NOMOVE | SWP_NOZORDER);

      LoadValues();
      Reposition();
      return 0;
    }

    case WM_GETMINMAXINFO: {
      // never allow shrinking below the laid-out content
      UiCtx& u = A().ui;
      auto* mmi = (MINMAXINFO*)lParam;
      RECT wr{0, 0, u.S(kMinW), u.S(g_contentH)};
      AdjustWindowRectEx(&wr,
                         WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX,
                         FALSE, 0);
      mmi->ptMinTrackSize.x = wr.right - wr.left;
      mmi->ptMinTrackSize.y = wr.bottom - wr.top;
      return 0;
    }

    case WM_SIZE:
      Reposition();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;

    case WM_ERASEBKGND:
      return TRUE;  // fully custom-painted: background is drawn in WM_PAINT

    case WM_PAINT: {
      // full repaint every time: background + section cards + headers.
      // (relying on WM_ERASEBKGND alone tiled fragments across resized areas)
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      UiCtx& u = *g_ui.u;
      Theme& t = u.th;
      RECT rc;
      GetClientRect(hwnd, &rc);
      HBRUSH bg = CreateSolidBrush(t.bg);
      FillRect(dc, &rc, bg);
      DeleteObject(bg);
      SetBkMode(dc, TRANSPARENT);
      for (auto& sec : g_sections) {
        auto path = std::make_unique<Gdiplus::GraphicsPath>();
        int x = u.S(kMargin);
        int w = rc.right - 2 * u.S(kMargin);
        int y0 = u.S(sec.top), h = u.S(sec.bottom - sec.top);
        int r = u.radCard;  // cards use the 12 radius
        int d = r * 2;
        if (d > w) d = w;
        if (d > h) d = h;
        path->AddArc(x, y0, d, d, 180, 90);
        path->AddArc(x + w - d, y0, d, d, 270, 90);
        path->AddArc(x + w - d, y0 + h - d, d, d, 0, 90);
        path->AddArc(x, y0 + h - d, d, d, 90, 90);
        path->CloseFigure();
        Gdiplus::Graphics g(dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Gdiplus::Color(GetRValue(t.sep), GetGValue(t.sep), GetBValue(t.sep)));
        g.DrawPath(&pen, path.get());
        HFONT old = (HFONT)SelectObject(dc, u.hUiBold);  // section titles: semibold text
        SetTextColor(dc, t.text);
        RECT rcH = {x + u.S(16), y0 + u.S(8), x + w, y0 + u.S(28)};
        DrawTextW(dc, sec.title, -1, &rcH, DT_LEFT | DT_SINGLELINE);
        SelectObject(dc, old);
      }
      EndPaint(hwnd, &ps);
      return 0;
    }

    case WM_DRAWITEM:
      PaintButton(hwnd, (DRAWITEMSTRUCT*)lParam);
      return TRUE;

    case WM_COMMAND: {
      int id = LOWORD(wParam);
      switch (id) {
        case ID_SAVE:
          SaveValues();
          return 0;
        case ID_CANCEL:
          DestroyWindow(hwnd);
          return 0;
        case ID_HOTKEY:
          SetFocus(g_ui.hotkeyBtn);
          return 0;
        case ID_CLEARUNPIN:
          A().history.ClearUnpinned();
          A().SchedulePersist();
          PopupRefresh();
          return 0;
        case ID_CLEARALL:
          // destructive and includes pinned items: confirm deliberately
          if (MessageBoxW(hwnd,
                          L"Delete the entire clipboard history, including pinned items?",
                          L"ClipVault", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
            A().history.ClearAll();
            A().SchedulePersist();
            PopupRefresh();
          }
          return 0;
      }
      break;
    }

    case WM_CTLCOLORSTATIC: {
      HDC dc = (HDC)wParam;
      SetBkColor(dc, A().ui.th.bg);
      SetTextColor(dc, A().ui.th.text);
      return (LRESULT)ThemedBrush(g_ui.bgBrush, g_ui.bgFrom, A().ui.th.bg);
    }
    case WM_CTLCOLORBTN: {
      // corners of owner-drawn buttons erase with the parent background
      return (LRESULT)ThemedBrush(g_ui.bgBrush, g_ui.bgFrom, A().ui.th.bg);
    }
    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wParam;
      SetBkColor(dc, A().ui.th.surface);
      SetTextColor(dc, A().ui.th.text);
      return (LRESULT)ThemedBrush(g_ui.surfaceBrush, g_ui.surfaceFrom, A().ui.th.surface);
    }
    case WM_CTLCOLORLISTBOX: {
      HDC dc = (HDC)wParam;
      SetBkColor(dc, A().ui.th.surface);
      SetTextColor(dc, A().ui.th.text);
      return (LRESULT)ThemedBrush(g_ui.surfaceBrush, g_ui.surfaceFrom, A().ui.th.surface);
    }

    case WM_SETTINGCHANGE:
      // theme/DPI may have been re-applied by the main window's handler: pick
      // up the new fonts and metrics, repaint with live colors, re-tint frame
      if (g_ui.u) {
        Reposition();
        RefreshFonts();
        ApplyDwmFrame(hwnd);
      }
      return 0;

    case WM_DPICHANGED: {
      RECT* r = (RECT*)lParam;
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      if (g_ui.u) {
        Reposition();
        RefreshFonts();
      }
      return 0;
    }

    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
      g_ui.hwnd = nullptr;
      if (g_ui.bgBrush) { DeleteObject(g_ui.bgBrush); g_ui.bgBrush = nullptr; }
      if (g_ui.surfaceBrush) { DeleteObject(g_ui.surfaceBrush); g_ui.surfaceBrush = nullptr; }
      return 0;

    case WM_SETCURSOR:
      SetCursor(LoadCursorW(nullptr, IDC_ARROW));
      return TRUE;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

bool IsSettingsWindowOpen() { return g_ui.hwnd != nullptr; }

void OpenSettingsWindow() {
  if (g_ui.hwnd) {
    SetForegroundWindow(g_ui.hwnd);
    return;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SettingsProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    wc.hbrBackground = nullptr;
    wc.hIcon = A().hIconApp;
    wc.hIconSm = A().hIconApp;
    RegisterClassExW(&wc);
    registered = true;
  }
  UiCtx& u = A().ui;
  HWND hOwner = A().hwndMain;
  g_ui.hwnd = CreateWindowExW(
      0, kClass, L"ClipVault Settings",
      WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX, CW_USEDEFAULT,
      CW_USEDEFAULT, u.S(kW), u.S(700), hOwner, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (g_ui.hwnd) {
    ShowWindow(g_ui.hwnd, SW_SHOW);
    SetForegroundWindow(g_ui.hwnd);
  }
}

}  // namespace cv
