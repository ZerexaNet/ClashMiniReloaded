/*
 * Clash Mini Reloaded — a tiny tray launcher for the Clash (mihomo) core.
 *
 * It starts the core with your config file as-is, keeps subscriptions up to
 * date, reloads the core when the active config changes, and can point the
 * Windows system proxy at it. Everything else belongs in the config file and
 * in whatever web dashboard you configure there.
 */
#include "common.h"
#include <shellapi.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "resource.h"

#define WND_CLASS        L"ClashMiniReloadedWnd"
#define MUTEX_NAME       L"Local\\ClashMiniReloaded"
#define RUN_KEY          L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE        L"ClashMiniReloaded"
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
};

enum { TIMER_UPDATE = 1, TIMER_DEBOUNCE, TIMER_TRAY };

enum {
    ID_STATUS = 100, ID_SYSPROXY, ID_DASHBOARD, ID_UPDATE_SUBS, ID_ADD_SUB, ID_EDIT_PROFILE,
    ID_OPEN_DIR, ID_START, ID_RESTART, ID_STOP, ID_LOG, ID_SETTINGS, ID_AUTOSTART, ID_EXIT,
    ID_PROFILE_BASE = 1000,
};

/* ------------------------------------------------------------------------ strings */

enum {
    S_RUNNING, S_STOPPED, S_SYSPROXY, S_DASHBOARD, S_PROFILES, S_NO_PROFILES, S_UPDATE_SUBS,
    S_UPDATING, S_ADD_SUB, S_EDIT_PROFILE, S_OPEN_DIR, S_START, S_RESTART, S_STOP, S_LOG,
    S_SETTINGS, S_AUTOSTART, S_EXIT, S_ERROR, S_ERR_NO_CORE, S_ERR_NO_PROFILE,
    S_ERR_PROFILE_MISSING, S_ERR_START, S_CORE_EXITED, S_APPLIED, S_APPLY_FAILED, S_NO_PORT,
    S_NO_UI, S_SUB_FAILED, S_SUB_DONE, S_SUB_DONE_FMT, S_SUB_BUSY, S_NO_SUBS, S_NOT_CLASH,
    S_ALREADY_RUNNING, S_NO_LOG, S_DLG_TITLE, S_DLG_NAME, S_DLG_URL, S_DLG_HINT, S_BTN_OK,
    S_BTN_CANCEL, S_ERR_INPUT, S_COUNT
};

static const wchar_t *const kStrZh[S_COUNT] = {
    [S_RUNNING] = L"内核运行中",
    [S_STOPPED] = L"内核已停止",
    [S_SYSPROXY] = L"系统代理",
    [S_DASHBOARD] = L"打开控制面板",
    [S_PROFILES] = L"配置",
    [S_NO_PROFILES] = L"(没有配置文件)",
    [S_UPDATE_SUBS] = L"立即更新订阅",
    [S_UPDATING] = L"正在更新订阅…",
    [S_ADD_SUB] = L"添加订阅…",
    [S_EDIT_PROFILE] = L"编辑当前配置",
    [S_OPEN_DIR] = L"打开配置目录",
    [S_START] = L"启动内核",
    [S_RESTART] = L"重启内核",
    [S_STOP] = L"停止内核",
    [S_LOG] = L"查看内核日志",
    [S_SETTINGS] = L"编辑设置",
    [S_AUTOSTART] = L"开机启动",
    [S_EXIT] = L"退出",
    [S_ERROR] = L"出错了",
    [S_ERR_NO_CORE] = L"找不到 Clash 内核。请把 mihomo.exe 放到程序目录或 core 子目录，或在设置里指定 Core。",
    [S_ERR_NO_PROFILE] = L"没有可用的配置。请添加订阅，或把 YAML 配置放进 profiles 目录。",
    [S_ERR_PROFILE_MISSING] = L"配置文件不存在：%ls",
    [S_ERR_START] = L"内核启动失败",
    [S_CORE_EXITED] = L"内核已退出 (代码 %lu)",
    [S_APPLIED] = L"已加载配置",
    [S_APPLY_FAILED] = L"配置未能加载",
    [S_NO_PORT] = L"当前配置没有 mixed-port 或 port，无法设置系统代理。",
    [S_NO_UI] = L"当前配置没有 external-controller / external-ui。请在配置里设置，或在设置里填写 Dashboard。",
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
};

