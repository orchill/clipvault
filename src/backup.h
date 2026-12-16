// backup.h — "Export history" / "Import history": one file with the history and the
// files it points to (images, rich text), so it can be moved to another PC or kept as a backup.
#pragma once
#include "history.h"

namespace cv {

// Writes everything in `hist` (except items about to be forgotten) to `path`.
// The file is not encrypted: it contains the same text as the history itself.
bool ExportHistory(History& hist, const wstring& path, wstring& error);

// Adds the items from a backup file that are not already in `hist`. Existing items are
// never changed. `added` = how many came in. Unrecognised or damaged files are rejected.
bool ImportHistory(History& hist, const wstring& path, int& added, wstring& error);

// Names a backup entry may have: items.json or a blob like 0123456789abcdef.png (pure, tested).
bool IsValidBackupEntryName(const std::string& name);

}  // namespace cv
