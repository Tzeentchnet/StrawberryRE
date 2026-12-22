@echo off
rem build.bat - builds StrawberryRE from source on Windows 10/11; nothing to install first.
rem   build.bat        StrawberryRE.exe (GUI subsystem)
rem   build.bat dev    out\strawberryre.exe, the developer build (console subsystem, same code)
rem   build.bat ekorun out\ekorun.exe, the test harness of the script VM (src\ekovm.c; tools\tracecmp.py runs it)
rem   build.bat shim   only build\original\d3d9.dll: the windowed-mode shim for the ORIGINAL Strawberry.exe (32-bit).
rem                    The two exe builds build it first and embed it (res\strawberryre.rc), for --install.
rem The C compiler is Zig (ziglang.org): a zig on PATH or "pip install ziglang" is used when there, otherwise the official
rem Windows build is downloaded once into tools\zig and checked against its SHA-256 (same approach as WoodyRE). The hash
rem is computed with .NET, not Get-FileHash: started from PowerShell 7, Windows PowerShell 5.1 inherits a PSModulePath
rem that hides its own Microsoft.PowerShell.Utility module.
rem   build.bat aviref build\aviref.exe, 32-bit: decodes a video with Windows' own codecs (tools\videocmp.py)
rem   build.bat disctool out\disctool.exe: the disc reader (src\disc) alone, for tools\disctest.py; build.sh builds it elsewhere
rem   build.bat padref build\padref.exe, 32-bit: runs the original's pad code next to src\pad.c and compares them
rem   build.bat rhitest build\rhitest.exe: the render backends compared with each other, without the game's data
rem   build.bat vsout  build\vsout.exe: runs a program of the compiled shaders on WARP (tools\shadercmp.py)
rem   build.bat shaders only build\shaders\shaders_dxbc.h and shaders_spirv.h: the HLSL of src\shaders (list:
rem                    src\shaders\shaders.lst) compiled offline by tools\hlslc.c, through the d3dcompiler_47.dll that
rem                    ships with Windows 10/11 (SM 4.0 for D3D11, SM 2.0 for the D3D9 fallback) and through DXC (SPIR-V
rem                    for the Vulkan backend). The exe builds run it first. DXC is the pinned official release in
rem                    tools\dxc when there, else a dxc.exe of a Vulkan SDK (%VULKAN_SDK%\Bin) or on PATH, else the
rem                    pinned release is downloaded once into tools\dxc and checked against its SHA-256, as Zig is.
rem                    src\render\vk_min.h (the Vulkan declarations) is in the repository: tools\vkhdr.py writes it
rem                    from the Khronos headers.
setlocal
cd /d "%~dp0"

set "ZIG_VER=0.16.0"
set "ZIG_SHA=68659eb5f1e4eb1437a722f1dd889c5a322c9954607f5edcf337bc3684a75a7e"
set "ZIG_NAME=zig-x86_64-windows-%ZIG_VER%"
set "DXC_TAG=v1.9.2609"
set "DXC_ZIP=dxc_2026_09_29"
set "DXC_SHA=ad31b1fc8443175d204f77a611fdb3ef2ec42759bdc2f1167368de24a4a7e7f1"
set "SRC=src\main.c src\avi.c src\video.c src\setupui.c src\install.c src\gencfg.c src\controls.c src\gametext.c src\disc\osfile.c src\disc\image.c src\disc\iso9660.c src\disc\cab.c src\disc\lzx.c src\disc\lzma.c src\disc\nsis.c src\disc\sha1.c src\view.c src\ekovm.c src\parallax.c src\player.c src\soft.c src\face.c src\dialog.c src\lossfade.c src\gasjet.c src\cloud.c src\sway.c src\sprite.c src\town.c src\wind.c src\flutter.c src\crate.c src\npc.c src\tool.c src\plant.c src\wand.c src\wandhud.c src\particle.c src\swarm.c src\splatbird.c src\dreamtank.c src\ride.c src\input.c src\pad.c src\collect.c src\voice.c src\text.c src\hud.c src\menu.c src\save.c src\sound.c src\audio.c src\way.c src\camera.c src\png.c src\inflate.c src\pngread.c src\texpack.c src\level\sts.c src\level\mat.c src\level\ins.c src\level\hsm.c src\level\gel.c src\level\anim.c src\level\ani.c src\render\rhi.c src\render\render_d3d11.c src\render\render_vk.c src\render\render_d3d9.c"
set "LIBS=-luser32 -lgdi32 -lshell32 -lkernel32 -lcomctl32 -lole32 -luuid"
rem zig cc targets the build machine's CPU unless told otherwise; plain x86-64 runs everywhere.
set "CPU=-target x86_64-windows-gnu -mcpu=baseline"
set "CFLAGS=-std=c99 -O2 -Wall -Wextra -DUNICODE -D_UNICODE"

