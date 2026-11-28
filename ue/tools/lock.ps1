<#
.SYNOPSIS
Cross-process locks for the Unreal tools: pools of slots taken by atomic directory creation.

.DESCRIPTION
Pools (slots): ue-build (3) for anything that compiles or starts an editor headless
(build.ps1, run_tests.ps1, editor_python.ps1), gpu (1) for anything that renders
(an editor or game with a window or -RenderOffscreen, frame export, the shader prefill).

A slot is the directory <lock root>\<pool>\slot<k> (lock root: POOLTOOL_UE_LOCK_DIR, else
%LOCALAPPDATA%\pooltool_unreal\locks, shared by every worktree). It is taken by renaming a
prepared directory, with owner.json already inside, onto that name; the rename fails
atomically when the slot exists, so two processes can never hold one slot, and a slot
never exists without its owner.

Stale locks: a slot whose holder process is gone (pid not running, or running with
another start time, so a reused pid does not count) and whose lease (if any) has
expired is reclaimed by the next process that wants it: renamed away atomically (one
reclaimer wins), deleted, taken. A living holder is never robbed; `release -Force`
frees a slot by hand.

.EXAMPLE
.\lock.ps1 run -Pool gpu -- .\editor_python.ps1 -Script x.py -Gpu -NoLock
Holds the gpu lock while the command runs; exits with the command's exit code.

.EXAMPLE
$slot = .\lock.ps1 acquire -Pool gpu -HolderPid $game.Id
...
.\lock.ps1 release -Slot $slot
Hold a lock across several tool calls: name the process that holds it (it is stale as
soon as that process ends), or give -LeaseSeconds.

.EXAMPLE
.\lock.ps1 status
.\lock.ps1 clean

.NOTES
Scripts use the functions in lock_lib.ps1 (Enter-PtLock, Exit-PtLock, Get-PtLockStatus,
Remove-PtStaleLocks) by dot-sourcing that file, never this one. Windows PowerShell 5.1
compatible.
#>
param(
    [Parameter(Position = 0)][string]$Command = '',
    [string]$Pool = '',
    [string]$Slot = '',
    [int]$HolderPid = 0,
    [int]$LeaseSeconds = 0,
    [int]$TimeoutSeconds = 7200,
    [string]$Note = '',
    [switch]$Force,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Rest = @()
)

# ---------------------------------------------------------------------------------------
# Command line
. (Join-Path $PSScriptRoot 'lock_lib.ps1')
if ($Command -eq '') { Get-Help $MyInvocation.MyCommand.Path; exit 2 }

switch ($Command) {
    'acquire' {
        if ($Pool -eq '') { throw 'acquire needs -Pool' }
        if ($HolderPid -eq 0 -and $LeaseSeconds -eq 0) {
            throw 'acquire needs -HolderPid (the process that holds the lock) or -LeaseSeconds; this lock.ps1 process ends right away'
        }
        if ($HolderPid -eq 0) { $HolderPid = $PID }
        Enter-PtLock -Pool $Pool -HolderPid $HolderPid -LeaseSeconds $LeaseSeconds -TimeoutSeconds $TimeoutSeconds -Note $Note
        exit 0
    }
    'release' {
        if ($Slot -eq '') { throw 'release needs -Slot <path printed by acquire>' }
        Exit-PtLock -SlotDir $Slot -Force:$true
        exit 0
    }
    'status' {
        Get-PtLockStatus | Format-Table pool, slot, state, pid, process, since, note -AutoSize | Out-String -Width 200 | Write-Output
        exit 0
    }
    'clean' {
        Remove-PtStaleLocks
        exit 0
    }
    'run' {
        if ($Pool -eq '' -or $Rest.Count -eq 0) { throw 'run needs -Pool and a command after --' }
        $args2 = @($Rest | Where-Object { $_ -ne '--' })
        $slotDir = Enter-PtLock -Pool $Pool -HolderPid $PID -TimeoutSeconds $TimeoutSeconds -Note ($Note + ' ' + ($args2 -join ' ')).Trim()
        $code = 1
        try {
            $exe = $args2[0]
            $tail = @()
            if ($args2.Count -gt 1) { $tail = $args2[1..($args2.Count - 1)] }
            & $exe @tail
            $code = $LASTEXITCODE
            if ($null -eq $code) { $code = 0 }
        } finally {
            Exit-PtLock -SlotDir $slotDir
        }
        exit $code
    }
    default { throw "unknown command '$Command' (acquire, release, status, clean, run)" }
}
