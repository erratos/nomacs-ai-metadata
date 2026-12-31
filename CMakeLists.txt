cmake_minimum_required(VERSION 3.21)
project(nomacs-ai-metadata VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
    set(warnings /W3)
    add_compile_options(/utf-8)
else()
    set(warnings -Wall -Wextra)
endif()
if(WIN32)
    add_compile_definitions(NOMINMAX)
endif()

option(BUILD_PLUGIN "Build the nomacs plugin (needs the nomacs sources)" ON)
option(BUILD_TESTING "Build the tests and aimeta-dump" ON)

find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(ZLIB REQUIRED)

# Reading and interpreting metadata: no dependency on nomacs
add_library(
    aimeta STATIC
    src/metadata/ComfyGraph.cpp
    src/metadata/GenerationInfo.cpp
    src/metadata/ImageText.cpp
    src/metadata/Json.cpp
)
target_include_directories(aimeta PUBLIC src/metadata)
target_link_libraries(aimeta PUBLIC Qt6::Core PRIVATE ZLIB::ZLIB)
target_compile_options(aimeta PRIVATE ${warnings})

if(BUILD_PLUGIN)
    # nomacs does not install its headers: they come from its sources
    set(NOMACS_SOURCE_DIR "" CACHE PATH "nomacs source tree (the folder that contains ImageLounge)")
    if(NOT EXISTS "${NOMACS_SOURCE_DIR}/ImageLounge/src/DkCore/DkPluginInterface.h")
        message(FATAL_ERROR "Set NOMACS_SOURCE_DIR to the nomacs sources matching the installed version (see README)")
    endif()
    file(READ "${NOMACS_SOURCE_DIR}/ImageLounge/src/DkGui/DkCentralWidget.h" central_widget)
    if(NOT central_widget MATCHES "thumbViewLoadedSignal")
        message(FATAL_ERROR "This version of nomacs is too old: 3.21 or later is needed")
    endif()
    find_library(NOMACS_CORE_LIBRARY nomacsCore REQUIRED)
    find_path(EXIV2_INCLUDE_DIR exiv2/exiv2.hpp REQUIRED) # used by nomacs headers
    set(nomacs_library "${NOMACS_CORE_LIBRARY}")
    if(MSVC AND nomacs_library MATCHES "\\.dll$")
        include(cmake/ImportLibrary.cmake)
        make_import_library("${nomacs_library}" "${CMAKE_BINARY_DIR}/nomacsCore.lib")
        set(nomacs_library "${CMAKE_BINARY_DIR}/nomacsCore.lib")
    endif()
    find_package(Qt6 REQUIRED COMPONENTS Widgets Network) # Network: used by nomacs headers
    include(GNUInstallDirs)

    add_library(
        aiMetadataPlugin MODULE
        src/plugin/AiMetadataPanel.cpp
        src/plugin/AiMetadataPlugin.cpp
        src/plugin/AiMetadataView.cpp
    )
    set(nomacs_src "${NOMACS_SOURCE_DIR}/ImageLounge/src")
    target_include_directories(
        aiMetadataPlugin SYSTEM
        PRIVATE "${nomacs_src}" "${nomacs_src}/DkCore" "${nomacs_src}/DkGui" "${EXIV2_INCLUDE_DIR}"
    )
    target_compile_definitions(aiMetadataPlugin PRIVATE WITH_PLUGINS)
    target_compile_options(aiMetadataPlugin PRIVATE ${warnings})
    target_link_libraries(aiMetadataPlugin PRIVATE aimeta Qt6::Widgets Qt6::Network "${nomacs_library}")

    # Loads the plugins of nomacs at startup
    add_library(aiMetadataStarter MODULE src/starter/Starter.cpp)
    target_link_libraries(aiMetadataStarter PRIVATE Qt6::Widgets)
    target_compile_options(aiMetadataStarter PRIVATE ${warnings})
    set_target_properties(aiMetadataStarter PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/generic")

    if(WIN32)
        # The layout of the nomacs folder
        set_target_properties(aiMetadataPlugin aiMetadataStarter PROPERTIES PREFIX "")
        install(TARGETS aiMetadataPlugin LIBRARY DESTINATION plugins)
        install(TARGETS aiMetadataStarter LIBRARY DESTINATION generic)
    else()
        install(TARGETS aiMetadataPlugin LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/nomacs-plugins")
    endif()
endif()

if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(aimeta-dump tools/aimeta-dump.cpp)
    target_link_libraries(aimeta-dump PRIVATE aimeta)
    add_executable(test-metadata tests/test_metadata.cpp)
    target_link_libraries(test-metadata PRIVATE aimeta Qt6::Test)
    add_test(NAME metadata COMMAND test-metadata)
endif()
