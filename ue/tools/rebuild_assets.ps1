<#
.SYNOPSIS
Rebuild every generated asset of the project (everything under ue\PoolToolUE\Content).

.DESCRIPTION
The rule (ue_port/WAVE_C.md, "Assets"): .uasset and .umap files are made only by the
editor-Python scripts in ue\PoolToolUE\Scripts, are not versioned (Content/ is ignored by
git), and are rebuilt after every merge, in a fresh worktree, and before packaging. Nobody
edits one by hand.

Order: every Scripts\import_*.py in name order (models, textures, materials), then every
Scripts\build_*.py in name order (levels and anything that uses imported assets). Each
script runs in its own headless editor through editor_python.ps1; a script that needs a
ticking editor says so in its first ten lines with "# pt-mode: editor", one that needs to
render with "# pt-gpu". A package adds its script there; this file needs no change.

-Clean deletes Content\PoolTool first, so nothing stale survives. Exit code: 0 when every
script succeeded, else 1 (the failing scripts are listed).

.EXAMPLE
ue\tools\rebuild_assets.ps1
ue\tools\rebuild_assets.ps1 -Clean
ue\tools\rebuild_assets.ps1 -Only build_level
#>
param(
    [switch]$Clean,
    [string]$Only = '',
    [int]$TimeoutMinutes = 60
)

. (Join-Path $PSScriptRoot 'common.ps1')

$scriptsDir = Join-Path $PtProjectDir 'Scripts'
$scripts = @(Get-ChildItem -Path $scriptsDir -Filter 'import_*.py' | Sort-Object Name) +
    @(Get-ChildItem -Path $scriptsDir -Filter 'build_*.py' | Sort-Object Name)
if ($Only) { $scripts = @($scripts | Where-Object { $_.BaseName -eq $Only }) }
if ($scripts.Count -eq 0) { Write-Host "rebuild_assets: no scripts in $scriptsDir"; exit 1 }

if ($Clean) {
    $generated = Join-Path $PtProjectDir 'Content\PoolTool'
    if (Test-Path $generated) {
        Write-Host "rebuild_assets: deleting $generated"
        Remove-Item -LiteralPath $generated -Recurse -Force
    }
}

$failed = @()
$watch = [Diagnostics.Stopwatch]::StartNew()
foreach ($script in $scripts) {
    $head = (Get-Content -LiteralPath $script.FullName -TotalCount 10) -join "`n"
    $arguments = @{ Script = $script.FullName; TimeoutMinutes = $TimeoutMinutes }
    if ($head -match '#\s*pt-mode:\s*editor') { $arguments.Mode = 'Editor' }
    if ($head -match '#\s*pt-gpu') { $arguments.Gpu = $true }
    & (Join-Path $PSScriptRoot 'editor_python.ps1') @arguments
    if ($LASTEXITCODE -ne 0) { $failed += $script.Name }
}
$watch.Stop()
if ($failed.Count -gt 0) {
    Write-Host ("rebuild_assets: FAILED {0} of {1} scripts: {2} ({3:N0} s)" -f $failed.Count, $scripts.Count, ($failed -join ', '), $watch.Elapsed.TotalSeconds)
    exit 1
}
Write-Host ("rebuild_assets: {0} scripts done in {1:N0} s" -f $scripts.Count, $watch.Elapsed.TotalSeconds)
exit 0
