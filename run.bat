@echo off
if not exist "WorkPayTracker.exe" (
    echo WorkPayTracker.exe not found. Building first...
    call build.bat
) else (
    echo Launching WorkPayTracker.exe...
    start WorkPayTracker.exe
)
