// WorkPay Tracker v2 -- main.cpp
// WebView2 + Win32 host. UI = HTML/CSS/JS. Notifications = Win32 shell.
// Compile: build.bat
// Requires: WebView2 SDK (auto-downloaded by build.bat via nuget)

#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define IDI_APP_ICON 101

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <string>
#include <vector>

// WebView2
#include "WebView2.h"
#include <wrl.h>
#include <wrl/event.h>

using namespace Microsoft::WRL;

// ── Globals ──────────────────────────────────────────────────
HWND        g_hwnd       = NULL;
ICoreWebView2* g_wv      = nullptr;
ICoreWebView2Controller* g_ctrl = nullptr;

// Timer Globals
bool g_timerRunning = false;
int g_timerSeconds = 0;
int g_nextNotifSeconds = 300;
int g_notifCount = 0;

// ── Data path ────────────────────────────────────────────────
std::string getDataPath() {
    char path[MAX_PATH] = {};
    SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, path);
    std::string dir = std::string(path) + "\\WorkPayTracker";
    CreateDirectoryA(dir.c_str(), NULL);
    return dir + "\\lifetime.txt";
}
double loadLifetime() {
    std::ifstream f(getDataPath());
    double v = 0.0;
    if (f.is_open()) f >> v;
    return v;
}
void saveLifetime(double v) {
    std::ofstream f(getDataPath());
    if (f.is_open()) f << std::fixed << std::setprecision(2) << v;
}

// ── Windows Toast Notification via Shell ─────────────────────
// Uses NOTIFYICONDATA balloon (works on every Windows 10/11, zero COM needed)
NOTIFYICONDATAW g_nid = {};
bool            g_trayAdded = false;

void initTrayIcon() {
}

std::string getExeDir();

std::string escapeXml(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char c : input) {
        if (c == '&') out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&apos;";
        else out += c;
    }
    return out;
}

void showBalloon(const char* title, const char* msg) {
    std::string clean_title = title;
    std::string clean_msg = msg;
    std::string logo_path = getExeDir() + "\\logo.jpg";
    
    std::string clean_logo_path = logo_path;
    size_t l_pos = 0;
    while ((l_pos = clean_logo_path.find('\'', l_pos)) != std::string::npos) {
        clean_logo_path.replace(l_pos, 1, "''");
        l_pos += 2;
    }

    char appdata[MAX_PATH] = {};
    SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, appdata);
    std::string dir = std::string(appdata) + "\\WorkPayTracker";
    CreateDirectoryA(dir.c_str(), NULL);
    std::string xml_path = dir + "\\notify.xml";
    std::string ps_path = dir + "\\notify.ps1";

    std::string xml = "<toast><visual><binding template=\"ToastGeneric\">"
                      "<text>" + escapeXml(clean_title) + "</text>"
                      "<text>" + escapeXml(clean_msg) + "</text>";
    if (!logo_path.empty()) {
        xml += "<image placement=\"appLogoOverride\" src=\"" + escapeXml(logo_path) + "\" />";
    }
    xml += "</binding></visual>"
           "<audio src=\"ms-winsoundevent:Notification.Default\" />"
           "</toast>";

    std::ofstream xml_f(xml_path);
    if (xml_f.is_open()) {
        xml_f << xml;
        xml_f.close();
    }

    std::ofstream ps_f(ps_path);
    if (ps_f.is_open()) {
        ps_f << "$AppId = 'WorkPayTracker'\n"
             << "$DisplayName = 'WorkPay Tracker'\n"
             << "$IconPath = '" << clean_logo_path << "'\n\n"
             << "$RegPath1 = \"HKCU:\\SOFTWARE\\Classes\\AppUserModelId\\$AppId\"\n"
             << "if (!(Test-Path $RegPath1)) { New-Item -Path $RegPath1 -Force | Out-Null }\n"
             << "Set-ItemProperty -Path $RegPath1 -Name 'DisplayName' -Value $DisplayName -Force | Out-Null\n"
             << "Set-ItemProperty -Path $RegPath1 -Name 'IconUri' -Value $IconPath -Force | Out-Null\n\n"
             << "$RegPath2 = \"HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings\\$AppId\"\n"
             << "if (!(Test-Path $RegPath2)) { New-Item -Path $RegPath2 -Force | Out-Null }\n"
             << "Set-ItemProperty -Path $RegPath2 -Name 'Enabled' -Value 1 -Type DWord -Force | Out-Null\n\n"
             << "[Windows.UI.Notifications.ToastNotificationManager, Windows.UI.Notifications, ContentType = WindowsRuntime] | Out-Null\n"
             << "[Windows.Data.Xml.Dom.XmlDocument, Windows.Data.Xml.Dom.XmlDocument, ContentType = WindowsRuntime] | Out-Null\n"
             << "$ToastXml = New-Object Windows.Data.Xml.Dom.XmlDocument\n"
             << "$ToastXml.LoadXml((Get-Content -Raw -Encoding utf8 -LiteralPath '" << xml_path << "'))\n"
             << "$Toast = New-Object Windows.UI.Notifications.ToastNotification $ToastXml\n"
             << "[Windows.UI.Notifications.ToastNotificationManager]::CreateToastNotifier($AppId).Show($Toast)\n";
        ps_f.close();

        std::string args = "-ExecutionPolicy Bypass -WindowStyle Hidden -File \"" + ps_path + "\"";
        ShellExecuteA(NULL, "open", "powershell.exe", args.c_str(), NULL, SW_HIDE);
    }
}

