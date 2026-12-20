@echo off
chcp 65001 >nul
setlocal

rem Locate project root (works when double-clicked or called from elsewhere).
cd /d "%~dp0"

rem Require a usable JDK (Maven itself needs one).
where java >nul 2>nul
if errorlevel 1 (
    echo [ERROR] java not found. Install JDK 24+ and set JAVA_HOME / PATH.
    echo.
    pause
    exit /b 1
)

rem Prefer the bundled Maven Wrapper (pins 3.9.11); fall back to system mvn.
rem NOTE: keep this file ASCII-only -- cmd.exe misparses UTF-8 text in .bat.
set "MVN=%~dp0mvnw.cmd"
if not exist "%MVN%" set "MVN=mvn"

echo.
echo ==========================================================
echo   YuJavaLab - MyBatis demo (interactive console menu)
echo ----------------------------------------------------------
echo   Enter 1-9 to run a feature, 0 to quit
echo   First run downloads dependencies, may take a while
echo ==========================================================
echo.

rem %* forwards extra args, e.g.  run.bat -Dapp.db.reset=true
call "%MVN%" -B exec:java %*
set "RC=%ERRORLEVEL%"

echo.
if "%RC%"=="0" (
    echo [OK] exited normally
) else (
    echo [FAILED] exit code %RC%
    echo Try: mvnw.cmd clean compile   to see the real error
)

rem Keep the window open when double-clicked; skip when called with args.
if "%~1"=="" pause

endlocal & exit /b %RC%
