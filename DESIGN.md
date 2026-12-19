# ClipVault — Design Document

A native Windows clipboard history utility focused on near-zero idle resource usage.
Target: Windows 10 (1607+) / Windows 11. No runtime dependencies; ships as a single exe, a per-user Inno Setup installer, or a portable zip.

---

## 1. Technology stack

| Layer          | Choice                              | Why |
|----------------|-------------------------------------|-----|
| Language       | C++20 (single executable, Win32 subsystem) | Native code; no VM/GC; smallest possible working set; deterministic cleanup via RAII. |
| UI framework   | **Raw Win32 + GDI+ custom painting** (no framework) | Any packaged UI stack (WinUI 3, WPF, Electron, Qt) drags in tens of MB of runtime RAM and a GPU-composited tree that repaints at idle. A hand-painted Win32 popup repaints **only when the user interacts** and costs ~0 otherwise. |
| Rendering      | GDI+ (shapes/images) + GDI `DrawTextW` (text, incl. color emoji via system font fallback) | GDI+ is in-box since XP, needs no extra DLL, supports anti-aliased rounded rects and thumbnails. GDI text gives ClearType + automatic font linking (color emoji works in plain `DrawTextW` on Win 8.1+). |
| Build          | CMake (primary) + `build.bat` (one-shot MSVC or MinGW) | Reproducible; builds with MSVC or MinGW-w64. |
| Libraries linked | `gdi32`, `gdiplus`, `user32`, `shell32`, `comctl32`, `dwmapi`, `advapi32`, `ole32` | All are inbox system DLLs. |

**No third-party dependencies.** Everything links against Windows system libraries.

## 2. Architecture overview

Small modules with mostly one-way dependencies (the UI windows call back into `app`):

```
main.cpp ─► app (orchestrator: monitor, tray, hotkey, timers)
              ├─► capture      (extract formats from the clipboard)
              ├─► imaging      (worker thread: DIB→PNG/JPEG, thumbnails)
              ├─► history      (ordering, dedup, pin, limits, search view)
              ├─► storage      (JSON metadata + blob files, atomic writes)
              ├─► restore      (rebuild clipboard formats from an item)
              ├─► popup        (main history window, custom painted, drag-to-resize)
              ├─► settings_win (settings window, custom painted)
              ├─► tutorial     (first-run walkthrough)
              ├─► winv         (experimental Win+V keyboard hook, Windows-history backup)
              └─► theme        (palette, fonts, DPI/size metrics)
ui_draw.h ──► shared GDI+ helpers for settings_win and tutorial
settings ──► util (JSON, UTF-8/16, hashing, atomic file IO)
```

All state lives on the UI thread. Exactly **one** worker thread exists, used only for
image encode/thumbnail work that could take >50 ms (see §6).

## 3. Clipboard monitoring approach (event-driven, zero polling)

* `AddClipboardFormatListener(hwndMain)` → the OS posts `WM_CLIPBOARDUPDATE` **only when
  the clipboard content changes**. There is no polling loop, no timer, no background scan.
  Idle CPU is literally zero (the thread sits in `GetMessage`).
* While the app itself restores an item, a re-entrancy guard (`g_selfWrite` counter +
  timestamp/hash check) prevents capturing our own writes.
* **Pause monitoring** removes the listener entirely (`RemoveClipboardFormatListener`),
  so not even the message arrives.
* Persistence is debounced: changes set a 1.5 s `WM_TIMER`; only the timer tick writes to
  disk. Rapid copy bursts produce **one** disk write.

## 4. Clipboard format handling strategy

Priority when several formats are present (first match wins):

1. **Image** — `CF_DIBV5`/`CF_DIB`/`PNG` registered format → stored as PNG (or JPEG when
   opaque and PNG > 2 MB, for disk economy).
2. **RTF + text** — `Rich Text Format` stored raw; plain text kept for preview/search.
3. **HTML + text** — `HTML Format` stored raw.
4. **Plain/Unicode text** — `CF_UNICODETEXT`; UTF-16 preserved exactly (emoji, astral
   characters such as 𝓗𝓮𝓵𝓵𝓸, Ｆｕｌｌｗｉｄｔｈ, combining marks — nothing is normalized).
