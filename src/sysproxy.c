#include "common.h"
#include <wininet.h>

static const wchar_t kBypass[] =
    L"localhost;127.*;10.*;"
    L"172.16.*;172.17.*;172.18.*;172.19.*;172.20.*;172.21.*;172.22.*;172.23.*;"
    L"172.24.*;172.25.*;172.26.*;172.27.*;172.28.*;172.29.*;172.30.*;172.31.*;"
    L"192.168.*;<local>";

/* port > 0: point the WinINet (system) proxy at 127.0.0.1:port. port == 0: turn the manual proxy off. */
BOOL SysProxy_Set(int port)
{
    INTERNET_PER_CONN_OPTIONW opt[3];
    INTERNET_PER_CONN_OPTION_LISTW list;
    DWORD size = sizeof list, flags = PROXY_TYPE_DIRECT;
    wchar_t server[64];
    BOOL ok;

    ZeroMemory(opt, sizeof opt);
    ZeroMemory(&list, sizeof list);
    list.dwSize = sizeof list;
    list.pOptions = opt;
    list.dwOptionCount = 1;
    opt[0].dwOption = INTERNET_PER_CONN_FLAGS;
    if (InternetQueryOptionW(NULL, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, &size))
        flags = opt[0].Value.dwValue;

    if (port > 0) {
        Fmt(server, 64, L"127.0.0.1:%d", port);
        /* keep "automatically detect", drop any PAC URL (it would win over the manual proxy) */
        opt[0].Value.dwValue = (flags & PROXY_TYPE_AUTO_DETECT) | PROXY_TYPE_DIRECT | PROXY_TYPE_PROXY;
        opt[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
        opt[1].Value.pszValue = server;
        opt[2].dwOption = INTERNET_PER_CONN_PROXY_BYPASS;
        opt[2].Value.pszValue = (LPWSTR)kBypass;
        list.dwOptionCount = 3;
    } else {
        opt[0].Value.dwValue = (flags & ~(DWORD)PROXY_TYPE_PROXY) | PROXY_TYPE_DIRECT;
        list.dwOptionCount = 1;
    }
    ok = InternetSetOptionW(NULL, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, sizeof list);
    InternetSetOptionW(NULL, INTERNET_OPTION_SETTINGS_CHANGED, NULL, 0);
    InternetSetOptionW(NULL, INTERNET_OPTION_REFRESH, NULL, 0);
    return ok;
}
