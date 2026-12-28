cmake_minimum_required(VERSION 3.13)
project(MacOS9Sleep C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

add_application(SleepLog sleeplog/sleeplog.c sleeplog/sleeplog.r TYPE "APPL" CREATOR "SlpG")
target_link_libraries(SleepLog NameRegistryLib /tmp/InterfacesAndLibraries/Libraries/PPCLibraries/CursorDevicesGlue.o)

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
