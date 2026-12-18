#include "settings.h"


namespace cv {

static wstring ConfigPath() { return DataDir() + L"\\config.json"; }

bool Settings::IsExcluded(const wstring& exeNameLower) const {
  // exact file-name identity, not substring: an entry "code.exe" must not
  // silently match "vscode.exe". A trailing ".*" entry keeps prefix matching
  // for users who explicitly want it.
  for (auto& e : excludedApps) {
    if (e.empty()) continue;
    if (exeNameLower == e) return true;
    size_t star = e.find(L'*');
    if (star != wstring::npos && exeNameLower.find(e.substr(0, star)) == 0) return true;
  }
  return false;
}

bool Settings::Load() {
  std::vector<u8> raw;
  if (!ReadAllBytes(ConfigPath(), raw) || raw.empty()) return false;
  // tolerate a UTF-8 BOM (e.g. files edited in Notepad)
  const char* jdata = (const char*)raw.data();
  size_t jlen = raw.size();
  if (jlen >= 3 && (u8)jdata[0] == 0xEF && (u8)jdata[1] == 0xBB && (u8)jdata[2] == 0xBF) {
    jdata += 3;
    jlen -= 3;
  }
  Json j;
  if (!Json::parse(jdata, jlen, j)) return false;  // corrupt -> defaults

  // Migration: remember keys this build does not know (e.g. legacy
  // "checkUpdatesOnStartup") so Save() writes them back untouched. Nothing
  // the user's config contains is ever silently dropped.
  static const wchar_t* const kKnown[] = {
      L"version", L"hotkey",     L"autoPaste",    L"showTray",   L"startWithWindows",
      L"startInBackground", L"maxItems", L"persist", L"dupMode", L"autoCleanDays",
      L"maxImageMB", L"pauseMonitoring", L"clearOnExit", L"themeMode", L"compactRows",
      L"hoverPreview", L"useWinV", L"winHistoryPrev", L"uiScale", L"popupWidth", L"popupHeight", L"firstRun", L"excludedApps",
      L"pasteOnClick", L"forgetSecrets", L"lastSeenVersion", L"autoUpdateCheck", L"lastUpdateCheck"};
  extraFields = Json::Obj();
  for (auto& kv : j.o) {
    bool known = false;
    for (auto* k : kKnown)
      if (kv.first == k) { known = true; break; }
    if (!known) extraFields.o.push_back(kv);
  }

  const Json* hk = j.get(L"hotkey");
  if (hk && hk->t == Json::OBJ) {
    i64 mods = hk->asInt(L"mod", (i64)hotkeyMods);
    i64 vk = hk->asInt(L"vk", (i64)hotkeyVk);
    // a valid combo needs a modifier and a real key; otherwise keep the default
    const i64 kModMask = MOD_ALT | MOD_CONTROL | MOD_SHIFT | MOD_WIN;
    if ((mods & kModMask) && !(mods & ~kModMask) && vk > 0 && vk < 0xFF) {
      hotkeyMods = (UINT)mods;
      hotkeyVk = (UINT)vk;
    }
  }
  autoPaste = j.get(L"autoPaste") ? j.get(L"autoPaste")->asBool(autoPaste) : autoPaste;
  showTray = j.get(L"showTray") ? j.get(L"showTray")->asBool(showTray) : showTray;
  startWithWindows =
      j.get(L"startWithWindows") ? j.get(L"startWithWindows")->asBool(startWithWindows) : startWithWindows;
  startInBackground =
      j.get(L"startInBackground") ? j.get(L"startInBackground")->asBool(startInBackground) : startInBackground;
  maxItems = (int)j.asInt(L"maxItems", maxItems);
  if (maxItems < 5) maxItems = 5;
  if (maxItems > 500) maxItems = 500;
  persist = j.get(L"persist") ? j.get(L"persist")->asBool(persist) : persist;
  // range-check everything a hand-edited config could break: an out-of-range
  // value falls back to the default (enums) or is clamped (numbers)
  auto inRange = [](i64 v, i64 lo, i64 hi, int def) { return v < lo || v > hi ? def : (int)v; };
  auto clamp = [](i64 v, i64 lo, i64 hi) { return (int)(v < lo ? lo : v > hi ? hi : v); };
  dupMode = inRange(j.asInt(L"dupMode", dupMode), 0, 2, (int)DupMode::MoveTop);
  autoCleanDays = clamp(j.asInt(L"autoCleanDays", autoCleanDays), 0, 3650);
  maxImageMB = clamp(j.asInt(L"maxImageMB", maxImageMB), 10, 64 * 1024);
  pauseMonitoring =
      j.get(L"pauseMonitoring") ? j.get(L"pauseMonitoring")->asBool(pauseMonitoring) : pauseMonitoring;
  clearOnExit = j.get(L"clearOnExit") ? j.get(L"clearOnExit")->asBool(clearOnExit) : clearOnExit;
  themeMode = inRange(j.asInt(L"themeMode", themeMode), 0, 7, (int)ThemeMode::Rose);
  compactRows = j.get(L"compactRows") ? j.get(L"compactRows")->asBool(compactRows) : compactRows;
  hoverPreview = j.get(L"hoverPreview") ? j.get(L"hoverPreview")->asBool(hoverPreview) : hoverPreview;
  useWinV = j.get(L"useWinV") ? j.get(L"useWinV")->asBool(useWinV) : useWinV;
  winHistoryPrev = inRange(j.asInt(L"winHistoryPrev", -2), -2, 1, -2);
  uiScale = clamp(j.asInt(L"uiScale", uiScale), 70, 200);
  // a stored popup size outside a sane range is ignored (back to the default size)
  popupW = (int)j.asInt(L"popupWidth", 0);
  popupH = (int)j.asInt(L"popupHeight", 0);
  if (popupW < 280 || popupW > 3000) popupW = 0;
  if (popupH < 280 || popupH > 3000) popupH = 0;
  // Migration: an existing config without an explicit firstRun flag belongs
  // to an existing user — never replay the first-run tutorial after an upgrade.
  if (const Json* fr = j.get(L"firstRun"))
    firstRun = fr->asBool(firstRun);
  else
    firstRun = false;

  pasteOnClick = j.get(L"pasteOnClick") ? j.get(L"pasteOnClick")->asBool(false) : false;
  forgetSecrets = j.get(L"forgetSecrets") ? j.get(L"forgetSecrets")->asBool(false) : false;
  lastSeenVersion = j.asStr(L"lastSeenVersion", L"");
  autoUpdateCheck = j.get(L"autoUpdateCheck") ? j.get(L"autoUpdateCheck")->asBool(false) : false;
  lastUpdateCheck = (u64)j.asInt(L"lastUpdateCheck", 0);

  if (const Json* ex = j.get(L"excludedApps"); ex && ex->t == Json::ARR) {
    excludedApps.clear();
    for (auto& v : ex->a)
      if (v.t == Json::STR) excludedApps.push_back(ToLowerW(v.s));
  }
  return true;
}

bool Settings::Save() const {
  Json j = Json::Obj();
  j.set(L"version", Json::I(1));
  Json hk = Json::Obj();
  hk.set(L"mod", Json::I((i64)hotkeyMods));
  hk.set(L"vk", Json::I((i64)hotkeyVk));
  j.set(L"hotkey", std::move(hk));
  j.set(L"autoPaste", Json::B(autoPaste));
  j.set(L"showTray", Json::B(showTray));
  j.set(L"startWithWindows", Json::B(startWithWindows));
  j.set(L"startInBackground", Json::B(startInBackground));
  j.set(L"maxItems", Json::I(maxItems));
  j.set(L"persist", Json::B(persist));
  j.set(L"dupMode", Json::I(dupMode));
  j.set(L"autoCleanDays", Json::I(autoCleanDays));
  j.set(L"maxImageMB", Json::I(maxImageMB));
  j.set(L"pauseMonitoring", Json::B(pauseMonitoring));
  j.set(L"clearOnExit", Json::B(clearOnExit));
  j.set(L"themeMode", Json::I(themeMode));
  j.set(L"compactRows", Json::B(compactRows));
  j.set(L"hoverPreview", Json::B(hoverPreview));
  j.set(L"uiScale", Json::I(uiScale));
  if (useWinV) j.set(L"useWinV", Json::B(true));
  if (winHistoryPrev != -2) j.set(L"winHistoryPrev", Json::I(winHistoryPrev));
  if (popupW > 0) j.set(L"popupWidth", Json::I(popupW));
  if (popupH > 0) j.set(L"popupHeight", Json::I(popupH));
  j.set(L"firstRun", Json::B(firstRun));
  if (pasteOnClick) j.set(L"pasteOnClick", Json::B(true));
  if (forgetSecrets) j.set(L"forgetSecrets", Json::B(true));
  if (autoUpdateCheck) j.set(L"autoUpdateCheck", Json::B(true));
  if (lastUpdateCheck) j.set(L"lastUpdateCheck", Json::I((i64)lastUpdateCheck));
  if (!lastSeenVersion.empty()) j.set(L"lastSeenVersion", Json::S(lastSeenVersion));
  Json arr = Json::Arr();
  for (auto& e : excludedApps) arr.a.push_back(Json::S(e));
  j.set(L"excludedApps", std::move(arr));
  // write back keys from other schema versions untouched
  for (auto& kv : extraFields.o) j.o.push_back(kv);
  string out = j.dump();
  return WriteAllBytesAtomic(ConfigPath(), out.data(), out.size());
}

void Settings::ApplyRunKey() {
  HKEY k;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                    KEY_SET_VALUE, &k) != ERROR_SUCCESS)
    return;
  if (startWithWindows) {
    wstring exe = ExePath();
    wstring val = L"\"" + exe + L"\" /background";
    RegSetValueExW(k, L"ClipVault", 0, REG_SZ, (const BYTE*)val.c_str(),
                   (DWORD)((val.size() + 1) * sizeof(wchar_t)));
  } else {
    RegDeleteValueW(k, L"ClipVault");
  }
  RegCloseKey(k);
}

wstring HotkeyToString(UINT mods, UINT vk) {
  wstring s;
  wchar_t key[64] = {0};
  // These keys share scan codes with numpad keys; without the extended-key bit
  // GetKeyNameText returns the numpad name ("Num 8" instead of "Up").
  bool extended = false;
  switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK:
    case VK_RCONTROL: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_APPS: case VK_SNAPSHOT:
      extended = true;
      break;
  }
  LONG lp = (LONG)(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16) | (extended ? (1L << 24) : 0);
  if (GetKeyNameTextW(lp, key, 64) <= 0 || !key[0]) {
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
      swprintf(key, 64, L"%c", (wchar_t)vk);
    else
      swprintf(key, 64, L"Key 0x%02X", vk);
  }
  if (mods & MOD_CONTROL) s += L"Ctrl+";
  if (mods & MOD_ALT) s += L"Alt+";
  if (mods & MOD_SHIFT) s += L"Shift+";
  if (mods & MOD_WIN) s += L"Win+";
  s += key;
  return s;
}

}  // namespace cv
