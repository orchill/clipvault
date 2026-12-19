#pragma once
#include "settings.h"
#include "util.h"

#include <memory>

namespace cv {

enum class ItemType { Text = 0, Rtf, Html, Image, Files };

struct ThumbDeleter {
  void operator()(void* p) const;
};
using ThumbPtr = std::unique_ptr<void, ThumbDeleter>;

const wchar_t* ItemTypeName(ItemType t);

struct Item {
  i64 id = 0;
  u64 hash = 0;
  ItemType type = ItemType::Text;

  wstring text;
  wstring textLower;
  string blobFile;
  string imgFile;
  bool imgJpeg = false;
  int imgW = 0, imgH = 0;
  u64 ts = 0;
  u64 size = 0;
  bool pinned = false;
  bool snippet = false;
  u64 forgetAt = 0;
  wstring srcApp;

  ThumbPtr thumb;
  bool thumbPending = false;
  signed char hideRow = -1;

  u64 DisplaySize() const;

  static constexpr size_t kTextRamCap = 65536;
};

class History {
 public:

  int Add(Item&& it);
  bool Remove(i64 id);
  bool SetPinned(i64 id, bool pin);
  void ClearUnpinned();
  void ClearAll(bool includeSnippets = false);
  bool SetSnippet(i64 id, bool on);
  bool EditText(i64 id, const wstring& text);
  static u64 HashText(const wstring& text);
  void AutoClean(int days);
  void EnforceImageBudget(u64 maxBytes);

  void SweepOrphanBlobs();
  void FreeThumbs();

  Item* Find(i64 id);
  Item* FindHash(u64 h);
  size_t PinnedCount() const { return pinnedCount_; }
  size_t UnpinnedCount() const { return items_.size() - pinnedCount_; }
  size_t TotalCount() const { return items_.size(); }

  void BuildView(const wstring& searchLower, int filter, std::vector<Item*>& out);

  std::vector<Item>& Items() { return items_; }
  void AdoptLoaded(std::vector<Item>&& loaded);

 private:
  std::vector<Item> items_;
  size_t pinnedCount_ = 0;

  void GcUnreferenced(const std::vector<string>& names);
  void DeleteBlobsIfUnreferenced(const string& blobFile, const string& imgFile);
  void UnlinkAt(size_t idx);
};

}
