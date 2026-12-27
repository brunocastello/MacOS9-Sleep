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

add_application(MonitorCheck monitorcheck/monitorcheck.c TYPE "APPL" CREATOR "MonC")
target_link_libraries(MonitorCheck NameRegistryLib)

add_application(SleepLog sleeplog/sleeplog.c sleeplog/sleeplog.r TYPE "APPL" CREATOR "SlpG")
target_link_libraries(SleepLog NameRegistryLib /tmp/InterfacesAndLibraries/Libraries/PPCLibraries/CursorDevicesGlue.o)

# the driver as an ndrv: no runtime library, linked as classicvirtio does (video/ndrv.lds, MIT)
foreach(output "" "2")
    add_library(snowy${output} SHARED video/snowy.c)
    target_compile_options(snowy${output} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(output)
        target_sources(snowy2 PRIVATE video/modes.c)
        target_compile_definitions(snowy2 PRIVATE SECOND_OUTPUT)
    endif()
    set_target_properties(snowy${output} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(snowy${output} DriverServicesLib NameRegistryLib VideoServicesLib PCILib)
    add_custom_command(OUTPUT snowy${output}.pef COMMAND ${MAKE_PEF} libsnowy${output}.so -o snowy${output}.pef DEPENDS snowy${output})
    add_custom_target(snowy${output}pef ALL DEPENDS snowy${output}.pef)
endforeach()

# the extension Sleep Support: a 68K INIT (built before, see sleepsupport/CMakeLists.txt) that loads this PowerPC part;
# tools/mkext.py puts the two together. radeonwake.c is GPL-2.0, so the extension is too
foreach(kind "" "Emulator")
    set(lib support${kind})
    add_library(${lib} SHARED sleepsupport/support.c sleepsupport/usbwake.c sleepsupport/display.c sleepsupport/radeonwake.c)
    target_compile_options(${lib} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(kind)
        target_compile_definitions(${lib} PRIVATE SLEEP_SUPPORT_EMULATOR)
    endif()
    set_target_properties(${lib} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/sleepsupport/support.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(${lib} DriverServicesLib NameRegistryLib PCILib InterfaceLib)     # this order: UpTime as in the driver
    add_custom_command(OUTPUT support${kind}.pef COMMAND ${MAKE_PEF} lib${lib}.so -o support${kind}.pef DEPENDS ${lib})
    add_custom_target(${lib}pef ALL DEPENDS support${kind}.pef)
endforeach()

# the extension Monitor Support: the same loader, this PowerPC part, and snowy.pef as its resource 'ndrv' 128
foreach(kind "" "Emulator")
    set(lib monitor${kind})
    add_library(${lib} SHARED monitorsupport/monitor.c)
    target_compile_options(${lib} PRIVATE -Os -ffunction-sections -fdata-sections -fno-builtin -fno-tree-loop-distribute-patterns --param=min-pagesize=0)
    if(kind)
        target_compile_definitions(${lib} PRIVATE MONITOR_SUPPORT_EMULATOR)
    endif()
    set_target_properties(${lib} PROPERTIES
        LINK_FLAGS "-T ${CMAKE_CURRENT_SOURCE_DIR}/video/ndrv.lds -Wl,-bE:${CMAKE_CURRENT_SOURCE_DIR}/monitorsupport/monitor.exp -Wl,--gc-sections -Wl,--gc-keep-exported")
    target_link_libraries(${lib} NameRegistryLib InterfaceLib)
    add_custom_command(OUTPUT monitor${kind}.pef COMMAND ${MAKE_PEF} lib${lib}.so -o monitor${kind}.pef DEPENDS ${lib})
    add_custom_target(${lib}pef ALL DEPENDS monitor${kind}.pef)
endforeach()
