/*
 * Clash Mini Reloaded — a tiny tray launcher for the Clash (mihomo) core.
 *
 * It starts the core with your config file as-is, keeps subscriptions up to
 * date, gracefully reloads the core when the active config changes, can point
 * the Windows system proxy at it, and can fetch a web dashboard on demand.
 */
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <shellapi.h>
#include <bcrypt.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "resource.h"

#define WND_CLASS        L"ClashMiniReloadedWnd"
#define MUTEX_NAME       L"Local\\ClashMiniReloaded"
#define RUN_KEY          L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE        L"ClashMiniReloaded"
#define DEFAULT_WEBUI    L"https://github.com/MetaCubeX/metacubexd/archive/refs/heads/gh-pages.zip"
#define WEBUI_OPEN_TPL   L"http://{host}:{port}/ui/#/setup?hostname={host}&port={port}&secret={secret}"
#define MIHOMO_RELEASES  L"https://github.com/MetaCubeX/mihomo/releases"
#define CORE_RETRY_MS    (10ULL * 60 * 1000)
#define UPDATE_CHECK_MS  (10 * 60 * 1000)
#define FAIL_RETRY_MS    (30ULL * 60 * 1000)
#define MAX_PROFILES     200
#define MAX_SUBS         64
#define MAX_FAILS        32

enum {
    WM_APP_TRAY = WM_APP + 1,
    WM_APP_CORE_EXIT,
    WM_APP_APPLY_DONE,
    WM_APP_SUB_RESULT,
    WM_APP_UPDATE_DONE,
    WM_APP_DIR_CHANGED,
    WM_APP_ALREADY,
    WM_APP_WEBUI_DONE,
    WM_APP_QUIT,
    WM_APP_CORE_DL_DONE,
};

enum { TIMER_UPDATE = 1, TIMER_DEBOUNCE, TIMER_TRAY, TIMER_OPEN_UI };

enum {
    ID_STATUS = 100, ID_SYSPROXY, ID_DASHBOARD, ID_WEBUI_ENABLE, ID_WEBUI_UPDATE, ID_UPDATE_SUBS,
    ID_ADD_SUB, ID_EDIT_PROFILE, ID_OPEN_DIR, ID_OPEN_DATA, ID_START, ID_RESTART, ID_STOP, ID_LOG,
    ID_SETTINGS, ID_AUTOSTART, ID_EXIT, ID_UPDATE_CORE,
    ID_PROFILE_BASE = 1000,
};

/* ------------------------------------------------------------------------ strings */

enum {
    S_RUNNING, S_STOPPED, S_SYSPROXY, S_DASHBOARD, S_OPEN_DASHBOARD, S_WEBUI_ENABLE,
    S_WEBUI_UPDATE, S_WEBUI_DOWNLOADING, S_WEBUI_READY, S_WEBUI_FAILED, S_WEBUI_NO_INDEX,
    S_WEBUI_OLD_CORE, S_PROFILES, S_NO_PROFILES, S_UPDATE_SUBS, S_UPDATING, S_ADD_SUB,
    S_EDIT_PROFILE, S_OPEN_DIR, S_OPEN_DATA, S_START, S_RESTART, S_STOP, S_LOG, S_SETTINGS,
    S_AUTOSTART, S_EXIT, S_ERROR, S_ERR_NO_CORE, S_ERR_NO_PROFILE, S_ERR_PROFILE_MISSING,
    S_ERR_START, S_CORE_EXITED, S_APPLIED, S_APPLY_FAILED, S_NO_PORT, S_NO_UI, S_SUB_FAILED,
    S_SUB_DONE, S_SUB_DONE_FMT, S_SUB_BUSY, S_NO_SUBS, S_NOT_CLASH, S_ALREADY_RUNNING, S_NO_LOG,
    S_DLG_TITLE, S_DLG_NAME, S_DLG_URL, S_DLG_HINT, S_BTN_OK, S_BTN_CANCEL, S_ERR_INPUT,
    S_UPDATE_CORE, S_CORE_DOWNLOADING, S_CORE_READY, S_CORE_UPTODATE, S_CORE_DL_FAILED,
    S_CORE_DL_HINT, S_CORE_CUSTOM, S_CORE_NO_EXE, S_COUNT
};

static const wchar_t *const kStrZh[S_COUNT] = {
    [S_RUNNING] = L"内核运行中",
    [S_STOPPED] = L"内核已停止",
    [S_SYSPROXY] = L"系统代理",
    [S_DASHBOARD] = L"控制面板",
    [S_OPEN_DASHBOARD] = L"打开控制面板",
    [S_WEBUI_ENABLE] = L"启用内置面板",
    [S_WEBUI_UPDATE] = L"更新内置面板",
    [S_WEBUI_DOWNLOADING] = L"正在下载内置面板…",
    [S_WEBUI_READY] = L"内置控制面板已就绪",
    [S_WEBUI_FAILED] = L"内置面板下载失败",
    [S_WEBUI_NO_INDEX] = L"下载的压缩包里找不到 index.html。",
    [S_WEBUI_OLD_CORE] = L"当前内核不支持 -ext-ui / -ext-ctl 参数，请更新到较新的 mihomo。",
    [S_PROFILES] = L"配置",
    [S_NO_PROFILES] = L"(没有配置文件)",
    [S_UPDATE_SUBS] = L"立即更新订阅",
    [S_UPDATING] = L"正在更新订阅…",
    [S_ADD_SUB] = L"添加订阅…",
    [S_EDIT_PROFILE] = L"编辑当前配置",
    [S_OPEN_DIR] = L"打开配置目录",
    [S_OPEN_DATA] = L"打开数据目录",
    [S_START] = L"启动内核",
    [S_RESTART] = L"重启内核",
    [S_STOP] = L"停止内核",
    [S_LOG] = L"查看内核日志",
    [S_SETTINGS] = L"编辑设置",
    [S_AUTOSTART] = L"开机启动",
    [S_EXIT] = L"退出",
    [S_ERROR] = L"出错了",
    [S_ERR_NO_CORE] = L"找不到 Clash 内核。请把 mihomo.exe 放进数据目录的 core 文件夹 (菜单“打开数据目录”)，或在设置里指定 Core。",
    [S_ERR_NO_PROFILE] = L"没有可用的配置。请添加订阅，或把 YAML 配置放进 profiles 目录。",
    [S_ERR_PROFILE_MISSING] = L"配置文件不存在：%ls",
    [S_ERR_START] = L"内核启动失败",
    [S_CORE_EXITED] = L"内核已退出 (代码 %lu)",
    [S_APPLIED] = L"已加载配置",
    [S_APPLY_FAILED] = L"配置未能加载",
    [S_NO_PORT] = L"当前配置没有 mixed-port 或 port，无法设置系统代理。",
    [S_NO_UI] = L"没有可用的控制面板。可以在“控制面板”菜单里启用内置面板，或在配置里设置 external-controller 和 external-ui。",
    [S_SUB_FAILED] = L"订阅更新失败：%ls",
    [S_SUB_DONE] = L"订阅更新完成",
    [S_SUB_DONE_FMT] = L"成功 %d 个，失败 %d 个",
    [S_SUB_BUSY] = L"订阅正在更新，请稍候。",
    [S_NO_SUBS] = L"还没有订阅，可以通过“添加订阅”添加。",
    [S_NOT_CLASH] = L"下载的内容不是 Clash 配置 (找不到 proxies)。",
    [S_ALREADY_RUNNING] = L"已经在运行了，在托盘区找找它。",
    [S_NO_LOG] = L"还没有内核日志。",
    [S_DLG_TITLE] = L"添加订阅",
    [S_DLG_NAME] = L"名称：",
    [S_DLG_URL] = L"链接：",
    [S_DLG_HINT] = L"名称留空则使用域名。订阅会保存为 profiles 目录下的 YAML 文件，原样交给内核。",
    [S_BTN_OK] = L"确定",
    [S_BTN_CANCEL] = L"取消",
    [S_ERR_INPUT] = L"请输入以 http:// 或 https:// 开头的订阅链接。",
    [S_UPDATE_CORE] = L"更新内核",
    [S_CORE_DOWNLOADING] = L"正在从 GitHub 下载 mihomo 内核…",
    [S_CORE_READY] = L"内核已就绪：mihomo %ls",
    [S_CORE_UPTODATE] = L"内核已是最新版本：mihomo %ls",
    [S_CORE_DL_FAILED] = L"内核下载失败",
    [S_CORE_DL_HINT] = L"可以在设置里填写 GitHubProxy 加速，或手动把 mihomo.exe 放进数据目录的 core 文件夹。",
    [S_CORE_CUSTOM] = L"设置里指定了 Core，不会自动更新它。",
    [S_CORE_NO_EXE] = L"压缩包里找不到内核程序。",
};

static const wchar_t *const kStrEn[S_COUNT] = {
    [S_RUNNING] = L"Core running",
    [S_STOPPED] = L"Core stopped",
    [S_SYSPROXY] = L"System Proxy",
    [S_DASHBOARD] = L"Dashboard",
    [S_OPEN_DASHBOARD] = L"Open Dashboard",
    [S_WEBUI_ENABLE] = L"Enable Built-in Dashboard",
    [S_WEBUI_UPDATE] = L"Update Built-in Dashboard",
    [S_WEBUI_DOWNLOADING] = L"Downloading dashboard…",
    [S_WEBUI_READY] = L"Built-in dashboard is ready",
    [S_WEBUI_FAILED] = L"Dashboard download failed",
    [S_WEBUI_NO_INDEX] = L"No index.html found in the downloaded archive.",
    [S_WEBUI_OLD_CORE] = L"This core does not support -ext-ui / -ext-ctl. Please update mihomo.",
    [S_PROFILES] = L"Profiles",
    [S_NO_PROFILES] = L"(no profiles)",
    [S_UPDATE_SUBS] = L"Update Subscriptions Now",
    [S_UPDATING] = L"Updating subscriptions…",
    [S_ADD_SUB] = L"Add Subscription…",
    [S_EDIT_PROFILE] = L"Edit Current Profile",
    [S_OPEN_DIR] = L"Open Profiles Folder",
    [S_OPEN_DATA] = L"Open Data Folder",
    [S_START] = L"Start Core",
    [S_RESTART] = L"Restart Core",
    [S_STOP] = L"Stop Core",
    [S_LOG] = L"View Core Log",
    [S_SETTINGS] = L"Edit Settings",
    [S_AUTOSTART] = L"Start with Windows",
    [S_EXIT] = L"Exit",
    [S_ERROR] = L"Error",
    [S_ERR_NO_CORE] = L"Clash core not found. Put mihomo.exe into the core folder of the data folder (menu \"Open Data Folder\"), or set Core in the settings.",
    [S_ERR_NO_PROFILE] = L"No profile. Add a subscription or drop a YAML config into the profiles folder.",
    [S_ERR_PROFILE_MISSING] = L"Profile not found: %ls",
    [S_ERR_START] = L"Failed to start the core",
    [S_CORE_EXITED] = L"Core exited (code %lu)",
    [S_APPLIED] = L"Profile loaded",
    [S_APPLY_FAILED] = L"Profile not loaded",
    [S_NO_PORT] = L"The profile has no mixed-port or port, so the system proxy cannot be set.",
    [S_NO_UI] = L"No dashboard available. Enable the built-in dashboard from the Dashboard menu, or set external-controller and external-ui in the profile.",
    [S_SUB_FAILED] = L"Subscription update failed: %ls",
    [S_SUB_DONE] = L"Subscriptions updated",
    [S_SUB_DONE_FMT] = L"%d succeeded, %d failed",
    [S_SUB_BUSY] = L"Subscriptions are already updating.",
    [S_NO_SUBS] = L"No subscriptions yet. Use \"Add Subscription\".",
    [S_NOT_CLASH] = L"The download is not a Clash config (no proxies found).",
    [S_ALREADY_RUNNING] = L"Already running. Look for it in the tray.",
    [S_NO_LOG] = L"No core log yet.",
    [S_DLG_TITLE] = L"Add Subscription",
    [S_DLG_NAME] = L"Name:",
    [S_DLG_URL] = L"URL:",
    [S_DLG_HINT] = L"Leave the name empty to use the domain. The subscription is saved as a YAML file in the profiles folder and handed to the core unchanged.",
    [S_BTN_OK] = L"OK",
    [S_BTN_CANCEL] = L"Cancel",
    [S_ERR_INPUT] = L"Enter a subscription URL starting with http:// or https://.",
    [S_UPDATE_CORE] = L"Update Core",
    [S_CORE_DOWNLOADING] = L"Downloading the mihomo core from GitHub…",
    [S_CORE_READY] = L"Core ready: mihomo %ls",
    [S_CORE_UPTODATE] = L"Core is up to date: mihomo %ls",
    [S_CORE_DL_FAILED] = L"Core download failed",
    [S_CORE_DL_HINT] = L"Set GitHubProxy in the settings, or put mihomo.exe into the core folder of the data folder yourself.",
    [S_CORE_CUSTOM] = L"Core is set in the settings, so it is not updated automatically.",
    [S_CORE_NO_EXE] = L"No core executable found in the archive.",
};

