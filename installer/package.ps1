param(
    [string]$Version
)

$ErrorActionPreference = 'Stop'

function Get-AppRcVersion {
    param([string]$RcPath)
    if (-not (Test-Path -LiteralPath $RcPath)) {
        throw "Version resource file not found: $RcPath"
    }
    $content = Get-Content -LiteralPath $RcPath -Raw
    if ($content -match 'VALUE\s+"ProductVersion"\s*,\s*"([^"]+)"') {
        $raw = $Matches[1].Trim()
        return ($raw -replace '\.0$', '')
    }
    throw "Could not parse ProductVersion from $RcPath"
}

function Find-Iscc {
    $cmd = Get-Command iscc.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $candidates = @(
        if (${env:ProgramFiles(x86)}) { Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe' }
        if ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe' }
        if ($env:ProgramFiles) { Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe' }
    )
    foreach ($path in $candidates) {
        if ($path -and (Test-Path -LiteralPath $path)) {
            return $path
        }
    }
    throw ("Inno Setup 6 compiler (ISCC.exe) was not found. " +
           "Install Inno Setup 6 (e.g. 'winget install JRSoftware.InnoSetup' or 'choco install innosetup') and retry.")
}

$RepoRoot = Split-Path -Parent $PSScriptRoot
$RcPath = Join-Path $RepoRoot 'resources\app.rc'
$RcVersion = Get-AppRcVersion -RcPath $RcPath

if ([string]::IsNullOrWhiteSpace($Version)) {
    $Version = $RcVersion
} elseif ($Version -ne $RcVersion) {
    throw "Requested version '$Version' does not match ProductVersion '$RcVersion' in resources\app.rc."
}

$ExePath = Join-Path $RepoRoot 'ClipVault.exe'
if (-not (Test-Path -LiteralPath $ExePath)) {
    throw "ClipVault.exe not found at '$ExePath'. Build it first (e.g. run build.bat)."
}

$LicensePath = Join-Path $RepoRoot 'LICENSE'
if (-not (Test-Path -LiteralPath $LicensePath)) {
    throw "LICENSE not found at '$LicensePath'."
}

$IssPath = Join-Path $PSScriptRoot 'ClipVault.iss'
$IsccPath = Find-Iscc

$DistDir = Join-Path $RepoRoot 'dist'
if (Test-Path -LiteralPath $DistDir) {
    Remove-Item -LiteralPath $DistDir -Recurse -Force
}
New-Item -ItemType Directory -Path $DistDir -Force | Out-Null

& $IsccPath "/DAppVersion=$Version" $IssPath
if ($LASTEXITCODE -ne 0) {
    throw "ISCC.exe exited with code $LASTEXITCODE."
}

$SetupName = "ClipVault_${Version}_x64-setup.exe"
$SetupPath = Join-Path $DistDir $SetupName
if (-not (Test-Path -LiteralPath $SetupPath)) {
    throw "Expected installer was not produced: $SetupPath"
}

$PortableName = "ClipVault_${Version}_x64-portable.zip"
$PortablePath = Join-Path $DistDir $PortableName
$StagingDir = Join-Path ([System.IO.Path]::GetTempPath()) ("clipvault-portable-" + [guid]::NewGuid().ToString('N'))

try {
    New-Item -ItemType Directory -Path $StagingDir -Force | Out-Null
    Copy-Item -LiteralPath $ExePath -Destination (Join-Path $StagingDir 'ClipVault.exe')
    Copy-Item -LiteralPath $LicensePath -Destination (Join-Path $StagingDir 'LICENSE')

    $PortableTxt = @(
        "ClipVault $Version (Portable)",
        "",
        "Settings and clipboard history are stored in:",
        "  %LOCALAPPDATA%\ClipVault",
        "",
        "To store data in another directory (for example on a USB drive), set the",
        "CLIPVAULT_DATA_DIR environment variable before launching ClipVault.exe:",
        "  set CLIPVAULT_DATA_DIR=.\data",
        "  ClipVault.exe"
    ) -join "`r`n"
    $Utf8NoBom = New-Object System.Text.UTF8Encoding $false
    [System.IO.File]::WriteAllText((Join-Path $StagingDir 'PORTABLE.txt'), $PortableTxt + "`r`n", $Utf8NoBom)

    Compress-Archive -Path (Join-Path $StagingDir '*') -DestinationPath $PortablePath -CompressionLevel Optimal -Force
} finally {
    if (Test-Path -LiteralPath $StagingDir) {
        Remove-Item -LiteralPath $StagingDir -Recurse -Force
    }
}

$Assets = @(
    (Get-Item -LiteralPath $SetupPath),
    (Get-Item -LiteralPath $PortablePath)
)

$SumLines = @()
$Summary = @()
foreach ($Asset in $Assets) {
    $Hash = (Get-FileHash -LiteralPath $Asset.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $SumLines += "$Hash  $($Asset.Name)"
    $Summary += [PSCustomObject]@{
        File      = $Asset.Name
        'Size MB' = [math]::Round($Asset.Length / 1MB, 2)
        SHA256    = $Hash
    }
}

$SumsPath = Join-Path $DistDir 'SHA256SUMS.txt'
$Utf8NoBomOut = New-Object System.Text.UTF8Encoding $false
# LF endings so `sha256sum -c` works on Linux/macOS as well as Windows
[System.IO.File]::WriteAllText($SumsPath, (($SumLines -join "`n") + "`n"), $Utf8NoBomOut)

$SumsItem = Get-Item -LiteralPath $SumsPath
$Summary += [PSCustomObject]@{
    File      = $SumsItem.Name
    'Size MB' = [math]::Round($SumsItem.Length / 1MB, 4)
    SHA256    = (Get-FileHash -LiteralPath $SumsItem.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
}

$Summary | Format-Table -AutoSize
