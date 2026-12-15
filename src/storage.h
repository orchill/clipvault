// storage.h — load/save history metadata (items.json) with atomic, debounced writes.
#pragma once
#include "history.h"

namespace cv {

class Storage {
 public:
  // Loads items.json (if persist enabled). Corrupt files are quarantined and
  // history starts empty. Missing blobs are tolerated. Returns false only when
  // a file was quarantined (its blobs should then be left alone).
  bool Load(History& hist);
  // Serializes and atomically writes items.json. With persistence disabled it
  // deletes any items.json left from an earlier session instead.
  bool Save(History& hist);
  // True while a quarantined items.json.corrupt.* / .unknown.* exists: its
  // blobs must not be swept, the user may still recover from it.
  static bool HasQuarantine();
};

}  // namespace cv
