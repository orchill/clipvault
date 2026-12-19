#pragma once
#include "util.h"

namespace cv {

bool UpdateCheckStart(HWND notify, UINT checkedMsg);

struct UpdateCheckResult {
  enum Kind { Error, UpToDate, Available } kind = Error;
  wstring latest;
  wstring error;
};
void UpdateDownloadStart(HWND notify, UINT readyMsg, const wstring& version);

struct UpdateDownloadResult {
  bool ok = false;
  wstring installerPath;
  wstring error;
};

bool ParseVersionTag(const wstring& tag, int out[3]);

bool IsNewerVersion(const wstring& latest, const wstring& current);

bool FindChecksum(const std::string& sums, const std::string& fileName, std::string& hexOut);

std::string Sha256Hex(const void* data, size_t len);

bool RunningFromInstaller();

void UpdateCleanup();

}
