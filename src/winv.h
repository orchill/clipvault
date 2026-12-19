#pragma once
#include "util.h"

namespace cv {

enum class WinVAction { Pass, Swallow, SwallowAndOpen };
constexpr ULONG_PTR kWinVInjectedMarker = 0x434C5657;
WinVAction WinVDecide(DWORD vk, bool keyDown, bool keyUp, ULONG_PTR extraInfo, bool winHeld,
                      bool otherModifierHeld, bool& swallowing);

bool WinVHookInstall(HWND notifyWnd, UINT msg);
void WinVHookRemove();
bool WinVHookActive();

constexpr const wchar_t* kWindowsClipboardKey = L"Software\\Microsoft\\Clipboard";
int ReadWindowsHistory(const wchar_t* subkey = kWindowsClipboardKey);
bool WriteWindowsHistory(int value, const wchar_t* subkey = kWindowsClipboardKey);
inline bool WindowsHistoryEnabled() { return ReadWindowsHistory() > 0; }

wstring BuildBackupReg(int prev, const wchar_t* subkey = kWindowsClipboardKey);

bool DisableWindowsHistory(const wstring& backupPath, int& prevOut,
                           const wchar_t* subkey = kWindowsClipboardKey);

bool RestoreWindowsHistory(int prev, const wstring& backupPath,
                           const wchar_t* subkey = kWindowsClipboardKey);

}
