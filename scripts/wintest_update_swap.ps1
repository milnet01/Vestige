# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# Runs the Windows update helper on small fake installs (3D_E-1537, 3D_E-1538).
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

function Invoke-Case([string]$name, [string]$swap, [string]$newBehaviour, [bool]$leftover) {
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

    & powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File (Join-Path $root $swap) -Install $install -Staged $staged -StagingRoot $stagingRoot
    $fails = $newBehaviour.Split(' ')[2] -ne '0'
    # The helper in 0.1.76 cannot swap at all (3D_E-1755): it must
    # leave the old version in place and start it again.
    $cannotSwap = (Get-Text (Join-Path $root $swap)).Contains('Split-Path -LiteralPath $Install -Leaf')
    if ($cannotSwap) {
        Start-Sleep -Seconds 3
        Check 'the old version is still in place' ((Get-Text "$install\stand-in.txt").StartsWith('old '))
        Check 'only the old version was started' ((Get-Text "$base\started.txt").Trim() -eq 'old')
        Check 'nothing is left as .old' (-not (Test-Path -LiteralPath "$install.old"))
    } elseif ($fails) {
        Start-Sleep -Seconds 3
        Check 'the old version is back' ((Get-Text "$install\stand-in.txt").StartsWith('old '))
        Check 'the old version was started again' ((Get-Text "$base\started.txt").Trim() -match "new\s+old$")
        Check 'nothing is left as .old' (-not (Test-Path -LiteralPath "$install.old"))
    } else {
        Check 'the old folder is still there when the helper ends' (Test-Path -LiteralPath "$install.old\vestige.exe")
        Start-Sleep -Seconds 40   # the new version deletes it 43 s after its start
        Check 'the new version is in place' ((Get-Text "$install\stand-in.txt").StartsWith('new '))
        Check 'no copy of an old version is left' (@(Get-ChildItem -LiteralPath $base -Directory).Count -eq 1)
        if ($leftover) { Check 'a prefab from a folder left earlier' ((Get-Text "$install\assets\prefabs\earlier.json") -eq 'my earlier prefab') }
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

if ($script:failed -gt 0) { Write-Output "FAILED: $($script:failed)"; exit 1 }
Write-Output 'ALL PASSED'
exit 0
