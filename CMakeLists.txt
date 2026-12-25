cmake_minimum_required(VERSION 3.20)
project(DistImGuiRichMd VERSION 0.1.0 LANGUAGES C CXX)

# imgui_rich_md as an isolated distimgui widget plugin. The unmodified upstream sources, md4c and
# MicroTeX (LaTeX backend) are downloaded at configure time; the plugin compiles them against the
# host's Dear ImGui headers for types only and implements their Dear ImGui calls through the host
# UI tunnel (host services v5, UI tunnel v4).
#
#   cmake -S . -B build -G Ninja -DDistImgui_DIR=<prefix>/lib/cmake/DistImgui
#   cmake --build build
#   ctest --test-dir build --output-on-failure

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)

include(cmake/VendorRichMd.cmake)
districhmd_find_sources(DISTRICHMD_UPSTREAM_DIR)
districhmd_find_md4c_sources(DISTRICHMD_MD4C_DIR)
districhmd_find_microtex_sources(DISTRICHMD_MICROTEX_DIR)
message(STATUS "DistImGuiRichMd: upstream sources at ${DISTRICHMD_UPSTREAM_DIR}")
message(STATUS "DistImGuiRichMd: md4c sources at ${DISTRICHMD_MD4C_DIR}")
message(STATUS "DistImGuiRichMd: MicroTeX sources at ${DISTRICHMD_MICROTEX_DIR}")

find_package(DistImgui CONFIG REQUIRED)
get_filename_component(DistImgui_PREFIX "${DistImgui_DIR}/../../.." ABSOLUTE)
if(NOT DISTIMGUI_INCLUDE_DIR)
    set(DISTIMGUI_INCLUDE_DIR "${DistImgui_PREFIX}/include")
endif()
set(DISTRICHMD_BROKER_EXE "${DistImgui_PREFIX}/bin/distimgui_broker.exe" CACHE FILEPATH "distimgui broker executable")
if(NOT EXISTS "${DISTIMGUI_INCLUDE_DIR}/host/distimgui_host.h")
    message(FATAL_ERROR "distimgui headers not found at ${DISTIMGUI_INCLUDE_DIR}")
endif()
set(DISTIMGUICT_IMGUI_INCLUDE_DIR "${DISTIMGUI_INCLUDE_DIR}/third_party/imgui" CACHE PATH
    "Dear ImGui headers matching the host (types and enums only)")
if(NOT EXISTS "${DISTIMGUICT_IMGUI_INCLUDE_DIR}/imgui.h" OR NOT EXISTS "${DISTIMGUICT_IMGUI_INCLUDE_DIR}/imgui_internal.h")
    message(FATAL_ERROR "Dear ImGui headers not found at ${DISTIMGUICT_IMGUI_INCLUDE_DIR}")
endif()

option(DISTRICHMD_BUILD_TESTS "Build the rich markdown smoke test" ON)
option(DISTRICHMD_BUILD_EXAMPLES "Build the interactive rich markdown demo" ON)

add_subdirectory(src)
if(DISTRICHMD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(DISTRICHMD_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
