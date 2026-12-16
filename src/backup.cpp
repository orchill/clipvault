#include "backup.h"
#include "storage.h"

#include <algorithm>

namespace cv {

namespace {

constexpr char kMagic[8] = {'C', 'V', 'B', 'A', 'C', 'K', 'U', '1'};
constexpr u64 kMaxItemsJson = 64ull << 20;
constexpr u64 kMaxBlob = 1ull << 30;

struct File {
  HANDLE h = INVALID_HANDLE_VALUE;
  ~File() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
  bool Write(const void* p, size_t n) {
    DWORD put = 0;
    const u8* b = (const u8*)p;
    while (n) {
      DWORD chunk = n > (1u << 24) ? (1u << 24) : (DWORD)n;
      if (!WriteFile(h, b, chunk, &put, nullptr) || put != chunk) return false;
      b += chunk;
      n -= chunk;
    }
    return true;
  }
  bool Read(void* p, size_t n) {
    DWORD got = 0;
    u8* b = (u8*)p;
    while (n) {
      DWORD chunk = n > (1u << 24) ? (1u << 24) : (DWORD)n;
      if (!ReadFile(h, b, chunk, &got, nullptr) || got != chunk) return false;
      b += chunk;
      n -= chunk;
    }
    return true;
  }
};

bool WriteEntry(File& f, const std::string& name, const void* data, u64 size) {
  u32 nl = (u32)name.size();
  return f.Write(&nl, 4) && f.Write(name.data(), name.size()) && f.Write(&size, 8) && f.Write(data, (size_t)size);
}

// Width and height of a PNG or JPEG read from its header, without decoding any pixels.
bool ImageSize(const std::vector<u8>& d, bool png, u64& w, u64& h) {
  auto be32 = [&](size_t i) { return ((u64)d[i] << 24) | ((u64)d[i + 1] << 16) | ((u64)d[i + 2] << 8) | d[i + 3]; };
  if (png) {
    static const u8 sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (d.size() < 24 || memcmp(d.data(), sig, 8) != 0 || memcmp(d.data() + 12, "IHDR", 4) != 0) return false;
    w = be32(16);
    h = be32(20);
    return true;
  }
  if (d.size() < 4 || d[0] != 0xFF || d[1] != 0xD8 || d[2] != 0xFF) return false;
  size_t i = 2;
  while (i + 4 <= d.size()) {
    if (d[i] != 0xFF) return false;
    u8 m = d[i + 1];
    if (m == 0xFF) { i++; continue; }  // fill byte
    // markers without a length, and the start of the image data, never come before the frame header
    if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD9) || m == 0xDA) return false;
    size_t len = ((size_t)d[i + 2] << 8) | d[i + 3];
    bool sof = m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC;
    if (sof) {
      if (i + 9 > d.size()) return false;
      h = ((u64)d[i + 5] << 8) | d[i + 6];
      w = ((u64)d[i + 7] << 8) | d[i + 8];
      return true;
    }
    if (len < 2) return false;
    i += 2 + len;
  }
  return false;
}

bool HexChar(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }

}  // namespace

bool IsValidBackupEntryName(const std::string& n) {
  if (n == "items.json") return true;
  size_t dot = n.find('.');
  if (dot != 16 || n.size() > 21) return false;
  for (size_t i = 0; i < 16; i++)
    if (!HexChar(n[i])) return false;
  std::string ext = n.substr(17);
  return ext == "png" || ext == "jpg" || ext == "txt" || ext == "rtf" || ext == "html";
}

bool ExportHistory(History& hist, const wstring& path, wstring& error) {
  File f;
  f.h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f.h == INVALID_HANDLE_VALUE) {
    error = L"Couldn't create the file.";
    return false;
  }
  std::string json = Storage::Serialize(hist, true);
  bool ok = f.Write(kMagic, sizeof(kMagic)) && WriteEntry(f, "items.json", json.data(), json.size());
  std::vector<std::string> done;
  for (auto& it : hist.Items()) {
    if (it.forgetAt) continue;
    for (const std::string* name : {&it.blobFile, &it.imgFile}) {
      if (!ok || name->empty() || !IsValidBackupEntryName(*name) ||
          std::find(done.begin(), done.end(), *name) != done.end())
        continue;
      std::vector<u8> bytes;
      if (!ReadAllBytes(BlobDir() + L"\\" + Utf8ToUtf16(*name), bytes)) continue;  // a missing blob is skipped
      ok = WriteEntry(f, *name, bytes.data(), bytes.size());
      done.push_back(*name);
    }
  }
  if (!ok) {
    error = L"Couldn't write the file (is the disk full?).";
    CloseHandle(f.h);
    f.h = INVALID_HANDLE_VALUE;
    DeleteFileW(path.c_str());
    return false;
  }
  return true;
}

