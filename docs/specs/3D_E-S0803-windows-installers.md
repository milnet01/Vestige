# 3D_E-S0803 — Windows installers: a setup .exe and an .msi

**Status:** accepted (2026-12-29).
**Kind:** implement.
**Source:** ROADMAP 3D_E-S0803 (user-request-2026-12-29).
**Pairs with:** 3D_E-0729 (the updater, whose folder swap and file carrying this reuses).

Layman: on Windows, a normal setup program puts Vestige on the computer, with a Start menu entry, updates and a clean uninstall that never takes your own files with it.

## 1. Goal

Each release offers, beside the Windows zip, a setup `.exe` and an `.msi`.
Either one installs Vestige through a wizard, for the person running it,
without administrator rights. Vestige then starts from the Start menu, gets
updates, and uninstalls from Windows' list of apps. No install, update,
repair, change of version or uninstall deletes a file the user made or changed.

## 2. Problem

1. Windows has only a zip. The user picks a folder, makes shortcuts by hand and
   deletes the folder to uninstall, with whatever they saved in it.
2. The editor saves inside its own folder: `prefab_system.cpp` and
   `material_library.cpp` write under `assets/`, and shipped files can be edited
   in place. An ordinary installer overwrites changed files on upgrade and
   deletes them on uninstall.
3. The updater swaps the whole folder (3D_E-0729 §4.6). An installer's own list
   of files knows nothing of that swap.
4. The zip holds no Microsoft C++ runtime (`unzip -l` on the 0.1.79 zip), so on
   a computer without it Vestige does not start. `vestige.exe` has no icon and
   no version details.

## 3. Scope decisions (agreed with the user)

By the user, 2026-12-29: Windows gets both an `.exe` and an `.msi`, each with an
install wizard "with all the relevant options that go with that". Also by the
user, 2026-12-29: the `.exe` is finished first, and the `.msi` is made with WiX
7.0.1 built from its own source, in a copy this project keeps and maintains, so
that WiX's fee agreement does not apply (§4.8).

Decided here:

- **Only for the current user.** In Program Files a normal user cannot write,
  so saving a prefab or material fails, and so does the update, which makes its
  new folder beside the old one. Settings are unaffected (they live in
  `%LOCALAPPDATA%\Vestige`). "For everyone" would need the editor to save
  elsewhere first, so neither installer offers it.
- **The setup .exe is the recommended download**: it updates itself from inside
  Vestige and speaks more languages. The `.msi` is for those who want one.
- **One kind at a time.** Each installer refuses while the other's copy is
  present, and says to uninstall that first.
- **The zip stays**, unchanged in name and content, apart from §4.6's additions.

## 4. Design

### 4.1 Folders

```
%LOCALAPPDATA%\Programs\Vestige\      the folder the wizard asks for (the outer folder)
    unins000.exe, unins000.dat        setup .exe only
    vestige-setup-helper.exe          setup .exe only (§4.2)
    installed-by-msi.txt              .msi only (§4.5)
    app\                              exactly the zip's inner folder
```

The updater takes `app` as the install folder. Its swap therefore leaves the
uninstaller alone, its `app.old` and `app.update-*` folders stay inside the
outer folder, and the folder it must write beside `app` is always ours.
`app` holds the same `vestige.exe`, stamped `windows-zip`, as the zip.

