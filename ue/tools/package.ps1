<#
.SYNOPSIS
Package the game: PoolToolUE.exe (cooked, Development) with a bundled Python runtime, into
ue\PoolToolUE\Packaged\ (ignored by git). Owner: C10.

.DESCRIPTION
Steps (each can be skipped, so a repeat run after a change takes only what changed):
  1. rebuild_assets.ps1             every generated asset (Content/ is not in git)
  2. ue\packaging\make_runtime.py   the bundled Python runtime, in ue\packaging\runtime\
                                    (no download, no pip: base Python + the environment's
                                    site-packages; see make_runtime.py)
  3. build.ps1 (editor, game)       the targets, under the ue-build lock like every build
  4. UAT BuildCookRun               -skipbuild -cook -stage -pak -iostore -archive, run through
                                    the engine's dotnet (not Build.bat or RunUAT.bat: those
                                    serialize the machine), under one ue-build slot
  5. copy the runtime               to <Packaged>\Windows\PtRuntime\ (next to PoolToolUE.exe,
                                    where PtRuntimePaths looks: FPaths::RootDir()/PtRuntime),
                                    and README.txt (ue\packaging\README_PACKAGE.txt) and
                                    LICENSE.txt next to PoolToolUE.exe
  6. check the runtime              the bundled Python runs python -m ptserver, prints
                                    PTSERVER_PORT, answers hello, plays a shot of every game type
  7. fill the numba cache           the server's warm-up, once, into %LOCALAPPDATA%\pt\nc
                                    (the cache is keyed by the sources' location: it is valid
                                    for this folder; an installer runs
                                    PtRuntime\warm_numba_cache.cmd at the install place,
                                    otherwise the first game start fills it, CONTRACT.md 2)
  8. smoke test                     PoolToolUE.exe rendered offscreen (wave E; -SmokeHeadless:
                                    -nullrhi as before) from the main menu with the bundled
                                    server, two autoplayed nine-ball shots (-PtAutoplay=2
                                    -PtAutoplayQuit): starts and quits cleanly (exit 0), plays
                                    its shots, a picture of the main menu that is not empty,
                                    and a log without LogPoolTool warnings or errors (but the
                                    allow-list below), fatal lines or DXGI errors; holds the
                                    tools' gpu lock while it renders. A wider check from a
                                    copy outside the repository: ue\packaging\check_packaged.py

The Python for step 2 is, in this order: -Python, $env:POOLTOOL_UE_PYTHON,
<repo>\.venv\Scripts\python.exe. It needs pooltool's dependencies and websockets installed.
Logs go to ue\PoolToolUE\Saved\Logs\tools\package-*.log. Exit code 0 when every step ran and
passed, 1 on a failed step, 3 when no lock slot came in time.

.EXAMPLE
ue\tools\package.ps1                       # everything
ue\tools\package.ps1 -SkipAssets -SkipRuntime   # only build, cook, stage, copy, checks
ue\tools\package.ps1 -SmokeOnly            # only steps 6 to 8 on what is already packaged
#>
param(
    [string]$Python = '',
    [string]$Out = '',
    [ValidateSet('Development', 'Shipping')][string]$Configuration = 'Development',
    [switch]$SkipAssets,
    [switch]$SkipRuntime,
    [switch]$SkipBuild,
    [switch]$SkipCook,
    [switch]$NoCheck,
    [switch]$NoWarm,
    [switch]$NoSmoke,
    [switch]$SmokeOnly,
    [ValidateSet('EIGHTBALL', 'NINEBALL', 'THREECUSHION', 'SNOOKER', 'SUMTOTHREE')][string]$SmokeGameType = 'NINEBALL',
    [int]$SmokeShots = 2,
    [switch]$SmokeHeadless,
    [switch]$Clean,
    [int]$LockTimeoutSeconds = 7200,
    [int]$TimeoutMinutes = 90
)

. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'lock_lib.ps1')

if (-not $Out) { $Out = Join-Path $PtProjectDir 'Packaged' }
$Out = [IO.Path]::GetFullPath($Out)
$stage = Join-Path $Out 'Windows'
$runtimeOut = Join-Path $PtRepoRoot 'ue\packaging\runtime'
$stamp = Get-PtStamp
New-PtDirectory $PtLogDir | Out-Null
$timings = [ordered]@{}

function Step([string]$Name, [scriptblock]$Body) {
    Write-Host "package: $Name"
    $watch = [Diagnostics.Stopwatch]::StartNew()
    & $Body
    $watch.Stop()
    $script:timings[$Name] = [math]::Round($watch.Elapsed.TotalSeconds, 1)
    Write-Host ("package: {0} done in {1:N0} s" -f $Name, $watch.Elapsed.TotalSeconds)
}

