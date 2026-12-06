cmake_minimum_required(VERSION 3.18.1)

project("ZombieCafeExtension")

set(SOURCE_FILES ZombieCafeExtension.cpp Memory.cpp)

add_library(${PROJECT_NAME} SHARED
            ${SOURCE_FILES})

target_compile_options(${PROJECT_NAME} PRIVATE -Os -ffunction-sections -fdata-sections)
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--gc-sections,-s)
target_include_directories(ZombieCafeExtension PRIVATE)

target_link_libraries(ZombieCafeExtension android log)