5. **Files** — `CF_HDROP` (file list).

Nothing is flattened to plain text: restore puts back **every captured format**
(e.g. RTF item → `CF_UNICODETEXT` + `Rich Text Format`; image → `CF_DIBV5` + `CF_DIB` +
`PNG`). Duplicates are detected by a 64-bit FNV-1a hash of the canonical content.

## 5. Memory optimization strategy

* Text: at most the first **64 K chars** stay in RAM (preview + search); the full text
  (capped at 4 MB) goes to a blob file and is loaded only on restore.
* Images: the raw DIB exists **transiently** during capture, is encoded to a file on the
  worker thread, and released. Only a **96 px thumbnail** (~37 KB) is kept per item.
* Thumbnails are generated once per item, off the UI thread, delivered via `PostMessage`.
* No global image cache; deleting an item frees its thumbnail immediately (RAII).
* Blob files are content-hashed → identical copies share one file; reference-counted GC
  deletes blobs when no item references them.
* History is bounded (`maxItems`, default **100** unpinned, plus pinned; image budget
  default 200 MB, pruned oldest-first).

## 6. Threading model

* **UI thread**: everything, including clipboard capture (memcpy-speed byte copies while
  the clipboard is open — closed immediately).
* **One worker thread** (`imaging`): PNG/JPEG encoding + thumbnail generation for image
  captures (a 4K screenshot encode can take 100–500 ms — too long for the UI thread).
  Job queue (`mutex` + `condition_variable` + `deque`), results posted back with
  `PostMessage`. No thread-per-operation, no polling.
* Image items appear in the list a few hundred ms after copying (after encode), text
  items are instant.

## 7. Persistence strategy

`%LOCALAPPDATA%\ClipVault\`:

```
config.json   settings (tiny, written immediately when a setting changes)
items.json    metadata for all items (text previews, hashes, paths, flags)
blobs\        content-addressed payloads: {hash}.png/.jpg/.rtf/.html/.txt
```

* Metadata (small JSON) is kept **separate** from binary blobs, per spec.
* Writes: debounced (1.5 s), atomic (`*.tmp` → `MoveFileEx(REPLACE_EXISTING|WRITE_THROUGH)`,
  `FlushFileBuffers` before rename).
* Persistence can be disabled entirely ("Save history between restarts") — items then
  live in RAM only and `items.json` is neither read nor written.
* Corruption handling: if `items.json` fails to parse it is renamed
  `items.json.corrupt.<tick>` and history starts empty. Blobs missing on disk are
  tolerated (item previews degrade gracefully).
* "Clear history on exit", "Clear all", "Clear unpinned", per-item delete, and
  day-based auto-cleanup are all supported.

## 8. UI framework choice & justification

A single borderless popup (like Win+V): DWM rounded corners, per-monitor-v2 DPI awareness,
custom-painted virtual list (only visible rows are drawn, clipped to the list area so a
partial row never bleeds into the footer), overlay scrollbar, rectangular type filter chips
(All/Text/Images/Pinned), pinned section separator, search box (native EDIT control → free
IME/CJK support) with a clear button, compact app header (name, monitoring status, settings,
close), footer (shortcut hint + `visible/total` counter), keyboard model
(↑/↓/Enter/Del/Ctrl+P/Esc), row hover actions (pin/delete), context menu, tray icon.
**Why not WinUI/WPF/Electron:** see §1 — this keeps idle RAM at a few MB and idle GPU/CPU
at zero, which is the point of the app.

Global hotkey: `RegisterHotKey` (default **Ctrl+Shift+V**; fully configurable in Settings;
Win+V cannot be registered because the shell owns it; an opt-in, experimental keyboard hook
in `winv.cpp` can answer it instead, see §10). Selecting an item writes the formats back to the clipboard, hides the popup,
restores focus to the previous window and (optionally) sends Ctrl+V. If restoration fails
(missing blob / locked clipboard) the popup stays open and the clipboard is left untouched —
no auto-paste of stale data.

## 8a. Design system

The visual identity lives in `theme.h`/`theme.cpp` — the complete palette is centralized
there; rendering code never hardcodes colors. It follows the starter tokens from
<https://griffinwooldridge.com/guide> (v1.0), adapted to a native Win32 app:

- **Principles:** one accent, used only for primary actions and the current selection;
  borders instead of shadows; no gradients, glow or entrance animation; no cards inside
  cards; color is never the only signal (status is words: "Live" / "Paused").
- **Geometry:** radius 6 DIP for controls (`UiCtx::rad`), 12 DIP for cards/panels
  (`radCard`); everything else sits on a 4 DIP grid (rows 52/64, header 44, search 40,
  chips/footer 32, padding 12, popup 440 x 560).
- **Typography:** one family, Segoe UI (Inter is not installed on Windows; embedding it would
  add ~300 KB), two weights only (400 / 600): 15 px body (`hUi`, `hUiBold`) and 13 px
  metadata (`hUiSmall`) — the guide's `text-sm` / `text-xs`. Icons: Segoe Fluent Icons /
  MDL2 Assets. No monospace.
- **Dark:** bg `#0F1216`, surface `#171B21`, text `#E8EBEF`, text-dim `#9AA4B0`, border
  `#262C34`, accent `#3B9BE6` with accent-text `#0B1420`, danger `#F07178` (the guide gives
  no dark danger; this passes 4.5:1).