static const wchar_t kIniZh[] =
    L"; Clash Mini Reloaded 设置。修改后无需重启，下次用到时生效。\r\n"
    L"[General]\r\n"
    L"; 当前配置 (profiles 目录中的文件名)\r\n"
    L"Profile=\r\n"
    L"; 内核路径，留空则在数据目录、程序目录及其 core 子目录中查找 mihomo*.exe / clash*.exe\r\n"
    L"Core=\r\n"
    L"; 找不到内核时自动从 GitHub (MetaCubeX/mihomo) 下载最新版：1 开，0 关\r\n"
    L"CoreAutoDownload=1\r\n"
    L"; GitHub 下载加速前缀，用于下载内核和内置面板，例如 https://ghfast.top/\r\n"
    L"GitHubProxy=\r\n"
    L"; 系统代理：1 开，0 关\r\n"
    L"SystemProxy=0\r\n"
    L"; 订阅自动更新间隔 (小时)，0 表示不自动更新\r\n"
    L"UpdateInterval=12\r\n"
    L"; 下载订阅时使用的 User-Agent\r\n"
    L"UserAgent=clash.meta\r\n"
    L"\r\n"
    L"; 内置控制面板：1 启用。首次启用时自动从下面的地址下载到数据目录的 ui 文件夹。\r\n"
    L"WebUI=0\r\n"
    L"; 内置面板的 zip 下载地址，例如换成 zashboard：\r\n"
    L"; WebUIUrl=https://github.com/Zephyruso/zashboard/releases/latest/download/dist.zip\r\n"
    L"WebUIUrl=" DEFAULT_WEBUI L"\r\n"
    L"; 配置中没有 external-controller 时，内置面板使用的本地端口和密钥 (密钥留空自动生成)\r\n"
    L"WebUIPort=9090\r\n"
    L"WebUISecret=\r\n"
    L"; 自定义“打开控制面板”的地址，留空则自动选择。可用占位符 {host} {port} {secret}\r\n"
    L"Dashboard=\r\n"
    L"\r\n"
    L"[Subscriptions]\r\n"
    L"; 文件名=订阅链接，例如：\r\n"
    L"; example.yaml=https://example.com/sub?token=xxx\r\n"
    L"\r\n"
    L"[Updated]\r\n";

static const wchar_t kIniEn[] =
    L"; Clash Mini Reloaded settings. Changes take effect the next time they are used; no restart needed.\r\n"
    L"[General]\r\n"
    L"; Active profile (a file name in the profiles folder)\r\n"
    L"Profile=\r\n"
    L"; Path to the core. Empty: look for mihomo*.exe / clash*.exe in the data folder, the program folder and their core subfolders\r\n"
    L"Core=\r\n"
    L"; Download the latest mihomo from GitHub (MetaCubeX/mihomo) when no core is found: 1 on, 0 off\r\n"
    L"CoreAutoDownload=1\r\n"
    L"; Prefix for GitHub downloads (core and built-in dashboard), e.g. a mirror like https://ghfast.top/\r\n"
    L"GitHubProxy=\r\n"
    L"; System proxy: 1 on, 0 off\r\n"
    L"SystemProxy=0\r\n"
    L"; Subscription auto-update interval in hours, 0 disables\r\n"
    L"UpdateInterval=12\r\n"
    L"; User-Agent used to download subscriptions\r\n"
    L"UserAgent=clash.meta\r\n"
    L"\r\n"
    L"; Built-in dashboard: 1 enables it. It is downloaded from WebUIUrl into the ui folder of the data folder the first time.\r\n"
    L"WebUI=0\r\n"
    L"; Dashboard zip URL, e.g. zashboard:\r\n"
    L"; WebUIUrl=https://github.com/Zephyruso/zashboard/releases/latest/download/dist.zip\r\n"
    L"WebUIUrl=" DEFAULT_WEBUI L"\r\n"
    L"; Local port and secret for the built-in dashboard when the profile has no external-controller (empty secret: generated)\r\n"
    L"WebUIPort=9090\r\n"
    L"WebUISecret=\r\n"
    L"; Custom URL for \"Open Dashboard\"; empty picks automatically. Placeholders: {host} {port} {secret}\r\n"
    L"Dashboard=\r\n"
    L"\r\n"
    L"[Subscriptions]\r\n"
    L"; file name=subscription URL, e.g.\r\n"
    L"; example.yaml=https://example.com/sub?token=xxx\r\n"
    L"\r\n"
    L"[Updated]\r\n";

static const wchar_t *const *g_str = kStrEn;
static BOOL g_zh;
#define T(id) (g_str[id])

/* ------------------------------------------------------------------------ types */

typedef struct {
    int mixedPort, httpPort;
    wchar_t ctrlHost[256];      /* raw host, no brackets */
    int ctrlPort;               /* 0: no external-controller */
    wchar_t secret[256];
    BOOL hasUI;
} ConfigInfo;

typedef struct {
    wchar_t core[MAX_PATH], home[MAX_PATH], config[MAX_PATH], pipe[128];
    BOOL forceRestart;
    HANDLE hJob;
    int result;
    wchar_t msg[512];
} ApplyJob;

enum { APPLY_FAILED, APPLY_RELOADED, APPLY_RESTART };

typedef struct {
    wchar_t name[MAX_PATH];
    wchar_t *url;
} SubItem;

typedef struct {
    SubItem items[MAX_SUBS];
    int count;
    wchar_t core[MAX_PATH], home[MAX_PATH], profilesDir[MAX_PATH], ua[256];
    int proxyPort;
    HANDLE hJob;
} UpdateJob;

typedef struct {
    wchar_t name[MAX_PATH];
    BOOL ok;
    wchar_t msg[512];
} SubResult;

typedef struct {
    wchar_t url[2048], ua[256], dataDir[MAX_PATH], uiDir[MAX_PATH];
    int proxyPort;
    HANDLE hJob;
    BOOL enableAfter, ok;
    wchar_t msg[512];
} WebUIJob;

typedef struct {
    wchar_t ghproxy[512], ua[256], dataDir[MAX_PATH], arch[32];
    wchar_t current[MAX_PATH];  /* core in use, "" if none: skip the download when it is already current */
    wchar_t target[MAX_PATH];   /* where the new core goes */
    wchar_t newExe[MAX_PATH];   /* downloaded core, moved over target by the UI thread */
    int proxyPort;
    HANDLE hJob;
    BOOL manual;
    int result;                 /* 0 failed, 1 downloaded, 2 already current */
    wchar_t version[64], msg[512];
} CoreJob;

typedef struct {
    wchar_t file[MAX_PATH];
    wchar_t url[4096];
} AddSubData;

typedef struct {
    wchar_t name[MAX_PATH];
    ULONGLONG tick;
} FailRec;

/* ------------------------------------------------------------------------ state */

static HINSTANCE g_inst;
static HWND g_hwnd;
static UINT g_msgTaskbarCreated;
static BOOL g_trayAdded;
static HICON g_icons[3];            /* stopped, running, running + system proxy */

static wchar_t g_exePath[MAX_PATH], g_selfName[MAX_PATH], g_exeDir[MAX_PATH], g_dataDir[MAX_PATH];
static wchar_t g_ini[MAX_PATH], g_profilesDir[MAX_PATH], g_logPath[MAX_PATH], g_uiDir[MAX_PATH];
static BOOL g_portable;
static wchar_t g_profile[MAX_PATH];
static BOOL g_sysProxyWanted;

static HANDLE g_job;
static HANDLE g_coreProc, g_coreWait;
static DWORD g_coreGen;
static BOOL g_coreRunning, g_userStopped;
static wchar_t g_coreExe[MAX_PATH];
static CoreCaps g_caps;
static wchar_t g_capsExe[MAX_PATH];
static ULONGLONG g_capsMtime;
static ConfigInfo g_running;        /* parsed from the config the core is running */
static wchar_t g_pipe[128];         /* private controller pipe of the running core, "" if unsupported */
static wchar_t g_ctrlHost[256], g_ctrlSecret[256];
static int g_ctrlPort;              /* effective TCP controller (config or our -ext-ctl) */
static BOOL g_uiServed;             /* the controller serves /ui/ */
static int g_proxyApplied;          /* port we pointed the system proxy at, 0 = none */
static BOOL g_noPortWarned;
static ULONGLONG g_profileMtime;

static BOOL g_applyBusy, g_applyPending;
static BOOL g_updateBusy, g_updateManual;
static BOOL g_webuiBusy, g_coreDlBusy;
static ULONGLONG g_coreDlFailTick;
static wchar_t g_activateAfterUpdate[MAX_PATH];
static FailRec g_fails[MAX_FAILS];

static wchar_t g_menuProfiles[MAX_PROFILES][MAX_PATH];
static BOOL g_inDialog;

/* ------------------------------------------------------------------------ helpers */

static ULONGLONG UnixNow(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (u.QuadPart - 116444736000000000ULL) / 10000000ULL;
}

static ULONGLONG FileMtime(const wchar_t *path)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    ULARGE_INTEGER u;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) return 0;
    u.LowPart = fa.ftLastWriteTime.dwLowDateTime;
    u.HighPart = fa.ftLastWriteTime.dwHighDateTime;
    return u.QuadPart;
}

static void ProfilePath(wchar_t *out)
{
    PathJoin(out, MAX_PATH, g_profilesDir, g_profile);
}

static void IniGet(const wchar_t *key, const wchar_t *def, wchar_t *out, DWORD n)
{
    GetPrivateProfileStringW(L"General", key, def, out, n, g_ini);
    TrimW(out);
}

static int IniGetInt(const wchar_t *key, int def)
{
    return (int)GetPrivateProfileIntW(L"General", key, def, g_ini);
}

static void IniSet(const wchar_t *key, const wchar_t *val)
{
    WritePrivateProfileStringW(L"General", key, val, g_ini);
}

static void Notify(const wchar_t *title, const wchar_t *msg, BOOL error)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    ZeroMemory(&nid, sizeof nid);
    nid.cbSize = sizeof nid;
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = error ? NIIF_ERROR : NIIF_INFO;
    lstrcpynW(nid.szInfoTitle, title, ARRAYSIZE(nid.szInfoTitle));
    lstrcpynW(nid.szInfo, msg && msg[0] ? msg : L" ", ARRAYSIZE(nid.szInfo));
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void EditFile(const wchar_t *path)
{
    wchar_t args[MAX_PATH + 4];
    if ((INT_PTR)ShellExecuteW(NULL, L"edit", path, NULL, NULL, SW_SHOWNORMAL) > 32) return;
    if ((INT_PTR)ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL) > 32) return;
    Fmt(args, ARRAYSIZE(args), L"\"%ls\"", path);
    ShellExecuteW(NULL, L"open", L"notepad.exe", args, NULL, SW_SHOWNORMAL);
}