void removeTrayIcon() {
}

// ── Message handler from JS ───────────────────────────────────
// Messages are JSON strings: {"type":"...","payload":...}
// We parse manually (no nlohmann — pure stdlib)

std::string extractJson(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\":";
    size_t p = json.find(search);
    if (p == std::string::npos) return "";
    p += search.size();
    while (p < json.size() && json[p] == ' ') p++;
    if (p < json.size() && json[p] == '"') {
        p++;
        size_t e = json.find('"', p);
        if (e == std::string::npos) return "";
        return json.substr(p, e - p);
    }
    size_t e = p;
    while (e < json.size() && json[e] != ',' && json[e] != '}') e++;
    return json.substr(p, e - p);
}

void handleMessage(const std::wstring& wmsg) {
    if (wmsg.empty()) return;
    // Safe Convert wstring -> string
    int sz = WideCharToMultiByte(CP_UTF8, 0, wmsg.c_str(), (int)wmsg.size(), NULL, 0, NULL, NULL);
    std::string msg(sz, 0);
    WideCharToMultiByte(CP_UTF8, 0, wmsg.c_str(), (int)wmsg.size(), &msg[0], sz, NULL, NULL);

    std::string type = extractJson(msg, "type");

    if (type == "notify") {
        std::string title = extractJson(msg, "title");
        std::string body  = extractJson(msg, "body");
        showBalloon(title.c_str(), body.c_str());
    }
    else if (type == "saveLifetime") {
        std::string val = extractJson(msg, "value");
        double v = atof(val.c_str());
        saveLifetime(v);
    }
    else if (type == "getLifetime") {
        double v = loadLifetime();
        std::ostringstream js;
        js << "window.setLifetime(" << std::fixed << std::setprecision(2) << v << ");";
        std::string js_str = js.str();
        std::wstring wjs(js_str.begin(), js_str.end());
        if (g_wv) g_wv->ExecuteScript(wjs.c_str(), nullptr);
    }
    else if (type == "timerStart") {
        std::string fresh_str = extractJson(msg, "fresh");
        bool is_fresh = (fresh_str == "true");
        if (is_fresh) {
            g_timerSeconds = 0;
            g_nextNotifSeconds = 300;
            g_notifCount = 0;
        }
        g_timerRunning = true;
        SetTimer(g_hwnd, 1, 1000, NULL);
        
        std::string js_cmd = "window.onTimerStarted(" + std::string(is_fresh ? "true" : "false") + ");";
        std::wstring wjs(js_cmd.begin(), js_cmd.end());
        if (g_wv) g_wv->ExecuteScript(wjs.c_str(), nullptr);
    }
    else if (type == "timerPause") {
        g_timerRunning = false;
        KillTimer(g_hwnd, 1);
        
        std::string js_cmd = "window.onTimerPaused();";
        std::wstring wjs(js_cmd.begin(), js_cmd.end());
        if (g_wv) g_wv->ExecuteScript(wjs.c_str(), nullptr);
    }
    else if (type == "timerStop") {
        g_timerRunning = false;
        KillTimer(g_hwnd, 1);
        int finalSec = g_timerSeconds;
        g_timerSeconds = 0;
        g_nextNotifSeconds = 300;
        g_notifCount = 0;
        
        std::string js_cmd = "window.onTimerStopped(" + std::to_string(finalSec) + ");";
        std::wstring wjs(js_cmd.begin(), js_cmd.end());
        if (g_wv) g_wv->ExecuteScript(wjs.c_str(), nullptr);
    }
}

// ── Resize WebView ────────────────────────────────────────────
void resizeWebView() {
    if (!g_ctrl) return;
    RECT rc;
    GetClientRect(g_hwnd, &rc);
    g_ctrl->put_Bounds(rc);
}