call :find_zig || goto :fail

if /i "%~1"=="ekorun" (
    if not exist out mkdir out
    echo Building out\ekorun.exe ^(script VM test harness^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra %CPU% -o out\ekorun.exe src\ekorun.c src\ekovm.c || goto :fail
    echo Done: out\ekorun.exe
    exit /b 0
)

if /i "%~1"=="disctool" (
    if not exist out mkdir out
    echo Building out\disctool.exe ^(the disc reader alone, for tools\disctest.py^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -municode %CPU% -o out\disctool.exe tools\disctool.c src\inflate.c src\disc\osfile.c src\disc\image.c src\disc\iso9660.c src\disc\cab.c src\disc\lzx.c src\disc\lzma.c src\disc\nsis.c src\disc\sha1.c || goto :fail
    echo Done: out\disctool.exe
    exit /b 0
)

if /i "%~1"=="aviref" (
    if not exist build mkdir build
    echo Building build\aviref.exe ^(32-bit: Windows' own Cinepak and MS-ADPCM codecs, for tools\videocmp.py^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -municode -target x86-windows-gnu -mcpu=baseline -o build\aviref.exe tools\aviref.c -lavifil32 -lmsacm32 -lkernel32 || goto :fail
    echo Done: build\aviref.exe
    exit /b 0
)

if /i "%~1"=="padref" (
    if not exist build mkdir build
    echo Building build\padref.exe ^(32-bit: the original's pad code next to src\pad.c^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra -target x86-windows-gnu -mcpu=baseline -o build\padref.exe tools\padref.c -Wl,--image-base=0x10000000 -lkernel32 || goto :fail
    echo Done: build\padref.exe
    exit /b 0
)

if /i "%~1"=="vsout" (call :build_shaders || goto :fail
    echo Building build\vsout.exe ^(the HLSL side of tools\shadercmp.py^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra %CPU% -o build\vsout.exe tools\vsout.c -ld3d11 -luuid || goto :fail
    echo Done: build\vsout.exe
    exit /b 0)

if /i "%~1"=="rhitest" (call :build_shaders || goto :fail
    echo Building build\rhitest.exe ^(the render backends compared^)...
    %ZIG% cc -std=c99 -O2 -Wall -Wextra %CPU% -o build\rhitest.exe tools\rhitest.c src\png.c src\render\rhi.c src\render\render_d3d11.c src\render\render_vk.c src\render\render_d3d9.c -luser32 -lgdi32 -lkernel32 -luuid || goto :fail
    echo Done: build\rhitest.exe
    exit /b 0)

if /i "%~1"=="shaders" (call :build_shaders || goto :fail
    exit /b 0)
call :build_shim || goto :fail
if /i "%~1"=="shim" exit /b 0
call :build_shaders || goto :fail
if /i "%~1"=="dev" (
    if not exist out mkdir out
    echo Building out\strawberryre.exe ^(developer build^)...
    %ZIG% cc %CFLAGS% %CPU% -o out\strawberryre.exe %SRC% res\strawberryre.rc %LIBS% || goto :fail
    echo Done: out\strawberryre.exe
    exit /b 0
)

echo Building StrawberryRE.exe...
%ZIG% cc %CFLAGS% %CPU% -Wl,--subsystem,windows -o StrawberryRE.exe %SRC% res\strawberryre.rc %LIBS% || goto :fail
echo Done: StrawberryRE.exe
exit /b 0

:build_shaders
if not exist build\shaders mkdir build\shaders
echo Compiling src\shaders ^(tools\hlslc.c, d3dcompiler_47.dll^)...
%ZIG% cc -std=c99 -O2 -Wall -Wextra %CPU% -o build\hlslc.exe tools\hlslc.c || exit /b 1
build\hlslc.exe src\shaders\shaders.lst build\shaders\shaders_dxbc.h || exit /b 1
call :find_dxc || exit /b 1
echo Compiling src\shaders to SPIR-V ^(%DXC%^)...
build\hlslc.exe --spirv "%DXC%" src\shaders\shaders.lst build\shaders\shaders_spirv.h || exit /b 1
exit /b 0

:find_dxc
if exist "tools\dxc\%DXC_ZIP%\bin\x64\dxc.exe" (set "DXC=%CD%\tools\dxc\%DXC_ZIP%\bin\x64\dxc.exe" & exit /b 0)
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\dxc.exe" (set "DXC=%VULKAN_SDK%\Bin\dxc.exe" & exit /b 0)
for /f "delims=" %%p in ('where dxc.exe 2^>nul') do (set "DXC=%%p" & exit /b 0)
echo DXC %DXC_TAG% (the SPIR-V shader compiler, about 32 MB) is not here yet: downloading it from GitHub into tools\dxc ...
if not exist tools\dxc mkdir tools\dxc
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol='Tls12'; Invoke-WebRequest -Uri 'https://github.com/microsoft/DirectXShaderCompiler/releases/download/%DXC_TAG%/%DXC_ZIP%.zip' -OutFile 'tools\dxc\dxc.zip'; $s=[IO.File]::OpenRead('tools\dxc\dxc.zip'); $h=-join ([Security.Cryptography.SHA256]::Create().ComputeHash($s) | ForEach-Object { $_.ToString('x2') }); $s.Close(); if ($h -ne '%DXC_SHA%') { Remove-Item 'tools\dxc\dxc.zip'; throw 'SHA-256 of the download does not match' }" || exit /b 1
if not exist "tools\dxc\%DXC_ZIP%" mkdir "tools\dxc\%DXC_ZIP%"
tar -xf tools\dxc\dxc.zip -C "tools\dxc\%DXC_ZIP%" || exit /b 1
del tools\dxc\dxc.zip
if not exist "tools\dxc\%DXC_ZIP%\bin\x64\dxc.exe" (echo The DXC archive did not contain bin\x64\dxc.exe & exit /b 1)
set "DXC=%CD%\tools\dxc\%DXC_ZIP%\bin\x64\dxc.exe"
exit /b 0

:build_shim
if not exist build\original mkdir build\original
echo Building build\original\d3d9.dll ^(32-bit shim for the original Strawberry.exe^)...
%ZIG% cc -std=c99 -O2 -Wall -Wextra -target x86-windows-gnu -mcpu=baseline -shared -o build\original\d3d9.dll src\shim\d3d9_shim.c src\shim\renderlog.c src\shim\shot.c src\png.c src\shim\d3d9_shim.def -luser32 -lkernel32 || exit /b 1
exit /b 0

:find_zig
if exist "tools\zig\%ZIG_NAME%\zig.exe" (set ZIG="%CD%\tools\zig\%ZIG_NAME%\zig.exe" & exit /b 0)
where zig >nul 2>nul && (set "ZIG=zig" & exit /b 0)
python -m ziglang version >nul 2>nul && (set "ZIG=python -m ziglang" & exit /b 0)
echo Zig %ZIG_VER% (the C compiler, about 95 MB) is not here yet: downloading it from ziglang.org into tools\zig ...
if not exist tools\zig mkdir tools\zig
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol='Tls12'; Invoke-WebRequest -Uri 'https://ziglang.org/download/%ZIG_VER%/%ZIG_NAME%.zip' -OutFile 'tools\zig\zig.zip'; $s=[IO.File]::OpenRead('tools\zig\zig.zip'); $h=-join ([Security.Cryptography.SHA256]::Create().ComputeHash($s) | ForEach-Object { $_.ToString('x2') }); $s.Close(); if ($h -ne '%ZIG_SHA%') { Remove-Item 'tools\zig\zig.zip'; throw 'SHA-256 of the download does not match' }" || exit /b 1
tar -xf tools\zig\zig.zip -C tools\zig || exit /b 1
del tools\zig\zig.zip
if not exist "tools\zig\%ZIG_NAME%\zig.exe" (echo The Zig archive did not contain %ZIG_NAME%\zig.exe & exit /b 1)
set ZIG="%CD%\tools\zig\%ZIG_NAME%\zig.exe"
exit /b 0

:fail
echo.
echo Build FAILED.
exit /b 1
