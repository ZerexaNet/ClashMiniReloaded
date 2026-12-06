#include "common.h"
#include <stdlib.h>
#include <wchar.h>

static wchar_t *BuildCmd(const wchar_t *exe, const wchar_t *home, const wchar_t *config, BOOL test)
{
    size_t n = wcslen(exe) + wcslen(home) + wcslen(config) + 32;
    wchar_t *c = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (c) Fmt(c, n, L"\"%ls\" -d \"%ls\" -f \"%ls\"%ls", exe, home, config, test ? L" -t" : L"");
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

BOOL Core_Start(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
                const wchar_t *logPath, HANDLE job, HANDLE *phProcess,
                wchar_t *err, int errLen)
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
    cmd = BuildCmd(exe, home, config, FALSE);
    ok = cmd && Spawn(cmd, home, hLog, job, phProcess, err, errLen);
    free(cmd);
    CloseHandle(hLog);
    return ok;
}

/* Runs `core -t` against a config. Returns TRUE when the core accepts it; otherwise msg holds the reason. */
BOOL Core_Test(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
               HANDLE job, wchar_t *msg, int msgLen)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    HANDLE h, hProc = NULL;
    wchar_t *cmd;
    BOOL ok = FALSE;

    msg[0] = 0;
    if (!GetTempPathW(MAX_PATH, dir) || !GetTempFileNameW(dir, L"cmr", 0, tmp)) {
        FormatWinErr(msg, msgLen, GetLastError(), NULL);
        return FALSE;
    }
    h = CreateFileW(tmp, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        FormatWinErr(msg, msgLen, GetLastError(), NULL);
        DeleteFileW(tmp);
        return FALSE;
    }

    cmd = BuildCmd(exe, home, config, TRUE);
    if (cmd && Spawn(cmd, home, h, job, &hProc, msg, msgLen)) {
        DWORD code = 1;
        if (WaitForSingleObject(hProc, 90000) != WAIT_OBJECT_0) {
            TerminateProcess(hProc, 1);
            WaitForSingleObject(hProc, 3000);
            lstrcpynW(msg, L"core test timed out", msgLen);
        } else {
            GetExitCodeProcess(hProc, &code);
            ok = (code == 0);
            if (!ok) {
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
                    ExtractCoreError(buf, msg, msgLen);
                    free(buf);
                }
                if (!msg[0]) Fmt(msg, msgLen, L"core test failed, exit code %lu", code);
            }
        }
        CloseHandle(hProc);
    }
    free(cmd);
    CloseHandle(h);
    return ok;
}