// ── Window Procedure ─────────────────────────────────────────
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_SIZE:
        resizeWebView();
        break;
    case WM_TIMER:
        if (wp == 1) {
            if (g_timerRunning) {
                g_timerSeconds++;
                
                // Trigger notification in C++ background thread/event loop
                if (g_timerSeconds >= g_nextNotifSeconds) {
                    g_notifCount++;
                    int mins = g_notifCount * 5;
                    const char* msgs[] = {
                        "Great work! You have been focused for %d minutes.",
                        "Keep going! %d minutes completed.",
                        "%d minutes of productive work done. Stay focused.",
                        "Amazing focus! %d minutes in. Keep it up!"
                    };
                    char body[256];
                    snprintf(body, sizeof(body), msgs[g_notifCount % 4], mins);
                    showBalloon("WorkPay Tracker", body);
                    
                    g_nextNotifSeconds += 300;
                }
                
                // Update JS UI
                std::string js_cmd = "window.updateTimer(" + std::to_string(g_timerSeconds) + ");";
                std::wstring wjs(js_cmd.begin(), js_cmd.end());
                if (g_wv) g_wv->ExecuteScript(wjs.c_str(), nullptr);
            }
        }
        break;
    case WM_DESTROY:
        removeTrayIcon();
        PostQuitMessage(0);
        break;
    default:
        return DefWindowProcA(hwnd, msg, wp, lp);
    }
    return 0;
}

