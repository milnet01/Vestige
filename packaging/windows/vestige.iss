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
;   LeaveOut      only for the tests: a file of StageDir that is not copied

#define SceneType "Vestige.scene"
#define HelperName "vestige-setup-helper.exe"
#ifndef LeaveOut
#define LeaveOut ""
#else
#define LeaveOut "," + LeaveOut
#endif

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
; One Setup at a time. PrepareToInstall() looks again at what is installed, for another
; Setup, or an update, may have ended while this one waited.
SetupMutex=VestigeSetup-F85A0794-4979-4402-8556-F80B699EBCCB
; Closing Vestige from outside could lose unsaved work. The helper refuses instead.
CloseApplications=no
; The first Windows that honours cmake/utf8_code_page.manifest.
MinVersion=10.0.18362
ArchitecturesAllowed=x64compatible
; The helper and the Vestige that Setup starts would inherit it, and then could not
; follow a folder link the user made. It is there for installers that ask for
; administrator rights. Someone who starts this one with them all the same has a Setup
; that follows such links.
RedirectionGuard=no
; Only shown: the MIT licence asks for no consent. LicenseFile would add two radio
; buttons, which Windows draws itself and which were unreadable in high contrast.
InfoBeforeFile=..\..\LICENSE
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

[Files]
; The manifest first: with it a copy that is cut off can be told from the user's files.
Source: "{#StageDir}\release-manifest.txt"; DestDir: "{app}\app"; Flags: ignoreversion uninsneveruninstall
Source: "{#StageDir}\*"; Excludes: "\release-manifest.txt{#LeaveOut}"; DestDir: "{app}\app"; Flags: ignoreversion uninsneveruninstall recursesubdirs createallsubdirs
Source: "{#HelperExe}"; DestName: "{#HelperName}"; DestDir: "{app}"; Flags: ignoreversion

; Setup's own undoing of a failed upgrade would also take away the shortcuts and the
; file type of the version that stays. So Inno Setup is told to leave these alone:
; PutBackOutside() undoes them, and RemoveShortcutsAndFileType() takes them away.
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
Filename: "{app}\app\vestige.exe"; WorkingDir: "{app}\app"; Description: "{cm:LaunchProgram,Vestige}"; Flags: nowait postinstall skipifsilent; Check: IsFinished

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

  // Setup's own exit code when the install was not finished; Inno Setup uses 1 to 8.
  ExitNotFinished = 20;

  // The entry in Windows' list of apps, below HKEY_CURRENT_USER.
  AppListKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#SetupSetting("AppId")}_is1';

var
  // This run's set-aside worked, and nothing has finished or undone it yet.
  IsSetAside: Boolean;
  // The files were copied, but the helper could not finish the install.
  IsUnfinished: Boolean;
  // Setup found an earlier install.
  IsUpgrade: Boolean;
  EarlierTasks: String;
  // What NoteOutside() found: the shortcuts, copied to {tmp}, and the file type.
  HadShortcut: array [0..1] of Boolean;
  HadValue: array [0..3] of Boolean;
  OldValue: array [0..3] of String;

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

{ Why set-aside refused. CanChoose: another folder can still be chosen, which neither an
  upgrade nor an uninstall can. }
function RefusalText(ExitCode: Integer; CanChoose: Boolean): String;
begin
  case ExitCode of
    HelperRunning: Result := CustomMessage('VestigeRunning');
    HelperNotVestige:
      if CanChoose then
        Result := Message('ForeignFolder', ExpandConstant('{app}'))
      else
        Result := Message('ForeignInOwnFolder', ExpandConstant('{app}'));
  else
    Result := Message('FolderNotReady', ExpandConstant('{app}'));
  end;
end;

{ Another program, such as Explorer, can hold a shortcut that was made a moment ago. So
  this and the next one try for 5 seconds. }
procedure DeleteShortcut(Shortcut: String);
var
  Tries: Integer;
begin
  Tries := 0;
  while FileExists(Shortcut) and not DeleteFile(Shortcut) and (Tries < 50) do
  begin
    Sleep(100);
    Tries := Tries + 1;
  end;
  if FileExists(Shortcut) then
    Log('Not deleted: ' + Shortcut);
end;

procedure PutBackShortcut(Copied, Shortcut: String);
var
  Tries: Integer;
  IsBack: Boolean;
begin
  Tries := 0;
  IsBack := False;
  while FileExists(Copied) and not IsBack and (Tries < 50) do
  begin
    IsBack := CopyFile(Copied, Shortcut, False);
    if not IsBack then
      Sleep(100);
    Tries := Tries + 1;
  end;
  if not IsBack then
    Log('Not put back: ' + Shortcut);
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
  DeleteShortcut(ExpandConstant('{autoprograms}\Vestige.lnk'));
  if IsInList('desktopicon', Tasks) then
    DeleteShortcut(ExpandConstant('{autodesktop}\Vestige.lnk'));
  RemoveSceneType;
