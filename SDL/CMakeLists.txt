# Canon X-07 emulator, SDL3 front end (Windows with MinGW-w64, Linux, macOS)
#
# Windows, from MSYS2 (UCRT64 shell):
#   pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-sdl3
#   cmake -S SDL -B build-windows -G "MinGW Makefiles"
#   cmake --build build-windows
#
# Windows, cross-compiled from macOS or Linux (see README.md):
#   cmake -S SDL -B build-windows -DCMAKE_TOOLCHAIN_FILE=SDL/mingw-w64-x86_64.cmake \
#         -DCMAKE_PREFIX_PATH=/path/to/SDL3-3.x.y/x86_64-w64-mingw32
#   cmake --build build-windows

cmake_minimum_required(VERSION 3.21)
project(X07 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL3 REQUIRED CONFIG)

set(X07_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_executable(X07 WIN32
    main.c
    platform.h
    ${X07_ROOT}/Common/EmulC.c
    ${X07_ROOT}/Common/sd_port.c
    ${X07_ROOT}/Z80/Z80.c
    ${X07_ROOT}/MacOS/X720Fonts.c
)
if(WIN32)
    target_sources(X07 PRIVATE platform_win32.c)
endif()
set_target_properties(X07 PROPERTIES OUTPUT_NAME "X-07")

target_include_directories(X07 PRIVATE
    ${X07_ROOT}/Common
    ${X07_ROOT}/Z80
    ${X07_ROOT}/MacOS
)
# No trace of every I/O port access on the console
target_compile_definitions(X07 PRIVATE X07_NO_DEBUG_IO)
target_link_libraries(X07 PRIVATE SDL3::SDL3)

if(WIN32)
    target_link_libraries(X07 PRIVATE winmm)
    if(MINGW)
        # No libgcc / libwinpthread DLL to ship: only SDL3.dll
        target_link_options(X07 PRIVATE -static)
    endif()
else()
    find_package(Threads REQUIRED)
    target_link_libraries(X07 PRIVATE Threads::Threads m)
endif()

# Next to the executable: SDL3.dll (Windows) and the ROMs in roms/
add_custom_command(TARGET X07 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:X07>/roms
    COMMAND ${CMAKE_COMMAND} -E copy
        ${X07_ROOT}/Roms/X07.bin ${X07_ROOT}/Roms/XP140.bin ${X07_ROOT}/Roms/X720.bin
        ${X07_ROOT}/Roms/X720SD.bin
        $<TARGET_FILE_DIR:X07>/roms
)
# The dump of the X-720 character generator is optional
if(EXISTS ${X07_ROOT}/Roms/X720CG.bin)
    add_custom_command(TARGET X07 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy
            ${X07_ROOT}/Roms/X720CG.bin $<TARGET_FILE_DIR:X07>/roms
    )
endif()
if(WIN32)
    add_custom_command(TARGET X07 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_RUNTIME_DLLS:X07> $<TARGET_FILE_DIR:X07>
        COMMAND_EXPAND_LISTS
    )
endif()
