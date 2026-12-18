// test_core.cpp — deterministic regression tests for the audit fixes.
// Linked against the app's object files; exits non-zero on any failure.
#include "../src/capture.h"
#include "../src/history.h"
#include "../src/imaging.h"
#include "../src/backup.h"
#include "../src/restore.h"
#include "../src/search.h"
#include "../src/sensitive.h"
#include "../src/settings.h"
#include "../src/storage.h"
#include "../src/update.h"
#include "../src/theme.h"
#include "../src/util.h"
#include "../src/winv.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <objidl.h>
#include <gdiplus.h>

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
}

static void checkThemeContrast(const char* name, const Theme& t) {
  printf("  -- %s --\n", name);
  // every row/panel fill that words can sit on
  const COLORREF fills[] = {t.bg, t.surface, t.hover, t.sel};
  const char* fillNames[] = {"bg", "surface", "hover", "sel"};
  for (int k = 0; k < 4; k++) {
    bool ok = ContrastRatio(t.text, fills[k]) >= 4.5 && ContrastRatio(t.textDim, fills[k]) >= 4.5 &&
              ContrastRatio(t.accent, fills[k]) >= 4.5 &&  // pinned icon, focus ring text
              ContrastRatio(t.error, fills[k]) >= 4.5 &&
              ContrastRatio(t.placeholder, fills[k]) >= 4.5;
    printf("  %s %s: text/dim/accent/error/placeholder >= 4.5:1\n", ok ? "PASS" : "FAIL", fillNames[k]);
    if (!ok) g_failed++;
  }
  CHECK(ContrastRatio(t.chipText, t.accent) >= 4.5);    // active chip, Save button label
  CHECK(ContrastRatio(t.textDim, t.chipIdle) >= 4.5);   // idle chip label
  CHECK(ContrastRatio(t.scrollbar, t.bg) >= 3.0);       // interactive component
  CHECK(ContrastRatio(t.accent, t.sel) >= 3.0);         // selection ring vs its fill
}

static void testThemeContrast() {
  printf("== theme contrast (WCAG 2.x ratios, both themes) ==\n");
  checkThemeContrast("light", BuildTheme((int)ThemeMode::Light));
  checkThemeContrast("dark", BuildTheme((int)ThemeMode::Dark));
  checkThemeContrast("rose", BuildTheme((int)ThemeMode::Rose));
  checkThemeContrast("sage", BuildTheme((int)ThemeMode::Sage));
  checkThemeContrast("lavender", BuildTheme((int)ThemeMode::Lavender));
  checkThemeContrast("sky", BuildTheme((int)ThemeMode::Sky));
  checkThemeContrast("apricot", BuildTheme((int)ThemeMode::Apricot));
  for (int m = (int)ThemeMode::Rose; m <= (int)ThemeMode::Apricot; m++) {
    Theme a = BuildTheme(m);
    CHECK(ContrastRatio(a.stroke, a.sel) >= 3.0);  // softened ring still visible
    CHECK(a.dark && a.ringW == 1 && a.hover != a.sel && a.surface != a.bg);
  }
  CHECK(Settings().themeMode == (int)ThemeMode::Rose);  // Rose is the default
  Theme r = BuildTheme((int)ThemeMode::Rose);
  CHECK(r.accent == RGB(0xD9, 0x9B, 0xB5) && r.dark && r.ringW == 1);
  CHECK(ContrastRatio(r.stroke, r.sel) >= 3.0);        // softened ring still visible
  CHECK(ContrastRatio(r.surface, r.bg) > 1.05);          // surfaces separate from the window
  CHECK(r.hover != r.sel && r.sel != r.surface);         // hover, selected and idle differ
  // Rose is additive: the existing themes keep their thick ring and values
  CHECK(BuildTheme((int)ThemeMode::Dark).ringW == 2 && BuildTheme((int)ThemeMode::Light).ringW == 2);
  // guide base tokens are used verbatim where they pass
  Theme d = BuildTheme((int)ThemeMode::Dark);
  CHECK(d.bg == RGB(0x0F, 0x12, 0x16) && d.accent == RGB(0x3B, 0x9B, 0xE6));
  Theme l = BuildTheme((int)ThemeMode::Light);
  CHECK(l.bg == RGB(0xFF, 0xFF, 0xFF) && l.text == RGB(0x11, 0x14, 0x18));
}

