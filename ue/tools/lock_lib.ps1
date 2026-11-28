# Lock functions of the Unreal tools (owner: the integrator); the command line is lock.ps1,
# whose help explains pools, slots and stale locks. Dot-source this file (not lock.ps1,
# whose parameters would overwrite the caller's variables of the same names):
#   . "$PSScriptRoot\lock_lib.ps1"
#   $slot = Enter-PtLock -Pool ue-build -Note 'build'
#   try { ... } finally { Exit-PtLock -SlotDir $slot }
# Windows PowerShell 5.1 compatible.

# ubt-start: held only for the first seconds of an UnrealBuildTool start (build.ps1).
$PtLockPools = @{ 'ue-build' = 3; 'gpu' = 1; 'ubt-start' = 1 }
if ($null -eq $script:PtLockTokens) { $script:PtLockTokens = @{} }

function Get-PtLockRoot {
    if ($env:POOLTOOL_UE_LOCK_DIR) { return $env:POOLTOOL_UE_LOCK_DIR }
    return (Join-Path $env:LOCALAPPDATA 'pooltool_unreal\locks')
}

function Get-PtPoolSize([string]$PoolName) {
    if (-not $PtLockPools.ContainsKey($PoolName)) { throw "unknown lock pool '$PoolName' (known: $($PtLockPools.Keys -join ', '))" }
    $override = [Environment]::GetEnvironmentVariable('POOLTOOL_UE_SLOTS_' + ($PoolName -replace '-', '_').ToUpper())
    if ($override) { return [int]$override }
    return $PtLockPools[$PoolName]
}

function Get-PtProcessStart([int]$ProcessId) {
    try {
        $p = Get-Process -Id $ProcessId -ErrorAction Stop
        return $p.StartTime.ToUniversalTime().ToString('o')
    } catch { return $null }
}

function Read-PtLockOwner([string]$SlotDir) {
    try {
        return Get-Content -Raw -LiteralPath (Join-Path $SlotDir 'owner.json') -ErrorAction Stop | ConvertFrom-Json
    } catch { return $null }
}

function Test-PtLockStale([string]$SlotDir) {
    # $true if nobody alive holds this slot (see .DESCRIPTION).
    $owner = Read-PtLockOwner $SlotDir
    if ($null -eq $owner) {
        # A slot is created complete (renamed into place), so an unreadable owner is a
        # damaged slot; give a writer that is just replacing the file a moment.
        try { $age = ((Get-Date) - (Get-Item -LiteralPath $SlotDir -ErrorAction Stop).LastWriteTime).TotalSeconds } catch { return $false }
        return ($age -gt 30)
    }
    if ($owner.lease_until) {
        if ([DateTime]::Parse($owner.lease_until).ToUniversalTime() -gt (Get-Date).ToUniversalTime()) { return $false }
    }
    if (-not $owner.pid) { return $true }
    $start = Get-PtProcessStart ([int]$owner.pid)
    if ($null -eq $start) { return $true }
    return ($start -ne $owner.process_start)
}

function Remove-PtSlotDirectory([string]$SlotDir, [string]$Reason) {
    # Atomically take the slot away (rename), then delete it. $false if someone else was faster.
    $parent = Split-Path $SlotDir -Parent
    $grave = Join-Path $parent ('.' + $Reason + '-' + [guid]::NewGuid().ToString('N'))
    try { [IO.Directory]::Move($SlotDir, $grave) } catch { return $false }
    Remove-Item -LiteralPath $grave -Recurse -Force -ErrorAction SilentlyContinue
    return $true
}