// ── HTML UI (inline) ─────────────────────────────────────────
// Full dark-themed app matching the design spec
const char* APP_HTML = R"HTML(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>WorkPay Tracker</title>
<style>
  *{margin:0;padding:0;box-sizing:border-box}
  :root{
    --bg:#1a1a1a;
    --card:#262626;
    --card2:#2f2f2f;
    --border:#3a3a3a;
    --green:#4ade80;
    --green-dim:#166534;
    --green-badge-bg:#14532d;
    --text:#f0f0f0;
    --muted:#9ca3af;
    --muted2:#6b7280;
    --danger:#f87171;
    --radius:12px;
    --radius-sm:8px;
  }
  body{
    background:var(--bg);
    color:var(--text);
    font-family:'Segoe UI',system-ui,sans-serif;
    font-size:14px;
    min-height:100vh;
    padding:0;
    user-select:none;
    overflow-x:hidden;
  }
  /* ── Header ── */
  .header{
    display:flex;align-items:center;justify-content:space-between;
    padding:18px 20px 16px;
    border-bottom:1px solid var(--border);
  }
  .header-left{display:flex;align-items:center;gap:12px}
  .logo-icon{
    width:38px;height:38px;border-radius:var(--radius-sm);
    background:var(--green-badge-bg);
    display:flex;align-items:center;justify-content:center;
    font-size:18px;color:var(--green);font-weight:700;
  }
  .logo-title{font-size:16px;font-weight:600;color:var(--text)}
  .logo-sub{font-size:12px;color:var(--muted);margin-top:1px}
  .header-right{display:flex;align-items:center;gap:10px}
  .rate-badge{
    background:var(--green-badge-bg);color:var(--green);
    border:1px solid var(--green-dim);
    padding:5px 12px;border-radius:20px;font-size:13px;font-weight:600;
  }
  .menu-btn{
    background:none;border:none;color:var(--muted);cursor:pointer;
    font-size:18px;padding:4px 8px;border-radius:6px;letter-spacing:2px;
  }
  .menu-btn:hover{background:var(--card2);color:var(--text)}
  /* ── Metrics ── */
  .metrics{
    display:grid;grid-template-columns:1fr 1fr 2fr;
    gap:12px;padding:16px 20px;
  }
  .metric{
    background:var(--card);border:1px solid var(--border);
    border-radius:var(--radius);padding:14px 16px;
  }
  .metric-label{
    font-size:11px;font-weight:600;color:var(--muted);
    letter-spacing:.06em;text-transform:uppercase;margin-bottom:8px;
  }
  .metric-value{
    font-size:22px;font-weight:600;color:var(--text);
    font-variant-numeric:tabular-nums;
  }
  .metric-value.green{color:var(--green)}
  /* ── Entry card ── */
  .entry-card{
    margin:0 20px 12px;
    background:var(--card);border:1px solid var(--border);
    border-radius:var(--radius);padding:16px;
  }
  .entry-title{font-size:13px;font-weight:500;color:var(--text);margin-bottom:14px}
  .entry-row{display:grid;grid-template-columns:1fr 1fr 1fr auto;gap:10px;align-items:end}
  .field label{
    display:block;font-size:11px;font-weight:600;color:var(--muted);
    letter-spacing:.06em;text-transform:uppercase;margin-bottom:6px;
  }
  .field input{
    width:100%;background:var(--bg);border:1px solid var(--border);
    border-radius:var(--radius-sm);color:var(--text);
    font-size:16px;font-weight:600;text-align:center;
    padding:9px 8px;outline:none;font-family:inherit;
    font-variant-numeric:tabular-nums;
    transition:border-color .15s;
  }
  .field input:focus{border-color:var(--green)}
  .field input::-webkit-inner-spin-button,
  .field input::-webkit-outer-spin-button{-webkit-appearance:none}
  .btn-add{
    height:40px;padding:0 18px;
    background:var(--green);color:#0a0a0a;
    border:none;border-radius:var(--radius-sm);
    font-size:14px;font-weight:700;cursor:pointer;
    white-space:nowrap;transition:opacity .15s;
    font-family:inherit;
  }
  .btn-add:hover{opacity:.85}
  .btn-add:active{opacity:.7;transform:scale(.98)}
  /* ── Sessions card ── */
  .sessions-card{
    margin:0 20px 12px;
    background:var(--card);border:1px solid var(--border);
    border-radius:var(--radius);padding:16px;
    min-height:120px;
  }
  .sessions-header{
    display:flex;align-items:center;justify-content:space-between;
    margin-bottom:12px;
  }
  .sessions-title{
    display:flex;align-items:center;gap:8px;
    font-size:13px;font-weight:500;color:var(--text);
  }
  .sessions-title svg{color:var(--muted)}
  .btn-clearall{
    background:none;border:1px solid var(--border);
    color:var(--muted);border-radius:var(--radius-sm);
    font-size:12px;padding:5px 12px;cursor:pointer;font-family:inherit;
    transition:all .15s;
  }
  .btn-clearall:hover{border-color:var(--danger);color:var(--danger);background:rgba(248,113,113,.07)}
  /* empty state */
  .empty{
    display:flex;flex-direction:column;align-items:center;
    justify-content:center;padding:28px 0;gap:8px;
    color:var(--muted2);font-size:13px;
  }
  .empty svg{opacity:.5}
  /* session table */
  .sess-table{width:100%;border-collapse:collapse;font-size:13px}
  .sess-table th{
    font-size:11px;font-weight:600;color:var(--muted);
    text-transform:uppercase;letter-spacing:.05em;
    text-align:left;padding:4px 8px 8px;
    border-bottom:1px solid var(--border);
  }
  .sess-table th:nth-child(3){text-align:right}
  .sess-table td{
    padding:9px 8px;border-bottom:1px solid rgba(255,255,255,.04);
    color:var(--text);font-variant-numeric:tabular-nums;
    vertical-align:middle;
  }
  .sess-table td:first-child{color:var(--muted);font-size:12px;width:32px}
  .sess-table td:nth-child(3){text-align:right;color:var(--green);font-weight:600}
  .sess-table tr:last-child td{border-bottom:none}
  .btn-del{
    background:none;border:none;cursor:pointer;
    color:var(--muted2);padding:2px 6px;border-radius:4px;
    font-size:16px;line-height:1;transition:color .15s;
  }
  .btn-del:hover{color:var(--danger)}
  /* ── Save button ── */
  .save-wrap{padding:0 20px 12px}
  .btn-save{
    width:100%;padding:13px;
    background:var(--card2);border:1px solid var(--border);
    color:var(--text);border-radius:var(--radius);
    font-size:14px;font-weight:600;cursor:pointer;
    font-family:inherit;display:flex;align-items:center;
    justify-content:center;gap:8px;transition:all .15s;
  }
  .btn-save:hover{border-color:var(--green);color:var(--green)}
  .btn-save:active{opacity:.8}
  /* ── Lifetime card ── */
  .lifetime-card{
    margin:0 20px 20px;
    background:var(--card);border:1px solid var(--border);
    border-radius:var(--radius);padding:14px 18px;
    display:flex;align-items:center;justify-content:space-between;
  }
  .lifetime-label{font-size:11px;font-weight:600;color:var(--muted);
    letter-spacing:.06em;text-transform:uppercase;margin-bottom:4px}
  .lifetime-value{font-size:20px;font-weight:700;color:var(--text);
    font-variant-numeric:tabular-nums}
  /* ── Timer section ── */
  .timer-card{
    margin:0 20px 12px;
    background:var(--card);border:1px solid var(--border);
    border-radius:var(--radius);padding:16px 18px;
  }
  .timer-header{display:flex;align-items:center;justify-content:space-between;margin-bottom:12px}
  .timer-label{font-size:13px;font-weight:500;color:var(--text)}
  .timer-status{
    font-size:11px;font-weight:600;padding:3px 10px;
    border-radius:20px;letter-spacing:.04em;text-transform:uppercase;
  }
  .timer-status.stopped{background:rgba(107,114,128,.15);color:var(--muted)}
  .timer-status.running{background:rgba(74,222,128,.12);color:var(--green)}
  .timer-status.paused{background:rgba(250,204,21,.1);color:#fde047}
  .timer-display{
    font-size:36px;font-weight:700;color:var(--text);
    font-variant-numeric:tabular-nums;letter-spacing:.02em;
    margin-bottom:14px;text-align:center;
  }
  .timer-display.running{color:var(--green)}
  .timer-btns{display:grid;grid-template-columns:1fr 1fr 1fr;gap:8px}
  .tbtn{
    padding:9px;border-radius:var(--radius-sm);
    font-size:13px;font-weight:600;cursor:pointer;
    border:1px solid var(--border);background:var(--bg);
    color:var(--text);font-family:inherit;transition:all .15s;
  }
  .tbtn:hover{background:var(--card2)}
  .tbtn.start{border-color:var(--green);color:var(--green)}
  .tbtn.start:hover{background:rgba(74,222,128,.1)}
  .tbtn.stop{border-color:var(--danger);color:var(--danger)}
  .tbtn.stop:hover{background:rgba(248,113,113,.08)}
  .tbtn:disabled{opacity:.35;cursor:not-allowed}
  .next-notif{font-size:11px;color:var(--muted2);text-align:center;margin-top:8px;min-height:16px}
  /* toast */
  .toast{
    position:fixed;bottom:20px;left:50%;transform:translateX(-50%) translateY(10px);
    background:#22c55e;color:#052e16;
    padding:9px 20px;border-radius:20px;
    font-size:13px;font-weight:600;
    opacity:0;transition:all .3s;pointer-events:none;
    white-space:nowrap;z-index:999;
  }
  .toast.show{opacity:1;transform:translateX(-50%) translateY(0)}
</style>
</head>
)HTML"
R"HTML(
<body>

