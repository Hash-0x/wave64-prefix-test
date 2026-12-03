@echo off
rem Compila shaders y programa en build\bin, sin CMake.
setlocal
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -products * -latest -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "SRC=%~dp0."
set "OUT=%~dp0build\bin"
if not exist "%OUT%\shaders" mkdir "%OUT%\shaders"
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\prefix_logical64.cso" "%SRC%\shaders\prefix_logical64.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NO_BARRIERS=1 -Fo "%OUT%\shaders\prefix_logical64_nobarrier.cso" "%SRC%\shaders\prefix_logical64.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\prefix_wave_default.cso" "%SRC%\shaders\prefix_wave.hlsl" || exit /b 1
dxc -T cs_6_6 -E main -HV 2021 -D NATIVE_WAVE64=1 -Fo "%OUT%\shaders\prefix_wave_native64.cso" "%SRC%\shaders\prefix_wave.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\divergence_logical64.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\divergence_logical256.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D PHYSICAL=1 -Fo "%OUT%\shaders\divergence_wave.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -Fo "%OUT%\shaders\nested_logical64.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\nested_logical256.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\nested_wave.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\float_logical64.cso" "%SRC%\shaders\floats.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D PHYSICAL=1 -Fo "%OUT%\shaders\float_wave.cso" "%SRC%\shaders\floats.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\float_divergence_logical64.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D PHYSICAL=1 -Fo "%OUT%\shaders\float_divergence_wave.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\float_logical256.cso" "%SRC%\shaders\floats.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\float_divergence_logical256.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\prefix_logical256.cso" "%SRC%\shaders\prefix_logical64.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D GROUP_SIZE=256 -D NO_BARRIERS=1 -Fo "%OUT%\shaders\prefix_logical256_nobarrier.cso" "%SRC%\shaders\prefix_logical64.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -Fo "%OUT%\shaders\float_nested_logical64.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\float_nested_logical256.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D NESTED=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\float_nested_wave.cso" "%SRC%\shaders\float_divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DEEP=1 -Fo "%OUT%\shaders\deep_logical64.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DEEP=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\deep_logical256.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DEEP=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\deep_wave.cso" "%SRC%\shaders\divergence.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -Fo "%OUT%\shaders\special_preserve_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_preserve_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D PHYSICAL=1 -Fo "%OUT%\shaders\special_preserve_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -Fo "%OUT%\shaders\special_ftz_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_ftz_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\special_ftz_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -Fo "%OUT%\shaders\half_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\half_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\half_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D HALF=1 -D MINPREC=1 -Fo "%OUT%\shaders\min16_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -Fo "%OUT%\shaders\special_preserve_div_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_preserve_div_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\special_preserve_div_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -Fo "%OUT%\shaders\special_ftz_div_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_ftz_div_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\special_ftz_div_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -Fo "%OUT%\shaders\half_div_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\half_div_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\half_div_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -D NESTED=1 -Fo "%OUT%\shaders\special_preserve_nested_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_preserve_nested_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm preserve -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\special_preserve_nested_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1 -Fo "%OUT%\shaders\special_ftz_nested_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\special_ftz_nested_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\special_ftz_nested_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1 -Fo "%OUT%\shaders\half_nested_logical64.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256 -Fo "%OUT%\shaders\half_nested_logical256.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_2 -E main -HV 2021 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1 -Fo "%OUT%\shaders\half_nested_wave.cso" "%SRC%\shaders\specials.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\stream_read.cso" "%SRC%\shaders\stream_read.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\bc_read.cso" "%SRC%\shaders\bc_read.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\filter.cso" "%SRC%\shaders\filter.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\emulate_hw.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D FILTER=1 -Fo "%OUT%\shaders\emulate_filter.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DECODE=1 -Fo "%OUT%\shaders\emulate_nvidia.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DECODE=2 -Fo "%OUT%\shaders\emulate_amd.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D DECODE=3 -Fo "%OUT%\shaders\emulate_prep.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D EMPTY=1 -Fo "%OUT%\shaders\emulate_empty.cso" "%SRC%\shaders\emulate.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\lod_grad.cso" "%SRC%\shaders\lod.hlsl" || exit /b 1
dxc -T cs_6_6 -E main -HV 2021 -D AUTO=1 -Fo "%OUT%\shaders\lod_auto.cso" "%SRC%\shaders\lod.hlsl" || exit /b 1
dxc -T vs_6_0 -E main -HV 2021 -D VERTEX=1 -Fo "%OUT%\shaders\raster_vs.cso" "%SRC%\shaders\raster.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\raster_ps.cso" "%SRC%\shaders\raster.hlsl" || exit /b 1
dxc -T vs_6_0 -E main -HV 2021 -D VERTEX=1 -Fo "%OUT%\shaders\output_vs.cso" "%SRC%\shaders\output.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\output_ps.cso" "%SRC%\shaders\output.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -D DEPTH=1 -Fo "%OUT%\shaders\output_ps_depth.cso" "%SRC%\shaders\output.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -D RESOLVE=1 -Fo "%OUT%\shaders\output_ps_resolve.cso" "%SRC%\shaders\output.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -D COMPOSE=1 -Fo "%OUT%\shaders\output_ps_compose.cso" "%SRC%\shaders\output.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\cache_ps.cso" "%SRC%\shaders\cache.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D COMPUTE=1 -Fo "%OUT%\shaders\cache_cs.cso" "%SRC%\shaders\cache.hlsl" || exit /b 1
dxc -T ms_6_5 -E main -HV 2021 -D MESH=1 -Fo "%OUT%\shaders\cache_ms.cso" "%SRC%\shaders\cache.hlsl" || exit /b 1
dxc -T ps_6_0 -E main -HV 2021 -D BIG=400 -Fo "%OUT%\shaders\cache_ps_big.cso" "%SRC%\shaders\cache.hlsl" || exit /b 1
dxc -T cs_6_0 -E main -HV 2021 -D COMPUTE=1 -D BIG=400 -Fo "%OUT%\shaders\cache_cs_big.cso" "%SRC%\shaders\cache.hlsl" || exit /b 1
if /I "%~1"=="--rdna2-probe" (
    python -B "%SRC%\tools\rdna2\test_translate.py" || exit /b 1
    python "%SRC%\tools\rdna2\translate.py" "%SRC%\tools\rdna2\readlane40.bin" "%OUT%\rdna2_readlane40.hlsl" || exit /b 1
    dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_readlane40.cso" "%OUT%\rdna2_readlane40.hlsl" || exit /b 1
    python "%SRC%\tools\rdna2\translate.py" "%SRC%\tools\rdna2\split_wave64.bin" "%OUT%\rdna2_split_wave64.hlsl" || exit /b 1
    dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_split_wave64.cso" "%OUT%\rdna2_split_wave64.hlsl" || exit /b 1
    python "%SRC%\tools\rdna2\translate.py" --group-size 128 "%SRC%\tools\rdna2\lds_swap_wave64.bin" "%OUT%\rdna2_lds_swap_wave64.hlsl" || exit /b 1
    dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_lds_swap_wave64.cso" "%OUT%\rdna2_lds_swap_wave64.hlsl" || exit /b 1
    python -B "%SRC%\tools\rdna2\translate.py" --group-size 128 --global-buffers "%SRC%\tools\rdna2\global_lds_wave64.bin" "%OUT%\rdna2_global_lds_wave64.hlsl" || exit /b 1
    dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_global_lds_wave64.cso" "%OUT%\rdna2_global_lds_wave64.hlsl" || exit /b 1
    if /I "%~2"=="--hsaco" (
        python -B "%SRC%\tools\rdna2\test_hsaco.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel global_lds_hsaco "%SRC%\tools\rdna2\global_lds_hsaco.hsaco" "%OUT%\rdna2_global_lds_hsaco.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_global_lds_hsaco.cso" "%OUT%\rdna2_global_lds_hsaco.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_pointwise.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_uniform_loop.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel uniform_loop "%SRC%\tools\rdna2\uniform_loop.hsaco" "%OUT%\rdna2_uniform_loop.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_uniform_loop.cso" "%OUT%\rdna2_uniform_loop.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_divergent_loop.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel divergent_loop "%SRC%\tools\rdna2\divergent_loop.hsaco" "%OUT%\rdna2_divergent_loop.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_divergent_loop.cso" "%OUT%\rdna2_divergent_loop.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_fused_exchange.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel fused_exchange "%SRC%\tools\rdna2\fused_exchange.hsaco" "%OUT%\rdna2_fused_exchange.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_fused_exchange.cso" "%OUT%\rdna2_fused_exchange.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_night_grade.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel night_grade "%SRC%\tools\rdna2\night_grade.hsaco" "%OUT%\rdna2_night_grade.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_night_grade.cso" "%OUT%\rdna2_night_grade.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_night_scene.cso" "%SRC%\shaders\rdna2_night_scene.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel night_grade --texture2d "%SRC%\tools\rdna2\night_grade.hsaco" "%OUT%\rdna2_night_grade_texture.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_night_grade_texture.cso" "%OUT%\rdna2_night_grade_texture.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_image2d.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel night_grade_image "%SRC%\tools\rdna2\night_grade_image.hsaco" "%OUT%\rdna2_night_grade_image.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_night_grade_image.cso" "%OUT%\rdna2_night_grade_image.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_motion_edges.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel motion_edges "%SRC%\tools\rdna2\motion_edges.hsaco" "%OUT%\rdna2_motion_edges.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_motion_edges.cso" "%OUT%\rdna2_motion_edges.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_luxcore_linear.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel LinearToneMap_Apply "%SRC%\tools\rdna2\luxcore_linear.hsaco" "%OUT%\rdna2_luxcore_linear.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_luxcore_linear.cso" "%OUT%\rdna2_luxcore_linear.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_luxcore_gaussian.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel GaussianBlur3x3FilterPlugin_FilterX "%SRC%\tools\rdna2\luxcore_gaussian.hsaco" "%OUT%\rdna2_luxcore_blur_x.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate.py" --kernel GaussianBlur3x3FilterPlugin_FilterY "%SRC%\tools\rdna2\luxcore_gaussian.hsaco" "%OUT%\rdna2_luxcore_blur_y.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_luxcore_blur_x.cso" "%OUT%\rdna2_luxcore_blur_x.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_luxcore_blur_y.cso" "%OUT%\rdna2_luxcore_blur_y.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_edge_fixture.cso" "%SRC%\shaders\rdna2_edge_fixture.hlsl" || exit /b 1
        dxc -T cs_6_0 -E main -HV 2021 -D RDNA2_TEXTURE_TARGET=1 -Fo "%OUT%\shaders\rdna2_night_scene_texture.cso" "%SRC%\shaders\rdna2_night_scene.hlsl" || exit /b 1
        dxc -T vs_6_0 -E mesh_vs -HV 2021 -Fo "%OUT%\shaders\rdna2_3d_mesh_vs.cso" "%SRC%\shaders\rdna2_scrapyard_3d.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mesh_ps -HV 2021 -Fo "%OUT%\shaders\rdna2_3d_mesh_ps.cso" "%SRC%\shaders\rdna2_scrapyard_3d.hlsl" || exit /b 1
        dxc -T vs_6_0 -E sky_vs -HV 2021 -Fo "%OUT%\shaders\rdna2_3d_sky_vs.cso" "%SRC%\shaders\rdna2_scrapyard_3d.hlsl" || exit /b 1
        dxc -T ps_6_0 -E sky_ps -HV 2021 -Fo "%OUT%\shaders\rdna2_3d_sky_ps.cso" "%SRC%\shaders\rdna2_scrapyard_3d.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\test_graphics.py" || exit /b 1
        for %%S in (vs ps) do (
            python -B "%SRC%\tools\rdna2\translate_graphics.py" --stage %%S --entry camera_color_%%S "%SRC%\tools\rdna2\camera_color_%%S.o" "%OUT%\rdna2_camera_pal_%%S.hlsl" || exit /b 1
            dxc -T %%S_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_camera_pal_%%S.cso" "%OUT%\rdna2_camera_pal_%%S.hlsl" || exit /b 1
            dxc -T %%S_6_0 -E reference_%%S -HV 2021 -Fo "%OUT%\shaders\rdna2_camera_ref_%%S.cso" "%SRC%\shaders\rdna2_camera_color_reference.hlsl" || exit /b 1
        )
        python -B "%SRC%\tools\rdna2\test_radv_fog.py" || exit /b 1
        python -B "%SRC%\tools\rdna2\translate_radv_fog.py" "%SRC%\tools\rdna2\vkquake_fog_gfx1030.bin" "%OUT%\rdna2_vkquake_fog.hlsl" || exit /b 1
        dxc -T ps_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_vkquake_fog.cso" "%OUT%\rdna2_vkquake_fog.hlsl" || exit /b 1
        dxc -T vs_6_0 -E quake_probe_vs -HV 2021 -Fo "%OUT%\shaders\rdna2_vkquake_probe_vs.cso" "%SRC%\shaders\rdna2_vkquake_reference.hlsl" || exit /b 1
        dxc -T ps_6_0 -E quake_fog_reference -HV 2021 -Fo "%OUT%\shaders\rdna2_vkquake_ref_ps.cso" "%SRC%\shaders\rdna2_vkquake_reference.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\stk\lift.py" "%SRC%\tools\rdna2\stk\stk-gfx1030.bin" hlsl "%OUT%\rdna2_stk.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mainPS -Ges -Fo "%OUT%\shaders\rdna2_stk_ps.cso" "%OUT%\rdna2_stk.hlsl" || exit /b 1
        dxc -T vs_6_0 -E stk_vs -Ges -Fo "%OUT%\shaders\rdna2_stk_vs.cso" "%SRC%\shaders\rdna2_stk_reference.hlsl" || exit /b 1
        dxc -T ps_6_0 -E stk_reference -Ges -Fo "%OUT%\shaders\rdna2_stk_ref_ps.cso" "%SRC%\shaders\rdna2_stk_reference.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\openmw\lift.py" "%SRC%\tools\rdna2\openmw\openmw-fresnel-gfx1030.bin" hlsl "%OUT%\rdna2_openmw.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mainPS -Ges -Fo "%OUT%\shaders\rdna2_openmw_ps.cso" "%OUT%\rdna2_openmw.hlsl" || exit /b 1
        dxc -T ps_6_0 -E openmw_reference -Ges -Fo "%OUT%\shaders\rdna2_openmw_ref_ps.cso" "%SRC%\shaders\rdna2_openmw_reference.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\openmw-ripples\lift.py" "%SRC%\tools\rdna2\openmw-ripples\gfx1030.bin" hlsl "%OUT%\rdna2_ripples.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mainPS -Ges -Fo "%OUT%\shaders\rdna2_ripples_ps.cso" "%OUT%\rdna2_ripples.hlsl" || exit /b 1
        dxc -T ps_6_0 -E ripples_reference -Ges -Fo "%OUT%\shaders\rdna2_ripples_ref_ps.cso" "%SRC%\shaders\rdna2_ripples_reference.hlsl" || exit /b 1
        copy /Y "%OUT%\rdna2_openmw.hlsl" "%OUT%\pond_fresnel.generated.hlsl" >nul || exit /b 1
        dxc -T ps_6_0 -E pond_ps -Ges -Fo "%OUT%\shaders\rdna2_pond_ref_ps.cso" "%SRC%\shaders\rdna2_openmw_pond.hlsl" || exit /b 1
        dxc -T ps_6_0 -E pond_ps -Ges -D LIFTED_FRESNEL=1 -I "%OUT%" -Fo "%OUT%\shaders\rdna2_pond_ps.cso" "%SRC%\shaders\rdna2_openmw_pond.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\openmw-ripples\lift.py" "%SRC%\tools\rdna2\openmw-impact\gfx1030.bin" hlsl "%OUT%\rdna2_impact.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mainPS -Ges -Fo "%OUT%\shaders\rdna2_impact_ps.cso" "%OUT%\rdna2_impact.hlsl" || exit /b 1
        dxc -T ps_6_0 -E impact_reference -Ges -Fo "%OUT%\shaders\rdna2_impact_ref_ps.cso" "%SRC%\shaders\rdna2_openmw_impact_reference.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\openmw-impact\lift_dynamic.py" "%SRC%\tools\rdna2\openmw-impact\dynamic-gfx1030.bin" hlsl "%OUT%\rdna2_dynamic_impact.hlsl" || exit /b 1
        dxc -T ps_6_0 -E mainPS -Ges -Fo "%OUT%\shaders\rdna2_impact_dynamic_ps.cso" "%OUT%\rdna2_dynamic_impact.hlsl" || exit /b 1
        dxc -T ps_6_0 -E impact_dynamic_reference -Ges -Fo "%OUT%\shaders\rdna2_impact_dynamic_ref_ps.cso" "%SRC%\shaders\rdna2_openmw_dynamic_impact_reference.hlsl" || exit /b 1
        python -B "%SRC%\tools\rdna2\openmw-compute\lift.py" "%SRC%\tools\rdna2\openmw-compute\gfx1030.bin" hlsl "%OUT%\rdna2_openmw_compute.hlsl" || exit /b 1
        dxc -T cs_6_0 -E mainCS -Ges -Fo "%OUT%\shaders\rdna2_openmw_compute.cso" "%OUT%\rdna2_openmw_compute.hlsl" || exit /b 1
        dxc -T cs_6_0 -E compute_reference -Ges -Fo "%OUT%\shaders\rdna2_openmw_compute_ref.cso" "%SRC%\shaders\rdna2_openmw_compute_reference.hlsl" || exit /b 1
        cl /nologo /std:c++17 /EHsc /O2 /W4 /permissive- /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX "%SRC%\src\rdna2_night_textures.cpp" /Fo:"%OUT%\rdna2_night_textures.obj" /Fe:"%OUT%\rdna2_night_textures.exe" /link d3d12.lib dxgi.lib || exit /b 1
        for %%K in (pointwise_parity pointwise_threshold) do (
            python -B "%SRC%\tools\rdna2\translate.py" --kernel %%K "%SRC%\tools\rdna2\pointwise.hsaco" "%OUT%\rdna2_%%K.hlsl" || exit /b 1
            dxc -T cs_6_0 -E main -HV 2021 -Fo "%OUT%\shaders\rdna2_%%K.cso" "%OUT%\rdna2_%%K.hlsl" || exit /b 1
        )
    )
)
cl /nologo /std:c++17 /EHsc /O2 /W4 /permissive- /utf-8 /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX "%SRC%\src\main.cpp" /Fo:"%OUT%\\" /Fe:"%OUT%\wave64_prefix_test.exe" /link d3d12.lib dxgi.lib || exit /b 1
echo BUILD OK