bool ImportHistory(History& hist, const wstring& path, int& added, wstring& error) {
  added = 0;
  File f;
  f.h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  LARGE_INTEGER total{};
  if (f.h == INVALID_HANDLE_VALUE || !GetFileSizeEx(f.h, &total)) {
    error = L"Couldn't open the file.";
    return false;
  }
  char magic[8];
  if (!f.Read(magic, 8) || memcmp(magic, kMagic, 8) != 0) {
    error = L"This isn't a ClipVault backup file.";
    return false;
  }
  u64 left = (u64)total.QuadPart - 8;
  std::vector<u8> itemsJson;
  std::vector<std::string> blobs;  // blobs that were written or already present
  bool haveItems = false;
  while (left >= 4) {
    u32 nl = 0;
    if (!f.Read(&nl, 4)) break;
    left -= 4;
    if (nl == 0 || nl > 64 || left < nl + 8ull) { error = L"The backup file is damaged."; return false; }
    std::string name(nl, '\0');
    u64 size = 0;
    if (!f.Read(&name[0], nl) || !f.Read(&size, 8)) { error = L"The backup file is damaged."; return false; }
    left -= nl + 8ull;
    if (size > left) { error = L"The backup file is damaged."; return false; }
    left -= size;
    bool isJson = name == "items.json";
    if (!IsValidBackupEntryName(name) || size > (isJson ? kMaxItemsJson : kMaxBlob)) {
      error = L"The backup file contains something ClipVault doesn't recognise.";
      return false;
    }
    std::vector<u8> data((size_t)size);
    if (size && !f.Read(data.data(), data.size())) { error = L"The backup file is damaged."; return false; }
    if (isJson) {
      itemsJson = std::move(data);
      haveItems = true;
    } else {
      // a picture blob must start like a PNG or JPEG, whatever its name says
      bool isPng = name.size() > 4 && name.compare(name.size() - 4, 4, ".png") == 0;
      bool isJpg = name.size() > 4 && name.compare(name.size() - 4, 4, ".jpg") == 0;
      if (isPng || isJpg) {
        // must be a real picture header, and no larger than a screen capture is allowed to be
        u64 iw = 0, ih = 0;
        if (!ImageSize(data, isPng, iw, ih) || iw == 0 || ih == 0 || iw * ih > 64000000ull) continue;
      }
      wstring dest = BlobDir() + L"\\" + Utf8ToUtf16(name);
      if (FileExistsW(dest) || WriteAllBytesAtomic(dest, data.data(), data.size())) blobs.push_back(name);
    }
  }
  std::vector<Item> incoming;
  if (!haveItems || Storage::ParseItems(itemsJson.data(), itemsJson.size(), incoming) != Storage::Parse::Ok) {
    error = L"The backup file is damaged.";
    return false;
  }

  // merge: keep everything already here, add what is new, then respect the history size limit
  std::vector<Item> all = std::move(hist.Items());
  i64 nextId = 1;
  for (auto& it : all) nextId = std::max<i64>(nextId, it.id + 1);
  auto known = [&](u64 h) { return std::any_of(all.begin(), all.end(), [&](const Item& x) { return x.hash == h; }); };
  auto have = [&](const std::string& n) { return std::find(blobs.begin(), blobs.end(), n) != blobs.end(); };
  std::vector<i64> newIds;
  // a stored file must be one this app would have written for the item: named after the item's
  // hash, with an extension that fits the field (images: png/jpg; text blobs: txt/rtf/html)
  auto fits = [](const Item& it, const std::string& name, bool image) {
    if (name.size() < 18 || name.compare(0, 16, HashToHex(it.hash)) != 0) return false;
    std::string ext = name.substr(17);
    if (image) return it.type == ItemType::Image && (ext == "png" || ext == "jpg");
    // text blobs: the extension has to fit the item's type
    if (ext == "txt") return it.type == ItemType::Text || it.type == ItemType::Rtf || it.type == ItemType::Html;
    return (ext == "rtf" && it.type == ItemType::Rtf) || (ext == "html" && it.type == ItemType::Html);
  };
  for (auto& it : incoming) {
    if (it.type < ItemType::Text || it.type > ItemType::Files) continue;
    if (known(it.hash)) continue;
    if (!it.blobFile.empty() && (!fits(it, it.blobFile, false) || !have(it.blobFile))) it.blobFile.clear();
    if (!it.imgFile.empty() && (!fits(it, it.imgFile, true) || !have(it.imgFile))) {
      if (it.type == ItemType::Image) continue;  // nothing to show without the picture
      it.imgFile.clear();
    }
    if (it.type != ItemType::Image) it.imgFile.clear();
    // sizes drive the image budget: take them from the real file, never from the backup
    const std::string& stored = it.imgFile.empty() ? it.blobFile : it.imgFile;
    it.size = stored.empty() ? (u64)it.text.size() * sizeof(wchar_t) : FileSizeW(BlobDir() + L"\\" + Utf8ToUtf16(stored));
    it.id = nextId++;
    it.forgetAt = 0;
    newIds.push_back(it.id);
    all.push_back(std::move(it));
    added++;
  }
  // newest unpinned items win when the import would exceed the limit
  std::stable_sort(all.begin(), all.end(), [](const Item& a, const Item& b) {
    if (a.pinned != b.pinned) return a.pinned;
    return a.ts > b.ts;
  });
  int keep = Settings::I().maxItems;
  int unpinned = 0;
  for (size_t i = 0; i < all.size();) {
    if (!all[i].pinned && ++unpinned > keep) {
      if (std::find(newIds.begin(), newIds.end(), all[i].id) != newIds.end() && added > 0) added--;
      all.erase(all.begin() + i);
    } else {
      i++;
    }
  }
  hist.AdoptLoaded(std::move(all));
  return true;
}

}  // namespace cv
