#include "app.h"
#include "sensitive.h"
#include "update.h"
#include "version.h"
#include "capture.h"
#include "imaging.h"
#include "popup.h"
#include "restore.h"
#include "settings_window.h"
#include "winv.h"

#include <shellapi.h>

#include <cstdio>

// Diagnostic logging: opt-in via CLIPVAULT_DEBUG=1, written to <DataDir>\app.log
// (never the hardcoded path of a developer machine). Event flags and ids only —
// clipboard content is never logged.
static FILE* alog() {
  static bool enabled = [] {
    wchar_t buf[8] = {};
    DWORD n = GetEnvironmentVariableW(L"CLIPVAULT_DEBUG", buf, 8);
    return n > 0 && n < 8 && buf[0] != L'0';
  }();
  static FILE* f = nullptr;
  if (!enabled) return nullptr;
  if (!f) f = _wfopen((cv::DataDir() + L"\\app.log").c_str(), L"a");
  return f;
}
#define ALOG(...) do { FILE* f = alog(); if (f) { fprintf(f, "%llu ", (unsigned long long)GetTickCount64()); fprintf(f, __VA_ARGS__); fprintf(f, "\n"); fflush(f); } } while (0)



namespace cv {

static App g_app;
App& A() { return g_app; }

static UINT g_taskbarCreated = 0;  // RegisterWindowMessageW(L"TaskbarCreated")
static NOTIFYICONDATAW g_nid = {};
static bool g_trayAdded = false;

// ---------------------------------------------------------------- item ids
static i64 NewId() {
  App& a = A();
  return (i64)NowMs() * 1000 + (a.nextId++ % 1000);
}

// normalized text basis for dedup (CRLF/LF differences are not new content)
static u64 TextHash(const wstring& text) {
  if (text.find(L'\r') == wstring::npos) return Fnv64(text.data(), text.size() * 2);
  wstring norm;
  norm.reserve(text.size());
  for (size_t k = 0; k < text.size(); k++) {
    if (text[k] == L'\r') {
      if (k + 1 < text.size() && text[k + 1] == L'\n') continue;
      norm += L'\n';
    } else {
      norm += text[k];
    }
  }
  return Fnv64(norm.data(), norm.size() * 2);
}

// ---------------------------------------------------------------- init

bool App::Init(HINSTANCE hInst) {
  DataDir();  // create directories
  g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  RefreshAppIcon();
  if (!hIconApp)  // drawing failed: fall back to the icon embedded in the exe
    hIconApp = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);

  if (!CreatePopupWindow(hInst)) return false;

  ImagingStart(hwndMain, WM_APP_IMAGE_READY);
  bool loaded = storage.Load(history);
  history.AutoClean(Settings::I().autoCleanDays);
  // drop blobs nothing references: crash leftovers, temp files, and blobs of
  // a non-persisted session. Skipped when items.json was just quarantined so
  // the blobs it names stay recoverable.
  if (loaded && !Storage::HasQuarantine()) history.SweepOrphanBlobs();

  ApplyMonitoring();
  ReapplyHotkey();
  UpdateTray();
  SyncWinVHook();
  ForgetExpired();  // items that were due while ClipVault was closed
  MaybeAutoCheckUpdates();
  UpdateCleanup();  // the installer from a previous update, now that it has finished

  SetTimer(hwndMain, TIMER_CLEAN, 6ULL * 3600ULL * 1000ULL, nullptr);
  return true;
}

void App::Shutdown() {
  static bool done = false;  // WM_ENDSESSION and a normal exit can both land here
  if (done) return;
  done = true;
  WinVHookRemove();
  PopupHidePreview();  // release its GDI+ bitmap while GDI+ is still running
  ImagingStop();
  Settings& s = Settings::I();
  if (s.clearOnExit) history.ClearAll();
  PersistNow();
  // "Save history between restarts" off (or clear-on-exit): nothing of this
  // session may stay on disk. History is not reloaded, so every blob is now
  // unreferenced; the sweep also removes blobs of image jobs that finished
  // after their item was dropped (ImagingStop discards their results).
  if (!s.persist) history.ClearAll();
  if (!s.persist || s.clearOnExit) history.SweepOrphanBlobs();
  history.FreeThumbs();  // GDI+ objects must die before GdiplusShutdown
  if (g_trayAdded) {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_trayAdded = false;
  }
  UnregisterHotKey(hwndMain, HOTKEY_ID);
  RemoveClipboardFormatListener(hwndMain);
}

