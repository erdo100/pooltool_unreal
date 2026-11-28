<#
.SYNOPSIS
Take screenshots of the running game (UI included) offscreen, without a visible window.

.DESCRIPTION
Starts the project as a game (UnrealEditor-Cmd.exe <project> -game, uncooked content, no
packaging needed) with -RenderOffscreen at -ResX x -ResY, passes the extra arguments
through (e.g. -PtMock -PtMode=viewer -PtDemo=Table), and lets UPtScreenshotSubsystem
(Source/PoolToolUE/Private/Core) do the rest inside the game: wait until the ready
condition holds (the log line -WaitLog, else the world has begun play; then -WaitFrames
frames and -WaitSeconds seconds, and no shader or asset still compiling), capture the
game window through Slate so UMG widgets (HUD, menus) are in the picture, write the PNG(s),
quit. If no package set a camera by then, it views through the level actor tagged
-ViewTarget (default PtDefaultCamera; '' to leave the camera alone). With -EachLog the
shots after the first are taken at each further log line containing -WaitLog instead of
-IntervalSeconds apart (the game's autoplay logs "[Game] autoplay snapshot" once while each
shot plays and at its end).

Holds a ue-build slot, then the gpu lock (like every tool, in this order). Builds the
level first if Content/ has none (rebuild_assets.ps1). Exit code: 0 when every PNG exists
(their paths are printed), 1 when the game ended without them (the reason from its log is
printed) or an autoplay logged "[Game] autoplay failed" (wave E), 2 on the timeout, 3 when
no lock slot came in time. ue\tools\autoplay_check.py checks whole autoplayed games
without pictures.

