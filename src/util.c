#include "common.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

void Fmt(wchar_t *buf, size_t n, const wchar_t *fmt, ...)
{
    va_list ap;
    int r;
    if (!n) return;
    va_start(ap, fmt);
    r = _vsnwprintf(buf, n, fmt, ap);
    va_end(ap);
    if (r < 0 || (size_t)r >= n) buf[n - 1] = 0;
}

void FormatWinErr(wchar_t *buf, int n, DWORD code, HMODULE mod)
{
    wchar_t tmp[256];
    DWORD flags = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD len;
    if (mod) flags |= FORMAT_MESSAGE_FROM_HMODULE;
    len = FormatMessageW(flags, mod, code, 0, tmp, 256, NULL);
    while (len && (tmp[len - 1] == L'\r' || tmp[len - 1] == L'\n' || tmp[len - 1] == L' ' || tmp[len - 1] == L'.'))
        tmp[--len] = 0;
    if (len) Fmt(buf, n, L"%ls (%lu)", tmp, code);
    else     Fmt(buf, n, L"error %lu", code);
}

void Utf8ToWide(const char *s, wchar_t *out, int outLen)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *tmp;
    if (outLen <= 0) return;
    out[0] = 0;
    if (n <= 0) return;
    if (n <= outLen) {
        MultiByteToWideChar(CP_UTF8, 0, s, -1, out, outLen);
        return;
    }
    tmp = (wchar_t *)malloc(n * sizeof(wchar_t));
    if (!tmp) return;
    MultiByteToWideChar(CP_UTF8, 0, s, -1, tmp, n);
    lstrcpynW(out, tmp, outLen);
    free(tmp);
}

char *WideToUtf8(const wchar_t *s)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    char *o = (char *)malloc(n > 0 ? n : 1);
    if (!o) return NULL;
    o[0] = 0;
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s, -1, o, n, NULL, NULL);
    return o;
}

/* Reads the whole file, or only its last maxBytes bytes. Result is malloc'd and NUL-terminated. */
char *ReadFileTail(const wchar_t *path, DWORD maxBytes, DWORD *outSize)
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz;
    DWORD want, total = 0, rd = 0;
    char *buf;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (!GetFileSizeEx(h, &sz)) { CloseHandle(h); return NULL; }
    if (sz.QuadPart > (LONGLONG)maxBytes) {
        LARGE_INTEGER off;
        off.QuadPart = sz.QuadPart - maxBytes;
        SetFilePointerEx(h, off, NULL, FILE_BEGIN);
        want = maxBytes;
    } else {
        want = (DWORD)sz.QuadPart;
    }
    buf = (char *)malloc((size_t)want + 1);
    if (!buf) { CloseHandle(h); return NULL; }
    while (total < want && ReadFile(h, buf + total, want - total, &rd, NULL) && rd) total += rd;
    CloseHandle(h);
    buf[total] = 0;
    if (outSize) *outSize = total;
    return buf;
}

static int RangeHas(const char *s, const char *e, const char *needle)
{
    size_t nl = strlen(needle);
    for (; s + nl <= e; s++)
        if (!memcmp(s, needle, nl)) return 1;
    return 0;
}

/* Picks the most relevant error line out of core output and extracts msg="..." if present. */
void ExtractCoreError(const char *text, wchar_t *msg, int msgLen)
{
    const char *p = text, *best = NULL, *bestEnd = NULL;
    int bestRank = 0;
    char line[1024];
    size_t o = 0;

    msg[0] = 0;
    if (!text) return;
    while (*p) {
        const char *s = p, *e = p, *te;
        int rank = 1;
        while (*e && *e != '\n' && *e != '\r') e++;
        p = *e ? e + 1 : e;
        while (s < e && (*s == ' ' || *s == '\t')) s++;
        te = e;
        while (te > s && (te[-1] == ' ' || te[-1] == '\t')) te--;
        if (s == te) continue;
        if (RangeHas(s, te, "level=fatal") || RangeHas(s, te, "level=error")) rank = 3;
        else if (RangeHas(s, te, "rror") || RangeHas(s, te, "failed")) rank = 2;
        if (rank >= bestRank) { bestRank = rank; best = s; bestEnd = te; }
    }
    if (!best) return;

    {
        const char *m = best, *start = NULL;
        for (; m + 5 <= bestEnd; m++)
            if (!memcmp(m, "msg=\"", 5)) { start = m + 5; break; }
        if (start) {
            for (m = start; m < bestEnd && o < sizeof(line) - 1; m++) {
                if (*m == '\\' && m + 1 < bestEnd) { line[o++] = *++m; continue; }
                if (*m == '"') break;
                line[o++] = *m;
            }
        } else {
            for (m = best; m < bestEnd && o < sizeof(line) - 1; m++) line[o++] = *m;
        }
    }
    line[o] = 0;
    Utf8ToWide(line, msg, msgLen);
}

void PathJoin(wchar_t *out, size_t n, const wchar_t *a, const wchar_t *b)
{
    Fmt(out, n, L"%ls\\%ls", a, b);
}

BOOL FileExists(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

void TrimW(wchar_t *s)
{
    wchar_t *p = s;
    size_t n;
    while (*p == L' ' || *p == L'\t' || *p == L'\r' || *p == L'\n') p++;
    if (p != s) memmove(s, p, (wcslen(p) + 1) * sizeof(wchar_t));
    n = wcslen(s);
    while (n && (s[n - 1] == L' ' || s[n - 1] == L'\t' || s[n - 1] == L'\r' || s[n - 1] == L'\n')) s[--n] = 0;
}

BOOL EndsWithI(const wchar_t *s, const wchar_t *suffix)
{
    size_t a = wcslen(s), b = wcslen(suffix);
    return a >= b && !_wcsicmp(s + a - b, suffix);
}

BOOL DirExists(const wchar_t *path)
{
    DWORD a = GetFileAttributesW(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* Deletes a directory and everything below it. Junctions are removed, not followed. */
BOOL RemoveTree(const wchar_t *dir)
{
    wchar_t pat[MAX_PATH], p[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (!DirExists(dir)) return TRUE;
    PathJoin(pat, MAX_PATH, dir, L"*");
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            PathJoin(p, MAX_PATH, dir, fd.cFileName);
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                RemoveTree(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryW(p);
            } else {
                SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryW(dir);
}
