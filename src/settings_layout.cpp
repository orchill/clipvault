#include "settings_internal.h"

namespace cv {
namespace sui {

std::function<int()> GetB(bool Settings::*m) {
  return [m] { return Settings::I().*m ? 1 : 0; };
}
std::function<void(int)> SetB(bool Settings::*m) {
  return [m](int v) {
    Settings::I().*m = v != 0;
    A().CommitSettings();
  };
}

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
  toggle(L"Paste with a single click", GetB(&Settings::pasteOnClick), SetB(&Settings::pasteOnClick));
  toggle(L"Group items by app", GetB(&Settings::sortByApp), SetB(&Settings::sortByApp));
  toggle(L"Remember history after restart", GetB(&Settings::persist), SetB(&Settings::persist));
  toggle(L"Check for updates once a day", GetB(&Settings::autoUpdateCheck), SetB(&Settings::autoUpdateCheck));
  y += S(kGap);

  heading(L"Appearance");
  {
    Control c;
    c.kind = Kind::Swatch;
    c.label = L"Theme";
    c.labelR = {x, y, x + colW / 2, y + rowH};
    c.nameR = {x + colW / 2, y, x + colW, y + rowH};
    y += rowH;
    int d = S(28);
    int gap = (colW - 2 * S(4) - kThemeCount * d) / (kThemeCount - 1);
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
    int cx = x + colW - total - S(8);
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
          A().CommitSettings();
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
    int nx = c.r.right + S(8);
    for (int k = 0; k < 2; k++) {
      Control b;
      b.kind = Kind::Button;
      b.label = k == 0 ? L"Export…" : L"Import…";
      int bw = TW(U().hUi, b.label) + S(32);
      b.r = {nx, y, nx + bw, y + ctlH};
      b.hit = b.r;
      b.act = k == 0 ? ExportHistoryUi : ImportHistoryUi;
      g.c.push_back(b);
      nx += bw + S(8);
    }
    y += ctlH;
  }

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
  wstring updLabel = A().updateAvailable.empty() ? L"Check for updates" : L"Update available: " + A().updateAvailable;
  link(updLabel.c_str(), fy, right, [] { A().CheckForUpdates(g.hwnd); });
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

}  // namespace sui
}  // namespace cv
