// winv.h — EXPERIMENTAL: use Win+V for ClipVault, and switch off Windows' own clipboard history.
//
// Windows owns the Win+V shortcut (RegisterHotKey on it fails with
// ERROR_HOTKEY_ALREADY_REGISTERED), so the only way to answer it is a
// low-level keyboard hook that sees the key first. Both pieces are opt-in,
// reversible, and off by default.
#pragma once
#include "util.h"

namespace cv {

// ---- Win+V hook ----
// The hook's decision, separated from the Win32 plumbing so it can be unit-tested.
// `swallowing` is the hook's state: a Win+V press was taken, so its key repeats
// and its key-up are swallowed as well.
enum class WinVAction { Pass, Swallow, SwallowAndOpen };
constexpr ULONG_PTR kWinVInjectedMarker = 0x434C5657;  // tags the keystroke ClipVault injects itself
WinVAction WinVDecide(DWORD vk, bool keyDown, bool keyUp, ULONG_PTR extraInfo, bool winHeld,
                      bool otherModifierHeld, bool& swallowing);

// Installs a WH_KEYBOARD_LL hook on the calling thread (it must pump messages).
// Win+V is swallowed and `msg` is posted to `notifyWnd`; the Start menu is kept
// from opening on the Win key release. Plain Win+V only: Ctrl/Alt/Shift
// combinations are left alone. Idempotent.
bool WinVHookInstall(HWND notifyWnd, UINT msg);
void WinVHookRemove();
bool WinVHookActive();

// ---- Windows' own clipboard history (HKCU\Software\Microsoft\Clipboard) ----
// Values: -1 = the registry value is absent, 0 = off, 1 = on.
// `subkey` exists only so the tests can use a scratch key.
constexpr const wchar_t* kWindowsClipboardKey = L"Software\\Microsoft\\Clipboard";
int ReadWindowsHistory(const wchar_t* subkey = kWindowsClipboardKey);
bool WriteWindowsHistory(int value, const wchar_t* subkey = kWindowsClipboardKey);  // -1 deletes it
inline bool WindowsHistoryEnabled() { return ReadWindowsHistory() > 0; }

// Text of a .reg file that restores `prev` (double-click to undo by hand).
wstring BuildBackupReg(int prev, const wchar_t* subkey = kWindowsClipboardKey);
// Saves the backup file, then turns Windows' history off. Returns false (and
// changes nothing) if the backup could not be written. `prevOut` = previous value.
bool DisableWindowsHistory(const wstring& backupPath, int& prevOut,
                           const wchar_t* subkey = kWindowsClipboardKey);
// Puts the recorded value back and deletes the backup file.
bool RestoreWindowsHistory(int prev, const wstring& backupPath,
                           const wchar_t* subkey = kWindowsClipboardKey);

}  // namespace cv