end;

function ShortcutFile(Index: Integer): String;
begin
  case Index of
    0: Result := ExpandConstant('{autoprograms}\Vestige.lnk');
    1: Result := ExpandConstant('{autodesktop}\Vestige.lnk');
  end;
end;

{ The keys of [Registry], the inner ones first. }
function SceneKey(Index: Integer): String;
begin
  case Index of
    0: Result := 'Software\Classes\{#SceneType}\shell\open\command';
    1: Result := 'Software\Classes\{#SceneType}\DefaultIcon';
    2: Result := 'Software\Classes\{#SceneType}';
    3: Result := 'Software\Classes\.scene';
  end;
end;

{ Notes the shortcuts and the file type as they are: the earlier version's, those the user
  made for a zip copy, or another program's. }
procedure NoteOutside;
var
  I: Integer;
begin
  for I := 0 to 1 do
  begin
    HadShortcut[I] := FileExists(ShortcutFile(I));
    if HadShortcut[I] and not CopyFile(ShortcutFile(I), ExpandConstant('{tmp}\shortcut') + IntToStr(I), False) then
      Log('Not copied, so it cannot be put back: ' + ShortcutFile(I));
  end;
  for I := 0 to 3 do
    HadValue[I] := RegQueryStringValue(HKEY_CURRENT_USER, SceneKey(I), '', OldValue[I]);
end;

{ Makes them again what NoteOutside() found. }
procedure PutBackOutside;
var
  I: Integer;
begin
  for I := 0 to 1 do
    if HadShortcut[I] then
      PutBackShortcut(ExpandConstant('{tmp}\shortcut') + IntToStr(I), ShortcutFile(I))
    else
      DeleteShortcut(ShortcutFile(I));
  for I := 0 to 3 do
    if HadValue[I] then
      RegWriteStringValue(HKEY_CURRENT_USER, SceneKey(I), '', OldValue[I])
    else
    begin
      RegDeleteValue(HKEY_CURRENT_USER, SceneKey(I), '');
      if I = 2 then
      begin
        RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, SceneKey(0));
        RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, 'Software\Classes\{#SceneType}\shell\open');
        RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, 'Software\Classes\{#SceneType}\shell');
        RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, SceneKey(1));
      end;
      RegDeleteKeyIfEmpty(HKEY_CURRENT_USER, SceneKey(I));
    end;
end;

{ An option of the earlier install that was switched off this time. }
procedure RemoveUntickedOptions;
begin
  if IsInList('desktopicon', EarlierTasks) and not WizardIsTaskSelected('desktopicon') then
    DeleteShortcut(ExpandConstant('{autodesktop}\Vestige.lnk'));
  if IsInList('scenefiles', EarlierTasks) and not WizardIsTaskSelected('scenefiles') then
    RemoveSceneType;
end;

{ Program Files and Windows' own folder. A Setup that was started as administrator can
  write there, but the Vestige it leaves could not save its files or update itself. }
function IsSystemFolder(Folder: String): Boolean;
begin
  Folder := AddBackslash(Folder);
  Result := PathStartsWith(Folder, AddBackslash(ExpandConstant('{commonpf64}')), True)
            or PathStartsWith(Folder, AddBackslash(ExpandConstant('{commonpf32}')), True)
            or PathStartsWith(Folder, AddBackslash(ExpandConstant('{win}')), True);
end;

{ Whether files can be made in Folder. It is made for the test, for an ordinary user may
  make a folder in C:\ but no file there, and taken away again. }
function CanWriteTo(Folder: String): Boolean;
var
  FirstMade, Parent, Probe: String;
begin
  Result := False;
  if IsSystemFolder(Folder) then
  begin
    Log('A folder of the system: ' + Folder);
    Exit;
  end;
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

{ The version of Vestige in Folder. The program itself knows best, but a Setup that was
  killed may have left it only in app.old. }
function InstalledVersion(Folder: String; var Version: Int64): Boolean;
begin
  Result := GetPackedVersion(AddBackslash(Folder) + 'app\vestige.exe', Version)
            or StrToVersion(AppListText('DisplayVersion'), Version);
end;

{ Reads what is installed now. Returns why this Setup must not go on, or nothing. }
function ReadEarlierInstall: String;
var
  Installed, Mine: Int64;
begin
  Result := '';
  IsUpgrade := EarlierFolder <> '';
  EarlierTasks := AppListText('Inno Setup: Selected Tasks');
  if RegValueExists(HKEY_CURRENT_USER, 'Software\Vestige\Msi', 'InstallFolder') then
    Result := CustomMessage('OtherKindInstalled')
  else if IsUpgrade and InstalledVersion(EarlierFolder, Installed)
          and StrToVersion('{#SetupSetting("VersionInfoVersion")}', Mine)
          and (ComparePackedVersion(Installed, Mine) > 0) then
    Result := Message('NewerInstalled', VersionToStr(Installed));
