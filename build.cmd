@echo off
setlocal
if /i "%VSCMD_ARG_TGT_ARCH%"=="x86" goto compile
set "ARKHAM_VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%ARKHAM_VSWHERE%" (
  echo MSVC x86 tools were not found. Install Visual Studio Build Tools with C++ tools.
  exit /b 1
)
for /f "usebackq tokens=*" %%I in (`"%ARKHAM_VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "ARKHAM_VS=%%I"
if not defined ARKHAM_VS exit /b 1
call "%ARKHAM_VS%\VC\Auxiliary\Build\vcvars32.bat"
if errorlevel 1 exit /b 1
:compile
cd /d "%~dp0"
if not exist build mkdir build
rc /nologo /fo build\AsiVersion.res src\Version.rc
if errorlevel 1 exit /b 1
rc /nologo /DARKHAM_LOADER_RC /fo build\LoaderVersion.res src\Version.rc
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DNDEBUG /Gy /Gw /GL /c src\NativeFont.cpp /Fobuild\NativeFont.obj
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DNDEBUG /Gy /Gw /GL /LD src\SubtitleScale.cpp build\NativeFont.obj build\AsiVersion.res /Fobuild\SubtitleScale.obj /Febuild\ArkhamSubtitleScale.asi /link /MACHINE:X86 /LTCG /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /BREPRO d3d9.lib dxguid.lib gdiplus.lib user32.lib
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DNDEBUG /Gy /Gw /GL /LD src\Loader.cpp build\LoaderVersion.res /Fobuild\Loader.obj /Febuild\dinput8.dll /link /MACHINE:X86 /LTCG /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /BREPRO /DEF:src\Loader.def
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DSUBTITLE_TEST /c src\NativeFont.cpp /Fobuild\NativeFont.Test.obj
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DSUBTITLE_TEST src\Tests.cpp build\NativeFont.Test.obj /Fobuild\Tests.obj /Febuild\Tests.exe /link /MACHINE:X86 d3d9.lib dxguid.lib gdiplus.lib user32.lib
if errorlevel 1 exit /b 1
cl /nologo /W4 /O2 /MT /EHsc /std:c++17 /DSUBTITLE_TEST src\FontTests.cpp build\NativeFont.Test.obj /Fobuild\FontTests.obj /Febuild\FontTests.exe /link /MACHINE:X86 d3d9.lib dxguid.lib gdiplus.lib user32.lib
if errorlevel 1 exit /b 1
build\Tests.exe %*
if errorlevel 1 exit /b %errorlevel%
build\FontTests.exe
exit /b %errorlevel%
