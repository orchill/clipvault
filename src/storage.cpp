#include "storage.h"

#include <shellapi.h>

namespace cv {

static wstring ItemsPath() { return DataDir() + L"\\items.json"; }

// items.json plus everything derived from it (.tmp, .corrupt.*, .unknown.*).
// Each of these holds a copy of the clipboard history.
static void ForEachHistoryFile(bool remove, bool* found) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((DataDir() + L"\\items.json*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    wstring name = fd.cFileName;
    if (name != L"items.json" && name.rfind(L"items.json.", 0) != 0) continue;
    if (found && name != L"items.json" && name != L"items.json.tmp") *found = true;
    if (remove) DeleteFileQuiet(DataDir() + L"\\" + name);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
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
  it.forgetAt = (u64)j.asInt(L"forgetAt", 0);
  it.srcApp = j.asStr(L"src", L"");
  it.textLower = ToLowerW(it.text);
  return it.id != 0 && it.hash != 0;
}

Storage::Parse Storage::ParseItems(const u8* data, size_t len, std::vector<Item>& out) {
  const char* jdata = (const char*)data;
  size_t jlen = len;
  // tolerate a UTF-8 BOM (e.g. files edited in Notepad)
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
    // RAM-only session: no history file from an earlier session may linger,
    // including quarantined copies
    ForEachHistoryFile(true, nullptr);
    return true;
  }

  std::vector<u8> raw;
  // Only a file that is genuinely absent means "fresh start". An unreadable or
  // empty file is not trustworthy: report it so the caller does not sweep the
  // blobs it may still reference.
  if (!ReadAllBytes(ItemsPath(), raw)) return !FileExistsW(ItemsPath());
  if (raw.empty()) return false;

  std::vector<Item> loaded;
  switch (ParseItems(raw.data(), raw.size(), loaded)) {
    case Parse::Ok:
      break;
    case Parse::Corrupt: {
      // quarantine corrupt file, start fresh (spec: handle corruption gracefully)
      wstring dead = ItemsPath() + L".corrupt." + std::to_wstring(GetTickCount64());
      MoveFileExW(ItemsPath().c_str(), dead.c_str(), MOVEFILE_REPLACE_EXISTING);
      return false;
    }
    case Parse::UnknownSchema: {
      // unknown schema: quarantine like corruption rather than mis-parsing
      wstring deadv = ItemsPath() + L".unknown." + std::to_wstring(GetTickCount64());
      MoveFileExW(ItemsPath().c_str(), deadv.c_str(), MOVEFILE_REPLACE_EXISTING);
      return false;
    }
    case Parse::NotHistory:
      return false;
  }
  // tolerate blobs that disappeared on disk
  for (auto& it : loaded) {
    if (!it.blobFile.empty() && !FileExistsW(BlobDir() + L"\\" + Utf8ToUtf16(it.blobFile))) it.blobFile.clear();
    if (!it.imgFile.empty() && !FileExistsW(BlobDir() + L"\\" + Utf8ToUtf16(it.imgFile))) {
      it.imgFile.clear();
      it.imgW = it.imgH = 0;
    }
  }
  hist.AdoptLoaded(std::move(loaded));
  return true;
}

bool Storage::Save(History& hist) {
  Settings& s = Settings::I();
  if (!s.persist) {
    // nothing may be kept between restarts: remove every history file
    ForEachHistoryFile(true, nullptr);
    return !FileExistsW(ItemsPath());
  }

  string out = Serialize(hist);
  return WriteAllBytesAtomic(ItemsPath(), out.data(), out.size());
}

}  // namespace cv
