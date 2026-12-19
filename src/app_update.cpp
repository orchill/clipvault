#include "app.h"
#include "settings_window.h"
#include "update.h"
#include "version.h"

#include <shellapi.h>

namespace cv {

void App::CheckForUpdates(HWND parent) {
  updateParent = parent;
  updateSilent = false;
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
    UpdateTray();
    SettingsWindowRefresh();
  }
  if (silent) return;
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

}  // namespace cv
