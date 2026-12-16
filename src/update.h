// update.h — "Check for updates": looks at the latest GitHub release, and on request
// downloads the installer, checks it against the release's SHA256SUMS.txt and runs it.
//
// This is the only networking in ClipVault. It happens only when the user asks
// (tray menu or Settings), never in the background, and sends nothing but a
// plain HTTPS request to github.com.
#pragma once
#include "util.h"

namespace cv {

// Starts the check on a worker thread; the answer comes back on the UI thread as
// WM_APP_UPDATE_CHECKED / WM_APP_UPDATE_READY posted to `notify`. Ignored while one is running.
bool UpdateCheckStart(HWND notify, UINT checkedMsg);  // false when a check or download is already running

struct UpdateCheckResult {
  enum Kind { Error, UpToDate, Available } kind = Error;
  wstring latest;  // "1.6.6"
  wstring error;
};
void UpdateDownloadStart(HWND notify, UINT readyMsg, const wstring& version);

struct UpdateDownloadResult {
  bool ok = false;
  wstring installerPath;  // verified setup exe
  wstring error;
};

// ---- pure helpers (unit-tested) ----
// "v1.6.10" -> {1,6,10}; false unless it is exactly v<n>.<n>.<n>
bool ParseVersionTag(const wstring& tag, int out[3]);
// true when `latest` ("1.6.6" or "v1.6.6") is newer than `current` ("1.6.5")
bool IsNewerVersion(const wstring& latest, const wstring& current);
// Finds the hash for `fileName` in SHA256SUMS.txt text ("<64 hex>  <name>" per line, LF or CRLF).
bool FindChecksum(const std::string& sums, const std::string& fileName, std::string& hexOut);
// Lower-case hex SHA-256 of a buffer (empty on failure).
std::string Sha256Hex(const void* data, size_t len);
// true when this exe came from the installer (an uninstaller sits next to it), so it can be
// updated in place by running the new setup; false for the portable zip.
bool RunningFromInstaller();

// Deletes the installer left in the temp folder by an earlier update (called at startup).
void UpdateCleanup();

}  // namespace cv
