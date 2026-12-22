@echo off
setlocal
pushd "%~dp0"
if not defined COMMONLIBSF_PATH set "COMMONLIBSF_PATH=%USERPROFILE%\commonlibsf"
if not defined COMMONLIBSF_LIB set "COMMONLIBSF_LIB=%COMMONLIBSF_PATH%\build\windows\x64\release"
if not defined SPDLOG_PATH set "SPDLOG_PATH=%USERPROFILE%\AppData\Local\.xmake\packages\s\spdlog\v1.16.0\2543eb07d7994c0a92250d3ddabd1ebf"
if not defined VSCMD_ARG_TGT_ARCH call "%ProgramFiles%\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 goto fail
if not exist build mkdir build
ml64 /nologo /c /Fobuild\pitch.obj src\pitch.asm
if errorlevel 1 goto fail
if /i "%~1"=="test" goto test
set "FLAGS=/nologo /MD /O2 /std:c++23preview /EHsc /permissive- /bigobj /utf-8 /Zc:preprocessor /Zc:templateScope /DNDEBUG"
cl %FLAGS% /c /W4 /Fobuild\ src\options.cpp
if errorlevel 1 goto fail
cl %FLAGS% /c /W4 /external:W0 /DSPDLOG_COMPILED_LIB /DSPDLOG_USE_STD_FORMAT /DSPDLOG_WCHAR_TO_UTF8_SUPPORT /external:I"%COMMONLIBSF_PATH%\include" /external:I"%COMMONLIBSF_PATH%\lib\commonlib-shared\include" /external:I"%SPDLOG_PATH%\include" /Fobuild\ src\plugin.cpp
if errorlevel 1 goto fail
link /nologo /DLL /MACHINE:X64 /OPT:REF /OPT:ICF /OUT:Data\SFSE\Plugins\RealZeroGMovement.dll /IMPLIB:build\RealZeroGMovement.lib build\plugin.obj build\options.obj build\pitch.obj /LIBPATH:"%COMMONLIBSF_LIB%" /LIBPATH:"%SPDLOG_PATH%\lib" commonlibsf.lib commonlib-shared.lib spdlog.lib advapi32.lib bcrypt.lib d3d11.lib d3dcompiler.lib dbghelp.lib dxgi.lib ole32.lib shell32.lib uuid.lib user32.lib version.lib ws2_32.lib
if errorlevel 1 goto fail
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
powershell.exe -NoProfile -Command "$ErrorActionPreference='Stop'; $p='Data\SFSE\Plugins\RealZeroGMovement'; [ordered]@{dll=(Get-FileHash ($p+'.dll')).Hash;ini=(Get-FileHash ($p+'.ini')).Hash} | ConvertTo-Json | Set-Content -Encoding ASCII checksums.json"
if errorlevel 1 goto fail
:test
cl /nologo /EHsc /W4 /WX /utf-8 /O2 /std:c++20 /Isrc /Fobuild\ /Fe:build\owner_tests.exe tests\owner_tests.cpp
if errorlevel 1 goto fail
build\owner_tests.exe
if errorlevel 1 goto fail
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests\fallback-tests.ps1
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /WX /utf-8 /O2 /std:c++17 /Isrc /Fobuild\ /Fe:build\geometry_tests.exe tests\geometry_tests.cpp
if errorlevel 1 goto fail
if /i "%~1"=="test" (
    build\geometry_tests.exe
) else (
    build\geometry_tests.exe staged
)
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /WX /O2 /std:c++20 /Isrc /Fobuild\ /Fe:build\flight_tests.exe tests\flight_tests.cpp
if errorlevel 1 goto fail
build\flight_tests.exe
if errorlevel 1 goto fail
ml64 /nologo /c /Fobuild\pitch_probe.obj tests\pitch_probe.asm
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /WX /O2 /std:c++20 /Isrc /Fobuild\ /Fe:build\callback_tests.exe tests\callback_tests.cpp build\pitch.obj build\pitch_probe.obj
if errorlevel 1 goto fail
build\callback_tests.exe
if errorlevel 1 goto fail
build\callback_tests.exe command
if errorlevel 1 goto fail
if not exist build\options-test mkdir build\options-test
cl /nologo /W4 /WX /EHsc /O2 /std:c++20 /Isrc /Fobuild\options-test\ /Fe:build\options_checks.exe tests\options_checks.cpp src\options.cpp user32.lib
if errorlevel 1 goto fail
build\options_checks.exe
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /WX /O2 /std:c++20 /Isrc /Fobuild\ /Fe:build\save_store_tests.exe tests\save_store_tests.cpp bcrypt.lib
if errorlevel 1 goto fail
build\save_store_tests.exe
if errorlevel 1 goto fail
cl /nologo /EHsc /W4 /WX /O2 /std:c++20 /Isrc /Fobuild\ /Fe:build\persistence_tests.exe tests\persistence_tests.cpp bcrypt.lib
if errorlevel 1 goto fail
build\persistence_tests.exe
if errorlevel 1 goto fail
popd
exit /b 0
:fail
popd
exit /b 1
