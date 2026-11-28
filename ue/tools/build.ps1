<#
.SYNOPSIS
Build the Unreal project of this worktree (editor or game target) with Build.bat.

.DESCRIPTION
Takes a slot of the ue-build lock (at most three builds or headless editors on this
machine at once, across all worktrees), then runs UnrealBuildTool with:
  -NoMutex                 UBT's own global mutex would allow one build per engine install;
                           the ue-build lock limits builds instead
  -NoUBA                   no Unreal Build Accelerator: no network listener (UBA listens on
                           0.0.0.0:1345), no shared CAS store between parallel builds
  -MaxParallelActions=8    compile jobs per build, so three builds fit in 31.7 GB
                           (measured in plan/wave-b/B1.md; POOLTOOL_UE_MAX_ACTIONS overrides)
  -UBARootDir, -Log        per build and per worktree, so parallel builds share no files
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
    [int]$LockTimeoutSeconds = 7200
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

if ($MaxParallelActions -le 0) {
    $MaxParallelActions = 8
    if ($env:POOLTOOL_UE_MAX_ACTIONS) { $MaxParallelActions = [int]$env:POOLTOOL_UE_MAX_ACTIONS }
}
$targetName = 'PoolToolUEEditor'
if ($Target -eq 'Game') { $targetName = 'PoolToolUE' }
New-PtDirectory $PtLogDir | Out-Null
$log = Join-Path $PtLogDir "build-$targetName-$Configuration.log"
$ubtLog = Join-Path $PtLogDir "ubt-$targetName-$Configuration.log"

$slot = $null
if (-not $NoLock) {
    try { $slot = Enter-PtLock -Pool 'ue-build' -Note "build $targetName $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds }
    catch { Write-Host $_.Exception.Message; exit 3 }
}
$code = 1
$ubaRoot = $null
try {
    $slotName = 'caller'
    if ($slot) { $slotName = Split-Path $slot -Leaf }
    # A UBA folder of this build's own (with -NoUBA it stays nearly empty); removed afterwards.
    $ubaRoot = New-PtDirectory (Join-Path $env:TEMP ("pt-uba-" + $PID))
    $common = @($targetName, 'Win64', $Configuration, "-Project=$PtProject", '-NoMutex', '-NoUBA',
        "-MaxParallelActions=$MaxParallelActions", "-UBARootDir=$ubaRoot", "-Log=$ubtLog", '-NoHotReloadFromIDE')
    $watch = [Diagnostics.Stopwatch]::StartNew()
    if ($Clean) {
        Write-Host "build: cleaning $targetName $Configuration"
        Invoke-PtNative -FilePath $PtBuildBat -Arguments ($common + '-Clean') -LogFile ($log + '.clean') | Out-Null
    }
    Write-Host "build: $targetName $Configuration, $MaxParallelActions parallel actions, lock $slotName"
    $code = Invoke-PtNative -FilePath $PtBuildBat -Arguments $common -LogFile $log
    $watch.Stop()
    $problems = Select-String -Path $log -Pattern '(error|warning) [A-Z]+[0-9]+:|: error|: fatal error|^\s*ERROR:' -ErrorAction SilentlyContinue
    $problems | Select-Object -First 40 | ForEach-Object { Write-Host ('  ' + $_.Line.Trim()) }
    $result = (Select-String -Path $log -Pattern '^Result: ' -ErrorAction SilentlyContinue | Select-Object -Last 1)
    $resultText = 'no result line'
    if ($result) { $resultText = $result.Line.Trim() }
    Write-Host ("build: {0} in {1:N0} s, exit {2} (log {3})" -f $resultText, $watch.Elapsed.TotalSeconds, $code, $log)
} finally {
    if ($slot) { Exit-PtLock -SlotDir $slot }
    if ($ubaRoot) { Remove-Item -LiteralPath $ubaRoot -Recurse -Force -ErrorAction SilentlyContinue }
}
exit $code