void App::ExitApp() {
  Settings& s = Settings::I();
  if (s.clearOnExit) history.ClearAll();
  HidePopup(false);
  DestroyWindow(hwndMain);
}

// ---------------------------------------------------------------- tray

void App::UpdateTray() {
  Settings& s = Settings::I();
  if (s.showTray && !g_trayAdded) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwndMain;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_APP_TRAY;
    g_nid.hIcon = hIconSmall ? hIconSmall : hIconApp;
    lstrcpynW(g_nid.szTip, updateAvailable.empty() ? L"ClipVault" : L"ClipVault — update available",
              ARRAYSIZE(g_nid.szTip));
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != 0;
    if (!g_trayAdded) {
      // try again with a newer struct size (older shell compatibility is not needed,
      // but NIM_ADD can transiently fail right after logon)
      Sleep(300);
      g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != 0;
    }
  } else if (!s.showTray && g_trayAdded) {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_trayAdded = false;
  } else if (g_trayAdded) {
    g_nid.hIcon = hIconSmall ? hIconSmall : hIconApp;
    lstrcpynW(g_nid.szTip, updateAvailable.empty() ? L"ClipVault" : L"ClipVault — update available",
              ARRAYSIZE(g_nid.szTip));
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
  }
}

// ---------------------------------------------------------------- updates

void App::CheckForUpdates(HWND parent) {
  updateParent = parent;
  updateSilent = false;  // a click while an automatic check runs turns it into a visible one
  UpdateCheckStart(hwndMain, WM_APP_UPDATE_CHECKED);
}

void App::MaybeAutoCheckUpdates() {
  Settings& s = Settings::I();
  if (!s.autoUpdateCheck) return;
  u64 now = NowMs();
  if (s.lastUpdateCheck && now - s.lastUpdateCheck < 24ULL * 3600 * 1000) return;
  updateSilent = true;
  if (!UpdateCheckStart(hwndMain, WM_APP_UPDATE_CHECKED)) updateSilent = false;
}

void App::OnUpdateChecked(void* p) {
  std::unique_ptr<UpdateCheckResult> r((UpdateCheckResult*)p);
  HWND owner = updateParent && IsWindow(updateParent) ? updateParent : nullptr;
  const bool silent = updateSilent;
  updateSilent = false;
  if (r->kind != UpdateCheckResult::Error) {
    Settings::I().lastUpdateCheck = NowMs();
    Settings::I().Save();
    updateAvailable = r->kind == UpdateCheckResult::Available ? r->latest : L"";
    UpdateTray();             // the tooltip says when there is an update
    SettingsWindowRefresh();  // and so does the Settings footer
  }
  if (silent) return;  // automatic check: never interrupt with a dialog
  if (r->kind == UpdateCheckResult::Error) {
    MessageBoxW(owner, r->error.c_str(), L"ClipVault", MB_OK | MB_ICONINFORMATION);
    return;
  }
  if (r->kind == UpdateCheckResult::UpToDate) {
    MessageBoxW(owner, L"You're up to date. ClipVault " CV_VERSION L" is the latest version.", L"ClipVault",
                MB_OK | MB_ICONINFORMATION);
    return;
  }
  if (!RunningFromInstaller()) {
    // portable copy: there is nothing to replace in place, so point to the download
    if (MessageBoxW(owner, (L"ClipVault " + r->latest + L" is available. Open the download page?").c_str(),
                    L"ClipVault", MB_YESNO | MB_ICONQUESTION) == IDYES)
      ShellExecuteW(nullptr, L"open", L"https://github.com/orchill/clipvault/releases/latest", nullptr, nullptr,
                    SW_SHOWNORMAL);
    return;
  }
  if (MessageBoxW(owner,
                  (L"ClipVault " + r->latest + L" is available. Update now?\n\nClipVault restarts and keeps your history.")
                      .c_str(),
                  L"ClipVault", MB_YESNO | MB_ICONQUESTION) == IDYES)
    UpdateDownloadStart(hwndMain, WM_APP_UPDATE_READY, r->latest);
}

