cmake_minimum_required(VERSION 3.10)

project(backlightd C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBEVDEV REQUIRED libevdev)

add_executable(backlightd
    src/main.c
)

target_include_directories(backlightd PRIVATE ${LIBEVDEV_INCLUDE_DIRS})
target_link_directories(backlightd PRIVATE ${LIBEVDEV_LIBRARY_DIRS})
target_link_libraries(backlightd ${LIBEVDEV_LIBRARIES})
target_compile_options(backlightd PRIVATE ${LIBEVDEV_CFLAGS_OTHER})


