cmake_minimum_required(VERSION 3.18.1)

project("ZombieCafeExtension")

option(ZCR_FREE_TOXIN "Enable free Toxin purchase menu" ON)

set(SOURCE_FILES ZombieCafeExtension.cpp Memory.cpp RandomMapCafes.cpp SaveBackup.cpp)

add_library(${PROJECT_NAME} SHARED
            ${SOURCE_FILES})

target_compile_definitions(${PROJECT_NAME} PRIVATE ZCR_FREE_TOXIN=$<BOOL:${ZCR_FREE_TOXIN}>)
target_compile_options(${PROJECT_NAME} PRIVATE -Os -ffunction-sections -fdata-sections -mthumb)
target_link_options(${PROJECT_NAME} PRIVATE -Wl,--gc-sections,-s,-z,max-page-size=16384,-z,common-page-size=16384)
target_include_directories(ZombieCafeExtension PRIVATE)

target_link_libraries(ZombieCafeExtension android log z)