- **Light:** bg `#FFFFFF`, surface `#F6F7F8`, text `#111418`, text-dim `#5C6570`, border
  `#E1E4E8`, danger `#C62828`, accent-text `#FFFFFF`. **Deviation:** accent is `#0B6CB5`, not
  the guide's `#0D7FD0`, which is only 4.2:1 on white (3.9:1 on the surface) and so fails
  the guide's own 4.5:1 rule for labels.
- **Derived roles** (not in the guide): hover (`#1D232B` / `#EDEFF2`), selected fill (the
  surface tinted toward the accent: `#1F2A38` / `#E6F0F9`), scrollbar thumb.
- **Contrast:** text, text-dim, accent, danger and placeholder are all >= 4.5:1 on the
  background, surface, hover and selected fills, in both themes (`testThemeContrast`).
  The dimmest text is `textDim`; there is no separate "muted" color.
- **Focus:** the search field (always focused while the popup is open), the selected row
  and keyboard-focused buttons draw a 2 px accent ring.
- **Settings surfaces:** the everyday toggles (Pause monitoring, Paste on Enter, Start with
  Windows) are checkmarks in the tray menu. The Settings window is one short column: shortcut,
  start with Windows, paste on Enter, remember history after restart, theme swatches, an
  "apps to ignore" list and Clear history. Everything else (history size, image budget,
  duplicate handling, auto-clean, row density, image preview, tray icon, start hidden, clear on
  exit) keeps a sensible default and lives in `config.json` ("Open settings file"). Changes
  apply immediately through `App::CommitSettings()` — there is no Save button. All controls
  are keyboard operable (Tab, arrows, Space/Enter) and show the 2 px focus ring only for
  keyboard focus.
- **Popup source layout:** `popup.cpp` holds the window, keyboard input and layout;
  `popup_mouse.cpp` the mouse handling (clicks, hover, resize, right-click menu); `popup_paint.cpp`
  the drawing and hit testing; `popup_preview.cpp` the hover preview (image, or the full text of a
  long item; `Tab` toggles it); `popup_internal.h` is the small shared header between them.
- **Settings source layout:** `settings_window.cpp` is the window and input; `settings_layout.cpp`
  builds the list of controls; `settings_paint.cpp` draws them; `settings_actions.cpp` has the
  export, import and ignored-apps helpers; `settings_internal.h` is the shared header.
- **App source layout:** `app.cpp` is startup, tray and the message loop; `app_clipboard.cpp`
  capture and paste; `app_update.cpp` the update check and install.