The setup `.exe` refuses an outer folder it cannot write to, tested by making and
deleting a file in it. A folder that does not exist yet is made for the test and
taken away again: in `C:\` an ordinary user may make a folder but not a file. It also refuses
one below Program Files or Windows' own folder: a Setup started as administrator can
write there, but the Vestige it leaves cannot. In the `.msi` the helper's `rehearse`
refuses both.

### 4.2 The setup helper

`vestige-setup-helper.exe` does all work on the user's files, for both
installers. It is a new target, `app/setup_helper.cpp`, over functions in
`engine/update/setup_folders.{h,cpp}` that call the existing `planCarry`,
`carryUserFiles` and `moveLinks`. It is a windowed program (no console
flash), links the C++ runtime statically and needs no DLL beside it, because
the installers run it from a temporary folder.

`vestige-setup-helper.exe <verb> <outer folder> --quiet`, or `--say` in its place for
the `.msi`:

| Verb | What it does |
|---|---|
| `rehearse` | `.msi` only, before anything else: `set-aside` and at once `go-back`, so that a refusal has nothing to undo. Exits as `set-aside` does. Exit 4 for a first install in Program Files or Windows' folder. Exit 13 when the install could not be put back where it was: all files are in the folders named `app*`, and the next run puts it back. |
| `set-aside` | Refuses with exit 3 when a folder is not Vestige's, then with exit 2 while Vestige runs or updates (both below). Else, with a whole `app`: moves an existing `app.old` to `app.old-kept-<n>`, writes the mark, and renames `app` to `app.old`. With a half-made `app`: moves that to `app.old-kept-<n>` and keeps `app.old`, the version to go back to. With no `app`: writes the mark, making the outer folder if needed. Then it makes an `app` that holds only `vestige-folder.txt`, for the installer to fill. If it refuses or fails, `app` is where it was and the mark is deleted; with no `app` of Vestige's, a mark already there stays. If the renames cannot be undone it is exit 1, never 2. |
| `go-back` | Only if the mark matches the disk: moves the new `app` away, renames `app.old`, if there was an earlier version, back to `app`, deletes the mark, and the outer folder if empty. An `app` in which `planCarry` finds a file of the user's, or a link, becomes `app.old-kept-<n>`; any other is deleted. If the mark names an earlier version and there is no `app.old`, it only deletes the mark. Exit 2, changing nothing, while Vestige runs, also when it was started during the rename, and while another installer the mark names runs. Exit 3 when `app` is not Vestige's. Exit 12 when the new copy could not be deleted: the earlier version is back then, and the message and the log name the folder. |
| `carry` | Copies the user's files, and moves the links, from `app.old` and every `app.old-kept-<n>` into `app`, then deletes the mark, even if something could not be copied; that is exit 11. The old folders stay: Vestige's own `UpdateCleanup` checks and deletes them after its next start. Exit 1 when `app` is not whole, and, changing nothing, while another installer the mark names runs. |
| `remove` | After `set-aside`: carries the user's files into the new `app`, moves their links there, and deletes each old folder whose files and links all arrived. Exit 0: nothing of Vestige is left. Exit 10: user files remain in `app`. Exit 11: something could not be copied, so an old folder stays, whatever is in `app`. In both, the newest `release-manifest.txt` is kept in `app`; with no manifest anywhere, `vestige-folder.txt` stays there. Exit 12: all was copied, but something of Vestige's could not be deleted. Exit 1: not finished; every file of the user's is still in `app` or an old folder, and uninstalling again finishes it. So it is when the manifest could not be kept, before anything is deleted, and without the mark, while another installer the mark names runs, or when another helper kept working for 5 minutes. Deletes the updater's folders (3D_E-0729 §4.6), the `app.old-done-*` and the mark, then `app` and the outer folder if empty. |

Any other failure is exit 1. The helper never opens a window: one would open behind
the installer's, and with nobody there it would wait for ever. With `--say` it writes a
text for every exit but 0 on its output (`engine/update/setup_messages.cpp`), which the
`.msi` shows (§4.4); the `.exe` has texts of its own. A text says only what holds for
every way to that exit, names the folder or file that is in the way, and says that
Vestige or another setup runs only when one does. A quotation mark in the folder argument
is exit 1: the caller's quoting went wrong.

- **The mark is `vestige-setup.txt`** in the outer folder. Its first line says
  whether there was an earlier version. It guards `go-back`: after a refused
  `set-aside`, or one left by a power cut, `go-back` must not replace the current
  version by an older `app.old`. It is written before the rename of `app`, so
  that at every moment either the mark and `app.old` are both there or `app` was
  not moved. A file or folder of that name that setup did not write is the user's:
  `set-aside` gives exit 3 and touches nothing. One that cannot be opened, after 5
  seconds of trying, is exit 1 in every verb.
- **Whole or half-made.** `app` is whole when it holds every file its manifest
  lists, and is then the newest version whatever the mark says, because the user
  may have started it. Otherwise it is half-made when the mark says an install
  was at work, when it holds `vestige-folder.txt`, or when it has no manifest and
  `app.old` is whole, as an update that could not go back leaves them. `set-aside` puts that file in
  the new `app` before the installer copies anything; it goes once `app` is whole.
- **Whose folder, whose file: one rule**, for the helper and for Vestige's own
  clean-up (`engine/update/update_folders.h`). In doubt the file stays.
  - A folder is Vestige's when it is a real folder that is empty, or that holds
    `vestige.exe`, a `release-manifest.txt` that lists `vestige.exe`, or
    `vestige-folder.txt` with the text Vestige writes in it. Its name proves nothing,
    nor does the mark. Any other folder is not copied from, renamed or deleted: an
    update stops with a message when one is named `app.old` (3D_E-0729 §4.6), and
    `set-aside` gives exit 3 for one named `app`, `app.old` or `app.old-kept-<n>`, and
    the message names it. A delete takes the manifest and the note last, so that one
    that is cut short leaves the proof.
  - A file in such a folder is the user's, unless the folder's release manifest
    lists it with this content. For a folder without a manifest the new version's
    is asked, or in `remove` the newest old folder's. So what an older version
    shipped can end up in `your-files-from-<n>`: clutter, not a loss.
  - An `app.old` that holds neither `vestige.exe` nor a manifest that lists it is
    carried from, but is no version to go back to.
- **The running check looks at processes.** A rename does not fail while the
  program runs: measured on the `wintest` box (Windows 10, 2026-12-29), a folder
  holding a running `.exe` was renamed without error. It looks for programs in
  `app` and `app.old`, and again after the rename, which it undoes if it finds one.
  When Windows does not give the list of processes, that is exit 1. A folder with
  a file held open does refuse the rename; after 5 seconds of trying, for a virus
  scanner to let go, that is also exit 2.
- **An update at work** has no process in `app`: a script swaps the folders. It
  keeps its folder `app.update-<version>` until it is done, so such a folder
  changed in the last 5 minutes is exit 2 too. A script that takes longer than
  that is not noticed.
- **Two installers at once.** The mark also names the program that ran
  `set-aside`, by process number and file name. While that program runs, every
  verb from another changes nothing: `set-aside` and `go-back` are exit 2, `carry` and
  `remove` exit 1. Vestige's clean-up waits for a later start. The verbs themselves
  run one at a time (a named mutex); one that gets no turn within 5 minutes has the
  same exits.
- **Vestige started from another Windows account is not noticed**: Windows does
  not say where it was started. No file is lost by that; the folders are only
  renamed under it.
- **The manifest is kept with left-over files**, so that a later install still
  knows a changed shipped file is the user's (`planCarry`'s first rule).
- **Without any manifest nothing tells what was shipped**, as after a first install
  that was cut off before it was copied: `go-back` and `remove` then keep what was
  copied rather than guess.
- **Links are moved** (`moveLinks`), not made again: a normal account may not
  make a symbolic link. A link that could not be moved counts as not copied.
- **Vestige itself leaves everything alone while `app` is not whole**, with or
  without the mark (`UpdateCleanup`): setup may still need the old folders. In a
  whole `app` it finishes the install as `carry` would, and deletes the mark.
- A file or link whose place the new version takes goes to `your-files-from-<n>`, as in
  3D_E-0729 §4.6. Of several old versions of one file, the one changed last takes
  the path.
- **What was put elsewhere is said twice.** The helper writes a log in the
  settings folder (`%LOCALAPPDATA%\Vestige\logs`) that names each file. The
  Vestige started next finds them there as it checks the old folders, and shows
  one line in its Console, until it has deleted those folders.

Install, upgrade, reinstall and repair are all: `set-aside`, copy the new
files, and `carry` once nothing can fail any more; on failure `go-back`.
Uninstall is: `set-aside`, then `remove`.

What the installers' scripts must keep to:

- **`carry`'s exit 11 is not a failed install.** Vestige is installed, and each of
  its starts tries again. The script must not run `go-back` after `carry`, whatever
  its exit.
- **`remove`'s exit 1 is not an uninstall.** The setup `.exe`'s script stops there, so
  that Vestige stays in Windows' list of apps and can be uninstalled again.
- **A folder that ends in a backslash is passed with a dot after it**, as
  `"[INSTALLFOLDER]."`: a backslash before the closing quote would swallow the
  quote and `--quiet`.
- **`release-manifest.txt` is copied first where the installer allows an order**,
  so that a copy that is cut off can be told from the user's files.

### 4.3 The setup .exe

Inno Setup 7.1.1 (https://github.com/jrsoftware/issrc/releases/tag/is-7_1_1,
opened 2026-12-29), script `packaging/windows/vestige.iss`. `scripts/get_inno_setup.sh`
downloads `innosetup-7.1.1-x64.exe` and checks its sha256,
`8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0`.

Settings: `PrivilegesRequired=lowest`, no override;
`DefaultDirName={localappdata}\Programs\Vestige`; a fixed `AppId`;
`UsePreviousAppDir=yes`; `DisableDirPage=no`; `UninstallDisplayName=Vestige`;
`ChangesAssociations=yes`; `CloseApplications=no`, since closing Vestige from
outside can lose unsaved work; `MinVersion=10.0.18362`, the first Windows that
honours `cmake/utf8_code_page.manifest`; `RedirectionGuard=no`, since the helper
and the Vestige that Setup starts would inherit the guard, and then could not follow a
folder link the user made (a Setup started as administrator then follows such links
too); `SetupMutex`, one Setup at a time; `WizardStyle=modern dynamic`, which follows Windows' dark mode
and high-contrast colours, and a dialog font of 11 points instead of 9.

| Page | Options (default) |
|---|---|
| Language | English, German, Greek, Spanish, French, Hebrew, Italian, Brazilian Portuguese (the computer's own) |
| Welcome | — |
| Licence | `LICENSE`, to read (`InfoBeforeFile`). No choice to accept: the MIT licence asks for none, and the two radio buttons of `LicenseFile` can be unreadable in high contrast |
| Folder | §4.1; skipped on an upgrade, which reuses the folder even when `/DIR` names another. Shown when that folder is gone, as with a drive that was taken out; `DisableDirPage=auto` would leave no way on |
| Tasks | Desktop shortcut (off). Open `.scene` files with Vestige (on) |
| Ready, Installing | — |
| Finished | Start Vestige (on) |

The Start menu entry is always made, so it has no page: an app without one
cannot be found. These are Vestige's interface languages less Latin, for which
Inno has no translation. Greek is in Inno's "Unofficial" folder, so
`Greek.isl` is copied from the 7.1.1 tag into `packaging/windows/`. The task
and "start" texts are Inno's own translated messages. The script's own, in
`setup_messages.iss`, are the refusals (Vestige is running, another program's
folder, the other kind or a newer version is installed, a folder that cannot be
written to or made ready, an install that appeared meanwhile, a missing helper), what did not work (an install or uninstall that is not
finished, files not copied, an earlier version not put back), and where the user's
files and settings are.

Behaviour:

- `InitializeSetup` stops when the `.msi`'s registry value (§4.4) exists, or
  when the installed version is newer (`ComparePackedVersion`). That is the version
  in `vestige.exe`, or `DisplayVersion` when the program has none or is missing.
- `PrepareToInstall` looks again first, for another Setup or an update may have ended
  while this one waited, and stops too when Vestige is now in another folder. Then it
  runs `set-aside`; its error text stops Setup before
  anything is written. `CurStepChanged(ssPostInstall)` runs `carry`.
  `DeinitializeSetup` runs `go-back` if this run's `set-aside` exited 0 and
  Setup did not get as far as `carry`. When `carry` could not finish (exit 1), Setup
  says so on its last page, does not offer to start Vestige, and exits with 20.
- Files under `app` carry `uninsneveruninstall` and `ignoreversion`: the
  helper removes them, because the uninstall log lists the version first
  installed, not the one an update swapped in.
- `CurUninstallStepChanged(usUninstall)`, before the uninstaller removes
  anything itself, runs `set-aside`, calls `Abort` on any exit but 0, and then runs
  `remove`, with `Abort` on exit 1. On exit 10 or 11 the script shows where the user's files are, in `app`
  or also in the `app.old` folders beside it, and that settings stay in
  `%LOCALAPPDATA%\Vestige`. The uninstaller then removes its own files. At
  `usPostUninstall` the script removes the outer folder if it is empty and no link: Inno
  removes only a folder that Setup itself made, and with `uninsalwaysuninstall` also
  the link of a user who moved the folder elsewhere.
- Inno's own undoing of a failed upgrade deletes the shortcuts and registry entries it
  wrote, also those the earlier version had (INV-5). So they carry
  `uninsneveruninstall` or no uninstall flag, and the script removes them at an
  uninstall and when an upgrade switches the option off. `PrepareToInstall` notes what
  was there, and a failed Setup makes it that again: the earlier version's, a zip
  user's own shortcut, or another program's `.scene`. At an uninstall, a `.scene` type
  that another program has taken since stays.
- Inno asks with two radio buttons whether to restart when Windows still has to delete
  a file of Vestige's at its next start. In the wizard the script only says so instead
  (high contrast, as on the licence page). With `/VERYSILENT` Inno restarts without
  asking, unless `/NORESTART` is given. No other page has plain radio buttons or tick boxes: Inno
  draws those of the task list and the last page itself.
- Setup runs the helper with `--quiet` and shows its own translated text with
  `SuppressibleMsgBox`; the scenario script passes `/SUPPRESSMSGBOXES`, or a
  silent run would wait for a click.

### 4.4 The .msi

WiX Toolset, source `packaging/windows/vestige.wxs`, `Scope="perUser"`.
Built with our own build of WiX 7.0.1 (§4.8), by `scripts/build_windows_msi.py`.

`scripts/write_msi_files.py <staged folder> <out.wxs>` writes the file list, one
component per folder: a stable GUID (`uuid5` of the folder's path), a `HKCU`
registry value as key path and `RemoveFolder` rows, which Windows Installer
asks of a per-user package. `release-manifest.txt` has a component of its own, in the
first of two cabinets, so that it is copied first. WiX's own `<Files>` does not pass validation in a per-user package
(https://docs.firegiant.com/wix/schema/wxs/files/).

The wizard is `WixUI_FeatureTree`: welcome, licence, a tree of options with the
folder, ready, progress, finish. WixUI cannot show the licence without its tick box,
and its pages are hard to read in a dark contrast theme. So the same script changes
WiX's pages before they are compiled, and stops the build when one is not as it knows it:

- The tick box goes, and *Next* works at once: the licence is to read (§4.3). The text
  has the keyboard, so the arrow keys scroll it and Enter goes on.
- The pictures go: they are white, behind text that a dark theme makes white. The text
  is no longer marked as standing on a picture, which kept it black.
- Letters of 11 points, as in the `.exe`.
- Every control gets its place from `scripts/msi_wizard_layout.py`. Windows Installer
  measures pages in units that grow less than the letters when Windows enlarges
  everything, so each text has room even where a unit is 0.7 of a point. The build
  measures every text and stops at one that would be cut off. The pages fit a screen of
  1080 lines at 200 %.
- In an upgrade the Browse button is hidden, unless the folder's drive is away.

It differs from the `.exe` in these ways:

- **English only**: one `.msi` holds one language.
- The options are a tree (Vestige, always on; desktop shortcut, off; open
  `.scene` files, on), not tick boxes.
- **It does not update itself** (§4.5).

Rules:

- `HKCU\Software\Vestige\Msi`, value `InstallFolder`, records the outer folder.
  Every later run takes the folder from it: upgrade, repair, uninstall, and the
  old package's own uninstall in an upgrade. An upgrade hides the wizard's Browse
  button, which `WixUI_FeatureTree` shows in an upgrade: a new folder would
  leave the user's files behind.
- A launch condition refuses when the setup `.exe`'s uninstall entry exists.
- `MajorUpgrade` with `Schedule="afterInstallFinalize"`: the old version leaves
  Windows' list only once the new one is in place. Windows Installer cannot put an
  entry back there for a user who is no administrator, so any earlier place would lose
  it in a failed upgrade. An older package refuses to replace a newer one.
  `AllowSameVersionUpgrades="yes"`: a rebuilt `.msi` of the same version would
  otherwise install as a second entry.
- The helper runs as the user, from the package itself: inside
  `vestige-setup-actions.dll` (`app/setup_actions.cpp`), which starts it and hands its
  text to Windows Installer. Its deferred actions:
  `go-back` as the rollback of `set-aside`; `set-aside` before the first action that
  changes anything; `carry` and `remove` as commit actions, which run once nothing
  else can fail: an earlier `carry` would delete `vestige-setup.txt`, and a later
  failure could not go back. Both ignore exit codes, since a failed commit action makes
  Windows Installer roll back
  (https://learn.microsoft.com/en-us/windows/win32/msi/commit-custom-actions).
  Neither they nor `go-back` run when rollback is disabled (same page), so an
  error action stops install and uninstall when `RollbackDisabled` is set, and
  `PROMPTROLLBACKCOST=F` keeps a nearly full disk from disabling it.
- Before Windows Installer changes anything, the helper runs `rehearse`: Vestige
  running, or a file held open, is then refused with nothing to undo.
- **An exception to §4.2:** an uninstall whose `remove` ends with exit 1 still leaves
  the list of apps, because the commit actions come after Windows Installer has taken the
  entry out. The message says to install again in this folder, which finishes it.
- **The drive is away.** Windows Installer stops with an error of its own when the folder is
  on a drive that is not there, also in an uninstall. So a first action looks for the drive,
  or the shared folder, and without it does not take the recorded folder: an upgrade goes to
  the default folder and Browse is shown; an uninstall clears Windows' entries and leaves the
  files; a repair refuses, and says to connect the drive. The upgrade and the uninstall say
  at their end which folder they left.
- **A first install on a network, or on a drive that only the user's session has**, such as
  one made by `subst`, is refused: Windows Installer's service does not see it. Windows'
  `\\?\Global` folder has the drives that everyone sees, fixed and USB drives among them.
- A repair of one option repairs everything, and a removal of Vestige alone removes
  everything (`REINSTALL` and `REMOVE` become `ALL`): `app` is set aside as a whole.
- In an upgrade the old package's own uninstall runs last, with
  `UPGRADINGPRODUCTCODE` set. It runs no helper and deletes no files, for `app` is
  the new version's by then.
- **Messages.** Windows Installer shows the helper's text itself, in front and with the
  keyboard: as an error where the helper refuses, else as a note. With `/quiet` or
  `/passive` it shows none and nothing waits; its log always has the text.
- These actions run on install, repair and full uninstall only. `ARPNOMODIFY=1`: a change
  of options would set `app` aside without copying it back.
- `REINSTALLMODE` is forced to `amus`, so every file is written whatever its
  version number. This cannot overwrite the user's, which are aside.
- Shortcuts are plain ones, not advertised, which could start a repair unasked.
- `MSIRESTARTMANAGERCONTROL=Disable`, for the reason `CloseApplications=no` is.
- Version: the tag's three numbers, which is all Windows Installer compares.

**Measured** on the `wintest` box as an ordinary user, 2026-12-30, with the
packages that `build_windows_msi.py tests` makes:

- The scenario script passes (§7), with files that have version numbers among them. It also
  passes with administrator rights, which the CI runner has.
- Windows Installer writes a per-user package's entry in the list of apps under
  `HKLM`. The product itself is registered for the user only.
- The mark names Windows Installer's service, which starts the helper. With that
  program ended in the middle of an upgrade, `app`, `app.old` and the mark stayed, and
  the same package run again finished the upgrade with the user's file in place.
- `release-manifest.txt` is the first file in the package.
- The wizard by keyboard, plain and in a high contrast theme: all texts can be read.
- A drive that is away, with a letter made by `subst`.
- Why a drive that only the user's session has is refused, tried with `subst`: a first
  install there worked, but one over it stopped with error 1326 and an uninstall failed, as
  neither could keep its copies there. After that, the next uninstall left the shortcut and
  the registry values behind.

Not known:

- Whether Windows Installer runs `go-back` after a power cut, once the computer is on
  again. `go-back` is safe to run twice.
- What an ordinary user sees when an install fails after `RegisterProduct`, near its
  end: Windows Installer may leave an entry in the list of apps, which an uninstall or
  another install clears. No file is lost.
- A start of the real Vestige while the `.msi` still works. The rule of §4.2 has unit
  tests; it was not tried with Windows Installer.
- The wizard on Windows itself with larger letters. It was seen there at 100 %, and on Wine
  at 175 %, where every text on the pages looked at was whole, titles too; Wine does not fill
  in the texts about the chosen option. Measured on Windows 10 without changing its settings, a
  unit is at least 0.92 of a point from 100 to 250 %, and the letters are no wider than the
  build reckons.

### 4.5 Updates

**Setup .exe: the existing folder swap, unchanged.** The updater downloads the
zip, as for a zip copy. It swaps `app` whole, watches the new version for 20 s
and goes back if it fails; a silent setup run offers neither. Nothing about
the `.exe` copy needs detecting for that.

What the swap leaves wrong is the version in Windows' list of apps. So at each
start `UpdateCleanup` writes the running version to `DisplayVersion` in
`HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\<AppId>_is1`, if that
key's `InstallLocation`, which Inno writes with a `\` at the end, is the folder
holding `app`. A version that was swapped back corrects it again when it starts.

**.msi: a download page.** Windows Installer must not have its files changed
behind its back, or its repair and uninstall go wrong. New
`InstallKind::WindowsMsi`: `detectInstall` returns it for a `windows-zip` stamp
when `installed-by-msi.txt` lies in the folder above the executable's. It has no
installer and no asset suffix, so `UpdateService::check` offers the new version
with its notes and `UpdateDialog` shows *Open download page*, as for the Linux
tarball. `cleanupAfterUpdate` and the sweep of leftovers accept this kind too.

**Copies already out there (0.1.76 to 0.1.79)** choose the one asset whose name
ends in `-windows-x86_64.zip`. The new names end in `-windows-x86_64-setup.exe`,
`-windows-x86_64.msi` and those with `.sig`, so they still find exactly one.

### 4.6 The program itself

- `packaging/windows/vestige.ico`, made once from `packaging/vestige.png`
  (16 to 256 pixels) and committed.
- `packaging/windows/vestige.rc.in`, configured with `VESTIGE_ENGINE_VERSION`:
  version details, and the icon under the name `GLFW_ICON`, which GLFW 3.4 loads
  for the window as well (`src/win32_window.c`, read 2026-12-29).
- A Windows release build writes its log files in `logs`, and `imgui.ini`, in
  `ConfigPath::getConfigDir()`, `%LOCALAPPDATA%\Vestige`. Today both go to the
  folder Vestige is started in (`Logger::openLogFile("logs")`, ImGui's default).
  In `app` they would count as the user's files, so no uninstall would be clean.
- The release job copies the x64 `Microsoft.VC143.CRT` DLLs from Visual Studio's
  `VC\Redist` folder beside `vestige.exe`, before the manifest is written.
  Microsoft allows this
  (https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution,
  opened 2026-12-29).

**Opening `.scene` files.** Under `HKCU\Software\Classes`: `Vestige.scene` with
the icon and the command `"<app>\vestige.exe" "%1"`, which `cli_args.cpp`
already accepts as the scene to open; and `.scene`, whose default value is
`Vestige.scene`. Windows puts the user's own choice of program above this. Both
are removed at uninstall.

### 4.7 The user's files, case by case

| Case | What happens |
|---|---|
| New version over an old one, same version again, repair | Files set aside, then carried back (§4.2). |
| Uninstall | Shipped, unchanged files go. Files the user made or changed stay at their paths in `app`, and a message says where. |
| Install again in the same folder | The files left there are carried into the new version. |
| From `.exe` to `.msi` or back | Uninstall one, install the other. The default folder is the same, so the files return by themselves. |
| From the zip | The zip's folder is not touched. Settings are shared. The user copies saved files across; README says which folders. |
| An older version over a newer one | Refused: the older one may not read the newer one's files. |

### 4.8 Building and signing

In `release.yml`'s Windows job, after the zip and from the same staged folder:

1. Build WiX, then `vestige-<v>-windows-x86_64-setup.exe` and
   `vestige-<v>-windows-x86_64.msi`. `wix msi validate`
   runs Microsoft's rules on the `.msi`; `build_windows_msi.py` names those left out
   and why.
2. Run `scripts/test_windows_installers.ps1` on both (§7).
3. Sign and verify both with `tools/sign_release.py` in the existing step, so
   that every download still has a `.sig`. The updater does not use these two.
4. Attach both and their `.sig` files to the draft.

The job's `fail_on_unmatched_files: true` then keeps a release without either
installer private. The installers carry no Windows code
signature, so SmartScreen warns, for each new release again.

**WiX is built from source.** Read in the v7.0.1 source and its `OSMFEULA.txt`,
2026-12-29:

- Binaries one compiles oneself need no agreement (`OSMFEULA.txt`, section 4).
- The source still checks for the agreement, in
  `src/internal/targets/CheckLicenseAcceptance.targets` and in
  `RequiresEulaAcceptance` in
  `src/wix/WixToolset.Core/CommandLine/CommandLine.cs`. Our copy takes that check
  out.
- WiX's own project files are not used: they accept the agreement for themselves
  (`src/Directory.csproj.props`) and need NuGet packages.
- WiX's licence, MS-RL, asks in section 3(A) that the source and licence of any
  WiX file that ends up in our `.msi` are offered. That is the wizard's pages, their
  texts and four icons; `THIRD_PARTY_NOTICES.md` names them and holds the licence.

`scripts/build_wix.py` does it, on Windows and on Linux with Wine. It downloads two
files, both by SHA-256: WiX's source, and Microsoft's .NET SDK. It deletes the ready-made
programs in the source, one of which is WiX 3's `wix.dll`; applies
`packaging/windows/wix/no-fee-agreement.patch`; and compiles `wix.dll` and
`wixnative.exe` with the project files beside the patch, which name no package and no
place to get one. It stops when a package was used, when there is any other program in the
result, or when the words of the agreement are still in it. One file is used as it came in
that source: `darice.cub`, Microsoft's rules for `wix msi validate`. It only reads our
`.msi`, and nothing of it is shipped.

## 5. Invariants

"Scenario script" is `scripts/test_windows_installers.ps1`, run on both
installers unless one is named.

- **INV-1** — Neither installer asks for administrator rights, and neither
  writes outside the outer folder, the user's Start menu and desktop, the
  helper's log in the settings folder, and `HKCU`. Windows Installer's own records of
  an `.msi` are its business (§4.4).
  *Test:* the scenario script runs on the `wintest` box as a normal, not
  elevated, process, then finds the app installed for this user only: the `.exe` in
  `HKCU`'s list, the `.msi` among the user's products of Windows Installer.
  *Breaks when:* a scope or privilege setting is changed to per-machine.
- **INV-2** — After an install, `app` holds every file of the staged folder's
  manifest with its listed hash, and `vestige.exe --help` exits 0.
  *Test:* scenario script.
  *Breaks when:* `write_msi_files.py` skips a file, or a needed DLL is missing.
- **INV-3** — An upgrade, a same-version reinstall and an `.msi` repair keep
  every file the user added or changed, at its path or under
  `your-files-from-<n>`.
  *Test:* scenario script: an added prefab, a changed shipped prefab, a changed
  shipped texture and a file with a Hebrew name, before and after each; in the
  default folder and in another one, given only at the first install.
  *Breaks when:* the installer writes over `app` without `set-aside`.
- **INV-4** — An uninstall leaves exactly the user's files and the manifest, and
  with no user files leaves no outer folder; also after Vestige has run, and after
  an update swapped `app` for a version with other files.
  *Test:* scenario script, in both folders of INV-3; the swap case, for the setup
  `.exe` only, replaces `app` by a second staged tree that adds one file and drops one.
  *Breaks when:* removal follows the installer's list of files instead of the
  manifest in `app`.
- **INV-5** — A failed or cancelled install leaves the earlier version runnable
  and the user's files in `app`; with no earlier version, it leaves no `app`.
  *Test:* `tests/test_setup_folders.cpp` for `go-back`; the scenario script fails
  an upgrade by a test-only build option that stops after the files are copied.
  *Breaks when:* `go-back` is not wired to the installer's failure path.
- **INV-6** — `go-back` changes no folder unless the last `set-aside` succeeded.
  *Test:* `tests/test_setup_folders.cpp`: `app`, an older `app.old` and a left-over
  `vestige-setup.txt`, a refused `set-aside`, then `go-back`; both folders are
  unchanged. The same start with a half-made `app`, `set-aside` not refused, then
  `go-back`: `app` is the older `app.old`. `go-back` twice: the second changes
  nothing.
  *Breaks when:* `go-back` takes the presence of `app.old` as its sign.
- **INV-7** — While Vestige runs, every installer action refuses and changes
  nothing.
  *Test:* scenario script, with the stand-in program running from `app`.
  *Breaks when:* the check relies on the rename failing (§4.2).
- **INV-8** — After an update of a setup `.exe` copy, Windows' list of apps shows
  the running version; a copy in another folder does not change that entry.
  *Test:* `tests/test_update_installer.cpp`, Windows only, on a throwaway `HKCU`
  key passed in, its `InstallLocation` ending in `\`.
  *Breaks when:* the folder comparison is dropped, so that a zip copy writes too.
- **INV-9** — An `.msi` copy is offered the download page and never downloads or
  swaps.
  *Test:* `tests/test_update_installer.cpp`: `detectInstall` with the marker gives
  `WindowsMsi` and `installerFor` gives null;
  `tests/test_update_service.cpp`: the offer is `Available` with no asset.
  *Breaks when:* the marker is looked for in `app`, where a swap or a carry could
  add or lose it.
- **INV-10** — With all the new assets in a release, `selectAsset` still finds
  exactly one zip.
  *Test:* `tests/test_update_core.cpp`, on the full list of names from §4.8.
  *Breaks when:* a new asset's name ends in `-windows-x86_64.zip`.
- **INV-11** — Each installer refuses while the other's copy is installed, and
  refuses to replace a newer version.
  *Test:* scenario script, both orders.
  *Breaks when:* the `AppId` or the `.msi`'s registry value differs between the
  two scripts.
- **INV-12** — The helper loads no DLL that Windows itself does not have.
  *Test:* the release job runs `dumpbin /dependents` on it and fails on
  `VCRUNTIME*`, `MSVCP*` or `OpenAL32`.
  *Breaks when:* it is linked against `vestige_engine` with the shared runtime.
- **INV-13** — The staged folder holds `vcruntime140.dll`, `vcruntime140_1.dll`
  and `msvcp140.dll`.
  *Test:* the staging step fails when one is missing.
  *Breaks when:* a new Visual Studio moves the folder and the copy finds nothing.
- **INV-14** — `set-aside` leaves an `app`, `app.old` or `app.old-kept-<n>` that
  holds another program as it was, and no other verb touches one.
  *Test:* `tests/test_setup_folders.cpp`: each with some other program's files
  gives exit 3 and is unchanged, also with a left-over mark;
  `tests/test_update_carry.cpp` does the same for Vestige's clean-up.
  *Breaks when:* a folder is taken for Vestige's by its name or by the mark.
- **INV-15** — A power cut before any change to the disk, in any verb or while the
  files are copied, loses no file of the user's, whichever verb runs next; and
  the next install works.
  Every copy is on the disk before its original is deleted.
  *Test:* `tests/test_setup_folders.cpp`, `PowerCutTest`: stops an install, a
  failed install and an uninstall before each change in turn, runs each verb,
  and looks for the content of every user file under the outer folder.
  *Breaks when:* a step deletes or replaces a folder before its files are
  elsewhere, or a mark outlives what it describes.

The helper deletes files under a folder name given on its command line. It
accepts only an absolute path, touches only `app`, `app.*` and `vestige-setup.txt`
(with the temporary name it is written under) in it, and never follows a link or junction, as `planCarry` already does not
(`tests/test_setup_folders.cpp`).

## 6. Failure modes

| When | Result |
|---|---|
| Vestige is running or updating | The installer says to close it and try again; nothing changed. |
| Disk full while copying | The install fails, `go-back` restores the old version. |
| Power cut in the middle | `app.old` holds the old version and the user's files. Running the installer again carries from it and from the half-made `app`; if that run fails too, the old version comes back. Starting Vestige instead finishes the install if everything was copied (§4.2). |
| `carry` cannot copy a file or move a link | Exit 11. `app.old` stays, and each start tries again. When only a link is left, a start deletes the files in `app.old` and keeps the link there (3D_E-0729 §4.6). |
| `remove` cannot copy a file | The old folder stays, and a message says so (exit 11). |
| `remove` cannot delete an old folder, because a file in it is open | It stays, and a message names it (exit 12). |
| `remove` is cut short or cannot keep the manifest | Exit 1: the message says Vestige was not removed completely, and to uninstall again. |
| Two installers run at once | A second setup `.exe` asks to close the first. If the first is itself asking something then, it can show an "access violation" and work on after OK. Seen on Windows 10 when a program brought the windows to the front, not in ten rounds with a mouse; the cause is not known. Ruled out: `SetupMutex` (it came without it too) and any harm to files while copying, after Yes and after No. It did not come with Inno's own window style off (`/NOSTYLE`). Otherwise the second one's `set-aside` is refused (exit 2), and its other verbs change nothing; the first is not disturbed. |
| The user deletes the outer folder by hand | The setup `.exe`'s entry stays in the list of apps and cannot run; installing again repairs it. The `.msi` uninstalls normally. |
| The drive with Vestige is away, a second copy is installed elsewhere, and the drive comes back | Windows' list has one entry for both. Uninstalling the first copy by its own `unins000.exe` leaves the second one's shortcuts, but takes the entry, which Inno removes itself; installing the second again brings it back. Uninstalling the second without the entry takes the Start menu entry and the file type too, but leaves a desktop shortcut. No file is lost. |
| A first install is killed, and the next Setup is cancelled | The shortcuts and file type of the killed one stay, since Setup cannot tell them from the user's. A Setup that finishes, or an uninstall after it, clears them. |
| Something else already opens `.scene` | The user's own choice in Windows wins. |
| A path grows past 260 characters, as `app.old` is longer than `app` | The file stays in the old folder, as one that cannot be copied. |
| Installer blocked by SmartScreen | *More info → Run anyway*, as TESTING.md says for the zip. |

## 7. Tests

Unit tests, on Linux and Windows: `tests/test_setup_folders.cpp` (INV-5, INV-6,
INV-14, INV-15), `tests/test_update_carry.cpp` (INV-14), `tests/test_update_installer.cpp` (INV-8, INV-9),
`tests/test_update_service.cpp` (INV-9), `tests/test_update_core.cpp` (INV-10).
`tests/test_msi_files.py` checks
that the written list names each staged file once and gives the same GUIDs twice, how the
wizard's pages are changed, that nothing on a page covers another thing or leaves the
page, that WiX is built from a checkout with Windows' line ends too, and that nothing here
accepts WiX's agreement. The wizard's texts are measured in each build of the `.msi`, for
WiX's own are only there.

The scenario script covers INV-1 to INV-5, INV-7 and INV-11. It takes built
installers, installs silently (`/VERYSILENT`, `msiexec /qn`), and works on real
Windows only. It runs in three places:

- **`ci.yml`, Windows job:** on two small installers of each kind, versions
  0.0.1 and 0.0.2, built by the same two scripts from a tiny staged folder whose
  `vestige.exe` is `update_swap_stand_in`. It gains two arguments that write
  nothing: `--help` exits 0, `--stay <milliseconds>` runs that long (INV-7).
- **`release.yml`:** on the real installers: install, `--help`, uninstall. The
  runner has no OpenGL 4.5, so the window cannot open there.
- **The project's Windows computer:** `scripts/wintest_installers.sh`, in the
  shape of `scripts/wintest_update_swap.sh`, runs all scenarios, but through a
  scheduled task in the logged-on user's session, as `scripts/wintest.sh` does: a
  plain ssh session there has more rights, so it could not show INV-1. It also
  installs the real installers, lets the real editor open and close, and
  uninstalls: nothing may be left (INV-4). PowerShell in
  these scripts uses literal paths, and long names for the temporary folder.

`scripts/local-ci.sh` cannot run it (Wine is not Windows Installer) and says so.

By hand on the Windows computer, before the item closes: each wizard clicked
through, in English and in Hebrew for the `.exe`; the wizard in a contrast theme, with its
language list, its message boxes and the uninstaller's question; two
of the setup `.exe` open at once, and an upgrade while the wizard waits; the window opens from the
Start menu and from a double-clicked `.scene`; the icon shows; and a setup
`.exe` copy updates itself to the next real release.

Each test is seen to fail first.

## 8. Alternatives considered (and rejected)

- **Run the new setup silently as the update.** It keeps the installer's records
  right by itself, but overwrites files in place, so a full disk or a new
  version that does not start leaves no working Vestige; and it is a second
  signed download for the updater to choose.
- **`unins000.exe` inside the swapped folder.** `planCarry` would carry it as if
  it were the user's file, and its list would be the old version's.
- **The file work in Pascal for the `.exe` and in PowerShell for the `.msi`.** Two
  copies of the rule that protects the user's files, neither testable on Linux.
- **An `.msi` that only runs the setup `.exe`.** Two entries in the list of apps,
  and an uninstall that removes one of them.
- **Let the `.msi` copy update by the swap.** Repair would restore the old
  version's files.
- **Allow both kinds side by side, with a warning.** They share settings and the
  `.scene` link, and the default folder is what carries files between them.
- **A wizard page that brings files from a zip copy.** Worth adding if users ask;
  the zip folder is not touched meanwhile.
- **Ask Windows to close a running Vestige.** Unsaved work could be lost.

## 9. Out of scope

- Installing for all users — needs the editor to save outside its own folder;
  deferred, not yet queued.
- Windows code signing, for which the SignPath Foundation route exists —
  deferred, not yet queued.
- Hiding the console window that opens with `vestige.exe` — deferred, not yet
  queued.
- winget, the Microsoft Store, ARM — deferred, not yet queued.
- An `.msi` in other languages — deferred, not yet queued.

## 10. What checks this

| Rule | What catches a breach |
|------|----------------------|
| INV-1 | Scenario script on the Windows computer; the CI runner is an administrator, so it cannot tell |
| §4.4, what the `.msi`'s own actions say and decide | `tests/test_setup_msi.cpp`, scenario script |
| No file of the installers gets into the zip | `scripts/test_workflow_hardening.py`, `release.yml` |
| INV-2, INV-3, INV-4, INV-7, INV-11 | Scenario script in `ci.yml` |
| INV-4, once the real editor has run | `scripts/wintest_installers.sh` |
| INV-5 | `tests/test_setup_folders.cpp`, scenario script |
| INV-6, INV-14, INV-15 | `tests/test_setup_folders.cpp`; INV-14 also `tests/test_update_carry.cpp` |
| INV-8 | `tests/test_update_installer.cpp`, on Windows; that a start of the editor does it, `scripts/wintest_installers.sh` |
| INV-9 | `tests/test_update_installer.cpp`, `tests/test_update_service.cpp` |
| INV-10 | `tests/test_update_core.cpp` |
| INV-12, INV-13 | `release.yml` |
| The wizard's pages, languages and icon | **nothing** automatic — by hand (§7) |
| A computer without the C++ runtime starts Vestige | **Partial:** INV-13 checks the files are there; both Windows machines have the runtime |

## 11. Cross-doc impact

- `README.md`: the download table lists the setup `.exe` first, then the `.msi`,
  then the zip; what uninstalling leaves; moving from the zip.
- `TESTING.md`: the list of downloads, first run on Windows (SmartScreen on the
  installers; the "missing `vcruntime140.dll`" note goes).
- `RELEASING.md`: what the Windows job builds and signs; the manual checks.
- `THIRD_PARTY_NOTICES.md`: the Microsoft C++ runtime, Inno Setup, WiX.
- `docs/specs/3D_E-0729-self-update.md` §4.6: `WindowsMsi`, and `DisplayVersion`.
- `SECURITY.md`: the installers are not code-signed and have `.sig` files.
- `CHANGELOG.md`. `release.yml`'s header comment.

## 12. Cold-eyes loop log

Rows live in `../reviews/3D_E-S0803-windows-installers-loop-log.md`.

## 13. Open questions

None.

## 14. Resource cost

Two more downloads per release, each about the size of the zip (103 MB for
0.1.79). An installed copy takes about 121 MB; an upgrade needs that twice until
the next start. New build tools: Inno Setup, Microsoft's .NET SDK, and our
copy of WiX, which we maintain. New shipped
files: the C++ runtime DLLs, and the helper inside the installers.
Nothing is added to the running program but one registry write per start.

## 15. Migration / compatibility

Zip copies, old and new, behave as before, but for §4.6: logs move, and the
window layout starts afresh once. No settings change. The names
`app`, `installed-by-msi.txt`, the `AppId`, the `.msi`'s upgrade code and its
registry value are fixed once released: later versions find earlier installs by
them.
