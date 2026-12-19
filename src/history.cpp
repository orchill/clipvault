#include "history.h"
#include "search.h"

#include <objidl.h>
#include <algorithm>
#include <gdiplus.h>

namespace cv {

const wchar_t* ItemTypeName(ItemType t) {
  switch (t) {
    case ItemType::Text: return L"Text";
    case ItemType::Rtf: return L"Rich text";
    case ItemType::Html: return L"HTML";
    case ItemType::Image: return L"Image";
    case ItemType::Files: return L"Files";
  }
  return L"";
}

u64 Item::DisplaySize() const {
  if (size) return size;
  return text.size() * 2;
}

void ThumbDeleter::operator()(void* p) const { delete (Gdiplus::Bitmap*)p; }

void History::FreeThumbs() {
  for (auto& it : items_) it.thumb.reset();
}

Item* History::Find(i64 id) {
  for (auto& it : items_)
    if (it.id == id) return &it;
  return nullptr;
}

Item* History::FindHash(u64 h) {
  for (auto& it : items_)
    if (it.hash == h) return &it;
  return nullptr;
}

int History::Add(Item&& it) {
  Settings& s = Settings::I();
  Item* ex = FindHash(it.hash);
  if (ex && s.dupMode != (int)DupMode::Allow) {

    if (it.forgetAt && !ex->pinned) ex->forgetAt = it.forgetAt;
    if (s.dupMode == (int)DupMode::KeepPos) {

    } else {
      ex->ts = it.ts;
      ex->size = it.size ? it.size : ex->size;
    }
    if (s.dupMode == (int)DupMode::MoveTop && !ex->pinned) {

      size_t idx = (size_t)(ex - items_.data());
      if (idx != pinnedCount_) {
        Item moved = std::move(*ex);
        items_.erase(items_.begin() + idx);
        items_.insert(items_.begin() + pinnedCount_, std::move(moved));
      }
    }
    return 0;
  }

  items_.insert(items_.begin() + pinnedCount_, std::move(it));

  while (UnpinnedCount() > (size_t)s.maxItems && UnpinnedCount() > 1) {
    size_t victim = items_.size() - 1;
    string blobFile = items_[victim].blobFile;
    string imgFile = items_[victim].imgFile;
    items_.pop_back();
    DeleteBlobsIfUnreferenced(blobFile, imgFile);
  }
  return 1;
}

void History::UnlinkAt(size_t idx) {
  string blobFile = items_[idx].blobFile;
  string imgFile = items_[idx].imgFile;
  if (idx < pinnedCount_) pinnedCount_--;
  items_.erase(items_.begin() + idx);
  DeleteBlobsIfUnreferenced(blobFile, imgFile);
}

bool History::Remove(i64 id) {
  for (size_t k = 0; k < items_.size(); k++) {
    if (items_[k].id == id) {
      UnlinkAt(k);
      return true;
    }
  }
  return false;
}

bool History::SetPinned(i64 id, bool pin) {
  for (size_t k = 0; k < items_.size(); k++) {
    if (items_[k].id == id && items_[k].pinned != pin) {
      items_[k].pinned = pin;
      Item moved = std::move(items_[k]);
      items_.erase(items_.begin() + k);
      if (pin) {

        items_.insert(items_.begin(), std::move(moved));
        pinnedCount_++;
      } else {
        pinnedCount_--;
        items_.insert(items_.begin() + pinnedCount_, std::move(moved));
      }
      return true;
    }
  }
  return false;
}

void History::ClearUnpinned() {

  std::vector<string> names;
  for (size_t k = items_.size(); k-- > pinnedCount_;) {
    names.push_back(items_[k].blobFile);
    names.push_back(items_[k].imgFile);
  }
  items_.resize(pinnedCount_);
  GcUnreferenced(names);
}

void History::ClearAll() {
  std::vector<string> names;
  for (auto& it : items_) {
    names.push_back(it.blobFile);
    names.push_back(it.imgFile);
  }
  items_.clear();
  pinnedCount_ = 0;
  GcUnreferenced(names);
}

void History::AutoClean(int days) {
  if (days <= 0) return;
  u64 cutoff = NowMs() - (u64)days * 24ULL * 3600ULL * 1000ULL;
  for (size_t k = items_.size(); k-- > pinnedCount_;) {
    if (items_[k].ts < cutoff) UnlinkAt(k);
  }
}

void History::EnforceImageBudget(u64 maxBytes) {
  u64 total = 0;
  for (auto& it : items_)
    if (it.imgFile.empty() == false) total += it.size;
  if (total <= maxBytes) return;
  for (size_t k = items_.size(); k-- > pinnedCount_ && total > maxBytes;) {
    if (!items_[k].imgFile.empty()) {
      total -= items_[k].size;
      UnlinkAt(k);
    }
  }
}

void History::DeleteBlobsIfUnreferenced(const string& blobFile, const string& imgFile) {

  GcUnreferenced({blobFile, imgFile});
}

void History::GcUnreferenced(const std::vector<string>& names) {

  std::vector<string> uniq = names;
  std::sort(uniq.begin(), uniq.end());
  uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
  for (auto& f : uniq) {
    if (f.empty()) continue;
    bool referenced = false;
    for (auto& it : items_)
      if (it.blobFile == f || it.imgFile == f) { referenced = true; break; }
    if (!referenced) DeleteFileQuiet(BlobDir() + L"\\" + Utf8ToUtf16(f));
  }
}

void History::SweepOrphanBlobs() {
  wstring dir = BlobDir();
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  std::vector<wstring> doomed;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
    string name = Utf16ToUtf8(fd.cFileName);
    bool referenced = false;
    for (auto& it : items_)
      if (it.blobFile == name || it.imgFile == name) { referenced = true; break; }
    if (!referenced) doomed.push_back(dir + L"\\" + fd.cFileName);
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  for (auto& f : doomed) DeleteFileQuiet(f);
}

void History::BuildView(const wstring& searchLower, int filter, std::vector<Item*>& out) {
  out.clear();
  std::vector<wstring> tokens = SplitSearchTokens(searchLower);

  for (int pass = 0; pass < 2; pass++) {
    bool fuzzy = pass == 1;
    if (fuzzy && (tokens.empty() || !out.empty())) break;
    for (auto& it : items_) {
      if (filter == 1 && (it.type != ItemType::Text && it.type != ItemType::Rtf &&
                          it.type != ItemType::Html && it.type != ItemType::Files))
        continue;
      if (filter == 2 && it.type != ItemType::Image) continue;
      if (filter == 3 && !it.pinned) continue;
      if (!tokens.empty() && !SearchMatches(it.textLower, ToLowerW(it.srcApp), tokens, fuzzy)) continue;
      out.push_back(&it);
    }
    if (tokens.empty()) break;
  }
}

void History::AdoptLoaded(std::vector<Item>&& loaded) {
  items_ = std::move(loaded);
  pinnedCount_ = 0;
  while (pinnedCount_ < items_.size() && items_[pinnedCount_].pinned) pinnedCount_++;

  std::stable_sort(items_.begin(), items_.begin() + pinnedCount_,
                   [](const Item& a, const Item& b) { return a.ts > b.ts; });
  std::stable_sort(items_.begin() + pinnedCount_, items_.end(),
                   [](const Item& a, const Item& b) { return a.ts > b.ts; });
}

}
