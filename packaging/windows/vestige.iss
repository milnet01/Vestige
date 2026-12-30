; Copyright (c) 2026 Anthony Schemel
; SPDX-License-Identifier: MIT
;
; The Windows setup .exe (3D_E-S0803, spec §4.3), for Inno Setup 7.1.1
; (scripts/get_inno_setup.sh). scripts/build_windows_setup.py compiles it.
;
; The files under app are Vestige's own, and the updater swaps that folder whole.
; So this script only copies them there; vestige-setup-helper.exe (spec §4.2) puts
; the user's files aside before, back after, and deletes what an uninstall removes.
;
; Defined on ISCC's command line:
;   AppVersion    the version, as in the tag without its v
;   StageDir      the folder that becomes app, with its release-manifest.txt
;   HelperExe     vestige-setup-helper.exe
;   FailAfterCopy only for the tests: stops with an error once all is copied

#define SceneType "Vestige.scene"
#define HelperName "vestige-setup-helper.exe"

[Setup]
; Fixed for ever: later versions find earlier installs by it. The same id is in
; engine/update/windows_app_list.h.
AppId={{F85A0794-4979-4402-8556-F80B699EBCCB}
AppName=Vestige
AppVersion={#AppVersion}
AppVerName=Vestige {#AppVersion}
AppPublisher=Anthony Schemel
AppPublisherURL=https://github.com/milnet01/Vestige
AppSupportURL=https://github.com/milnet01/Vestige/issues
VersionInfoVersion={#Copy(AppVersion, 1, Pos("-", AppVersion + "-") - 1)}
; For the person running it only: Vestige saves files in its own folder.
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\Vestige
UsePreviousAppDir=yes
; ShouldSkipPage() hides the page on an upgrade.
DisableDirPage=no
DisableProgramGroupPage=yes
DisableWelcomePage=no
UninstallDisplayName=Vestige
UninstallDisplayIcon={app}\app\vestige.exe
ChangesAssociations=yes
; Closing Vestige from outside could lose unsaved work. The helper refuses instead.
CloseApplications=no
; The first Windows that honours cmake/utf8_code_page.manifest.
MinVersion=10.0.18362
ArchitecturesAllowed=x64compatible
; It protects installers that run as administrator, and this one never does. The
; helper and the Vestige that Setup starts would inherit it, and then could not
; follow a folder link the user made.
RedirectionGuard=no
LicenseFile=..\..\LICENSE
SetupIconFile=vestige.ico
WizardSmallImageFile=..\vestige.png
WizardSmallImageFileDynamicDark=..\vestige.png
; Beside the text of the first and the last page, on the logo's own dark blue.
WizardImageFile=..\vestige.png
WizardImageFileDynamicDark=..\vestige.png
WizardImageBackColor=#0b2230
WizardImageBackColorDynamicDark=#0b2230
; Follows Windows' light or dark mode, and its high-contrast colours.
WizardStyle=modern dynamic
; The usual window size, but with larger letters in it instead of more empty room.
WizardSizePercent=100
SolidCompression=yes
Compression=lzma2/max

[LangOptions]
DialogFontSize=11
WelcomeFontSize=17

; Vestige's own languages, but for Latin, which Inno Setup does not have.
[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "el"; MessagesFile: "Greek.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"
Name: "he"; MessagesFile: "compiler:Languages\Hebrew.isl"
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

#include "setup_messages.iss"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked
Name: "scenefiles"; Description: "{cm:AssocFileExtension,Vestige,.scene}"

[Dirs]
; The helper may have made it, and Inno Setup removes by itself only what it made.
Name: "{app}"; Flags: uninsalwaysuninstall

[Files]
; The manifest first: with it a copy that is cut off can be told from the user's files.
Source: "{#StageDir}\release-manifest.txt"; DestDir: "{app}\app"; Flags: ignoreversion uninsneveruninstall
Source: "{#StageDir}\*"; Excludes: "\release-manifest.txt"; DestDir: "{app}\app"; Flags: ignoreversion uninsneveruninstall recursesubdirs createallsubdirs
Source: "{#HelperExe}"; DestName: "{#HelperName}"; DestDir: "{app}"; Flags: ignoreversion

; Setup's own undoing of a failed upgrade would also take away the shortcuts and the
; file type of the version that stays. So Inno Setup is told to leave these alone, and
; RemoveShortcutsAndFileType() takes them away.
[Icons]
Name: "{autoprograms}\Vestige"; Filename: "{app}\app\vestige.exe"; WorkingDir: "{app}\app"; Flags: uninsneveruninstall
Name: "{autodesktop}\Vestige"; Filename: "{app}\app\vestige.exe"; WorkingDir: "{app}\app"; Tasks: desktopicon; Flags: uninsneveruninstall

[Registry]
Root: HKCU; Subkey: "Software\Classes\{#SceneType}"; ValueType: string; ValueData: "Vestige scene"; Tasks: scenefiles
Root: HKCU; Subkey: "Software\Classes\{#SceneType}\DefaultIcon"; ValueType: string; ValueData: "{app}\app\vestige.exe,0"; Tasks: scenefiles
Root: HKCU; Subkey: "Software\Classes\{#SceneType}\shell\open\command"; ValueType: string; ValueData: """{app}\app\vestige.exe"" ""%1"""; Tasks: scenefiles
Root: HKCU; Subkey: "Software\Classes\.scene"; ValueType: string; ValueData: "{#SceneType}"; Tasks: scenefiles
#ifdef FailAfterCopy
; Windows refuses a key name this long, whoever runs Setup.
#define Long1 "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"
#define Long2 Long1 + Long1 + Long1 + Long1
Root: HKCU; Subkey: "Software\{#Long2 + Long2 + Long2}"; ValueType: string; ValueData: "x"
#endif

[Run]
Filename: "{app}\app\vestige.exe"; WorkingDir: "{app}\app"; Description: "{cm:LaunchProgram,Vestige}"; Flags: nowait postinstall skipifsilent

[Code]
const
  // The exit codes of the setup helper (engine/update/setup_folders.h).
  HelperDone = 0;
  HelperFailed = 1;
  HelperRunning = 2;
  HelperNotVestige = 3;
  HelperFilesLeft = 10;
  HelperFilesNotCopied = 11;
  HelperFolderLeft = 12;

  // The entry in Windows' list of apps, below HKEY_CURRENT_USER.
  AppListKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#SetupSetting("AppId")}_is1';

var
  // This run's set-aside worked, and nothing has finished or undone it yet.
  IsSetAside: Boolean;
  // Setup found an earlier install, whose shortcuts and file type stay if it fails.
  IsUpgrade: Boolean;
  EarlierTasks: String;

function Message(Name, Argument: String): String;
begin
  Result := FmtMessage(CustomMessage(Name), [Argument]);
end;

procedure Tell(Text: String; Kind: TMsgBoxType);
begin
  Log(Text);
  SuppressibleMsgBox(Text, Kind, MB_OK, IDOK);
end;

function AppListText(ValueName: String): String;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, ExpandConstant(AppListKey), ValueName, Result) then
    Result := '';
end;

{ The folder of the earlier install, or nothing when it is not there any more. }
function EarlierFolder: String;
begin
  Result := AppListText('Inno Setup: App Path');
  if (Result <> '') and not DirExists(Result) then
    Result := '';
end;

function IsInList(Item, CommaList: String): Boolean;
begin
  Result := Pos(',' + Item + ',', ',' + CommaList + ',') > 0;
end;

{ Runs the setup helper without its own English message boxes. }
function RunHelper(Helper, Verb: String): Integer;
begin
  if not Exec(Helper, Verb + ' ' + AddQuotes(ExpandConstant('{app}')) + ' --quiet', '', SW_HIDE,
              ewWaitUntilTerminated, Result) then
  begin
    Log('The setup helper did not start: ' + SysErrorMessage(Result));
    Result := HelperFailed;
  end;
  Log('Setup helper, ' + Verb + ': ' + IntToStr(Result));
end;

{ Why set-aside refused; the same for an install and an uninstall. }
function RefusalText(ExitCode: Integer): String;
begin
  case ExitCode of
    HelperRunning: Result := CustomMessage('VestigeRunning');
    HelperNotVestige: Result := Message('ForeignFolder', ExpandConstant('{app}'));
  else
    Result := Message('FolderNotReady', ExpandConstant('{app}'));
  end;
end;

procedure RemoveSceneType;
var
  Owner: String;
begin
  // Another program may have taken the file type since.
  if RegQueryStringValue(HKEY_CURRENT_USER, 'Software\Classes\.scene', '', Owner)
     and (Owner = '{#SceneType}') then
  begin
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Classes\.scene', '');
    RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, 'Software\Classes\.scene');
  end;
  RegDeleteKeyIncludingSubkeys(HKEY_CURRENT_USER, 'Software\Classes\{#SceneType}');
end;

{ Tasks: the options the install was made with, for a desktop shortcut that Setup did
  not make is the user's. }
procedure RemoveShortcutsAndFileType(Tasks: String);
begin
  DeleteFile(ExpandConstant('{autoprograms}\Vestige.lnk'));
  if IsInList('desktopicon', Tasks) then
    DeleteFile(ExpandConstant('{autodesktop}\Vestige.lnk'));
  RemoveSceneType;
end;

{ An option of the earlier install that was switched off this time. }
procedure RemoveUntickedOptions;
begin
  if IsInList('desktopicon', EarlierTasks) and not WizardIsTaskSelected('desktopicon') then
    DeleteFile(ExpandConstant('{autodesktop}\Vestige.lnk'));
  if IsInList('scenefiles', EarlierTasks) and not WizardIsTaskSelected('scenefiles') then
    RemoveSceneType;
end;

{ Whether files can be made in Folder. It is made for the test, for an ordinary user may
  make a folder in C:\ but no file there, and taken away again. }
function CanWriteTo(Folder: String): Boolean;
var
  FirstMade, Parent, Probe: String;
begin
  FirstMade := '';
  Parent := Folder;
  while (Parent <> '') and not DirExists(Parent) and (ExtractFileDir(Parent) <> Parent) do
  begin
    FirstMade := Parent;
    Parent := ExtractFileDir(Parent);
  end;
  Result := ForceDirectories(Folder);
  if Result then
  begin
    Probe := GenerateUniqueName(Folder, '.tmp');
    Result := SaveStringToFile(Probe, 'x', False);
    DeleteFile(Probe);
  end;
  if FirstMade <> '' then
  begin
    Parent := Folder;
    while Length(Parent) >= Length(FirstMade) do
    begin
      RemoveDir(Parent);  // only an empty one
      Parent := ExtractFileDir(Parent);
    end;
  end;
end;

{ The version of Vestige in Folder; the program itself knows best. }
function InstalledVersion(Folder: String; var Version: Int64): Boolean;
var
  Exe: String;
begin
  Exe := AddBackslash(Folder) + 'app\vestige.exe';
  Result := FileExists(Exe)
            and (GetPackedVersion(Exe, Version) or StrToVersion(AppListText('DisplayVersion'), Version));
end;

function InitializeSetup: Boolean;
var
  Installed, Mine: Int64;
begin
  Result := False;
  if RegValueExists(HKEY_CURRENT_USER, 'Software\Vestige\Msi', 'InstallFolder') then
  begin
    Tell(CustomMessage('OtherKindInstalled'), mbError);
    Exit;
  end;
  IsUpgrade := EarlierFolder <> '';
  EarlierTasks := AppListText('Inno Setup: Selected Tasks');
  if IsUpgrade and InstalledVersion(EarlierFolder, Installed)
     and StrToVersion('{#SetupSetting("VersionInfoVersion")}', Mine)
     and (ComparePackedVersion(Installed, Mine) > 0) then
  begin
    Tell(Message('NewerInstalled', VersionToStr(Installed)), mbError);
    Exit;
  end;
  Result := True;
end;

{ An upgrade stays in its folder, whatever /DIR says: the user's files are there. When that
  folder is gone, as with a drive that was taken out, the user may choose another. }
procedure InitializeWizard;
begin
  if IsUpgrade then
    WizardForm.DirEdit.Text := EarlierFolder;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectDir) and IsUpgrade;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := (CurPageID <> wpSelectDir) or CanWriteTo(WizardDirValue);
  if not Result then
    Tell(Message('CannotWrite', WizardDirValue), mbError);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ExitCode: Integer;
begin
  Result := '';
  if not CanWriteTo(ExpandConstant('{app}')) then
  begin
    Result := Message('CannotWrite', ExpandConstant('{app}'));
    Exit;
  end;
  ExtractTemporaryFile('{#HelperName}');
  ExitCode := RunHelper(ExpandConstant('{tmp}\{#HelperName}'), 'set-aside');
  IsSetAside := ExitCode = HelperDone;
  if not IsSetAside then
    Result := RefusalText(ExitCode);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep <> ssPostInstall then
    Exit;
  // From here nothing may go back: the user's files are on their way into the new version.
  IsSetAside := False;
  case RunHelper(ExpandConstant('{tmp}\{#HelperName}'), 'carry') of
    HelperDone: ;
    HelperFilesNotCopied: Tell(Message('NotAllCarried', ExpandConstant('{app}')), mbInformation);
  else
    Tell(Message('InstallNotFinished', ExpandConstant('{app}')), mbError);
  end;
  RemoveUntickedOptions;
end;

procedure DeinitializeSetup;
var
  ExitCode: Integer;
begin
  if not IsSetAside then
    Exit;
  IsSetAside := False;
  if not IsUpgrade then
    RemoveShortcutsAndFileType(WizardSelectedTasks(False));
  ExitCode := RunHelper(ExpandConstant('{tmp}\{#HelperName}'), 'go-back');
  // With HelperFolderLeft all is as it was, but for a copy of the new version.
  if (ExitCode <> HelperDone) and (ExitCode <> HelperFolderLeft) then
    Tell(Message('NotPutBack', ExpandConstant('{app}')), mbError);
end;

{ Tells where the user's files are, after the helper removed Vestige. }
procedure TellWhatStays(ExitCode: Integer);
var
  Name, Folder: String;
begin
  Folder := ExpandConstant('{app}');
  case ExitCode of
    HelperFilesLeft:
      begin
        Name := 'FilesStay';
        Folder := Folder + '\app';
      end;
    HelperFilesNotCopied: Name := 'FilesStayInOldFolders';
    HelperFolderLeft: Name := 'FolderStays';
  else
    Exit;
  end;
  Tell(FmtMessage(CustomMessage(Name), [Folder]) + #13#10#13#10
       + Message('SettingsStay', ExpandConstant('{localappdata}\Vestige')), mbInformation);
end;

{ Before Inno Setup removes anything. Abort leaves Vestige in Windows' list of apps, so that
  it can be uninstalled again. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Helper: String;
  ExitCode: Integer;
begin
  if CurUninstallStep <> usUninstall then
    Exit;
  Helper := ExpandConstant('{app}\{#HelperName}');
  ExitCode := RunHelper(Helper, 'set-aside');
  if ExitCode <> HelperDone then
  begin
    Tell(RefusalText(ExitCode), mbError);
    Abort;
  end;
  ExitCode := RunHelper(Helper, 'remove');
  if (ExitCode <> HelperDone) and (ExitCode <> HelperFilesLeft)
     and (ExitCode <> HelperFilesNotCopied) and (ExitCode <> HelperFolderLeft) then
  begin
    Tell(Message('UninstallNotFinished', ExpandConstant('{app}')), mbError);
    Abort;
  end;
  RemoveShortcutsAndFileType(AppListText('Inno Setup: Selected Tasks'));
  TellWhatStays(ExitCode);
end;
