#include "winv.h"

namespace cv {

namespace {

HHOOK g_hook = nullptr;
HWND g_wnd = nullptr;
UINT g_msg = 0;
bool g_swallowV = false;  // a Win+V press was swallowed; swallow its repeats and key-up too

constexpr ULONG_PTR kMagic = kWinVInjectedMarker;

bool Down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// Releasing the Win key opens the Start menu unless another key was pressed
// while it was held. The swallowed V never reached the system, so press a
// harmless unassigned key (0xE8) to count as "another key".
void MaskStartMenu() {
  INPUT in[2]{};
  in[0].type = INPUT_KEYBOARD;
  in[0].ki.wVk = 0xE8;
  in[0].ki.dwExtraInfo = kMagic;
  in[1] = in[0];
  in[1].ki.dwFlags = KEYEVENTF_KEYUP;
  SendInput(2, in, sizeof(INPUT));
}

LRESULT CALLBACK LowLevelKeyProc(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION) {
    const KBDLLHOOKSTRUCT* k = (const KBDLLHOOKSTRUCT*)lp;
    bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
    bool up = wp == WM_KEYUP || wp == WM_SYSKEYUP;
    bool win = Down(VK_LWIN) || Down(VK_RWIN);
    bool other = Down(VK_CONTROL) || Down(VK_SHIFT) || Down(VK_MENU);
    switch (WinVDecide(k->vkCode, down, up, k->dwExtraInfo, win, other, g_swallowV)) {
      case WinVAction::SwallowAndOpen:
        MaskStartMenu();
        PostMessageW(g_wnd, g_msg, 0, 0);
        return 1;
      case WinVAction::Swallow:
        return 1;
      case WinVAction::Pass:
        break;
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

}  // namespace

WinVAction WinVDecide(DWORD vk, bool keyDown, bool keyUp, ULONG_PTR extraInfo, bool winHeld,
                      bool otherModifierHeld, bool& swallowing) {
  if (vk != 'V' || extraInfo == kMagic) return WinVAction::Pass;  // not ours to touch
  if (keyDown) {
    if (swallowing) return WinVAction::Swallow;  // auto-repeat of the press we already took
    if (winHeld && !otherModifierHeld) {         // plain Win+V only
      swallowing = true;
      return WinVAction::SwallowAndOpen;
    }
  } else if (keyUp && swallowing) {
    swallowing = false;
    return WinVAction::Swallow;
  }
  return WinVAction::Pass;
}

bool WinVHookInstall(HWND notifyWnd, UINT msg) {
  g_wnd = notifyWnd;
  g_msg = msg;
  if (g_hook) return true;
  g_swallowV = false;
  g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyProc, GetModuleHandleW(nullptr), 0);
  return g_hook != nullptr;
}

void WinVHookRemove() {
  if (g_hook) UnhookWindowsHookEx(g_hook);
  g_hook = nullptr;
  g_swallowV = false;
}

bool WinVHookActive() { return g_hook != nullptr; }

// ---------------------------------------------------------------- Windows' clipboard history

static const wchar_t* kValueName = L"EnableClipboardHistory";

int ReadWindowsHistory(const wchar_t* subkey) {
  DWORD v = 0, sz = sizeof(v), type = 0;
  LSTATUS r = RegGetValueW(HKEY_CURRENT_USER, subkey, kValueName, RRF_RT_REG_DWORD, &type, &v, &sz);
  if (r != ERROR_SUCCESS) return -1;
  return v ? 1 : 0;
}

bool WriteWindowsHistory(int value, const wchar_t* subkey) {
  HKEY k;
  if (value < 0) {  // restore "absent"
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return true;
    LSTATUS r = RegDeleteValueW(k, kValueName);
    RegCloseKey(k);
    return r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND;
  }
  if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k,
                      nullptr) != ERROR_SUCCESS)
    return false;
  DWORD v = value ? 1 : 0;
  LSTATUS r = RegSetValueExW(k, kValueName, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
  RegCloseKey(k);
  return r == ERROR_SUCCESS;
}

wstring BuildBackupReg(int prev, const wchar_t* subkey) {
  wstring s = L"Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CURRENT_USER\\";
  s += subkey;
  s += L"]\r\n\"";
  s += kValueName;
  s += L"\"=";
  if (prev < 0) s += L"-";  // "-" deletes the value, i.e. back to "absent"
  else s += prev ? L"dword:00000001" : L"dword:00000000";
  s += L"\r\n";
  return s;
}

static bool WriteUtf16File(const wstring& path, const wstring& text) {
  std::vector<u8> bytes = {0xFF, 0xFE};  // UTF-16LE byte order mark, what regedit writes
  bytes.insert(bytes.end(), (const u8*)text.data(), (const u8*)(text.data() + text.size()));
  return WriteAllBytesAtomic(path, bytes.data(), bytes.size());
}

bool DisableWindowsHistory(const wstring& backupPath, int& prevOut, const wchar_t* subkey) {
  prevOut = ReadWindowsHistory(subkey);
  // the backup comes first: if it cannot be saved, nothing is changed
  if (!WriteUtf16File(backupPath, BuildBackupReg(prevOut, subkey))) return false;
  return WriteWindowsHistory(0, subkey);
}

bool RestoreWindowsHistory(int prev, const wstring& backupPath, const wchar_t* subkey) {
  bool ok = WriteWindowsHistory(prev, subkey);
  if (ok) DeleteFileQuiet(backupPath);
  return ok;
}

}  // namespace cv
