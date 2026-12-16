; DS4 Hub installer (Inno Setup 6), run from setup\ by package.bat.
; package.bat builds ../dist/ds4hub.exe and downloads the two
; driver installers it bundles into redist/ next to this file:
;   ViGEmBus (BSD-3-Clause) - optional, virtual Xbox 360 controllers (XInput)
;   HidHide  (MIT)          - optional, hides the real controller from games
; Both are Nefarius' own signed installers (unmodified), run silently, and only when
; the matching driver is not installed already. Exit codes 3010/1641 ask for a reboot.
; Building the installer itself needs Windows + Inno Setup 6; it cannot run on Linux.

#ifndef AppVer
  #define AppVer "1.0.0"
#endif
#define ViGEmSetup "ViGEmBus_1.22.0_x64_x86_arm64.exe"
#define HidHideSetup "HidHide_1.5.230_x64.exe"
#define AppExe "ds4hub.exe"
#define AppNameStr "DS4 Hub"

[Setup]
AppId={{7BE4B8C3-2C64-4D7E-9F0E-5E8A1D4B9A10}
AppName={#AppNameStr}
AppVersion={#AppVer}
AppVerName={#AppNameStr} {#AppVer}
AppPublisher=DS4 Hub contributors
DefaultDirName={autopf}\DS4 Hub
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=DS4Hub-Setup-{#AppVer}
Compression=lzma2/ultra
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppNameStr}
SetupIconFile=..\app\ds4hub.ico
WizardStyle=modern
CloseApplications=no
; Installer version info shown in Explorer's Details pane.
VersionInfoVersion=1.0.0.0
VersionInfoProductName=DS4 Hub
VersionInfoDescription=DS4 Hub installer
VersionInfoCompany=DS4 Hub contributors

[Languages]
; Inno Setup ships no Russian .isl with older 6.x builds; the default English wizard texts are
; used for the few pages (Install / Finish) unless Russian.isl is present. Uncomment to localise:
; Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: vigembus; Description: "Install ViGEmBus (virtual Xbox 360 controllers; recommended)"; Check: not ViGEmInstalled
Name: hidhide; Description: "Install HidHide (hide the real controller from games; recommended)"; Check: not HidHideInstalled
Name: startup; Description: "Start DS4 Hub with Windows"; Flags: unchecked
Name: desktopicon; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "..\dist\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "redist\{#ViGEmSetup}"; DestDir: "{tmp}"; Flags: deleteafterinstall; Tasks: vigembus
Source: "redist\{#HidHideSetup}"; DestDir: "{tmp}"; Flags: deleteafterinstall; Tasks: hidhide

[Icons]
Name: "{autoprograms}\DS4 Hub"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\DS4 Hub"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "DS4Hub"; \
    ValueData: """{app}\{#AppExe}"" /tray"; Tasks: startup

[Run]
Filename: "{app}\{#AppExe}"; Description: "Start DS4 Hub"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\{#AppExe}"; Parameters: "/exit"; Flags: runhidden; RunOnceId: "CloseDS4Hub"

[Code]
var
  Restart: Boolean;

function ServiceInstalled(Name: String): Boolean;
begin
  Result := RegKeyExists(HKLM, 'SYSTEM\CurrentControlSet\Services\' + Name);
end;

function ViGEmInstalled: Boolean;
begin
  Result := ServiceInstalled('ViGEmBus');
end;

function HidHideInstalled: Boolean;
begin
  Result := ServiceInstalled('HidHide');
end;

// Closes a running copy the normal way: it shows the controllers it hid hidden again
// and removes its virtual pads before exiting.
procedure CloseRunningCopy;
var
  Code: Integer;
begin
  if FileExists(ExpandConstant('{app}\{#AppExe}')) then
    Exec(ExpandConstant('{app}\{#AppExe}'), '/exit', '', SW_HIDE, ewWaitUntilTerminated, Code);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseRunningCopy;
  Result := '';
end;

procedure RunDriverSetup(FileName, Title: String);
var
  Code: Integer;
begin
  WizardForm.StatusLabel.Caption := 'Installing ' + Title + '...';
  if not Exec(ExpandConstant('{tmp}\' + FileName), '/exenoui /qn /norestart', '', SW_HIDE, ewWaitUntilTerminated, Code) then
    MsgBox(Title + ' could not be started. Install it from github.com/nefarius.', mbError, MB_OK)
  else if (Code = 3010) or (Code = 1641) then
    Restart := True
  else if Code <> 0 then
    MsgBox(Title + ' setup ended with code ' + IntToStr(Code) + '.', mbError, MB_OK);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then begin
    if FileExists(ExpandConstant('{tmp}\{#ViGEmSetup}')) then RunDriverSetup('{#ViGEmSetup}', 'ViGEmBus');
    // A reboot after ViGEmBus usually means the HidHide driver store is not ready yet;
    // HidHide still installs fine, but a failed run is only reported, not fatal.
    if FileExists(ExpandConstant('{tmp}\{#HidHideSetup}')) then RunDriverSetup('{#HidHideSetup}', 'HidHide');
  end;
end;

function NeedRestart: Boolean;
begin
  Result := Restart;
end;

// The drivers stay (other apps use them too); DS4 Hub is closed first and its
// start-with-Windows entry removed. Settings in HKCU\Software\DS4 Hub are kept.
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    CloseRunningCopy;
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'DS4Hub');
  end;
end;
