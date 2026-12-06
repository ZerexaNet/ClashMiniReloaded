@echo off
rem MSVC build. Run from a "Developer Command Prompt for VS" (x64).
setlocal
cd /d "%~dp0"
if not exist build mkdir build
rc /nologo /i src /fo build\app.res src\app.rc || exit /b 1
cl /nologo /O2 /W3 /MT /utf-8 /DUNICODE /D_UNICODE /Fobuild\ /Febuild\ClashMini.exe ^
   src\main.c src\core.c src\net.c src\sysproxy.c src\util.c build\app.res ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO winhttp.lib wininet.lib shell32.lib user32.lib gdi32.lib advapi32.lib ws2_32.lib bcrypt.lib || exit /b 1
echo Built build\ClashMini.exe
