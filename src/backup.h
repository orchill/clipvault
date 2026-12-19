#pragma once
#include "history.h"

namespace cv {

bool ExportHistory(History& hist, const wstring& path, wstring& error);

bool ImportHistory(History& hist, const wstring& path, int& added, wstring& error);

bool IsValidBackupEntryName(const std::string& name);

}