end;

function InitializeSetup: Boolean;
var
  Refusal: String;
begin
  Refusal := ReadEarlierInstall;
  Result := Refusal = '';
  if not Result then
    Tell(Refusal, mbError);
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
  // Much may have happened since InitializeSetup().
  Result := ReadEarlierInstall;
  if (Result = '') and IsUpgrade
     and not PathSame(RemoveBackslash(EarlierFolder), RemoveBackslash(ExpandConstant('{app}'))) then
    Result := Message('InstalledMeanwhile', EarlierFolder);
  if (Result = '') and not CanWriteTo(ExpandConstant('{app}')) then
  begin
    if IsUpgrade then
      Result := Message('CannotWriteOwnFolder', ExpandConstant('{app}'))
    else
      Result := Message('CannotWrite', ExpandConstant('{app}'));
  end;
  if Result <> '' then
    Exit;
  NoteOutside;
  ExtractTemporaryFile('{#HelperName}');
  ExitCode := RunHelper(ExpandConstant('{tmp}\{#HelperName}'), 'set-aside');
  IsSetAside := ExitCode = HelperDone;
  if not IsSetAside then
    Result := RefusalText(ExitCode, not IsUpgrade);
end;

function IsFinished: Boolean;
begin
  Result := not IsUnfinished;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if (CurPageID = wpFinished) and IsUnfinished then
  begin
    WizardForm.FinishedLabel.Caption := Message('InstallNotFinished', ExpandConstant('{app}'));
    WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
  end;
  // When Windows still has to delete a file of Vestige's at its next start, Inno Setup
  // asks here with two radio buttons whether to restart. In high contrast their words can
  // be unreadable. So it is only said, and nothing restarts by itself in the
  // wizard. With /VERYSILENT Inno Setup restarts without asking, unless /NORESTART is given.
  if (CurPageID = wpPreparing) and WizardForm.PreparingYesRadio.Visible then
  begin
    WizardForm.PreparingNoRadio.Checked := True;
    WizardForm.PreparingYesRadio.Visible := False;
    WizardForm.PreparingNoRadio.Visible := False;
    WizardForm.PreparingLabel.Caption := Message('FolderNotReady', ExpandConstant('{app}'));
    WizardForm.AdjustLabelHeight(WizardForm.PreparingLabel);
  end;
end;

function GetCustomSetupExitCode: Integer;
begin
  Result := 0;
  if IsUnfinished then
    Result := ExitNotFinished;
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
    IsUnfinished := True;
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
  PutBackOutside;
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

{ Inno Setup would delete a link that the user put in this folder's place, and with it the
  way to the files that stay. }
procedure RemoveEmptyFolder(Folder: String);
var
  Found: TFindRec;
begin
  if FindFirst(RemoveBackslash(Folder), Found) then
  begin
    FindClose(Found);
    if Found.Attributes and FILE_ATTRIBUTE_REPARSE_POINT = 0 then
      RemoveDir(Folder);
  end;
end;

{ Before Inno Setup removes anything. Abort leaves Vestige in Windows' list of apps, so that
  it can be uninstalled again. }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Helper, Listed: String;
  ExitCode: Integer;
begin
  if CurUninstallStep = usPostUninstall then
    RemoveEmptyFolder(ExpandConstant('{app}'));
  if CurUninstallStep <> usUninstall then
    Exit;
  Helper := ExpandConstant('{app}\{#HelperName}');
  if not FileExists(Helper) then
  begin
    Tell(Message('HelperMissing', Helper), mbError);
    Abort;
  end;
  ExitCode := RunHelper(Helper, 'set-aside');
  if ExitCode <> HelperDone then
  begin
    Tell(RefusalText(ExitCode, False), mbError);
    Abort;
  end;
  ExitCode := RunHelper(Helper, 'remove');
  if (ExitCode <> HelperDone) and (ExitCode <> HelperFilesLeft)
     and (ExitCode <> HelperFilesNotCopied) and (ExitCode <> HelperFolderLeft) then
  begin
    Tell(Message('UninstallNotFinished', ExpandConstant('{app}')), mbError);
    Abort;
  end;
  // They can be those of another copy: one installed while this one's drive was away.
  // Nothing listed means that the other copy was uninstalled; its options are then unknown,
  // so a desktop shortcut stays.
  Listed := AppListText('Inno Setup: App Path');
  if (Listed = '') or PathSame(RemoveBackslash(Listed), RemoveBackslash(ExpandConstant('{app}'))) then
    RemoveShortcutsAndFileType(AppListText('Inno Setup: Selected Tasks'));
  TellWhatStays(ExitCode);
end;
