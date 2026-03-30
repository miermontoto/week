cmake_minimum_required(VERSION 3.20)
project(week VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED IMPORTED_TARGET gtkmm-4.0)
pkg_check_modules(ADW REQUIRED IMPORTED_TARGET libadwaita-1)
pkg_check_modules(GST REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-unix-2.0)

add_executable(week
    src/main.cpp
    src/application.cpp
    src/window.cpp
    src/portal.cpp
    src/recorder.cpp
    src/converter.cpp
)

target_include_directories(week PRIVATE src)

target_link_libraries(week PRIVATE
    PkgConfig::GTKMM
    PkgConfig::ADW
    PkgConfig::GST
    PkgConfig::GIO
)