.EXAMPLE
ue\tools\screenshot.ps1 -Out C:\temp\level.png
ue\tools\screenshot.ps1 -Out C:\temp\hud.png -WaitLog '[HUD] demo ready' -GameArgs '-PtMock -PtDemo=HUD'
ue\tools\screenshot.ps1 -Out C:\temp\viewer.png -Count 3 -IntervalSeconds 0.5 -GameArgs '-PtMock -PtMode=viewer'
ue\tools\screenshot.ps1 -Out C:\temp\game.png -WaitLog '[Game] autoplay snapshot' -EachLog -Count 7 -WaitSeconds 0 -WaitFrames 2 -TimeoutMinutes 15 -GameArgs '-PtAutoplay=5 -PtGameType=NINEBALL'
& ue\tools\screenshot.ps1 -Out C:\temp\hud.png -- -PtMock -PtDemo=HUD     # in-process call: '--' works too
#>
[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [int]$ResX = 1280,
    [int]$ResY = 720,
    [string]$WaitLog = '',
    [int]$WaitFrames = 30,
    [double]$WaitSeconds = 2,
    [int]$Count = 1,
    [double]$IntervalSeconds = 1,
    [switch]$EachLog,
    [string]$ViewTarget = 'PtDefaultCamera',
    [string]$Map = '',
    [string]$GameArgs = '',
    [int]$TimeoutMinutes = 5,
    [int]$LockTimeoutSeconds = 7200,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Rest = @()
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

$Out = [IO.Path]::GetFullPath($Out)
$extra = @($GameArgs -split '\s+' | Where-Object { $_ }) + @($Rest | Where-Object { $_ -ne '--' })
$expected = @()
if ($Count -le 1) { $expected = @($Out) } else {
    $base = Join-Path (Split-Path $Out -Parent) ([IO.Path]::GetFileNameWithoutExtension($Out))
    $expected = 1..$Count | ForEach-Object { '{0}_{1:000}{2}' -f $base, $_, [IO.Path]::GetExtension($Out) }
}

if (-not (Test-Path (Join-Path $PtProjectDir 'Content\PoolTool\Maps\Main.umap'))) {
    Write-Host 'screenshot: the default level does not exist yet; building the assets first'
    & (Join-Path $PSScriptRoot 'rebuild_assets.ps1')
    if ($LASTEXITCODE -ne 0) { exit 1 }
}

function Invoke-Screenshot {
    foreach ($file in $expected) { Remove-Item -LiteralPath $file -ErrorAction SilentlyContinue }
    New-PtDirectory (Split-Path $Out -Parent) | Out-Null
    $log = Join-Path $PtLogDir ('screenshot-' + [IO.Path]::GetFileNameWithoutExtension($Out) + '.log')
    $inv = [Globalization.CultureInfo]::InvariantCulture
    # Unreal reads -Key="value with spaces"; so these two are written by hand, not through
    # Format-PtArgument (which would quote the whole token).
    $parts = @((Format-PtArgument $PtProject))
    if ($Map) { $parts += (Format-PtArgument $Map) }
    # -ForceRes: without it Unreal shrinks a window larger than the desktop's work area, even
    # offscreen (asked for 1920 x 1080, wave D got 888 x 500 on this laptop).
    $parts += @('-game', '-RenderOffscreen', '-windowed', "-ResX=$ResX", "-ResY=$ResY", '-ForceRes', '-unattended', '-nosplash',
        '-NoSound', '-NoLiveCoding', ('-abslog="' + $log + '"'), ('-PtShot="' + $Out + '"'),
        "-PtShotFrames=$WaitFrames", ('-PtShotSeconds=' + $WaitSeconds.ToString($inv)), "-PtShotCount=$Count",
        ('-PtShotInterval=' + $IntervalSeconds.ToString($inv)), ('-PtShotTimeout=' + ($TimeoutMinutes * 60 - 30)))
    if ($WaitLog) { $parts += ('-PtShotWaitLog="' + $WaitLog + '"') }
    if ($EachLog) { $parts += '-PtShotEachLog' }
    if ($ViewTarget) { $parts += "-PtShotViewTarget=$ViewTarget" }
    $parts += ($extra | ForEach-Object { Format-PtArgument $_ })
    $argLine = $parts -join ' '
    Write-Host "screenshot: $ResX x $ResY, $Count shot(s), ready: $(if ($WaitLog) { $WaitLog } else { 'world begun play' }) $($extra -join ' ')"
    $stdout = $log + '.stdout'
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process -FilePath $PtEditorCmdExe -ArgumentList $argLine -NoNewWindow -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError ($stdout + '.err')
    $handle = $process.Handle
    if (-not $process.WaitForExit($TimeoutMinutes * 60 * 1000)) {
        Write-Host "screenshot: timed out after $TimeoutMinutes min; stopping the game"
        & taskkill.exe /PID $process.Id /T /F | Out-Null
        return 2
    }
    $watch.Stop()
    $missing = @($expected | Where-Object { -not (Test-Path -LiteralPath $_) })
    if ($missing.Count -gt 0) {
        Write-Host ("screenshot: no PNG after {0:N0} s (game exit {1}); from {2}:" -f $watch.Elapsed.TotalSeconds, $process.ExitCode, $log)
        Select-String -Path $log -Pattern '\[Screenshot\]|Fatal|Error' -ErrorAction SilentlyContinue | Select-Object -Last 12 |
            ForEach-Object { Write-Host ('  ' + $_.Line) }
        return 1
    }
    Write-Host ("screenshot: done in {0:N0} s" -f $watch.Elapsed.TotalSeconds)
    foreach ($file in $expected) { Write-Output $file }
    # Wave E: an autoplay that did not play its game still pads its snapshot lines, so the
    # pictures exist; its failure line decides (E3.2).
    $failed = @(Select-String -Path $log -SimpleMatch -Pattern '[Game] autoplay failed' -ErrorAction SilentlyContinue)
    if ($failed.Count -gt 0) {
        Write-Host ('screenshot: the autoplay failed: ' + $failed[0].Line)
        return 1
    }
    return 0
}

$slots = @()
try {
    $slots += Enter-PtLock -Pool 'ue-build' -Note "screenshot $Out" -TimeoutSeconds $LockTimeoutSeconds
    $slots += Enter-PtLock -Pool 'gpu' -Note "screenshot $Out" -TimeoutSeconds $LockTimeoutSeconds
} catch {
    Write-Host $_.Exception.Message
    foreach ($s in $slots) { Exit-PtLock -SlotDir $s }
    exit 3
}
$code = 1
try {
    $result = @(Invoke-Screenshot)
    $code = $result[-1]
    if ($result.Count -gt 1) { $result[0..($result.Count - 2)] | ForEach-Object { Write-Output $_ } }
} finally {
    foreach ($s in $slots) { Exit-PtLock -SlotDir $s }
}
exit $code