/* Doubles '&' so menu text isn't treated as a mnemonic. */
static void MenuText(const wchar_t *s, wchar_t *out, size_t n)
{
    size_t o = 0;
    for (; *s && o + 2 < n; s++) {
        if (*s == L'&') out[o++] = L'&';
        out[o++] = *s;
    }
    out[o] = 0;
}

static void Append(wchar_t *out, size_t n, size_t *len, const wchar_t *s)
{
    while (*s && *len + 1 < n) out[(*len)++] = *s++;
    out[*len] = 0;
}

static BOOL WebUIInstalled(void)
{
    wchar_t p[MAX_PATH];
    PathJoin(p, MAX_PATH, g_uiDir, L"index.html");
    return FileExists(p);
}

/* Downloads url directly, falling back to the running core's proxy port. */
static BOOL DownloadUrl(const wchar_t *url, const wchar_t *ua, int proxyPort, HttpBuf *b,
                        wchar_t *msg, int msgLen)
{
    wchar_t err[256] = L"";
    BOOL got = Http_Request(L"GET", url, NULL, NULL, NULL, 0, ua, b, err, ARRAYSIZE(err));
    if ((!got || b->status != 200) && proxyPort > 0) {
        wchar_t proxy[64], err2[256];
        HttpBuf b2;
        Fmt(proxy, ARRAYSIZE(proxy), L"127.0.0.1:%d", proxyPort);
        if (Http_Request(L"GET", url, proxy, NULL, NULL, 0, ua, &b2, err2, ARRAYSIZE(err2)) && b2.status == 200) {
            if (got) HttpBuf_Free(b);
            *b = b2;
            got = TRUE;
        } else if (b2.data) {
            HttpBuf_Free(&b2);
        }
    }
    if (!got) { lstrcpynW(msg, err, msgLen); return FALSE; }
    if (b->status != 200) {
        Fmt(msg, msgLen, L"HTTP %lu", b->status);
        HttpBuf_Free(b);
        return FALSE;
    }
    return TRUE;
}

static BOOL WriteWholeFile(const wchar_t *path, const void *data, DWORD size, wchar_t *msg, int msgLen)
{
    DWORD wr = 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = h != INVALID_HANDLE_VALUE && WriteFile(h, data, size, &wr, NULL) && wr == size;
    if (!ok) FormatWinErr(msg, msgLen, GetLastError(), NULL);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    if (!ok) DeleteFileW(path);
    return ok;
}

/* ------------------------------------------------------------------------ config parsing */

/* Copies a YAML scalar: strips quotes, or a trailing " #comment" from unquoted values. */
static void CleanValue(char *v)
{
    char *s = v, *e;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '"' || *s == '\'') {
        char q = *s++;
        e = strchr(s, q);
        if (e) *e = 0;
    } else {
        char *c = strstr(s, " #");
        if (c) *c = 0;
        e = s + strlen(s);
        while (e > s && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
    }
    memmove(v, s, strlen(s) + 1);
}

static void ParseController(char *v, ConfigInfo *ci)
{
    char *colon = strrchr(v, ':');
    char *host = v;
    size_t n;
    if (!colon) return;
    *colon = 0;
    ci->ctrlPort = atoi(colon + 1);
    if (*host == '[') host++;
    n = strlen(host);
    if (n && host[n - 1] == ']') host[--n] = 0;
    if (!*host || !strcmp(host, "0.0.0.0") || !strcmp(host, "::")) host = "127.0.0.1";
    Utf8ToWide(host, ci->ctrlHost, ARRAYSIZE(ci->ctrlHost));
}

/* Reads only the few top-level keys this launcher needs. The file itself is never modified. */
static void ParseConfig(const wchar_t *path, ConfigInfo *ci)
{
    char *buf, *p;
    ZeroMemory(ci, sizeof *ci);
    buf = ReadFileTail(path, 64u * 1024 * 1024, NULL);
    if (!buf) return;
    p = buf;
    if (!strncmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    while (*p) {
        char *line = p, *eol = strpbrk(p, "\r\n"), *colon, *key, *val, *k;
        if (eol) { *eol = 0; p = eol + 1; } else { p += strlen(p); }
        if (!*line || *line == ' ' || *line == '\t' || *line == '#' || *line == '-') continue;
        colon = strchr(line, ':');
        if (!colon) continue;
        *colon = 0;
        key = line;
        for (k = colon; k > key && (k[-1] == ' ' || k[-1] == '\t'); ) *--k = 0;
        val = colon + 1;
        CleanValue(val);
        if (!strcmp(key, "mixed-port"))               ci->mixedPort = atoi(val);
        else if (!strcmp(key, "port"))                ci->httpPort = atoi(val);
        else if (!strcmp(key, "external-controller")) ParseController(val, ci);
        else if (!strcmp(key, "secret"))              Utf8ToWide(val, ci->secret, ARRAYSIZE(ci->secret));
        else if (!strcmp(key, "external-ui"))         ci->hasUI = val[0] != 0;
    }
    free(buf);
}

static int ProxyPort(const ConfigInfo *ci)
{
    return ci->mixedPort > 0 ? ci->mixedPort : ci->httpPort;
}

/* Settings a hot reload cannot change: mihomo only rebuilds the controller on a restart. */
static BOOL ControllerChanged(const ConfigInfo *a, const ConfigInfo *b)
{
    return a->ctrlPort != b->ctrlPort || a->hasUI != b->hasUI ||
           wcscmp(a->ctrlHost, b->ctrlHost) || wcscmp(a->secret, b->secret);
}

/* ------------------------------------------------------------------------ tray */

static HICON MakeIcon(DWORD rgb)
{
    int sz = GetSystemMetrics(SM_CXSMICON), x, y;
    BITMAPINFO bi;
    void *bits = NULL;
    HDC dc;
    HBITMAP color, mask;
    ICONINFO ii;
    HICON icon;
    BYTE *maskBits;
    double c = sz / 2.0, R = c - 0.5, R1 = R * 0.56, R2 = R * 0.30;
    double cr = (rgb >> 16) & 255, cg = (rgb >> 8) & 255, cb = rgb & 255;

    ZeroMemory(&bi, sizeof bi);
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = sz;
    bi.bmiHeader.biHeight = -sz;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dc = GetDC(NULL);
    color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color) return LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);

    for (y = 0; y < sz; y++) {
        for (x = 0; x < sz; x++) {
            double dx = x + 0.5 - c, dy = y + 0.5 - c, d = sqrt(dx * dx + dy * dy);
            double a = R - d + 0.5, w1 = R1 - d + 0.5, w2 = R2 - d + 0.5, w;
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            w1 = w1 < 0 ? 0 : w1 > 1 ? 1 : w1;
            w2 = w2 < 0 ? 0 : w2 > 1 ? 1 : w2;
            w = w1 * (1 - w2);  /* white ring between R2 and R1 */
            ((DWORD *)bits)[y * sz + x] =
                ((DWORD)(a * 255 + 0.5) << 24) |
                ((DWORD)(cr + (255 - cr) * w + 0.5) << 16) |
                ((DWORD)(cg + (255 - cg) * w + 0.5) << 8) |
                (DWORD)(cb + (255 - cb) * w + 0.5);
        }
    }
    maskBits = (BYTE *)calloc((size_t)((sz + 15) / 16 * 2) * sz, 1);
    mask = CreateBitmap(sz, sz, 1, 1, maskBits);
    free(maskBits);

    ii.fIcon = TRUE;
    ii.xHotspot = ii.yHotspot = 0;
    ii.hbmMask = mask;
    ii.hbmColor = color;
    icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    DeleteObject(mask);
    return icon ? icon : LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
}

static void FillTrayData(NOTIFYICONDATAW *nid)
{
    int state = !g_coreRunning ? 0 : g_proxyApplied ? 2 : 1;
    ZeroMemory(nid, sizeof *nid);
    nid->cbSize = sizeof *nid;
    nid->hWnd = g_hwnd;
    nid->uID = 1;
    nid->uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid->uCallbackMessage = WM_APP_TRAY;
    nid->hIcon = g_icons[state];
    Fmt(nid->szTip, ARRAYSIZE(nid->szTip), L"%ls %ls\n%ls\n%ls", APP_TITLE, APP_VER_W,
        g_coreRunning ? T(S_RUNNING) : T(S_STOPPED), g_profile[0] ? g_profile : L"-");
}

static BOOL TrayAdd(void)
{
    NOTIFYICONDATAW nid;
    FillTrayData(&nid);
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &nid);
    return g_trayAdded;
}

static void UpdateTray(void)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    FillTrayData(&nid);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

static void TrayRemove(void)
{
    NOTIFYICONDATAW nid;
    if (!g_trayAdded) return;
    ZeroMemory(&nid, sizeof nid);
    nid.cbSize = sizeof nid;
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_trayAdded = FALSE;
}

/* ------------------------------------------------------------------------ profiles */

