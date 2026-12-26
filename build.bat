@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

set "GCC=gcc"
set "GCC32=i686-w64-mingw32-gcc"
set "WINDRES=windres"
if exist "..\Rigby\toolchain\w64devkit\bin\gcc.exe" (
    set "GCC=..\Rigby\toolchain\w64devkit\bin\gcc.exe"
    set "GCC32=..\Rigby\toolchain\w64devkit\bin\i686-w64-mingw32-gcc.exe"
    set "WINDRES=..\Rigby\toolchain\w64devkit\bin\windres.exe"
) else if exist "toolchain\w64devkit\bin\gcc.exe" (
    set "GCC=toolchain\w64devkit\bin\gcc.exe"
    set "GCC32=toolchain\w64devkit\bin\i686-w64-mingw32-gcc.exe"
    set "WINDRES=toolchain\w64devkit\bin\windres.exe"
)

echo [RATA] Using compiler: %GCC%
if not exist "bin" mkdir "bin"

set "STAGE=%TEMP%\rata_build_stage"
if not exist "%STAGE%" mkdir "%STAGE%"

echo [RATA] Compiling app icon resource...
"%WINDRES%" src\ui\rata.rc -O coff -o "%STAGE%\rata_res.o"
if errorlevel 1 (
    echo [ERROR] Failed to compile rata.rc
    exit /b 1
)

echo [RATA] Building bin\rata.exe...
"%GCC%" -std=c99 -O3 -fno-math-errno -fno-trapping-math -Wa,-muse-unaligned-vector-move -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE -I src ^
    src\app\rata_main.c ^
    src\common\rata_config.c ^
    src\common\rata_text.c ^
    src\common\rata_graph.c ^
    src\common\rata_variant.c ^
    src\common\rata_tables.c ^
    src\common\rata_arrange.c ^
    src\common\rata_room.c ^
    src\common\rata_trigger.c ^
    src\common\rata_asio_reg.c ^
    src\audio\rata_devices.c ^
    src\audio\rata_enhance.c ^
    src\audio\rata_simplify.c ^
    src\audio\rata_pitchx.c ^
    src\audio\rata_dehum.c ^
    src\audio\rata_voice.c ^
    src\audio\rata_notesrc.c ^
    src\audio\rata_autotune.c ^
    src\audio\rata_vocoder.c ^
    src\audio\rata_tonality.c ^
    src\audio\rata_saturation.c ^
    src\audio\rata_repair.c ^
    src\audio\rata_match.c ^
    src\audio\rata_midi.c ^
    src\audio\processors\rata_proc.c ^
    src\audio\processors\rata_proc_tuner.c ^
    src\audio\processors\rata_proc_loudness.c ^
    src\audio\processors\rata_proc_autotune.c ^
    src\audio\processors\rata_proc_vocoder.c ^
    src\audio\processors\rata_proc_vibrato.c ^
    src\audio\processors\rata_proc_pitchx.c ^
    src\audio\processors\rata_proc_hum.c ^
    src\audio\processors\rata_proc_eq.c ^
    src\audio\processors\rata_proc_equalizer.c ^
    src\audio\processors\rata_proc_denoise.c ^
    src\audio\processors\rata_proc_normalize.c ^
    src\audio\processors\rata_proc_gain.c ^
    src\common\rata_fx.c ^
    src\audio\processors\rata_fxdsp.c ^
    src\audio\processors\rata_proc_drive.c ^
    src\audio\processors\rata_proc_delay.c ^
    src\audio\processors\rata_proc_reverb.c ^
    src\audio\processors\rata_proc_mic.c ^
    src\audio\processors\rata_proc_transient.c ^
    src\audio\processors\rata_proc_dynamics.c ^
    src\audio\processors\rata_proc_gate.c ^
    src\audio\processors\rata_proc_modulation.c ^
    src\audio\processors\rata_proc_filter.c ^
    src\audio\processors\rata_proc_fx.c ^
    src\audio\rata_resample.c ^
    src\audio\rata_wasapi.c ^
    src\audio\rata_audio.c ^
    src\video\rata_screen.c ^
    src\video\rata_screen_cam.c ^
    src\video\rata_screen_drawn.c ^
    src\video\rata_screen_venc.c ^
    src\video\rata_screen_ana.c ^
    src\video\rata_gpu.c ^
    src\video\rata_wgc.c ^
    src\video\rata_vfx.c ^
    src\video\rata_camlog.c ^
    src\video\rata_simplify_v.c ^
    src\media\rata_mfile.c ^
    src\media\rata_wav.c ^
    src\media\rata_flac.c ^
    src\media\rata_gif.c ^
    src\media\rata_jpeg.c ^
    src\media\rata_webp.c ^
    src\media\rata_deflate.c ^
    src\media\rata_hdr.c ^
    src\media\rata_image.c ^
    src\media\rata_jxl.c ^
    src\media\rata_av1_core.c ^
    src\media\rata_av1.c ^
    src\media\rata_av1_video.c ^
    src\media\rata_av2.c ^
    src\media\rata_avif.c ^
    src\media\rata_avi.c ^
    src\media\rata_mp4.c ^
    src\video\rata_export.c ^
    src\video\rata_stream.c ^
    src\video\rata_netvid.c ^
    src\video\rata_media.c ^
    src\stream\rata_net.c ^
    src\net\rata_lan.c ^
    src\net\rata_seal.c ^
    src\net\rata_share.c ^
    src\net\rata_remote.c ^
    src\net\rata_files.c ^
    src\stream\rata_rtmp.c ^
    src\stream\rata_avenc.c ^
    src\stream\rata_videnc.c ^
    src\vcam\rata_vcam.c ^
    src\ui\rata_draw.c ^
    src\ui\rata_uigpu.c ^
    src\ui\rata_svg_icons.c ^
    src\ui\rata_canvas.c ^
    src\ui\rata_menu.c ^
    src\ui\rata_notes.c ^
    src\ui\rata_hotkeys.c ^
    src\ui\rata_varpanel.c ^
    src\ui\rata_analyzer.c ^
    src\ui\rata_diagnosis.c ^
    src\ui\rata_match_view.c ^
    src\ui\rata_team.c src\ui\rata_shot.c ^
    src\ui\rata_underlay.c ^
    src\ui\rata_catalog.c ^
    src\ui\rata_library.c ^
    src\ui\rata_textedit.c ^
    src\ui\rata_undo.c ^
    src\ui\rata_window.c ^
    src\ui\rata_win_edit.c ^
    src\ui\rata_win_modal.c ^
    src\ui\rata_win_library.c ^
    src\ui\rata_win_actions.c ^
    src\ui\rata_win_insp.c ^
    src\ui\rata_win_fxui.c ^
    src\ui\rata_win_keys.c ^
    src\ui\rata_win_share.c ^
    "%STAGE%\rata_res.o" ^
    -o bin\rata.exe ^
    -lm -luser32 -lgdi32 -lole32 -luuid -lshell32 -ladvapi32 -lavrt -lcomdlg32 -lwindowscodecs -lwinmm -ld3d11 -ldxgi -lmf -lmfplat -lmfreadwrite -lmfuuid -ldwmapi -lcrypt32 -lws2_32 -lbcrypt -lsecur32 -loleaut32 -lstrmiids -lhid -municode -mwindows