void App::OnUpdateReady(void* p) {
  std::unique_ptr<UpdateDownloadResult> r((UpdateDownloadResult*)p);
  HWND owner = updateParent && IsWindow(updateParent) ? updateParent : nullptr;
  if (!r->ok) {
    MessageBoxW(owner, r->error.c_str(), L"ClipVault", MB_OK | MB_ICONWARNING);
    return;
  }
  // The checked installer runs silently, closes this copy, replaces the files and starts ClipVault again.
  wstring cmd = L"\"" + r->installerPath + L"\" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER /relaunch=1";
  STARTUPINFOW si{sizeof(si)};
  PROCESS_INFORMATION pi{};
  std::vector<wchar_t> buf(cmd.begin(), cmd.end());
  buf.push_back(0);
  if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    MessageBoxW(owner, L"Couldn't start the installer.", L"ClipVault", MB_OK | MB_ICONWARNING);
    return;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  ExitApp();
}

void App::ConfirmClearHistory(HWND parent) {
  // pinned items are kept; they can be deleted one by one
  if (MessageBoxW(parent, L"Clear the clipboard history? Pinned items are kept.", L"ClipVault",
                  MB_YESNO | MB_ICONQUESTION) == IDYES) {
    history.ClearUnpinned();
    SchedulePersist();
    PopupRefresh();
  }
}

bool App::CursorOverTrayIcon() const {
  if (!g_trayAdded) return false;
  NOTIFYICONIDENTIFIER id{};
  id.cbSize = sizeof(id);
  id.hWnd = g_nid.hWnd;
  id.uID = g_nid.uID;
  RECT rc;
  POINT pt;
  if (FAILED(Shell_NotifyIconGetRect(&id, &rc)) || !GetCursorPos(&pt)) return false;
  return PtInRect(&rc, pt) != 0;
}

// ---------------------------------------------------------------- popup show/hide

void App::TogglePopup() {
  if (IsWindowVisible(hwndMain))
    HidePopup(true);
  else
    ShowPopup();
}

// Centers the popup (at its current size) on the monitor `ref` is on, upper third.
// Also called after a DPI change, when the size has just been recomputed.
void App::PlacePopup(HWND ref) {
  int w = ui.width, h = ui.height;
  HMONITOR mon = MonitorFromWindow(ref, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  RECT rc = {0, 0, w, h};
  if (GetMonitorInfoW(mon, &mi)) {
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 3;
    // keep inside work area
    if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
    if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    rc = {x, y, x + w, y + h};
  }
  SetWindowPos(hwndMain, HWND_TOPMOST, rc.left, rc.top, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

void App::ShowPopup() {
  // remember where the user was so Enter can paste back into it
  prevWindow = GetForegroundWindow();

  // reset transient state for a fresh view (search + selection)
  PopupReset();
  QueueMissingThumbs();

  PlacePopup(prevWindow ? prevWindow : hwndMain);

  // robust focus acquisition (hotkey does not grant foreground rights)
  DWORD prevThread = prevWindow ? GetWindowThreadProcessId(prevWindow, nullptr) : 0;
  DWORD ourThread = GetCurrentThreadId();
  if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, TRUE);
  SetForegroundWindow(hwndMain);
  if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, FALSE);
  SetFocus(hwndEdit);
}

void App::HidePopup(bool restoreFocus) {
  if (!IsWindowVisible(hwndMain)) return;
  PopupHidePreview();
  KillTimer(hwndMain, TIMER_PASTE);
  ShowWindow(hwndMain, SW_HIDE);
  if (restoreFocus && prevWindow && IsWindow(prevWindow)) {
    // re-activate the window the user came from; the OS restores its inner focus
    DWORD ourThread = GetCurrentThreadId();
    DWORD prevThread = GetWindowThreadProcessId(prevWindow, nullptr);
    if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, TRUE);
    SetForegroundWindow(prevWindow);
    if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, FALSE);
  }
}

// ---------------------------------------------------------------- capture pipeline

