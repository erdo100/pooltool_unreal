<#
.SYNOPSIS
Run an editor-Python script of this worktree's project headless.

.DESCRIPTION
Two ways to run it:
  -Mode Commandlet (default)  UnrealEditor-Cmd.exe <project> -run=pythonscript -script="<file> <args>"
                              no window, no world ticking; enough for importing assets,
                              building and saving levels (Scripts/import_*.py, build_*.py)
  -Mode Editor                UnrealEditor-Cmd.exe <project> [<map>] -ExecutePythonScript="<file> <args>"
                              a full editor that ticks. It quits as soon as the script has
                              run, unless the script calls
                              unreal.EditorPythonScripting.set_keep_python_script_alive(True);
                              it then quits once the script sets it back to False (or
                              the timeout kills it). See ue\tools\editor\wait_for_compilation.py.
Without -Gpu the editor runs with -nullrhi and holds a ue-build lock slot. With -Gpu it
renders offscreen (-RenderOffscreen, no window), and holds the gpu lock as well.

The log goes to ue\PoolToolUE\Saved\Logs\tools\python-<script>.log. Exit code: 0 when
the editor exits with 0 and the log has no "LogPython: Error"; 1 otherwise; 2 on a
timeout; 3 when no lock slot came in time.

.EXAMPLE
ue\tools\editor_python.ps1 -Script ue\PoolToolUE\Scripts\build_level.py
ue\tools\editor_python.ps1 -Script ue\tools\editor\wait_for_compilation.py -Mode Editor -Gpu -Map /Game/PoolTool/Maps/Main
#>
param(
    [Parameter(Mandatory = $true)][string]$Script,
    [string[]]$ScriptArgs = @(),
    [ValidateSet('Commandlet', 'Editor')][string]$Mode = 'Commandlet',
    [switch]$Gpu,
    [string]$Map = '',
    [int]$TimeoutMinutes = 30,
    [switch]$NoLock,
    [int]$LockTimeoutSeconds = 7200,
    [string[]]$ExtraArgs = @()
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

# Forward slashes: -ExecutePythonScript reads backslashes as escapes ("\tools" became a tab).
$scriptPath = ((Resolve-Path $Script).Path).Replace('\', '/')
$name = [IO.Path]::GetFileNameWithoutExtension($scriptPath)
$log = Join-Path $PtLogDir "python-$name.log"
$stdout = Join-Path $PtLogDir "python-$name.stdout.txt"
$command = (@($scriptPath) + $ScriptArgs | ForEach-Object { if ($_ -match '\s') { "'$_'" } else { $_ } }) -join ' '

function Invoke-Script {
    $arguments = @($PtProject)
    if ($Mode -eq 'Commandlet') {
        $arguments += @('-run=pythonscript', "-script=$command")
    } else {
        if ($Map) { $arguments += $Map }
        $arguments += @("-ExecutePythonScript=$command")
    }
    $arguments += @('-unattended', '-nopause', '-nosplash', '-NoSound', '-NoLiveCoding', "-abslog=$log")
    if ($Gpu) { $arguments += '-RenderOffscreen' } else { $arguments += '-nullrhi' }
    $arguments += $ExtraArgs
    Write-Host "editor_python: $name ($Mode, $(if ($Gpu) { 'offscreen GPU' } else { 'nullrhi' }))"
    $run = Invoke-PtProcess -FilePath $PtEditorCmdExe -Arguments $arguments -LogFile $stdout -TimeoutSeconds ($TimeoutMinutes * 60)
    $pythonErrors = @(Select-String -Path $log -Pattern 'LogPython: Error' -ErrorAction SilentlyContinue)
    $pythonErrors | Select-Object -First 20 | ForEach-Object { Write-Host ('  ' + $_.Line.Trim()) }
    Write-Host ("editor_python: {0} finished in {1} s, exit {2}, {3} Python errors (log {4})" -f $name, $run.Seconds, $run.ExitCode, $pythonErrors.Count, $log)
    if ($run.TimedOut) { return 2 }
    if ($run.ExitCode -ne 0 -or $pythonErrors.Count -gt 0) { return 1 }
    return 0
}

$slots = @()
$code = 1
try {
    if (-not $NoLock) {
        try {
            $slots += Enter-PtLock -Pool 'ue-build' -Note "python $name $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds
            if ($Gpu) { $slots += Enter-PtLock -Pool 'gpu' -Note "python $name $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds }
        } catch { Write-Host $_.Exception.Message; $code = 3; throw }
    }
    $code = Invoke-Script
} catch {
    if ($code -ne 3) { Write-Host $_.Exception.Message; $code = 1 }
} finally {
    foreach ($s in $slots) { Exit-PtLock -SlotDir $s }
}
exit $code