// ---- AUDIT.md (15 Dec 2026) regressions -----------------------------------

static void testAuditHistory() {
  printf("== audit: history ordering, eviction, thumbnails ==\n");
  Settings& s = Settings::I();
  s.maxItems = 5;

  // #5: re-copy moves to top even when nothing is pinned
  {
    s.dupMode = (int)DupMode::MoveTop;
    History h;
    h.Add(makeTextItem("mt-A", L"a", false));
    h.Add(makeTextItem("mt-B", L"b", false));
    h.Add(makeTextItem("mt-C", L"c", false));  // order: C B A
    CHECK(h.PinnedCount() == 0);
    CHECK(h.Add(makeTextItem("mt-A", L"a", false)) == 0);
    CHECK(h.Items()[0].hash == Fnv64("mt-A", 4));  // A is back on top
    CHECK(h.TotalCount() == 3);
  }

  // #11: allow-duplicates eviction must not delete a blob the new item uses
  {
    s.dupMode = (int)DupMode::Allow;
    History h;
    Item first = makeImageItem("shared-img", 100);
    std::string blob = first.imgFile;
    h.Add(std::move(first));
    for (int k = 0; k < 4; k++) {
      char seed[32];
      snprintf(seed, 32, "filler-%d", k);
      h.Add(makeImageItem(seed, 100));
    }
    CHECK(h.UnpinnedCount() == 5);  // full; "shared-img" is the oldest
    h.Add(makeImageItem("shared-img", 100));  // same content -> same blob file
    CHECK(h.UnpinnedCount() == 5);
    CHECK(h.Items()[0].imgFile == blob);
    CHECK(blobExists(blob));  // still referenced by the new copy
    h.ClearAll();
  }

  // #6: a duplicate's thumbnail is owned (and freed) by the dropped Item
  {
    s.dupMode = (int)DupMode::MoveTop;
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartupInput gsi;
    Gdiplus::GdiplusStartup(&tok, &gsi, nullptr);
    {
      History h;
      h.Add(makeImageItem("thumb-img", 10));
      Item dup = makeImageItem("thumb-img", 10);
      dup.thumb.reset(new Gdiplus::Bitmap(8, 8, PixelFormat32bppARGB));
      CHECK(h.Add(std::move(dup)) == 0);  // RAII: no leak, no double free
      CHECK(h.TotalCount() == 1);
      h.FreeThumbs();
      h.ClearAll();
    }
    Gdiplus::GdiplusShutdown(tok);
  }
  s.dupMode = (int)DupMode::MoveTop;
  s.maxItems = 25;
}

static void testAuditPersistence() {
  printf("== audit: persistence off leaves nothing on disk ==\n");
  Settings& s = Settings::I();
  Storage st;
  History h;
  Item t = makeTextItem("np-A", L"secret", true);  // spilled to a blob
  std::string blob = t.blobFile;
  h.Add(std::move(t));
  s.persist = true;
  CHECK(st.Save(h));
  CHECK(FileExistsW(DataDir() + L"\\items.json"));

  // #3: turning persistence off removes the saved file on the next save
  s.persist = false;
  CHECK(st.Save(h));
  CHECK(!FileExistsW(DataDir() + L"\\items.json"));
  // ...and exit clears every blob of the session
  h.ClearAll();
  CHECK(!blobExists(blob));

  // startup sweep: blobs nothing references are removed, referenced stay
  s.persist = true;
  History h2;
  Item keep = makeImageItem("sweep-keep", 1);
  std::string keepBlob = keep.imgFile;
  h2.Add(std::move(keep));
  WriteAllBytesAtomic(blobPath("orphan.png"), "x", 1);
  WriteAllBytesAtomic(blobPath("pending-1.png.tmp"), "x", 1);
  h2.SweepOrphanBlobs();
  CHECK(blobExists(keepBlob));
  CHECK(!blobExists("orphan.png"));
  CHECK(!blobExists("pending-1.png.tmp"));
  h2.ClearAll();
  s.persist = true;
}

