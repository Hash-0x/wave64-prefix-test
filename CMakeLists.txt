cmake_minimum_required(VERSION 3.20)
project(Wave64PrefixTest LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "Este proyecto solo compila en Windows (Direct3D 12).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- DirectX Shader Compiler -------------------------------------------------
# Orden de búsqueda: -DDXC_EXECUTABLE=..., variable de entorno DXC_DIR, el SDK que
# configura la Developer PowerShell y el que elige el generador de Visual Studio.
set(PF86 "ProgramFiles(x86)")
find_program(DXC_EXECUTABLE dxc
  HINTS "$ENV{DXC_DIR}" "$ENV{WindowsSdkVerBinPath}x64"
        "$ENV{${PF86}}/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
  DOC "Ruta a dxc.exe (DirectX Shader Compiler)")
if(NOT DXC_EXECUTABLE)
  message(FATAL_ERROR
    "No se encontró dxc.exe. Abre la Developer PowerShell de Visual Studio "
    "o pasa -DDXC_EXECUTABLE=C:/ruta/a/dxc.exe")
endif()
message(STATUS "DXC: ${DXC_EXECUTABLE}")

# El ejecutable y los shaders van a build/bin (sin subcarpeta Release/Debug:
# la expresión $<0:> evita que el generador de Visual Studio la añada).
set(OUT_DIR    "${CMAKE_BINARY_DIR}/bin")
set(SHADER_OUT "${OUT_DIR}/shaders")
set(SHADER_OUTPUTS "")

function(add_cs_shader NAME SRC PROFILE)
  set(OUT "${SHADER_OUT}/${NAME}.cso")
  add_custom_command(
    OUTPUT  "${OUT}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADER_OUT}"
    COMMAND "${DXC_EXECUTABLE}" -T ${PROFILE} -E main -HV 2021 ${ARGN}
            -Fo "${OUT}" "${CMAKE_CURRENT_SOURCE_DIR}/${SRC}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/common.hlsli"
    COMMENT "DXC ${PROFILE}: ${SRC} -> ${NAME}.cso"
    VERBATIM)
  set(SHADER_OUTPUTS ${SHADER_OUTPUTS} "${OUT}" PARENT_SCOPE)
endfunction()

# Ruta 2 (principal): 64 hilos lógicos con groupshared y barreras.
add_cs_shader(prefix_logical64     shaders/prefix_logical64.hlsl cs_6_0)
add_cs_shader(prefix_logical256    shaders/prefix_logical64.hlsl cs_6_0 -D GROUP_SIZE=256)
# Línea base de --bench: la misma ruta sin barreras (resultado incorrecto a propósito).
add_cs_shader(prefix_logical64_nobarrier  shaders/prefix_logical64.hlsl cs_6_0 -D NO_BARRIERS=1)
add_cs_shader(prefix_logical256_nobarrier shaders/prefix_logical64.hlsl cs_6_0 -D NO_BARRIERS=1 -D GROUP_SIZE=256)
# Divergencia: operaciones de onda dentro de ramas y bucles.
add_cs_shader(divergence_logical64 shaders/divergence.hlsl cs_6_0)
add_cs_shader(divergence_logical256 shaders/divergence.hlsl cs_6_0 -D GROUP_SIZE=256)
add_cs_shader(divergence_wave      shaders/divergence.hlsl cs_6_0 -D PHYSICAL=1)
# Bucles anidados.
add_cs_shader(nested_logical64  shaders/divergence.hlsl cs_6_0 -D NESTED=1)
add_cs_shader(nested_logical256 shaders/divergence.hlsl cs_6_0 -D NESTED=1 -D GROUP_SIZE=256)
add_cs_shader(nested_wave       shaders/divergence.hlsl cs_6_0 -D NESTED=1 -D PHYSICAL=1)
# Floats.
add_cs_shader(float_logical64 shaders/floats.hlsl cs_6_0)
add_cs_shader(float_logical256 shaders/floats.hlsl cs_6_0 -D GROUP_SIZE=256)
add_cs_shader(float_wave      shaders/floats.hlsl cs_6_0 -D PHYSICAL=1)
# Floats con divergencia.
add_cs_shader(float_divergence_logical64 shaders/float_divergence.hlsl cs_6_0)
add_cs_shader(float_divergence_logical256 shaders/float_divergence.hlsl cs_6_0 -D GROUP_SIZE=256)
add_cs_shader(float_divergence_wave      shaders/float_divergence.hlsl cs_6_0 -D PHYSICAL=1)
# Floats en bucles anidados.
add_cs_shader(float_nested_logical64  shaders/float_divergence.hlsl cs_6_0 -D NESTED=1)
add_cs_shader(float_nested_logical256 shaders/float_divergence.hlsl cs_6_0 -D NESTED=1 -D GROUP_SIZE=256)
add_cs_shader(float_nested_wave       shaders/float_divergence.hlsl cs_6_0 -D NESTED=1 -D PHYSICAL=1)
# Tres niveles de bucle con return.
add_cs_shader(deep_logical64  shaders/divergence.hlsl cs_6_0 -D DEEP=1)
add_cs_shader(deep_logical256 shaders/divergence.hlsl cs_6_0 -D DEEP=1 -D GROUP_SIZE=256)
add_cs_shader(deep_wave       shaders/divergence.hlsl cs_6_0 -D DEEP=1 -D PHYSICAL=1)
# NaN, infinitos, denormales y 16 bits.
add_cs_shader(special_preserve_logical64 shaders/specials.hlsl cs_6_2 -denorm preserve)
add_cs_shader(special_preserve_logical256 shaders/specials.hlsl cs_6_2 -denorm preserve -D GROUP_SIZE=256)
add_cs_shader(special_preserve_wave shaders/specials.hlsl cs_6_2 -denorm preserve -D PHYSICAL=1)
add_cs_shader(special_ftz_logical64 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1)
add_cs_shader(special_ftz_logical256 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D GROUP_SIZE=256)
add_cs_shader(special_ftz_wave shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D PHYSICAL=1)
add_cs_shader(half_logical64 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1)
add_cs_shader(half_logical256 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D GROUP_SIZE=256)
add_cs_shader(half_wave shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D PHYSICAL=1)
add_cs_shader(min16_logical64 shaders/specials.hlsl cs_6_0 -D HALF=1 -D MINPREC=1)
# Casos especiales con divergencia.
add_cs_shader(special_preserve_div_logical64 shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1)
add_cs_shader(special_preserve_div_logical256 shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1 -D GROUP_SIZE=256)
add_cs_shader(special_preserve_div_wave shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1 -D PHYSICAL=1)
add_cs_shader(special_ftz_div_logical64 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1)
add_cs_shader(special_ftz_div_logical256 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D GROUP_SIZE=256)
add_cs_shader(special_ftz_div_wave shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D PHYSICAL=1)
add_cs_shader(half_div_logical64 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1)
add_cs_shader(half_div_logical256 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D GROUP_SIZE=256)
add_cs_shader(half_div_wave shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D PHYSICAL=1)
# Casos especiales en bucles anidados.
add_cs_shader(special_preserve_nested_logical64 shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1 -D NESTED=1)
add_cs_shader(special_preserve_nested_logical256 shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256)
add_cs_shader(special_preserve_nested_wave shaders/specials.hlsl cs_6_2 -denorm preserve -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1)
add_cs_shader(special_ftz_nested_logical64 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1)
add_cs_shader(special_ftz_nested_logical256 shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256)
add_cs_shader(special_ftz_nested_wave shaders/specials.hlsl cs_6_2 -denorm ftz -D FTZ=1 -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1)
add_cs_shader(half_nested_logical64 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1)
add_cs_shader(half_nested_logical256 shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1 -D GROUP_SIZE=256)
add_cs_shader(half_nested_wave shaders/specials.hlsl cs_6_2 -enable-16bit-types -D HALF=1 -D DIVERGENT=1 -D NESTED=1 -D PHYSICAL=1)
# Streaming (H2).
add_cs_shader(stream_read shaders/stream_read.hlsl cs_6_0)
# Texturas BC y filtrado (H3).
add_cs_shader(bc_read shaders/bc_read.hlsl cs_6_0)
add_cs_shader(filter  shaders/filter.hlsl  cs_6_0)
add_cs_shader(raster_vs shaders/raster.hlsl vs_6_0 -D VERTEX=1)
add_cs_shader(raster_ps shaders/raster.hlsl ps_6_0)
add_cs_shader(output_vs shaders/output.hlsl vs_6_0 -D VERTEX=1)
add_cs_shader(output_ps shaders/output.hlsl ps_6_0)
add_cs_shader(output_ps_depth shaders/output.hlsl ps_6_0 -D DEPTH=1)
add_cs_shader(output_ps_resolve shaders/output.hlsl ps_6_0 -D RESOLVE=1)
add_cs_shader(output_ps_compose shaders/output.hlsl ps_6_0 -D COMPOSE=1)
add_cs_shader(cache_ps shaders/cache.hlsl ps_6_0)
add_cs_shader(cache_cs shaders/cache.hlsl cs_6_0 -D COMPUTE=1)
add_cs_shader(cache_ms shaders/cache.hlsl ms_6_5 -D MESH=1)
add_cs_shader(cache_ps_big shaders/cache.hlsl ps_6_0 -D BIG=400)
add_cs_shader(cache_cs_big shaders/cache.hlsl cs_6_0 -D COMPUTE=1 -D BIG=400)
add_cs_shader(lod_grad shaders/lod.hlsl cs_6_0)
add_cs_shader(lod_auto shaders/lod.hlsl cs_6_6 -D AUTO=1)
add_cs_shader(emulate_hw shaders/emulate.hlsl cs_6_0)
add_cs_shader(emulate_filter shaders/emulate.hlsl cs_6_0 -D FILTER=1)
add_cs_shader(emulate_nvidia shaders/emulate.hlsl cs_6_0 -D DECODE=1)
add_cs_shader(emulate_amd shaders/emulate.hlsl cs_6_0 -D DECODE=2)
add_cs_shader(emulate_prep shaders/emulate.hlsl cs_6_0 -D DECODE=3)
add_cs_shader(emulate_empty shaders/emulate.hlsl cs_6_0 -D EMPTY=1)
# Ruta 1 (diagnóstico): WavePrefixSum con la onda física por defecto.
add_cs_shader(prefix_wave_default  shaders/prefix_wave.hlsl      cs_6_0)
# Ruta 3 (opcional): [WaveSize(64)] nativo, requiere Shader Model 6.6.
add_cs_shader(prefix_wave_native64 shaders/prefix_wave.hlsl      cs_6_6 -D NATIVE_WAVE64=1)

add_custom_target(shaders ALL DEPENDS ${SHADER_OUTPUTS})

# --- Ejecutable --------------------------------------------------------------
add_executable(wave64_prefix_test src/main.cpp)
add_dependencies(wave64_prefix_test shaders)
target_compile_definitions(wave64_prefix_test PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
  target_compile_options(wave64_prefix_test PRIVATE /W4 /permissive- /utf-8)
endif()
target_link_libraries(wave64_prefix_test PRIVATE d3d12 dxgi)
set_target_properties(wave64_prefix_test PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${OUT_DIR}$<0:>")
