// app.h — application orchestrator: wiring between capture/imaging/history/UI/tray.
#pragma once
#include "history.h"
#include "settings.h"
#include "storage.h"
#include "theme.h"

namespace cv {

// WM_APP message codes
constexpr UINT WM_APP_IMAGE_READY = WM_APP + 1;  // lParam = ImageResult* (heap; UI frees)
constexpr UINT WM_APP_TRAY = WM_APP + 2;         // tray icon callbacks
constexpr UINT WM_APP_KEY = WM_APP + 3;          // wParam = KeyCmd from search edit
constexpr UINT WM_APP_SHOWPOPUP = WM_APP + 4;    // second instance / tray
constexpr UINT WM_APP_OPENSETTINGS = WM_APP + 6;
constexpr UINT WM_APP_UPDATE_CHECKED = WM_APP + 7;  // lParam = UpdateCheckResult* (heap; UI frees)
constexpr UINT WM_APP_UPDATE_READY = WM_APP + 8;    // lParam = UpdateDownloadResult* (heap; UI frees)
// automation-only: requires this magic in lParam so stray window messages
// in the WM_APP range can never open the settings window
constexpr LPARAM OPENSETTINGS_MAGIC = 0x434C5631;

constexpr int TIMER_PERSIST = 1;   // debounced metadata flush
constexpr int TIMER_PASTE = 2;     // deferred Ctrl+V after focus restore
constexpr int TIMER_CLEAN = 3;    // periodic auto-cleanup (6h)
constexpr int TIMER_FORGET = 5;   // one-shot: remove copied secrets once their minute is up
constexpr int TIMER_PREVIEW = 4;  // hover dwell before the large image preview shows
constexpr int HOTKEY_ID = 1;

enum class KeyCmd { Up, Down, PgUp, PgDn, Enter, EnterPlain, Esc, Delete, Pin, Copy };

struct App {
  History history;
  Storage storage;
  UiCtx ui;

  HWND hwndMain = nullptr;  // popup window (doubles as message/tray/hotkey window)
  HWND hwndEdit = nullptr;  // search edit (child)
  HICON hIconApp = nullptr;    // themed window/taskbar icon (big)
  HICON hIconSmall = nullptr;  // themed tray / title-bar icon
  void RefreshAppIcon();

  bool monitoring = true;  // false when paused
  bool hotkeyOk = true;    // last RegisterHotKey result (surfaced to the user)
  int persistRetries = 0;  // bounded retries after a failed items.json write
  // echo guard: clipboard sequence number right after our own write. The
  // WM_CLIPBOARDUPDATE for that write arrives later, so a bool set around the
  // write cannot catch it; the sequence number can.
  DWORD selfSeq = 0;
  u64 lastSelfHash = 0;  // secondary guard (e.g. another tool re-posting our write)
  u64 lastSelfTs = 0;
  i64 nextId = 1;

  HWND prevWindow = nullptr;  // focus restore target
  u64 deactivatedByTrayAt = 0;  // tick when a tray click deactivated (hid) the popup
  void* popup = nullptr;      // PopupState* (opaque, owned by popup.cpp)

  bool Init(HINSTANCE hInst);
  void Shutdown();  // idempotent; also run on WM_ENDSESSION
  void ExitApp();

  void TogglePopup();
  void ShowPopup();
  void PlacePopup(HWND ref);
  void HidePopup(bool restoreFocus);

  void OnClipboardUpdate();
  void OnImageReady(void* result);
  void OnKey(KeyCmd cmd);
  void RestoreAndPaste(Item* it, bool plainText = false);   // set clipboard + close + optional Ctrl+V
  wstring updateAvailable;            // newest version found by a check ("" = none / not checked)
  bool updateSilent = false;          // the running check was started automatically: no dialogs
  void MaybeAutoCheckUpdates();       // once a day, only if the user turned it on
  void CheckForUpdates(HWND parent);  // user-started; asks before downloading anything
  void OnUpdateChecked(void* result);
  void OnUpdateReady(void* result);
  HWND updateParent = nullptr;
  void ForgetExpired();             // remove items whose forget time has passed, re-arm the timer
  void CopyAgain(const Item& it);   // set clipboard only
  bool WriteToClipboard(const Item& it, bool plainText = false);
  bool CursorOverTrayIcon() const;

  void SchedulePersist();
  void PersistNow();
  void ApplyMonitoring();
  bool ReapplyHotkey();
  void ApplySettingsChanged();  // apply the current Settings to the running app
  void SyncWinVHook();          // install/remove the experimental Win+V keyboard hook
  // The one path for every settings change (settings window and tray menu):
  // save config.json, update the Run key, apply live, refresh the settings window.
  void CommitSettings();
  void UpdateTray();
  void ConfirmClearHistory(HWND parent);  // "Clear history?" (pinned items are kept)
  void QueueMissingThumbs();
};

App& A();

LRESULT AppWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

}  // namespace cv
