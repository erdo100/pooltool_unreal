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
  0  every test passed (warnings allowed, but see "skipped" below)
  1  a test failed, or a test was skipped that must not be
  2  no test ran, the editor crashed or timed out, or no report was written
  3  no lock slot in time, or the build failed
Logs and reports go to ue\PoolToolUE\Saved\Automation\<time>-<pid>\.

-Gpu runs the rendering tests instead: the editor renders offscreen (-RenderOffscreen
instead of -nullrhi, no window), the gpu lock is held as well, and the default filter is
PoolToolGpu (tests that need a GPU are named PoolToolGpu.<Area>.<Test>, so the headless
run never picks them up).

-Python <python.exe> sets POOLTOOL_PYTHON for the editor, so the link's server tests
(PoolToolUE.Link.Server.*, C1) start the real ptserver with it. -Python venv takes the
checkout's .venv, and is the default when the checkout has one (wave E); -NoPython runs
without it.

Skipped tests (wave E): a test that cannot run says so with a warning that starts with
"skipped:". Such a warning fails the run (exit 1) unless -AllowSkip is given, with one
exception: "skipped: no Content/" (PoolToolUE.Assets.Paths in a worktree whose assets were
never built) fails only with -RequireContent. Before wave E the server tests passed with
their skip warning, so a plain run never talked to the real server.

.EXAMPLE
ue\tools\run_tests.ps1                                   # every PoolToolUE test
ue\tools\run_tests.ps1 -Filter PoolToolUE.Playback       # one package's tests
ue\tools\run_tests.ps1 -NoBuild -Filter PoolToolUE.Core.Units
ue\tools\run_tests.ps1 -Gpu -Filter PoolToolGpu.Export    # rendering tests of one package
ue\tools\run_tests.ps1 -Python venv                       # the server tests with the real ptserver (the default with a .venv)
ue\tools\run_tests.ps1 -NoPython -AllowSkip               # a worktree without a .venv
#>
param(
    [string]$Filter = '',
    [switch]$Gpu,
    [switch]$NoBuild,
    [switch]$NoLock,
    [int]$TimeoutMinutes = 20,
    [int]$LockTimeoutSeconds = 7200,
    [string]$Python = '',
    [switch]$NoPython,
    [switch]$AllowSkip,
    [switch]$RequireContent,
    [string[]]$ExtraArgs = @()
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

if ($Filter -eq '') { if ($Gpu) { $Filter = 'PoolToolGpu' } else { $Filter = 'PoolToolUE' } }
if ($Python -eq '' -and -not $NoPython -and (Test-Path -LiteralPath (Join-Path $PtRepoRoot '.venv\Scripts\python.exe'))) {
    $Python = 'venv'
}
if ($NoPython) { $Python = ''; Remove-Item Env:POOLTOOL_PYTHON -ErrorAction SilentlyContinue }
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
    # Skips (wave E): warnings that start with "skipped:".
    $fatalSkips = @()
    $skips = 0
    foreach ($test in $report.tests) {
        foreach ($entry in $test.entries) {
            if ($entry.event.type -ne 'Warning' -or -not ($entry.event.message -match '^skipped:')) { continue }
            $skips++
            $isContent = $entry.event.message -match '^skipped: no Content/'
            if (($isContent -and $RequireContent) -or (-not $isContent -and -not $AllowSkip)) {
                $fatalSkips += ('{0}: {1}' -f $test.fullTestPath, $entry.event.message)
            }
        }
    }
    Write-Host ("run_tests: {0} passed, {1} with warnings, {2} failed, {3} not run of {4}; {5} skipped; editor {6} s, exit {7}" -f `
        $report.succeeded, $report.succeededWithWarnings, $report.failed, $report.notRun, $total, $skips, $run.Seconds, $run.ExitCode)
    if ($total -eq 0 -or $run.TimedOut) { return 2 }
    if ($report.failed -gt 0 -or $report.notRun -gt 0) { return 1 }
    if ($fatalSkips.Count -gt 0) {
        Write-Host 'run_tests: tests were skipped (-AllowSkip accepts that; -Python venv runs the server tests):'
        $fatalSkips | ForEach-Object { Write-Host ('  ' + $_) }
        return 1
    }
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
