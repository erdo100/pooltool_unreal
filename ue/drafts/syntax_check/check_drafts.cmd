@echo off
rem Compile the Unreal drafts (ue\drafts\PoolToolUE) against the stand-in headers in
rem FakeUnreal\ and run their smoke tests. NOT a build against Unreal: it shows that the
rem drafts are consistent C++ and agree with ptserver's messages, nothing more.
rem
rem   ue\drafts\syntax_check\check_drafts.cmd
rem
rem The drafts are compiled as Unreal compiles a module (no exceptions, no RTTI, /W4
rem /WX); the test runner itself with exceptions. Uses the fixtures that
rem ue\PoolToolCore\build_tests.cmd writes; without them the fixture tests are skipped.
rem Output goes to ue\drafts\syntax_check\build\ (ignored by git).
rem PTCORE_VCVARS overrides the path of vcvars64.bat, as in build_tests.cmd.

setlocal EnableExtensions
set "HERE=%~dp0"
set "HERE=%HERE:~0,-1%"
for %%I in ("%HERE%\..") do set "DRAFTS=%%~fI"
for %%I in ("%HERE%\..\..\PoolToolCore") do set "CORE=%%~fI"
set "OUT=%HERE%\build"

if not defined PTCORE_VCVARS set "PTCORE_VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
call "%PTCORE_VCVARS%" -vcvars_ver=14.50 >nul 2>nul
where cl >nul 2>nul
if errorlevel 1 (
    echo check_drafts: no cl.exe after vcvars64.bat -vcvars_ver=14.50 1>&2
    exit /b 1
)

if not exist "%OUT%\drafts" mkdir "%OUT%\drafts"
if not exist "%OUT%\tests" mkdir "%OUT%\tests"
if not exist "%OUT%\dll" mkdir "%OUT%\dll"

set "INCLUDES=/I "%HERE%\FakeUnreal" /I "%DRAFTS%\PoolToolUE\Public" /I "%DRAFTS%\PoolToolUE\Private" /I "%CORE%\include" /I "%CORE%\src" /I "%CORE%\tests""
set "BASE=/nologo /std:c++20 /W4 /WX /permissive- /utf-8 /Zc:__cplusplus"
set "FLAGS=%BASE% /DPOOLTOOLUE_API="
set "NOEXCEPT=/EHs-c- /D_HAS_EXCEPTIONS=0 /GR-"

echo === drafts, as an Unreal module would compile them (stand-in headers)
cl %FLAGS% %INCLUDES% %NOEXCEPT% /c "%DRAFTS%\PoolToolUE\Private\*.cpp" /Fo"%OUT%\drafts\\" || exit /b 1

rem An editor build links each module as a DLL: POOLTOOLUE_API exports there and
rem imports in other modules. C4251 is off because Unreal's Windows compiler setup is
rem believed to turn it off too (to be confirmed in wave B); here it only flags the
rem stand-in containers, which are not exported.
echo === drafts exported from a module DLL, and their headers used from another module
cl %BASE% /wd4251 "/DPOOLTOOLUE_API=__declspec(dllexport)" %INCLUDES% %NOEXCEPT% /c "%DRAFTS%\PoolToolUE\Private\*.cpp" /Fo"%OUT%\dll\\" || exit /b 1
cl %BASE% /wd4251 "/DPOOLTOOLUE_API=__declspec(dllimport)" %INCLUDES% /EHsc /c "%HERE%\DraftSmokeTests.cpp" /Fo"%OUT%\dll\\" || exit /b 1

echo === smoke tests
cl %FLAGS% %INCLUDES% /EHsc /c "%HERE%\DraftSmokeTests.cpp" "%CORE%\tests\TestMain.cpp" /Fo"%OUT%\tests\\" || exit /b 1
link /nologo /out:"%OUT%\DraftSmokeTests.exe" "%OUT%\drafts\*.obj" "%OUT%\tests\*.obj" || exit /b 1

set "ARGS="
if exist "%CORE%\build\fixtures\messages.txt" (
    set "ARGS=--fixtures "%CORE%\build\fixtures""
) else (
    echo check_drafts: no fixtures yet; run ue\PoolToolCore\build_tests.cmd first to include the fixture tests
)
"%OUT%\DraftSmokeTests.exe" %ARGS%
exit /b %errorlevel%
