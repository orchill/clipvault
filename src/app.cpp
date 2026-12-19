#include "app.h"
#include "app_log.h"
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

namespace cv {

static App g_app;
App& A() { return g_app; }

static UINT g_taskbarCreated = 0;
static NOTIFYICONDATAW g_nid = {};
static bool g_trayAdded = false;

bool App::Init(HINSTANCE hInst) {
  DataDir();
  g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  RefreshAppIcon();
  if (!hIconApp)
    hIconApp = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);

  if (!CreatePopupWindow(hInst)) return false;

  ImagingStart(hwndMain, WM_APP_IMAGE_READY);
  bool loaded = storage.Load(history);
  history.AutoClean(Settings::I().autoCleanDays);

  if (loaded && !Storage::HasQuarantine()) history.SweepOrphanBlobs();

  ApplyMonitoring();
  ReapplyHotkey();
  UpdateTray();
  SyncWinVHook();
  ForgetExpired();
  MaybeAutoCheckUpdates();
  UpdateCleanup();

  SetTimer(hwndMain, TIMER_CLEAN, 6ULL * 3600ULL * 1000ULL, nullptr);
  return true;
}

void App::Shutdown() {
  static bool done = false;
  if (done) return;
  done = true;
  WinVHookRemove();
  PopupHidePreview();
  ImagingStop();
  Settings& s = Settings::I();
  if (s.clearOnExit) history.ClearAll();
  PersistNow();

  if (!s.persist) history.ClearAll(true);
  if (!s.persist || s.clearOnExit) history.SweepOrphanBlobs();
  history.FreeThumbs();
  if (g_trayAdded) {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    g_trayAdded = false;
  }
  Storage::DropBackup();
  UnregisterHotKey(hwndMain, HOTKEY_ID);
  RemoveClipboardFormatListener(hwndMain);
}

void App::ExitApp() {
  Settings& s = Settings::I();
  if (s.clearOnExit) history.ClearAll();
  HidePopup(false);
  DestroyWindow(hwndMain);
}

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

void App::ConfirmClearHistory(HWND parent) {

  if (MessageBoxW(parent, L"Clear the clipboard history? Pinned items are kept.", L"ClipVault",
                  MB_YESNO | MB_ICONQUESTION) == IDYES) {
    history.ClearUnpinned();
    Storage::DropBackup();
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

void App::TogglePopup() {
  if (IsWindowVisible(hwndMain))
    HidePopup(true);
  else if (!PasteNextQueued())
    ShowPopup();
}

void App::PlacePopup(HWND ref) {
  int w = ui.width, h = ui.height;
  HMONITOR mon = MonitorFromWindow(ref, MONITOR_DEFAULTTONEAREST);
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  RECT rc = {0, 0, w, h};
  if (GetMonitorInfoW(mon, &mi)) {
    int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 3;

    if (x + w > mi.rcWork.right) x = mi.rcWork.right - w;
    if (y + h > mi.rcWork.bottom) y = mi.rcWork.bottom - h;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;
    rc = {x, y, x + w, y + h};
  }
  SetWindowPos(hwndMain, HWND_TOPMOST, rc.left, rc.top, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

void App::ShowPopup() {

  prevWindow = GetForegroundWindow();

  PopupReset();
  QueueMissingThumbs();

  PlacePopup(prevWindow ? prevWindow : hwndMain);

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

    DWORD ourThread = GetCurrentThreadId();
    DWORD prevThread = GetWindowThreadProcessId(prevWindow, nullptr);
    if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, TRUE);
    SetForegroundWindow(prevWindow);
    if (prevThread && prevThread != ourThread) AttachThreadInput(ourThread, prevThread, FALSE);
  }
}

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
    case KeyCmd::EnterQueue:
      PopupStartQueue();
      break;
    case KeyCmd::Mark:
      PopupToggleMark();
      break;
    case KeyCmd::Edit:
      PopupEditSelection();
      break;
    case KeyCmd::NewSnippet:
      PopupNewSnippet();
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

void App::SchedulePersist() {
  SetTimer(hwndMain, TIMER_PERSIST, 1500, nullptr);
}

void App::PersistNow() {
  KillTimer(hwndMain, TIMER_PERSIST);
  bool ok = storage.Save(history);
  ALOG("save ok=%d", (int)ok);
  if (ok) {
    persistRetries = 0;
    return;
  }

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

void App::SyncWinVHook() {
  Settings& s = Settings::I();
  if (s.useWinV) {
    if (!WinVHookInstall(hwndMain, WM_APP_SHOWPOPUP)) s.useWinV = false;
  } else {
    WinVHookRemove();
  }
}

void App::ApplySettingsChanged() {
  Settings& s = Settings::I();
  SyncWinVHook();

  if (!s.persist) PersistNow();
  ApplyMonitoring();
  ReapplyHotkey();
  UpdateTray();
  ui.ApplyDpi(hwndMain, s.themeMode);
  RefreshAppIcon();
  SendMessageW(hwndEdit, WM_SETFONT, (WPARAM)ui.hUi, TRUE);
  history.EnforceImageBudget((u64)s.maxImageMB << 20);
  PopupRebuild();
  SetTimer(hwndMain, TIMER_CLEAN, 6ULL * 3600ULL * 1000ULL, nullptr);
}

static void DoPersistTick() { A().PersistNow(); }

static void DoPasteTick() {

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
  enum { M_OPEN = 1001, M_SETTINGS, M_PAUSE, M_CLEAR, M_PASTE, M_STARTUP, M_UPDATE, M_QUIT, M_QUEUE };

  HMENU m = CreatePopupMenu();
  wstring openLabel = L"Open clipboard history" + wstring(L"\t") + HotkeyToString(s.hotkeyMods, s.hotkeyVk);
  auto check = [](bool on) -> UINT { return MF_STRING | (on ? MF_CHECKED : 0); };
  AppendMenuW(m, MF_STRING, M_OPEN, openLabel.c_str());
  if (!a.pasteQueue.empty()) {
    wstring q = L"Stop pasting one by one (" + std::to_wstring(a.pasteQueue.size()) + L" left)";
    AppendMenuW(m, MF_STRING, M_QUEUE, q.c_str());
  }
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
  SetForegroundWindow(hwnd);
  int cmd = TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0,
                           hwnd, nullptr);
  PostMessageW(hwnd, WM_NULL, 0, 0);
  DestroyMenu(m);

  switch (cmd) {
    case M_OPEN: a.ShowPopup(); break;
    case M_QUEUE: a.CancelPasteQueue(); break;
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
        static int waited = 0;
        bool held = ((GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) |
                      GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        if (held && waited < 20) {
          waited++;
          return 0;
        }
        waited = 0;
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
      if (wParam) a.Shutdown();
      return 0;

    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;

    default:
      if (g_taskbarCreated && msg == g_taskbarCreated) {
        a.UpdateTray();
        return 0;
      }
      return DefWindowProcW(hwnd, msg, wParam, lParam);
  }
}

}
