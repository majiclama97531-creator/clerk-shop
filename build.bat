@echo off
setlocal
set VS=
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set VS=%%i
if not defined VS echo Visual Studio with the C++ build tools is needed. & exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
set F=/nologo /std:c++20 /O2 /MT /W4 /WX /EHsc /utf-8 /permissive- /Fobuild\
cl %F% tests\test_list.cpp /Fe:build\test_list.exe || exit /b 1
build\test_list.exe || exit /b 1
cl %F% /Isdk /LD src\plugin.cpp /Fe:build\clerk_shop.asi /link /IMPLIB:build\clerk_shop.lib || exit /b 1
cl %F% /Isdk tests\test_plugin.cpp /Fe:build\test_plugin.exe || exit /b 1
rem "build.bat notest" only builds, so the two long tests can be run side by side
if "%1"=="notest" echo built & exit /b 0
build\test_plugin.exe build\clerk_shop.asi || exit /b 1
rem and again with another mod's jump on the same game functions
if not exist build\jumped mkdir build\jumped
copy /y build\clerk_shop.asi build\jumped\ >nul || exit /b 1
build\test_plugin.exe build\jumped\clerk_shop.asi jumped || exit /b 1
echo built