void App::OnClipboardUpdate() {
  DWORD seq = GetClipboardSequenceNumber();
  ALOG("update: seq=%lu selfSeq=%lu monitoring=%d", (unsigned long)seq, (unsigned long)selfSeq,
       (int)monitoring);
  if (!monitoring) return;
  if (selfSeq && seq == selfSeq) return;  // our own write echoing back
  Settings& s = Settings::I();

  CaptureResult c = CaptureClipboard();
  ALOG("captured ok=%d type=%d", (int)c.ok, (int)c.type);
  if (!c.ok) return;
  if (!c.srcApp.empty() && s.IsExcluded(ToLowerW(c.srcApp))) return;  // privacy exclusion

  u64 ts = NowMs();
  u64 hash = 0;
  switch (c.type) {
    case ItemType::Image:
      // image hashes come from decoded pixels on the worker thread; the
      // sequence-number guard above covers image echoes
      break;
    case ItemType::Text:
      hash = TextHash(c.text);
      break;
    case ItemType::Files: {
      wstring joined;
      for (auto& f : c.files) {
        joined += f;
        joined += L'\n';
      }
      hash = TextHash(joined);
      break;
    }
    case ItemType::Rtf:
      hash = Fnv64(c.rtfBytes.data(), c.rtfBytes.size());
      break;
    case ItemType::Html:
      hash = Fnv64(c.htmlBytes.data(), c.htmlBytes.size());
      break;
  }
  if (hash && hash == lastSelfHash && ts - lastSelfTs < 500) return;  // echo guard

  if (c.type == ItemType::Image) {
    auto job = std::make_shared<ImageJob>();
    job->item.id = NewId();
    job->item.type = ItemType::Image;
    job->item.ts = ts;
    job->item.srcApp = c.srcApp;
    job->item.text = L"";
    job->pngBytes = std::move(c.pngBytes);
    job->dibHeader = std::move(c.dibHeader);
    job->dibBits = std::move(c.dibBits);
    job->dibHasAlpha = c.dibHasAlpha;
    ImagingPost(std::move(job));
    return;  // history insertion happens in OnImageReady
  }

  Item it;
  it.id = NewId();
  it.type = c.type;
  it.ts = ts;
  it.srcApp = c.srcApp;
  it.size = c.contentSize;
  it.hash = hash;
  it.text = c.text.substr(0, Item::kTextRamCap);
  // never keep half of a surrogate pair at the cut
  if (c.text.size() > Item::kTextRamCap && !it.text.empty() && IS_HIGH_SURROGATE(it.text.back()))
    it.text.pop_back();
  it.textLower = ToLowerW(it.text);
  if (s.forgetSecrets && c.type != ItemType::Image && c.type != ItemType::Files && LooksSensitive(c.text))
    it.forgetAt = ts + 60 * 1000;  // removed a minute from now unless pinned

  // large payloads go to content-addressed blob files; metadata stays small
  auto writeBlob = [&](const string& ext, const void* data, size_t len) -> string {
    string name = HashToHex(it.hash) + ext;
    if (!WriteAllBytesAtomic(BlobDir() + L"\\" + Utf8ToUtf16(name), data, len)) return "";
    return name;
  };

  switch (c.type) {
    case ItemType::Text:
      if (c.text.size() > Item::kTextRamCap) {
        string u8 = Utf16ToUtf8(c.text);
        it.blobFile = writeBlob(".txt", u8.data(), u8.size());
      }
      break;
    case ItemType::Rtf:
      it.blobFile = writeBlob(".rtf", c.rtfBytes.data(), c.rtfBytes.size());
      break;
    case ItemType::Html:
      it.blobFile = writeBlob(".html", c.htmlBytes.data(), c.htmlBytes.size());
      break;
    case ItemType::Files:
      break;
    default:
      return;
  }

  int status = history.Add(std::move(it));
  ALOG("Add status=%d", status);
  if (status < 0) return;
  SchedulePersist();  // only images count against the image budget (checked in OnImageReady)
  PopupRefresh();
  ForgetExpired();  // arms the timer when the new or re-copied item carries a forget time
}