static void testAuditRtf() {
  printf("== audit: RTF-only clipboard text ==\n");
  auto rtf = [](const char* s) { return std::vector<u8>(s, s + strlen(s)); };
  // #7: text after the font/color tables must survive
  std::wstring a = RtfToText(rtf(
      "{\\rtf1\\ansi{\\fonttbl{\\f0 Calibri;}{\\f1 Arial;}}{\\colortbl;\\red255\\green0\\blue0;}"
      "\\f0 Hello \\b world\\b0\\par Second}"));
  CHECK(a == L"Hello world\nSecond");
  // escaped braces and backslashes are literal text, not group delimiters
  std::wstring b = RtfToText(rtf("{\\rtf1{\\fonttbl{\\f0 X;}}a\\{b\\}c\\\\d}"));
  CHECK(b == L"a{b}c\\d");
  // ignorable destinations and \uN with fallback characters
  std::wstring c = RtfToText(rtf("{\\rtf1{\\*\\generator Riched20;}caf\\u233?\\'e9}"));
  CHECK(c == L"caf\xE9\xE9");
  CHECK(RtfToText(rtf("{\\rtf1{\\fonttbl{\\f0 X;}}}")).empty());
}

static void testAuditConfig() {
  printf("== audit: config persistence and range checks ==\n");
  Settings& s = Settings::I();
  // #2: hoverPreview round-trips
  s.hoverPreview = false;
  CHECK(s.Save());
  s.hoverPreview = true;
  CHECK(s.Load());
  CHECK(s.hoverPreview == false);
  // paste-on-click round-trips and defaults to off
  s.pasteOnClick = true;
  CHECK(s.Save());
  s.pasteOnClick = false;
  CHECK(s.Load());
  CHECK(s.pasteOnClick == true);
  s.pasteOnClick = false;
  // #15: out-of-range values are clamped or reset
  const char* wild =
      "{\"dupMode\":7,\"themeMode\":-1,\"autoCleanDays\":-5,\"maxImageMB\":-1,"
      "\"hotkey\":{\"mod\":0,\"vk\":86}}";
  WriteAllBytesAtomic(DataDir() + L"\\config.json", wild, strlen(wild));
  Settings fresh;
  CHECK(fresh.Load());
  CHECK(fresh.dupMode == (int)DupMode::MoveTop);
  CHECK(fresh.themeMode == (int)ThemeMode::Rose);  // out of range -> the default theme
  CHECK(fresh.autoCleanDays == 0);
  CHECK(fresh.maxImageMB >= 10);
  CHECK(fresh.hotkeyMods == (MOD_CONTROL | MOD_SHIFT));  // modifier-less combo rejected
  const char* zero = "{\"maxImageMB\":0}";
  WriteAllBytesAtomic(DataDir() + L"\\config.json", zero, strlen(zero));
  Settings z;
  CHECK(z.Load());
  CHECK(z.maxImageMB >= 10);  // 0 would delete every unpinned image
  DeleteFileQuiet(DataDir() + L"\\config.json");
  s.hoverPreview = true;
}

static void testAuditMisc() {
  printf("== audit: hashing and key names ==\n");
  // #4: pixel hash is stride independent and matches the contiguous form
  u8 packed[2 * 2 * 4];
  for (int k = 0; k < 16; k++) packed[k] = (u8)(k * 13);
  u8 padded[2 * 12] = {};
  for (int row = 0; row < 2; row++) memcpy(padded + row * 12, packed + row * 8, 8);
  CHECK(PixelHash(packed, 2, 2, 8) == PixelHash(padded, 2, 2, 12));
  CHECK(PixelHash(packed, 2, 2, 8) ==
        Fnv64Combine(Fnv64Combine(Fnv64(packed, sizeof(packed)), 2), 2));  // old DIB hash
  CHECK(Fnv64Continue(Fnv64("ab", 2), "cd", 2) == Fnv64("abcd", 4));
  // #16: long key names are not truncated and arrows aren't numpad names
  std::wstring pg = HotkeyToString(MOD_CONTROL, VK_NEXT);
  std::wstring up = HotkeyToString(MOD_CONTROL, VK_UP);
  printf("  (key names: %ls | %ls)\n", pg.c_str(), up.c_str());
  CHECK(pg.size() > 8 + 5);  // longer than the old 8-char buffer allowed
  CHECK(up.find(L"Num") == std::wstring::npos);
}

