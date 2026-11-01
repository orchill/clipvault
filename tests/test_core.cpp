// test_core.cpp — deterministic regression tests for the audit fixes.
// Linked against the app's object files; exits non-zero on any failure.
#include "../src/history.h"
#include "../src/imaging.h"
#include "../src/restore.h"
#include "../src/settings.h"
#include "../src/storage.h"
#include "../src/theme.h"
#include "../src/util.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

using namespace cv;

static int g_failed = 0;
#define CHECK(cond)                                                       \
  do {                                                                    \
    if (cond) printf("  PASS: %s\n", #cond);                              \
    else { printf("  FAIL: %s (line %d)\n", #cond, __LINE__); g_failed++; } \
  } while (0)

static std::wstring blobPath(const std::string& name) {
  return BlobDir() + L"\\" + Utf8ToUtf16(name);
}
static bool blobExists(const std::string& name) {
  return !name.empty() && FileExistsW(blobPath(name));
}
static Item makeImageItem(const char* hashSeed, u64 bytes) {
  Item it;
  it.id = (i64)NowMs() * 1000 + rand() % 1000;
  it.hash = Fnv64(hashSeed, strlen(hashSeed));
  it.type = ItemType::Image;
  it.imgFile = HashToHex(it.hash) + ".png";
  it.imgW = 640;
  it.imgH = 480;
  it.ts = NowMs();
  it.size = bytes;
  WriteAllBytesAtomic(blobPath(it.imgFile), hashSeed, strlen(hashSeed));
  return it;
}
static Item makeTextItem(const char* hashSeed, const wchar_t* text, bool spill) {
  Item it;
  it.id = (i64)NowMs() * 1000 + rand() % 1000;
  it.hash = Fnv64(hashSeed, strlen(hashSeed));
  it.type = ItemType::Text;
  it.ts = NowMs();
  it.text = text;
  it.textLower = ToLowerW(it.text);
  if (spill) {
    it.blobFile = HashToHex(it.hash) + ".txt";
    WriteAllBytesAtomic(blobPath(it.blobFile), hashSeed, strlen(hashSeed));
  }
  return it;
}

static void testGc() {
  printf("== blob GC ==\n");
  History h;
  Item a = makeImageItem("image-A", 1000);
  std::string blobA = a.imgFile;
  CHECK(h.Add(std::move(a)) == 1);
  CHECK(blobExists(blobA));

  // 1. delete item -> blob disappears
  Item* id = h.FindHash(Fnv64("image-A", 7));
  i64 idA = id->id;
  CHECK(h.Remove(idA));
  CHECK(!blobExists(blobA));

  // 2. duplicate image -> shared blob survives one delete
  Item b1 = makeImageItem("image-B", 2000);
  std::string blobB = b1.imgFile;
  h.Add(std::move(b1));
  Item b2 = makeImageItem("image-B", 2000);  // same content -> same hash/blob
  b2.id = (i64)NowMs() * 1000 + 7;
  h.Add(std::move(b2));                       // dedup -> still ONE item
  CHECK(h.TotalCount() == 1);
  CHECK(blobExists(blobB));
  CHECK(h.Remove(h.FindHash(Fnv64("image-B", 7))->id));
  CHECK(!blobExists(blobB));

  // 3. prune through the limit -> oldest blob disappears
  Settings::I().maxItems = 5;
  std::string oldest;
  for (int k = 0; k < 6; k++) {
    char seed[32];
    snprintf(seed, 32, "prune-%d", k);
    Item it = makeImageItem(seed, 3000 + k);
    if (k == 0) oldest = it.imgFile;
    h.Add(std::move(it));
  }
  CHECK(h.UnpinnedCount() == 5);
  CHECK(!blobExists(oldest));          // pruned by the limit
  CHECK(blobExists(HashToHex(Fnv64("prune-1", 7)) + ".png"));  // newer survive

  // 4. clear unpinned -> blobs disappear
  h.ClearUnpinned();
  CHECK(h.UnpinnedCount() == 0);
  CHECK(!blobExists(HashToHex(Fnv64("prune-5", 7)) + ".png"));

  // 5. pinned image survives clear unpinned
  Settings::I().maxItems = 25;
  Item p = makeImageItem("pinned-img", 4000);
  std::string blobP = p.imgFile;
  h.Add(std::move(p));
  CHECK(h.SetPinned(h.FindHash(Fnv64("pinned-img", 10))->id, true));
  Item q = makeImageItem("unpinned-img", 5000);
  std::string blobQ = q.imgFile;
  h.Add(std::move(q));
  h.ClearUnpinned();
  CHECK(blobExists(blobP));    // pinned: must remain
  CHECK(!blobExists(blobQ));   // unpinned: must go
  CHECK(h.PinnedCount() == 1);

  // 6. clear all -> everything unreferenced goes
  h.ClearAll();
  CHECK(!blobExists(blobP));
  CHECK(h.TotalCount() == 0);

  // 7. large spilled text blobs behave the same
  Item t = makeTextItem("spill-A", L"big", true);
  std::string blobT = t.blobFile;
  h.Add(std::move(t));
  CHECK(blobExists(blobT));
  CHECK(h.Remove(h.FindHash(Fnv64("spill-A", 7))->id));
  CHECK(!blobExists(blobT));
  Settings::I().maxItems = 25;
}

static void testDib() {
  printf("== DIB bounds safety ==\n");
  // well-formed 32bpp bottom-up 4x3
  {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = 4;
    bi.biHeight = 3;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    std::vector<u8> header((u8*)&bi, (u8*)&bi + sizeof(bi));
    std::vector<u8> bits(4 * 4 * 3, 0xAB);
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(DibToBgra(header, bits, true, bgra, w, h));
    CHECK(w == 4 && h == 3 && bgra.size() == 4 * 4 * 3);
  }
  // truncated 32bpp: header claims 4x3, buffer holds only 2 rows
  {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = 4;
    bi.biHeight = 3;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    std::vector<u8> header((u8*)&bi, (u8*)&bi + sizeof(bi));
    std::vector<u8> bits(4 * 4 * 2, 0xAB);  // truncated
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(!DibToBgra(header, bits, true, bgra, w, h));
    CHECK(bgra.empty());
  }
  // truncated 24bpp top-down
  {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = 4;
    bi.biHeight = -3;  // top-down
    bi.biPlanes = 1;
    bi.biBitCount = 24;
    std::vector<u8> header((u8*)&bi, (u8*)&bi + sizeof(bi));
    std::vector<u8> bits(4 * 3 * 1, 0xAB);  // one row instead of three
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(!DibToBgra(header, bits, false, bgra, w, h));
  }
  // nonsense dimensions
  {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = 0;
    bi.biHeight = 5;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    std::vector<u8> header((u8*)&bi, (u8*)&bi + sizeof(bi));
    std::vector<u8> bits(64, 0);
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(!DibToBgra(header, bits, true, bgra, w, h));
  }
  // huge dimensions that would overflow 32-bit math: must be rejected, not crash
  {
    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = 0x40000000;  // ~1 billion
    bi.biHeight = 0x40000000;
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    std::vector<u8> header((u8*)&bi, (u8*)&bi + sizeof(bi));
    std::vector<u8> bits(64, 0);
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(!DibToBgra(header, bits, true, bgra, w, h));
  }
  // 8bpp (exotic path through GDI) with truncated buffer
  {
    struct { BITMAPINFOHEADER bi; RGBQUAD pal[2]; } h8 = {};
    h8.bi.biSize = sizeof(BITMAPINFOHEADER);
    h8.bi.biWidth = 8;
    h8.bi.biHeight = 8;
    h8.bi.biPlanes = 1;
    h8.bi.biBitCount = 8;
    h8.bi.biClrUsed = 2;
    std::vector<u8> header((u8*)&h8, (u8*)&h8 + sizeof(h8));
    std::vector<u8> bits(8, 0);  // truncated (needs stride*8 = 64)
    std::vector<u8> bgra;
    int w = 0, h = 0;
    CHECK(!DibToBgra(header, bits, false, bgra, w, h));
  }
}

static void testHistoryEdges() {
  printf("== history edge cases ==\n");
  History h;
  Settings::I().maxItems = 3;
  Settings::I().dupMode = (int)DupMode::MoveTop;

  // all pinned + new item: nothing removed, new item still added
  for (int k = 0; k < 3; k++) {
    char seed[16];
    snprintf(seed, 16, "pin-%d", k);
    Item it = makeImageItem(seed, 1);
    h.Add(std::move(it));
    h.SetPinned(h.FindHash(Fnv64(seed, strlen(seed)))->id, true);
  }
  Item extra = makeImageItem("extra", 9);
  std::string blobExtra = extra.imgFile;
  CHECK(h.Add(std::move(extra)) == 1);
  CHECK(h.PinnedCount() == 3 && h.UnpinnedCount() == 1);
  CHECK(blobExists(blobExtra));

  // duplicate of a pinned item: stays pinned, moves nothing, no new entry
  Item dup = makeImageItem("pin-1", 1);
  CHECK(h.Add(std::move(dup)) == 0);
  CHECK(h.PinnedCount() == 3 && h.UnpinnedCount() == 1);

  // unpin -> dedup MoveTop: unpinned duplicate goes to newest unpinned slot
  Item* pinnedDup = h.FindHash(Fnv64("pin-1", 5));
  h.SetPinned(pinnedDup->id, false);
  Item dup2 = makeImageItem("pin-1", 1);
  CHECK(h.Add(std::move(dup2)) == 0);
  Item* moved = h.FindHash(Fnv64("pin-1", 5));
  CHECK(moved && !moved->pinned);
  CHECK(h.UnpinnedCount() == 2);
  // front of the unpinned section = right after the pinned prefix
  CHECK(h.Items()[h.PinnedCount()].id == moved->id);
  Settings::I().maxItems = 25;
}

static void testStorage() {
  printf("== storage load/save + quarantine ==\n");
  Storage st;
  // valid v1 file: save -> load round trip (text, image, pinned flag)
  {
    History h;
    Item t = makeTextItem("rt-A", L"round trip text", false);
    h.Add(std::move(t));
    Item img = makeImageItem("rt-img", 1234);
    h.Add(std::move(img));
    h.SetPinned(h.FindHash(Fnv64("rt-img", 6))->id, true);
    CHECK(st.Save(h));

    History h2;
    st.Load(h2);
    CHECK(h2.TotalCount() == 2);
    CHECK(h2.PinnedCount() == 1);
    Item* a = h2.FindHash(Fnv64("rt-A", 4));
    Item* b = h2.FindHash(Fnv64("rt-img", 6));
    CHECK(a && a->text == L"round trip text");
    CHECK(b && b->pinned && b->imgFile == HashToHex(Fnv64("rt-img", 6)) + ".png");
  }
  // unknown schema version -> quarantined as .unknown.<tick>, history stays empty
  {
    const char* v99 = "{\"version\":99,\"items\":[]}";
    WriteAllBytesAtomic(DataDir() + L"\\items.json", v99, strlen(v99));
    History h;
    st.Load(h);
    CHECK(h.TotalCount() == 0);
    bool quarantined = false;
    for (auto& e : std::filesystem::directory_iterator(DataDir()))
      if (e.path().filename().wstring().rfind(L"items.json.unknown.", 0) == 0) quarantined = true;
    CHECK(quarantined);
  }
  // corrupt json -> quarantined as .corrupt.<tick>
  {
    const char* bad = "{\"version\":1,\"items\":[";
    WriteAllBytesAtomic(DataDir() + L"\\items.json", bad, strlen(bad));
    History h;
    st.Load(h);
    CHECK(h.TotalCount() == 0);
    bool quarantined = false;
    for (auto& e : std::filesystem::directory_iterator(DataDir()))
      if (e.path().filename().wstring().rfind(L"items.json.corrupt.", 0) == 0) quarantined = true;
    CHECK(quarantined);
  }
  // missing items.json -> empty history, no error
  {
    DeleteFileQuiet(DataDir() + L"\\items.json");
    History h;
    st.Load(h);
    CHECK(h.TotalCount() == 0);
  }
}

static void testExclusion() {
  printf("== exclusion matching ==\n");
  Settings& s = Settings::I();
  s.excludedApps = {L"code.exe", L"keepass.*", L"keep*"};
  CHECK(s.IsExcluded(L"code.exe"));
  CHECK(!s.IsExcluded(L"vscode.exe"));   // exact file-name identity, not substring
  CHECK(s.IsExcluded(L"keepass.exe"));   // "keepass.*" glob (extension-agnostic)
  CHECK(s.IsExcluded(L"keepsake.exe"));  // bare "keep*" prefix wildcard
  CHECK(!s.IsExcluded(L"code.dll"));
  CHECK(!s.IsExcluded(L""));
}

static void testJsonParser() {
  printf("== json parser ==\n");
  Json j;
  const char* doc =
      "{\"a\":1,\"b\":\"h\\u00e9llo\",\"c\":[true,false,null,2.5],\"d\":{\"e\":\"x\"}}";
  CHECK(Json::parse(doc, strlen(doc), j));
  CHECK(j.asInt(L"a", 0) == 1);
  CHECK(j.asStr(L"b", L"") == L"h\xe9llo");
  const Json* c = j.get(L"c");
  CHECK(c && c->t == Json::ARR && c->a.size() == 4);
  CHECK(c->a[0].t == Json::BOOLV && c->a[0].b);
  CHECK(c->a[2].t == Json::NUL);
  CHECK(c->a[3].t == Json::DBL);
  const Json* d = j.get(L"d");
  CHECK(d && d->asStr(L"e", L"") == L"x");
  // trailing garbage must be rejected
  Json j2;
  CHECK(!Json::parse("{} x", 4, j2));
  // dump -> parse round trip with astral characters
  Json o = Json::Obj();
  o.set(L"t", Json::S(L"\U0001D4D7\U0001D4EE\U0001D4F5\U0001D4F5\U0001D4F8 \U0001F600 \xFCn\xEFcode"));
  o.set(L"n", Json::I(-42));
  string u8 = o.dump();
  Json back;
  CHECK(Json::parse(u8.data(), u8.size(), back));
  CHECK(back.asStr(L"t", L"") ==
        L"\U0001D4D7\U0001D4EE\U0001D4F5\U0001D4F5\U0001D4F8 \U0001F600 \xFCn\xEFcode");
  CHECK(back.asInt(L"n", 0) == -42);
}

static void testRestoreSafety() {
  printf("== restore safety (missing / corrupt image blob) ==\n");
  // The sentinel proves a failed restore never touched the real clipboard.
  const wchar_t* kSentinel = L"CV_RESTORE_SENTINEL";
  auto setSentinel = [&]() -> bool {
    for (int attempt = 0; attempt < 20; attempt++) {
      if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        size_t bytes = (wcslen(kSentinel) + 1) * sizeof(wchar_t);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (g) {
          void* p = GlobalLock(g);
          memcpy(p, kSentinel, bytes);
          GlobalUnlock(g);
          if (SetClipboardData(CF_UNICODETEXT, g)) { CloseClipboard(); return true; }
          GlobalFree(g);
        }
        CloseClipboard();
      }
      Sleep(50);
    }
    return false;
  };
  auto clipboardIsSentinel = [&]() -> bool {
    for (int attempt = 0; attempt < 20; attempt++) {
      if (OpenClipboard(nullptr)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        bool eq = false;
        if (h) {
          const wchar_t* p = (const wchar_t*)GlobalLock(h);
          if (p) { eq = wcscmp(p, kSentinel) == 0; GlobalUnlock(h); }
        }
        CloseClipboard();
        return eq;
      }
      Sleep(50);
    }
    return false;
  };

  Item missing;
  missing.id = 1;
  missing.type = ItemType::Image;
  missing.hash = Fnv64("missing-img", 11);
  missing.imgFile = HashToHex(missing.hash) + ".png";  // never written
  CHECK(!RestoreItemToClipboard(missing));  // fails before any clipboard access

  Item corrupt;
  corrupt.id = 2;
  corrupt.type = ItemType::Image;
  corrupt.hash = Fnv64("corrupt-img", 11);
  corrupt.imgFile = HashToHex(corrupt.hash) + ".png";
  corrupt.imgW = 640;
  corrupt.imgH = 480;
  // blob EXISTS on disk but is not a decodable image
  const char* junk = "this is definitely not valid image data, just filler bytes....";
  CHECK(WriteAllBytesAtomic(blobPath(corrupt.imgFile), junk, strlen(junk)));
  CHECK(blobExists(corrupt.imgFile));

  CHECK(setSentinel());
  CHECK(!RestoreItemToClipboard(corrupt));  // must fail...
  CHECK(clipboardIsSentinel());             // ...without touching the clipboard
  DeleteFileQuiet(blobPath(corrupt.imgFile));
}

static void testConfigMigration() {
  printf("== config migration ==\n");
  Settings& s = Settings::I();
  // legacy config: unknown key + known settings, no firstRun flag
  const char* legacy =
      "{\"checkUpdatesOnStartup\":true,\"themeMode\":2,\"compactRows\":false,\"maxItems\":50}";
  WriteAllBytesAtomic(DataDir() + L"\\config.json", legacy, strlen(legacy));
  CHECK(s.Load());
  CHECK(s.themeMode == 2);
  CHECK(s.compactRows == false);
  CHECK(s.maxItems == 50);
  CHECK(s.firstRun == false);  // existing user: no first-run replay
  CHECK(s.Save());             // rewrite: unknown keys must survive
  std::vector<u8> raw;
  CHECK(ReadAllBytes(DataDir() + L"\\config.json", raw));
  string txt(raw.data(), raw.data() + raw.size());
  CHECK(txt.find("checkUpdatesOnStartup") != string::npos);
  CHECK(s.Load());
  CHECK(s.themeMode == 2 && s.maxItems == 50);
  // malformed config: rejected gracefully, defaults stand
  const char* bad = "{\"themeMode\": ";
  WriteAllBytesAtomic(DataDir() + L"\\config.json", bad, strlen(bad));
  CHECK(!s.Load());
  DeleteFileQuiet(DataDir() + L"\\config.json");
}

static void testJsonSurrogates() {
  printf("== json surrogate pairs ==\n");
  // valid pair -> astral codepoint survives
  Json j;
  const char* pair = "{\"e\":\"\\uD83D\\uDE00\"}";  // 😀
  CHECK(Json::parse(pair, strlen(pair), j));
  CHECK(j.asStr(L"e", L"") == L"\U0001F600");
  // pair embedded in text
  const char* mixed = "{\"e\":\"a\\uD83D\\uDE00b\"}";
  CHECK(Json::parse(mixed, strlen(mixed), j));
  CHECK(j.asStr(L"e", L"") == L"a\U0001F600b");
  // unpaired high surrogate followed by a normal escape: no crash, safe decode
  // (exact FFFD quantization is the OS converter's business; we require only
  // that the structure parses and every byte maps to something)
  const char* unpaired = "{\"e\":\"\\uD83D\\u0041\"}";
  CHECK(Json::parse(unpaired, strlen(unpaired), j));
  CHECK(j.asStr(L"e", L"").size() >= 2);
  // lone low surrogate: accepted structurally, decodes safely
  const char* lone = "{\"e\":\"\\uDE00\"}";
  CHECK(Json::parse(lone, strlen(lone), j));
  CHECK(j.asStr(L"e", L"").size() >= 1);
  // re-parsing into a reused node REPLACES the old members (no stale merges)
  CHECK(j.asStr(L"e", L"").size() >= 1);  // lone result, fresh node semantics
  const char* again = "{\"f\":\"x\"}";
  CHECK(Json::parse(again, strlen(again), j));
  CHECK(j.get(L"e") == nullptr);  // previous members are gone
  CHECK(j.asStr(L"f", L"") == L"x");
  // invalid hex inside an escape is still a hard parse error
  const char* badhex = "{\"e\":\"\\uZZZZ\"}";
  CHECK(!Json::parse(badhex, strlen(badhex), j));
}

static void testMisc() {
  printf("== misc (relative time, image queue counter) ==\n");
  CHECK(RelativeTime(NowMs()) == L"now");
  wstring old = RelativeTime(NowMs() - 9ULL * 24 * 3600 * 1000);
  CHECK(old.find(L'/') != wstring::npos && old.size() <= 5);  // "M/DD" local date
  CHECK(ImagingSkippedCaptures() >= 0);
}

static void testThemeContrast() {
  printf("== theme contrast (WCAG 2.x ratios) ==\n");
  Theme light = BuildTheme((int)ThemeMode::Light);
  // normal text: >= 4.5:1
  CHECK(ContrastRatio(light.text, light.bg) >= 4.5);
  CHECK(ContrastRatio(light.text, light.surface) >= 4.5);
  CHECK(ContrastRatio(light.text, light.elevated) >= 4.5);    // selected row content
  CHECK(ContrastRatio(light.textDim, light.bg) >= 4.5);
  CHECK(ContrastRatio(light.textDim, light.chipIdle) >= 4.5);  // idle chip label
  CHECK(ContrastRatio(light.textMuted, light.bg) >= 4.5);      // meta line on rows
  CHECK(ContrastRatio(light.textMuted, light.surface) >= 4.5);
  CHECK(ContrastRatio(light.textDim, light.hover) >= 4.5);     // meta on hovered row
  CHECK(ContrastRatio(light.textDim, light.sel) >= 4.5);       // meta on selected row
  CHECK(ContrastRatio(light.accent, light.bg) >= 4.5);         // header name, section titles
  CHECK(ContrastRatio(light.error, light.bg) >= 4.5);
  CHECK(ContrastRatio(light.chipText, light.accent2) >= 4.5);  // active chip / Save label
  CHECK(ContrastRatio(light.placeholder, light.surface) >= 4.5);
  // interactive components / boundaries: >= 3:1
  CHECK(ContrastRatio(light.scrollbar, light.bg) >= 3.0);
  CHECK(ContrastRatio(light.stroke, light.sel) >= 3.0);        // selection border

  // dark theme is preserved unchanged; floor-guard the same relationships
  Theme dark = BuildTheme((int)ThemeMode::Dark);
  CHECK(ContrastRatio(dark.text, dark.bg) >= 4.5);
  CHECK(ContrastRatio(dark.textDim, dark.bg) >= 3.5);
  CHECK(ContrastRatio(dark.textMuted, dark.bg) >= 3.5);
  CHECK(ContrastRatio(dark.textDim, dark.hover) >= 3.5);
  CHECK(ContrastRatio(dark.chipText, dark.accent2) >= 4.5);
  CHECK(ContrastRatio(dark.error, dark.bg) >= 3.5);
}

int main() {
  // hermetic data dir: never touch the real %LOCALAPPDATA%\ClipVault from tests
  std::filesystem::path tmp = std::filesystem::temp_directory_path() / "clipvault_test_data";
  std::error_code ec;
  std::filesystem::remove_all(tmp, ec);
  std::filesystem::create_directories(tmp / "blobs", ec);
  std::wstring env = L"CLIPVAULT_DATA_DIR=" + tmp.wstring();
  _wputenv(env.c_str());

  testGc();
  testDib();
  testHistoryEdges();
  testStorage();
  testExclusion();
  testJsonParser();
  testJsonSurrogates();
  testConfigMigration();
  testRestoreSafety();
  testMisc();
  testThemeContrast();

  if (g_failed)
    printf("\nFAILED: %d check(s)\n", g_failed);
  else
    printf("\nALL TESTS PASSED\n");
  return g_failed ? 1 : 0;
}