// Removes unpinned items whose forget time has passed, then sleeps until the next one.
void App::ForgetExpired() {
  u64 now = NowMs(), next = 0;
  bool removed = false;
  for (size_t i = 0; i < history.Items().size();) {
    Item& it = history.Items()[i];
    if (it.forgetAt && it.pinned) it.forgetAt = 0;  // pinning keeps it
    if (it.forgetAt && it.forgetAt <= now) {
      history.Remove(it.id);
      removed = true;
      continue;
    }
    if (it.forgetAt && (!next || it.forgetAt < next)) next = it.forgetAt;
    i++;
  }
  if (removed) {
    SchedulePersist();
    PopupRefresh();
  }
  if (next) SetTimer(hwndMain, TIMER_FORGET, (UINT)std::max<u64>(next - now, 1000), nullptr);
  else KillTimer(hwndMain, TIMER_FORGET);
}

void App::QueueMissingThumbs() {
  // thumbnails are runtime-only; after a restart, rebuild them lazily off-thread
  for (auto& it : history.Items()) {
    if (it.type == ItemType::Image && !it.thumb && !it.thumbPending && !it.imgFile.empty()) {
      it.thumbPending = true;
      auto job = std::make_shared<ImageJob>();
      job->thumbOnly = true;
      job->item.id = it.id;
      job->item.imgFile = it.imgFile;
      job->item.imgJpeg = it.imgJpeg;
      ImagingPost(std::move(job));
    }
  }
}

void App::OnImageReady(void* result) {
  std::unique_ptr<ImageResult> res((ImageResult*)result);
  if (!res) return;
  if (res->thumbOnly) {
    Item* ex = history.Find(res->item.id);
    if (ex) {
      // leave thumbPending set when the blob failed to decode: the file is
      // gone/corrupt, so re-probing on every popup open would be wasted work
      ex->thumbPending = res->item.thumb == nullptr;
      if (!ex->thumb && res->item.thumb) ex->thumb = std::move(res->item.thumb);
      PopupRefresh();
    }
    return;  // an unused thumbnail is freed with `res`
  }
  Settings& s = Settings::I();
  Item it = std::move(res->item);
  ALOG("OnImageReady: id=%lld img=%s", (long long)it.id, it.imgFile.c_str());
  int status = history.Add(std::move(it));
  if (status >= 0) {
    history.EnforceImageBudget((u64)s.maxImageMB << 20);
    SchedulePersist();
    PopupRefresh();
  }
}

// ---------------------------------------------------------------- actions

bool App::WriteToClipboard(const Item& it, bool plainText) {
  // the owner must be a real window: SetClipboardData can fail after
  // EmptyClipboard when the clipboard was opened with a NULL owner
  bool ok = RestoreItemToClipboard(it, hwndMain, plainText);
  if (ok) {
    selfSeq = GetClipboardSequenceNumber();
    lastSelfHash = it.hash;
    lastSelfTs = NowMs();
  }
  return ok;
}

void App::RestoreAndPaste(Item* it, bool plainText) {
  if (!it) return;
  ALOG("RestoreAndPaste: id=%lld type=%d img=%s", (long long)it->id, (int)it->type, it->imgFile.c_str());
  bool ok = WriteToClipboard(*it, plainText);
  if (!ok) {
    // restoration failed (blob missing / clipboard locked): keep the popup
    // open — the unchanged clipboard is the feedback, and the user can retry
    return;
  }
  HidePopup(true);
  if (Settings::I().autoPaste && prevWindow && IsWindow(prevWindow)) {
    SetForegroundWindow(prevWindow);
    SetTimer(hwndMain, TIMER_PASTE, 90, nullptr);
  }
}

void App::CopyAgain(const Item& it) { WriteToClipboard(it); }

void App::OnKey(KeyCmd cmd) {
  switch (cmd) {
    case KeyCmd::Esc:
      HidePopup(true);
      break;
    case KeyCmd::Enter:
      PopupActivateSelection(false);
      break;
    case KeyCmd::EnterPlain:
      PopupActivateSelection(true);
      break;
    case KeyCmd::Delete:
      PopupDeleteSelection();
      break;
    case KeyCmd::Pin:
      PopupPinSelection();
      break;
    case KeyCmd::Copy:
      PopupCopySelection();
      break;
    case KeyCmd::Up:
    case KeyCmd::Down:
    case KeyCmd::PgUp:
    case KeyCmd::PgDn:
      PopupMoveSelection(cmd);
      break;
  }
}

// ---------------------------------------------------------------- persistence

void App::SchedulePersist() {
  SetTimer(hwndMain, TIMER_PERSIST, 1500, nullptr);  // coalesce bursts into one write
}

