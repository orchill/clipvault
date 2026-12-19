#include "storage.h"

#include <shellapi.h>

namespace cv {

static wstring ItemsPath() { return DataDir() + L"\\items.json"; }
static wstring BackupPath() { return ItemsPath() + L".bak"; }

static void ForEachHistoryFile(bool remove, bool* found) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((DataDir() + L"\\items.json*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    wstring name = fd.cFileName;
    if (name != L"items.json" && name.rfind(L"items.json.", 0) != 0) continue;
    if (found && name != L"items.json" && name != L"items.json.tmp" && name != L"items.json.bak") *found = true;
    if (remove) DeleteFileQuiet(DataDir() + L"\\" + name);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
}

static bool g_skipBackupOnce = false;

void Storage::DropBackup() {
  DeleteFileQuiet(BackupPath());
  g_skipBackupOnce = true;
}

static void AdoptChecked(History& hist, std::vector<Item>&& loaded) {
  for (auto& it : loaded) {
    if (!it.blobFile.empty() && !FileExistsW(BlobDir() + L"\\" + Utf8ToUtf16(it.blobFile))) it.blobFile.clear();
    if (!it.imgFile.empty() && !FileExistsW(BlobDir() + L"\\" + Utf8ToUtf16(it.imgFile))) {
      it.imgFile.clear();
      it.imgW = it.imgH = 0;
    }
  }
  hist.AdoptLoaded(std::move(loaded));
}

static bool LoadBackup(History& hist) {
  std::vector<u8> raw;
  std::vector<Item> loaded;
  if (!ReadAllBytes(BackupPath(), raw) || raw.empty()) return false;
  if (Storage::ParseItems(raw.data(), raw.size(), loaded) != Storage::Parse::Ok) return false;
  AdoptChecked(hist, std::move(loaded));
  return true;
}

static void RefreshBackup() {
  WIN32_FILE_ATTRIBUTE_DATA now{}, old{};
  if (!GetFileAttributesExW(ItemsPath().c_str(), GetFileExInfoStandard, &now)) return;
  if (now.nFileSizeLow < 16) return;
  if (GetFileAttributesExW(BackupPath().c_str(), GetFileExInfoStandard, &old)) {
    ULARGE_INTEGER a, b;
    a.LowPart = now.ftLastWriteTime.dwLowDateTime;
    a.HighPart = now.ftLastWriteTime.dwHighDateTime;
    b.LowPart = old.ftLastWriteTime.dwLowDateTime;
    b.HighPart = old.ftLastWriteTime.dwHighDateTime;
    if (a.QuadPart < b.QuadPart + 10ULL * 60 * 10000000ULL) return;
  }
  CopyFileW(ItemsPath().c_str(), BackupPath().c_str(), FALSE);
}

bool Storage::HasQuarantine() {
  bool found = false;
  ForEachHistoryFile(false, &found);
  return found;
}

static Json SerializeItem(const Item& it) {
  Json j = Json::Obj();
  j.set(L"id", Json::I(it.id));
  j.set(L"hash", Json::S(Utf8ToUtf16(HashToHex(it.hash))));
  j.set(L"type", Json::I((i64)it.type));
  j.set(L"text", Json::S(it.text));
  j.set(L"blobFile", Json::S(Utf8ToUtf16(it.blobFile)));
  j.set(L"imgFile", Json::S(Utf8ToUtf16(it.imgFile)));
  j.set(L"imgJpeg", Json::B(it.imgJpeg));
  j.set(L"w", Json::I(it.imgW));
  j.set(L"h", Json::I(it.imgH));
  j.set(L"ts", Json::I((i64)it.ts));
  j.set(L"size", Json::I((i64)it.size));
  j.set(L"pinned", Json::B(it.pinned));
  if (it.snippet) j.set(L"snippet", Json::B(true));
  if (it.forgetAt) j.set(L"forgetAt", Json::I((i64)it.forgetAt));
  j.set(L"src", Json::S(it.srcApp));
  return j;
}

static bool ParseItem(const Json& j, Item& it) {
  it.id = j.asInt(L"id", 0);
  wstring hex = j.asStr(L"hash", L"");
  if (hex.size() == 16) it.hash = _strtoui64(Utf16ToUtf8(hex).c_str(), nullptr, 16);
  it.type = (ItemType)j.asInt(L"type", 0);
  it.text = j.asStr(L"text", L"");
  it.blobFile = Utf16ToUtf8(j.asStr(L"blobFile", L""));
  it.imgFile = Utf16ToUtf8(j.asStr(L"imgFile", L""));
  it.imgJpeg = j.asBool(L"imgJpeg", false);
  it.imgW = (int)j.asInt(L"w", 0);
  it.imgH = (int)j.asInt(L"h", 0);
  it.ts = (u64)j.asInt(L"ts", 0);
  it.size = (u64)j.asInt(L"size", 0);
  it.pinned = j.asBool(L"pinned", false);
  it.snippet = j.asBool(L"snippet", false);
  if (it.snippet) it.pinned = true;
  it.forgetAt = (u64)j.asInt(L"forgetAt", 0);
  it.srcApp = j.asStr(L"src", L"");
  it.textLower = ToLowerW(it.text);
  return it.id != 0 && it.hash != 0;
}

Storage::Parse Storage::ParseItems(const u8* data, size_t len, std::vector<Item>& out) {
  const char* jdata = (const char*)data;
  size_t jlen = len;

  if (jlen >= 3 && (u8)jdata[0] == 0xEF && (u8)jdata[1] == 0xBB && (u8)jdata[2] == 0xBF) {
    jdata += 3;
    jlen -= 3;
  }
  Json root;
  if (!Json::parse(jdata, jlen, root)) return Parse::Corrupt;
  if (root.get(L"version") && root.get(L"version")->asInt(0) != 1) return Parse::UnknownSchema;
  const Json* arr = root.get(L"items");
  if (!arr || arr->t != Json::ARR) return Parse::NotHistory;
  for (auto& v : arr->a) {
    Item it;
    if (ParseItem(v, it)) out.push_back(std::move(it));
  }
  return Parse::Ok;
}

std::string Storage::Serialize(History& hist, bool skipExpiring) {
  Json root = Json::Obj();
  root.set(L"version", Json::I(1));
  Json arr = Json::Arr();
  for (auto& it : hist.Items())
    if (!(skipExpiring && it.forgetAt)) arr.a.push_back(SerializeItem(it));
  root.set(L"items", std::move(arr));
  return root.dump();
}

bool Storage::Load(History& hist) {
  Settings& s = Settings::I();
  if (!s.persist) {

    ForEachHistoryFile(true, nullptr);
    return true;
  }

  std::vector<u8> raw;

  if (!ReadAllBytes(ItemsPath(), raw)) {
    if (FileExistsW(ItemsPath())) return false;
    return !FileExistsW(BackupPath()) || LoadBackup(hist);
  }
  if (raw.empty()) return LoadBackup(hist);

  std::vector<Item> loaded;
  switch (ParseItems(raw.data(), raw.size(), loaded)) {
    case Parse::Ok:
      break;
    case Parse::Corrupt: {

      wstring dead = ItemsPath() + L".corrupt." + std::to_wstring(GetTickCount64());
      MoveFileExW(ItemsPath().c_str(), dead.c_str(), MOVEFILE_REPLACE_EXISTING);
      return LoadBackup(hist);
    }
    case Parse::UnknownSchema: {

      wstring deadv = ItemsPath() + L".unknown." + std::to_wstring(GetTickCount64());
      MoveFileExW(ItemsPath().c_str(), deadv.c_str(), MOVEFILE_REPLACE_EXISTING);
      return false;
    }
    case Parse::NotHistory:
      return false;
  }

  AdoptChecked(hist, std::move(loaded));
  return true;
}

bool Storage::Save(History& hist) {
  Settings& s = Settings::I();
  if (!s.persist) {

    ForEachHistoryFile(true, nullptr);
    return !FileExistsW(ItemsPath());
  }

  if (s.forgetSecrets) DropBackup();
  else if (!g_skipBackupOnce) RefreshBackup();
  string out = Serialize(hist);
  bool ok = WriteAllBytesAtomic(ItemsPath(), out.data(), out.size());
  if (ok && !s.forgetSecrets) g_skipBackupOnce = false;
  return ok;
}

}
