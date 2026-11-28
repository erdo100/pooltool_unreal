<#
.SYNOPSIS
Build the Unreal project of this worktree (editor or game target) with UnrealBuildTool.

.DESCRIPTION
Takes a slot of the ue-build lock (at most three builds or headless editors on this
machine at once, across all worktrees), then runs UnrealBuildTool directly with the
engine's bundled dotnet. Not through Build.bat: Build.bat holds one lock file in %TMP%
for the whole build, so it runs one build per machine at a time (measured in B1: three
"parallel" clean builds finished after 122, 238 and 359 s). UBT gets:
  -NoMutex                 UBT's own global mutex would allow one build per engine install;
                           the ue-build lock limits builds instead
  -NoUBA -UBADisableRemote compile without UBA's detours and without its remote listener:
                           with the listener, every build whose makefile was just made
                           idled 40 s (0.0.0.0:1345), one at a time
  -MaxParallelActions=6    compile jobs per build (B1 measured the choice; see
                           plan/wave-b/B1.md; POOLTOOL_UE_MAX_ACTIONS overrides)
  -UBARootDir, -Log        per worktree, so parallel builds share no files; fixed paths,
                           because UBT recreates its makefile when the command line changes
The full log goes to ue\PoolToolUE\Saved\Logs\tools\build-<target>.log; errors are
printed. Exit code: UnrealBuildTool's (0 = success), 3 = no lock slot in time.

.EXAMPLE
ue\tools\build.ps1                 # editor target (UnrealEditor-PoolToolUE.dll), Development
ue\tools\build.ps1 -Target Game    # PoolToolUE.exe
ue\tools\build.ps1 -Clean          # rebuild from scratch
#>
param(
    [ValidateSet('Editor', 'Game')][string]$Target = 'Editor',
    [ValidateSet('Development', 'DebugGame', 'Shipping')][string]$Configuration = 'Development',
    [int]$MaxParallelActions = 0,
    [switch]$Clean,
    [switch]$NoLock,
    [int]$LockTimeoutSeconds = 7200,
    [string[]]$UbtArgs = @()
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

if ($MaxParallelActions -le 0) {
    $MaxParallelActions = 6
    if ($env:POOLTOOL_UE_MAX_ACTIONS) { $MaxParallelActions = [int]$env:POOLTOOL_UE_MAX_ACTIONS }
}
$targetName = 'PoolToolUEEditor'
if ($Target -eq 'Game') { $targetName = 'PoolToolUE' }
New-PtDirectory $PtLogDir | Out-Null
$log = Join-Path $PtLogDir "build-$targetName-$Configuration.log"
$ubtLog = Join-Path $PtLogDir "ubt-$targetName-$Configuration.log"

function Invoke-PtUbt {
    # Run UnrealBuildTool (bundled dotnet) with output to LogFile; returns its exit code.
    # Every UBT backs up and later rewrites one machine-wide file,
    # %LOCALAPPDATA%\UnrealBuildTool\Trace.uba, within its first second; two starting
    # together crash (FileNotFoundException in Log.BackupLogFile, seen in B1). So the start
    # holds the one-slot lock ubt-start for a few seconds; the build itself runs in parallel.
    param([string[]]$Arguments, [string]$LogFile)
    $startSlot = Enter-PtLock -Pool 'ubt-start' -Note "ubt start $PtRepoRoot" -TimeoutSeconds 600
    try {
        $argLine = ($Arguments | ForEach-Object { Format-PtArgument $_ }) -join ' '
        $process = Start-Process -FilePath (Join-Path $PtDotnetDir 'dotnet.exe') -ArgumentList $argLine -NoNewWindow -PassThru `
            -WorkingDirectory (Join-Path $PtEngineRoot 'Engine\Source') -RedirectStandardOutput $LogFile -RedirectStandardError ($LogFile + '.stderr')
        $handle = $process.Handle  # keeps ExitCode readable (Windows PowerShell 5.1)
        $process.WaitForExit(3000) | Out-Null
    } finally {
        Exit-PtLock -SlotDir $startSlot
    }
    $process.WaitForExit()
    $stderr = Get-Content -Raw -LiteralPath ($LogFile + '.stderr') -ErrorAction SilentlyContinue
    if ($stderr) { Add-Content -LiteralPath $LogFile -Value $stderr }
    return $process.ExitCode
}

$slot = $null
if (-not $NoLock) {
    try { $slot = Enter-PtLock -Pool 'ue-build' -Note "build $targetName $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds }
    catch { Write-Host $_.Exception.Message; exit 3 }
}
$code = 1
try {
    $slotName = 'caller'
    if ($slot) { $slotName = Split-Path $slot -Leaf }
    # UBA's folder of this worktree (parallel builds share nothing). It must not change
    # between runs: UBT recreates its makefile whenever the command line changes.
    $ubaRoot = New-PtDirectory (Join-Path $PtProjectDir 'Intermediate\UBA')
    $common = @($PtUbtDll, $targetName, 'Win64', $Configuration, "-Project=$PtProject", '-NoMutex', '-NoUBA', '-UBADisableRemote',
        "-MaxParallelActions=$MaxParallelActions", "-UBARootDir=$ubaRoot", "-Log=$ubtLog", '-NoHotReloadFromIDE') + $UbtArgs
    # What Build.bat and GetDotnetPath.bat set up, minus Build.bat's machine-wide lock file.
    $env:UE_DOTNET_VERSION = '10.0'
    $env:DOTNET_ROOT = $PtDotnetDir
    $env:DOTNET_MULTILEVEL_LOOKUP = '0'
    $env:DOTNET_ROLL_FORWARD = 'LatestMajor'
    if (-not ($env:PATH -like "$PtDotnetDir;*")) { $env:PATH = "$PtDotnetDir;$env:PATH" }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    if ($Clean) {
        Write-Host "build: cleaning $targetName $Configuration"
        Invoke-PtUbt -Arguments ($common + '-Clean') -LogFile ($log + '.clean') | Out-Null
    }
    Write-Host "build: $targetName $Configuration, $MaxParallelActions parallel actions, lock $slotName"
    $code = Invoke-PtUbt -Arguments $common -LogFile $log
    if ($code -ne 0 -and (Select-String -Path $log -Pattern 'Trace\.uba' -Quiet)) {
        # Two UBTs touched %LOCALAPPDATA%\UnrealBuildTool\Trace.uba at the same moment
        # (see Invoke-PtUbt); the build itself is fine to repeat.
        Write-Host 'build: UBT tripped over the shared Trace.uba; running it once more'
        Start-Sleep -Seconds (2 + (Get-Random -Maximum 4))
        $code = Invoke-PtUbt -Arguments $common -LogFile $log
    }
    $watch.Stop()
    $problems = Select-String -Path $log -Pattern '(error|warning) [A-Z]+[0-9]+:|: error|: fatal error|^\s*ERROR:' -ErrorAction SilentlyContinue
    $problems | Select-Object -First 40 | ForEach-Object { Write-Host ('  ' + $_.Line.Trim()) }
    $result = (Select-String -Path $log -Pattern '^Result: ' -ErrorAction SilentlyContinue | Select-Object -Last 1)
    $resultText = 'no result line'
    if ($result) { $resultText = $result.Line.Trim() }
    Write-Host ("build: {0} in {1:N0} s, exit {2} (log {3})" -f $resultText, $watch.Elapsed.TotalSeconds, $code, $log)
} finally {
    if ($slot) { Exit-PtLock -SlotDir $slot }
}
exit $code