void App::PersistNow() {
  KillTimer(hwndMain, TIMER_PERSIST);
  bool ok = storage.Save(history);
  ALOG("save ok=%d", (int)ok);
  if (ok) {
    persistRetries = 0;
    return;
  }
  // write failed (disk full / locked file): retry a bounded number of times,
  // then stay silent until the next history change re-schedules persistence
  if (persistRetries < 3) {
    persistRetries++;
    SchedulePersist();
  }
}

void App::ApplyMonitoring() {
  Settings& s = Settings::I();
  monitoring = !s.pauseMonitoring;
  if (monitoring)
    AddClipboardFormatListener(hwndMain);
  else
    RemoveClipboardFormatListener(hwndMain);
}

bool App::ReapplyHotkey() {
  UnregisterHotKey(hwndMain, HOTKEY_ID);
  Settings& s = Settings::I();
  hotkeyOk = RegisterHotKey(hwndMain, HOTKEY_ID, s.hotkeyMods | MOD_NOREPEAT, s.hotkeyVk) != 0;
  return hotkeyOk;
}

void App::CommitSettings() {
  Settings& s = Settings::I();
  s.Save();
  s.ApplyRunKey();
  ApplySettingsChanged();
  SettingsWindowRefresh();
}

// EXPERIMENTAL Win+V: the hook exists only while the setting is on
void App::SyncWinVHook() {
  Settings& s = Settings::I();
  if (s.useWinV) {
    if (!WinVHookInstall(hwndMain, WM_APP_SHOWPOPUP)) s.useWinV = false;  // could not hook: stay off
  } else {
    WinVHookRemove();
  }
}

void App::ApplySettingsChanged() {
  Settings& s = Settings::I();
  SyncWinVHook();
  // persistence just turned off: remove the saved history file now (blobs
  // stay until exit because this session still pastes from them)
  if (!s.persist) PersistNow();
  ApplyMonitoring();
  ReapplyHotkey();
  UpdateTray();
  ui.ApplyDpi(hwndMain, s.themeMode);
  RefreshAppIcon();
  SendMessageW(hwndEdit, WM_SETFONT, (WPARAM)ui.hUi, TRUE);
  history.EnforceImageBudget((u64)s.maxImageMB << 20);
  PopupRebuild();  // recompute metrics + view
  SetTimer(hwndMain, TIMER_CLEAN, 6ULL * 3600ULL * 1000ULL, nullptr);
}

// ---------------------------------------------------------------- wndproc plumbing

static void DoPersistTick() { A().PersistNow(); }

static void DoPasteTick() {
  // Ctrl+V into the restored focus target — but only if the user has not
  // changed focus during the delay; pasting into an unrelated window is worse
  // than not pasting. No polling: this runs once from the 90 ms timer.
  App& a = A();
  if (!a.prevWindow || !IsWindow(a.prevWindow)) return;
  if (GetForegroundWindow() != a.prevWindow) return;
  INPUT in[4]{};
  in[0].type = INPUT_KEYBOARD;
  in[0].ki.wVk = VK_CONTROL;
  in[1].type = INPUT_KEYBOARD;
  in[1].ki.wVk = 'V';
  in[2].type = INPUT_KEYBOARD;
  in[2].ki.wVk = 'V';
  in[2].ki.dwFlags = KEYEVENTF_KEYUP;
  in[3].type = INPUT_KEYBOARD;
  in[3].ki.wVk = VK_CONTROL;
  in[3].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(4, in, sizeof(INPUT));
}

