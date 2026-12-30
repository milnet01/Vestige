# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# Installs, upgrades, breaks and uninstalls Vestige with its Windows setup .exe and its
# .msi, and checks what is left (3D_E-S0803, spec sections 5 and 7). Real Windows only.
#
#   -Tests <folder>                 the two small versions of each kind that
#                                   "build_windows_setup.py tests" and then
#                                   "build_windows_msi.py tests" wrote
#   -Real <setup.exe> -RealMsi <.msi> -Stage <dir>
#                                   a release's own installers, one or both, and its
#                                   staged folder: install, start with --help, uninstall
#   -OpenEditor                     with a real one: also open and close the editor, which
#                                   needs a desktop with OpenGL 4.5
#   -Only <exe or msi>              with -Tests: one kind only
#   -Ordinary                       fail unless this runs without administrator rights
#
# It works in Vestige's own places: the default folder, the Start menu, the desktop and
# the .scene file type. So it stops at once when Vestige is installed already. Settings
# and logs go to a folder of its own; only Windows Installer, which knows nothing of that,
# has the setup helper write its logs among the user's. Those are cleared away at the end.
param([string]$Tests, [string]$Real, [string]$RealMsi, [string]$Stage, [switch]$OpenEditor, [switch]$Ordinary,
    [ValidateSet('', 'exe', 'msi')][string]$Only = '')
$ErrorActionPreference = 'Stop'
$script:failed = 0

$appId = '{F85A0794-4979-4402-8556-F80B699EBCCB}_is1'
$appList = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall'
$everyonesAppList = 'HKLM:\Software\Microsoft\Windows\CurrentVersion\Uninstall'
$listKey = "$appList\$appId"
$msiKey = 'HKCU:\Software\Vestige\Msi'
$sceneKey = 'HKCU:\Software\Classes\.scene'
$setupMutex = 'VestigeSetup-F85A0794-4979-4402-8556-F80B699EBCCB'  # as in vestige.iss
$defaultOuter = Join-Path $env:LOCALAPPDATA 'Programs\Vestige'
$startMenu = Join-Path ([Environment]::GetFolderPath('Programs')) 'Vestige.lnk'
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'Vestige.lnk'
# Not $env:TEMP, which can have a short name in it, as RUNNER~1.
$work = Join-Path $env:LOCALAPPDATA ('Temp\vestige-setup-test-' + $PID)
$hebrew = [string][char]0x05D3 + [char]0x05D2 + [char]0x05DD