<!-- Header -->
<div class="header">
  <div class="header-left">
    <div class="logo-icon">$</div>
    <div>
      <div class="logo-title">WorkPay Tracker</div>
      <div class="logo-sub">Log sessions, track earnings</div>
    </div>
  </div>
  <div class="header-right">
    <span class="rate-badge">KSh 350 / hr</span>
    <button class="menu-btn" title="Menu">···</button>
  </div>
</div>

<!-- Metrics -->
<div class="metrics">
  <div class="metric">
    <div class="metric-label">Total Time</div>
    <div class="metric-value" id="m-time">0h 0m 0s</div>
  </div>
  <div class="metric">
    <div class="metric-label">Sessions</div>
    <div class="metric-value" id="m-count">0</div>
  </div>
  <div class="metric">
    <div class="metric-label">Earned (Session)</div>
    <div class="metric-value green" id="m-earn">KSh 0</div>
  </div>
</div>

<!-- Timer -->
<div class="timer-card">
  <div class="timer-header">
    <span class="timer-label">⏱ Focus Timer</span>
    <span class="timer-status stopped" id="t-status">Stopped</span>
  </div>
  <div class="timer-display" id="t-display">00:00:00</div>
  <div class="timer-btns">
    <button class="tbtn start" id="btn-start" onclick="timerStart()">▶ Start</button>
    <button class="tbtn" id="btn-pause" onclick="timerPause()" disabled>⏸ Pause</button>
    <button class="tbtn stop" id="btn-stop" onclick="timerStop()" disabled>■ Stop</button>
  </div>
  <div class="next-notif" id="next-notif"></div>
</div>

<!-- Entry -->
<div class="entry-card">
  <div class="entry-title">Add a work session</div>
  <div class="entry-row">
    <div class="field"><label>Hours</label><input type="number" id="inp-h" min="0" value="0"></div>
    <div class="field"><label>Minutes</label><input type="number" id="inp-m" min="0" max="59" value="0"></div>
    <div class="field"><label>Seconds</label><input type="number" id="inp-s" min="0" max="59" value="0"></div>
    <button class="btn-add" onclick="addSession()">+ Add</button>
  </div>
</div>

<!-- Sessions -->
<div class="sessions-card">
  <div class="sessions-header">
    <div class="sessions-title">
      <svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="8" y1="6" x2="21" y2="6"/><line x1="8" y1="12" x2="21" y2="12"/><line x1="8" y1="18" x2="21" y2="18"/><line x1="3" y1="6" x2="3.01" y2="6"/><line x1="3" y1="12" x2="3.01" y2="12"/><line x1="3" y1="18" x2="3.01" y2="18"/></svg>
      Sessions this week
    </div>
    <button class="btn-clearall" onclick="clearAll()">Clear all</button>
  </div>
  <div id="sess-body">
    <div class="empty" id="empty-msg">
      <svg width="28" height="28" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5"><rect x="2" y="4" width="20" height="16" rx="2"/><path d="M8 4v16"/></svg>
      No sessions yet — add one above
    </div>
    <table class="sess-table" id="sess-table" style="display:none">
      <thead><tr><th>#</th><th>Duration</th><th>Earned</th><th></th></tr></thead>
      <tbody id="sess-tbody"></tbody>
    </table>
  </div>
