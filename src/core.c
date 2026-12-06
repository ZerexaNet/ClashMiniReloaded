#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static wchar_t *BuildCmd(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
                         const wchar_t *extra)
{
    size_t n = wcslen(exe) + wcslen(home) + wcslen(config) + wcslen(extra) + 32;
    wchar_t *c = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (c) Fmt(c, n, L"\"%ls\" -d \"%ls\" -f \"%ls\"%ls", exe, home, config, extra);
    return c;
}

/* Starts a hidden child whose stdout/stderr go to hOut. Only hOut is inherited. */
static BOOL Spawn(wchar_t *cmd, const wchar_t *cwd, HANDLE hOut, HANDLE job,
                  HANDLE *phProc, wchar_t *err, int errLen)
{
    STARTUPINFOEXW si;
    PROCESS_INFORMATION pi;
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = NULL;
    SIZE_T attrSize = 0;
    BOOL inited = FALSE, ok = FALSE;
    DWORD code = 0;

    ZeroMemory(&si, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.StartupInfo.wShowWindow = SW_HIDE;
    si.StartupInfo.hStdOutput = hOut;
    si.StartupInfo.hStdError = hOut;

    InitializeProcThreadAttributeList(NULL, 1, 0, &attrSize);
    attrs = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, attrSize);
    if (!attrs || !(inited = InitializeProcThreadAttributeList(attrs, 1, 0, &attrSize)) ||
        !UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &hOut, sizeof hOut, NULL, NULL)) {
        code = GetLastError();
        goto done;
    }
    si.lpAttributeList = attrs;

    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT,
                        NULL, cwd, &si.StartupInfo, &pi)) {
        code = GetLastError();
        goto done;
    }
    if (job) AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    *phProc = pi.hProcess;
    ok = TRUE;

done:
    if (!ok) FormatWinErr(err, errLen, code, NULL);
    if (inited) DeleteProcThreadAttributeList(attrs);
    if (attrs) HeapFree(GetProcessHeap(), 0, attrs);
    return ok;
}

BOOL Run_Capture(wchar_t *cmdline, const wchar_t *cwd, HANDLE job, DWORD timeoutMs,
                 DWORD *exitCode, char **output, wchar_t *err, int errLen)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    HANDLE h, hProc = NULL;
    BOOL ok = FALSE;

    err[0] = 0;
    if (output) *output = NULL;
    if (!GetTempPathW(MAX_PATH, dir) || !GetTempFileNameW(dir, L"cmr", 0, tmp)) {
        FormatWinErr(err, errLen, GetLastError(), NULL);
        return FALSE;
    }
    h = CreateFileW(tmp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        FormatWinErr(err, errLen, GetLastError(), NULL);
        DeleteFileW(tmp);
        return FALSE;
    }
    if (Spawn(cmdline, cwd, h, job, &hProc, err, errLen)) {
        if (WaitForSingleObject(hProc, timeoutMs) != WAIT_OBJECT_0) {
            TerminateProcess(hProc, 1);
            WaitForSingleObject(hProc, 3000);
            lstrcpynW(err, L"timed out", errLen);
        } else {
            DWORD code = 1;
            GetExitCodeProcess(hProc, &code);
            if (exitCode) *exitCode = code;
            if (output) {
                LARGE_INTEGER sz, off;
                DWORD want, total = 0, rd = 0;
                char *buf;
                GetFileSizeEx(h, &sz);
                want = sz.QuadPart > 65536 ? 65536 : (DWORD)sz.QuadPart;
                off.QuadPart = sz.QuadPart - want;
                SetFilePointerEx(h, off, NULL, FILE_BEGIN);
                buf = (char *)malloc((size_t)want + 1);
                if (buf) {
                    while (total < want && ReadFile(h, buf + total, want - total, &rd, NULL) && rd) total += rd;
                    buf[total] = 0;
                }
                *output = buf;
            }
            ok = TRUE;
        }
        CloseHandle(hProc);
    }
    CloseHandle(h);
    return ok;
}

BOOL Core_Start(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
                const wchar_t *extraArgs, const wchar_t *logPath, HANDLE job,
                HANDLE *phProcess, wchar_t *err, int errLen)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE hLog;
    wchar_t *cmd;
    BOOL ok;

    hLog = CreateFileW(logPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hLog == INVALID_HANDLE_VALUE)
        hLog = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (hLog == INVALID_HANDLE_VALUE) {
        FormatWinErr(err, errLen, GetLastError(), NULL);
        return FALSE;
    }
    cmd = BuildCmd(exe, home, config, extraArgs);
    ok = cmd && Spawn(cmd, home, hLog, job, phProcess, err, errLen);
    free(cmd);
    CloseHandle(hLog);
    return ok;
}

/* Runs `core -t` against a config. Returns TRUE when the core accepts it; otherwise msg holds the reason. */
BOOL Core_Test(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
               HANDLE job, wchar_t *msg, int msgLen)
{
    wchar_t *cmd = BuildCmd(exe, home, config, L" -t");
    char *out = NULL;
    DWORD code = 1;
    BOOL ok = FALSE;

    msg[0] = 0;
    if (!cmd) return FALSE;
    if (Run_Capture(cmd, home, job, 90000, &code, &out, msg, msgLen)) {
        ok = (code == 0);
        if (!ok) {
            ExtractCoreError(out, msg, msgLen);
            if (!msg[0]) Fmt(msg, msgLen, L"core test failed, exit code %lu", code);
        }
    } else if (!wcscmp(msg, L"timed out")) {
        lstrcpynW(msg, L"core test timed out", msgLen);
    }
    free(out);
    free(cmd);
    return ok;
}

