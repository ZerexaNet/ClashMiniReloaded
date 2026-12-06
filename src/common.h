#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <windows.h>

#include "version.h"

#define WIDEN2_(x) L##x
#define WIDEN_(x)  WIDEN2_(x)
#define APP_TITLE  L"Clash Mini Reloaded"
#define APP_VER_W  WIDEN_(APP_VER_STR)
#define DEFAULT_UA L"clash.meta"

/* util.c */
void  Fmt(wchar_t *buf, size_t n, const wchar_t *fmt, ...);
void  FormatWinErr(wchar_t *buf, int n, DWORD code, HMODULE mod);
void  Utf8ToWide(const char *s, wchar_t *out, int outLen);
char *WideToUtf8(const wchar_t *s);
char *ReadFileTail(const wchar_t *path, DWORD maxBytes, DWORD *outSize);
void  ExtractCoreError(const char *text, wchar_t *msg, int msgLen);
void  PathJoin(wchar_t *out, size_t n, const wchar_t *a, const wchar_t *b);
BOOL  FileExists(const wchar_t *path);
void  TrimW(wchar_t *s);
BOOL  EndsWithI(const wchar_t *s, const wchar_t *suffix);
BOOL  DirExists(const wchar_t *path);
BOOL  RemoveTree(const wchar_t *dir);

/* core.c — run the Clash core */
typedef struct {
    BOOL pipe;      /* -ext-ctl-pipe: private controller for graceful reloads */
    BOOL extUI;     /* -ext-ui */
    BOOL extCtl;    /* -ext-ctl and -secret */
} CoreCaps;

/* Runs a hidden command; output (stdout+stderr, last 64 KB) is optional and malloc'd. */
BOOL Run_Capture(wchar_t *cmdline, const wchar_t *cwd, HANDLE job, DWORD timeoutMs,
                 DWORD *exitCode, char **output, wchar_t *err, int errLen);
BOOL Core_Start(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
                const wchar_t *extraArgs, const wchar_t *logPath, HANDLE job,
                HANDLE *phProcess, wchar_t *err, int errLen);
BOOL Core_Test(const wchar_t *exe, const wchar_t *home, const wchar_t *config,
               HANDLE job, wchar_t *msg, int msgLen);
void Core_GetCaps(const wchar_t *exe, const wchar_t *cwd, HANDLE job, CoreCaps *caps);
/* Graceful reload over the private named pipe.
 * 1 = reloaded, 0 = core rejected the config (err set), -1 = pipe unreachable */
int  Core_Reload(const wchar_t *pipe, const wchar_t *configPath, wchar_t *err, int errLen);

/* net.c — WinHTTP */
typedef struct {
    char *data;     /* always NUL-terminated when non-NULL */
    DWORD size;
    DWORD status;
} HttpBuf;

BOOL Http_Request(const wchar_t *method, const wchar_t *url, const wchar_t *proxy,
                  const wchar_t *headers, const void *body, DWORD bodyLen,
                  const wchar_t *ua, HttpBuf *out, wchar_t *err, int errLen);
void HttpBuf_Free(HttpBuf *b);

/* sysproxy.c — port 0 disables */
BOOL SysProxy_Set(int port);