</div>

<!-- Save -->
<div class="save-wrap">
  <button class="btn-save" onclick="saveWeek()">
    <svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M19 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11l5 5v11a2 2 0 0 1-2 2z"/><polyline points="17,21 17,13 7,13 7,21"/><polyline points="7,3 7,8 15,8"/></svg>
    Save week to lifetime total
  </button>
</div>

<!-- Lifetime -->
<div class="lifetime-card">
  <div>
    <div class="lifetime-label">Lifetime Earnings</div>
    <div class="lifetime-value" id="lifetime-val">KSh 0.00</div>
  </div>
  <div style="display:flex;align-items:center;gap:12px">
    <button class="btn-clearall" style="padding:4px 8px;border-color:var(--border);font-size:11px" onclick="resetLifetime()">Reset</button>
    <svg width="26" height="26" viewBox="0 0 24 24" fill="none" stroke="#4ade80" stroke-width="1.5" opacity=".6"><polyline points="23 6 13.5 15.5 8.5 10.5 1 18"/><polyline points="17 6 23 6 23 12"/></svg>
  </div>
</div>

<div class="toast" id="toast"></div>

<script>
// ── Constants ─────────────────────────────────────────────
const RATE = 350;

// ── State ─────────────────────────────────────────────────
let sessions      = [];
let lifetimeTotal = 0;

// Timer state
let timerRunning  = false;
let timerPaused   = false;

// ── Startup: load lifetime from C++ host ─────────────────
window.setLifetime = function(v) {
    lifetimeTotal = v;
    document.getElementById('lifetime-val').textContent = fmtMoney(v);
};
// Ask C++ for stored lifetime
window.chrome.webview.postMessage(JSON.stringify({type:'getLifetime'}));

// ── Formatting ────────────────────────────────────────────
function fmtTime(h,m,s){ return h+'h '+m+'m '+s+'s'; }
function fmtHMS(ms){
    let tot=Math.floor(ms/1000);
    let h=Math.floor(tot/3600);
    let m=Math.floor((tot%3600)/60);
    let s=tot%60;
    return String(h).padStart(2,'0')+':'+String(m).padStart(2,'0')+':'+String(s).padStart(2,'0');
}
function fmtMoney(v){ return 'KSh '+v.toFixed(2); }

// ── Timer callbacks from C++ host ────────────────────────
window.onTimerStarted = function(isFresh) {
    timerRunning = true;
    timerPaused  = false;
    setTimerStatus('running');
    document.getElementById('btn-start').disabled = true;
    document.getElementById('btn-pause').disabled = false;
    document.getElementById('btn-stop').disabled  = false;
    document.getElementById('t-display').classList.add('running');
};

window.onTimerPaused = function() {
    timerPaused = true;
    setTimerStatus('paused');
    document.getElementById('btn-start').disabled = false;
    document.getElementById('btn-pause').disabled = true;
    document.getElementById('t-display').classList.remove('running');
    document.getElementById('next-notif').textContent = 'Timer paused — notifications stopped';
};

window.onTimerStopped = function(seconds) {
    timerRunning = false;
    timerPaused  = false;
    setTimerStatus('stopped');
    document.getElementById('btn-start').disabled  = false;
    document.getElementById('btn-pause').disabled  = true;
    document.getElementById('btn-stop').disabled   = true;
    document.getElementById('t-display').textContent = '00:00:00';
    document.getElementById('t-display').classList.remove('running');
    document.getElementById('next-notif').textContent = '';
    if (seconds >= 1) {
        let h   = Math.floor(seconds/3600);
        let m   = Math.floor((seconds%3600)/60);
        let s   = seconds%60;
        addSessionRaw(h,m,s);
        showToast('Session added from timer');
    }
};

window.updateTimer = function(seconds) {
    let ms = seconds * 1000;
    document.getElementById('t-display').textContent = fmtHMS(ms);
    let nextNotifAt = Math.ceil(seconds / 300) * 300;
    let secToNext = nextNotifAt - seconds;
    if (secToNext === 0) secToNext = 300;
    updateNextNotif(secToNext);
};

// ── Timer control functions called by buttons ────────────
function timerStart(){
    if (timerRunning && !timerPaused) return;
    let isFresh = !timerRunning;
    window.chrome.webview.postMessage(JSON.stringify({
        type: 'timerStart',
        fresh: isFresh ? 'true' : 'false'
    }));
}

function timerPause(){
    if (!timerRunning || timerPaused) return;
    window.chrome.webview.postMessage(JSON.stringify({type: 'timerPause'}));
}

