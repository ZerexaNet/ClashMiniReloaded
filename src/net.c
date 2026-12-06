#include "common.h"
#include <winhttp.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_BODY (64u * 1024 * 1024)

static void HttpErr(wchar_t *err, int errLen)
{
    FormatWinErr(err, errLen, GetLastError(), GetModuleHandleW(L"winhttp.dll"));
}

void HttpBuf_Free(HttpBuf *b)
{
    free(b->data);
    b->data = NULL;
    b->size = 0;
}

/* Returns TRUE when a response was received (any status); body is in out. */
BOOL Http_Request(const wchar_t *method, const wchar_t *url, const wchar_t *proxy,
                  const wchar_t *headers, const void *body, DWORD bodyLen,
                  const wchar_t *ua, HttpBuf *out, wchar_t *err, int errLen)
{
    HINTERNET s = NULL, c = NULL, r = NULL;
    URL_COMPONENTS uc;
    size_t ulen = wcslen(url);
    wchar_t *host = (wchar_t *)calloc(ulen + 1, sizeof(wchar_t));
    wchar_t *path = (wchar_t *)calloc(ulen + 2, sizeof(wchar_t));
    wchar_t *extra = (wchar_t *)calloc(ulen + 1, sizeof(wchar_t));
    DWORD cap = 0, statusLen;
    BOOL ok = FALSE;

    ZeroMemory(out, sizeof *out);
    err[0] = 0;
    if (!host || !path || !extra) { lstrcpynW(err, L"out of memory", errLen); goto done; }

    ZeroMemory(&uc, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host;   uc.dwHostNameLength = (DWORD)ulen + 1;
    uc.lpszUrlPath = path;    uc.dwUrlPathLength = (DWORD)ulen + 1;
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = (DWORD)ulen + 1;
    if (!WinHttpCrackUrl(url, 0, 0, &uc)) { HttpErr(err, errLen); goto done; }
    wcscat(path, extra);
    if (!path[0]) wcscpy(path, L"/");

    s = WinHttpOpen(ua, proxy ? WINHTTP_ACCESS_TYPE_NAMED_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                    proxy ? proxy : WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { HttpErr(err, errLen); goto done; }
    WinHttpSetTimeouts(s, 10000, 15000, 30000, 60000);
#ifdef WINHTTP_OPTION_DECOMPRESSION
    {
        DWORD dec = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(s, WINHTTP_OPTION_DECOMPRESSION, &dec, sizeof dec);
    }
#endif
    c = WinHttpConnect(s, host, uc.nPort, 0);
    if (!c) { HttpErr(err, errLen); goto done; }
    r = WinHttpOpenRequest(c, method, path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                           uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!r) { HttpErr(err, errLen); goto done; }
    if (!WinHttpSendRequest(r, headers ? headers : WINHTTP_NO_ADDITIONAL_HEADERS, headers ? (DWORD)-1L : 0,
                            (LPVOID)body, bodyLen, bodyLen, 0) ||
        !WinHttpReceiveResponse(r, NULL)) {
        HttpErr(err, errLen);
        goto done;
    }

    statusLen = sizeof out->status;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &out->status, &statusLen, WINHTTP_NO_HEADER_INDEX);

    for (;;) {
        DWORD avail = 0, rd = 0;
        if (!WinHttpQueryDataAvailable(r, &avail)) { HttpErr(err, errLen); goto done; }
        if (!avail) break;
        if (out->size + avail > MAX_BODY) { lstrcpynW(err, L"response too large", errLen); goto done; }
        if (out->size + avail + 1 > cap) {
            char *nb;
            DWORD ncap = cap ? cap : 65536;
            while (ncap < out->size + avail + 1) ncap *= 2;
            nb = (char *)realloc(out->data, ncap);
            if (!nb) { lstrcpynW(err, L"out of memory", errLen); goto done; }
            out->data = nb;
            cap = ncap;
        }
        if (!WinHttpReadData(r, out->data + out->size, avail, &rd)) { HttpErr(err, errLen); goto done; }
        out->size += rd;
    }
    if (!out->data) out->data = (char *)malloc(1);
    if (!out->data) { lstrcpynW(err, L"out of memory", errLen); goto done; }
    out->data[out->size] = 0;
    ok = TRUE;

done:
    if (!ok) HttpBuf_Free(out);
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    free(host);
    free(path);
    free(extra);
    return ok;
}