- **Search:** `search.cpp` splits the query into words; every word must be in the item's text or
  source app name. Only when nothing matches exactly does a second pass allow one typo per word
  (Sellers approximate substring search, words of four letters or more).
- **Hidden rows:** card numbers (Luhn) and well-known key formats are drawn as dots in the list
  (`LooksSensitive(text, false)`); pasting still works. The optional forget-after-a-minute setting
  uses the broader check.
- **Backup:** `backup.cpp` writes a `.cvbackup` file (magic `CVBACKU1`, then name/size/bytes
  entries: `items.json` and the blobs it names). Import accepts only those names, caps sizes,
  never alters existing items and adds items whose content hash is new.
- **First-run tutorial:** `tutorial.cpp` shows four short pages once on the first launch
  (what it keeps, the shortcut, Enter to paste, pinning + privacy). Every page has a visible
  *Skip tutorial* button; Esc and the close button also skip. It can be replayed from
  Settings -> How it works.
- **Accent themes (Rose is the default):** Rose, Sage, Lavender, Sky and Apricot share one
  recipe — warm/neutral charcoal layers, neutral borders, hover as a neutral lift, the
  selected row as the surface tinted 15% toward the accent with a thin softened ring, and the
  accent reserved for active states (chips, switches, focus, the pinned icon). Rose is
  `#D99BB5` on bg `#1C191B` / surface `#252124` / selected `#40333A`, text `#F2EBEE`,
  text-dim `#B8ABB1`, danger `#F4837A`. The palettes live in one table in `theme.cpp`; every
  one is held to the same 4.5:1 contrast tests as Dark and Light. They use `Theme::ringW = 1`
  (Dark and Light keep 2 px rings).
- **Themes:** Rose (first-launch default), Sage, Lavender, Sky, Apricot, Dark, Light, and
  "Match Windows" (System). System follows the OS apps-theme
  toggle; switching is immediate (`UiCtx::ApplyDpi` rebuilds fonts+palette; WM_SETTINGCHANGE
  "ImmersiveColorSet" and WM_DPICHANGED propagate to every window, no restart).
- **Density:** compact (default, 52 DIP rows) and comfortable (64 DIP) via the Compact
  setting.

## 8b. Environment hooks

- `CLIPVAULT_DATA_DIR` — redirects the data root (hermetic tests, portable installs).
- `CLIPVAULT_DEBUG=1` — opt-in event logging to `<data dir>\app.log` (event flags and ids
  only; clipboard content is never logged).

**Branding:** the app icon (exe/tray/title bars) is generated by `tools/gen_icon.cpp` in the
design-guide palette and written to `resources/app.ico`. The CMake `icon_touch` stamp
target forces a resource recompile whenever the icon changes (the Ninja RC step tracks no
windres include deps). The settings window tints its DWM caption/border/text with the active
theme (Windows 11; standard caption on Windows 10).

## 8c. Configuration migration

`config.json` from older builds loads with these rules (no history or blob is touched):

* Known keys load as-is; unknown keys (e.g. the legacy `checkUpdatesOnStartup`, which has no
  effect — updates are only ever checked when the user asks) are **preserved byte-faithfully** and written back
  on every save. Nothing in a user's config is silently dropped.
* A config file without an explicit `firstRun` key belongs to an existing user: the
  the first-run tutorial does not replay after an upgrade.
* Keys absent from an old config fall back to current defaults (Rose theme, compact rows)
  — that is a design default, not a lost setting.
* A malformed or unparsable config is ignored (defaults apply); the file itself is not
  deleted or rewritten until the user saves settings.
* Regressed by `test_core::testConfigMigration` (legacy keys, preservation, malformed input).

## 9. Security / privacy

* **Networking is limited to "Check for updates"** (`update.cpp`, WinHTTP). It runs only when
  the user clicks it (tray menu or Settings), talks to github.com over HTTPS and sends no
  clipboard data or identifiers. Nothing is checked in the background. History and settings
  never leave the PC; there is no telemetry and there are no accounts.