set "BUILD_ERR=%ERRORLEVEL%"

rmdir /s /q "%STAGE%" 2>nul

if not "%BUILD_ERR%"=="0" (
    echo [ERROR] Failed to build bin\rata.exe
    exit /b 1
)

echo [RATA] Building bin\RataCam64.dll (RATA Camera source)...
"%GCC%" -std=c99 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE -I src -shared -static-libgcc ^
    src\vcam\rata_vcam_dll.c ^
    -o bin\RataCam64.dll ^
    -lmfplat -lmfuuid -lole32 -luuid -ladvapi32
if errorlevel 1 (
    echo [ERROR] Failed to build bin\RataCam64.dll
    exit /b 1
)

echo [RATA] Building bin\RataAsio64.dll...
"%GCC%" -std=c99 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE -I src -shared -static-libgcc ^
    src\asio\rata_asio_dll.c ^
    src\audio\rata_resample.c ^
    src\common\rata_asio_reg.c ^
    src\asio\rata_asio64.def ^
    -o bin\RataAsio64.dll ^
    -ladvapi32 -lshell32 -lavrt -luser32 -lole32 -luuid
if errorlevel 1 (
    echo [ERROR] Failed to build bin\RataAsio64.dll
    exit /b 1
)

echo [RATA] Building bin\RataAsio32.dll...
"%GCC32%" -std=c99 -O2 -Wall -Wextra -D_WIN32_WINNT=0x0A00 -DUNICODE -D_UNICODE -I src -shared -static-libgcc -Wl,--kill-at ^
    src\asio\rata_asio_dll.c ^
    src\audio\rata_resample.c ^
    src\common\rata_asio_reg.c ^
    src\asio\rata_asio32.def ^
    -o bin\RataAsio32.dll ^
    -ladvapi32 -lshell32 -lavrt -luser32 -lole32 -luuid
if errorlevel 1 (
    echo [ERROR] Failed to build bin\RataAsio32.dll
    exit /b 1
)

echo [RATA] Build succeeded!
echo   - bin\rata.exe
echo   - bin\RataCam64.dll
echo   - bin\RataAsio64.dll
echo   - bin\RataAsio32.dll
