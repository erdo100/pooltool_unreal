# Shared paths and helpers of the Unreal tools (owner: the integrator). Dot-source it:
#   . "$PSScriptRoot\common.ps1"
# Windows PowerShell 5.1 compatible (no ternary, no ??, no &&).
#
# Environment overrides:
#   POOLTOOL_UE_ENGINE        engine root (the folder holding Engine\), default from the
#                             registry entry of Unreal 5.8, else C:\Program Files\Epic Games\UE_5.8
#   POOLTOOL_UE_MAX_ACTIONS   compile jobs per build (default 8, see build.ps1)
#   POOLTOOL_UE_LOCK_DIR      lock folder (default %LOCALAPPDATA%\pooltool_unreal\locks)

$ErrorActionPreference = 'Stop'

$PtToolsDir = $PSScriptRoot
$PtRepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$PtProjectDir = Join-Path $PtRepoRoot 'ue\PoolToolUE'
$PtProject = Join-Path $PtProjectDir 'PoolToolUE.uproject'
$PtStateDir = Join-Path $env:LOCALAPPDATA 'pooltool_unreal'
$PtLogDir = Join-Path $PtProjectDir 'Saved\Logs\tools'

function Get-PtEngineRoot {
    if ($env:POOLTOOL_UE_ENGINE) { return $env:POOLTOOL_UE_ENGINE }
    try {
        $key = Get-ItemProperty -Path 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.8' -Name InstalledDirectory -ErrorAction Stop
        if ($key.InstalledDirectory -and (Test-Path $key.InstalledDirectory)) { return $key.InstalledDirectory }
    } catch { }
    return 'C:\Program Files\Epic Games\UE_5.8'
}

$PtEngineRoot = Get-PtEngineRoot
$PtBuildBat = Join-Path $PtEngineRoot 'Engine\Build\BatchFiles\Build.bat'
$PtUbtDll = Join-Path $PtEngineRoot 'Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll'
$PtDotnetDir = Join-Path $PtEngineRoot 'Engine\Binaries\ThirdParty\DotNet\10.0\win-x64'
$PtEditorCmdExe = Join-Path $PtEngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$PtEditorExe = Join-Path $PtEngineRoot 'Engine\Binaries\Win64\UnrealEditor.exe'

function New-PtDirectory([string]$Path) {
    if (-not (Test-Path $Path)) { New-Item -ItemType Directory -Path $Path -Force | Out-Null }
    return $Path
}

function Get-PtStamp {
    return (Get-Date).ToString('yyyyMMdd-HHmmss') + '-' + $PID
}

function Format-PtArgument([string]$Value) {
    # Quote one command-line argument for CreateProcess (Start-Process -ArgumentList joins blindly).
    if ($Value -eq '') { return '""' }
    if ($Value -notmatch '[\s"]') { return $Value }
    $escaped = $Value -replace '(\\*)"', '$1$1\"'
    $escaped = $escaped -replace '(\\+)$', '$1$1'
    return '"' + $escaped + '"'
}

function Invoke-PtProcess {
    # Run an executable hidden, output to LogFile, kill it after TimeoutSeconds.
    # Returns @{ ExitCode; TimedOut; Seconds }.
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [Parameter(Mandatory = $true)][string]$LogFile,
        [int]$TimeoutSeconds = 3600
    )
    New-PtDirectory (Split-Path $LogFile -Parent) | Out-Null
    $argLine = ($Arguments | ForEach-Object { Format-PtArgument $_ }) -join ' '
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process -FilePath $FilePath -ArgumentList $argLine -NoNewWindow -PassThru `
        -RedirectStandardOutput $LogFile -RedirectStandardError ($LogFile + '.stderr')
    $handle = $process.Handle  # keeps ExitCode readable after exit (PowerShell 5.1 quirk)
    $timedOut = -not $process.WaitForExit($TimeoutSeconds * 1000)
    if ($timedOut) {
        Write-Host "  timed out after $TimeoutSeconds s; stopping process $($process.Id) and its children"
        & taskkill.exe /PID $process.Id /T /F | Out-Null
        $process.WaitForExit(30000) | Out-Null
    }
    $process.WaitForExit()
    $watch.Stop()
    return @{ ExitCode = $process.ExitCode; TimedOut = $timedOut; Seconds = [math]::Round($watch.Elapsed.TotalSeconds, 1); Pid = $process.Id }
}

function Invoke-PtNative {
    # Run a console program (or .bat) with all output to LogFile; returns its exit code.
    # $ErrorActionPreference is relaxed meanwhile: Windows PowerShell 5.1 turns redirected
    # stderr lines of native programs into errors, which 'Stop' would make fatal.
    param([Parameter(Mandatory = $true)][string]$FilePath, [string[]]$Arguments = @(), [Parameter(Mandatory = $true)][string]$LogFile)
    New-PtDirectory (Split-Path $LogFile -Parent) | Out-Null
    $saved = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        & $FilePath @Arguments *> $LogFile
        return $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $saved
    }
}
