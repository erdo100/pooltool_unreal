<#
.SYNOPSIS
Run the project's automation tests headless and report the result.

.DESCRIPTION
Holds one ue-build lock slot for the whole run, builds the editor target incrementally
(skip with -NoBuild), then starts
  UnrealEditor-Cmd.exe PoolToolUE.uproject -ExecCmds="Automation RunTests <Filter>;Quit"
      -nullrhi -unattended -nopause -nosplash -NoSound -ReportExportPath=<dir>
no window, no GPU, no Python server. It reads the report (index.json), prints every
failed test with its errors, and exits with
  0  every test passed (warnings allowed)
  1  a test failed
  2  no test ran, the editor crashed or timed out, or no report was written
  3  no lock slot in time, or the build failed
Logs and reports go to ue\PoolToolUE\Saved\Automation\<time>-<pid>\.

-Gpu runs the rendering tests instead: the editor renders offscreen (-RenderOffscreen
instead of -nullrhi, no window), the gpu lock is held as well, and the default filter is
PoolToolGpu (tests that need a GPU are named PoolToolGpu.<Area>.<Test>, so the headless
run never picks them up).

-Python <python.exe> sets POOLTOOL_PYTHON for the editor, so the link's server tests
(PoolToolUE.Link.Server.*, C1) start the real ptserver with it; without it (or an
inherited POOLTOOL_PYTHON) they skip with a warning. -Python venv takes the checkout's .venv.

.EXAMPLE
ue\tools\run_tests.ps1                                   # every PoolToolUE test
ue\tools\run_tests.ps1 -Filter PoolToolUE.Playback       # one package's tests
ue\tools\run_tests.ps1 -NoBuild -Filter PoolToolUE.Core.Units
ue\tools\run_tests.ps1 -Gpu -Filter PoolToolGpu.Export    # rendering tests of one package
ue\tools\run_tests.ps1 -Python venv                       # also the server tests with the real ptserver
#>
param(
    [string]$Filter = '',
    [switch]$Gpu,
    [switch]$NoBuild,
    [switch]$NoLock,
    [int]$TimeoutMinutes = 20,
    [int]$LockTimeoutSeconds = 7200,
    [string]$Python = '',
    [string[]]$ExtraArgs = @()
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

if ($Filter -eq '') { if ($Gpu) { $Filter = 'PoolToolGpu' } else { $Filter = 'PoolToolUE' } }
if ($Python -eq 'venv') { $Python = Join-Path $PtRepoRoot '.venv\Scripts\python.exe' }
if ($Python) {
    if (-not (Test-Path -LiteralPath $Python)) { Write-Host "run_tests: no Python at $Python"; exit 3 }
    # Through POOLTOOL_PYTHON, which only the link's server tests read: -PtPython would also
    # override PtRuntimePaths for every other test (C10's path tests check that very rule).
    $env:POOLTOOL_PYTHON = [IO.Path]::GetFullPath($Python)
}
$rhi = '-nullrhi'
if ($Gpu) { $rhi = '-RenderOffscreen' }
$runDir = New-PtDirectory (Join-Path $PtProjectDir ('Saved\Automation\' + (Get-PtStamp)))
$editorLog = Join-Path $runDir 'editor.log'
$stdout = Join-Path $runDir 'stdout.txt'

function Invoke-Tests {
    if (-not $NoBuild) {
        & (Join-Path $PSScriptRoot 'build.ps1') -Target Editor -NoLock
        if ($LASTEXITCODE -ne 0) { Write-Host 'run_tests: the build failed'; return 3 }
    }
    $arguments = @($PtProject, "-ExecCmds=Automation RunTests $Filter;Quit", $rhi,'-unattended', '-nopause',
        '-nosplash', '-NoSound', '-NoLiveCoding', "-ReportExportPath=$runDir", "-abslog=$editorLog") + $ExtraArgs
    Write-Host "run_tests: $Filter, editor with $rhi (report in $runDir)"
    $run = Invoke-PtProcess -FilePath $PtEditorCmdExe -Arguments $arguments -LogFile $stdout -TimeoutSeconds ($TimeoutMinutes * 60)
    $reportFile = Join-Path $runDir 'index.json'
    if (-not (Test-Path $reportFile)) {
        Write-Host ("run_tests: no report (editor exit {0}, {1} s, timed out: {2}); last lines of {3}:" -f $run.ExitCode, $run.Seconds, $run.TimedOut, $editorLog)
        if (Test-Path $editorLog) { Get-Content $editorLog -Tail 25 | ForEach-Object { Write-Host ('  ' + $_) } }
        return 2
    }
    $report = Get-Content -Raw -Encoding UTF8 $reportFile | ConvertFrom-Json
    $total = $report.succeeded + $report.succeededWithWarnings + $report.failed + $report.notRun
    foreach ($test in $report.tests) {
        if ($test.state -ne 'Success') {
            Write-Host ("  {0}: {1}" -f $test.state.ToUpper(), $test.fullTestPath)
            foreach ($entry in $test.entries) {
                if ($entry.event.type -eq 'Error' -or $entry.event.type -eq 'Warning') {
                    Write-Host ("      [{0}] {1}" -f $entry.event.type, $entry.event.message)
                }
            }
        }
    }
    Write-Host ("run_tests: {0} passed, {1} with warnings, {2} failed, {3} not run of {4}; editor {5} s, exit {6}" -f `
        $report.succeeded, $report.succeededWithWarnings, $report.failed, $report.notRun, $total, $run.Seconds, $run.ExitCode)
    if ($total -eq 0 -or $run.TimedOut) { return 2 }
    if ($report.failed -gt 0 -or $report.notRun -gt 0) { return 1 }
    if ($run.ExitCode -ne 0) { Write-Host 'run_tests: every test passed but the editor exited with an error'; return 2 }
    return 0
}

$slots = @()
if (-not $NoLock) {
    # Always ue-build before gpu (every tool takes them in this order, so none deadlocks).
    try {
        $slots += Enter-PtLock -Pool 'ue-build' -Note "tests $Filter $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds
        if ($Gpu) { $slots += Enter-PtLock -Pool 'gpu' -Note "tests $Filter $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds }
    } catch {
        Write-Host $_.Exception.Message
        foreach ($s in $slots) { Exit-PtLock -SlotDir $s }
        exit 3
    }
}
$code = 2
try {
    $code = Invoke-Tests
} finally {
    foreach ($s in $slots) { Exit-PtLock -SlotDir $s }
}
exit $code