* **Daily check (opt-in):** with `autoUpdateCheck` on, the same check runs at startup and every
  six hours if the last success is over a day old. It never shows a dialog; a found update only
  changes the tray tooltip and menu text and the Settings footer. Off by default.
* **Updating:** the check reads the redirect of `/releases/latest` to learn the newest tag.
  If it is newer, the user is asked; on yes the setup exe and `SHA256SUMS.txt` are downloaded
  from that release, the exe's SHA-256 must match, and only then is it run silently
  (`/VERYSILENT /CURRENTUSER /relaunch=1`). A portable copy is only pointed at the download
  page. The checksum file comes from the same release, so this guards against corrupted
  downloads, not against someone who controls the release itself; the binaries are unsigned.
* Password-manager caveat, honestly: content itself cannot be classified as "sensitive"
  with any reliability. What *is* realistic: the clipboard **source process** is known at
  capture time (`GetClipboardOwner` → process name), so ClipVault supports an
  **application exclusion list** (e.g. add `KeePass.exe`, `1Password.exe`) — nothing copied
  from those apps is recorded. Excluded apps are also enforced before any disk write.
* Sensitivity controls: per-item delete, Clear unpinned, Clear all, Clear-on-exit,
  Pause monitoring, disable persistence.

## 10. Windows-specific limitations (documented, by design)

* Apps using **delayed rendering** can make `GetClipboardData` block briefly while they
  render; a hung clipboard owner can block `OpenClipboard` — handled with a bounded
  retry loop, never crashes, and failure simply skips the item.
* **Win+V** is owned by the OS clipboard history: `RegisterHotKey` fails with
  `ERROR_HOTKEY_ALREADY_REGISTERED` even when that history is switched off. The default
  hotkey is therefore Ctrl+Shift+V (configurable). The optional "Open ClipVault with Win+V"
  setting installs a `WH_KEYBOARD_LL` hook that swallows plain Win+V, opens the popup and
  injects an unassigned key (VK 0xE8, tagged with a marker the hook ignores) so releasing
  the Win key does not open the Start menu. The hook exists only while the setting is on.
  A second setting can switch off Windows' own history (`HKCU\Software\Microsoft\Clipboard\EnableClipboardHistory`) after saving a restorable `.reg` backup; the installer restores
  it on uninstall. The hook's decision logic and the backup/restore are unit-tested; it is
  labelled experimental because it has not been exercised on every Windows build.
* Windows does not deliver clipboard-change notifications with the source window for
  *some* apps (owner is NULL) — the source app shows as empty then.
* Image restore targets 32-bit BGRA DIBs; extremely old 16-color clipboard payloads are
  normalized through GDI at capture time.
* Elevated (admin) apps' clipboards are captured fine, but ClipVault cannot send Ctrl+V
  into an elevated window when running unelevated (UIPI) — the content is still placed
  on the clipboard for manual paste.

## Project layout

```
CMakeLists.txt  build.bat  README.md  DESIGN.md  LICENSE
resources/  app.rc  app.manifest  manifest_only.rc  app.ico (generated by tools/gen_icon)
tools/      gen_icon.cpp (ICO generator, no external deps)
src/        main.cpp app.{h,cpp} capture.{h,cpp} restore.{h,cpp} imaging.{h,cpp}
            history.{h,cpp} storage.{h,cpp} settings.{h,cpp} theme.{h,cpp}
            util.{h,cpp} popup*.cpp settings_*.cpp app_*.cpp tutorial.{h,cpp}
            winv.{h,cpp} ui_draw.h
tests/      test_core.cpp (unit tests: GC, DIB bounds, history, storage, config, JSON, themes, Win+V)
installer/  ClipVault.iss (Inno Setup), package.ps1 (setup + portable zip + checksums)
.github/    workflows/release.yml (build, test, publish a release on a v*.*.* tag)
scripts/    test.ps1 (smoke test on a throwaway data folder), sta_image.ps1, sta_rtf.ps1
```