function Find-PtPython {
    foreach ($candidate in @($Python, $env:POOLTOOL_UE_PYTHON, (Join-Path $PtRepoRoot '.venv\Scripts\python.exe'))) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) { return (Resolve-Path -LiteralPath $candidate).Path }
    }
    throw 'package: no Python for the runtime bundle: pass -Python <python.exe> or set POOLTOOL_UE_PYTHON (an environment with pooltool''s dependencies and websockets)'
}

function Invoke-PtLogged([string]$File, [string[]]$Arguments, [string]$LogFile, [string]$WorkDir = '') {
    # Run a program, output to LogFile; returns the exit code. The log's tail is printed on failure.
    $argLine = ($Arguments | ForEach-Object { Format-PtArgument $_ }) -join ' '
    $params = @{ FilePath = $File; ArgumentList = $argLine; NoNewWindow = $true; PassThru = $true
        RedirectStandardOutput = $LogFile; RedirectStandardError = ($LogFile + '.stderr') }
    if ($WorkDir) { $params.WorkingDirectory = $WorkDir }
    $process = Start-Process @params
    $handle = $process.Handle
    $process.WaitForExit()
    $stderr = Get-Content -Raw -LiteralPath ($LogFile + '.stderr') -ErrorAction SilentlyContinue
    if ($stderr) { Add-Content -LiteralPath $LogFile -Value $stderr }
    return $process.ExitCode
}

