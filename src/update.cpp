#include "update.h"
#include "version.h"

#include <winhttp.h>
#include <wincrypt.h>

#include <atomic>
#include <thread>

namespace cv {

namespace {

constexpr wchar_t kHost[] = L"github.com";
constexpr wchar_t kRepoPath[] = L"/orchill/clipvault/releases";
constexpr size_t kMaxSetupBytes = 64u << 20;  // the installer is about 2 MB
constexpr size_t kMaxSumsBytes = 16u << 10;

std::atomic<bool> g_busy{false};

struct Session {
  HINTERNET ses = nullptr, con = nullptr;
  Session() {
    ses = WinHttpOpen(L"ClipVault-update", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!ses) return;
    WinHttpSetTimeouts(ses, 10000, 10000, 20000, 30000);
    DWORD proto = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(ses, WINHTTP_OPTION_SECURE_PROTOCOLS, &proto, sizeof(proto));
    con = WinHttpConnect(ses, kHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
  }
  ~Session() {
    if (con) WinHttpCloseHandle(con);
    if (ses) WinHttpCloseHandle(ses);
  }
  bool ok() const { return ses && con; }
};

// GET `path` on github.com over HTTPS. With followRedirects=false the answer is the
// redirect itself and its Location header lands in `location`.
bool Get(Session& s, const wstring& path, bool followRedirects, size_t maxBytes,
         std::vector<u8>& body, DWORD& status, wstring& location) {
  body.clear();
  location.clear();
  HINTERNET rq = WinHttpOpenRequest(s.con, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
  if (!rq) return false;
  bool ok = false;
  if (!followRedirects) {
    DWORD off = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(rq, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off));
  }
  if (WinHttpSendRequest(rq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
      WinHttpReceiveResponse(rq, nullptr)) {
    DWORD sz = sizeof(status);
    WinHttpQueryHeaders(rq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
    if (!followRedirects) {
      wchar_t loc[1024];
      DWORD ls = sizeof(loc);
      if (WinHttpQueryHeaders(rq, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &ls,
                              WINHTTP_NO_HEADER_INDEX))
        location = loc;
    }
    ok = true;
    for (;;) {
      DWORD avail = 0;
      if (!WinHttpQueryDataAvailable(rq, &avail)) { ok = false; break; }
      if (!avail) break;
      if (body.size() + avail > maxBytes) { ok = false; break; }
      size_t at = body.size();
      body.resize(at + avail);
      DWORD got = 0;
      if (!WinHttpReadData(rq, body.data() + at, avail, &got)) { ok = false; break; }
      body.resize(at + got);
    }
  }
  WinHttpCloseHandle(rq);
  return ok;
}

wstring Pending(const wstring& name) {
  wchar_t tmp[MAX_PATH];
  DWORD n = GetTempPathW(MAX_PATH, tmp);
  wstring dir = (n && n < MAX_PATH ? wstring(tmp) : L".\\") + L"ClipVaultUpdate";
  CreateDirectoryW(dir.c_str(), nullptr);
  return dir + L"\\" + name;
}

void CheckThread(HWND notify, UINT msg) {
  auto* r = new UpdateCheckResult();
  Session s;
  std::vector<u8> body;
  DWORD status = 0;
  wstring loc;
  if (!s.ok() || !Get(s, wstring(kRepoPath) + L"/latest", false, 1 << 16, body, status, loc) ||
      (status != 301 && status != 302 && status != 303 && status != 307 && status != 308)) {
    r->error = L"Couldn't reach GitHub. Check your internet connection and try again.";
  } else {
    size_t p = loc.rfind(L"/tag/");
    wstring tag = p == wstring::npos ? L"" : loc.substr(p + 5);
    int v[3];
    if (!ParseVersionTag(tag, v)) {
      r->error = L"GitHub's answer wasn't what ClipVault expected.";
    } else {
      r->latest = tag.substr(1);
      r->kind = IsNewerVersion(tag, CV_VERSION) ? UpdateCheckResult::Available : UpdateCheckResult::UpToDate;
    }
  }
  g_busy = false;
  if (!PostMessageW(notify, msg, 0, (LPARAM)r)) delete r;
}

void DownloadThread(HWND notify, UINT msg, wstring version) {
  auto* r = new UpdateDownloadResult();
  int v[3];
  if (!ParseVersionTag(L"v" + version, v)) {
    r->error = L"Bad version.";
  } else {
    wstring tag = L"v" + version;
    wstring base = wstring(kRepoPath) + L"/download/" + tag + L"/";
    wstring setupName = L"ClipVault_" + version + L"_x64-setup.exe";
    Session s;
    std::vector<u8> setup, sums;
    DWORD st1 = 0, st2 = 0;
    wstring ignore;
    if (!s.ok() || !Get(s, base + L"SHA256SUMS.txt", true, kMaxSumsBytes, sums, st2, ignore) || st2 != 200 ||
        !Get(s, base + setupName, true, kMaxSetupBytes, setup, st1, ignore) || st1 != 200) {
      r->error = L"The download didn't finish. Check your internet connection and try again.";
    } else {
      std::string want;
      if (!FindChecksum(std::string((const char*)sums.data(), sums.size()), Utf16ToUtf8(setupName), want) ||
          Sha256Hex(setup.data(), setup.size()) != want) {
        r->error = L"The downloaded file didn't match its checksum, so it was not used.";
      } else {
        wstring path = Pending(setupName);
        if (WriteAllBytesAtomic(path, setup.data(), setup.size())) {
          r->ok = true;
          r->installerPath = path;
        } else {
          r->error = L"Couldn't save the update to the temp folder.";
        }
      }
    }
  }
  g_busy = false;
  if (!PostMessageW(notify, msg, 0, (LPARAM)r)) delete r;
}

}  // namespace

// ---------------------------------------------------------------- public

bool UpdateCheckStart(HWND notify, UINT checkedMsg) {
  if (g_busy.exchange(true)) return false;
  try {
    std::thread(CheckThread, notify, checkedMsg).detach();
  } catch (...) {
    g_busy = false;
    return false;
  }
  return true;
}

void UpdateDownloadStart(HWND notify, UINT readyMsg, const wstring& version) {
  if (g_busy.exchange(true)) return;
  try {
    std::thread(DownloadThread, notify, readyMsg, version).detach();
  } catch (...) {
    g_busy = false;
  }
}

void UpdateCleanup() {
  wstring dir = Pending(L"");
  dir.pop_back();  // drop the trailing backslash
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
  } while (FindNextFileW(h, &fd));
  FindClose(h);
  RemoveDirectoryW(dir.c_str());
}

bool RunningFromInstaller() {
  wchar_t path[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
  if (!n || n >= MAX_PATH) return false;
  wstring dir(path);
  dir.resize(dir.find_last_of(L'\\') == wstring::npos ? 0 : dir.find_last_of(L'\\'));
  return FileExistsW(dir + L"\\unins000.exe");
}

// ---------------------------------------------------------------- pure helpers

bool ParseVersionTag(const wstring& tag, int out[3]) {
  if (tag.size() < 6 || tag.size() > 16 || tag[0] != L'v') return false;
  int part = 0, digits = 0;
  long val = 0;
  out[0] = out[1] = out[2] = 0;
  for (size_t i = 1; i <= tag.size(); i++) {
    wchar_t c = i < tag.size() ? tag[i] : L'\0';
    if (c >= L'0' && c <= L'9') {
      val = val * 10 + (c - L'0');
      if (++digits > 4) return false;
    } else if (c == L'.' || c == L'\0') {
      if (!digits || part > 2) return false;
      out[part++] = (int)val;
      val = 0;
      digits = 0;
      if (c == L'\0') break;
    } else {
      return false;
    }
  }
  return part == 3;
}

bool IsNewerVersion(const wstring& latest, const wstring& current) {
  int a[3], b[3];
  wstring l = latest[0] == L'v' ? latest : L"v" + latest;
  wstring c = current[0] == L'v' ? current : L"v" + current;
  if (!ParseVersionTag(l, a) || !ParseVersionTag(c, b)) return false;
  for (int i = 0; i < 3; i++)
    if (a[i] != b[i]) return a[i] > b[i];
  return false;
}

bool FindChecksum(const std::string& sums, const std::string& fileName, std::string& hexOut) {
  size_t pos = 0;
  while (pos < sums.size()) {
    size_t nl = sums.find('\n', pos);
    if (nl == std::string::npos) nl = sums.size();
    std::string line = sums.substr(pos, nl - pos);
    pos = nl + 1;
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.size() < 66) continue;
    std::string hash = line.substr(0, 64);
    size_t nameAt = line.find_first_not_of(" *", 64);
    if (nameAt == std::string::npos || line[64] != ' ') continue;
    if (line.substr(nameAt) != fileName) continue;
    for (char& ch : hash) {
      if (ch >= 'A' && ch <= 'F') ch = (char)(ch - 'A' + 'a');
      if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
    }
    hexOut = hash;
    return true;
  }
  return false;
}

std::string Sha256Hex(const void* data, size_t len) {
  std::string out;
  HCRYPTPROV prov = 0;
  HCRYPTHASH h = 0;
  if (!CryptAcquireContextW(&prov, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return out;
  if (CryptCreateHash(prov, CALG_SHA_256, 0, 0, &h)) {
    const BYTE* p = (const BYTE*)data;
    bool ok = true;
    while (ok && len) {
      DWORD chunk = len > (1u << 24) ? (1u << 24) : (DWORD)len;
      ok = CryptHashData(h, p, chunk, 0) != 0;
      p += chunk;
      len -= chunk;
    }
    BYTE d[32];
    DWORD dl = sizeof(d);
    if (ok && CryptGetHashParam(h, HP_HASHVAL, d, &dl, 0) && dl == 32) {
      static const char* hex = "0123456789abcdef";
      for (BYTE b : d) {
        out += hex[b >> 4];
        out += hex[b & 15];
      }
    }
    CryptDestroyHash(h);
  }
  CryptReleaseContext(prov, 0);
  return out;
}

}  // namespace cv
