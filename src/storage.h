#pragma once
#include "history.h"

namespace cv {

class Storage {
 public:

  bool Load(History& hist);

  bool Save(History& hist);

  static bool HasQuarantine();
  static void DropBackup();

  static std::string Serialize(History& hist, bool skipExpiring = false);

  enum class Parse { Ok, Corrupt, UnknownSchema, NotHistory };
  static Parse ParseItems(const u8* data, size_t len, std::vector<Item>& out);
};

}