$ok = $true
try {
    if (-not $SmokeOnly) {
        if (-not $SkipAssets) {
            Step 'assets' {
                & (Join-Path $PSScriptRoot 'rebuild_assets.ps1')
                if ($LASTEXITCODE -ne 0) { throw 'rebuild_assets.ps1 failed' }
            }
        }

        if (-not $SkipRuntime -or -not (Test-Path (Join-Path $runtimeOut 'python\python.exe'))) {
            Step 'runtime bundle' {
                $py = Find-PtPython
                $env:PYTHONNOUSERSITE = '1'
                & $py (Join-Path $PtRepoRoot 'ue\packaging\make_runtime.py') --out $runtimeOut
                if ($LASTEXITCODE -ne 0) { throw 'make_runtime.py failed' }
            }
        }

        if (-not $SkipBuild) {
            Step 'build editor and game targets' {
                & (Join-Path $PSScriptRoot 'build.ps1') -Target Editor -Configuration Development
                if ($LASTEXITCODE -ne 0) { throw 'editor target build failed' }
                & (Join-Path $PSScriptRoot 'build.ps1') -Target Game -Configuration $Configuration
                if ($LASTEXITCODE -ne 0) { throw 'game target build failed' }
            }
        }

        if (-not $SkipCook) {
            Step 'BuildCookRun' {
                if ($Clean -and (Test-Path $Out)) { Remove-Item -LiteralPath $Out -Recurse -Force }
                New-PtDirectory $Out | Out-Null
                $uat = Join-Path $PtEngineRoot 'Engine\Binaries\DotNET\AutomationTool\AutomationTool.dll'
                $env:UE_DOTNET_VERSION = '10.0'
                $env:DOTNET_ROOT = $PtDotnetDir
                $env:DOTNET_MULTILEVEL_LOOKUP = '0'
                $env:DOTNET_ROLL_FORWARD = 'LatestMajor'
                $env:uebp_LogFolder = (Join-Path $PtLogDir "uat-$stamp")
                $uatArgs = @($uat, 'BuildCookRun', "-project=$PtProject", '-noP4', '-utf8output', '-unattended', '-NoCompile', '-NoCompileUAT',
                    '-platform=Win64', "-clientconfig=$Configuration", '-skipbuild', '-cook', '-stage', '-pak', '-iostore', '-compressed',
                    '-prereqs=false', '-archive', "-archivedirectory=$Out")
                $slot = Enter-PtLock -Pool 'ue-build' -Note "package cook $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds
                try {
                    $code = Invoke-PtLogged (Join-Path $PtDotnetDir 'dotnet.exe') $uatArgs (Join-Path $PtLogDir "package-uat-$stamp.log") (Join-Path $PtEngineRoot 'Engine\Source')
                } finally { Exit-PtLock -SlotDir $slot }
                if ($code -ne 0) {
                    Get-Content (Join-Path $PtLogDir "package-uat-$stamp.log") -Tail 40 | ForEach-Object { Write-Host "  $_" }
                    throw "BuildCookRun failed with exit code $code (log $PtLogDir\package-uat-$stamp.log)"
                }
            }
        }

        Step 'copy runtime' {
            if (-not (Test-Path $stage)) { throw "nothing staged at $stage (run without -SkipCook)" }
            $target = Join-Path $stage 'PtRuntime'
            if (Test-Path $target) { Remove-Item -LiteralPath $target -Recurse -Force }
            & robocopy.exe $runtimeOut $target /E /NFL /NDL /NJH /NJS /NP /MT:8 | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
            $global:LASTEXITCODE = 0
            # What a person who unpacks the package reads first, and the licence it is under.
            Copy-Item -LiteralPath (Join-Path $PtRepoRoot 'ue\packaging\README_PACKAGE.txt') -Destination (Join-Path $stage 'README.txt') -Force
            Copy-Item -LiteralPath (Join-Path $PtRepoRoot 'LICENSE.txt') -Destination (Join-Path $stage 'LICENSE.txt') -Force
        }
    }

    $runtime = Join-Path $stage 'PtRuntime'
    $bundlePython = Join-Path $runtime 'python\python.exe'
    $tool = Join-Path $runtime 'tools\pt_runtime_tool.py'

    if (-not $NoCheck) {
        Step 'check runtime' {
            $env:PYTHONNOUSERSITE = '1'
            $log = Join-Path $PtLogDir "package-check-$stamp.log"
            $code = Invoke-PtLogged $bundlePython @($tool, 'check') $log $runtime
            Get-Content $log | ForEach-Object { Write-Host "  $_" }
            if ($code -ne 0) { throw "the bundled runtime failed its check (exit $code)" }
        }
    }

    if (-not $NoWarm) {
        Step 'fill numba cache' {
            $env:PYTHONNOUSERSITE = '1'
            $log = Join-Path $PtLogDir "package-warm-$stamp.log"
            $code = Invoke-PtLogged $bundlePython @($tool, 'warm') $log $runtime
            Get-Content $log | ForEach-Object { Write-Host "  $_" }
            if ($code -ne 0) { throw "the numba warm-up failed (exit $code)" }
        }
    }

    if (-not $NoSmoke) {
        # LogPoolTool warnings a clean packaged run may log; anything else fails the smoke test (E3.4).
        $allowedWarnings = @(
            '\[Cue\] strike without a stroke posed'
        )
        Step 'smoke test' {
            $exe = Join-Path $stage 'PoolToolUE.exe'
            if (-not (Test-Path $exe)) { throw "no $exe" }
            $log = Join-Path $PtLogDir "package-smoke-$stamp.log"
            $gameLog = Join-Path $PtLogDir "package-smoke-game-$stamp.log"
            # Wave D: the real bundled server instead of -PtMock (whose fixtures are not
            # packaged), and two autoplayed shots: proves that the packaged game finds
            # PtRuntime (PtRuntimePaths), starts ptserver from it and plays.
            # Wave E: rendered offscreen and from the main menu (the packaged welcome, table
            # list, setup page and start), so cooked shaders, materials and fonts are used;
            # -SmokeHeadless keeps wave D's -nullrhi run of the -PtDemo=Game game.
            $menuPng = Join-Path $PtLogDir "package-smoke-$stamp.png"
            Remove-Item -LiteralPath $menuPng -ErrorAction SilentlyContinue
            if ($SmokeHeadless) {
                $smokeArgs = @('-nullrhi', '-PtDemo=Game')
            } else {
                $smokeArgs = @('-RenderOffscreen', '-windowed', '-ForceRes', '-ResX=1280', '-ResY=720', "-PtShot=$menuPng",
                    '-PtShotFrames=10', '-PtShotSeconds=1', '-PtShotNoQuit')
            }
            $smokeArgs += @('-nosound', '-unattended', '-nosplash', "-PtGameType=$SmokeGameType",
                "-PtAutoplay=$SmokeShots", '-PtAutoplayDelay=0.5', '-PtAutoplayQuit', "-abslog=$gameLog")
            $gpuSlots = @()
            if (-not $SmokeHeadless) {
                $gpuSlots += Enter-PtLock -Pool 'ue-build' -Note "package smoke $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds
                $gpuSlots += Enter-PtLock -Pool 'gpu' -Note "package smoke $PtRepoRoot" -TimeoutSeconds $LockTimeoutSeconds
            }
            try {
                $watch = [Diagnostics.Stopwatch]::StartNew()
                # Unreal reads -Key="a b" itself, so the wait text is written by hand (screenshot.ps1 does the same).
                $argLine = ($smokeArgs | ForEach-Object { Format-PtArgument $_ }) -join ' '
                if (-not $SmokeHeadless) { $argLine += ' -PtShotWaitLog="[Game] autoplay: main menu"' }
                $process = Start-Process -FilePath $exe -ArgumentList $argLine -PassThru -WindowStyle Hidden
                $handle = $process.Handle
                if (-not $process.WaitForExit(300000)) {
                    & taskkill.exe /PID $process.Id /T /F | Out-Null
                    throw 'the packaged game did not quit within 300 s'
                }
                $watch.Stop()
            } finally {
                foreach ($s in $gpuSlots) { Exit-PtLock -SlotDir $s }
            }
            Write-Host ("  PoolToolUE.exe {0}, {1} autoplay of {2} shots: exit code {3} after {4:N1} s" -f `
                $(if ($SmokeHeadless) { '-nullrhi' } else { 'offscreen' }), $SmokeGameType, $SmokeShots, $process.ExitCode, $watch.Elapsed.TotalSeconds)
            if (Test-Path $gameLog) {
                $errors = @(Select-String -Path $gameLog -Pattern 'Error:|Fatal error|Assertion failed|Unhandled Exception' | Select-Object -First 10)
                $errors | ForEach-Object { Write-Host ('  log: ' + $_.Line.Trim()) }
                Select-String -Path $gameLog -Pattern '\[Link\] (started|ptserver|welcome)|\[Game\] autoplay (shot|done)' | Select-Object -First 12 |
                    ForEach-Object { Write-Host ('  log: ' + $_.Line.Trim()) }
                if (-not (Select-String -Path $gameLog -Pattern ('\[Game\] autoplay done: {0}, {1} shot\(s\) played' -f $SmokeGameType, $SmokeShots) -Quiet)) {
                    throw "the packaged game did not play its $SmokeShots shot(s)"
                }
                $problems = @(Select-String -Path $gameLog -Pattern 'LogPoolTool: (Warning|Error)|Fatal error|DXGI_ERROR|LogStreaming: Error' |
                    Where-Object { $line = $_.Line; -not ($allowedWarnings | Where-Object { $line -match $_ }) })
                $problems | Select-Object -First 10 | ForEach-Object { Write-Host ('  problem: ' + $_.Line.Trim()) }
                if ($problems.Count -gt 0) { throw "the game logged $($problems.Count) warning(s) or error(s)" }
            } else { Write-Host '  (the game wrote no log)'; throw 'no log from the packaged game' }
            if (-not $SmokeHeadless) {
                if (-not (Test-Path -LiteralPath $menuPng)) { throw 'no picture of the main menu' }
                Add-Type -AssemblyName System.Drawing
                $bitmap = [System.Drawing.Bitmap]::FromFile($menuPng)
                try {
                    # The share of pixels that differ from the top-left one: an empty or black
                    # menu (fonts or materials not cooked) is nearly one colour.
                    $corner = $bitmap.GetPixel(0, 0)
                    $differ = 0; $total = 0
                    for ($y = 0; $y -lt $bitmap.Height; $y += 8) {
                        for ($x = 0; $x -lt $bitmap.Width; $x += 8) {
                            $c = $bitmap.GetPixel($x, $y); $total++
                            if ([Math]::Abs($c.R - $corner.R) + [Math]::Abs($c.G - $corner.G) + [Math]::Abs($c.B - $corner.B) -gt 30) { $differ++ }
                        }
                    }
                } finally { $bitmap.Dispose() }
                $share = 100.0 * $differ / [Math]::Max(1, $total)
                Write-Host ("  main menu picture {0}: {1:N1} % of the pixels away from the background" -f $menuPng, $share)
                if ($share -lt 1.0) { throw 'the main menu picture is nearly empty' }
            }
            if ($process.ExitCode -ne 0) { throw "exit code $($process.ExitCode)" }
        }
    }
} catch {
    Write-Host ("package: FAILED: " + $_.Exception.Message)
    $ok = $false
}

foreach ($key in $timings.Keys) { Write-Host ("package: {0,-28} {1,8:N1} s" -f $key, $timings[$key]) }
if ($ok -and (Test-Path $stage)) {
    $bytes = (Get-ChildItem -LiteralPath $stage -Recurse -File | Measure-Object -Property Length -Sum).Sum
    Write-Host ("package: {0} ({1:N0} MB)" -f $stage, ($bytes / 1MB))
}
if ($ok) { exit 0 } else { exit 1 }