static void testReviewFixes() {
  printf("== review: storage trust + quarantine cleanup ==\n");
  Settings& s = Settings::I();
  Storage st;
  s.persist = true;
  std::wstring items = DataDir() + L"\\items.json";
  // an empty or non-history file must not be treated as "fresh start" (no sweep)
  WriteAllBytesAtomic(items, "", 0);
  { History h; CHECK(!st.Load(h)); }
  const char* notHist = "{\"version\":1}";
  WriteAllBytesAtomic(items, notHist, strlen(notHist));
  { History h; CHECK(!st.Load(h)); }
  // genuinely absent file = fresh start
  DeleteFileQuiet(items);
  { History h; CHECK(st.Load(h)); }
  // quarantined copies block the orphan sweep until removed
  WriteAllBytesAtomic(DataDir() + L"\\items.json.corrupt.1", "x", 1);
  CHECK(Storage::HasQuarantine());
  // persistence off removes items.json AND its quarantined/tmp copies
  WriteAllBytesAtomic(DataDir() + L"\\items.json.tmp", "x", 1);
  s.persist = false;
  { History h; CHECK(st.Load(h)); }
  CHECK(!Storage::HasQuarantine());
  CHECK(!FileExistsW(DataDir() + L"\\items.json.corrupt.1"));
  CHECK(!FileExistsW(DataDir() + L"\\items.json.tmp"));
  s.persist = true;
}

static void testWindowsHistory() {
  printf("== experimental: Windows clipboard history backup/restore (scratch key) ==\n");
  const wchar_t* key = L"Software\\ClipVaultTest\\Clipboard";
  RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\ClipVaultTest");
  std::wstring backup = (std::filesystem::temp_directory_path() / "clipvault_winhist_backup.reg").wstring();
  DeleteFileQuiet(backup);

  CHECK(ReadWindowsHistory(key) == -1);  // absent
  // backup text is a real .reg file that restores the previous value
  std::wstring on = BuildBackupReg(1, key), off = BuildBackupReg(0, key), gone = BuildBackupReg(-1, key);
  CHECK(on.find(L"[HKEY_CURRENT_USER\\Software\\ClipVaultTest\\Clipboard]") != std::wstring::npos);
  CHECK(on.find(L"\"EnableClipboardHistory\"=dword:00000001") != std::wstring::npos);
  CHECK(off.find(L"=dword:00000000") != std::wstring::npos);
  CHECK(gone.find(L"=-") != std::wstring::npos);  // "-" deletes the value

  // previous value ON: backup is written first, then history is switched off
  CHECK(WriteWindowsHistory(1, key) && ReadWindowsHistory(key) == 1);
  int prev = 99;
  CHECK(DisableWindowsHistory(backup, prev, key));
  CHECK(prev == 1 && ReadWindowsHistory(key) == 0 && FileExistsW(backup));
  std::vector<u8> raw;
  CHECK(ReadAllBytes(backup, raw) && raw.size() > 2 && raw[0] == 0xFF && raw[1] == 0xFE);  // UTF-16LE BOM
  CHECK(RestoreWindowsHistory(prev, backup, key));
  CHECK(ReadWindowsHistory(key) == 1 && !FileExistsW(backup));

  // previous value ABSENT: restoring puts it back to absent, not to 0 or 1
  RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\ClipVaultTest");
  CHECK(DisableWindowsHistory(backup, prev, key) && prev == -1 && ReadWindowsHistory(key) == 0);
  CHECK(RestoreWindowsHistory(prev, backup, key) && ReadWindowsHistory(key) == -1);

  // backup cannot be written -> nothing is changed
  CHECK(WriteWindowsHistory(1, key));
  CHECK(!DisableWindowsHistory(L"Z:\\no_such_dir\\nope.reg", prev, key));
  CHECK(ReadWindowsHistory(key) == 1);
  RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\ClipVaultTest");
}

