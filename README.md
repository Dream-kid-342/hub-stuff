# WorkPay Tracker v2

Dark-themed native Windows desktop app.
Logs work sessions, runs a live focus timer, fires Windows notifications
every 5 minutes, and calculates earnings at **KSh 350/hr**.

UI is rendered via **WebView2** (Chromium-based, built into Windows 10/11).
Host is pure Win32 C++. No Qt. No Electron. No frameworks.

---

## Requirements

| Tool | Notes |
|------|-------|
| MinGW GCC 11+ | https://winlibs.com (Win64 UCRT latest) |
| NuGet CLI | Auto-downloaded by build.bat |
| WebView2 Runtime | Pre-installed on Win10 (updated) and Win11 |

---

## Quick start

1. `build.bat` — compiles + launches
2. If app says "WebView2 not found": run `install_webview2_runtime.bat`

---

## Features

- **Focus Timer** — Start / Pause / Stop. Live countdown display.
- **Windows Notifications** — Balloon notification exactly every 5 minutes while timer runs. Stops when paused/stopped.
- **Manual session log** — add hours / minutes / seconds, see per-session KSh
- **Lifetime total** — persisted to `%AppData%\Local\WorkPayTracker\lifetime.txt`
- **Dark UI** — matches the design mockup exactly

---

## Files

```
WorkPayTracker/
├── main.cpp                      Full source (Win32 host + inline HTML UI)
├── build.bat                     Build + launch
├── install_webview2_runtime.bat  Install WebView2 if missing
└── README.md
```