/* Asks the core which override flags it understands (`core -h`). */
void Core_GetCaps(const wchar_t *exe, const wchar_t *cwd, HANDLE job, CoreCaps *caps)
{
    size_t n = wcslen(exe) + 16;
    wchar_t *cmd = (wchar_t *)malloc(n * sizeof(wchar_t)), err[128];
    char *out = NULL;
    DWORD code = 0;

    ZeroMemory(caps, sizeof *caps);
    if (!cmd) return;
    Fmt(cmd, n, L"\"%ls\" -h", exe);
    if (Run_Capture(cmd, cwd, job, 15000, &code, &out, err, 128) && out) {
        caps->pipe = strstr(out, "-ext-ctl-pipe") != NULL;
        caps->extUI = strstr(out, "-ext-ui") != NULL;
        caps->extCtl = strstr(out, "-ext-ctl string") != NULL && strstr(out, "-secret") != NULL;
    }
    free(out);
    free(cmd);
}

/* Overlapped read/write with a timeout. */
static BOOL PipeIo(HANDLE h, BOOL write, void *buf, DWORD len, DWORD timeoutMs, DWORD *done)
{
    OVERLAPPED ov;
    BOOL ok;
    *done = 0;
    ZeroMemory(&ov, sizeof ov);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return FALSE;
    ok = write ? WriteFile(h, buf, len, NULL, &ov) : ReadFile(h, buf, len, NULL, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, timeoutMs) != WAIT_OBJECT_0) {
            CancelIo(h);
            GetOverlappedResult(h, &ov, done, TRUE);
            CloseHandle(ov.hEvent);
            SetLastError(WAIT_TIMEOUT);
            return FALSE;
        }
        ok = TRUE;
    }
    if (ok) ok = GetOverlappedResult(h, &ov, done, FALSE);
    CloseHandle(ov.hEvent);
    return ok;
}

static const char *FindI(const char *hay, const char *end, const char *needle)
{
    size_t n = strlen(needle);
    for (; hay + n <= end; hay++)
        if (!_strnicmp(hay, needle, n)) return hay;
    return NULL;
}

int Core_Reload(const wchar_t *pipe, const wchar_t *configPath, wchar_t *err, int errLen)
{
    HANDLE h = INVALID_HANDLE_VALUE;
    char *p8, *body, *req, *o, resp[16384];
    const char *q, *hdrEnd = NULL;
    size_t bodyLen;
    DWORD done, total = 0, status = 0;
    int i, rc = -1;

    err[0] = 0;
    for (i = 0; i < 50; i++) {
        DWORD e;
        h = CreateFileW(pipe, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        e = GetLastError();
        if (e == ERROR_PIPE_BUSY) WaitNamedPipeW(pipe, 2000);
        else if (e == ERROR_FILE_NOT_FOUND) Sleep(100);
        else break;
    }
    if (h == INVALID_HANDLE_VALUE) {
        FormatWinErr(err, errLen, GetLastError(), NULL);
        return -1;
    }

    p8 = WideToUtf8(configPath);
    body = p8 ? (char *)malloc(strlen(p8) * 2 + 32) : NULL;
    req = body ? (char *)malloc(strlen(p8) * 2 + 256) : NULL;
    if (!req) goto done;
    strcpy(body, "{\"path\":\"");
    o = body + strlen(body);
    for (q = p8; *q; q++) {
        if (*q == '\\' || *q == '"') *o++ = '\\';
        *o++ = *q;
    }
    strcpy(o, "\"}");
    bodyLen = strlen(body);
    sprintf(req, "PUT /configs?force=true HTTP/1.1\r\nHost: mihomo\r\nContent-Type: application/json\r\n"
                 "Content-Length: %u\r\nConnection: close\r\n\r\n%s", (unsigned)bodyLen, body);

    if (!PipeIo(h, TRUE, req, (DWORD)strlen(req), 10000, &done)) {
        FormatWinErr(err, errLen, GetLastError(), NULL);
        goto done;
    }
    /* reloading can take a while (providers, rule sets), so be patient */
    while (total < sizeof(resp) - 1) {
        if (!PipeIo(h, FALSE, resp + total, (DWORD)(sizeof(resp) - 1 - total), 180000, &done) || !done) break;
        total += done;
        resp[total] = 0;
        if (!hdrEnd && (hdrEnd = strstr(resp, "\r\n\r\n")) != NULL) hdrEnd += 4;
        if (hdrEnd) {
            const char *cl = FindI(resp, hdrEnd, "\r\nContent-Length:");
            size_t need = cl ? (size_t)atoi(cl + 17) : 0;
            if ((size_t)(resp + total - hdrEnd) >= need) break;
        }
    }
    resp[total] = 0;
    if (strncmp(resp, "HTTP/1.", 7) || !strchr(resp, ' ')) {
        lstrcpynW(err, L"no response from core", errLen);
        goto done;
    }
    status = (DWORD)atoi(strchr(resp, ' ') + 1);
    if (status >= 200 && status < 300) {
        rc = 1;
    } else {
        wchar_t m[400] = L"";
        const char *k = strstr(resp, "\"message\":\"");
        if (k) {
            char tmp[800];
            size_t n = 0;
            for (k += 11; *k && *k != '"' && n < sizeof(tmp) - 1; k++) {
                if (*k == '\\' && k[1]) k++;
                tmp[n++] = *k;
            }
            tmp[n] = 0;
            Utf8ToWide(tmp, m, 400);
        }
        Fmt(err, errLen, L"HTTP %lu %ls", status, m);
        rc = 0;
    }

done:
    free(p8);
    free(body);
    free(req);
    CloseHandle(h);
    return rc;
}
