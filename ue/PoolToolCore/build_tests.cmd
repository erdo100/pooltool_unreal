@echo off
rem Build and run PoolToolCoreTests with MSVC 14.50 (Visual Studio 2026).
rem
rem   ue\PoolToolCore\build_tests.cmd [--no-fixtures]
rem
rem 1. compiles src\ once more like Unreal does (no exceptions, no RTTI; file by file and
rem    as one unity file, src\PoolToolCoreUnity.inl) to prove it can,
rem 2. builds build\PoolToolCoreTests.exe from src\ and tests\,
rem 3. writes the fixtures with the venv's Python (ptserver encodes the frames),
rem 4. runs the tests against them, and against ue\fixtures if A3's golden shots exist.
rem
rem Everything goes to ue\PoolToolCore\build\ (ignored by git).
rem Environment overrides:
rem   PTCORE_VCVARS  vcvars64.bat (default: Visual Studio 18 Community)
rem   PTCORE_PYTHON  python.exe with pooltool's dependencies (default: <repo>\.venv)
rem --no-fixtures skips steps 3 and the fixture tests (they are reported as skipped).

setlocal EnableExtensions
set "CORE=%~dp0"
set "CORE=%CORE:~0,-1%"
for %%I in ("%CORE%\..\..") do set "REPO=%%~fI"
set "OUT=%CORE%\build"

if not defined PTCORE_VCVARS set "PTCORE_VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not defined PTCORE_PYTHON set "PTCORE_PYTHON=%REPO%\.venv\Scripts\python.exe"

set "FIXTURES=1"
if /i "%~1"=="--no-fixtures" set "FIXTURES=0"

if not exist "%PTCORE_VCVARS%" (
    echo build_tests: vcvars64.bat not found at "%PTCORE_VCVARS%"; set PTCORE_VCVARS 1>&2
    exit /b 1
)
rem vcvars64 may complain on stderr that vswhere.exe is not on PATH; it still works,
rem so its output is hidden and cl.exe is checked instead.
call "%PTCORE_VCVARS%" -vcvars_ver=14.50 >nul 2>nul
where cl >nul 2>nul
if errorlevel 1 (
    echo build_tests: no cl.exe after vcvars64.bat -vcvars_ver=14.50; is MSVC 14.50 installed? 1>&2
    exit /b 1
)
for /f "delims=" %%V in ('cl 2^>^&1 ^| findstr /c:"Version"') do echo === %%V

if not exist "%OUT%\obj" mkdir "%OUT%\obj"
if not exist "%OUT%\noexcept" mkdir "%OUT%\noexcept"

set "FLAGS=/nologo /std:c++20 /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /I "%CORE%\include""

echo === PoolToolCore without exceptions and RTTI (as in an Unreal module), file by file and as one unity file
cl %FLAGS% /EHs-c- /D_HAS_EXCEPTIONS=0 /GR- /c "%CORE%\src\*.cpp" /Fo"%OUT%\noexcept\\" || exit /b 1
cl %FLAGS% /EHs-c- /D_HAS_EXCEPTIONS=0 /GR- /c /Tp"%CORE%\src\PoolToolCoreUnity.inl" /Fo"%OUT%\noexcept\PoolToolCoreUnity.obj" || exit /b 1

echo === PoolToolCoreTests.exe
cl %FLAGS% /EHsc /O2 "%CORE%\src\*.cpp" "%CORE%\tests\*.cpp" /Fo"%OUT%\obj\\" /Fe"%OUT%\PoolToolCoreTests.exe" || exit /b 1

set "ARGS="
if "%FIXTURES%"=="1" (
    if not exist "%PTCORE_PYTHON%" (
        echo build_tests: Python not found at "%PTCORE_PYTHON%"; set PTCORE_PYTHON or pass --no-fixtures 1>&2
        exit /b 1
    )
    echo === fixtures from ptserver
    pushd "%REPO%"
    set "PYTHONNOUSERSITE=1"
    set "PYTHONPATH=%REPO%"
    rem get_rack picks ball ids from a set: a fixed hash seed keeps the break the same
    set "PYTHONHASHSEED=0"
    "%PTCORE_PYTHON%" "%CORE%\tests\make_fixtures.py" "%OUT%\fixtures"
    if errorlevel 1 (
        popd
        exit /b 1
    )
    popd
    set "ARGS=--fixtures "%OUT%\fixtures""
)
if exist "%REPO%\ue\fixtures\" set "ARGS=%ARGS% --golden "%REPO%\ue\fixtures""

echo === run
"%OUT%\PoolToolCoreTests.exe" %ARGS%
exit /b %errorlevel%