function timerStop(){
    if (!timerRunning) return;
    window.chrome.webview.postMessage(JSON.stringify({type: 'timerStop'}));
}

function updateNextNotif(sec){
    let m=Math.floor(sec/60), s=sec%60;
    document.getElementById('next-notif').textContent =
        'Next notification in '+m+'m '+s+'s';
}

function setTimerStatus(state){
    let el = document.getElementById('t-status');
    el.className = 'timer-status '+state;
    el.textContent = state.charAt(0).toUpperCase()+state.slice(1);
}

// ── Sessions ──────────────────────────────────────────────
function addSession(){
    let h=Math.max(0,parseInt(document.getElementById('inp-h').value)||0);
    let m=Math.max(0,Math.min(59,parseInt(document.getElementById('inp-m').value)||0));
    let s=Math.max(0,Math.min(59,parseInt(document.getElementById('inp-s').value)||0));
    if(h===0&&m===0&&s===0){ showToast('Enter a time above zero'); return; }
    addSessionRaw(h,m,s);
    document.getElementById('inp-h').value=0;
    document.getElementById('inp-m').value=0;
    document.getElementById('inp-s').value=0;
    showToast('Session added');
}
function addSessionRaw(h,m,s){
    let sec=h*3600+m*60+s;
    let earn=(sec/3600)*RATE;
    sessions.push({h,m,s,sec,earn});
    renderSessions();
}
function removeSession(i){ sessions.splice(i,1); renderSessions(); }
function clearAll(){
    if(sessions.length===0){showToast('Nothing to clear');return;}
    sessions=[];
    renderSessions();
    showToast('Sessions cleared');
}
function renderSessions(){
    let tbody=document.getElementById('sess-tbody');
    let tbl  =document.getElementById('sess-table');
    let empty=document.getElementById('empty-msg');
    if(sessions.length===0){tbl.style.display='none';empty.style.display='flex';}
    else{tbl.style.display='table';empty.style.display='none';}
    tbody.innerHTML='';
    let totSec=0,totEarn=0;
    sessions.forEach((d,i)=>{
        totSec+=d.sec; totEarn+=d.earn;
        let tr=document.createElement('tr');
        tr.innerHTML='<td>'+(i+1)+'</td>'
            +'<td>'+fmtTime(d.h,d.m,d.s)+'</td>'
            +'<td>'+fmtMoney(d.earn)+'</td>'
            +'<td><button class="btn-del" onclick="removeSession('+i+')" title="Remove">×</button></td>';
        tbody.appendChild(tr);
    });
    // metrics
    let th=Math.floor(totSec/3600),tm=Math.floor((totSec%3600)/60),ts=totSec%60;
    document.getElementById('m-time').textContent=fmtTime(th,tm,ts);
    document.getElementById('m-count').textContent=sessions.length;
    document.getElementById('m-earn').textContent=fmtMoney(totEarn);
}
function saveWeek(){
    if(sessions.length===0){showToast('Add sessions first');return;}
    let weekTotal=sessions.reduce((a,d)=>a+d.earn,0);
    lifetimeTotal+=weekTotal;
    window.chrome.webview.postMessage(JSON.stringify({
        type:'saveLifetime',value:lifetimeTotal.toFixed(2)
    }));
    document.getElementById('lifetime-val').textContent=fmtMoney(lifetimeTotal);
    sessions=[];
    renderSessions();
    showToast('Week saved — Lifetime: '+fmtMoney(lifetimeTotal));
}
function resetLifetime(){
    if(confirm('Are you sure you want to reset your lifetime earnings total? This cannot be undone.')){
        lifetimeTotal = 0;
        window.chrome.webview.postMessage(JSON.stringify({
            type:'saveLifetime',value:'0.00'
        }));
        document.getElementById('lifetime-val').textContent = fmtMoney(0);
        showToast('Lifetime earnings reset');
    }
}
window.addEventListener('keydown', (e) => {
    if (e.key === 'Delete') {
        if (document.activeElement.tagName !== 'INPUT') {
            resetLifetime();
        }
    }
});
function showToast(msg){
    let t=document.getElementById('toast');
    t.textContent=msg; t.classList.add('show');
    setTimeout(()=>t.classList.remove('show'),2400);
}
</script>
</body>
</html>
)HTML";

std::string getExeDir() {
    char path[MAX_PATH] = {};
    GetModuleFileNameA(NULL, path, MAX_PATH);
    std::string s(path);
    size_t last_slash = s.find_last_of("\\/");
    if (last_slash != std::string::npos) {
        return s.substr(0, last_slash);
    }
    return "";
}

