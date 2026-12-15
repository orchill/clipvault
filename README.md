# 📋 ClipVault

A lightweight, **native Windows clipboard manager**. ClipVault sits in your system tray, remembers everything you copy, and brings it back with a single keystroke.

![popup](screenshots/popup.png)

## Install

Download from the [Releases](https://github.com/orchill/clipvault/releases) page:

- **`ClipVault_<version>_x64-setup.exe`** (recommended) — installs for your user only, no admin prompt, into a single folder (`%LOCALAPPDATA%\Programs\ClipVault`). Uninstall from Windows Settings → Apps; your clipboard history is kept unless you choose to delete it.
- **`ClipVault_<version>_x64-portable.zip`** — unzip anywhere and run `ClipVault.exe`.
- `SHA256SUMS.txt` — checksums for both downloads.

The executables are not code-signed yet, so Windows SmartScreen may show a warning the first time you run them.

## How it works

1. Copy anything, from anywhere — ClipVault records it in the background.
2. Press `Ctrl+Shift+V` (configurable) to open your history.
3. Search or filter, then press `Enter` to paste the entry back.

## Features

- **Full history** of text, rich text (RTF), HTML, emojis, fancy Unicode, images and copied files
- **Format-preserving restore** — an image goes back as an image, RTF as RTF, files as a file list
- **Search as you type** plus filters: All / Text / Images / Pinned
- **Pin** the entries you use often — pinned items never age out
- **Duplicate handling** — copying the same thing again moves it to the top
- **Large image preview** on hover, with *Open in Photos* / *Open with…* / *Open file location*
- **Simple and easy to start** — a short skippable tutorial on first launch, a handful of settings, and eight themes (Rose by default; Sage, Lavender, Sky, Apricot, Dark, Light, or match Windows) with 4.5:1 text contrast
- **System tray** integration: open, pause monitoring, clear history, start with Windows

## Privacy

Everything stays on your machine. ClipVault contains **no networking code at all** — no telemetry, no accounts, no cloud. You can pause monitoring, delete entries, clear history, disable persistence, and exclude specific apps (like a password manager) from ever being recorded.

## Performance

- **0% CPU while idle** — event-driven, no polling, no background scanning
- **Low, fixed memory** — text previews are capped, images live on disk, only small thumbnails stay in RAM
- **~1 MB executable** — statically linked, no runtime dependencies, no installer
- Disk writes are debounced and deduplicated — identical copies share one file

## Building

You need Windows 10 (1607+) or 11, and either Visual Studio Build Tools (C++ workload) or MinGW-w64 (`g++` + `windres` on PATH).

```bat
build.bat
```

or with CMake:

```bat
cmake -S . -B build
cmake --build build
```

Run `ClipVault.exe` — it lives in the tray. Press `Ctrl+Shift+V` to open your history.

Run the test suite (never touches your real history):

```bat
cmake --build build --target test_core
build\test_core.exe
```

## Shortcuts

| Key | Action |
|-----|--------|
| `Ctrl+Shift+V` | Open / close history |
| `↑` / `↓` | Select an entry |
| `Enter` | Paste it back |
| `Ctrl+P` | Pin / unpin |
| `Del` | Delete entry |
| `Esc` | Close |

## Settings

![settings](screenshots/settings.png)

Theme, density, hotkey, history limits, image storage budget, app exclusions and more — organized into General, Appearance, History & Storage, Privacy and About.

## Notes

- Don't type test strings into a PowerShell console to check Unicode — its codepage can mangle the characters *before* they reach the clipboard. Copy from a real app and paste back into Notepad.
- Emoji render as monochrome outlines in the list (a GDI limitation); the underlying characters are preserved exactly and paste correctly.

## License

MIT — see [LICENSE](LICENSE).