static int ListProfiles(void)
{
    WIN32_FIND_DATAW fd;
    wchar_t pat[MAX_PATH];
    HANDLE h;
    int n = 0;
    PathJoin(pat, MAX_PATH, g_profilesDir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!EndsWithI(fd.cFileName, L".yaml") && !EndsWithI(fd.cFileName, L".yml")) continue;
        lstrcpynW(g_menuProfiles[n++], fd.cFileName, MAX_PATH);
    } while (n < MAX_PROFILES && FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

static BOOL IsSubscription(const wchar_t *name)
{
    wchar_t v[8];
    return GetPrivateProfileStringW(L"Subscriptions", name, L"", v, ARRAYSIZE(v), g_ini) > 0;
}

/* Falls back to the first profile on disk when nothing usable is selected. */
static void EnsureProfileSelected(void)
{
    wchar_t path[MAX_PATH];
    if (g_profile[0]) {
        ProfilePath(path);
        if (FileExists(path) || IsSubscription(g_profile)) return;
    }
    if (ListProfiles() > 0) {
        lstrcpynW(g_profile, g_menuProfiles[0], MAX_PATH);
        IniSet(L"Profile", g_profile);
    }
}

/* ------------------------------------------------------------------------ system proxy */

static void SyncSystemProxy(void)
{
    int want = 0;
    if (g_sysProxyWanted && g_coreRunning) {
        want = ProxyPort(&g_running);
        if (!want && !g_noPortWarned) {
            g_noPortWarned = TRUE;
            Notify(T(S_SYSPROXY), T(S_NO_PORT), TRUE);
        }
    }
    if (want == g_proxyApplied) return;
    SysProxy_Set(want);
    g_proxyApplied = want;
}

/* ------------------------------------------------------------------------ core */

static BOOL FindCore(wchar_t *out)
{
    static const wchar_t *const patterns[] = { L"mihomo*.exe", L"clash*.exe" };
    wchar_t cfg[MAX_PATH], dirs[4][MAX_PATH], pat[MAX_PATH];
    int d, p, nd = 0;

    IniGet(L"Core", L"", cfg, MAX_PATH);
    if (cfg[0]) {
        if (cfg[0] == L'\\' || (cfg[0] && cfg[1] == L':')) lstrcpynW(out, cfg, MAX_PATH);
        else PathJoin(out, MAX_PATH, g_dataDir, cfg);
        return FileExists(out);
    }
    PathJoin(dirs[nd++], MAX_PATH, g_dataDir, L"core");
    lstrcpynW(dirs[nd++], g_dataDir, MAX_PATH);
    if (_wcsicmp(g_dataDir, g_exeDir)) {
        PathJoin(dirs[nd++], MAX_PATH, g_exeDir, L"core");
        lstrcpynW(dirs[nd++], g_exeDir, MAX_PATH);
    }
    for (d = 0; d < nd; d++) {
        for (p = 0; p < 2; p++) {
            WIN32_FIND_DATAW fd;
            HANDLE h;
            PathJoin(pat, MAX_PATH, dirs[d], patterns[p]);
            h = FindFirstFileW(pat, &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                if (!_wcsicmp(fd.cFileName, g_selfName) && !_wcsicmp(dirs[d], g_exeDir)) continue;
                PathJoin(out, MAX_PATH, dirs[d], fd.cFileName);
                FindClose(h);
                return TRUE;
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    out[0] = 0;
    return FALSE;
}

static const CoreCaps *GetCaps(const wchar_t *exe)
{
    ULONGLONG mt = FileMtime(exe);
    if (_wcsicmp(exe, g_capsExe) || mt != g_capsMtime) {
        Core_GetCaps(exe, g_dataDir, g_job, &g_caps);
        lstrcpynW(g_capsExe, exe, MAX_PATH);
        g_capsMtime = mt;
    }
    return &g_caps;
}

static BOOL PortFree(int port)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    BOOL ok;
    if (s == INVALID_SOCKET) return TRUE;
    ZeroMemory(&a, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok = bind(s, (struct sockaddr *)&a, sizeof a) == 0;
    closesocket(s);
    return ok;
}

static int PickPort(int preferred)
{
    SOCKET s;
    struct sockaddr_in a;
    int len = sizeof a, port = 0;
    if (preferred > 0 && preferred < 65536 && PortFree(preferred)) return preferred;
    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return preferred;
    ZeroMemory(&a, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&a, sizeof a) == 0 && getsockname(s, (struct sockaddr *)&a, &len) == 0)
        port = ntohs(a.sin_port);
    closesocket(s);
    return port ? port : preferred;
}

static void WebUISecret(wchar_t *out, size_t n)
{
    IniGet(L"WebUISecret", L"", out, (DWORD)n);
    if (!out[0]) {
        BYTE rnd[16];
        int i;
        BCryptGenRandom(NULL, rnd, sizeof rnd, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        for (i = 0; i < 16 && (size_t)i * 2 + 2 < n; i++) Fmt(out + i * 2, 3, L"%02x", rnd[i]);
        IniSet(L"WebUISecret", out);
    }
}

/* Builds the launcher's command-line additions. The config file itself is never touched:
 * - a private named-pipe controller, used only for graceful reloads;
 * - when the built-in dashboard is on: -ext-ui, plus a local controller if the config has none. */
static void BuildCoreArgs(const ConfigInfo *cfg, const CoreCaps *caps, wchar_t *args, size_t n)
{
    size_t len = 0;
    wchar_t tmp[MAX_PATH + 64];

    args[0] = 0;
    g_pipe[0] = 0;
    lstrcpynW(g_ctrlHost, cfg->ctrlHost, ARRAYSIZE(g_ctrlHost));
    lstrcpynW(g_ctrlSecret, cfg->secret, ARRAYSIZE(g_ctrlSecret));
    g_ctrlPort = cfg->ctrlPort;
    g_uiServed = cfg->ctrlPort > 0 && cfg->hasUI;

    if (caps->pipe) {
        Fmt(g_pipe, ARRAYSIZE(g_pipe), L"\\\\.\\pipe\\ClashMiniReloaded-%lu-%lu",
            GetCurrentProcessId(), GetTickCount());
        Fmt(tmp, ARRAYSIZE(tmp), L" -ext-ctl-pipe \"%ls\"", g_pipe);
        Append(args, n, &len, tmp);
    }
    if (IniGetInt(L"WebUI", 0) && WebUIInstalled() && caps->extUI) {
        Fmt(tmp, ARRAYSIZE(tmp), L" -ext-ui \"%ls\"", g_uiDir);
        Append(args, n, &len, tmp);
        if (!cfg->ctrlPort && caps->extCtl) {
            g_ctrlPort = PickPort(IniGetInt(L"WebUIPort", 9090));
            lstrcpynW(g_ctrlHost, L"127.0.0.1", ARRAYSIZE(g_ctrlHost));
            WebUISecret(g_ctrlSecret, ARRAYSIZE(g_ctrlSecret));
            Fmt(tmp, ARRAYSIZE(tmp), L" -ext-ctl 127.0.0.1:%d -secret %ls", g_ctrlPort, g_ctrlSecret);
            Append(args, n, &len, tmp);
        }
        g_uiServed = g_ctrlPort > 0;
    }
}

/* ------------------------------------------------------------------------ core download */

static void UserAgent(wchar_t *out, size_t n);

/* Applies the GitHubProxy prefix (a download mirror) to github.com URLs. */
static void GitHubUrl(const wchar_t *url, wchar_t *out, size_t n)
{
    wchar_t prefix[512];
    IniGet(L"GitHubProxy", L"", prefix, ARRAYSIZE(prefix));
    if (prefix[0] && !_wcsnicmp(url, L"https://github.com/", 19))
        Fmt(out, n, L"%ls%ls", prefix, url);
    else
        lstrcpynW(out, url, (int)n);
}

static const wchar_t *CoreArch(void)
{
    typedef BOOL (WINAPI *IsWow64Process2Fn)(HANDLE, USHORT *, USHORT *);
    IsWow64Process2Fn fn = (IsWow64Process2Fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2");
    USHORT proc = 0, native = 0;
    if (fn && fn(GetCurrentProcess(), &proc, &native) && native == IMAGE_FILE_MACHINE_ARM64) return L"arm64";
    return L"amd64-compatible";   /* runs on every x64 CPU */
}

/* Finds the first .exe in dir or one level below it. */
static BOOL FindExe(const wchar_t *dir, wchar_t *out, int depth)
{
    wchar_t pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    BOOL found = FALSE;
    PathJoin(pat, MAX_PATH, dir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (fd.cFileName[0] == L'.') continue;
        PathJoin(p, MAX_PATH, dir, fd.cFileName);
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && EndsWithI(fd.cFileName, L".exe")) {
            lstrcpynW(out, p, MAX_PATH);
            found = TRUE;
        } else if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && depth > 0) {
            found = FindExe(p, out, depth - 1);
        }
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

static int DownloadCore(CoreJob *j)
{
    wchar_t url[1024], gh[1024], zip[MAX_PATH], tmp[MAX_PATH], exe[MAX_PATH], sys[MAX_PATH], cmd[4 * MAX_PATH];
    wchar_t *msg = j->msg;
    int msgLen = ARRAYSIZE(j->msg), i = 0;
    char ver[64], *out = NULL;
    const char *s;
    DWORD code = 1;
    HttpBuf b;
    BOOL ok;

    /* the latest release publishes its tag in version.txt, so no GitHub API (and no rate limit) is needed */
    GitHubUrl(MIHOMO_RELEASES L"/latest/download/version.txt", gh, ARRAYSIZE(gh));
    if (!DownloadUrl(gh, j->ua, j->proxyPort, &b, msg, msgLen)) return 0;
    for (s = b.data; *s == ' ' || *s == '\r' || *s == '\n' || *s == '\t'; s++) {}
    while (i < 63 && ((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '.' || *s == '-'))
        ver[i++] = *s++;
    ver[i] = 0;
    HttpBuf_Free(&b);
    if (ver[0] != 'v' || i < 2) {
        lstrcpynW(msg, L"unexpected version.txt", msgLen);
        return 0;
    }
    Utf8ToWide(ver, j->version, ARRAYSIZE(j->version));

    if (j->current[0]) {   /* `core -v` prints e.g. "Mihomo Meta v1.19.34 windows amd64 ..." */
        wchar_t err[128];
        Fmt(cmd, ARRAYSIZE(cmd), L"\"%ls\" -v", j->current);
        if (Run_Capture(cmd, j->dataDir, j->hJob, 15000, &code, &out, err, ARRAYSIZE(err)) && out) {
            char needle[80];
            sprintf(needle, "%s ", ver);
            ok = strstr(out, needle) != NULL;
            free(out);
            out = NULL;
            if (ok) return 2;
        }
        free(out);
        out = NULL;
    }

    Fmt(url, ARRAYSIZE(url), MIHOMO_RELEASES L"/download/%ls/mihomo-windows-%ls-%ls.zip", j->version, j->arch, j->version);
    GitHubUrl(url, gh, ARRAYSIZE(gh));
    if (!DownloadUrl(gh, j->ua, j->proxyPort, &b, msg, msgLen)) return 0;
    PathJoin(zip, MAX_PATH, j->dataDir, L"core.zip.download");
    PathJoin(tmp, MAX_PATH, j->dataDir, L"core.download");
    ok = WriteWholeFile(zip, b.data, b.size, msg, msgLen);
    HttpBuf_Free(&b);
    if (!ok) return 0;

    RemoveTree(tmp);
    CreateDirectoryW(tmp, NULL);
    GetSystemDirectoryW(sys, MAX_PATH);
    Fmt(cmd, ARRAYSIZE(cmd), L"\"%ls\\tar.exe\" -xf \"%ls\" -C \"%ls\"", sys, zip, tmp);
    ok = Run_Capture(cmd, j->dataDir, j->hJob, 120000, &code, &out, msg, msgLen);
    DeleteFileW(zip);
    if (ok && code != 0) {
        ExtractCoreError(out, msg, msgLen);
        if (!msg[0]) Fmt(msg, msgLen, L"tar exit code %lu", code);
        ok = FALSE;
    }
    free(out);
    if (ok && !FindExe(tmp, exe, 1)) {
        lstrcpynW(msg, T(S_CORE_NO_EXE), msgLen);
        ok = FALSE;
    }
    if (ok) {
        Fmt(j->newExe, MAX_PATH, L"%ls.new", j->target);
        if (!MoveFileExW(exe, j->newExe, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
            FormatWinErr(msg, msgLen, GetLastError(), NULL);
            ok = FALSE;
        }
    }
    RemoveTree(tmp);
    return ok ? 1 : 0;
}

static DWORD WINAPI CoreDownloadThread(LPVOID param)
{
    CoreJob *j = (CoreJob *)param;
    j->result = DownloadCore(j);
    if (!PostMessageW(g_hwnd, WM_APP_CORE_DL_DONE, 0, (LPARAM)j)) free(j);
    return 0;
}

/* manual: "Update Core" from the menu; otherwise the core is fetched because none was found. */
static void StartCoreDownload(BOOL manual)
{
    wchar_t cfg[MAX_PATH], coreDir[MAX_PATH];
    CoreJob *j;
    HANDLE t;

    if (g_coreDlBusy) return;
    IniGet(L"Core", L"", cfg, MAX_PATH);
    if (cfg[0]) {
        if (manual) Notify(T(S_UPDATE_CORE), T(S_CORE_CUSTOM), FALSE);
        return;
    }
    j = (CoreJob *)calloc(1, sizeof *j);
    if (!j) return;
    PathJoin(coreDir, MAX_PATH, g_dataDir, L"core");
    CreateDirectoryW(coreDir, NULL);
    /* replace the core we use when it lives in <data>\core; otherwise drop mihomo.exe there,
     * which FindCore prefers over copies elsewhere */
    if (FindCore(j->current) && !_wcsnicmp(j->current, coreDir, wcslen(coreDir)) &&
        j->current[wcslen(coreDir)] == L'\\')
        lstrcpynW(j->target, j->current, MAX_PATH);
    else
        PathJoin(j->target, MAX_PATH, coreDir, L"mihomo.exe");
    lstrcpynW(j->dataDir, g_dataDir, MAX_PATH);
    lstrcpynW(j->arch, CoreArch(), ARRAYSIZE(j->arch));
    UserAgent(j->ua, ARRAYSIZE(j->ua));
    j->proxyPort = g_coreRunning ? ProxyPort(&g_running) : 0;
    j->hJob = g_job;
    j->manual = manual;
    t = CreateThread(NULL, 0, CoreDownloadThread, j, 0, NULL);
    if (!t) { free(j); return; }
    CloseHandle(t);
    g_coreDlBusy = TRUE;
    Notify(APP_TITLE, T(S_CORE_DOWNLOADING), FALSE);
}

static VOID CALLBACK OnCoreExitCb(PVOID ctx, BOOLEAN timedOut)
{
    (void)timedOut;
    PostMessageW(g_hwnd, WM_APP_CORE_EXIT, (WPARAM)ctx, 0);
}

static BOOL StartCore(BOOL quiet)
{
    wchar_t path[MAX_PATH], err[512], args[2 * MAX_PATH + 256];

    if (g_coreProc) return TRUE;
    if (!FindCore(g_coreExe)) {
        wchar_t cfg[MAX_PATH];
        IniGet(L"Core", L"", cfg, MAX_PATH);
        if (!cfg[0] && IniGetInt(L"CoreAutoDownload", 1)) {
            /* fetch mihomo once, then start; failed attempts are retried after a while, not in a loop */
            if (!g_coreDlBusy && (!g_coreDlFailTick || GetTickCount64() - g_coreDlFailTick >= CORE_RETRY_MS))
                StartCoreDownload(FALSE);
        } else if (!quiet) {
            Notify(T(S_ERROR), T(S_ERR_NO_CORE), TRUE);
        }
        return FALSE;
    }
    if (!g_profile[0]) {
        if (!quiet) Notify(T(S_ERROR), T(S_ERR_NO_PROFILE), TRUE);
        return FALSE;
    }
    ProfilePath(path);
    if (!FileExists(path)) {
        if (!quiet) {
            Fmt(err, ARRAYSIZE(err), T(S_ERR_PROFILE_MISSING), g_profile);
            Notify(T(S_ERROR), err, TRUE);
        }
        return FALSE;
    }
    ParseConfig(path, &g_running);
    BuildCoreArgs(&g_running, GetCaps(g_coreExe), args, ARRAYSIZE(args));
    if (!Core_Start(g_coreExe, g_dataDir, path, args, g_logPath, g_job, &g_coreProc, err, ARRAYSIZE(err))) {
        g_coreProc = NULL;
        Notify(T(S_ERR_START), err, TRUE);
        return FALSE;
    }
    g_coreGen++;
    if (!RegisterWaitForSingleObject(&g_coreWait, g_coreProc, OnCoreExitCb, (PVOID)(ULONG_PTR)g_coreGen,
                                     INFINITE, WT_EXECUTEONLYONCE))
        g_coreWait = NULL;
    g_coreRunning = TRUE;
    g_profileMtime = FileMtime(path);
    g_noPortWarned = FALSE;
    SyncSystemProxy();
    UpdateTray();
    return TRUE;
}

static void StopCore(void)
{
    HANDLE p = g_coreProc;
    if (!p) return;
    g_coreProc = NULL;
    g_coreRunning = FALSE;
    if (g_coreWait) {
        UnregisterWaitEx(g_coreWait, INVALID_HANDLE_VALUE);
        g_coreWait = NULL;
    }
    TerminateProcess(p, 0);
    WaitForSingleObject(p, 5000);
    CloseHandle(p);
}

static void RestartCoreIfRunning(void)
{
    if (!g_coreRunning) return;
    StopCore();
    StartCore(FALSE);
    SyncSystemProxy();
    UpdateTray();
}

static void OnCoreDownloadDone(CoreJob *j)
{
    wchar_t msg[512];
    g_coreDlBusy = FALSE;
    if (j->result == 1) {
        BOOL wasRunning = g_coreRunning;
        if (wasRunning) StopCore();
        if (MoveFileExW(j->newExe, j->target, MOVEFILE_REPLACE_EXISTING)) {
            g_coreDlFailTick = 0;
            Fmt(msg, ARRAYSIZE(msg), T(S_CORE_READY), j->version);
            Notify(APP_TITLE, msg, FALSE);
            if (wasRunning) {
                StartCore(FALSE);
            } else if (!j->manual && !g_userStopped && g_profile[0]) {
                wchar_t path[MAX_PATH];
                ProfilePath(path);
                if (FileExists(path)) StartCore(FALSE);
            }
        } else {
            FormatWinErr(msg, ARRAYSIZE(msg), GetLastError(), NULL);
            DeleteFileW(j->newExe);
            Notify(T(S_CORE_DL_FAILED), msg, TRUE);
            if (wasRunning) StartCore(FALSE);
        }
    } else if (j->result == 2) {
        g_coreDlFailTick = 0;
        if (j->manual) {
            Fmt(msg, ARRAYSIZE(msg), T(S_CORE_UPTODATE), j->version);
            Notify(APP_TITLE, msg, FALSE);
        }
    } else {
        g_coreDlFailTick = GetTickCount64();
        Fmt(msg, ARRAYSIZE(msg), L"%ls\n%ls", j->msg, T(S_CORE_DL_HINT));
        Notify(T(S_CORE_DL_FAILED), msg, TRUE);
    }
    SyncSystemProxy();
    UpdateTray();
    free(j);
}

static void OnCoreExit(DWORD gen)
{
    DWORD code = 0;
    wchar_t title[64], msg[512] = L"";
    char *log;

    if (!g_coreProc || gen != g_coreGen) return;
    GetExitCodeProcess(g_coreProc, &code);
    if (g_coreWait) {
        UnregisterWaitEx(g_coreWait, INVALID_HANDLE_VALUE);
        g_coreWait = NULL;
    }
    CloseHandle(g_coreProc);
    g_coreProc = NULL;
    g_coreRunning = FALSE;
    SyncSystemProxy();
    UpdateTray();

    log = ReadFileTail(g_logPath, 65536, NULL);
    if (log) { ExtractCoreError(log, msg, ARRAYSIZE(msg)); free(log); }
    Fmt(title, ARRAYSIZE(title), T(S_CORE_EXITED), code);
    Notify(title, msg, TRUE);
}

/* ------------------------------------------------------------------------ apply (test + graceful reload) */

static DWORD WINAPI ApplyThread(LPVOID param)
{
    ApplyJob *j = (ApplyJob *)param;
    if (!Core_Test(j->core, j->home, j->config, j->hJob, j->msg, ARRAYSIZE(j->msg))) {
        j->result = APPLY_FAILED;
    } else if (!j->forceRestart && j->pipe[0]) {
        int rc = Core_Reload(j->pipe, j->config, j->msg, ARRAYSIZE(j->msg));
        j->result = rc > 0 ? APPLY_RELOADED : rc == 0 ? APPLY_FAILED : APPLY_RESTART;
    } else {
        j->result = APPLY_RESTART;
    }
    if (!PostMessageW(g_hwnd, WM_APP_APPLY_DONE, 0, (LPARAM)j)) free(j);
    return 0;
}

/* Loads the selected profile into the core: validate with `core -t`, then reload in place through
 * the private pipe. Restarts only for cores without pipe support or when the controller changed. */
static void ApplyProfile(BOOL startIfStopped)
{
    wchar_t path[MAX_PATH];
    ConfigInfo next;
    ApplyJob *j;
    HANDLE t;

    ProfilePath(path);
    g_profileMtime = FileMtime(path);
    if (!g_coreRunning) {
        if (startIfStopped) {
            g_userStopped = FALSE;
            StartCore(FALSE);
        }
        return;
    }
    if (g_applyBusy) {
        g_applyPending = TRUE;
        return;
    }
    j = (ApplyJob *)calloc(1, sizeof *j);
    if (!j) return;
    ParseConfig(path, &next);
    lstrcpynW(j->core, g_coreExe, MAX_PATH);
    lstrcpynW(j->home, g_dataDir, MAX_PATH);
    lstrcpynW(j->config, path, MAX_PATH);
    lstrcpynW(j->pipe, g_pipe, ARRAYSIZE(j->pipe));
    j->forceRestart = ControllerChanged(&next, &g_running);
    j->hJob = g_job;
    t = CreateThread(NULL, 0, ApplyThread, j, 0, NULL);
    if (!t) { free(j); return; }
    CloseHandle(t);
    g_applyBusy = TRUE;
}

static void OnApplyDone(ApplyJob *j)
{
    const wchar_t *name = wcsrchr(j->config, L'\\');
    wchar_t title[128];
    name = name ? name + 1 : j->config;
    g_applyBusy = FALSE;

    if (j->result == APPLY_RESTART) {
        if (g_coreRunning) {
            StopCore();
            if (StartCore(FALSE)) Notify(T(S_APPLIED), name, FALSE);
        }
    } else if (j->result == APPLY_RELOADED) {
        if (g_coreRunning) ParseConfig(j->config, &g_running);
        g_noPortWarned = FALSE;
        SyncSystemProxy();
        Notify(T(S_APPLIED), name, FALSE);
    } else {
        Fmt(title, ARRAYSIZE(title), L"%ls: %ls", T(S_APPLY_FAILED), name);
        Notify(title, j->msg, TRUE);
    }
    UpdateTray();
    free(j);
    if (g_applyPending) {
        g_applyPending = FALSE;
        ApplyProfile(FALSE);
    }
}

static void SelectProfile(const wchar_t *name)
{
    lstrcpynW(g_profile, name, MAX_PATH);
    IniSet(L"Profile", g_profile);
    ApplyProfile(TRUE);
    UpdateTray();
}

/* ------------------------------------------------------------------------ subscriptions */

static FailRec *FindFail(const wchar_t *name, BOOL create)
{
    int i, oldest = 0;
    for (i = 0; i < MAX_FAILS; i++)
        if (g_fails[i].name[0] && !_wcsicmp(g_fails[i].name, name)) return &g_fails[i];
    if (!create) return NULL;
    for (i = 0; i < MAX_FAILS; i++) {
        if (!g_fails[i].name[0]) { oldest = i; break; }
        if (g_fails[i].tick < g_fails[oldest].tick) oldest = i;
    }
    lstrcpynW(g_fails[oldest].name, name, MAX_PATH);
    return &g_fails[oldest];
}

static BOOL DownloadSub(const UpdateJob *job, const SubItem *it, wchar_t *msg, int msgLen)
{
    HttpBuf b;
    wchar_t tmp[MAX_PATH], dst[MAX_PATH];
    BOOL ok;

    if (!DownloadUrl(it->url, job->ua, job->proxyPort, &b, msg, msgLen)) return FALSE;
    if (!strstr(b.data, "proxies:") && !strstr(b.data, "proxy-providers:")) {
        lstrcpynW(msg, T(S_NOT_CLASH), msgLen);
        HttpBuf_Free(&b);
        return FALSE;
    }
    PathJoin(dst, MAX_PATH, job->profilesDir, it->name);
    Fmt(tmp, MAX_PATH, L"%ls.download", dst);
    ok = WriteWholeFile(tmp, b.data, b.size, msg, msgLen);
    HttpBuf_Free(&b);
    if (!ok) return FALSE;

    /* never replace a working profile with one the core rejects */
    if (job->core[0] && !Core_Test(job->core, job->home, tmp, job->hJob, msg, msgLen)) {
        DeleteFileW(tmp);
        return FALSE;
    }
    if (!MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        FormatWinErr(msg, msgLen, GetLastError(), NULL);
        DeleteFileW(tmp);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI UpdateThread(LPVOID param)
{
    UpdateJob *job = (UpdateJob *)param;
    int i, ok = 0, fail = 0;
    for (i = 0; i < job->count; i++) {
        SubResult *r = (SubResult *)calloc(1, sizeof *r);
        if (r) {
            lstrcpynW(r->name, job->items[i].name, MAX_PATH);
            r->ok = DownloadSub(job, &job->items[i], r->msg, ARRAYSIZE(r->msg));
            if (r->ok) ok++; else fail++;
            if (!PostMessageW(g_hwnd, WM_APP_SUB_RESULT, 0, (LPARAM)r)) free(r);
        }
        free(job->items[i].url);
    }
    PostMessageW(g_hwnd, WM_APP_UPDATE_DONE, (WPARAM)ok, (LPARAM)fail);
    free(job);
    return 0;
}

static void UserAgent(wchar_t *out, size_t n)
{
    IniGet(L"UserAgent", DEFAULT_UA, out, (DWORD)n);
    if (!out[0]) lstrcpynW(out, DEFAULT_UA, (int)n);
}

/* manual: update everything now. only: limit to one subscription file name. */
static void CheckUpdates(BOOL manual, const wchar_t *only)
{
    const DWORD secLen = 65536;
    wchar_t *sec, *p;
    int hours, total = 0;
    ULONGLONG now = UnixNow();
    UpdateJob *job;
    HANDLE t;

    if (g_updateBusy) {
        if (manual) Notify(APP_TITLE, T(S_SUB_BUSY), FALSE);
        return;
    }
    hours = IniGetInt(L"UpdateInterval", 12);
    sec = (wchar_t *)malloc(secLen * sizeof(wchar_t));
    job = (UpdateJob *)calloc(1, sizeof *job);
    if (!sec || !job) { free(sec); free(job); return; }
    sec[0] = sec[1] = 0;
    GetPrivateProfileSectionW(L"Subscriptions", sec, secLen, g_ini);

    for (p = sec; *p; ) {
        wchar_t *next = p + wcslen(p) + 1, *eq = wcschr(p, L'='), *name = p, *url, path[MAX_PATH];
        BOOL due;
        FailRec *f;
        if (*p == L';' || *p == L'#' || !eq) { p = next; continue; }
        *eq = 0;
        url = eq + 1;
        TrimW(name);
        TrimW(url);
        p = next;
        if (!name[0] || !url[0]) continue;
        total++;
        if (only && _wcsicmp(only, name)) continue;
        PathJoin(path, MAX_PATH, g_profilesDir, name);
        due = manual || !FileExists(path);
        if (!due && hours > 0) {
            wchar_t ts[32];
            GetPrivateProfileStringW(L"Updated", name, L"0", ts, ARRAYSIZE(ts), g_ini);
            due = now - _wcstoui64(ts, NULL, 10) >= (ULONGLONG)hours * 3600;
        }
        if (!due) continue;
        if (!manual && (f = FindFail(name, FALSE)) && GetTickCount64() - f->tick < FAIL_RETRY_MS) continue;
        if (job->count >= MAX_SUBS) break;
        lstrcpynW(job->items[job->count].name, name, MAX_PATH);
        job->items[job->count].url = _wcsdup(url);
        if (job->items[job->count].url) job->count++;
    }
    free(sec);

    if (!job->count) {
        free(job);
        if (manual && !total) Notify(APP_TITLE, T(S_NO_SUBS), FALSE);
        return;
    }
    FindCore(job->core);
    lstrcpynW(job->home, g_dataDir, MAX_PATH);
    lstrcpynW(job->profilesDir, g_profilesDir, MAX_PATH);
    UserAgent(job->ua, ARRAYSIZE(job->ua));
    job->proxyPort = g_coreRunning ? ProxyPort(&g_running) : 0;
    job->hJob = g_job;

    t = CreateThread(NULL, 0, UpdateThread, job, 0, NULL);
    if (!t) {
        int i;
        for (i = 0; i < job->count; i++) free(job->items[i].url);
        free(job);
        return;
    }
    CloseHandle(t);
    g_updateBusy = TRUE;
    g_updateManual = manual;
    if (manual) Notify(APP_TITLE, T(S_UPDATING), FALSE);
}

static void OnSubResult(SubResult *r)
{
    if (r->ok) {
        wchar_t ts[32];
        FailRec *f = FindFail(r->name, FALSE);
        if (f) f->name[0] = 0;
        Fmt(ts, ARRAYSIZE(ts), L"%llu", UnixNow());
        WritePrivateProfileStringW(L"Updated", r->name, ts, g_ini);
        if (g_activateAfterUpdate[0] && !_wcsicmp(r->name, g_activateAfterUpdate)) {
            g_activateAfterUpdate[0] = 0;
            SelectProfile(r->name);
        } else if (!_wcsicmp(r->name, g_profile)) {
            ApplyProfile(FALSE);
        }
    } else {
        wchar_t title[128];
        FindFail(r->name, TRUE)->tick = GetTickCount64();
        Fmt(title, ARRAYSIZE(title), T(S_SUB_FAILED), r->name);
        Notify(title, r->msg, TRUE);
    }
    free(r);
}

static void OnUpdateDone(int ok, int fail)
{
    wchar_t path[MAX_PATH];
    g_updateBusy = FALSE;
    if (g_updateManual && (ok || fail)) {
        wchar_t msg[128];
        Fmt(msg, ARRAYSIZE(msg), T(S_SUB_DONE_FMT), ok, fail);
        Notify(T(S_SUB_DONE), msg, fail != 0);
    }
    EnsureProfileSelected();
    ProfilePath(path);
    if (!g_coreRunning && !g_userStopped && g_profile[0] && FileExists(path)) StartCore(FALSE);
    UpdateTray();
}

/* ------------------------------------------------------------------------ built-in dashboard */

/* Finds the folder holding index.html: the extract root or one level below it. */
static BOOL FindIndexRoot(const wchar_t *dir, wchar_t *out)
{
    wchar_t p[MAX_PATH], pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    PathJoin(p, MAX_PATH, dir, L"index.html");
    if (FileExists(p)) { lstrcpynW(out, dir, MAX_PATH); return TRUE; }
    PathJoin(pat, MAX_PATH, dir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        PathJoin(out, MAX_PATH, dir, fd.cFileName);
        PathJoin(p, MAX_PATH, out, L"index.html");
        if (FileExists(p)) { FindClose(h); return TRUE; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return FALSE;
}

static BOOL InstallWebUI(WebUIJob *j)
{
    wchar_t zip[MAX_PATH], tmp[MAX_PATH], old[MAX_PATH], root[MAX_PATH], sys[MAX_PATH], cmd[4 * MAX_PATH];
    wchar_t *msg = j->msg;
    int msgLen = ARRAYSIZE(j->msg);
    char *out = NULL;
    DWORD code = 1;
    HttpBuf b;
    BOOL ok;

    if (!DownloadUrl(j->url, j->ua, j->proxyPort, &b, msg, msgLen)) return FALSE;
    PathJoin(zip, MAX_PATH, j->dataDir, L"ui.zip.download");
    PathJoin(tmp, MAX_PATH, j->dataDir, L"ui.download");
    PathJoin(old, MAX_PATH, j->dataDir, L"ui.old");
    ok = WriteWholeFile(zip, b.data, b.size, msg, msgLen);
    HttpBuf_Free(&b);
    if (!ok) return FALSE;

    RemoveTree(tmp);
    CreateDirectoryW(tmp, NULL);
    /* tar.exe (bsdtar) ships with Windows 10 1803+ and reads zip archives */
    GetSystemDirectoryW(sys, MAX_PATH);
    Fmt(cmd, ARRAYSIZE(cmd), L"\"%ls\\tar.exe\" -xf \"%ls\" -C \"%ls\"", sys, zip, tmp);
    ok = Run_Capture(cmd, j->dataDir, j->hJob, 120000, &code, &out, msg, msgLen);
    DeleteFileW(zip);
    if (ok && code != 0) {
        ExtractCoreError(out, msg, msgLen);
        if (!msg[0]) Fmt(msg, msgLen, L"tar exit code %lu", code);
        ok = FALSE;
    }
    free(out);
    if (ok && !FindIndexRoot(tmp, root)) {
        lstrcpynW(msg, T(S_WEBUI_NO_INDEX), msgLen);
        ok = FALSE;
    }
    if (ok) {
        RemoveTree(old);
        if (DirExists(j->uiDir) && !MoveFileExW(j->uiDir, old, 0)) {
            FormatWinErr(msg, msgLen, GetLastError(), NULL);
            ok = FALSE;
        } else if (!MoveFileExW(root, j->uiDir, 0)) {
            FormatWinErr(msg, msgLen, GetLastError(), NULL);
            MoveFileExW(old, j->uiDir, 0);
            ok = FALSE;
        }
        RemoveTree(old);
    }
    RemoveTree(tmp);
    return ok;
}

static DWORD WINAPI WebUIThread(LPVOID param)
{
    WebUIJob *j = (WebUIJob *)param;
    j->ok = InstallWebUI(j);
    if (!PostMessageW(g_hwnd, WM_APP_WEBUI_DONE, 0, (LPARAM)j)) free(j);
    return 0;
}

static void StartWebUIDownload(BOOL enableAfter)
{
    WebUIJob *j;
    HANDLE t;
    if (g_webuiBusy) return;
    j = (WebUIJob *)calloc(1, sizeof *j);
    if (!j) return;
    {
        wchar_t url[2048];
        IniGet(L"WebUIUrl", DEFAULT_WEBUI, url, ARRAYSIZE(url));
        if (!url[0]) lstrcpynW(url, DEFAULT_WEBUI, ARRAYSIZE(url));
        GitHubUrl(url, j->url, ARRAYSIZE(j->url));
    }
    UserAgent(j->ua, ARRAYSIZE(j->ua));
    lstrcpynW(j->dataDir, g_dataDir, MAX_PATH);
    lstrcpynW(j->uiDir, g_uiDir, MAX_PATH);
    j->proxyPort = g_coreRunning ? ProxyPort(&g_running) : 0;
    j->hJob = g_job;
    j->enableAfter = enableAfter;
    t = CreateThread(NULL, 0, WebUIThread, j, 0, NULL);
    if (!t) { free(j); return; }
    CloseHandle(t);
    g_webuiBusy = TRUE;
    Notify(T(S_DASHBOARD), T(S_WEBUI_DOWNLOADING), FALSE);
}

static void EnableWebUI(void)
{
    IniSet(L"WebUI", L"1");
    if (g_coreRunning) RestartCoreIfRunning();
    else if (!g_userStopped) StartCore(FALSE);
    if (g_coreRunning) SetTimer(g_hwnd, TIMER_OPEN_UI, 1500, NULL);
}

static void ToggleWebUI(void)
{
    wchar_t exe[MAX_PATH];
    if (IniGetInt(L"WebUI", 0)) {
        IniSet(L"WebUI", L"0");
        RestartCoreIfRunning();
        return;
    }
    if (FindCore(exe) && !GetCaps(exe)->extUI) {
        Notify(T(S_DASHBOARD), T(S_WEBUI_OLD_CORE), TRUE);
        return;
    }
    if (WebUIInstalled()) EnableWebUI();
    else StartWebUIDownload(TRUE);
}

static void OnWebUIDone(WebUIJob *j)
{
    g_webuiBusy = FALSE;
    if (j->ok) {
        Notify(T(S_DASHBOARD), T(S_WEBUI_READY), FALSE);
        if (j->enableAfter) EnableWebUI();
    } else {
        Notify(T(S_WEBUI_FAILED), j->msg, TRUE);
    }
    free(j);
}

/* ------------------------------------------------------------------------ add-subscription dialog */

static void HostFromUrl(const wchar_t *url, wchar_t *out, size_t n)
{
    const wchar_t *s = wcsstr(url, L"://");
    size_t o = 0;
    s = s ? s + 3 : url;
    while (*s && *s != L'/' && *s != L'?' && *s != L':' && *s != L'#' && o + 1 < n) out[o++] = *s++;
    out[o] = 0;
}

static void SanitizeName(wchar_t *s)
{
    for (; *s; s++)
        if (*s < 32 || wcschr(L"\\/:*?\"<>|=;[]", *s)) *s = L'_';
}

static INT_PTR CALLBACK AddSubDlgProc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    AddSubData *data = (AddSubData *)GetWindowLongPtrW(d, DWLP_USER);
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(d, DWLP_USER, lp);
        SetWindowTextW(d, T(S_DLG_TITLE));
        SetDlgItemTextW(d, IDC_LBL_NAME, T(S_DLG_NAME));
        SetDlgItemTextW(d, IDC_LBL_URL, T(S_DLG_URL));
        SetDlgItemTextW(d, IDC_HINT, T(S_DLG_HINT));
        SetDlgItemTextW(d, IDOK, T(S_BTN_OK));
        SetDlgItemTextW(d, IDCANCEL, T(S_BTN_CANCEL));
        if (OpenClipboard(d)) {   /* prefill a URL from the clipboard */
            HANDLE h = GetClipboardData(CF_UNICODETEXT);
            const wchar_t *txt = h ? (const wchar_t *)GlobalLock(h) : NULL;
            if (txt) {
                wchar_t buf[4096];
                lstrcpynW(buf, txt, ARRAYSIZE(buf));
                TrimW(buf);
                if (!_wcsnicmp(buf, L"http://", 7) || !_wcsnicmp(buf, L"https://", 8))
                    SetDlgItemTextW(d, IDC_URL, buf);
                GlobalUnlock(h);
            }
            CloseClipboard();
        }
        SetForegroundWindow(d);
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) {
            wchar_t name[MAX_PATH - 8];
            GetDlgItemTextW(d, IDC_URL, data->url, ARRAYSIZE(data->url));
            TrimW(data->url);
            if (_wcsnicmp(data->url, L"http://", 7) && _wcsnicmp(data->url, L"https://", 8)) {
                MessageBoxW(d, T(S_ERR_INPUT), T(S_DLG_TITLE), MB_ICONWARNING);
                return TRUE;
            }
            GetDlgItemTextW(d, IDC_NAME, name, ARRAYSIZE(name));
            TrimW(name);
            if (!name[0]) HostFromUrl(data->url, name, ARRAYSIZE(name));
            SanitizeName(name);
            if (!name[0]) lstrcpynW(name, L"subscription", ARRAYSIZE(name));
            if (EndsWithI(name, L".yaml") || EndsWithI(name, L".yml"))
                lstrcpynW(data->file, name, MAX_PATH);
            else
                Fmt(data->file, MAX_PATH, L"%ls.yaml", name);
            EndDialog(d, IDOK);
            return TRUE;
        }
        if (LOWORD(wp) == IDCANCEL) {
            EndDialog(d, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static void AddSubscription(void)
{
    AddSubData *d;
    if (g_inDialog) return;
    d = (AddSubData *)calloc(1, sizeof *d);
    if (!d) return;
    g_inDialog = TRUE;
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_ADDSUB), g_hwnd, AddSubDlgProc, (LPARAM)d) == IDOK) {
        FailRec *f;
        WritePrivateProfileStringW(L"Subscriptions", d->file, d->url, g_ini);
        WritePrivateProfileStringW(L"Updated", d->file, NULL, g_ini);
        if ((f = FindFail(d->file, FALSE))) f->name[0] = 0;
        lstrcpynW(g_activateAfterUpdate, d->file, MAX_PATH);
        CheckUpdates(TRUE, d->file);
    }
    g_inDialog = FALSE;
    free(d);
}

/* ------------------------------------------------------------------------ dashboard */

static void UrlEncode(const wchar_t *s, wchar_t *out, size_t n)
{
    char *u = WideToUtf8(s);
    const unsigned char *p;
    size_t o = 0;
    out[0] = 0;
    if (!u) return;
    for (p = (const unsigned char *)u; *p && o + 4 < n; p++) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
            *p == '-' || *p == '_' || *p == '.' || *p == '~') {
            out[o++] = *p;
        } else {
            Fmt(out + o, 4, L"%%%02X", *p);
            o += 3;
        }
    }
    out[o] = 0;
    free(u);
}

static void ExpandUrl(const wchar_t *tpl, const wchar_t *host, int port, const wchar_t *secret,
                      wchar_t *url, size_t n)
{
    size_t len = 0;
    wchar_t tmp[768];
    url[0] = 0;
    while (*tpl) {
        if (!wcsncmp(tpl, L"{host}", 6)) {
            Append(url, n, &len, host[0] ? host : L"127.0.0.1");
            tpl += 6;
        } else if (!wcsncmp(tpl, L"{port}", 6)) {
            Fmt(tmp, ARRAYSIZE(tmp), L"%d", port);
            Append(url, n, &len, tmp);
            tpl += 6;
        } else if (!wcsncmp(tpl, L"{secret}", 8)) {
            UrlEncode(secret, tmp, ARRAYSIZE(tmp));
            Append(url, n, &len, tmp);
            tpl += 8;
        } else {
            wchar_t c[2] = { *tpl++, 0 };
            Append(url, n, &len, c);
        }
    }
}

static void OpenDashboard(void)
{
    wchar_t tpl[2048], url[4096], path[MAX_PATH], host[256], secret[256];
    int port;
    BOOL served;

    if (g_coreRunning) {
        lstrcpynW(host, g_ctrlHost, ARRAYSIZE(host));
        lstrcpynW(secret, g_ctrlSecret, ARRAYSIZE(secret));
        port = g_ctrlPort;
        served = g_uiServed;
    } else {
        ConfigInfo ci;
        ProfilePath(path);
        ParseConfig(path, &ci);
        lstrcpynW(host, ci.ctrlHost, ARRAYSIZE(host));
        lstrcpynW(secret, ci.secret, ARRAYSIZE(secret));
        port = ci.ctrlPort;
        served = ci.ctrlPort > 0 && ci.hasUI;
    }
    if (wcschr(host, L':')) {   /* IPv6 literal */
        wchar_t h[260];
        Fmt(h, ARRAYSIZE(h), L"[%ls]", host);
        lstrcpynW(host, h, ARRAYSIZE(host));
    }

    IniGet(L"Dashboard", L"", tpl, ARRAYSIZE(tpl));
    if (!tpl[0]) {
        if (served && IniGetInt(L"WebUI", 0)) lstrcpynW(tpl, WEBUI_OPEN_TPL, ARRAYSIZE(tpl));
        else if (served)                       lstrcpynW(tpl, L"http://{host}:{port}/ui/", ARRAYSIZE(tpl));
        else {
            Notify(T(S_DASHBOARD), T(S_NO_UI), TRUE);
            return;
        }
    }
    ExpandUrl(tpl, host, port, secret, url, ARRAYSIZE(url));
    if (_wcsnicmp(url, L"http://", 7) && _wcsnicmp(url, L"https://", 8)) return;
    ShellExecuteW(NULL, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}

/* ------------------------------------------------------------------------ autostart */

static BOOL IsAutostart(void)
{
    wchar_t v[MAX_PATH * 2], want[MAX_PATH + 4];
    DWORD cb = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, v, &cb) != ERROR_SUCCESS)
        return FALSE;
    Fmt(want, ARRAYSIZE(want), L"\"%ls\"", g_exePath);
    return !_wcsicmp(v, want);
}

static void SetAutostart(BOOL on)
{
    if (on) {
        wchar_t v[MAX_PATH + 4];
        Fmt(v, ARRAYSIZE(v), L"\"%ls\"", g_exePath);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, v,
                        (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
    }
}

/* ------------------------------------------------------------------------ menu */

static void Shutdown(void)
{
    static BOOL done;
    if (done) return;
    done = TRUE;
    StopCore();
    if (g_proxyApplied) {
        SysProxy_Set(0);
        g_proxyApplied = 0;
    }
    TrayRemove();
}

static void OnCommand(UINT id)
{
    wchar_t path[MAX_PATH];
    switch (id) {
    case ID_SYSPROXY:
        g_sysProxyWanted = !g_sysProxyWanted;
        IniSet(L"SystemProxy", g_sysProxyWanted ? L"1" : L"0");
        g_noPortWarned = FALSE;
        SyncSystemProxy();
        UpdateTray();
        break;
    case ID_DASHBOARD:
        OpenDashboard();
        break;
    case ID_WEBUI_ENABLE:
        ToggleWebUI();
        break;
    case ID_WEBUI_UPDATE:
        StartWebUIDownload(FALSE);
        break;
    case ID_UPDATE_SUBS:
        CheckUpdates(TRUE, NULL);
        break;
    case ID_ADD_SUB:
        AddSubscription();
        break;
    case ID_EDIT_PROFILE:
        ProfilePath(path);
        if (FileExists(path)) EditFile(path);
        break;
    case ID_OPEN_DIR:
        ShellExecuteW(NULL, L"open", g_profilesDir, NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_OPEN_DATA:
        ShellExecuteW(NULL, L"open", g_dataDir, NULL, NULL, SW_SHOWNORMAL);
        break;
    case ID_UPDATE_CORE:
        StartCoreDownload(TRUE);
        break;
    case ID_START:
    case ID_RESTART:
        g_userStopped = FALSE;
        g_coreDlFailTick = 0;   /* an explicit start may retry a failed core download right away */
        StopCore();
        StartCore(FALSE);
        SyncSystemProxy();
        UpdateTray();
        break;
    case ID_STOP:
        g_userStopped = TRUE;
        StopCore();
        SyncSystemProxy();
        UpdateTray();
        break;
    case ID_LOG:
        if (FileExists(g_logPath)) EditFile(g_logPath);
        else Notify(APP_TITLE, T(S_NO_LOG), FALSE);
        break;
    case ID_SETTINGS:
        EditFile(g_ini);
        break;
    case ID_AUTOSTART:
        SetAutostart(!IsAutostart());
        break;
    case ID_EXIT:
        DestroyWindow(g_hwnd);
        break;
    default:
        if (id >= ID_PROFILE_BASE && id < ID_PROFILE_BASE + MAX_PROFILES) {
            const wchar_t *name = g_menuProfiles[id - ID_PROFILE_BASE];
            if (_wcsicmp(name, g_profile) || !g_coreRunning) SelectProfile(name);
        }
        break;
    }
}

static void ShowMenu(void)
{
    HMENU m = CreatePopupMenu(), pm = CreatePopupMenu(), dm = CreatePopupMenu();
    wchar_t buf[MAX_PATH + 64], text[2 * MAX_PATH + 128];
    int n, i, checked = -1;
    BOOL webui = IniGetInt(L"WebUI", 0) != 0;
    POINT pt;
    UINT cmd;

    Fmt(buf, ARRAYSIZE(buf), L"%ls  \x00B7  %ls", g_coreRunning ? T(S_RUNNING) : T(S_STOPPED),
        g_profile[0] ? g_profile : L"-");
    MenuText(buf, text, ARRAYSIZE(text));
    AppendMenuW(m, MF_STRING | MF_GRAYED, ID_STATUS, text);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_sysProxyWanted ? MF_CHECKED : 0), ID_SYSPROXY, T(S_SYSPROXY));

    AppendMenuW(dm, MF_STRING, ID_DASHBOARD, T(S_OPEN_DASHBOARD));
    AppendMenuW(dm, MF_SEPARATOR, 0, NULL);
    if (g_webuiBusy) {
        AppendMenuW(dm, MF_STRING | MF_GRAYED, 0, T(S_WEBUI_DOWNLOADING));
    } else {
        AppendMenuW(dm, MF_STRING | (webui ? MF_CHECKED : 0), ID_WEBUI_ENABLE, T(S_WEBUI_ENABLE));
        if (WebUIInstalled()) AppendMenuW(dm, MF_STRING, ID_WEBUI_UPDATE, T(S_WEBUI_UPDATE));
    }
    SetMenuDefaultItem(dm, ID_DASHBOARD, FALSE);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)dm, T(S_DASHBOARD));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);

    n = ListProfiles();
    for (i = 0; i < n; i++) {
        MenuText(g_menuProfiles[i], text, ARRAYSIZE(text));
        AppendMenuW(pm, MF_STRING, ID_PROFILE_BASE + i, text);
        if (!_wcsicmp(g_menuProfiles[i], g_profile)) checked = i;
    }
    if (!n) AppendMenuW(pm, MF_STRING | MF_GRAYED, 0, T(S_NO_PROFILES));
    else if (checked >= 0)
        CheckMenuRadioItem(pm, ID_PROFILE_BASE, ID_PROFILE_BASE + n - 1, ID_PROFILE_BASE + checked, MF_BYCOMMAND);
    AppendMenuW(pm, MF_SEPARATOR, 0, NULL);
    AppendMenuW(pm, MF_STRING | (g_updateBusy ? MF_GRAYED : 0), ID_UPDATE_SUBS,
                g_updateBusy ? T(S_UPDATING) : T(S_UPDATE_SUBS));
    AppendMenuW(pm, MF_STRING, ID_ADD_SUB, T(S_ADD_SUB));
    AppendMenuW(pm, MF_STRING | (g_profile[0] ? 0 : MF_GRAYED), ID_EDIT_PROFILE, T(S_EDIT_PROFILE));
    AppendMenuW(pm, MF_STRING, ID_OPEN_DIR, T(S_OPEN_DIR));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)pm, T(S_PROFILES));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);

    if (g_coreRunning) {
        AppendMenuW(m, MF_STRING, ID_RESTART, T(S_RESTART));
        AppendMenuW(m, MF_STRING, ID_STOP, T(S_STOP));
    } else {
        AppendMenuW(m, MF_STRING, ID_START, T(S_START));
    }
    AppendMenuW(m, MF_STRING | (g_coreDlBusy ? MF_GRAYED : 0), ID_UPDATE_CORE,
                g_coreDlBusy ? T(S_CORE_DOWNLOADING) : T(S_UPDATE_CORE));
    AppendMenuW(m, MF_STRING, ID_LOG, T(S_LOG));
    AppendMenuW(m, MF_STRING, ID_SETTINGS, T(S_SETTINGS));
    AppendMenuW(m, MF_STRING, ID_OPEN_DATA, T(S_OPEN_DATA));
    AppendMenuW(m, MF_STRING | (IsAutostart() ? MF_CHECKED : 0), ID_AUTOSTART, T(S_AUTOSTART));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ID_EXIT, T(S_EXIT));

    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    cmd = (UINT)TrackPopupMenuEx(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, g_hwnd, NULL);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd) OnCommand(cmd);
}

