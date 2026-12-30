@echo off
setlocal
set "ROOT=%~dp0"
set "MSVC=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Tools\MSVC\14.51.36231"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
if not exist "%MSVC%\bin\Hostx64\x64\cl.exe" (
  echo [build] MSVC toolchain not found.
  exit /b 1
)
set "PATH=%MSVC%\bin\Hostx64\x64;%SDK%\bin\%SDKVER%\x64;%PATH%"
set "INCLUDE=%MSVC%\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\cppwinrt"
set "LIB=%MSVC%\lib\x64;%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"
if not exist "%ROOT%build" mkdir "%ROOT%build"
rc /nologo /fo "%ROOT%build\app.res" "%ROOT%res\app.rc"
if errorlevel 1 exit /b 1
cl /nologo /std:c++20 /O1 /Os /Oi /GL /Gy /Gw /Zc:inline /GR- /MT /EHsc /utf-8 /D_CRT_SECURE_NO_WARNINGS /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DUNICODE /D_UNICODE /DNOMINMAX /W3 /MP /GS- /I "%ROOT%src" /Fo"%ROOT%build\\" /Fe"%ROOT%build\Secondary.exe" "%ROOT%src\*.cpp" "%ROOT%build\app.res" /link /LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS /MANIFEST:NO /OUT:"%ROOT%build\Secondary.exe" user32.lib gdi32.lib gdiplus.lib shell32.lib shlwapi.lib ole32.lib advapi32.lib dwmapi.lib winhttp.lib pdh.lib iphlpapi.lib psapi.lib windowsapp.lib dxva2.lib comdlg32.lib
if errorlevel 1 exit /b 1
echo [build] OK: %ROOT%build\Secondary.exe
