# 📋 ClipVault

A lightweight, **native Windows clipboard manager** focused on speed, privacy, and minimal system resource usage. ClipVault sits silently in your system tray, remembers everything you copy, and brings it back with a single keystroke — in a clean, blocky, technical visual language.

![popup](screenshots/popup.png)

## ✨ Technologies

- C++20 — pure Win32, no frameworks
- Event-driven clipboard notifications (`AddClipboardFormatListener`, zero polling)
- GDI+ custom-rendered UI (Blocky Phosphor design system)
- CMake + MSVC or MinGW-w64

## 🚀 Features

- Global hotkey (default `Ctrl+Shift+V`, fully configurable) opens a fast history popup
- Text, rich text (RTF), HTML, emojis, fancy Unicode (𝓗𝓮𝓵𝓵𝓸, Ｆｕｌｌｗｉｄｔｈ), images and copied files
- Original clipboard formats are preserved — restoring an item puts the real RTF / image / file data back on the clipboard, not just plain text
- **Pin** the entries you use often — pinned items never age out
- **Search** as you type, plus rectangular filter chips (All / Text / Images / Pinned)
- History persists across restarts (optional)
- Duplicate detection — copying the same thing again just moves it to the top
- Large hover preview for image entries (1.5 s dwell, toggleable) — full-desktop screenshots scale to your work area, never out of bounds; right-click an image for **Open in Photos**, **Open with…** (system app picker) or **Open file location**
- **Blocky Phosphor UI** — Phosphor Dark (default) and Phosphor Light themes, compact/comfortable density, monospaced technical metadata, immediate theme switching (no restart)
- System tray integration: open, pause monitoring, clear history, start with Windows
- Clear-all confirmation, restoration failures keep the popup open (no silent paste of stale data)

## ⚡ Performance

ClipVault is built to sit in the tray all day without you noticing:

- **0% CPU while idle** — event-driven, no polling, no background scanning (measured: 0 ms CPU over a 60 s idle window)
- **Low, fixed memory footprint** — text previews are capped, images are stored on disk and only small thumbnails stay in RAM (measured: ~12–28 MB working set from empty to image-heavy)
- **~1 MB executable** — statically linked, no runtime dependencies, no installer
- Disk writes are debounced and deduplicated — identical copies share one file, huge screenshots are compressed automatically

## 🔒 Privacy

Everything stays on your machine. ClipVault contains **no networking code at all** — no telemetry, no accounts, no cloud. You can pause monitoring at any time, delete individual entries, clear history (unpinned or all), disable persistence, and exclude specific apps (like your password manager) from ever being recorded. Exclusions are enforced before content reaches history or disk.

Optional diagnostics: set `CLIPVAULT_DEBUG=1` to append event flags (never clipboard content) to `app.log` in the data folder. It is off by default.

## 🛠️ Building

**Prerequisites:** Windows 10 (1607+) or 11, plus one of:

- Visual Studio Build Tools with the C++ workload, or
- MinGW-w64 (GCC) with `g++` and `windres` on PATH

1. Clone the repository
2. Run `build.bat` — it auto-detects MSVC or MinGW, generates the icon, and produces `ClipVault.exe`

   ```bat
   build.bat
   ```

   or with CMake:

   ```bat
   cmake -S . -B build
   cmake --build build
   ```

3. Run `ClipVault.exe` — it lives in the tray. Press `Ctrl+Shift+V` to open your history.

**Tests:** `cmake --build build --target test_core && build\test_core.exe` runs the deterministic
regression suite (blob GC, DIB bounds safety, history edge cases, storage round-trip and corruption
quarantine, exclusion matching, JSON parser). Tests run against a hermetic temp data dir
(`CLIPVAULT_DATA_DIR` override) and never touch your real history.

## ⌨️ Shortcuts

| Key | Action |
|-----|--------|
| `Ctrl+Shift+V` | Open / close history (configurable) |
| `↑` / `↓` | Select an entry |
| `Enter` | Paste it back (writes to clipboard + sends Ctrl+V) |
| `Ctrl+P` | Pin / unpin |
| `Del` | Delete entry |
| `Esc` | Close |

## 🖼️ Settings

![settings](screenshots/settings.png)

Sections: General, Appearance, History & Storage (incl. image storage budget), Privacy, About.
"Clear all" asks for confirmation. Theme switches apply immediately to every open window.

## 📝 Notes

- **Testing Unicode:** don't type test strings into a PowerShell console — its codepage can mangle fullwidth/astral characters *before* they reach the clipboard. Copy from a real app (browser, Notepad) and paste back into Notepad to verify.
- Emoji render as monochrome outlines in the list (a GDI limitation); the underlying codepoints are preserved exactly and paste correctly into modern apps.

## 📄 License

MIT — see [LICENSE](LICENSE).
