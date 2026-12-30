# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# Runs the Windows update helper on small fake installs (3D_E-1537, 3D_E-1538,
# 3D_E-1549, 3D_E-1752).
# Copied to the test box and started by scripts/wintest_update_swap.sh, whose
# folder holds stand-in.exe, its DLLs, swap-new.ps1 and swap-released.ps1.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$script:failed = 0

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
    (Get-ChildItem -LiteralPath $folder -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($folder.Length) + ' ' + (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash } | Sort-Object) -join "`n"
}
# A fake install: the stand-in as vestige.exe, told how to behave.
function New-FakeInstall([string]$folder, [string]$behaviour) {
    Put (Join-Path $folder 'stand-in.txt') $behaviour
    Copy-Item (Join-Path $root 'stand-in.exe') ($folder + '\vestige.exe')
    Get-ChildItem $root -Filter *.dll | ForEach-Object { Copy-Item $_.FullName ($folder + '\' + $_.Name) }
    Put (Join-Path $folder 'assets\shaders\scene.vert') ($behaviour.Split(' ')[0] + ' shader')
}

$hebrew = [string][char]0x05D3 + [char]0x05D2 + [char]0x05DD + '.glb'

# Opens a file of the new version as soon as it is in place, as a virus scanner
# does, and keeps it open for $seconds or until the file "let-go" appears.
$holdOpen = {
    param([string]$install, [string]$file, [int]$seconds, [string]$letGo)
    $deadline = (Get-Date).AddSeconds(30)
    while ((Get-Date) -lt $deadline) {
        try { if ([IO.File]::ReadAllText("$install\stand-in.txt").StartsWith('new ')) { break } } catch { }
        Start-Sleep -Milliseconds 100
    }
    $handle = $null  # the new version may still have to copy the file
    while ($null -eq $handle -and (Get-Date) -lt $deadline) {
        try { $handle = [IO.File]::Open($file, 'Open', 'Read', 'Read') } catch { Start-Sleep -Milliseconds 100 }
    }
    'held'
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline -and -not (Test-Path -LiteralPath $letGo)) { Start-Sleep -Milliseconds 100 }
    $handle.Close()
}

# True when the update's own folder is still there while the new version is watched:
# Vestige's setup takes it for the sign that an update is at work.
$watchFolder = {
    param([string]$started, [string]$stagingRoot)
    $deadline = (Get-Date).AddSeconds(60)
    while ((Get-Date) -lt $deadline) {
        try { if ([IO.File]::ReadAllText($started).Contains('new')) { break } } catch { }
        Start-Sleep -Milliseconds 100
    }
    Start-Sleep -Seconds 4
    Test-Path -LiteralPath $stagingRoot
}

# $newBehaviour: the new version's stand-in.txt; a fourth word is an option it
# does not know, and exits with 2 when given.
# $holdSeconds: how long another program holds a file of the new version open.
# $folder: the install folder's name. $startIn: the user's folder beside it.
# $usersNote: a file of the user's with the name of Vestige's note.
# $startedByShortName: the old version is still running, started by its 8.3 path.
function Invoke-Case([string]$name, [string]$swap, [string]$newBehaviour, [bool]$leftover, [int]$holdSeconds = 0, [string]$holdFile = 'assets\only-in-new.txt', [string]$folder = 'vestige 1', [string]$startIn = '', [switch]$startedByShortName, [string]$usersNote = '') {
    Write-Output "$name"
    $base = Join-Path $root "runs\$name"
    $install = "$base\$folder"
    $stagingRoot = "$install.update-9"
    $staged = "$stagingRoot\vestige-9"
    New-FakeInstall $install 'old 1000 0'
    New-FakeInstall $staged $newBehaviour
    Put "$install\assets\prefabs\mine.json" 'my prefab'
    Put "$install\assets\textures\mine.png" 'my texture'
    Put "$install\assets\models\$hebrew" 'my model'
    (Get-Item -LiteralPath "$install\assets\prefabs\mine.json").IsReadOnly = $true
    if ($leftover) {
        Put "$install.old\assets\prefabs\earlier.json" 'my earlier prefab'
        Put "$install.old\vestige-folder.txt" "Vestige's update made this folder and may delete it."
    }
    if ($usersNote) { Put "$install\vestige-folder.txt" $usersNote }
    $isLeft = $holdFile -eq 'assets\shaders\scene.vert' -or $holdFile -eq 'vestige-folder.txt'  # both versions have it
    if ($isLeft) {
        # Without a list every file counts as the user's.
        $lines = 'vestige.exe', 'assets/shaders/scene.vert' | ForEach-Object { (Get-FileHash -LiteralPath "$install\$_" -Algorithm SHA256).Hash.ToLower() + "  $_`n" }
        Put "$install\release-manifest.txt" ($lines -join '')
    }
    $before = Get-Listing $install
    if ($holdSeconds -gt 0) {
        Put "$staged\assets\only-in-new.txt" 'new'
        $holder = Start-Job -ScriptBlock $holdOpen -ArgumentList $install, "$install\$holdFile", $holdSeconds, "$base\let-go"
    }

    $env:VESTIGE_RELAUNCH_ARGUMENTS = '"--assets" "C:\my maps\\" "--play"'
    $more = @()
    if ($startIn) {
        $startIn = "$base\$startIn"
        $null = [IO.Directory]::CreateDirectory($startIn)
        $more += '-StartIn', $startIn
    }
    if ($startedByShortName) {
        Put "$install\stand-in.txt" 'old 5000 0'
        $short = (New-Object -ComObject Scripting.FileSystemObject).GetFolder($install).ShortPath + '\vestige.exe'
        Check 'the drive gives short names' ($short.Contains('~'))
        $running = New-Object Diagnostics.ProcessStartInfo $short
        $running.WorkingDirectory = $install  # as a double-click does; Windows then refuses the rename
        $running.UseShellExecute = $false
        $null = [Diagnostics.Process]::Start($running)
        Start-Sleep -Seconds 1
        $more += '-RunningExe', $short
    }
    $watcher = $null
    if ($swap -eq 'swap-new.ps1') { $watcher = Start-Job -ScriptBlock $watchFolder -ArgumentList "$base\started.txt", $stagingRoot }
    if ($swap -eq 'swap-new.ps1') { $more += '-MessageSeconds', '2' }
    $said = (& powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File (Join-Path $root $swap) -Install $install -Staged $staged -StagingRoot $stagingRoot @more) -join "`n"
    if ($said) { Write-Output $said }
    Remove-Item Env:VESTIGE_RELAUNCH_ARGUMENTS
    if ($watcher) { Check 'the update''s folder stays during the watch' ((Receive-Job $watcher -Wait -AutoRemoveJob) -eq $true) }
    $words = $newBehaviour.Split(' ')
    $fails = $words[2] -ne '0'
    $refusesAnOption = $words.Count -gt 3
    # The helper in 0.1.76 cannot swap at all (3D_E-1755): it must
    # leave the old version in place and start it again.
    $cannotSwap = (Get-Text (Join-Path $root $swap)).Contains('Split-Path -LiteralPath $Install -Leaf')
    if ($cannotSwap) {
        Start-Sleep -Seconds 3
        Check 'the old version is still in place' ((Get-Text "$install\stand-in.txt").StartsWith('old '))
        Check 'only the old version was started' ((Get-Text "$base\started.txt").Trim() -eq 'old')
        Check 'nothing is left as .old' (-not (Test-Path -LiteralPath "$install.old"))
    } elseif ($holdFile -eq 'vestige.exe') {
        # The old program cannot take its place, so it must run where it is, whole.
        Start-Sleep -Seconds 3
        Put "$base\let-go" ''
        Check 'the file was held open' ((Receive-Job $holder -Wait -AutoRemoveJob) -eq 'held')
        Check 'the old version was started again' ((Get-Text "$base\started.txt").Trim() -match "new\s+old$")
        Check 'the old version is whole in .old, and nothing else is there' ((Get-Listing "$install.old") -eq $before)
        Check 'the user is told where it is' ($said.Contains("`n$install.old`n"))
        Check 'no note is left to move by hand' (-not (Test-Path -LiteralPath "$install\vestige-folder.txt"))
        $install = "$install.old"  # the user's files are checked there
    } elseif ($fails) {
        Start-Sleep -Seconds 3
        Check 'the old version is back' ((Get-Text "$install\stand-in.txt").StartsWith('old '))
        Check 'the old version was started again' ((Get-Text "$base\started.txt").Trim() -match "new\s+old$")
        if ($holdSeconds -gt 0) {
            Put "$base\let-go" ''
            Check 'the file was held open' ((Receive-Job $holder -Wait -AutoRemoveJob) -eq 'held')
        }
        if ($isLeft) {
            Check 'the user is told where the rest is' ($said.Contains("`n$install.old`n"))
        }
        if ($holdFile -eq 'vestige-folder.txt') {
            Check 'the user''s file is still in .old' ((Get-Text "$install.old\$holdFile") -eq $usersNote)
        } elseif ($isLeft) {
            Check 'the one file that could not go back is kept in .old' ((Get-Text "$install.old\$holdFile") -eq 'old shader')
            Check 'the note that says whose folder it is' (Test-Path -LiteralPath "$install.old\vestige-folder.txt")
            Check 'nothing else is' (@(Get-ChildItem -LiteralPath "$install.old" -Recurse -File).Count -eq 2)
            Check 'it is Vestige''s note' ((Get-Text "$install.old\vestige-folder.txt").StartsWith("Vestige's update made"))
            Check 'the note did not move with the files' ((Get-Text "$install\vestige-folder.txt") -eq $usersNote)
            # The file is free now. A start that ends before its first frame puts it back.
            Put "$install\stand-in.txt" 'old 1000 3'
            $null = [Diagnostics.Process]::Start("$install\vestige.exe")
            Start-Sleep -Seconds 3
            Check 'a start that fails put the shader back' ((Get-Text "$install\$holdFile") -eq 'old shader')
        }
        if ($isLeft) {
            Put "$install\stand-in.txt" 'old 55000 0'
            $null = [Diagnostics.Process]::Start("$install\vestige.exe")
            Start-Sleep -Seconds 50
            Check 'the shader is the old one' ((Get-Text "$install\assets\shaders\scene.vert") -eq 'old shader')
            if ($holdFile -ne 'vestige-folder.txt') { Check 'what stood there is kept' ((Get-Text "$install\your-files-from-1\$holdFile") -eq 'new shader') }
            Check '.old is gone' (-not (Test-Path -LiteralPath "$install.old"))
            if ($usersNote) { Check 'the user''s file with the note''s name' ((Get-Text "$install\vestige-folder.txt") -eq $usersNote) }
        } else {
            Check 'nothing is left as .old' (-not (Test-Path -LiteralPath "$install.old"))
            Check 'the shader is the old one' ((Get-Text "$install\assets\shaders\scene.vert") -eq 'old shader')
            Check 'no other folder is left' (@(Get-ChildItem -LiteralPath $base -Directory | Where-Object { $_.FullName -ne $startIn }).Count -eq 1)
        }
    } else {
        Check 'the old folder is still there when the helper ends' (Test-Path -LiteralPath "$install.old\vestige.exe")
        Start-Sleep -Seconds 40   # the new version deletes it 43 s after its start
        Check 'the new version is in place' ((Get-Text "$install\stand-in.txt").StartsWith('new '))
        Check 'no copy of an old version is left' (@(Get-ChildItem -LiteralPath $base -Directory | Where-Object { $_.FullName -ne $startIn }).Count -eq 1)
        if ($leftover) { Check 'a prefab from a folder left earlier' ((Get-Text "$install\assets\prefabs\earlier.json") -eq 'my earlier prefab') }
    }
    if ($swap -eq 'swap-new.ps1') {
        # Each start as its role and arguments: "<role>|<folder>|<arguments>".
        $starts = @([IO.File]::ReadAllLines("$base\arguments.txt") | ForEach-Object { ,$_.Split([char[]]'|', 3) })
        $seen = @($starts | ForEach-Object { "$($_[0]) $($_[2])".Trim() }) -join ', '
        $expected = 'new --assets|C:\my maps\|--play'
        if ($fails -or $refusesAnOption) { $expected += ', new' }
        if ($fails) { $expected += ', old --assets|C:\my maps\|--play' }
        if ($isLeft) { $expected += ', old' }  # the next starts
        if ($holdFile -eq 'assets\shaders\scene.vert') { $expected += ', old' }
        if ($startedByShortName) { $expected = "old, $expected" }
        Check 'the starts, each with the arguments it should have' ($seen -eq $expected)
        if ($seen -ne $expected) { Write-Output "        started:  $seen"; Write-Output "        expected: $expected" }
        if ($startIn) { Check 'every start was in the user''s folder' (@($starts | Where-Object { $_[1] -ne $startIn }).Count -eq 0) }
    }
    Check 'the prefab' ((Get-Text "$install\assets\prefabs\mine.json") -eq 'my prefab')
    Check 'the texture' ((Get-Text "$install\assets\textures\mine.png") -eq 'my texture')
    Check 'the model with a Hebrew name' ((Get-Text "$install\assets\models\$hebrew") -eq 'my model')
}

foreach ($swap in 'swap-new.ps1', 'swap-released.ps1') {
    $which = $swap -replace '\.ps1$', ''
    Invoke-Case "$which, new version fails after 10 s" $swap 'new 10000 3' $false
    Invoke-Case "$which, new version works" $swap 'new 55000 0' $false
}
Invoke-Case 'swap-new, with a folder left by an earlier update' 'swap-new.ps1' 'new 55000 0' $true
Invoke-Case 'swap-new, an option the new version does not know' 'swap-new.ps1' 'new 55000 0 --play' $false
# "[1]" and "[a]" name no folder as wildcard patterns; the helper must not read them as such.
Invoke-Case 'swap-new, brackets in the folder names' 'swap-new.ps1' 'new 55000 0' $false -folder 'vestige [1]' -startIn 'my maps [a]'
Invoke-Case 'swap-new, brackets and a new version that fails' 'swap-new.ps1' 'new 10000 3' $false -folder 'vestige [1]' -startIn 'my maps [a]'
Invoke-Case 'swap-new, started by its short name' 'swap-new.ps1' 'new 55000 0' $false -startedByShortName
# The new version fails after 10 s, twice; the file is held from about its first
# start until after the helper begins to go back.
Invoke-Case 'swap-new, a file held for a while' 'swap-new.ps1' 'new 10000 3' $false 26
Invoke-Case 'swap-new, a file held throughout' 'swap-new.ps1' 'new 10000 3' $false 300
Invoke-Case 'swap-new, a file both versions have is held' 'swap-new.ps1' 'new 10000 3' $false 300 'assets\shaders\scene.vert'
Invoke-Case 'swap-new, the same, and a file of the user''s has the note''s name' 'swap-new.ps1' 'new 10000 3' $false 300 'assets\shaders\scene.vert' -usersNote 'my note'
Invoke-Case 'swap-new, that file of the user''s is held' 'swap-new.ps1' 'new 10000 3' $false 300 'vestige-folder.txt' -usersNote 'my note'
Invoke-Case 'swap-new, the new program is held' 'swap-new.ps1' 'new 10000 3' $false 300 'vestige.exe'

if ($script:failed -gt 0) { Write-Output "FAILED: $($script:failed)"; exit 1 }
Write-Output 'ALL PASSED'
exit 0