function Check([string]$what, [bool]$ok) {
    if ($ok) { Write-Output "  ok    $what" } else { Write-Output "  FAIL  $what"; $script:failed++ }
}
function Put([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    [IO.File]::WriteAllText($path, $text)
}
function Get-Text([string]$path) {
    if ([IO.File]::Exists($path)) { [IO.File]::ReadAllText($path) } else { '' }
}
# Every file in a folder with its content's hash, in one text.
function Get-Listing([string]$folder) {
    if (-not (Test-Path -LiteralPath $folder)) { return 'no folder' }
    (Get-ChildItem -LiteralPath $folder -Recurse -File -Force | ForEach-Object {
        $_.FullName.Substring($folder.Length) + ' ' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash
    } | Sort-Object) -join "`n"
}
# The text of every file in the outer folder, to look for the user's.
function Get-Texts([string]$outer) {
    if (-not (Test-Path -LiteralPath $outer)) { return @() }
    @(Get-ChildItem -LiteralPath $outer -Recurse -File -Force | Where-Object { $_.Length -lt 200 } |
        ForEach-Object { [IO.File]::ReadAllText($_.FullName) })
}
# Which installer the checks use: 'exe' or 'msi'.
$script:kind = 'exe'
# Silent, with a log as the setup .exe's. The first argument says what to do with what.
function Invoke-Msi([string[]]$what, [string]$logName, [string[]]$more = @()) {
    $log = Join-Path $work $logName
    if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }
    $all = $what + @('/qn', '/norestart', '/l*v', "`"$log`"") + $more
    (Start-Process -FilePath 'msiexec.exe' -ArgumentList $all -Wait -PassThru).ExitCode
}
# With /passive, which shows a window with its progress and asks nothing: whether it ends by itself. A window that waits for somebody would keep it for ever.
function Test-PassiveEnds([string[]]$what) {
    $all = $what + @('/passive', '/norestart', '/l*v', "`"$(Join-Path $work 'passive.log')`"")
    $process = Start-Process -FilePath 'msiexec.exe' -ArgumentList $all -PassThru
    $null = $process.Handle  # else it does not tell its exit code
    if ($process.WaitForExit(120000)) { return $process.ExitCode -eq 0 }
    Stop-Process -Id $process.Id
    $false
}
# The .msi's entry in Windows' list of apps, which has a new name in each package; or nothing.
# Windows Installer writes it among everyone's, also for a package that is for one user.
function Get-MsiKey {
    foreach ($key in @(Get-ChildItem -LiteralPath $appList, $everyonesAppList -ErrorAction SilentlyContinue)) {
        $entry = Get-ItemProperty -LiteralPath $key.PSPath
        if ($entry.DisplayName -eq 'Vestige' -and $entry.WindowsInstaller -eq 1) { return $key.PSPath }
    }
}
function Test-MsiProduct([string]$products) {
    foreach ($key in @(Get-ChildItem -LiteralPath $products -ErrorAction SilentlyContinue)) {
        if ((Get-ItemProperty -LiteralPath $key.PSPath).ProductName -eq 'Vestige') { return $true }
    }
    $false
}
function Invoke-Setup([string]$setup, [string[]]$more = @()) {
    if ($setup -like '*.msi') { return Invoke-Msi @('/i', "`"$setup`"") 'setup.log' $more }
    $log = Join-Path $work 'setup.log'
    $all = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/LANG=en', "/LOG=`"$log`"") + $more
    (Start-Process -FilePath $setup -ArgumentList $all -Wait -PassThru).ExitCode
}
# The uninstaller goes on in a copy of itself, which Start-Process -Wait waits for.
function Invoke-Uninstall([string]$outer) {
    if ($script:kind -eq 'msi') {
        $key = Get-MsiKey
        if (-not $key) { return -1 }
        return Invoke-Msi @('/x', (Split-Path -Leaf $key)) 'uninstall.log'
    }
    $uninstaller = Join-Path $outer 'unins000.exe'
    if (-not (Test-Path -LiteralPath $uninstaller)) { return -1 }
    $log = Join-Path $work 'uninstall.log'
    $code = (Start-Process -FilePath $uninstaller -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$log`"" -Wait -PassThru).ExitCode
    # The uninstaller itself goes a moment after it ended.
    if ($code -eq 0) {
        for ($i = 0; $i -lt 100 -and (Test-Path -LiteralPath $uninstaller); $i++) { Start-Sleep -Milliseconds 100 }
    }
    $code
}
# What the installer put on the computer outside its folder.
function Get-Traces {
    $scene = (Get-ItemProperty -LiteralPath $sceneKey -ErrorAction SilentlyContinue).'(default)'
    $found = @()
    if ((Test-Path -LiteralPath $listKey) -or (Get-MsiKey)) { $found += 'list of apps' }
    if (Test-Path -LiteralPath $startMenu) { $found += 'Start menu' }
    if (Test-Path -LiteralPath $desktop) { $found += 'desktop' }
    if ($scene -eq 'Vestige.scene') { $found += '.scene' }
    if (Test-Path -LiteralPath 'HKCU:\Software\Classes\Vestige.scene') { $found += 'Vestige.scene' }
    if (Test-Path -LiteralPath $msiKey) { $found += 'folder of the .msi' }
    $found -join ', '
}
$installedTraces = 'list of apps, Start menu, .scene, Vestige.scene'
function Get-ShownVersion {
    $key = if ($script:kind -eq 'msi') { Get-MsiKey } else { $listKey }
    if ($key) { (Get-ItemProperty -LiteralPath $key -ErrorAction SilentlyContinue).DisplayVersion }
}
function Test-MatchesManifest([string]$app, [string]$stage, [string[]]$except = @()) {
    $lines = [IO.File]::ReadAllLines((Join-Path $stage 'release-manifest.txt'))
    if ($lines.Count -lt 5) { return $false }
    foreach ($line in $lines) {
        if ($except -contains $line.Substring(66).Replace('/', '\')) { continue }
        $path = Join-Path $app $line.Substring(66)
        if (-not (Test-Path -LiteralPath $path)) { return $false }
        if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $line.Substring(0, 64)) { return $false }
    }
    $true
}
# Whether the last setup.log or uninstall.log holds this text: what a silent run would have shown.
function Test-LogSays([string]$log, [string]$text) {
    [IO.File]::ReadAllText((Join-Path $work $log)).Contains($text)
}
function Test-Starts([string]$outer) {
    $process = Start-Process -FilePath (Join-Path $outer 'app\vestige.exe') -ArgumentList '--help' -Wait -PassThru -WindowStyle Hidden
    $process.ExitCode -eq 0
}

# The user's own work, in every way INV-3 names.
$userFiles = [ordered]@{
    'assets\prefabs\mine.json' = 'my prefab'
    'assets\prefabs\shipped.json' = 'my change to a shipped prefab'
    'assets\textures\shipped.png' = 'my change to a shipped texture'
}
$userFiles["assets\models\$hebrew.glb"] = 'my model'
function Add-UserFiles([string]$outer) {
    foreach ($name in $userFiles.Keys) { Put (Join-Path $outer "app\$name") $userFiles[$name] }
}
function Test-UserFilesKept([string]$outer) {
    $texts = Get-Texts (Join-Path $outer 'app')
    foreach ($text in $userFiles.Values) { if ($texts -notcontains $text) { return $false } }
    (Get-Text (Join-Path $outer 'app\assets\prefabs\mine.json')) -eq 'my prefab' -and
        (Get-Text (Join-Path $outer "app\assets\models\$hebrew.glb")) -eq 'my model'
}

# INV-1 to INV-4 in one folder. $folderOption is given to the first install only.
function Test-WholeLife([string]$outer, [string[]]$folderOption) {
    $app = Join-Path $outer 'app'
    Check 'the first install ends with 0' ((Invoke-Setup $setup1 $folderOption) -eq 0)
    Check 'INV-2 every file is there as shipped' (Test-MatchesManifest $app $stage1)
    Check 'INV-2 it starts' (Test-Starts $outer)
    Check 'it is in the list of apps' ((Get-ShownVersion) -eq '0.0.1')
    if ($script:kind -eq 'msi') {
        # What Windows Installer has for this user, and for the computer.
        $mine = Test-MsiProduct 'HKCU:\Software\Microsoft\Installer\Products'
        Check 'INV-1 it is installed for this user only' ($mine -and -not (Test-MsiProduct 'HKLM:\Software\Classes\Installer\Products'))
    } else {
        Check "INV-1 it is not in everyone's list" (-not (Test-Path -LiteralPath "$everyonesAppList\$appId") -and
            -not (Test-Path -LiteralPath "HKLM:\Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\$appId"))
    }
    Check 'the Start menu and .scene files know it, the desktop does not' ((Get-Traces) -eq $installedTraces)
    $command = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Classes\Vestige.scene\shell\open\command').'(default)'
    Check 'a double-clicked .scene opens in this copy' ($command -eq "`"$app\vestige.exe`" `"%1`"")

    Add-UserFiles $outer
    Check 'the same version again ends with 0' ((Invoke-Setup $setupAgain) -eq 0)
    Check 'INV-3 it keeps the files of the user' (Test-UserFilesKept $outer)
    Check "it is once in the list of apps, with the same shortcuts: $(Get-Traces)" ((Get-ShownVersion) -eq '0.0.1' -and
        (Get-Traces) -eq $installedTraces)
    if ($script:kind -eq 'msi') {
        $missing = Join-Path $app 'assets\textures\same.png'
        Remove-Item -LiteralPath $missing
        Check 'a repair ends with 0' ((Invoke-Msi @('/f', (Split-Path -Leaf (Get-MsiKey))) 'setup.log') -eq 0)
        Check 'it brings a missing file back' ((Get-Text $missing) -eq 'the same in both')
        Check 'INV-3 it keeps the files of the user' (Test-UserFilesKept $outer)
    }
    Check 'the upgrade ends with 0' ((Invoke-Setup $setup2) -eq 0)
    Check 'INV-3 the upgrade keeps the files of the user' (Test-UserFilesKept $outer)
    Check 'the upgrade is in the same folder, whole' ((Get-Text (Join-Path $app 'assets\only-new.txt')) -eq '0.0.2')
    Check 'the list of apps shows the new version' ((Get-ShownVersion) -eq '0.0.2')

    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check 'INV-4 every file of the user is still there' (Test-UserFilesKept $outer)
    # Two folders of earlier versions waited for Vestige's first start, so a file can be there twice.
    $others = @(Get-ChildItem -LiteralPath $outer -Recurse -File -Force |
        Where-Object { $userFiles.Values -notcontains (Get-Text $_.FullName) } |
        ForEach-Object { $_.FullName.Substring($outer.Length) })
    Check "INV-4 beside them only the manifest is: $($others -join ' ')" ($others.Count -eq 1 -and
        $others[0] -eq '\app\release-manifest.txt')
    Check "INV-4 Windows keeps no trace: $(Get-Traces)" ((Get-Traces) -eq '')

    Check 'installing again there ends with 0' ((Invoke-Setup $setup2 $folderOption) -eq 0)
    Check 'the files left there come back' (Test-UserFilesKept $outer)
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Remove-Item -LiteralPath $outer -Recurse

    Check 'a new install ends with 0' ((Invoke-Setup $setup1 $folderOption) -eq 0)
    if ($script:kind -eq 'exe') {
        # What the updater leaves: a version with one file more and one less.
        Remove-Item -LiteralPath $app -Recurse
        Copy-Item -LiteralPath $stage2 -Destination $app -Recurse
    }
    Check 'the uninstall ends with 0, also after an update' ((Invoke-Uninstall $outer) -eq 0)
    Check 'INV-4 without files of the user no folder is left' (-not (Test-Path -LiteralPath $outer))
    Check "INV-4 Windows keeps no trace: $(Get-Traces)" ((Get-Traces) -eq '')
}

function Test-Failures([string]$outer) {
    $app = Join-Path $outer 'app'
    Write-Output 'A first install that fails'
    Check 'it does not end with 0' ((Invoke-Setup $setupFails @('/TASKS=desktopicon,scenefiles')) -ne 0)
    Check 'INV-5 no folder is left' (-not (Test-Path -LiteralPath $outer))
    Check "INV-5 no trace is left: $(Get-Traces)" ((Get-Traces) -eq '')

    Write-Output 'An upgrade that fails'
    Check 'the install ends with 0' ((Invoke-Setup $setup1 @('/TASKS=desktopicon,scenefiles')) -eq 0)
    Add-UserFiles $outer
    $before = Get-Listing $app
    Check 'the upgrade does not end with 0' ((Invoke-Setup $setupFails) -ne 0)
    Check 'INV-5 the earlier version is as it was, with the files of the user' ((Get-Listing $app) -eq $before)
    Check 'INV-5 it starts' (Test-Starts $outer)
    Check "INV-5 its shortcuts and file type are still there: $(Get-Traces)" ((Get-Traces) -eq
        'list of apps, Start menu, desktop, .scene, Vestige.scene')
    Check 'the list of apps shows the earlier version' ((Get-ShownVersion) -eq '0.0.1')
    Check 'no folder of the failed one is left' (@(Get-ChildItem -LiteralPath $outer -Directory).Count -eq 1)

    Write-Output 'Vestige runs, or a file is held open'
    $before = Get-Listing $outer
    $running = Start-Process -FilePath (Join-Path $app 'vestige.exe') -ArgumentList '--stay', '120000' -PassThru -WindowStyle Hidden
    Check 'INV-7 an upgrade refuses' ((Invoke-Setup $setup2) -eq 7)
    Check 'INV-7 an uninstall refuses' ((Invoke-Uninstall $outer) -ne 0)
    Check 'INV-7 nothing changed' ((Get-Listing $outer) -eq $before)
    Check 'INV-7 Vestige is still in the list of apps' ((Get-ShownVersion) -eq '0.0.1')
    Stop-Process -Id $running.Id
    $running.WaitForExit()
    $held = [IO.File]::Open((Join-Path $app 'assets\prefabs\mine.json'), 'Open', 'Read', 'Read')
    try {
        Check 'with a held file an upgrade refuses' ((Invoke-Setup $setup2) -eq 7)
        Check 'with a held file an uninstall refuses' ((Invoke-Uninstall $outer) -ne 0)
    } finally { $held.Close() }
    Check 'nothing changed' ((Get-Listing $outer) -eq $before)
    $mutex = New-Object Threading.Mutex($true, $setupMutex)
    try { Check 'while another Setup is open an upgrade refuses' ((Invoke-Setup $setup2) -ne 0) }
    finally { $mutex.Close() }
    Check 'nothing changed' ((Get-Listing $outer) -eq $before)

    Write-Output 'Other versions and kinds'
    Check 'the upgrade ends with 0, without the desktop shortcut' ((Invoke-Setup $setup2 @('/TASKS=scenefiles')) -eq 0)
    Check "an option that is switched off goes: $(Get-Traces)" ((Get-Traces) -eq $installedTraces)
    $before = Get-Listing $outer
    Check 'INV-11 an older version refuses' ((Invoke-Setup $setup1) -ne 0)
    # As a Setup leaves it that was killed before it copied the program.
    Move-Item -LiteralPath (Join-Path $app 'vestige.exe') -Destination (Join-Path $work 'vestige.exe')
    Check 'INV-11 an older version refuses, also when the program is missing' ((Invoke-Setup $setup1) -ne 0 -and
        (Get-ShownVersion) -eq '0.0.2')
    if (-not (Test-Path -LiteralPath (Join-Path $app 'vestige.exe'))) {
        Move-Item -LiteralPath (Join-Path $work 'vestige.exe') -Destination (Join-Path $app 'vestige.exe')
    }
    $elsewhere = Join-Path $work 'another place'
    Check 'an upgrade told to use another folder ends with 0' ((Invoke-Setup $setup2 @("/DIR=`"$elsewhere`"")) -eq 0)
    Check 'it stays in its folder' (-not (Test-Path -LiteralPath $elsewhere))
    $hadVestigeKey = Test-Path -LiteralPath 'HKCU:\Software\Vestige'
    New-Item -Path $msiKey -Force | Out-Null
    New-ItemProperty -LiteralPath $msiKey -Name InstallFolder -Value 'C:\nowhere' | Out-Null
    try { Check 'INV-11 it refuses beside the .msi' ((Invoke-Setup $setup2) -ne 0) }
    finally {
        Remove-Item -LiteralPath $msiKey
        if (-not $hadVestigeKey) { Remove-Item -LiteralPath 'HKCU:\Software\Vestige' }
    }
    Check 'the files of the user are still there' (Test-UserFilesKept $outer)

    Write-Output 'Something of Vestige is missing'
    Check 'an install that is not whole says so' ((Invoke-Setup $setupIncomplete) -eq 20)
    Check 'the files of the user are still there' (@($userFiles.Values | Where-Object { (Get-Texts $outer) -notcontains $_ }).Count -eq 0)
    Check 'Setup run again finishes it' ((Invoke-Setup $setup2) -eq 0 -and (Test-MatchesManifest $app $stage2 @($userFiles.Keys)))
    $helper = Join-Path $outer 'vestige-setup-helper.exe'
    Remove-Item -LiteralPath $helper
    $before = Get-Listing $app
    Check 'without its helper an uninstall refuses' ((Invoke-Uninstall $outer) -ne 0)
    Check 'it says to run Setup' (Test-LogSays 'uninstall.log' "Run Vestige's Setup")
    Check 'nothing changed' ((Get-Listing $app) -eq $before -and (Get-ShownVersion) -eq '0.0.2')
    Check 'Setup puts the helper back' ((Invoke-Setup $setup2) -eq 0 -and (Test-Path -LiteralPath $helper))
    Put (Join-Path $outer 'app.old-kept-7\other.txt') "another program's"
    Check "an uninstall beside another program's folder refuses" ((Invoke-Uninstall $outer) -ne 0)
    Check 'it does not say to choose another folder' (-not (Test-LogSays 'uninstall.log' 'another folder') -and
        (Test-LogSays 'uninstall.log' 'Move or rename it'))
    Check 'an upgrade refuses too' ((Invoke-Setup $setup2) -eq 7)
    Check 'nor does the upgrade say it' (-not (Test-LogSays 'setup.log' 'another folder') -and
        (Test-LogSays 'setup.log' 'Move or rename it'))
    Remove-Item -LiteralPath (Join-Path $outer 'app.old-kept-7') -Recurse
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Remove-Item -LiteralPath $outer -Recurse

    Write-Output 'Shortcuts and a file type that were there before'
    Put $startMenu 'my shortcut'
    Put $desktop 'my shortcut'
    New-Item -Path $sceneKey -Force -Value 'Another.scene' | Out-Null
    Check 'a first install fails' ((Invoke-Setup $setupFails @('/TASKS=desktopicon,scenefiles')) -ne 0)
    Check 'they are as they were' ((Get-Text $startMenu) -eq 'my shortcut' -and (Get-Text $desktop) -eq 'my shortcut' -and
        (Get-ItemProperty -LiteralPath $sceneKey).'(default)' -eq 'Another.scene' -and
        -not (Test-Path -LiteralPath 'HKCU:\Software\Classes\Vestige.scene'))
    foreach ($item in $startMenu, $desktop, $sceneKey) {
        if (Test-Path -LiteralPath $item) { Remove-Item -LiteralPath $item }
    }
    Put $startMenu 'my shortcut'
    $held = [IO.File]::Open($startMenu, 'Open', 'Read', 'None')
    try { Check 'a first install fails while the shortcut is held open' ((Invoke-Setup $setupFails) -ne 0) }
    finally { $held.Close() }
    Check 'the log names the shortcut that was not copied or put back' ((Test-LogSays 'setup.log' 'Not copied, so') -and
        (Test-LogSays 'setup.log' 'Not put back: '))
    Check 'it is as it was' ((Get-Text $startMenu) -eq 'my shortcut')
    Remove-Item -LiteralPath $startMenu
    Check 'an install without options ends with 0' ((Invoke-Setup $setup1 @('/TASKS=""')) -eq 0)
    Check 'an upgrade that adds them fails' ((Invoke-Setup $setupFails @('/TASKS=desktopicon,scenefiles')) -ne 0)
    Check "none of them is left: $(Get-Traces)" ((Get-Traces) -eq 'list of apps, Start menu')
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)

    Write-Output 'The list of apps names another copy'
    Check 'the install ends with 0' ((Invoke-Setup $setup1) -eq 0)
    Set-ItemProperty -LiteralPath $listKey -Name 'Inno Setup: App Path' -Value (Join-Path $work 'another copy')
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check "the other copy keeps its shortcut and file type: $(Get-Traces)" ((Get-Traces) -eq 'Start menu, .scene, Vestige.scene')
    foreach ($item in $startMenu, $sceneKey, 'HKCU:\Software\Classes\Vestige.scene') {
        if (Test-Path -LiteralPath $item) { Remove-Item -LiteralPath $item -Recurse }
    }

    Write-Output 'The list of apps names no copy any more'
    Check 'the install ends with 0' ((Invoke-Setup $setup1) -eq 0)
    Remove-Item -LiteralPath $listKey
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check "Windows keeps no trace: $(Get-Traces)" ((Get-Traces) -eq '')

    Write-Output 'The folder is a link to another place'
    $target = Join-Path $work 'the other place'
    New-Item -ItemType Directory -Path $target | Out-Null
    New-Item -ItemType Junction -Path $outer -Target $target | Out-Null
    Check 'the install ends with 0' ((Invoke-Setup $setup1) -eq 0)
    Add-UserFiles $outer
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check 'the link and the files of the user are still there' ((Test-Path -LiteralPath $outer) -and (Test-UserFilesKept $outer))
    if (Test-Path -LiteralPath $outer) { [IO.Directory]::Delete($outer) }  # the link only

    Write-Output "Another program's folder, and one that cannot be written to"
    Put (Join-Path $app 'other.txt') "another program's"
    $before = Get-Listing $outer
    Check 'INV-14 an app that is not ours is refused' ((Invoke-Setup $setup1) -eq 7)
    Check 'INV-14 it is unchanged, and no trace is left' ((Get-Listing $outer) -eq $before -and (Get-Traces) -eq '')
    Remove-Item -LiteralPath $outer -Recurse
    # An administrator could write in both, and any user in the second. The log tells this
    # refusal from that of a folder which this user may not write to.
    foreach ($forbidden in (Join-Path $env:ProgramFiles 'Vestige'), (Join-Path $env:SystemRoot "Temp\vestige-setup-test-$PID")) {
        Check "a folder of the system is refused: $forbidden" ((Invoke-Setup $setup1 @("/DIR=`"$forbidden`"")) -ne 0)
        Check 'it is refused as a folder of the system' (Test-LogSays 'setup.log' 'A folder of the system')
        Check 'nothing is there, and no trace is left' (-not (Test-Path -LiteralPath $forbidden) -and (Get-Traces) -eq '')
        if (Test-Path -LiteralPath $forbidden) { Invoke-Uninstall $forbidden | Out-Null }
    }
}

# What only the .msi has, or does in its own way.
function Test-MsiFailures([string]$outer) {
    $app = Join-Path $outer 'app'
    $withDesktop = 'ADDLOCAL=ALL'
    $allTraces = 'list of apps, Start menu, desktop, .scene, Vestige.scene, folder of the .msi'
    Write-Output 'A first install that fails'
    Check 'it does not end with 0' ((Invoke-Setup $setupFails @($withDesktop)) -ne 0)
    Check 'INV-5 no folder is left' (-not (Test-Path -LiteralPath $outer))
    Check "INV-5 no trace is left: $(Get-Traces)" ((Get-Traces) -eq '')

    Write-Output 'An upgrade that fails'
    Check 'the install ends with 0' ((Invoke-Setup $setup1 @($withDesktop)) -eq 0)
    Check "the desktop shortcut is there when asked for: $(Get-Traces)" ((Get-Traces) -eq $allTraces)
    Add-UserFiles $outer
    $before = Get-Listing $app
    Check 'the upgrade does not end with 0' ((Invoke-Setup $setupFails) -ne 0)
    Check 'INV-5 the earlier version is as it was, with the files of the user' ((Get-Listing $app) -eq $before)
    Check 'INV-5 it starts' (Test-Starts $outer)
    Check "INV-5 its shortcuts and file type are still there: $(Get-Traces)" ((Get-Traces) -eq $allTraces)
    Check 'the list of apps shows the earlier version' ((Get-ShownVersion) -eq '0.0.1')
    Check 'no folder of the failed one is left' (@(Get-ChildItem -LiteralPath $outer -Directory).Count -eq 1)

    Write-Output 'Vestige runs, or a file is held open'
    $before = Get-Listing $outer
    $repair = @('/f', (Split-Path -Leaf (Get-MsiKey)))
    $running = Start-Process -FilePath (Join-Path $app 'vestige.exe') -ArgumentList '--stay', '300000' -PassThru -WindowStyle Hidden
    Check 'INV-7 an upgrade refuses' ((Invoke-Setup $setup2) -ne 0)
    Check 'it says that Vestige is running' (Test-LogSays 'setup.log' 'Vestige is running. Close it')
    Check 'INV-7 a repair refuses' ((Invoke-Msi $repair 'setup.log') -ne 0)
    Check 'INV-7 an uninstall refuses' ((Invoke-Uninstall $outer) -ne 0)
    Check 'INV-7 nothing changed' ((Get-Listing $outer) -eq $before)
    Check "INV-7 Vestige is still in the list of apps, with its shortcuts: $(Get-Traces)" ((Get-ShownVersion) -eq '0.0.1' -and
        (Get-Traces) -eq $allTraces)
    Check 'INV-7 Vestige was running all the time' (-not $running.HasExited)
    Stop-Process -Id $running.Id
    $running.WaitForExit()
    $held = [IO.File]::Open((Join-Path $app 'assets\prefabs\mine.json'), 'Open', 'Read', 'Read')
    try {
        Check 'with a held file an upgrade refuses' ((Invoke-Setup $setup2) -ne 0)
        Check 'it does not say that Vestige is running' (-not (Test-LogSays 'setup.log' 'Vestige is running') -and
            (Test-LogSays 'setup.log' "does not let Vestige's folder be moved"))
        Check 'with a held file an uninstall refuses' ((Invoke-Uninstall $outer) -ne 0)
    } finally { $held.Close() }
    Check 'nothing changed' ((Get-Listing $outer) -eq $before)
    Check 'without a way back an upgrade refuses' ((Invoke-Setup $setup2 @('DISABLEROLLBACK=1')) -ne 0)
    Check 'nothing changed' ((Get-Listing $outer) -eq $before)

    Write-Output 'Other versions and kinds'
    $elsewhere = Join-Path $work 'another place'
    Check 'an upgrade told to use another folder ends with 0' ((Invoke-Setup $setup2 @("INSTALLFOLDER=`"$elsewhere`"")) -eq 0)
    Check 'it stays in its folder' (-not (Test-Path -LiteralPath $elsewhere) -and
        (Get-Text (Join-Path $app 'assets\only-new.txt')) -eq '0.0.2')
    Check "it keeps the options of the first install: $(Get-Traces)" ((Get-Traces) -eq $allTraces)
    $before = Get-Listing $outer
    Check 'INV-11 an older version refuses' ((Invoke-Setup $setup1) -ne 0)
    Check 'INV-11 the setup .exe refuses beside it' ((Invoke-Setup (Join-Path $Tests 'setup-0.0.2.exe')) -ne 0)
    Check 'nothing changed' ((Get-Listing $outer) -eq $before -and (Get-ShownVersion) -eq '0.0.2')
    Set-ItemProperty -LiteralPath $sceneKey -Name '(default)' -Value 'Another.scene'
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check 'a .scene file type that another program took since stays' ((Get-ItemProperty -LiteralPath $sceneKey -ErrorAction SilentlyContinue).'(default)' -eq 'Another.scene')
    Check "nothing else stays: $(Get-Traces)" ((Get-Traces) -eq '')
    if (Test-Path -LiteralPath $sceneKey) { Remove-Item -LiteralPath $sceneKey }

    Write-Output 'From the .msi to the setup .exe and back'
    $script:kind = 'exe'
    Check 'the setup .exe ends with 0' ((Invoke-Setup (Join-Path $Tests 'setup-0.0.1.exe')) -eq 0)
    Check 'the files of the user come back' (Test-UserFilesKept $outer)
    $before = Get-Listing $outer
    Check 'INV-11 the .msi refuses beside it' ((Invoke-Setup $setup2) -ne 0)
    Check 'nothing changed' ((Get-Listing $outer) -eq $before -and (Get-ShownVersion) -eq '0.0.1')
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    $script:kind = 'msi'
    Check 'the .msi ends with 0' ((Invoke-Setup $setup2) -eq 0)
    Check 'the files of the user come back' (Test-UserFilesKept $outer)

    Write-Output 'One option only'
    Check 'a repair of one option ends with 0' ((Invoke-Setup $setup2 @('REINSTALL=SceneFiles')) -eq 0)
    Check 'Vestige is whole after it' ((Test-MatchesManifest $app $stage2 @($userFiles.Keys)) -and (Test-UserFilesKept $outer))
    Check 'an uninstall that shows only its progress waits for nobody' (Test-PassiveEnds @('/x', (Split-Path -Leaf (Get-MsiKey))))
    Check 'its log says where the files of the user are' (Test-LogSays 'passive.log' 'The files that are yours, or may be, are still in')
    Check 'INV-4 every file of the user is still there' (Test-UserFilesKept $outer)
    Remove-Item -LiteralPath $outer -Recurse

    Write-Output "Another program's folder"
    Put (Join-Path $app 'other.txt') "another program's"
    $before = Get-Listing $outer
    Check 'INV-14 an app that is not ours is refused' ((Invoke-Setup $setup1) -ne 0)
    Check 'it says so' ((Test-LogSays 'setup.log' "is not known to be Vestige's") -and
        -not (Test-LogSays 'setup.log' 'Vestige is running'))
    Check 'INV-14 it is unchanged, and no trace is left' ((Get-Listing $outer) -eq $before -and (Get-Traces) -eq '')
    Remove-Item -LiteralPath $outer -Recurse
    $forbidden = Join-Path $env:ProgramFiles 'Vestige'
    Check 'a folder of the system is refused' ((Invoke-Setup $setup1 @("INSTALLFOLDER=`"$forbidden`"")) -ne 0)
    Check 'it is refused as a folder of the system' (Test-LogSays 'setup.log' 'in a folder of the system')
    Check 'nothing is there, and no trace is left' (-not (Test-Path -LiteralPath $forbidden) -and (Get-Traces) -eq '')
}

# The drive that Vestige is on was taken away: a folder with a letter of its own stands for it.
function Test-MissingDrive([string]$outer) {
    $letter = 'W', 'V', 'U', 'T' | Where-Object { -not (Test-Path -LiteralPath "${_}:\") } | Select-Object -First 1
    if (-not $letter) { Check 'a drive letter is free' $false; return }
    $place = Join-Path $work 'a drive'
    New-Item -ItemType Directory -Path $place | Out-Null
    subst.exe "${letter}:" $place
    try {
        Check 'a drive that only this user sees is refused' ((Invoke-Setup $setup1 @("INSTALLFOLDER=`"${letter}:\Vestige`"")) -ne 0)
        Check 'it says why' (Test-LogSays 'setup.log' 'on a drive that only your account sees')
        Check "nothing is there, and no trace is left: $(Get-Traces)" (@(Get-ChildItem -LiteralPath $place -Force).Count -eq 0 -and
            (Get-Traces) -eq '')
    } finally { subst.exe "${letter}:" /d }

    # No drive can be taken away here. So the setup is told that the folder was on one.
    $left = 'The folder of Vestige is on a drive that is not connected'
    $there = Join-Path $place 'Vestige'
    $takeAway = { Set-ItemProperty -LiteralPath $msiKey -Name 'InstallFolder' -Value "${letter}:\Vestige\" }
    Check 'an install in another folder ends with 0' ((Invoke-Setup $setup1 @("INSTALLFOLDER=`"$there`"")) -eq 0)
    Add-UserFiles $there
    $before = Get-Listing $there
    & $takeAway
    Check 'without its drive a repair refuses' ((Invoke-Msi @('/f', (Split-Path -Leaf (Get-MsiKey))) 'setup.log') -ne 0)
    Check 'it says why' (Test-LogSays 'setup.log' 'on a drive that is not connected')
    Check 'without its drive an upgrade ends with 0' ((Invoke-Setup $setup2) -eq 0)
    Check 'it says which folder it left' (Test-LogSays 'setup.log' $left)
    Check 'it is in the usual folder, whole' (Test-MatchesManifest (Join-Path $outer 'app') $stage2)
    Check "it is there once: $(Get-Traces)" ((Get-ShownVersion) -eq '0.0.2' -and (Get-Traces) -eq $installedTraces)
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $outer) -eq 0)
    Check "nothing else stays: $(Get-Traces)" ((Get-Traces) -eq '' -and -not (Test-Path -LiteralPath $outer))
    Check 'what is on the drive is as it was' ((Get-Listing $there) -eq $before)
    Check 'an install there ends with 0' ((Invoke-Setup $setup2 @("INSTALLFOLDER=`"$there`"")) -eq 0)
    Check 'the files of the user are still there' (Test-UserFilesKept $there)
    & $takeAway
    Check 'an uninstall that shows only its progress waits for nobody' (Test-PassiveEnds @('/x', (Split-Path -Leaf (Get-MsiKey))))
    Check 'it says which folder it left' (Test-LogSays 'passive.log' $left)
    Check "Windows keeps no trace: $(Get-Traces)" ((Get-Traces) -eq '')
    Check 'the files of the user are on the drive' (Test-UserFilesKept $there)
}

function Test-Real([string]$setup, [string]$stage) {
    $app = Join-Path $defaultOuter 'app'
    Check 'the install ends with 0' ((Invoke-Setup $setup) -eq 0)
    Check 'INV-2 every file is there as shipped' (Test-MatchesManifest $app $stage)
    Check 'INV-2 it starts' (Test-Starts $defaultOuter)
    if ($OpenEditor) {
        $shown = Get-ShownVersion
        if ($script:kind -eq 'exe') {
            Set-ItemProperty -LiteralPath $listKey -Name DisplayVersion -Value '0.0.0'  # as an update leaves it
        }
        $editor = Start-Process -FilePath (Join-Path $app 'vestige.exe') -PassThru
        for ($i = 0; $i -lt 120 -and -not $editor.HasExited -and $editor.MainWindowHandle -eq 0; $i++) {
            Start-Sleep -Milliseconds 500
            $editor.Refresh()
        }
        Check 'the editor opens a window' (-not $editor.HasExited -and $editor.MainWindowHandle -ne 0)
        Start-Sleep -Seconds 15  # it writes its settings, and corrects the list of apps
        $editor.CloseMainWindow() | Out-Null
        if (-not $editor.WaitForExit(30000)) { Stop-Process -Id $editor.Id; $editor.WaitForExit() }
        Check "INV-8 after its start the list of apps is right: $(Get-ShownVersion)" ($shown -and (Get-ShownVersion) -eq $shown)
        Check "the editor closes, with $($editor.ExitCode)" ($editor.ExitCode -eq 0)
    }
    Check 'the uninstall ends with 0' ((Invoke-Uninstall $defaultOuter) -eq 0)
    Check 'INV-4 no folder is left' (-not (Test-Path -LiteralPath $defaultOuter))
    Check "INV-4 Windows keeps no trace: $(Get-Traces)" ((Get-Traces) -eq '')
}

$rights = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
$isOrdinary = -not $rights.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if ($Ordinary -and -not $isOrdinary) { Write-Output 'this must run without administrator rights'; exit 2 }
if ((Get-Traces) -ne '' -or (Test-Path -LiteralPath $defaultOuter) -or (Test-Path -LiteralPath $msiKey) -or
    (Test-Path -LiteralPath $sceneKey)) {  # another program's .scene, which a check here replaces
    Write-Output "Vestige, something of it, or a .scene file type is on this computer already ($(Get-Traces)); nothing was done"
    exit 2
}
if ($Tests) { $Tests = (Resolve-Path -LiteralPath $Tests).ProviderPath }
if ($Real) { $Real = (Resolve-Path -LiteralPath $Real).ProviderPath }
if ($RealMsi) { $RealMsi = (Resolve-Path -LiteralPath $RealMsi).ProviderPath }
if ($Real -or $RealMsi) { $Stage = (Resolve-Path -LiteralPath $Stage).ProviderPath }
New-Item -ItemType Directory -Path $work | Out-Null
# The user's own logs: each new one makes Vestige delete the oldest.
$usersLogs = Join-Path $env:LOCALAPPDATA 'Vestige\logs'
$hadLogs = Test-Path -LiteralPath $usersLogs
if ($hadLogs) { Copy-Item -LiteralPath $usersLogs -Destination (Join-Path $work 'the logs before') -Recurse }
$env:VESTIGE_CONFIG_DIR = Join-Path $work 'settings'
try {
    if ($Tests) {
        $stage1 = Join-Path $Tests 'stage-0.0.1'
        $stage2 = Join-Path $Tests 'stage-0.0.2'
    }
    if ($Tests -and $Only -ne 'msi') {
        $setup1 = Join-Path $Tests 'setup-0.0.1.exe'
        $setupAgain = $setup1
        $setup2 = Join-Path $Tests 'setup-0.0.2.exe'
        $setupFails = Join-Path $Tests 'setup-0.0.2-fails.exe'
        $setupIncomplete = Join-Path $Tests 'setup-0.0.2-incomplete.exe'
        Write-Output 'The setup .exe, in the default folder'
        Test-WholeLife $defaultOuter @()
        Write-Output 'In a folder with a space and Hebrew letters'
        $other = Join-Path $work "My $hebrew programs"
        Test-WholeLife $other @("/DIR=`"$other`"")
        Test-Failures $defaultOuter
    }
    if ($Tests -and $Only -ne 'exe') {
        $script:kind = 'msi'
        $setup1 = Join-Path $Tests 'msi-0.0.1.msi'
        $setupAgain = Join-Path $Tests 'msi-0.0.1-again.msi'
        $setup2 = Join-Path $Tests 'msi-0.0.2.msi'
        $setupFails = Join-Path $Tests 'msi-0.0.2-fails.msi'
        $installedTraces = 'list of apps, Start menu, .scene, Vestige.scene, folder of the .msi'
        Write-Output 'The .msi, in the default folder'
        Test-WholeLife $defaultOuter @()
        Write-Output 'In a folder with a space and Hebrew letters'
        $other = Join-Path $work "My $hebrew packages"
        Test-WholeLife $other @("INSTALLFOLDER=`"$other`"")
        Test-MsiFailures $defaultOuter
        Write-Output 'On a drive that is taken away'
        Test-MissingDrive $defaultOuter
    }
    if ($Real) {
        $script:kind = 'exe'
        Write-Output 'The real setup .exe'
        Test-Real $Real $Stage
    }
    if ($RealMsi) {
        $script:kind = 'msi'
        Write-Output 'The real .msi'
        Test-Real $RealMsi $Stage
    }
} finally {
    if ($script:failed -gt 0) {
        foreach ($log in @(Get-ChildItem -LiteralPath $work -Filter '*.log')) {
            Write-Output "The end of the last $($log.Name):"
            Get-Content -LiteralPath $log.FullName -Tail 40
        }
    }
    # Nothing of this was here before, so what a failed check left is this script's own.
    # Windows Installer keeps notes of its own on what it installed; only it can clear them.
    $left = Get-MsiKey
    if ($left) { Start-Process -FilePath 'msiexec.exe' -ArgumentList '/x', (Split-Path -Leaf $left), '/qn', '/norestart' -Wait }
    foreach ($item in $startMenu, $desktop, $listKey, $msiKey, $sceneKey, 'HKCU:\Software\Classes\Vestige.scene') {
        if (Test-Path -LiteralPath $item) { Remove-Item -LiteralPath $item -Recurse }
    }
    if ($hadLogs) {
        Get-ChildItem -LiteralPath $usersLogs -File | Where-Object {
            -not (Test-Path -LiteralPath (Join-Path $work "the logs before\$($_.Name)")) -and
            [IO.File]::ReadAllText($_.FullName).Contains('Setup: ') } | Remove-Item
        Copy-Item -Path (Join-Path $work 'the logs before\*') -Destination $usersLogs -Force
    } elseif (Test-Path -LiteralPath $usersLogs) {
        Remove-Item -LiteralPath $usersLogs -Recurse
        $settings = Split-Path -Parent $usersLogs
        if (-not (Get-ChildItem -LiteralPath $settings -Force)) { Remove-Item -LiteralPath $settings }
    }
    Remove-Item -LiteralPath $work -Recurse -Force
}
if ($script:failed -gt 0) { Write-Output "FAILED: $script:failed"; exit 1 }
Write-Output 'ALL PASSED'
