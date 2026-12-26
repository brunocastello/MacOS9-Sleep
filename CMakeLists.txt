cmake_minimum_required(VERSION 3.13)
project(MacOS9Sleep C)
set(CMAKE_C_STANDARD 99)
add_compile_options(-Wno-multichar -Wall)

add_application(LightTest lighttest/lighttest.c TYPE "APPL" CREATOR "SlpL")
target_link_libraries(LightTest NameRegistryLib)