static void testSensitiveText() {
  puts("sensitive-text guess");
  CHECK(LooksSensitive(L"4111 1111 1111 1111"));          // test Visa number, valid Luhn
  CHECK(LooksSensitive(L"4111-1111-1111-1111"));
  CHECK(LooksSensitive(L"  378282246310005\n"));          // 15-digit card
  CHECK(!LooksSensitive(L"4111 1111 1111 1112"));         // fails Luhn
  CHECK(!LooksSensitive(L"1234567890123"));               // 13 digits, fails Luhn
  CHECK(!LooksSensitive(L"call me on 4111 1111 1111 1111 tomorrow"));
  CHECK(LooksSensitive(L"sk-abcdefghijklmnopqrstuvwx"));
  CHECK(LooksSensitive(L"ghp_abcdefghijklmnopqrstuvwxyz0123456789"));
  CHECK(LooksSensitive(L"AKIAIOSFODNN7EXAMPLE"));
  CHECK(LooksSensitive(L"eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0In0.abc"));
  CHECK(LooksSensitive(L"-----BEGIN RSA PRIVATE KEY-----\nabc\n-----END RSA PRIVATE KEY-----"));
  CHECK(LooksSensitive(L"Xk3pQ9vL2mN8rT5wY7zB1cD4"));    // long mixed token
  CHECK(!LooksSensitive(L"da39a3ee5e6b4b0d3255bfef95601890afd80709"));  // git hash (hex only)
  CHECK(!LooksSensitive(L"hello world"));
  CHECK(!LooksSensitive(L"https://example.com/some/path"));
  CHECK(!LooksSensitive(L"thisisjustalongwordwithoutdigits"));
  CHECK(!LooksSensitive(L""));
  // strict mode (used to hide list rows): clear-cut cases only
  CHECK(LooksSensitive(L"4111 1111 1111 1111", false));
  CHECK(LooksSensitive(L"ghp_abcdefghijklmnopqrstuvwxyz0123456789", false));
  CHECK(!LooksSensitive(L"Xk3pQ9vL2mN8rT5wY7zB1cD4", false));
}

