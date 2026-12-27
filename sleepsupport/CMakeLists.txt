cmake_minimum_required(VERSION 3.16)
project(SleepSupportLoader C)

# 68K: configure this directory with the m68k Retro68 toolchain. The result is the INIT resource (see ../CMakeLists.txt).
add_executable(Loader loader.c)
set_target_properties(Loader PROPERTIES OUTPUT_NAME Loader.flt COMPILE_FLAGS "-Os -ffunction-sections" LINK_FLAGS "-Wl,--mac-flat -Wl,--gc-sections")
add_executable(ProbeLoader loader.c)
target_compile_definitions(ProbeLoader PRIVATE "LOAD_SELECTOR='MonP'" "LOAD_RESOURCE='MonP'" "LOAD_ENTRY=\"\\pMonitorProbeEntry\"" "LOAD_NAME=\"\\pMonitor Probe\"")
set_target_properties(ProbeLoader PROPERTIES OUTPUT_NAME ProbeLoader.flt COMPILE_FLAGS "-Os -ffunction-sections" LINK_FLAGS "-Wl,--mac-flat -Wl,--gc-sections")