static void ShowTrayMenu(HWND hwnd) {
  Settings& s = Settings::I();
  App& a = A();
  enum { M_OPEN = 1001, M_SETTINGS, M_PAUSE, M_CLEAR, M_PASTE, M_STARTUP, M_UPDATE, M_QUIT };

  HMENU m = CreatePopupMenu();
  wstring openLabel = L"Open clipboard history" + wstring(L"\t") + HotkeyToString(s.hotkeyMods, s.hotkeyVk);
  auto check = [](bool on) -> UINT { return MF_STRING | (on ? MF_CHECKED : 0); };
  AppendMenuW(m, MF_STRING, M_OPEN, openLabel.c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, check(s.pauseMonitoring), M_PAUSE, L"Pause monitoring");
  AppendMenuW(m, check(s.autoPaste), M_PASTE, L"Paste on Enter");
  AppendMenuW(m, check(s.startWithWindows), M_STARTUP, L"Start with Windows");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, M_CLEAR, L"Clear history…");
  AppendMenuW(m, MF_STRING, M_SETTINGS, L"Settings…");
  wstring updLabel = A().updateAvailable.empty() ? wstring(L"Check for updates…")
                                                 : L"Update available: " + A().updateAvailable + L"…";
  AppendMenuW(m, MF_STRING, M_UPDATE, updLabel.c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, M_QUIT, L"Quit");
  SetMenuDefaultItem(m, M_OPEN, FALSE);

  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(hwnd);  // menus dismiss properly when the window is foreground
  int cmd = TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0,
                           hwnd, nullptr);
  PostMessageW(hwnd, WM_NULL, 0, 0);
  DestroyMenu(m);

  switch (cmd) {
    case M_OPEN: a.ShowPopup(); break;
    case M_SETTINGS: OpenSettingsWindow(); break;
    case M_PAUSE: s.pauseMonitoring = !s.pauseMonitoring; a.CommitSettings(); break;
    case M_PASTE: s.autoPaste = !s.autoPaste; a.CommitSettings(); break;
    case M_STARTUP: s.startWithWindows = !s.startWithWindows; a.CommitSettings(); break;
    case M_CLEAR: a.ConfirmClearHistory(hwnd); break;
    case M_UPDATE: a.CheckForUpdates(nullptr); break;
    case M_QUIT: a.ExitApp(); break;
    default: break;
  }
}

LRESULT AppWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  App& a = A();
  switch (msg) {
    case WM_CLIPBOARDUPDATE:
      a.OnClipboardUpdate();
      return 0;

    case WM_HOTKEY:
      if (wParam == HOTKEY_ID) a.TogglePopup();
      return 0;

    case WM_APP_IMAGE_READY:
      a.OnImageReady((void*)lParam);
      return 0;

    case WM_APP_KEY:
      a.OnKey((KeyCmd)wParam);
      return 0;

    case WM_APP_SHOWPOPUP:
      a.TogglePopup();
      return 0;

    case WM_APP_TRAY:
      if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
        // pressing the tray icon while the popup is open deactivates (hides)
        // it first; that click means "close", so don't reopen it here
        bool justClosed = a.deactivatedByTrayAt && GetTickCount64() - a.deactivatedByTrayAt < 1000;
        a.deactivatedByTrayAt = 0;
        if (!(justClosed && !IsWindowVisible(a.hwndMain))) a.TogglePopup();
      }
      else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) ShowTrayMenu(hwnd);
      return 0;

    case WM_APP_UPDATE_CHECKED:
      a.OnUpdateChecked((void*)lParam);
      return 0;

    case WM_APP_UPDATE_READY:
      a.OnUpdateReady((void*)lParam);
      return 0;

    case WM_APP_OPENSETTINGS:
      if ((LPARAM)lParam == OPENSETTINGS_MAGIC) OpenSettingsWindow();
      return 0;

    case WM_TIMER:
      if (wParam == TIMER_PERSIST) DoPersistTick();
      else if (wParam == TIMER_PASTE) {
        KillTimer(hwnd, TIMER_PASTE);
        DoPasteTick();
      } else if (wParam == TIMER_FORGET) {
        a.ForgetExpired();
      } else if (wParam == TIMER_CLEAN) {
        a.MaybeAutoCheckUpdates();
        a.history.AutoClean(Settings::I().autoCleanDays);
        a.SchedulePersist();
        PopupRefresh();
      }
      return 0;

    case WM_QUERYENDSESSION:
      a.PersistNow();
      return TRUE;

    case WM_ENDSESSION:
      if (wParam) a.Shutdown();  // logoff/shutdown skips ExitApp: run the same cleanup
      return 0;

    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;

    default:
      if (g_taskbarCreated && msg == g_taskbarCreated) {
        a.UpdateTray();  // explorer restarted: re-add the tray icon
        return 0;
      }
      return DefWindowProcW(hwnd, msg, wParam, lParam);
  }
}

}  // namespace cv