static void testBackup() {
  puts("history backup");
  CHECK(IsValidBackupEntryName("items.json"));
  CHECK(IsValidBackupEntryName("0123456789abcdef.png"));
  CHECK(IsValidBackupEntryName("0123456789abcdef.html"));
  CHECK(!IsValidBackupEntryName("..\\evil.png"));
  CHECK(!IsValidBackupEntryName("0123456789abcdef.exe"));
  CHECK(!IsValidBackupEntryName("0123456789ABCDEF.png"));
  CHECK(!IsValidBackupEntryName("items.json.bak"));
  CHECK(!IsValidBackupEntryName(""));

  std::wstring file = DataDir() + L"\\test.cvbackup";
  std::wstring err;
  int added = 0;
  {
    History h;
    Item a = makeTextItem("bk-text", L"backup text", false);
    h.Add(std::move(a));
    Item b = makeTextItem("bk-pinned", L"pinned text", false);
    h.Add(std::move(b));
    h.SetPinned(h.FindHash(Fnv64("bk-pinned", 9))->id, true);
    Item sec = makeTextItem("bk-secret", L"4111 1111 1111 1111", false);
    sec.forgetAt = 123456;  // about to be forgotten: must not be exported
    h.Add(std::move(sec));
    CHECK(ExportHistory(h, file, err));
  }
  {
    History h2;  // empty history imports everything except the expiring item
    CHECK(ImportHistory(h2, file, added, err) && added == 2);
    CHECK(h2.TotalCount() == 2);
    CHECK(h2.FindHash(Fnv64("bk-text", 7)) != nullptr);
    Item* p = h2.FindHash(Fnv64("bk-pinned", 9));
    CHECK(p && p->pinned && p->text == L"pinned text");
    CHECK(h2.FindHash(Fnv64("bk-secret", 9)) == nullptr);
    // importing again changes nothing
    CHECK(ImportHistory(h2, file, added, err) && added == 0 && h2.TotalCount() == 2);
  }
  // damaged and foreign files are refused
  {
    History h3;
    std::vector<u8> raw;
    CHECK(ReadAllBytes(file, raw));
    std::wstring bad = DataDir() + L"\\bad.cvbackup";
    WriteAllBytesAtomic(bad, "not a backup at all", 19);
    CHECK(!ImportHistory(h3, bad, added, err));
    raw.resize(raw.size() / 2);  // cut in half
    WriteAllBytesAtomic(bad, raw.data(), raw.size());
    CHECK(!ImportHistory(h3, bad, added, err));
    // an entry with a path in its name
    std::string evil = "CVBACKU1";
    u32 nl = 8;
    evil.append((const char*)&nl, 4);
    evil += "..\\x.png";
    u64 zero = 0;
    evil.append((const char*)&zero, 8);
    WriteAllBytesAtomic(bad, evil.data(), evil.size());
    CHECK(!ImportHistory(h3, bad, added, err));
    CHECK(h3.TotalCount() == 0);
    DeleteFileQuiet(bad);
  }
  // a backup whose items point at files that do not belong to them: the pointers are dropped,
  // the claimed size is ignored
  {
    std::string js = R"({"version":1,"items":[{"id":7,"hash":"00000000000000aa","type":0,"text":"hello","blobFile":"00000000000000bb.rtf","size":9999999999}]})";
    std::string f2 = "CVBACKU1";
    auto entry = [&](const std::string& name, const std::string& body) {
      u32 nl = (u32)name.size();
      u64 sz = body.size();
      f2.append((const char*)&nl, 4);
      f2 += name;
      f2.append((const char*)&sz, 8);
      f2 += body;
    };
    entry("items.json", js);
    entry("00000000000000bb.rtf", R"(x)");
    std::wstring odd = DataDir() + L"\\odd.cvbackup";
    WriteAllBytesAtomic(odd, f2.data(), f2.size());
    History h4;
    CHECK(ImportHistory(h4, odd, added, err) && added == 1);
    Item* it = h4.FindHash(0xaa);
    CHECK(it && it->blobFile.empty() && it->size == 5 * sizeof(wchar_t));  // wrong stem: pointer dropped, size from the text
    DeleteFileQuiet(odd);
    DeleteFileQuiet(DataDir() + L"\\00000000000000bb.rtf");
  }
  // picture blobs: a real header with sane dimensions is accepted; a huge one or a bad signature is not
  {
    auto png = [](u32 w, u32 h) {
      static const unsigned char head[16] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
      std::string b((const char*)head, sizeof(head));
      for (u32 v : {w, h}) {
        char be[4] = {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v};
        b.append(be, 4);
      }
      static const unsigned char tail[5] = {8, 6, 0, 0, 0};
      b.append((const char*)tail, sizeof(tail));
      return b;
    };
    auto run = [&](const std::string& body, const char* hashHex, const char* itemJson) {
      std::string js = std::string(R"({"version":1,"items":[)") + itemJson + "]}";
      std::string f2 = "CVBACKU1";
      auto entry = [&](const std::string& name, const std::string& data) {
        u32 nl = (u32)name.size();
        u64 sz = data.size();
        f2.append((const char*)&nl, 4);
        f2 += name;
        f2.append((const char*)&sz, 8);
        f2 += data;
      };
      entry("items.json", js);
      entry(std::string(hashHex) + ".png", body);
      std::wstring pth = DataDir() + L"\pic.cvbackup";
      WriteAllBytesAtomic(pth, f2.data(), f2.size());
      History hp;
      int n = 0;
      std::wstring e;
      bool ok = ImportHistory(hp, pth, n, e);
      DeleteFileQuiet(pth);
      DeleteFileQuiet(DataDir() + L"\\" + Utf8ToUtf16(std::string(hashHex) + ".png"));
      return ok ? n : -1;
    };
    const char* item = R"({"id":1,"hash":"00000000000000c1","type":3,"imgFile":"00000000000000c1.png","w":10,"h":10})";
    CHECK(run(png(10, 10), "00000000000000c1", item) == 1);          // ordinary picture
    CHECK(run(png(10000, 10000), "00000000000000c1", item) == 0);    // 100 megapixels: refused
    CHECK(run(std::string("not a png at all, just text"), "00000000000000c1", item) == 0);
    std::string badSig = png(10, 10);
    badSig[4] = 'X';                                                   // wrong tail of the signature
    CHECK(run(badSig, "00000000000000c1", item) == 0);
    // a JPEG that puts a length-less marker (RST0) ahead of its frame header is not trusted
    {
      static const unsigned char jpg[] = {0xFF, 0xD8, 0xFF, 0xD0, 0x00, 0x04, 0x00, 0x00,
                                          0xFF, 0xC0, 0x00, 0x0B, 8, 0x00, 0x0A, 0x00, 0x0A, 1, 1, 0x11, 0};
      std::string j((const char*)jpg, sizeof(jpg));
      std::string jf = "CVBACKU1";
      auto entry = [&](const std::string& name, const std::string& data) {
        u32 nl = (u32)name.size();
        u64 sz = data.size();
        jf.append((const char*)&nl, 4);
        jf += name;
        jf.append((const char*)&sz, 8);
        jf += data;
      };
      entry("items.json", R"({"version":1,"items":[{"id":1,"hash":"00000000000000c2","type":3,"imgFile":"00000000000000c2.jpg"}]})");
      entry("00000000000000c2.jpg", j);
      std::wstring pth = DataDir() + L"\jpg.cvbackup";
      WriteAllBytesAtomic(pth, jf.data(), jf.size());
      History hj;
      int n = 0;
      std::wstring e;
      CHECK(ImportHistory(hj, pth, n, e) && n == 0);
      DeleteFileQuiet(pth);
    }
  }
  DeleteFileQuiet(file);
}

