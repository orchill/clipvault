#pragma once
#include "history.h"
#include "settings.h"
#include "storage.h"
#include "theme.h"

namespace cv {

constexpr UINT WM_APP_IMAGE_READY = WM_APP + 1;
constexpr UINT WM_APP_TRAY = WM_APP + 2;
constexpr UINT WM_APP_KEY = WM_APP + 3;
constexpr UINT WM_APP_SHOWPOPUP = WM_APP + 4;
constexpr UINT WM_APP_OPENSETTINGS = WM_APP + 6;
constexpr UINT WM_APP_UPDATE_CHECKED = WM_APP + 7;
constexpr UINT WM_APP_UPDATE_READY = WM_APP + 8;

constexpr LPARAM OPENSETTINGS_MAGIC = 0x434C5631;

constexpr int TIMER_PERSIST = 1;
constexpr int TIMER_PASTE = 2;
constexpr int TIMER_CLEAN = 3;
constexpr int TIMER_FORGET = 5;
constexpr int TIMER_PREVIEW = 4;
constexpr int HOTKEY_ID = 1;

enum class KeyCmd { Up, Down, PgUp, PgDn, Enter, EnterPlain, EnterQueue, Esc, Delete, Pin, Copy, Mark, Edit, NewSnippet };

struct App {
  History history;
  Storage storage;
  UiCtx ui;

  HWND hwndMain = nullptr;
  HWND hwndEdit = nullptr;
  HICON hIconApp = nullptr;
  HICON hIconSmall = nullptr;
  void RefreshAppIcon();

  bool monitoring = true;
  bool hotkeyOk = true;
  int persistRetries = 0;

  DWORD selfSeq = 0;
  u64 lastSelfHash = 0;
  u64 lastSelfTs = 0;
  i64 nextId = 1;

  HWND prevWindow = nullptr;
  u64 deactivatedByTrayAt = 0;
  void* popup = nullptr;

  bool Init(HINSTANCE hInst);
  void Shutdown();
  void ExitApp();

  void TogglePopup();
  void ShowPopup();
  void PlacePopup(HWND ref);
  void HidePopup(bool restoreFocus);

  void OnClipboardUpdate();
  void OnImageReady(void* result);
  void OnKey(KeyCmd cmd);
  void RestoreAndPaste(Item* it, bool plainText = false);
  wstring updateAvailable;
  bool updateSilent = false;
  void MaybeAutoCheckUpdates();
  void CheckForUpdates(HWND parent);
  void OnUpdateChecked(void* result);
  void OnUpdateReady(void* result);
  HWND updateParent = nullptr;
  void ForgetExpired();
  void CopyAgain(const Item& it);
  bool WriteToClipboard(const Item& it, bool plainText = false);
  bool PasteNow(const Item& it, bool plainText, bool force);
  void PasteJoined(const std::vector<Item*>& items);
  void StartPasteQueue(const std::vector<Item*>& items);
  bool PasteNextQueued();
  void CancelPasteQueue();
  void AddSnippet(const wstring& text);
  std::vector<i64> pasteQueue;
  u64 queueStamp = 0;
  i64 NewItemId();
  bool CursorOverTrayIcon() const;

  void SchedulePersist();
  void PersistNow();
  void ApplyMonitoring();
  bool ReapplyHotkey();
  void ApplySettingsChanged();
  void SyncWinVHook();

  void CommitSettings();
  void UpdateTray();
  void ConfirmClearHistory(HWND parent);
  void QueueMissingThumbs();
};

App& A();

LRESULT AppWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

}
