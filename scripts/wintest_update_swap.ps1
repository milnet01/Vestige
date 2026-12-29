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
    $handle = [IO.File]::Open($file, 'Open', 'Read', 'Read')
    'held'
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline -and -not (Test-Path -LiteralPath $letGo)) { Start-Sleep -Milliseconds 100 }
    $handle.Close()
}

# $holdSeconds: how long another program holds a file of the new version open.
function Invoke-Case([string]$name, [string]$swap, [string]$newBehaviour, [bool]$leftover, [int]$holdSeconds = 0, [string]$holdFile = 'assets\only-in-new.txt') {
    Write-Output "$name"
    $base = Join-Path $root "runs\$name"
    $install = "$base\vestige 1"
    $stagingRoot = "$install.update-9"
    $staged = "$stagingRoot\vestige-9"
    New-FakeInstall $install 'old 1000 0'
    New-FakeInstall $staged $newBehaviour
    Put "$install\assets\prefabs\mine.json" 'my prefab'
    Put "$install\assets\textures\mine.png" 'my texture'
    Put "$install\assets\models\$hebrew" 'my model'
    (Get-Item -LiteralPath "$install\assets\prefabs\mine.json").IsReadOnly = $true
    if ($leftover) { Put "$install.old\assets\prefabs\earlier.json" 'my earlier prefab' }
    if ($holdSeconds -gt 0) {
        Put "$staged\assets\only-in-new.txt" 'new'
        $holder = Start-Job -ScriptBlock $holdOpen -ArgumentList $install, "$install\$holdFile", $holdSeconds, "$base\let-go"
    }

    $env:VESTIGE_RELAUNCH_ARGUMENTS = '"--assets" "C:\my maps\\" "--play"'
    & powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File (Join-Path $root $swap) -Install $install -Staged $staged -StagingRoot $stagingRoot
    Remove-Item Env:VESTIGE_RELAUNCH_ARGUMENTS
    $fails = $newBehaviour.Split(' ')[2] -ne '0'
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
        Check 'the old version is whole in .old' ((Get-Text "$install.old\assets\shaders\scene.vert") -eq 'old shader')
        $install = "$install.old"  # the user's files are checked there
    } elseif ($fails) {
        Start-Sleep -Seconds 3
        Check 'the old version is back' ((Get-Text "$install\stand-in.txt").StartsWith('old '))
        Check 'the old version was started again' ((Get-Text "$base\started.txt").Trim() -match "new\s+old$")
        if ($holdSeconds -gt 0) {
            Put "$base\let-go" ''
            Check 'the file was held open' ((Receive-Job $holder -Wait -AutoRemoveJob) -eq 'held')
        }
        if ($holdFile -eq 'assets\shaders\scene.vert') {
            Check 'the one file that could not go back is kept in .old' ((Get-Text "$install.old\$holdFile") -eq 'old shader')
            Check 'nothing else is' (@(Get-ChildItem -LiteralPath "$install.old" -Recurse -File).Count -eq 1)
        } else {
            Check 'nothing is left as .old' (-not (Test-Path -LiteralPath "$install.old"))
            Check 'the shader is the old one' ((Get-Text "$install\assets\shaders\scene.vert") -eq 'old shader')
            Check 'no other folder is left' (@(Get-ChildItem -LiteralPath $base -Directory).Count -eq 1)
        }
    } else {
        Check 'the old folder is still there when the helper ends' (Test-Path -LiteralPath "$install.old\vestige.exe")
        Start-Sleep -Seconds 40   # the new version deletes it 43 s after its start
        Check 'the new version is in place' ((Get-Text "$install\stand-in.txt").StartsWith('new '))
        Check 'no copy of an old version is left' (@(Get-ChildItem -LiteralPath $base -Directory).Count -eq 1)
        if ($leftover) { Check 'a prefab from a folder left earlier' ((Get-Text "$install\assets\prefabs\earlier.json") -eq 'my earlier prefab') }
    }
    if ($swap -eq 'swap-new.ps1') {
        $starts = @([IO.File]::ReadAllLines("$base\arguments.txt"))
        Check 'every start had the user''s arguments' (@($starts | Where-Object { $_.EndsWith('|--assets|C:\my maps\|--play') }).Count -eq $starts.Count)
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
# The new version fails after 10 s; the file is held from about its start.
Invoke-Case 'swap-new, a file held for a while' 'swap-new.ps1' 'new 10000 3' $false 16
Invoke-Case 'swap-new, a file held throughout' 'swap-new.ps1' 'new 10000 3' $false 300
Invoke-Case 'swap-new, a file both versions have is held' 'swap-new.ps1' 'new 10000 3' $false 300 'assets\shaders\scene.vert'
Invoke-Case 'swap-new, the new program is held' 'swap-new.ps1' 'new 10000 3' $false 300 'vestige.exe'

if ($script:failed -gt 0) { Write-Output "FAILED: $($script:failed)"; exit 1 }
Write-Output 'ALL PASSED'
exit 0
