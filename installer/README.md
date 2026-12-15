# ClipVault Packaging & Releases

## Build locally

1. Install [Inno Setup 6](https://jrsoftware.org/isinfo.php) (`winget install JRSoftware.InnoSetup`).
2. Build `ClipVault.exe` in the repo root: `build.bat`
3. Run the packager from Windows PowerShell:
   `powershell -ExecutionPolicy Bypass -File installer\package.ps1`
4. Outputs in `dist\`: `ClipVault_<ver>_x64-setup.exe`, `ClipVault_<ver>_x64-portable.zip`, and `SHA256SUMS.txt`.

## Cut a release

1. Update `FILEVERSION`, `PRODUCTVERSION`, `FileVersion`, and `ProductVersion` in `resources/app.rc` (`X.Y.Z.0`) and commit.
2. Create and push the tag: `git tag vX.Y.Z` then `git push origin vX.Y.Z`
3. GitHub Actions builds, runs `test_core`, packages assets, and publishes the GitHub release (or run manually via **Actions -> Release -> Run workflow**).