/* ------------------------------------------------------------------------ window */

static DWORD WINAPI WatchThread(LPVOID param)
{
    HANDLE h = FindFirstChangeNotificationW(g_profilesDir, FALSE,
                                            FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
    (void)param;
    if (h == INVALID_HANDLE_VALUE) return 0;
    while (WaitForSingleObject(h, INFINITE) == WAIT_OBJECT_0) {
        PostMessageW(g_hwnd, WM_APP_DIR_CHANGED, 0, 0);
        if (!FindNextChangeNotification(h)) break;
    }
    FindCloseChangeNotification(h);
    return 0;
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == g_msgTaskbarCreated && msg) {
        g_trayAdded = FALSE;
        if (!TrayAdd()) SetTimer(h, TIMER_TRAY, 2000, NULL);
        return 0;
    }
    switch (msg) {
    case WM_APP_TRAY:
        if (lp == WM_LBUTTONUP || lp == WM_RBUTTONUP) ShowMenu();
        return 0;
    case WM_TIMER:
        if (wp == TIMER_UPDATE) {
            SetTimer(h, TIMER_UPDATE, UPDATE_CHECK_MS, NULL);
            CheckUpdates(FALSE, NULL);
        } else if (wp == TIMER_DEBOUNCE) {
            wchar_t path[MAX_PATH];
            ULONGLONG mt;
            KillTimer(h, TIMER_DEBOUNCE);
            if (g_coreRunning && g_profile[0]) {
                ProfilePath(path);
                mt = FileMtime(path);
                if (mt && mt != g_profileMtime) ApplyProfile(FALSE);
            }
        } else if (wp == TIMER_TRAY) {
            if (TrayAdd()) KillTimer(h, TIMER_TRAY);
        } else if (wp == TIMER_OPEN_UI) {
            KillTimer(h, TIMER_OPEN_UI);
            OpenDashboard();
        }
        return 0;
    case WM_APP_CORE_EXIT:
        OnCoreExit((DWORD)wp);
        return 0;
    case WM_APP_APPLY_DONE:
        OnApplyDone((ApplyJob *)lp);
        return 0;
    case WM_APP_SUB_RESULT:
        OnSubResult((SubResult *)lp);
        return 0;
    case WM_APP_UPDATE_DONE:
        OnUpdateDone((int)wp, (int)lp);
        return 0;
    case WM_APP_WEBUI_DONE:
        OnWebUIDone((WebUIJob *)lp);
        return 0;
    case WM_APP_CORE_DL_DONE:
        OnCoreDownloadDone((CoreJob *)lp);
        return 0;
    case WM_APP_DIR_CHANGED:
        SetTimer(h, TIMER_DEBOUNCE, 800, NULL);
        return 0;
    case WM_APP_ALREADY:
        Notify(APP_TITLE, T(S_ALREADY_RUNNING), FALSE);
        return 0;
    case WM_APP_QUIT:
        DestroyWindow(h);
        return 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC) SetTimer(h, TIMER_UPDATE, 15000, NULL);
        return TRUE;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_ENDSESSION:
        if (wp) Shutdown();
        return 0;
    case WM_DESTROY:
        Shutdown();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void EnsureIni(void)
{
    const wchar_t *t = g_zh ? kIniZh : kIniEn;
    WORD bom = 0xFEFF;
    DWORD wr;
    HANDLE h;
    if (FileExists(g_ini)) return;
    /* UTF-16 LE with BOM so the Win32 profile APIs keep non-ASCII names intact */
    h = CreateFileW(g_ini, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, &bom, sizeof bom, &wr, NULL);
    WriteFile(h, t, (DWORD)(wcslen(t) * sizeof(wchar_t)), &wr, NULL);
    CloseHandle(h);
}

/* Portable when a "portable" marker (or a ClashMini.ini) sits next to the exe;
 * otherwise data lives in %LOCALAPPDATA%\ClashMiniReloaded, so an installed copy works from Program Files. */
static void InitPaths(void)
{
    wchar_t *slash, p[MAX_PATH], base[MAX_PATH];
    DWORD n;

    GetModuleFileNameW(NULL, g_exePath, MAX_PATH);
    lstrcpynW(g_exeDir, g_exePath, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) {
        lstrcpynW(g_selfName, slash + 1, MAX_PATH);
        *slash = 0;
    }
    PathJoin(p, MAX_PATH, g_exeDir, L"portable");
    g_portable = FileExists(p);
    PathJoin(p, MAX_PATH, g_exeDir, L"ClashMini.ini");
    g_portable = g_portable || FileExists(p);

    n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (g_portable || !n || n >= MAX_PATH) {
        lstrcpynW(g_dataDir, g_exeDir, MAX_PATH);
    } else {
        PathJoin(g_dataDir, MAX_PATH, base, L"ClashMiniReloaded");
        CreateDirectoryW(g_dataDir, NULL);
    }
    PathJoin(g_ini, MAX_PATH, g_dataDir, L"ClashMini.ini");
    PathJoin(g_profilesDir, MAX_PATH, g_dataDir, L"profiles");
    PathJoin(g_uiDir, MAX_PATH, g_dataDir, L"ui");
    PathJoin(p, MAX_PATH, g_dataDir, L"logs");
    CreateDirectoryW(p, NULL);
    PathJoin(g_logPath, MAX_PATH, p, L"core.log");
    PathJoin(p, MAX_PATH, g_dataDir, L"core");
    CreateDirectoryW(p, NULL);
    CreateDirectoryW(g_profilesDir, NULL);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR cmdLine, int show)
{
    WNDCLASSEXW wc;
    MSG msg;
    HANDLE mutex, t;
    wchar_t path[MAX_PATH];
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    WSADATA wsa;
    BOOL wantExit = cmdLine && wcsstr(cmdLine, L"--exit") != NULL;
    (void)hPrev; (void)show;

    g_inst = hInst;
    g_zh = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    g_str = g_zh ? kStrZh : kStrEn;

    mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(WND_CLASS, NULL);
        if (wantExit) {
            /* used by the installer: let the running copy shut down cleanly (proxy off, core stopped) */
            int i;
            if (other) PostMessageW(other, WM_APP_QUIT, 0, 0);
            for (i = 0; i < 100 && FindWindowW(WND_CLASS, NULL); i++) Sleep(100);
        } else if (other) {
            PostMessageW(other, WM_APP_ALREADY, 0, 0);
        }
        return 0;
    }
    if (wantExit) return 0;

    InitPaths();
    SetCurrentDirectoryW(g_dataDir);
    EnsureIni();
    WSAStartup(MAKEWORD(2, 2), &wsa);

    GetPrivateProfileStringW(L"General", L"Profile", L"", g_profile, MAX_PATH, g_ini);
    TrimW(g_profile);
    g_sysProxyWanted = IniGetInt(L"SystemProxy", 0) != 0;
    EnsureProfileSelected();

    /* the core (and any `core -t`) dies with us, even if we crash */
    g_job = CreateJobObjectW(NULL, NULL);
    if (g_job) {
        ZeroMemory(&li, sizeof li);
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }

    g_icons[0] = MakeIcon(0x9AA0A6);
    g_icons[1] = MakeIcon(0x2F80ED);
    g_icons[2] = MakeIcon(0x1E9E5A);

    ZeroMemory(&wc, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = WND_CLASS;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP));
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(0, WND_CLASS, APP_TITLE, WS_OVERLAPPED, 0, 0, 0, 0, NULL, NULL, hInst, NULL);
    if (!g_hwnd) return 1;

    /* let a non-elevated installer / second instance reach us when we run elevated (TUN) */
    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_hwnd, g_msgTaskbarCreated, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_hwnd, WM_APP_QUIT, MSGFLT_ALLOW, NULL);
    ChangeWindowMessageFilterEx(g_hwnd, WM_APP_ALREADY, MSGFLT_ALLOW, NULL);
    if (!TrayAdd()) SetTimer(g_hwnd, TIMER_TRAY, 2000, NULL);  /* explorer may not be up yet at logon */

    ProfilePath(path);
    if (g_profile[0] && FileExists(path)) {
        StartCore(FALSE);
    } else {
        if (!g_profile[0] || !IsSubscription(g_profile)) Notify(APP_TITLE, T(S_ERR_NO_PROFILE), FALSE);
        /* no profile yet: still fetch the core now, so it is ready once a profile arrives */
        IniGet(L"Core", L"", path, MAX_PATH);
        if (!path[0] && IniGetInt(L"CoreAutoDownload", 1) && !FindCore(path)) StartCoreDownload(FALSE);
    }
    /* otherwise the selected subscription hasn't been downloaded yet; the update below starts the core */

    t = CreateThread(NULL, 0, WatchThread, NULL, 0, NULL);
    if (t) CloseHandle(t);
    SetTimer(g_hwnd, TIMER_UPDATE, 3000, NULL);

    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (mutex) CloseHandle(mutex);
    WSACleanup();
    return 0;
}