std::string getLogoBase64() {
    std::string path = getExeDir() + "\\logo.jpg";
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return "";
    
    std::vector<unsigned char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    
    // Safe standard Base64 encode without integer overflow/UB
    static const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    size_t i = 0;
    while (i < data.size()) {
        uint32_t octet_a = i < data.size() ? data[i++] : 0;
        uint32_t octet_b = i < data.size() ? data[i++] : 0;
        uint32_t octet_c = i < data.size() ? data[i++] : 0;

        uint32_t triple = (octet_a << 16) + (octet_b << 8) + octet_c;

        out.push_back(chars[(triple >> 18) & 0x3F]);
        out.push_back(chars[(triple >> 12) & 0x3F]);
        out.push_back(chars[(triple >> 6) & 0x3F]);
        out.push_back(chars[triple & 0x3F]);
    }

    size_t rem = data.size() % 3;
    if (rem == 1) {
        out[out.size() - 2] = '=';
        out[out.size() - 1] = '=';
    } else if (rem == 2) {
        out[out.size() - 1] = '=';
    }
    return out;
}

// ── WebView2 setup ────────────────────────────────────────────
void initWebView(HWND hwnd) {
    // User data folder
    char appdata[MAX_PATH] = {};
    SHGetFolderPathA(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, appdata);
    std::wstring userDataFolder = std::wstring(appdata, appdata + strlen(appdata))
        + L"\\WorkPayTracker\\WebView2Data";

    CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userDataFolder.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [hwnd](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(hr) || !env) {
                MessageBoxA(hwnd,
                    "WebView2 runtime not found.\n\n"
                    "Please install it from:\n"
                    "https://developer.microsoft.com/en-us/microsoft-edge/webview2/\n\n"
                    "Download: Evergreen Bootstrapper (x64)",
                    "WebView2 Required", MB_OK | MB_ICONERROR);
                PostQuitMessage(1);
                return hr;
            }
            env->CreateCoreWebView2Controller(hwnd,
                Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [hwnd](HRESULT hr, ICoreWebView2Controller* ctrl) -> HRESULT {
                    if (FAILED(hr) || !ctrl) return hr;
                    g_ctrl = ctrl;
                    ctrl->AddRef();
                    ctrl->get_CoreWebView2(&g_wv);

                    // Disable context menu / dev tools in release
                    ComPtr<ICoreWebView2Settings> settings;
                    if (g_wv) {
                        g_wv->get_Settings(&settings);
                        if (settings) {
                            settings->put_AreDefaultContextMenusEnabled(FALSE);
                            settings->put_AreDevToolsEnabled(FALSE);
                            settings->put_IsStatusBarEnabled(FALSE);
                        }
                    }

                    // Resize to fill window
                    resizeWebView();

                    // Message handler (JS -> C++)
                    if (g_wv) {
                        g_wv->add_WebMessageReceived(
                            Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                            [](ICoreWebView2* wv, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                                LPWSTR msg = nullptr;
                                args->TryGetWebMessageAsString(&msg);
                                if (msg) { handleMessage(msg); CoTaskMemFree(msg); }
                                return S_OK;
                            }).Get(), nullptr);
                    }

                    // Load HTML
                    std::string html_str(APP_HTML);
                    std::string logo_base64 = getLogoBase64();
                    if (!logo_base64.empty()) {
                        std::string search = "<div class=\"logo-icon\">$</div>";
                        std::string replace = "<img src=\"data:image/jpeg;base64," + logo_base64 + "\" style=\"width:38px;height:38px;border-radius:8px;object-fit:cover;\">";
                        size_t pos = html_str.find(search);
                        if (pos != std::string::npos) {
                            html_str.replace(pos, search.length(), replace);
                        }
                    }
                    std::wstring html(html_str.begin(), html_str.end());
                    if (g_wv) {
                        g_wv->NavigateToString(html.c_str());
                    }
                    return S_OK;
                }).Get());
            return S_OK;
        }).Get());
}

// ── WinMain ──────────────────────────────────────────────────
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXA wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.lpszClassName = "WorkPayV2";
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hIcon         = LoadIcon(hInst, MAKEINTRESOURCE(IDI_APP_ICON));
    wc.hIconSm       = (HICON)LoadImage(hInst, MAKEINTRESOURCE(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    RegisterClassExA(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int ww = 560, wh = 780;

    g_hwnd = CreateWindowExA(0, "WorkPayV2",
        "WorkPay Tracker",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        (sw-ww)/2, (sh-wh)/2, ww, wh,
        NULL, NULL, hInst, NULL);

    initTrayIcon();
    ShowWindow(g_hwnd, nShow);
    UpdateWindow(g_hwnd);
    initWebView(g_hwnd);

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    if (g_ctrl) g_ctrl->Release();
    CoUninitialize();
    return (int)msg.wParam;
}