static void testSearch() {
  puts("search matching");
  auto toks = SplitSearchTokens(L"  foo   bar ");
  CHECK(toks.size() == 2 && toks[0] == L"foo" && toks[1] == L"bar");
  CHECK(SplitSearchTokens(L"   ").empty());
  CHECK(SearchMatches(L"meeting notes for monday", L"", SplitSearchTokens(L"monday meeting"), false));
  CHECK(!SearchMatches(L"meeting notes", L"", SplitSearchTokens(L"monday"), false));
  CHECK(SearchMatches(L"some text", L"chrome", SplitSearchTokens(L"chrome"), false));       // by source app
  CHECK(SearchMatches(L"invoice from acme", L"chrome", SplitSearchTokens(L"acme chrome"), false));
  CHECK(!SearchMatches(L"meeting", L"", SplitSearchTokens(L"meetnig"), false));              // exact only
  CHECK(SearchMatches(L"meeting", L"", SplitSearchTokens(L"meetnig"), true) == false);       // swap = 2 edits
  CHECK(SearchMatches(L"meeting", L"", SplitSearchTokens(L"meting"), true));                 // one letter missing
  CHECK(SearchMatches(L"meeting", L"", SplitSearchTokens(L"meetiing"), true));               // one extra
  CHECK(SearchMatches(L"meeting", L"", SplitSearchTokens(L"meeding"), true));                // one wrong
  CHECK(!SearchMatches(L"cat", L"", SplitSearchTokens(L"cot"), true));                       // short words stay exact
  CHECK(ApproxContains(L"hello world", L"wrld", 1));
  CHECK(!ApproxContains(L"hello world", L"wxxd", 1));
  CHECK(ApproxContains(L"abc", L"", 1));
}