function Enter-PtLock {
    <#
    .SYNOPSIS
    Take a slot of Pool; returns its directory. Waits (polling every 2 s) up to TimeoutSeconds.
    HolderPid: the process whose life holds the lock (default: this PowerShell process).
    LeaseSeconds: valid at least this long even after the holder ended.
    #>
    param(
        [Parameter(Mandatory = $true)][string]$Pool,
        [int]$HolderPid = $PID,
        [int]$LeaseSeconds = 0,
        [int]$TimeoutSeconds = 7200,
        [string]$Note = ''
    )
    $size = Get-PtPoolSize $Pool
    $poolDir = Join-Path (Get-PtLockRoot) $Pool
    if (-not (Test-Path $poolDir)) { New-Item -ItemType Directory -Path $poolDir -Force | Out-Null }
    $start = Get-PtProcessStart $HolderPid
    if ($null -eq $start) { throw "holder process $HolderPid is not running" }
    $holder = Get-Process -Id $HolderPid
    $owner = [ordered]@{
        pid           = $HolderPid
        process_start = $start
        process_name  = $holder.ProcessName
        host          = $env:COMPUTERNAME
        cwd           = (Get-Location).Path
        note          = $Note
        acquired      = (Get-Date).ToUniversalTime().ToString('o')
        lease_until   = $null
        token         = [guid]::NewGuid().ToString('N')
    }
    if ($LeaseSeconds -gt 0) { $owner.lease_until = (Get-Date).ToUniversalTime().AddSeconds($LeaseSeconds).ToString('o') }

    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $nextReport = (Get-Date).AddSeconds(30)
    $random = New-Object System.Random
    while ($true) {
        for ($k = 1; $k -le $size; $k++) {
            $slotDir = Join-Path $poolDir ('slot' + $k)
            if (Test-Path -LiteralPath $slotDir) {
                if (-not (Test-PtLockStale $slotDir)) { continue }
                $stale = Read-PtLockOwner $slotDir
                if (Remove-PtSlotDirectory $slotDir 'stale') {
                    $who = 'unknown owner'
                    if ($stale) { $who = "pid $($stale.pid) ($($stale.process_name), $($stale.note))" }
                    Write-Host "lock: reclaimed stale $Pool slot$k of $who"
                }
            }
            $tmp = Join-Path $poolDir ('.new-' + $owner.token)
            New-Item -ItemType Directory -Path $tmp -Force | Out-Null
            ($owner | ConvertTo-Json) | Set-Content -LiteralPath (Join-Path $tmp 'owner.json') -Encoding UTF8
            try {
                [IO.Directory]::Move($tmp, $slotDir)
                $script:PtLockTokens[$slotDir] = $owner.token
                return $slotDir
            } catch {
                Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
            }
        }
        if ((Get-Date) -gt $deadline) { throw "lock: no free $Pool slot within $TimeoutSeconds s (see lock.ps1 status)" }
        if ((Get-Date) -gt $nextReport) {
            Write-Host "lock: waiting for a $Pool slot ($size in use)"
            $nextReport = (Get-Date).AddSeconds(60)
        }
        Start-Sleep -Milliseconds (1500 + $random.Next(1000))
    }
}

function Exit-PtLock {
    <#
    .SYNOPSIS
    Release a slot taken by Enter-PtLock in this script, only while it is still ours (it may
    have been reclaimed as stale and taken by someone else). -Force frees any slot.
    #>
    param([Parameter(Mandatory = $true)][string]$SlotDir, [switch]$Force)
    if (-not (Test-Path -LiteralPath $SlotDir)) { return }
    if (-not $Force) {
        $owner = Read-PtLockOwner $SlotDir
        $token = $script:PtLockTokens[$SlotDir]
        if ($null -eq $owner -or $owner.token -ne $token) {
            Write-Host "lock: $SlotDir is no longer ours; left alone"
            return
        }
    }
    if (Remove-PtSlotDirectory $SlotDir 'released') { $script:PtLockTokens.Remove($SlotDir) }
}

function Get-PtLockStatus {
    $root = Get-PtLockRoot
    foreach ($pool in ($PtLockPools.Keys | Sort-Object)) {
        $size = Get-PtPoolSize $pool
        for ($k = 1; $k -le $size; $k++) {
            $slotDir = Join-Path (Join-Path $root $pool) ('slot' + $k)
            $row = [ordered]@{ pool = $pool; slot = $k; state = 'free'; pid = ''; process = ''; since = ''; note = ''; path = $slotDir }
            if (Test-Path -LiteralPath $slotDir) {
                $owner = Read-PtLockOwner $slotDir
                $row.state = 'held'
                if (Test-PtLockStale $slotDir) { $row.state = 'stale' }
                if ($owner) {
                    $row.pid = $owner.pid; $row.process = $owner.process_name; $row.since = $owner.acquired; $row.note = $owner.note
                }
            }
            New-Object PSObject -Property $row
        }
    }
}

function Remove-PtStaleLocks {
    foreach ($row in (Get-PtLockStatus)) {
        if ($row.state -eq 'stale' -and (Remove-PtSlotDirectory $row.path 'stale')) {
            Write-Host "lock: removed stale $($row.pool) slot$($row.slot) (pid $($row.pid))"
        }
    }
}

