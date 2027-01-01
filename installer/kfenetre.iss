; Inno Setup script. Build: iscc installer\kfenetre.iss /DStage=C:\path\to\dist\KFenetre-0.1.0 /DVersion=0.1.0
; (the staged folder is produced by tools\package.ps1 -NoZip)
#ifndef Version
  #define Version "0.1.0"
#endif
#ifndef Stage
  #error Pass /DStage=<staged KFenetre folder>
#endif

[Setup]
AppId={{6B3A1F52-7C0E-4E0B-9A55-4B6D2F1E0C11}
AppName=KFenetre
AppVersion={#Version}
AppPublisher=KFenetre
DefaultDirName={localappdata}\Programs\KFenetre
DefaultGroupName=KFenetre
PrivilegesRequired=lowest
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=KFenetre-v{#Version}-Installer
OutputDir=.
SetupIconFile=..\assets\kfenetre.ico
UninstallDisplayIcon={app}\runtime\bin\kfenetre-session.exe
UninstallDisplayName=KFenetre (Plasma shell for Windows)
DisableProgramGroupPage=yes
; Always asks for the language first, with the one of Windows (or of the installed version) already chosen. Not with /SILENT
ShowLanguageDialog=yes

; [Languages], [LangOptions] and [CustomMessages], made from po\*\kfenetre.po by tools\update-translations.py
#include "languages.iss"

[Tasks]
; Only the first time: an update keeps what the user chose here or in the options of KFenetre. The first two exclude each other.
Name: "hidden"; Description: "{cm:HiddenMode}"; Flags: exclusive; Check: FirstInstall
Name: "hybrid"; Description: "{cm:HybridMode}"; Flags: exclusive unchecked; Check: FirstInstall
Name: "autostart"; Description: "{cm:StartAtSignIn}"; Flags: unchecked; Check: FirstInstall
; The app store of the panel. Never in this package: the installer of its makers is downloaded, only if the user wants it.
Name: "unigetui"; Description: "{cm:GetUniGetUI}"; Flags: unchecked; Check: OfferUniGetUI

[INI]
Filename: "{localappdata}\kfenetre\session.ini"; Section: "Session"; Key: "Mode"; String: "hidden"; Tasks: hidden
Filename: "{localappdata}\kfenetre\session.ini"; Section: "Session"; Key: "Mode"; String: "hybrid"; Tasks: hybrid
Filename: "{localappdata}\kfenetre\session.ini"; Section: "Session"; Key: "Mode"; String: "hidden"; Flags: createkeyifdoesntexist

[Files]
Source: "{#Stage}\runtime\*"; DestDir: "{app}\runtime"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Stage}\tools\*"; DestDir: "{app}\tools"; Flags: recursesubdirs ignoreversion
Source: "{#Stage}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\CREDITS.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\LICENSES\*"; DestDir: "{app}\LICENSES"; Flags: recursesubdirs ignoreversion skipifsourcedoesntexist
; unpacked to {tmp} by PrepareToInstall, to stop a running older version before its files are replaced
Source: "{#Stage}\tools\stop-kfenetre.ps1"; Flags: dontcopy
; update: keep a copy of the user's Plasma settings as they were before this version first ran
Source: "{localappdata}\plasma-org.kde.plasma.desktop-appletsrc"; DestDir: "{localappdata}\kfenetre\settings-before-{#Version}"; Flags: external skipifsourcedoesntexist uninsneveruninstall onlyifdoesntexist
Source: "{localappdata}\plasmashellrc"; DestDir: "{localappdata}\kfenetre\settings-before-{#Version}"; Flags: external skipifsourcedoesntexist uninsneveruninstall onlyifdoesntexist
Source: "{localappdata}\kdeglobals"; DestDir: "{localappdata}\kfenetre\settings-before-{#Version}"; Flags: external skipifsourcedoesntexist uninsneveruninstall onlyifdoesntexist
Source: "{localappdata}\kglobalshortcutsrc"; DestDir: "{localappdata}\kfenetre\settings-before-{#Version}"; Flags: external skipifsourcedoesntexist uninsneveruninstall onlyifdoesntexist

[InstallDelete]
; update: files of the older version must not stay next to the new ones (old plugins and QML would still be loaded)
; (tools first: the check looks at a file in runtime)
Type: filesandordirs; Name: "{app}\tools"; Check: OldVersionExists
Type: filesandordirs; Name: "{app}\runtime"; Check: OldVersionExists
; caches made by the older version; Plasma builds them again (ksycoca, theme and QML caches)
Type: files; Name: "{localappdata}\cache\ksycoca6*"
Type: files; Name: "{localappdata}\cache\plasma_theme_*"
Type: files; Name: "{localappdata}\cache\plasma-svgelements*"
Type: filesandordirs; Name: "{localappdata}\plasmashell\cache\qmlcache"
; failures of the older version do not count
Type: files; Name: "{localappdata}\kfenetre\failed-starts.txt"
; folder of Start Menu entries that older versions made
Type: files; Name: "{group}\KFenetre (companion mode).lnk"
Type: files; Name: "{group}\KFenetre (companion mode, simple).lnk"
Type: files; Name: "{group}\KFenetre (hide Explorer taskbar).lnk"
Type: files; Name: "{group}\KFenetre session (companion, watchdog).lnk"
Type: files; Name: "{group}\KFenetre session (hide Explorer taskbar, watchdog).lnk"
Type: files; Name: "{group}\KFenetre status and recovery.lnk"
Type: files; Name: "{group}\Restore Explorer taskbar.lnk"
Type: files; Name: "{group}\Uninstall KFenetre.lnk"
Type: dirifempty; Name: "{group}"

[Icons]
Name: "{userprograms}\{cm:StartPlasma}"; Filename: "{app}\runtime\bin\kfenetre-session.exe"; IconFilename: "{app}\runtime\bin\kfenetre-session.exe"; WorkingDir: "{app}"
Name: "{userprograms}\{cm:OpenOptions}"; Filename: "{app}\tools\options.cmd"; IconFilename: "{app}\runtime\bin\kfenetre-options.exe"; WorkingDir: "{app}"; Flags: runminimized; Check: OptionsExist
; works with or without a running session, and after a crash: asks the session to stop, then forces the taskbar back
Name: "{userprograms}\{cm:RestoreTaskbar}"; Filename: "{app}\runtime\bin\kfenetre-ctl.exe"; Parameters: "restore"; IconFilename: "{app}\runtime\bin\kfenetre-ctl.exe"; WorkingDir: "{app}"; Flags: runminimized

[Run]
Filename: "{app}\runtime\bin\kfenetre-appsync.exe"; Flags: runhidden; StatusMsg: "{cm:FindingApps}"; Check: AppSyncExists
Filename: "powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\tools\gen-start-menu-apps.ps1"""; Flags: runhidden; StatusMsg: "{cm:FindingApps}"; Check: not AppSyncExists
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\tools\autostart.ps1"" -Action On"; Flags: runhidden; Tasks: autostart
; a box on the last page, with the text of Inno Setup in the language of the user
Filename: "{app}\runtime\bin\kfenetre-session.exe"; Description: "{cm:LaunchProgram,KFenetre}"; WorkingDir: "{app}"; Flags: postinstall nowait skipifsilent

[Code]
const
  UniGetUIDownloads = 'https://github.com/Devolutions/UniGetUI/releases/latest/download/';
  UniGetUIUninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{889610CC-4337-4BDB-AC3B-4F21806C0BDE}_is1';

var
  DownloadPage: TDownloadWizardPage;
  InstallPage: TOutputMarqueeProgressWizardPage;
  FirstInstallKnown, FirstInstallValue: Boolean;
  PreviousStartShortcut, PreviousOptionsShortcut, PreviousRestoreShortcut: String;

// Asked once: the file exists as soon as the installation has written it.
function FirstInstall: Boolean;
begin
  if not FirstInstallKnown then
  begin
    FirstInstallValue := not FileExists(ExpandConstant('{localappdata}\kfenetre\session.ini'));
    FirstInstallKnown := True;
  end;
  Result := FirstInstallValue;
end;

function OfferUniGetUI: Boolean;
begin
  Result := FirstInstall and not RegKeyExists(HKCU, UniGetUIUninstallKey) and not RegKeyExists(HKLM64, UniGetUIUninstallKey)
    and not RegKeyExists(HKCR, 'unigetui\shell\open\command');
end;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage('UniGetUI', CustomMessage('DownloadingUniGetUI'), nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
  InstallPage := CreateOutputMarqueeProgressPage('UniGetUI', CustomMessage('InstallingUniGetUI'));
end;

// True if Windows trusts the signature of the file and it is the one of the makers of UniGetUI.
// PSModulePath: started from PowerShell 7, Windows PowerShell would look for its own modules in the wrong place.
function SignedByDevolutions(const FileName: String): Boolean;
var
  Name: String;
  ResultCode: Integer;
begin
  Name := FileName;
  StringChangeEx(Name, '''', '''''', True);
  Result := Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -ExecutionPolicy Bypass -Command "$env:PSModulePath = $PSHOME + ''\Modules''; ' +
    '$s = Get-AuthenticodeSignature -LiteralPath ''' + Name + '''; ' +
    'if ($s.Status -eq ''Valid'' -and $s.SignerCertificate.Subject -match ''(^|, )O=.?Devolutions Inc\b'') { exit 0 } else { exit 1 }"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode = 0);
end;

// Downloads and installs UniGetUI, both with a progress bar in our own window. A failure never stops the installation of KFenetre.
procedure InstallUniGetUI;
var
  FileName, Error: String;
  ResultCode: Integer;
begin
  Error := '';
  if IsArm64 then
    FileName := 'UniGetUI.Installer.arm64.exe'
  else
    FileName := 'UniGetUI.Installer.x64.exe';
  DownloadPage.Clear;
  DownloadPage.Add(UniGetUIDownloads + FileName, FileName, '');
  DownloadPage.Show;
  try
    try
      DownloadPage.Download;
    except
      if DownloadPage.AbortedByUser then
      begin
        Log('The user stopped the download of UniGetUI');
        exit;
      end;
      Error := GetExceptionMessage;
    end;
  finally
    DownloadPage.Hide;
  end;

  if Error = '' then
  begin
    FileName := ExpandConstant('{tmp}\') + FileName;
    InstallPage.SetText(CustomMessage('InstallingUniGetUI'), '');
    InstallPage.Show;
    try
      // Setup handles its window messages while it waits, so the bar keeps moving
      InstallPage.Animate;
      if not SignedByDevolutions(FileName) then
        Error := 'Authenticode: ' + ExtractFileName(FileName)
      // For this user only. It does not start now or at every sign-in; its own settings can change that.
      else if not Exec(FileName, '/VERYSILENT /SUPPRESSMSGBOXES /SP- /NORESTART /CURRENTUSER /NoAutoStart /NoRunOnStartup /NoDesktopShortcut',
        '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
        Error := SysErrorMessage(ResultCode)
      else if not RegKeyExists(HKCU, UniGetUIUninstallKey) then
        Error := 'UniGetUI.Installer: ' + IntToStr(ResultCode);
    finally
      InstallPage.Hide;
    end;
  end;

  if Error <> '' then
  begin
    Log('UniGetUI was not installed: ' + Error);
    SuppressibleMsgBox(CustomMessage('NoUniGetUI') + #13#10#13#10 + Error, mbInformation, MB_OK, IDOK);
  end;
end;

// Before our own files are copied: kfenetre-appsync finds UniGetUI at the end and gives it the button of the app store.
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpReady) and WizardIsTaskSelected('unigetui') then
    InstallUniGetUI;
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  SetPreviousData(PreviousDataKey, 'StartShortcut', CustomMessage('StartPlasma'));
  SetPreviousData(PreviousDataKey, 'OptionsShortcut', CustomMessage('OpenOptions'));
  SetPreviousData(PreviousDataKey, 'RestoreShortcut', CustomMessage('RestoreTaskbar'));
end;

// The package is still usable if this program could not be built.
function OptionsExist: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\runtime\bin\kfenetre-options.exe'));
end;

function AppSyncExists: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\runtime\bin\kfenetre-appsync.exe'));
end;

// True if the chosen folder already holds KFenetre: only then are its runtime and tools folders emptied first.
function OldVersionExists: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\runtime\bin\plasmashell.exe'));
end;

procedure RemoveOldShortcut(const PreviousName, NewName: String);
begin
  if (PreviousName <> '') and (CompareText(PreviousName, NewName) <> 0) then
    DeleteFile(ExpandConstant('{userprograms}\') + PreviousName + '.lnk');
end;

// Inno Setup's text for the last page speaks of icons, in some languages of icons on the desktop. There are none.
procedure CurPageChanged(CurPageID: Integer);
var
  Text: String;
begin
  if (CurPageID = wpFinished) and not WizardForm.YesRadio.Visible then
  begin
    Text := SetupMessage(msgFinishedLabelNoIcons);
    StringChangeEx(Text, '[name]', 'KFenetre', True);
    WizardForm.FinishedLabel.Caption := Text + #13#10#13#10 + SetupMessage(msgClickFinish);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    RemoveOldShortcut(PreviousStartShortcut, CustomMessage('StartPlasma'));
    if OptionsExist then
      RemoveOldShortcut(PreviousOptionsShortcut, CustomMessage('OpenOptions'))
    else
      RemoveOldShortcut(PreviousOptionsShortcut, '');
    RemoveOldShortcut(PreviousRestoreShortcut, CustomMessage('RestoreTaskbar'));
  end;
end;

// Update in place: stop the older version and give Explorer's taskbar back before its files are replaced.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  PreviousStartShortcut := GetPreviousData('StartShortcut', '');
  PreviousOptionsShortcut := GetPreviousData('OptionsShortcut', '');
  PreviousRestoreShortcut := GetPreviousData('RestoreShortcut', '');
  Result := '';
  if OldVersionExists then
  begin
    WizardForm.PreparingLabel.Caption := CustomMessage('StoppingKFenetre');
    WizardForm.PreparingLabel.Visible := True;
    ExtractTemporaryFile('stop-kfenetre.ps1');
    Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\stop-kfenetre.ps1') + '" -Dest "' + ExpandConstant('{app}') + '"',
      '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;
end;

[UninstallRun]
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\tools\autostart.ps1"" -Action Off"; Flags: runhidden; RunOnceId: "NoStartAtSignIn"
; ends the session (which restores Explorer's taskbar), then stops only the programs that run from this installation
; (never another Plasma instance), and makes sure Explorer is back
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoProfile -ExecutionPolicy Bypass -File ""{app}\tools\stop-kfenetre.ps1"" -Dest ""{app}"""; Flags: runhidden; RunOnceId: "StopKFenetre"

[UninstallDelete]
; files the programs made themselves. The user's Plasma settings in {localappdata} are kept.
Type: filesandordirs; Name: "{app}\runtime"
Type: filesandordirs; Name: "{app}\tools"
Type: dirifempty; Name: "{app}"
Type: files; Name: "{localappdata}\applications\kfenetre-*.desktop"
Type: files; Name: "{localappdata}\kfenetre\restore-explorer.flag"
Type: files; Name: "{localappdata}\kfenetre\stop-session.flag"
Type: files; Name: "{localappdata}\kfenetre\taskbar-state.txt"
Type: files; Name: "{localappdata}\kfenetre\failed-starts.txt"
Type: files; Name: "{localappdata}\kfenetre\session.ini"
Type: filesandordirs; Name: "{localappdata}\kfenetre\logs"
Type: filesandordirs; Name: "{localappdata}\kfenetre\icons"