static void testUpdateHelpers() {
  puts("update helpers");
  int v[3];
  CHECK(ParseVersionTag(L"v1.6.5", v) && v[0] == 1 && v[1] == 6 && v[2] == 5);
  CHECK(ParseVersionTag(L"v10.20.300", v) && v[2] == 300);
  CHECK(!ParseVersionTag(L"1.6.5", v));
  CHECK(!ParseVersionTag(L"v1.6", v));
  CHECK(!ParseVersionTag(L"v1.6.5.1", v));
  CHECK(!ParseVersionTag(L"v1.6.x", v));
  CHECK(!ParseVersionTag(L"v1..5", v));
  CHECK(!ParseVersionTag(L"v1.6.5-beta", v));
  CHECK(!ParseVersionTag(L"", v));
  CHECK(IsNewerVersion(L"v1.6.6", L"1.6.5"));
  CHECK(IsNewerVersion(L"1.7.0", L"1.6.9"));
  CHECK(IsNewerVersion(L"v1.6.10", L"1.6.9"));  // numeric, not text, comparison
  CHECK(!IsNewerVersion(L"v1.6.5", L"1.6.5"));
  CHECK(!IsNewerVersion(L"v1.6.4", L"1.6.5"));
  CHECK(!IsNewerVersion(L"junk", L"1.6.5"));
  CHECK(Sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK(Sha256Hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  std::string hex;
  std::string sums = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  a.zip\r\n"
                     "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB *b-setup.exe\n";
  CHECK(FindChecksum(sums, "a.zip", hex) && hex == std::string(64, 'a'));
  CHECK(FindChecksum(sums, "b-setup.exe", hex) && hex == std::string(64, 'b'));
  CHECK(!FindChecksum(sums, "c.exe", hex));
  CHECK(!FindChecksum("zz  a.zip\n", "a.zip", hex));
  CHECK(!FindChecksum(std::string(64, 'g') + "  a.zip\n", "a.zip", hex));  // not hex
}

static void testWinVDecision() {
  printf("== experimental: Win+V hook decision logic (no real keys are sent) ==\n");
  bool sw = false;
  // plain V, no Win: untouched
  CHECK(WinVDecide('V', true, false, 0, false, false, sw) == WinVAction::Pass && !sw);
  // Win+V: swallowed and ClipVault opens
  CHECK(WinVDecide('V', true, false, 0, true, false, sw) == WinVAction::SwallowAndOpen && sw);
  // key repeats of the same press: swallowed, but do NOT open again
  CHECK(WinVDecide('V', true, false, 0, true, false, sw) == WinVAction::Swallow);
  CHECK(WinVDecide('V', true, false, 0, true, false, sw) == WinVAction::Swallow);
  // the matching key-up is swallowed once, then state resets
  CHECK(WinVDecide('V', false, true, 0, true, false, sw) == WinVAction::Swallow && !sw);
  CHECK(WinVDecide('V', false, true, 0, false, false, sw) == WinVAction::Pass);  // a later plain V-up passes
  // other combinations belong to other programs: Win+Shift+V, Ctrl+Win+V, Alt+Win+V
  CHECK(WinVDecide('V', true, false, 0, true, true, sw) == WinVAction::Pass && !sw);
  // other keys while Win is held are never touched (Win+C, Win+E, ...)
  CHECK(WinVDecide('C', true, false, 0, true, false, sw) == WinVAction::Pass);
  CHECK(WinVDecide(VK_LWIN, true, false, 0, true, false, sw) == WinVAction::Pass);
  // keystrokes ClipVault injected itself are ignored (no feedback loop)
  CHECK(WinVDecide('V', true, false, kWinVInjectedMarker, true, false, sw) == WinVAction::Pass && !sw);
  // pressing Win+V again after a full cycle opens it again
  CHECK(WinVDecide('V', true, false, 0, true, false, sw) == WinVAction::SwallowAndOpen);
  WinVDecide('V', false, true, 0, true, false, sw);
  CHECK(!sw);
  // the hook is not installed by default
  CHECK(!WinVHookActive());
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
  testAuditHistory();
  testAuditPersistence();
  testAuditRtf();
  testAuditConfig();
  testAuditMisc();
  testReviewFixes();
  testWindowsHistory();
  testWinVDecision();
  testSensitiveText();
  testUpdateHelpers();
  testSearch();
  testBackup();

  if (g_failed)
    printf("\nFAILED: %d check(s)\n", g_failed);
  else
    printf("\nALL TESTS PASSED\n");
  return g_failed ? 1 : 0;
}