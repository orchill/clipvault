#ifndef AppVersion
  #error "AppVersion must be defined on the command line, e.g. /DAppVersion=1.5.0"
#endif

[Setup]
AppId={{2597A60B-D553-457E-87BD-A76D5EE4638A}
AppName=ClipVault
AppVersion={#AppVersion}
AppVerName=ClipVault {#AppVersion}
AppPublisher=ClipVault
AppPublisherURL=https://github.com/orchill/clipvault
AppSupportURL=https://github.com/orchill/clipvault
AppUpdatesURL=https://github.com/orchill/clipvault
DefaultDirName={autopf}\ClipVault
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=ClipVault_{#AppVersion}_x64-setup
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\ClipVault.exe
UninstallDisplayName=ClipVault
Compression=lzma2/ultra
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
AppMutex=Local\ClipVault.SingleInstance
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#AppVersion}.0
VersionInfoProductVersion={#AppVersion}.0
VersionInfoCompany=ClipVault
VersionInfoProductName=ClipVault
VersionInfoDescription=ClipVault Setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Start ClipVault when Windows starts"; GroupDescription: "Additional options:"
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional options:"; Flags: unchecked

[Files]
Source: "..\ClipVault.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\ClipVault"; Filename: "{app}\ClipVault.exe"
Name: "{autodesktop}\ClipVault"; Filename: "{app}\ClipVault.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "ClipVault"; ValueData: """{app}\ClipVault.exe"" /background"; Tasks: autostart; Flags: uninsdeletevalue

[Run]
Filename: "{app}\ClipVault.exe"; Description: "Launch ClipVault"; Flags: nowait postinstall skipifsilent runasoriginaluser
; "Check for updates" runs this setup silently with /relaunch=1 and expects ClipVault to come back
Filename: "{app}\ClipVault.exe"; Parameters: "/background"; Flags: nowait runasoriginaluser; Check: RelaunchRequested

[Code]
function RelaunchRequested: Boolean;
begin
  Result := ExpandConstant('{param:relaunch|0}') = '1';
end;

procedure CloseRunningClipVault;
var
  Wnd: HWND;
  I: Integer;
begin
  Wnd := FindWindowByClassName('ClipVaultPopup');
  if Wnd <> 0 then
  begin
    PostMessage(Wnd, $0010, 0, 0);
    for I := 1 to 30 do
    begin
      if not CheckForMutexes('Local\ClipVault.SingleInstance') then
        Break;
      Sleep(100);
    end;
  end;
end;

function InitializeSetup(): Boolean;
begin
  CloseRunningClipVault;
  Result := True;
end;

function InitializeUninstall(): Boolean;
begin
  CloseRunningClipVault;
  Result := True;
end;

// If ClipVault switched off Windows' own clipboard history (experimental option),
// put that setting back the way it was from the backup .reg it saved.
procedure RestoreWindowsClipboardSetting;
var
  Backup: String;
  Rc: Integer;
begin
  Backup := ExpandConstant('{localappdata}\ClipVault\windows-clipboard-backup.reg');
  if not FileExists(Backup) then
    Exit;
  if UninstallSilent or
     (MsgBox('ClipVault earlier turned off Windows'' own clipboard history.' + #13#10 +
             'Turn it back on the way it was?', mbConfirmation, MB_YESNO) = IDYES) then
  begin
    if Exec(ExpandConstant('{sys}\reg.exe'), 'import "' + Backup + '"', '', SW_HIDE,
            ewWaitUntilTerminated, Rc) and (Rc = 0) then
      DeleteFile(Backup);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'ClipVault');
    RestoreWindowsClipboardSetting;
    DataDir := ExpandConstant('{localappdata}\ClipVault');
    if (not UninstallSilent) and DirExists(DataDir) then
    begin
      if MsgBox('Also delete your saved clipboard history and settings?',
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(DataDir, True, True, True);
    end;
  end;
end;
