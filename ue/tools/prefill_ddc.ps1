<#
.SYNOPSIS
Fill the shared derived data cache: start the editor offscreen on the default level and
wait until its shaders and assets have compiled.

.DESCRIPTION
The cache is %LOCALAPPDATA%\pooltool_unreal\DDC (Config/DefaultEngine.ini), shared by
every worktree, so this runs once per machine (and again after engine updates or when
new materials arrive; it is cheap when the cache is warm). It holds a ue-build slot and
the gpu lock, starts UnrealEditor-Cmd with the level (default /Game/PoolTool/Maps/Main,
built by rebuild_assets.ps1 first if missing) and -RenderOffscreen (no window), and runs
ue\tools\editor\wait_for_compilation.py, which quits the editor once nothing has been
left to compile for 20 s, or after -MaxMinutes (default 45). It prints how long it took
and whether it finished or was stopped.

.EXAMPLE
ue\tools\prefill_ddc.ps1
ue\tools\prefill_ddc.ps1 -MaxMinutes 10
#>
param(
    [string]$Map = '/Game/PoolTool/Maps/Main',
    [int]$MaxMinutes = 45
)

. (Join-Path $PSScriptRoot 'common.ps1')

$mapFile = Join-Path $PtProjectDir ('Content' + ($Map -replace '^/Game', '' -replace '/', '\') + '.umap')
if (-not (Test-Path $mapFile)) {
    Write-Host "prefill_ddc: $Map does not exist yet; building the assets first"
    & (Join-Path $PSScriptRoot 'rebuild_assets.ps1')
    if ($LASTEXITCODE -ne 0) { exit 1 }
}
$watch = [Diagnostics.Stopwatch]::StartNew()
& (Join-Path $PSScriptRoot 'editor_python.ps1') -Script (Join-Path $PSScriptRoot 'editor\wait_for_compilation.py') `
    -ScriptArgs @('--max-minutes', "$MaxMinutes") -Mode Editor -Gpu -Map $Map -TimeoutMinutes ($MaxMinutes + 10)
$code = $LASTEXITCODE
$watch.Stop()
$log = Join-Path $PtLogDir 'python-wait_for_compilation.log'
$final = Select-String -Path $log -Pattern 'PTPREFILL (done|stopped)' -ErrorAction SilentlyContinue | Select-Object -Last 1
if ($final) { Write-Host ('prefill_ddc: ' + ($final.Line -replace '^.*PTPREFILL ', '')) }
Write-Host ("prefill_ddc: {0:N0} s in all (editor start included), exit {1}" -f $watch.Elapsed.TotalSeconds, $code)
exit $code
