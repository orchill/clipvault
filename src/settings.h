#pragma once
#include "util.h"

namespace cv {

enum class ThemeMode { System = 0, Dark = 1, Light = 2, Rose = 3, Sage = 4, Lavender = 5, Sky = 6, Apricot = 7 };
enum class DupMode { MoveTop = 0, KeepPos = 1, Allow = 2 };

struct Settings {

  UINT hotkeyMods = MOD_CONTROL | MOD_SHIFT;
  UINT hotkeyVk = 'V';
  bool autoPaste = true;
  bool showTray = true;
  bool startWithWindows = false;
  bool startInBackground = true;

  int maxItems = 100;
  bool persist = true;
  int dupMode = (int)DupMode::MoveTop;
  int autoCleanDays = 0;
  int maxImageMB = 200;

  bool pauseMonitoring = false;
  bool clearOnExit = false;
  bool autoUpdateCheck = false;
  u64 lastUpdateCheck = 0;
  bool sortByApp = false;
  bool pasteOnClick = false;
  bool forgetSecrets = false;
  std::vector<wstring> excludedApps = {L"keepass.exe",  L"keepassxc.exe", L"bitwarden.exe",
                                       L"1password.exe", L"dashlane.exe",  L"nordpass.exe",
                                       L"enpass.exe"};

  int themeMode = (int)ThemeMode::Rose;
  bool compactRows = true;
  bool hoverPreview = true;

  bool useWinV = false;
  int winHistoryPrev = -2;

  int uiScale = 100;
  int popupW = 0, popupH = 0;

  bool firstRun = true;
  wstring lastSeenVersion;

  Json extraFields;

  bool Load();
  bool Save() const;
  void ApplyRunKey();
  bool IsExcluded(const wstring& exeNameLower) const;
  static Settings& I() {
    static Settings s;
    return s;
  }
};

wstring HotkeyToString(UINT mods, UINT vk);

}
