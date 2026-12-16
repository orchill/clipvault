// main.cpp — entry point: single instance, GDI+ startup, message loop.
#include "app.h"
#include "settings.h"
#include "tutorial.h"
#include "version.h"

#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

using namespace cv;

static bool AnotherInstanceRunning() {
  HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\ClipVault.SingleInstance");
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(mutex);
    return true;
  }
  // ownership held for process lifetime (leaked on exit by design — OS cleans up)
  return false;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int nCmdShow) {
  if (AnotherInstanceRunning()) {
    // bring up the history popup of the running instance
    HWND other = FindWindowW(L"ClipVaultPopup", nullptr);
    if (other) PostMessageW(other, WM_APP_SHOWPOPUP, 0, 0);
    return 0;
  }

  ULONG_PTR gdiToken = 0;
  Gdiplus::GdiplusStartupInput gsi;
  if (GdiplusStartup(&gdiToken, &gsi, nullptr) != Gdiplus::Ok) return 1;

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);

  Settings::I().Load();

  if (!A().Init(hInst)) {
    Gdiplus::GdiplusShutdown(gdiToken);
    return 1;
  }

  bool firstRun = Settings::I().firstRun;
  if (firstRun) {
    Settings::I().firstRun = false;  // the tutorial is shown once; Settings -> How it works replays it
    Settings::I().Save();
  }

  // "/background" is what the Run key passes at login: never pop up then,
  // whatever "Start minimized" says (that setting is for manual launches)
  bool bgArg = cmdLine && wcsstr(ToLowerW(cmdLine).c_str(), L"/background") != nullptr;
  bool background = bgArg || nCmdShow == SW_HIDE || Settings::I().startInBackground;
  if (!background) A().ShowPopup();

  // new installs get the walkthrough; upgraders get a short note about what changed, once
  if (firstRun) ShowTutorial();
  else if (Settings::I().lastSeenVersion != CV_VERSION) ShowWhatsNew();
  if (Settings::I().lastSeenVersion != CV_VERSION) {
    Settings::I().lastSeenVersion = CV_VERSION;
    Settings::I().Save();
  }

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }

  A().Shutdown();
  Gdiplus::GdiplusShutdown(gdiToken);
  return 0;
}
