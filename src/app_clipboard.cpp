#include "app.h"
#include "app_log.h"
#include "capture.h"
#include "imaging.h"
#include "popup.h"
#include "restore.h"
#include "sensitive.h"
#include "settings_window.h"

namespace cv {

i64 App::NewItemId() { return (i64)NowMs() * 1000 + (nextId++ % 1000); }

static i64 NewId() { return A().NewItemId(); }

static u64 TextHash(const wstring& text) { return History::HashText(text); }

void App::OnClipboardUpdate() {
  DWORD seq = GetClipboardSequenceNumber();
  ALOG("update: seq=%lu selfSeq=%lu monitoring=%d", (unsigned long)seq, (unsigned long)selfSeq,
       (int)monitoring);
  if (!monitoring) return;
  if (selfSeq && seq == selfSeq) return;
  Settings& s = Settings::I();

  CaptureResult c = CaptureClipboard();
  ALOG("captured ok=%d type=%d", (int)c.ok, (int)c.type);
  if (!c.ok) return;
  if (!c.srcApp.empty() && s.IsExcluded(ToLowerW(c.srcApp))) return;

  u64 ts = NowMs();
  u64 hash = 0;
  switch (c.type) {
    case ItemType::Image:

      break;
    case ItemType::Text:
      hash = TextHash(c.text);
      break;
    case ItemType::Files: {
      wstring joined;
      for (auto& f : c.files) {
        joined += f;
        joined += L'\n';
      }
      hash = TextHash(joined);
      break;
    }
    case ItemType::Rtf:
      hash = Fnv64(c.rtfBytes.data(), c.rtfBytes.size());
      break;
    case ItemType::Html:
      hash = Fnv64(c.htmlBytes.data(), c.htmlBytes.size());
      break;
  }
  if (hash && hash == lastSelfHash && ts - lastSelfTs < 500) return;

  if (c.type == ItemType::Image) {
    auto job = std::make_shared<ImageJob>();
    job->item.id = NewId();
    job->item.type = ItemType::Image;
    job->item.ts = ts;
    job->item.srcApp = c.srcApp;
    job->item.text = L"";
    job->pngBytes = std::move(c.pngBytes);
    job->dibHeader = std::move(c.dibHeader);
    job->dibBits = std::move(c.dibBits);
    job->dibHasAlpha = c.dibHasAlpha;
    ImagingPost(std::move(job));
    return;
  }

  Item it;
  it.id = NewId();
  it.type = c.type;
  it.ts = ts;
  it.srcApp = c.srcApp;
  it.size = c.contentSize;
  it.hash = hash;
  it.text = c.text.substr(0, Item::kTextRamCap);

  if (c.text.size() > Item::kTextRamCap && !it.text.empty() && IS_HIGH_SURROGATE(it.text.back()))
    it.text.pop_back();
  it.textLower = ToLowerW(it.text);
  if (s.forgetSecrets && c.type != ItemType::Image && c.type != ItemType::Files && LooksSensitive(c.text))
    it.forgetAt = ts + 60 * 1000;

  auto writeBlob = [&](const string& ext, const void* data, size_t len) -> string {
    string name = HashToHex(it.hash) + ext;
    if (!WriteAllBytesAtomic(BlobDir() + L"\\" + Utf8ToUtf16(name), data, len)) return "";
    return name;
  };

  switch (c.type) {
    case ItemType::Text:
      if (c.text.size() > Item::kTextRamCap) {
        string u8 = Utf16ToUtf8(c.text);
        it.blobFile = writeBlob(".txt", u8.data(), u8.size());
      }
      break;
    case ItemType::Rtf:
      it.blobFile = writeBlob(".rtf", c.rtfBytes.data(), c.rtfBytes.size());
      break;
    case ItemType::Html:
      it.blobFile = writeBlob(".html", c.htmlBytes.data(), c.htmlBytes.size());
      break;
    case ItemType::Files:
      break;
    default:
      return;
  }

  int status = history.Add(std::move(it));
  ALOG("Add status=%d", status);
  if (status < 0) return;
  SchedulePersist();
  PopupRefresh();
  ForgetExpired();
}

void App::ForgetExpired() {
  u64 now = NowMs(), next = 0;
  bool removed = false;
  for (size_t i = 0; i < history.Items().size();) {
    Item& it = history.Items()[i];
    if (it.forgetAt && it.pinned) it.forgetAt = 0;
    if (it.forgetAt && it.forgetAt <= now) {
      history.Remove(it.id);
      removed = true;
      continue;
    }
    if (it.forgetAt && (!next || it.forgetAt < next)) next = it.forgetAt;
    i++;
  }
  if (removed) {
    Storage::DropBackup();
    SchedulePersist();
    PopupRefresh();
  }
  if (next) SetTimer(hwndMain, TIMER_FORGET, (UINT)std::max<u64>(next - now, 1000), nullptr);
  else KillTimer(hwndMain, TIMER_FORGET);
}

void App::QueueMissingThumbs() {

  for (auto& it : history.Items()) {
    if (it.type == ItemType::Image && !it.thumb && !it.thumbPending && !it.imgFile.empty()) {
      it.thumbPending = true;
      auto job = std::make_shared<ImageJob>();
      job->thumbOnly = true;
      job->item.id = it.id;
      job->item.imgFile = it.imgFile;
      job->item.imgJpeg = it.imgJpeg;
      ImagingPost(std::move(job));
    }
  }
}

void App::OnImageReady(void* result) {
  std::unique_ptr<ImageResult> res((ImageResult*)result);
  if (!res) return;
  if (res->thumbOnly) {
    Item* ex = history.Find(res->item.id);
    if (ex) {

      ex->thumbPending = res->item.thumb == nullptr;
      if (!ex->thumb && res->item.thumb) ex->thumb = std::move(res->item.thumb);
      PopupRefresh();
    }
    return;
  }
  Settings& s = Settings::I();
  Item it = std::move(res->item);
  ALOG("OnImageReady: id=%lld img=%s", (long long)it.id, it.imgFile.c_str());
  int status = history.Add(std::move(it));
  if (status >= 0) {
    history.EnforceImageBudget((u64)s.maxImageMB << 20);
    SchedulePersist();
    PopupRefresh();
  }
}

bool App::WriteToClipboard(const Item& it, bool plainText) {

  bool ok = RestoreItemToClipboard(it, hwndMain, plainText);
  if (ok) {
    selfSeq = GetClipboardSequenceNumber();
    lastSelfHash = it.hash;
    lastSelfTs = NowMs();
  }
  return ok;
}

bool App::PasteNow(const Item& it, bool plainText, bool force) {
  if (!WriteToClipboard(it, plainText)) return false;
  HidePopup(true);
  if ((force || Settings::I().autoPaste) && prevWindow && IsWindow(prevWindow)) {
    SetForegroundWindow(prevWindow);
    SetTimer(hwndMain, TIMER_PASTE, 90, nullptr);
  }
  return true;
}

void App::RestoreAndPaste(Item* it, bool plainText) {
  if (!it) return;
  ALOG("RestoreAndPaste: id=%lld type=%d img=%s", (long long)it->id, (int)it->type, it->imgFile.c_str());
  PasteNow(*it, plainText, false);
}

static Item JoinedText(const std::vector<Item*>& items) {
  Item joined;
  for (Item* it : items) {
    if (it->type == ItemType::Image) continue;
    if (!joined.text.empty()) joined.text += L"\r\n";
    joined.text += it->text;
  }
  joined.type = ItemType::Text;
  joined.hash = History::HashText(joined.text);
  joined.size = joined.text.size() * 2;
  return joined;
}

void App::PasteJoined(const std::vector<Item*>& items) {
  Item joined = JoinedText(items);
  if (joined.text.empty()) return;
  PasteNow(joined, false, false);
}

void App::StartPasteQueue(const std::vector<Item*>& items) {
  pasteQueue.clear();
  for (Item* it : items) pasteQueue.push_back(it->id);
  queueStamp = NowMs();
  UpdateTray();
  PasteNextQueued();
}

void App::CancelPasteQueue() {
  pasteQueue.clear();
  UpdateTray();
}

bool App::PasteNextQueued() {
  if (pasteQueue.empty()) return false;
  if (NowMs() - queueStamp > 10ULL * 60 * 1000) {
    CancelPasteQueue();
    return false;
  }
  while (!pasteQueue.empty()) {
    i64 id = pasteQueue.front();
    pasteQueue.erase(pasteQueue.begin());
    Item* it = history.Find(id);
    if (!it) continue;
    queueStamp = NowMs();
    if (!IsWindowVisible(hwndMain)) prevWindow = GetForegroundWindow();
    PasteNow(*it, false, true);
    break;
  }
  UpdateTray();
  return true;
}

void App::AddSnippet(const wstring& text) {
  if (text.empty() || text.size() > Item::kTextRamCap) return;
  Item it;
  it.id = NewItemId();
  it.type = ItemType::Text;
  it.text = text;
  it.textLower = ToLowerW(text);
  it.hash = History::HashText(text);
  it.size = text.size() * 2;
  it.ts = NowMs();
  it.snippet = true;
  it.pinned = true;
  if (Item* ex = history.FindHash(it.hash)) {
    history.SetSnippet(ex->id, true);
  } else {
    history.Add(std::move(it));
  }
  SchedulePersist();
  PopupRefresh();
}

void App::CopyAgain(const Item& it) { WriteToClipboard(it); }

}  // namespace cv