static const wchar_t *const kStrEn[S_COUNT] = {
    [S_RUNNING] = L"Core running",
    [S_STOPPED] = L"Core stopped",
    [S_SYSPROXY] = L"System Proxy",
    [S_DASHBOARD] = L"Open Dashboard",
    [S_PROFILES] = L"Profiles",
    [S_NO_PROFILES] = L"(no profiles)",
    [S_UPDATE_SUBS] = L"Update Subscriptions Now",
    [S_UPDATING] = L"Updating subscriptions…",
    [S_ADD_SUB] = L"Add Subscription…",
    [S_EDIT_PROFILE] = L"Edit Current Profile",
    [S_OPEN_DIR] = L"Open Profiles Folder",
    [S_START] = L"Start Core",
    [S_RESTART] = L"Restart Core",
    [S_STOP] = L"Stop Core",
    [S_LOG] = L"View Core Log",
    [S_SETTINGS] = L"Edit Settings",
    [S_AUTOSTART] = L"Start with Windows",
    [S_EXIT] = L"Exit",
    [S_ERROR] = L"Error",
    [S_ERR_NO_CORE] = L"Clash core not found. Put mihomo.exe next to this program or in the core folder, or set Core in the settings.",
    [S_ERR_NO_PROFILE] = L"No profile. Add a subscription or drop a YAML config into the profiles folder.",
    [S_ERR_PROFILE_MISSING] = L"Profile not found: %ls",
    [S_ERR_START] = L"Failed to start the core",
    [S_CORE_EXITED] = L"Core exited (code %lu)",
    [S_APPLIED] = L"Profile loaded",
    [S_APPLY_FAILED] = L"Profile not loaded",
    [S_NO_PORT] = L"The profile has no mixed-port or port, so the system proxy cannot be set.",
    [S_NO_UI] = L"The profile has no external-controller / external-ui. Set them in the profile, or set Dashboard in the settings.",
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
};

static const wchar_t kIniZh[] =
    L"; Clash Mini Reloaded 设置。修改后无需重启，下次用到时生效。\r\n"
    L"[General]\r\n"
    L"; 当前配置 (profiles 目录中的文件名)\r\n"
    L"Profile=\r\n"
    L"; 内核路径，留空则在程序目录和 core 目录中查找 mihomo*.exe / clash*.exe\r\n"
    L"Core=\r\n"
    L"; 系统代理：1 开，0 关\r\n"
    L"SystemProxy=0\r\n"
    L"; 订阅自动更新间隔 (小时)，0 表示不自动更新\r\n"
    L"UpdateInterval=12\r\n"
    L"; 下载订阅时使用的 User-Agent\r\n"
    L"UserAgent=clash.meta\r\n"
    L"; 控制面板地址。留空则打开配置中 external-controller 提供的 external-ui (http://地址/ui/)。\r\n"
    L"; 可用占位符 {host} {port} {secret}，例如：\r\n"
    L"; Dashboard=https://metacubex.github.io/metacubexd/#/setup?hostname={host}&port={port}&secret={secret}\r\n"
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
    L"; Path to the core. Empty: look for mihomo*.exe / clash*.exe next to this program or in core\\\r\n"
    L"Core=\r\n"
    L"; System proxy: 1 on, 0 off\r\n"
    L"SystemProxy=0\r\n"
    L"; Subscription auto-update interval in hours, 0 disables\r\n"
    L"UpdateInterval=12\r\n"
    L"; User-Agent used to download subscriptions\r\n"
    L"UserAgent=clash.meta\r\n"
    L"; Dashboard URL. Empty: open the external-ui served by external-controller (http://host:port/ui/).\r\n"
    L"; Placeholders {host} {port} {secret} are filled in, e.g.\r\n"
    L"; Dashboard=https://metacubex.github.io/metacubexd/#/setup?hostname={host}&port={port}&secret={secret}\r\n"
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
    wchar_t core[MAX_PATH], home[MAX_PATH], config[MAX_PATH];
    wchar_t host[256], secret[256];
    int port;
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

static wchar_t g_exePath[MAX_PATH], g_selfName[MAX_PATH], g_appDir[MAX_PATH];
static wchar_t g_ini[MAX_PATH], g_profilesDir[MAX_PATH], g_logPath[MAX_PATH];
static wchar_t g_profile[MAX_PATH];
static BOOL g_sysProxyWanted;

