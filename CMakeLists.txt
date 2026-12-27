cmake_minimum_required(VERSION 3.13)
project(MacOS9Sleep C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

add_application(LightTest lighttest/lighttest.c TYPE "APPL" CREATOR "SlpL")
target_link_libraries(LightTest NameRegistryLib)

add_application(DimCheck dimcheck/dimcheck.c TYPE "APPL" CREATOR "SlpD")
target_link_libraries(DimCheck NameRegistryLib)

add_application(PluginCheck plugincheck/plugincheck.c TYPE "APPL" CREATOR "SlpP")
target_link_libraries(PluginCheck NameRegistryLib)

add_application(HoldTest holdtest/holdtest.c TYPE "APPL" CREATOR "SlpH")
target_link_libraries(HoldTest NameRegistryLib)

add_application(LightLog lightlog/lightlog.c TYPE "APPL" CREATOR "SlpG")
target_link_libraries(LightLog NameRegistryLib)

add_application(HoldOwner holdowner/holdowner.c TYPE "APPL" CREATOR "SlpH")
target_link_libraries(HoldOwner NameRegistryLib)

add_application(WakeTest waketest/waketest.c TYPE "APPL" CREATOR "SlpW")
target_link_libraries(WakeTest NameRegistryLib)

add_application(SleepLog sleeplog/sleeplog.c sleeplog/sleeplog.r TYPE "APPL" CREATOR "SlpG")
target_link_libraries(SleepLog NameRegistryLib /tmp/InterfacesAndLibraries/Libraries/PPCLibraries/CursorDevicesGlue.o)

# the driver as an ndrv: no runtime library, linked as classicvirtio does (video/ndrv.lds, MIT)
# radeonwake.c is GPL-2.0, so the built driver is too
add_library(snowy SHARED video/snowy.c video/radeonwake.c)
target_compile_options(snowy PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
set_target_properties(snowy PROPERTIES
    LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
target_link_libraries(snowy DriverServicesLib NameRegistryLib VideoServicesLib PCILib)
add_custom_command(OUTPUT snowy.pef COMMAND ${MAKE_PEF} libsnowy.so -o snowy.pef DEPENDS snowy)
add_custom_target(snowypef ALL DEPENDS snowy.pef)

# the extension Sleep Support: a 68K INIT (built before, see sleepsupport/CMakeLists.txt) that loads this PowerPC part
foreach(kind "" "Emulator")
    set(lib support${kind})
    add_library(${lib} SHARED sleepsupport/support.c sleepsupport/usbwake.c)
    target_compile_options(${lib} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(kind)
        target_compile_definitions(${lib} PRIVATE SLEEP_SUPPORT_EMULATOR)
    endif()
    set_target_properties(${lib} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/sleepsupport/support.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(${lib} InterfaceLib DriverServicesLib NameRegistryLib PCILib)
    add_custom_command(OUTPUT SleepSupport${kind}.bin
        COMMAND ${CMAKE_COMMAND} -E make_directory r${kind}
        COMMAND ${CMAKE_COMMAND} -E copy ${LOADER_DIR}/Loader.flt r${kind}/Loader.flt
        COMMAND ${MAKE_PEF} lib${lib}.so -o r${kind}/support.pef
        COMMAND ${REZ} ${REZ_FLAGS} ${CMAKE_CURRENT_SOURCE_DIR}/sleepsupport/sleepsupport.r -I${REZ_INCLUDE_PATH} -Ir${kind}
                -o SleepSupport${kind} --cc SleepSupport${kind}.bin -t INIT -c SlpS
        DEPENDS ${lib} ${CMAKE_CURRENT_SOURCE_DIR}/sleepsupport/sleepsupport.r VERBATIM)
    add_custom_target(SleepSupportFile${kind} ALL DEPENDS SleepSupport${kind}.bin)
endforeach()
