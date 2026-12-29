@echo off
setlocal
rem Standalone MSVC environment setup (avoids vcvars64.bat registry calls).
set "MSVC_ROOT=D:\Dev\VS\18\Community\VC\Tools\MSVC\14.51.36231"
set "SDK_ROOT=C:\Program Files (x86)\Windows Kits\10"
set "SDK_VER=10.0.26100.0"
if not exist "%MSVC_ROOT%\bin\Hostx64\x64\cl.exe" (
  echo MSVC toolchain not found at %MSVC_ROOT%
  exit /b 1
)
if not exist "%SDK_ROOT%\Include\%SDK_VER%\windows.h" (
  set "SDK_VER=10.0.28000.0"
)
set "PATH=%MSVC_ROOT%\bin\Hostx64\x64;%SDK_ROOT%\bin\%SDK_VER%\x64;D:\Dev\VS\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "INCLUDE=%MSVC_ROOT%\include;%SDK_ROOT%\Include\%SDK_VER%\ucrt;%SDK_ROOT%\Include\%SDK_VER%\shared;%SDK_ROOT%\Include\%SDK_VER%\um;%SDK_ROOT%\Include\%SDK_VER%\winrt"
set "LIB=%MSVC_ROOT%\lib\x64;%SDK_ROOT%\Lib\%SDK_VER%\ucrt\x64;%SDK_ROOT%\Lib\%SDK_VER%\um\x64"

set "CMAKE=D:\Dev\VS\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "NINJA=D:\Dev\VS\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
set "SRC=%~dp0"
if "%SRC:~-1%"=="\" set "SRC=%SRC:~0,-1%"
set "BUILD=%SRC%\build"

"%CMAKE%" -S "%SRC%" -B "%BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_MAKE_PROGRAM="%NINJA%"
if errorlevel 1 exit /b 1
"%CMAKE%" --build "%BUILD%" --config Release -j 8
exit /b %ERRORLEVEL%
