// settings_window.cpp — the settings window: a few things, one column.
//
// Only choices a beginner can understand live here (shortcut, startup, paste
// behavior, remembering history, theme, privacy). Everything else keeps a sane
// default and can be changed in config.json ("Open settings file"). Changes
// apply immediately through App::CommitSettings() — there is no Save button —
// and the window is fully keyboard operable with a 2 px focus ring.
#include "settings_window.h"
#include "version.h"
#include "app.h"
#include "popup.h"
#include "tutorial.h"
#include "ui_draw.h"
#include "winv.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <functional>

namespace cv {

namespace draw {
void ApplyThemedFrame(HWND hwnd, const Theme& t) {
  BOOL dark = t.dark ? TRUE : FALSE;
  DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
  DWORD pref = 2;
  DwmSetWindowAttribute(hwnd, 33, &pref, sizeof(pref));
  COLORREF caption = t.surface, text = t.text, border = t.sep;
  DwmSetWindowAttribute(hwnd, 35, &caption, sizeof(caption));
  DwmSetWindowAttribute(hwnd, 36, &text, sizeof(text));
  DwmSetWindowAttribute(hwnd, 34, &border, sizeof(border));
}
}  // namespace draw

namespace {

using namespace draw;

constexpr wchar_t kClass[] = L"ClipVaultSettings";
constexpr wchar_t kVersionText[] = L"ClipVault " CV_VERSION;

// Layout tokens (DIP, 4 px grid)
constexpr int kClientW = 440;
constexpr int kMargin = 24;
constexpr int kColW = kClientW - 2 * kMargin;
constexpr int kRowH = 36;
constexpr int kHeadH = 28;
constexpr int kGap = 16;
constexpr int kCtlH = 32;

constexpr int ID_EXCLUDE = 2000;
constexpr UINT WM_APP_FOCUSMOVE = WM_APP + 20;  // from the edit subclass; wParam: 1 = backwards

enum class Kind { Toggle, Swatch, Segment, Button, Link, Hotkey, Edit };

struct Control {
  Kind kind = Kind::Toggle;
  std::wstring label;
  RECT r{};    // visible control (px)
  RECT hit{};  // clickable area (px)
  RECT labelR{};
  RECT nameR{};  // Swatch: where the current theme name is written
  std::vector<std::wstring> opts;
  std::vector<RECT> sub;  // Swatch: one circle per theme; Segment: one cell per option
  std::function<int()> get;
  std::function<void(int)> set;
  std::function<void()> act;
};

struct TextBlock {
  std::wstring text;
  RECT r;
  bool heading;
};

struct State {
  HWND hwnd = nullptr;
  HWND edit = nullptr;
  std::vector<Control> c;
  std::vector<TextBlock> texts;
  RECT rcStatus{};
  RECT rcEdit{};
  RECT rcFooterLine{};
  RECT rcVersion{};
  std::wstring status;
  int focus = -1;
  int hover = -1;
  int hoverSub = -1;
  bool capturing = false;
  bool kbdFocus = false;  // focus ring only after keyboard navigation (focus-visible)
  int lastDpi = 0;        // detects a Size change while the window is open
  int clientH = 0;
  HBRUSH surfaceBrush = nullptr;
  COLORREF surfaceFrom = 0;
};
State g;

UiCtx& U() { return A().ui; }
int S(int dip) { return U().S(dip); }

int TW(HFONT f, const std::wstring& s) {
  HDC dc = GetDC(g.hwnd);
  int w = TextW(dc, f, s);
  ReleaseDC(g.hwnd, dc);
  return w;
}

// The themes offered as swatches, in display order. `mode` is the persisted
// ThemeMode value, so the order here is free to differ from the enum.
struct ThemeChoice {
  int mode;
  const wchar_t* name;
};
const ThemeChoice kThemes[] = {
    {(int)ThemeMode::Rose, L"Rose"},       {(int)ThemeMode::Sage, L"Sage"},
    {(int)ThemeMode::Lavender, L"Lavender"}, {(int)ThemeMode::Sky, L"Sky"},
    {(int)ThemeMode::Apricot, L"Apricot"}, {(int)ThemeMode::Dark, L"Dark"},
    {(int)ThemeMode::Light, L"Light"},     {(int)ThemeMode::System, L"Match Windows"}};
constexpr int kThemeCount = (int)(sizeof(kThemes) / sizeof(kThemes[0]));

// "Size" choices (percent scale of text, rows and windows)
const int kScales[] = {90, 100, 115, 130};
constexpr int kScaleCount = 4;

int ThemeIndex(int mode) {
  for (int i = 0; i < kThemeCount; i++)
    if (kThemes[i].mode == mode) return i;
  return 0;
}

// ---------------------------------------------------------------- setting bindings

std::function<int()> GetB(bool Settings::*m) {
  return [m] { return Settings::I().*m ? 1 : 0; };
}
std::function<void(int)> SetB(bool Settings::*m) {
  return [m](int v) {
    Settings::I().*m = v != 0;
    A().CommitSettings();
  };
}

void CommitExcluded() {
  if (!g.edit) return;
  int n = GetWindowTextLengthW(g.edit);
  if (n > 4000) n = 4000;
  std::vector<wchar_t> buf((size_t)n + 1);
  GetWindowTextW(g.edit, buf.data(), n + 1);
  std::vector<std::wstring> list;
  wchar_t* ctx = nullptr;
  wchar_t* tok = wcstok_s(buf.data(), L"\r\n", &ctx);
  while (tok) {
    std::wstring t = ToLowerW(tok);
    size_t b = t.find_first_not_of(L" \t");
    if (b != std::wstring::npos) {
      size_t e = t.find_last_not_of(L" \t");
      list.push_back(t.substr(b, e - b + 1));
    }
    tok = wcstok_s(nullptr, L"\r\n", &ctx);
  }
  Settings& s = Settings::I();
  if (list != s.excludedApps) {
    s.excludedApps = list;
    A().CommitSettings();
  }
}

void LoadExcluded() {
  std::wstring text;
  for (auto& e : Settings::I().excludedApps) {
    text += e;
    text += L"\r\n";
  }
  SetWindowTextW(g.edit, text.c_str());
}

void OpenSettingsFile() {
  Settings::I().Save();  // make sure the file exists
  std::wstring path = DataDir() + L"\\config.json";
  HINSTANCE r = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  if ((INT_PTR)r <= 32)
    ShellExecuteW(nullptr, L"open", L"notepad.exe", path.c_str(), nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------- layout

void Build() {
  g.c.clear();
  g.texts.clear();
  g.focus = -1;
  g.hover = -1;

  const int colW = S(kColW);
  const int x = S(kMargin);
  const int rowH = S(kRowH);
  const int ctlH = S(kCtlH);
  int y = S(24);

  auto heading = [&](const wchar_t* title) {
    g.texts.push_back({title, {x, y, x + colW, y + S(kHeadH)}, true});
    y += S(kHeadH);
  };

  auto toggle = [&](const wchar_t* label, std::function<int()> get, std::function<void(int)> set) {
    Control c;
    c.kind = Kind::Toggle;
    c.label = label;
    int tw = S(40), th = S(22);
    int ty = y + (rowH - th) / 2;
    c.r = {x + colW - tw, ty, x + colW, ty + th};
    c.hit = {x, y, x + colW, y + rowH};
    c.labelR = {x, y, c.r.left - S(12), y + rowH};
    c.get = get;
    c.set = set;
    g.c.push_back(c);
    y += rowH;
  };

  // ---- General ----
  heading(L"General");
  {
    Control c;
    c.kind = Kind::Hotkey;
    c.label = L"Open ClipVault with";
    int cw = S(176);
    int cy = y + (rowH - ctlH) / 2;
    c.r = {x + colW - cw, cy, x + colW, cy + ctlH};
    c.hit = c.r;
    c.labelR = {x, y, c.r.left - S(12), y + rowH};
    g.c.push_back(c);
    y += rowH;
    g.rcStatus = {x, y, x + colW, y + S(20)};
    y += S(20) + S(8);
  }
  toggle(L"Start with Windows", GetB(&Settings::startWithWindows),
         SetB(&Settings::startWithWindows));
  toggle(L"Paste when I press Enter", GetB(&Settings::autoPaste), SetB(&Settings::autoPaste));
  toggle(L"Remember history after restart", GetB(&Settings::persist), SetB(&Settings::persist));
  y += S(kGap);

  // ---- Appearance ----
  heading(L"Appearance");
  {
    Control c;
    c.kind = Kind::Swatch;
    c.label = L"Theme";
    c.labelR = {x, y, x + colW / 2, y + rowH};
    c.nameR = {x + colW / 2, y, x + colW, y + rowH};
    y += rowH;
    int d = S(28);
    int gap = (colW - 2 * S(4) - kThemeCount * d) / (kThemeCount - 1);  // spread across the row
    if (gap < S(4)) gap = S(4);
    int sx = x + S(4);
    for (int i = 0; i < kThemeCount; i++) {
      c.sub.push_back({sx, y + S(6), sx + d, y + S(6) + d});
      c.opts.push_back(kThemes[i].name);
      sx += d + gap;
    }
    c.r = {x, y, x + colW, y + S(40)};
    c.hit = c.r;
    c.get = [] { return ThemeIndex(Settings::I().themeMode); };
    c.set = [](int i) {
      Settings::I().themeMode = kThemes[i].mode;
      A().CommitSettings();
    };
    g.c.push_back(c);
    y += S(40) + S(kGap);
  }

  {
    Control c;
    c.kind = Kind::Segment;
    c.label = L"Size";
    c.opts = {L"Small", L"Normal", L"Large", L"Extra large"};
    int total = 0;
    std::vector<int> w;
    for (auto& o : c.opts) {
      w.push_back(TW(U().hUiBold, o) + S(20));
      total += w.back();
    }
    int cy = y + (rowH - ctlH) / 2;
    int cx = x + colW - total - S(8);  // 4 px inner padding on both ends
    c.r = {cx, cy, x + colW, cy + ctlH};
    int sx = cx + S(4);
    for (size_t i = 0; i < c.opts.size(); i++) {
      c.sub.push_back({sx, cy + S(4), sx + w[i], cy + ctlH - S(4)});
      sx += w[i];
    }
    c.hit = c.r;
    c.labelR = {x, y, c.r.left - S(12), y + rowH};
    c.get = [] {
      int cur = Settings::I().uiScale, best = 0;
      for (int i = 0; i < kScaleCount; i++)
        if (cur >= kScales[i]) best = i;
      return best;
    };
    c.set = [](int i) {
      Settings::I().uiScale = kScales[i];
      A().CommitSettings();
    };
    g.c.push_back(c);
    y += rowH + S(kGap);
  }

  // ---- Windows+V (experimental) ----
  heading(L"Windows+V (experimental)");
  toggle(
      L"Open ClipVault with Win+V",
      [] { return Settings::I().useWinV ? 1 : 0; },
      [](int v) {
        Settings& s = Settings::I();
        if (v) {
          if (MessageBoxW(g.hwnd,
                          L"Win+V is a Windows shortcut. To answer it, ClipVault watches the keyboard "
                          L"for Win+V with a keyboard hook, which some antivirus programs report as "
                          L"suspicious.\n\nThis is experimental. Nothing in Windows is changed, and "
                          L"you can turn it off here at any time.\n\nTurn it on?",
                          L"ClipVault", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return;
          s.useWinV = true;
          A().CommitSettings();  // installs the hook (and leaves it off if that fails)
          if (!s.useWinV) {
            A().CommitSettings();
            MessageBoxW(g.hwnd, L"ClipVault could not start watching for Win+V.", L"ClipVault",
                        MB_OK | MB_ICONERROR);
          }
        } else {
          s.useWinV = false;
          A().CommitSettings();
        }
      });
  toggle(
      L"Turn off Windows' own clipboard history",
      [] { return WindowsHistoryEnabled() ? 0 : 1; },
      [](int v) {
        Settings& s = Settings::I();
        std::wstring backup = DataDir() + L"\\windows-clipboard-backup.reg";
        if (v) {
          std::wstring msg =
              L"This switches off Windows' built-in clipboard history (the same switch as Settings "
              L"> System > Clipboard).\n\nThis is experimental. Before changing anything, ClipVault "
              L"saves your current setting to:\n" + backup +
              L"\n\nDouble-click that file to undo the change by hand, or turn this option off "
              L"here.\n\nContinue?";
          if (MessageBoxW(g.hwnd, msg.c_str(), L"ClipVault", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) !=
              IDYES)
            return;
          int prev = -1;
          if (!DisableWindowsHistory(backup, prev)) {
            MessageBoxW(g.hwnd, L"The backup could not be saved, so nothing was changed.", L"ClipVault",
                        MB_OK | MB_ICONERROR);
            return;
          }
          if (s.winHistoryPrev == -2) s.winHistoryPrev = prev;
        } else {
          RestoreWindowsHistory(s.winHistoryPrev == -2 ? 1 : s.winHistoryPrev, backup);
          s.winHistoryPrev = -2;
        }
        A().CommitSettings();
      });
  g.texts.push_back({L"Experimental. Both can be turned off here at any time; the Windows setting is "
                     L"backed up before it is changed.",
                     {x, y + S(2), x + colW, y + S(2) + S(40)}, false});
  y += S(44) + S(kGap);

  // ---- Privacy ----
  heading(L"Privacy");
  toggle(L"Forget card numbers and keys after a minute", GetB(&Settings::forgetSecrets),
         SetB(&Settings::forgetSecrets));
  g.texts.push_back({L"Apps to ignore — one name per line, e.g. keepass.exe. "
                     L"Nothing copied from them is saved.",
                     {x, y + S(2), x + colW, y + S(2) + S(40)}, false});
  y += S(44);
  {
    Control c;
    c.kind = Kind::Edit;
    g.rcEdit = {x, y, x + colW, y + S(72)};
    c.r = g.rcEdit;
    c.hit = g.rcEdit;
    g.c.push_back(c);
    y += S(72) + S(12);
  }
  {
    Control c;
    c.kind = Kind::Button;
    c.label = L"Clear history…";
    int w = TW(U().hUi, c.label) + S(32);
    c.r = {x, y, x + w, y + ctlH};
    c.hit = c.r;
    c.act = [] { A().ConfirmClearHistory(g.hwnd); };
    g.c.push_back(c);
    y += ctlH;
  }

  // ---- footer ----
  int yFoot = y + S(24);
  g.rcFooterLine = {x, yFoot, x + colW, yFoot + 1};
  int fy = yFoot + S(12);
  g.rcVersion = {x, fy, x + S(140), fy + S(24)};
  auto link = [&](const wchar_t* label, int rowY, int& edge, std::function<void()> act) {
    Control c;
    c.kind = Kind::Link;
    c.label = label;
    int w = TW(U().hUi, c.label);
    c.r = {edge - w, rowY, edge, rowY + S(24)};
    c.hit = Grow(c.r, S(4));
    c.act = act;
    g.c.push_back(c);
    edge -= w + S(20);
  };
  int right = x + colW;
  link(L"Check for updates", fy, right, [] { A().CheckForUpdates(g.hwnd); });
  int fy2 = fy + S(28);
  right = x + colW;
  link(L"Open settings file", fy2, right, OpenSettingsFile);
  link(L"How it works", fy2, right, [] { ShowTutorial(); });
  g.clientH = fy2 + S(24) + S(16);

  if (g.edit) {
    MoveWindow(g.edit, g.rcEdit.left + S(10), g.rcEdit.top + S(8),
               (g.rcEdit.right - g.rcEdit.left) - S(20), (g.rcEdit.bottom - g.rcEdit.top) - S(16),
               TRUE);
  }
  g.status = A().hotkeyOk ? L"" : L"The current shortcut is in use by another program.";
}

// ---------------------------------------------------------------- painting

void DrawSwatch(Gdiplus::Graphics& gr, const RECT& c, int mode, const Theme& cur) {
  int w = c.right - c.left, h = c.bottom - c.top;
  if (mode == (int)ThemeMode::System) {  // half dark, half light
    Theme d = BuildTheme((int)ThemeMode::Dark), l = BuildTheme((int)ThemeMode::Light);
    Gdiplus::SolidBrush bl(Gc(d.bg)), br(Gc(l.bg));
    gr.FillPie(&bl, (int)c.left, (int)c.top, w, h, 90, 180);
    gr.FillPie(&br, (int)c.left, (int)c.top, w, h, 270, 180);
  } else {
    Theme t = BuildTheme(mode);
    // accent themes show their accent; Dark/Light show their window color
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
        if (k == cur) {  // selected: a ring of the text color, offset from the circle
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

// ---------------------------------------------------------------- interaction

void Redraw() {
  if (g.hwnd) InvalidateRect(g.hwnd, nullptr, FALSE);
}

bool HitTest(int x, int y, int& idx, int& sub) {
  for (int i = 0; i < (int)g.c.size(); i++) {
    Control& c = g.c[i];
    if (!In(c.hit, x, y)) continue;
    idx = i;
    sub = -1;
    for (size_t k = 0; k < c.sub.size(); k++)
      if (In(c.kind == Kind::Swatch ? Grow(c.sub[k], S(4)) : c.sub[k], x, y)) sub = (int)k;
    return true;
  }
  return false;
}

void Activate(int idx, int sub) {
  Control& c = g.c[idx];
  switch (c.kind) {
    case Kind::Toggle:
      c.set(c.get() ? 0 : 1);
      break;
    case Kind::Swatch:
    case Kind::Segment:
      if (sub >= 0 && sub != c.get()) c.set(sub);
      break;
    case Kind::Button:
    case Kind::Link:
      c.act();
      break;
    case Kind::Hotkey:
      g.capturing = true;
      g.status.clear();
      break;
    case Kind::Edit:
      SetFocus(g.edit);
      break;
  }
  Redraw();
}

// Left/Right (or Up/Down) on the focused control
void Arrow(int dir) {
  if (g.focus < 0) return;
  Control& c = g.c[g.focus];
  if (c.kind == Kind::Toggle) {
    c.set(dir > 0 ? 1 : 0);
  } else if (c.kind == Kind::Swatch || c.kind == Kind::Segment) {
    int nx = c.get() + dir;
    if (nx >= 0 && nx < (int)c.sub.size()) c.set(nx);
  }
  Redraw();
}

void MoveFocus(int dir) {
  int n = (int)g.c.size();
  if (!n) return;
  g.kbdFocus = true;
  int f = g.focus < 0 ? (dir > 0 ? 0 : n - 1) : (g.focus + dir + n) % n;
  g.focus = f;
  g.capturing = false;
  if (g.c[f].kind == Kind::Edit) SetFocus(g.edit);
  else SetFocus(g.hwnd);
  Redraw();
}

// Returns true when the key was consumed by shortcut capture.
bool CaptureKey(UINT vk) {
  Settings& s = Settings::I();
  if (vk == VK_ESCAPE) {
    g.capturing = false;
    Redraw();
    return true;
  }
  if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
      vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LSHIFT || vk == VK_RSHIFT ||
      vk == VK_LMENU || vk == VK_RMENU)
    return true;  // wait for the real key
  UINT mods = 0;
  if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
  if (GetKeyState(VK_MENU) & 0x8000) mods |= MOD_ALT;
  if (GetKeyState(VK_SHIFT) & 0x8000) mods |= MOD_SHIFT;
  if ((GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000)) mods |= MOD_WIN;
  if (!mods) return true;  // require a modifier so the shortcut cannot eat typing
  g.capturing = false;
  if (mods == s.hotkeyMods && vk == s.hotkeyVk) {
    Redraw();
    return true;
  }
  // probe the system first: a shortcut another program owns would leave the
  // user with no working shortcut, so it is refused rather than saved
  if (!RegisterHotKey(g.hwnd, 0x7FFF, mods | MOD_NOREPEAT, vk)) {
    g.status = L"That shortcut is already in use by another program.";
    Redraw();
    return true;
  }
  UnregisterHotKey(g.hwnd, 0x7FFF);
  s.hotkeyMods = mods;
  s.hotkeyVk = vk;
  g.status.clear();
  A().CommitSettings();
  if (!A().hotkeyOk) g.status = L"That shortcut could not be registered.";
  Redraw();
  return true;
}

LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
  if (m == WM_KEYDOWN) {
    if (w == VK_TAB) {
      PostMessageW(GetParent(h), WM_APP_FOCUSMOVE, (GetKeyState(VK_SHIFT) & 0x8000) ? 1 : 0, 0);
      return 0;
    }
    if (w == VK_ESCAPE) {
      PostMessageW(GetParent(h), WM_CLOSE, 0, 0);
      return 0;
    }
  }
  if (m == WM_CHAR && (w == VK_TAB || w == VK_ESCAPE)) return 0;  // no stray beep/char
  return DefSubclassProc(h, m, w, l);
}

LRESULT CALLBACK SettingsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  switch (msg) {
    case WM_CREATE: {
      g.hwnd = hwnd;
      g.edit = CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN,
                               0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_EXCLUDE, nullptr, nullptr);
      SendMessageW(g.edit, WM_SETFONT, (WPARAM)U().hUi, TRUE);
      SetWindowSubclass(g.edit, EditProc, 1, 0);
      LoadExcluded();
      ApplyThemedFrame(hwnd, U().th);
      g.lastDpi = U().dpi;
      Build();

      RECT wr{0, 0, S(kClientW), g.clientH};
      AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
      int w = wr.right - wr.left, h = wr.bottom - wr.top;
      RECT work;
      SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
      int x = work.left + ((work.right - work.left) - w) / 2;
      int y = work.top + ((work.bottom - work.top) - h) / 3;
      if (y < work.top) y = work.top;
      SetWindowPos(hwnd, nullptr, x, y, w, h, SWP_NOZORDER);
      return 0;
    }

    case WM_ERASEBKGND:
      return TRUE;  // double-buffered paint covers everything

    case WM_PAINT:
      Paint(hwnd);
      return 0;

    case WM_MOUSEMOVE: {
      int idx = -1, sub = -1;
      HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), idx, sub);
      if (idx != g.hover || sub != g.hoverSub) {
        g.hover = idx;
        g.hoverSub = sub;
        Redraw();
      }
      TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&tme);
      return 0;
    }

    case WM_MOUSELEAVE:
      g.hover = -1;
      Redraw();
      return 0;

    case WM_LBUTTONDOWN: {
      int idx = -1, sub = -1;
      if (g.capturing) {  // a click anywhere else cancels shortcut capture
        g.capturing = false;
        Redraw();
      }
      SetFocus(hwnd);
      g.kbdFocus = false;  // pointer interaction: no focus ring
      if (HitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), idx, sub)) {
        g.focus = idx;
        Activate(idx, sub);
      } else {
        g.focus = -1;
        Redraw();
      }
      return 0;
    }

    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT && g.hover >= 0 && g.c[g.hover].kind != Kind::Edit) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
      }
      break;

    case WM_GETDLGCODE:
      return DLGC_WANTALLKEYS;

    case WM_SYSCHAR:
      if (g.capturing) return 0;  // Alt+key while capturing: no menu beep
      break;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
      if (g.capturing) {
        CaptureKey((UINT)wParam);
        return 0;
      }
      if (msg == WM_SYSKEYDOWN) break;
      if (wParam != VK_ESCAPE) g.kbdFocus = true;
      switch (wParam) {
        case VK_TAB: MoveFocus((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1); return 0;
        case VK_ESCAPE: SendMessageW(hwnd, WM_CLOSE, 0, 0); return 0;
        case VK_SPACE:
        case VK_RETURN:
          if (g.focus >= 0) {
            Control& c = g.c[g.focus];
            if (c.kind == Kind::Swatch || c.kind == Kind::Segment) Arrow(1);
            else Activate(g.focus, -1);
          }
          return 0;
        case VK_LEFT:
        case VK_UP: Arrow(-1); return 0;
        case VK_RIGHT:
        case VK_DOWN: Arrow(1); return 0;
      }
      break;

    case WM_APP_FOCUSMOVE:
      MoveFocus(wParam ? -1 : 1);
      return 0;

    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      if (msg == WM_KILLFOCUS) g.capturing = false;
      Redraw();
      return 0;

    case WM_COMMAND:
      if (LOWORD(wParam) == ID_EXCLUDE) {
        if (HIWORD(wParam) == EN_SETFOCUS) {
          for (int i = 0; i < (int)g.c.size(); i++)
            if (g.c[i].kind == Kind::Edit) g.focus = i;
          Redraw();
        } else if (HIWORD(wParam) == EN_KILLFOCUS) {
          CommitExcluded();
          Redraw();
        }
      }
      return 0;

    case WM_CTLCOLOREDIT: {
      HDC dc = (HDC)wParam;
      SetBkColor(dc, U().th.surface);
      SetTextColor(dc, U().th.text);
      if (!g.surfaceBrush || g.surfaceFrom != U().th.surface) {  // theme switch: rebuild
        if (g.surfaceBrush) DeleteObject(g.surfaceBrush);
        g.surfaceBrush = CreateSolidBrush(U().th.surface);
        g.surfaceFrom = U().th.surface;
      }
      return (LRESULT)g.surfaceBrush;
    }

    case WM_SETTINGCHANGE:
      ApplyThemedFrame(hwnd, U().th);  // OS light/dark flipped: re-tint the frame and repaint
      Redraw();
      return 0;

    case WM_DPICHANGED: {
      RECT* r = (RECT*)lParam;
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      Build();
      Redraw();
      return 0;
    }

    case WM_CLOSE:
      CommitExcluded();
      DestroyWindow(hwnd);
      return 0;

    case WM_DESTROY:
      g.hwnd = nullptr;
      g.edit = nullptr;
      g.c.clear();
      if (g.surfaceBrush) {
        DeleteObject(g.surfaceBrush);
        g.surfaceBrush = nullptr;
      }
      return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

void SettingsWindowRefresh() {
  if (!g.hwnd) return;
  SendMessageW(g.edit, WM_SETFONT, (WPARAM)U().hUi, TRUE);  // fonts were rebuilt
  if (U().dpi != g.lastDpi) {  // the Size setting changed: lay out again at the new scale
    g.lastDpi = U().dpi;
    Build();
    RECT wr{0, 0, S(kClientW), g.clientH};
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);
    SetWindowPos(g.hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
  ApplyThemedFrame(g.hwnd, U().th);
  Redraw();
}

void OpenSettingsWindow() {
  if (g.hwnd) {
    SetForegroundWindow(g.hwnd);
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
    wc.hIconSm = A().hIconSmall;
    RegisterClassExW(&wc);
    registered = true;
  }
  HWND hw = CreateWindowExW(0, kClass, L"ClipVault Settings",
                            WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, CW_USEDEFAULT,
                            CW_USEDEFAULT, S(kClientW), S(560), A().hwndMain, nullptr,
                            GetModuleHandleW(nullptr), nullptr);
  if (hw) {
    ShowWindow(hw, SW_SHOW);
    SetForegroundWindow(hw);
    SetFocus(hw);
  }
}

}  // namespace cv
