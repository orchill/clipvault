// settings.h — user configuration (config.json) + Run-key integration.
#pragma once
#include "util.h"

namespace cv {

// Persisted as an int: never renumber. Rose is the default look; Dark and Light are
// the original plain themes; Sage/Lavender/Sky/Apricot share Rose's recipe.
enum class ThemeMode { System = 0, Dark = 1, Light = 2, Rose = 3, Sage = 4, Lavender = 5, Sky = 6, Apricot = 7 };
enum class DupMode { MoveTop = 0, KeepPos = 1, Allow = 2 };

struct Settings {
  // General
  UINT hotkeyMods = MOD_CONTROL | MOD_SHIFT;  // MOD_* flags
  UINT hotkeyVk = 'V';
  bool autoPaste = true;        // send Ctrl+V to the previous window after select
  bool showTray = true;
  bool startWithWindows = false;
  bool startInBackground = true;  // false -> popup is shown once at launch

  // History
  int maxItems = 100;           // max unpinned entries (no UI: edit config.json)
  bool persist = true;          // "Save clipboard history between restarts"
  int dupMode = (int)DupMode::MoveTop;
  int autoCleanDays = 0;        // 0 = never; otherwise clear unpinned items older than N days
  int maxImageMB = 200;         // total blob budget for images

  // Privacy
  bool pauseMonitoring = false;
  bool clearOnExit = false;
  bool autoUpdateCheck = false; // look for a newer version once a day (off by default)
  u64 lastUpdateCheck = 0;      // ms epoch of the last successful check
  bool pasteOnClick = false;    // a single click on a row pastes it (default: double-click)
  bool forgetSecrets = false;   // drop copied card numbers / keys after a minute
  std::vector<wstring> excludedApps;  // lower-case exe names, e.g. "keepass.exe"

  // Appearance
  int themeMode = (int)ThemeMode::Rose;  // Rose is the default theme
  bool compactRows = true;               // reasonably compact interface by default
  bool hoverPreview = true;  // large image preview on hover (v2)
  // EXPERIMENTAL (Settings -> Windows+V): answer Win+V with ClipVault via a keyboard hook
  bool useWinV = false;
  int winHistoryPrev = -2;   // value of Windows' own EnableClipboardHistory before we turned it off
                             // (-2 = we have not changed it, -1 = it was absent, 0/1 = value)
  int uiScale = 100;         // percent: scales text, rows and windows (Settings -> Size)
  int popupW = 0, popupH = 0;  // popup size in unscaled DIP; 0 = default (set by dragging the edges)

  bool firstRun = true;
  wstring lastSeenVersion;      // the "What's new" note was last shown for this version

  // Unknown top-level keys from older/newer config schemas, preserved on save
  // so an upgrade never silently deletes fields it does not understand.
  Json extraFields;

  bool Load();
  bool Save() const;
  void ApplyRunKey();  // writes/removes HKCU Run entry per startWithWindows
  bool IsExcluded(const wstring& exeNameLower) const;
  static Settings& I() {
    static Settings s;
    return s;
  }
};

wstring HotkeyToString(UINT mods, UINT vk);

}  // namespace cv
