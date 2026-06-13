@echo off
echo ============================================
echo   Installing WebView2 Runtime
echo ============================================
echo WebView2 ships with Windows 11 and most
echo updated Windows 10 machines. Run this only
echo if the app says WebView2 is missing.
echo.
echo Downloading bootstrapper...
powershell -Command "Invoke-WebRequest -Uri 'https://go.microsoft.com/fwlink/p/?LinkId=2124703' -OutFile 'MicrosoftEdgeWebview2Setup.exe'"
echo Installing (silent)...
MicrosoftEdgeWebview2Setup.exe /silent /install
echo Done.
pause
