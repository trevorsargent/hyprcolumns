cmake_minimum_required(VERSION 3.27)

project(hyprcolumns VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(HYPRLAND REQUIRED IMPORTED_TARGET hyprland pixman-1 libdrm)

add_library(hyprcolumns MODULE src/main.cpp src/ColumnsAlgorithm.cpp)
set_target_properties(hyprcolumns PROPERTIES PREFIX "")
target_compile_definitions(hyprcolumns PRIVATE WLR_USE_UNSTABLE HYPRCOLUMNS_VERSION="${PROJECT_VERSION}")
target_compile_options(hyprcolumns PRIVATE -Wall -Wextra --no-gnu-unique)
target_link_libraries(hyprcolumns PRIVATE PkgConfig::HYPRLAND)

# Swap the running compositor over to this build. The layout is saved and
# restored across the unload.
add_custom_target(reload
    COMMAND hyprctl plugin unload $<TARGET_FILE:hyprcolumns>
    COMMAND hyprctl plugin load $<TARGET_FILE:hyprcolumns>
    DEPENDS hyprcolumns
    USES_TERMINAL)