static HANDLE g_job;
static HANDLE g_coreProc, g_coreWait;
static DWORD g_coreGen;
static BOOL g_coreRunning, g_userStopped;
static wchar_t g_coreExe[MAX_PATH];
static ConfigInfo g_running;        /* parsed from the config the core is running */
static int g_proxyApplied;          /* port we pointed the system proxy at, 0 = none */
static BOOL g_noPortWarned;
static ULONGLONG g_profileMtime;

static BOOL g_applyBusy, g_applyPending;
static BOOL g_updateBusy, g_updateManual;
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
    Fmt(nid->szTip, ARRAYSIZE(nid->szTip), L"%ls\n%ls\n%ls", APP_TITLE,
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
    wchar_t cfg[MAX_PATH], dirs[2][MAX_PATH], pat[MAX_PATH];
    int d, p;

    IniGet(L"Core", L"", cfg, MAX_PATH);
    if (cfg[0]) {
        if (cfg[0] == L'\\' || (cfg[0] && cfg[1] == L':')) lstrcpynW(out, cfg, MAX_PATH);
        else PathJoin(out, MAX_PATH, g_appDir, cfg);
        return FileExists(out);
    }
    lstrcpynW(dirs[0], g_appDir, MAX_PATH);
    PathJoin(dirs[1], MAX_PATH, g_appDir, L"core");
    for (d = 0; d < 2; d++) {
        for (p = 0; p < 2; p++) {
            WIN32_FIND_DATAW fd;
            HANDLE h;
            PathJoin(pat, MAX_PATH, dirs[d], patterns[p]);
            h = FindFirstFileW(pat, &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                if (d == 0 && !_wcsicmp(fd.cFileName, g_selfName)) continue;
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

static VOID CALLBACK OnCoreExitCb(PVOID ctx, BOOLEAN timedOut)
{
    (void)timedOut;
    PostMessageW(g_hwnd, WM_APP_CORE_EXIT, (WPARAM)ctx, 0);
}

static BOOL StartCore(BOOL quiet)
{
    wchar_t path[MAX_PATH], err[512];

    if (g_coreProc) return TRUE;
    if (!FindCore(g_coreExe)) {
        if (!quiet) Notify(T(S_ERROR), T(S_ERR_NO_CORE), TRUE);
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
    if (!Core_Start(g_coreExe, g_appDir, path, g_logPath, g_job, &g_coreProc, err, ARRAYSIZE(err))) {
        g_coreProc = NULL;
        Notify(T(S_ERR_START), err, TRUE);
        return FALSE;
    }
    g_coreGen++;
    if (!RegisterWaitForSingleObject(&g_coreWait, g_coreProc, OnCoreExitCb, (PVOID)(ULONG_PTR)g_coreGen,
                                     INFINITE, WT_EXECUTEONLYONCE))
        g_coreWait = NULL;
    g_coreRunning = TRUE;
    ParseConfig(path, &g_running);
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

/* ------------------------------------------------------------------------ apply (test + hot reload) */

static DWORD WINAPI ApplyThread(LPVOID param)
{
    ApplyJob *j = (ApplyJob *)param;
    if (!Core_Test(j->core, j->home, j->config, j->hJob, j->msg, ARRAYSIZE(j->msg))) {
        j->result = APPLY_FAILED;
    } else if (j->port > 0) {
        int rc = Clash_Reload(j->host, j->port, j->secret, j->config, j->msg, ARRAYSIZE(j->msg));
        j->result = rc > 0 ? APPLY_RELOADED : rc == 0 ? APPLY_FAILED : APPLY_RESTART;
    } else {
        j->result = APPLY_RESTART;
    }
    if (!PostMessageW(g_hwnd, WM_APP_APPLY_DONE, 0, (LPARAM)j)) free(j);
    return 0;
}

/* Loads the selected profile into the core: validate with `core -t`, then hot reload through
 * the external-controller, or restart the core when there is no controller to talk to. */
static void ApplyProfile(BOOL startIfStopped)
{
    wchar_t path[MAX_PATH];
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
    lstrcpynW(j->core, g_coreExe, MAX_PATH);
    lstrcpynW(j->home, g_appDir, MAX_PATH);
    lstrcpynW(j->config, path, MAX_PATH);
    lstrcpynW(j->host, g_running.ctrlHost, ARRAYSIZE(j->host));
    lstrcpynW(j->secret, g_running.secret, ARRAYSIZE(j->secret));
    j->port = g_running.ctrlPort;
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
    wchar_t err[256] = L"", tmp[MAX_PATH], dst[MAX_PATH];
    BOOL got;
    HANDLE h;
    DWORD wr = 0;

    got = Http_Request(L"GET", it->url, NULL, NULL, NULL, 0, job->ua, &b, err, ARRAYSIZE(err));
    if ((!got || b.status != 200) && job->proxyPort > 0) {
        /* direct download failed: try again through the running core */
        wchar_t proxy[64], err2[256];
        HttpBuf b2;
        Fmt(proxy, ARRAYSIZE(proxy), L"127.0.0.1:%d", job->proxyPort);
        if (Http_Request(L"GET", it->url, proxy, NULL, NULL, 0, job->ua, &b2, err2, ARRAYSIZE(err2)) &&
            b2.status == 200) {
            if (got) HttpBuf_Free(&b);
            b = b2;
            got = TRUE;
        } else if (b2.data) {
            HttpBuf_Free(&b2);
        }
    }
    if (!got) { lstrcpynW(msg, err, msgLen); return FALSE; }
    if (b.status != 200) {
        Fmt(msg, msgLen, L"HTTP %lu", b.status);
        HttpBuf_Free(&b);
        return FALSE;
    }
    if (!strstr(b.data, "proxies:") && !strstr(b.data, "proxy-providers:")) {
        lstrcpynW(msg, T(S_NOT_CLASH), msgLen);
        HttpBuf_Free(&b);
        return FALSE;
    }

    PathJoin(dst, MAX_PATH, job->profilesDir, it->name);
    Fmt(tmp, MAX_PATH, L"%ls.download", dst);
    h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, b.data, b.size, &wr, NULL) || wr != b.size) {
        FormatWinErr(msg, msgLen, GetLastError(), NULL);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        DeleteFileW(tmp);
        HttpBuf_Free(&b);
        return FALSE;
    }
    CloseHandle(h);
    HttpBuf_Free(&b);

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

/* manual: update everything now. only: limit to one subscription file name. */
static void CheckUpdates(BOOL manual, const wchar_t *only)
{
    const DWORD secLen = 65536;
    wchar_t *sec, *p, ua[256];
    int hours, total = 0;
    ULONGLONG now = UnixNow();
    UpdateJob *job;
    HANDLE t;

    if (g_updateBusy) {
        if (manual) Notify(APP_TITLE, T(S_SUB_BUSY), FALSE);
        return;
    }
    hours = (int)GetPrivateProfileIntW(L"General", L"UpdateInterval", 12, g_ini);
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
    lstrcpynW(job->home, g_appDir, MAX_PATH);
    lstrcpynW(job->profilesDir, g_profilesDir, MAX_PATH);
    IniGet(L"UserAgent", DEFAULT_UA, ua, ARRAYSIZE(ua));
    lstrcpynW(job->ua, ua[0] ? ua : DEFAULT_UA, ARRAYSIZE(job->ua));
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

static void Append(wchar_t *out, size_t n, size_t *len, const wchar_t *s)
{
    while (*s && *len + 1 < n) out[(*len)++] = *s++;
    out[*len] = 0;
}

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

static void OpenDashboard(void)
{
    ConfigInfo ci;
    wchar_t tpl[2048], url[4096], path[MAX_PATH];

    if (g_coreRunning) {
        ci = g_running;
    } else {
        ProfilePath(path);
        ParseConfig(path, &ci);
    }
    IniGet(L"Dashboard", L"", tpl, ARRAYSIZE(tpl));

    if (tpl[0]) {
        const wchar_t *s = tpl;
        size_t len = 0;
        wchar_t tmp[768];
        url[0] = 0;
        while (*s) {
            if (!wcsncmp(s, L"{host}", 6)) {
                Append(url, ARRAYSIZE(url), &len, ci.ctrlHost[0] ? ci.ctrlHost : L"127.0.0.1");
                s += 6;
            } else if (!wcsncmp(s, L"{port}", 6)) {
                Fmt(tmp, ARRAYSIZE(tmp), L"%d", ci.ctrlPort);
                Append(url, ARRAYSIZE(url), &len, tmp);
                s += 6;
            } else if (!wcsncmp(s, L"{secret}", 8)) {
                UrlEncode(ci.secret, tmp, ARRAYSIZE(tmp));
                Append(url, ARRAYSIZE(url), &len, tmp);
                s += 8;
            } else {
                wchar_t c[2] = { *s++, 0 };
                Append(url, ARRAYSIZE(url), &len, c);
            }
        }
    } else if (ci.ctrlPort > 0 && ci.hasUI) {
        if (wcschr(ci.ctrlHost, L':')) Fmt(url, ARRAYSIZE(url), L"http://[%ls]:%d/ui/", ci.ctrlHost, ci.ctrlPort);
        else                           Fmt(url, ARRAYSIZE(url), L"http://%ls:%d/ui/", ci.ctrlHost, ci.ctrlPort);
    } else {
        Notify(T(S_DASHBOARD), T(S_NO_UI), TRUE);
        return;
    }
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
    case ID_START:
    case ID_RESTART:
        g_userStopped = FALSE;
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
    HMENU m = CreatePopupMenu(), pm = CreatePopupMenu();
    wchar_t buf[MAX_PATH + 64], text[2 * MAX_PATH + 128];
    int n, i, checked = -1;
    POINT pt;
    UINT cmd;

    Fmt(buf, ARRAYSIZE(buf), L"%ls  \x00B7  %ls", g_coreRunning ? T(S_RUNNING) : T(S_STOPPED),
        g_profile[0] ? g_profile : L"-");
    MenuText(buf, text, ARRAYSIZE(text));
    AppendMenuW(m, MF_STRING | MF_GRAYED, ID_STATUS, text);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_sysProxyWanted ? MF_CHECKED : 0), ID_SYSPROXY, T(S_SYSPROXY));
    AppendMenuW(m, MF_STRING, ID_DASHBOARD, T(S_DASHBOARD));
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
    AppendMenuW(m, MF_STRING, ID_LOG, T(S_LOG));
    AppendMenuW(m, MF_STRING, ID_SETTINGS, T(S_SETTINGS));
    AppendMenuW(m, MF_STRING | (IsAutostart() ? MF_CHECKED : 0), ID_AUTOSTART, T(S_AUTOSTART));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, ID_EXIT, T(S_EXIT));
    SetMenuDefaultItem(m, ID_DASHBOARD, FALSE);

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
    case WM_APP_DIR_CHANGED:
        SetTimer(h, TIMER_DEBOUNCE, 800, NULL);
        return 0;
    case WM_APP_ALREADY:
        Notify(APP_TITLE, T(S_ALREADY_RUNNING), FALSE);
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

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR cmdLine, int show)
{
    WNDCLASSEXW wc;
    MSG msg;
    HANDLE mutex, t;
    wchar_t *slash, path[MAX_PATH], dir[MAX_PATH];
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li;
    (void)hPrev; (void)cmdLine; (void)show;

    g_inst = hInst;
    g_zh = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE;
    g_str = g_zh ? kStrZh : kStrEn;

    mutex = CreateMutexW(NULL, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND other = FindWindowW(WND_CLASS, NULL);
        if (other) PostMessageW(other, WM_APP_ALREADY, 0, 0);
        return 0;
    }

    GetModuleFileNameW(NULL, g_exePath, MAX_PATH);
    lstrcpynW(g_appDir, g_exePath, MAX_PATH);
    slash = wcsrchr(g_appDir, L'\\');
    if (slash) {
        lstrcpynW(g_selfName, slash + 1, MAX_PATH);
        *slash = 0;
    }
    SetCurrentDirectoryW(g_appDir);
    PathJoin(g_ini, MAX_PATH, g_appDir, L"ClashMini.ini");
    PathJoin(g_profilesDir, MAX_PATH, g_appDir, L"profiles");
    PathJoin(dir, MAX_PATH, g_appDir, L"logs");
    PathJoin(g_logPath, MAX_PATH, dir, L"core.log");
    CreateDirectoryW(g_profilesDir, NULL);
    CreateDirectoryW(dir, NULL);
    EnsureIni();

    GetPrivateProfileStringW(L"General", L"Profile", L"", g_profile, MAX_PATH, g_ini);
    TrimW(g_profile);
    g_sysProxyWanted = GetPrivateProfileIntW(L"General", L"SystemProxy", 0, g_ini) != 0;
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

    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(g_hwnd, g_msgTaskbarCreated, MSGFLT_ALLOW, NULL);
    if (!TrayAdd()) SetTimer(g_hwnd, TIMER_TRAY, 2000, NULL);  /* explorer may not be up yet at logon */

    ProfilePath(path);
    if (g_profile[0] && FileExists(path)) {
        StartCore(FALSE);
    } else if (!g_profile[0] || !IsSubscription(g_profile)) {
        Notify(APP_TITLE, T(S_ERR_NO_PROFILE), FALSE);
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
    return 0;
}
