cmake_minimum_required(VERSION 3.16)
project(openscreamer C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# -fno-math-errno: sqrtf() and the like as the processor's own instruction
add_compile_options(-Wall -Wextra -O2 -fno-math-errno)

# SDL2 rather than SDL3: the MiSTer ARM toolchain and the hybrid-core
# scaffolding are built around SDL2.
option(MISTER_HYBRID "Build for the MiSTer hybrid core (needs SDL2 with the MiSTer drivers)" OFF)
option(OS_A30 "Build for the Miyoo A30 (ARMv7, SDL2 mali, 480x640 panel)" OFF)
if(OS_A30 AND MISTER_HYBRID)
  message(FATAL_ERROR "OS_A30 and MISTER_HYBRID are separate targets")
endif()

if(OS_A30)
  # The cross-build image (a30-toolchain:latest) carries the A30 root
  # filesystem and SDL2 2.26.1.  Paths can be overridden for another
  # toolchain/sysroot.
  set(A30_SDL2_INCLUDE "/workspace/SDL2-2.26.1/include" CACHE PATH "SDL2 2.26.1 headers")
  set(A30_LIB_DIR "/workspace/miyooa30/usr/miyoo/lib" CACHE PATH "A30 runtime libraries")
  set(A30_USR_LIB_DIR "/workspace/miyooa30/usr/lib" CACHE PATH "A30 system libraries")
  if(NOT EXISTS "${A30_SDL2_INCLUDE}/SDL.h")
    message(FATAL_ERROR "OS_A30 needs SDL2 headers in ${A30_SDL2_INCLUDE}")
  endif()
  if(NOT EXISTS "${A30_LIB_DIR}/libSDL2-2.0.so.0")
    message(FATAL_ERROR "OS_A30 needs the A30 libSDL2-2.0.so.0 in ${A30_LIB_DIR}")
  endif()
  set(SDL2_INCLUDE_DIRS "${A30_SDL2_INCLUDE}")
  set(SDL2_LIBRARIES "${A30_LIB_DIR}/libSDL2-2.0.so.0")
  set(SDL2_LIBRARY_DIRS "${A30_LIB_DIR}" "${A30_USR_LIB_DIR}")
  message(STATUS "Miyoo A30: SDL2 ${A30_SDL2_INCLUDE}, libraries ${A30_LIB_DIR}")
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED sdl2)
endif()

set(OS_SOURCES
  src/main.c
  src/mesh.c
  src/unr.c
  src/scene.c
  src/drive.c
  src/sound.c
  src/cdaudio.c
  src/third_party/decoders.c
  src/music.c
  src/fmchip.c
  src/nuked/opl3.c
  src/port.c
  src/controls.c
  src/s2_hooks.c
)

if(OS_A30)
  list(APPEND OS_SOURCES src/a30.c src/a30_icon.c)
endif()

# MISTER (branch mister): the hybrid core.  SDL is the framework's, linked
# statically with its "mister" drivers.  The port puts its own statics back
# between the parts of the program (port.c), which must not touch a library
# linked into the same program: so the port's objects are joined into one and
# their .data and .bss renamed, and port.c saves those two sections only.
if(MISTER_HYBRID)
  add_library(os_objects OBJECT ${OS_SOURCES} src/mister.c)
  target_compile_definitions(os_objects PRIVATE MISTER_HYBRID=1 OS_OWN_SECTIONS=1)
  target_include_directories(os_objects PRIVATE ${SDL2_STATIC_INCLUDE_DIRS} ${CMAKE_CURRENT_BINARY_DIR})
  target_compile_options(os_objects PRIVATE ${SDL2_STATIC_CFLAGS_OTHER} -fno-common)
  # the MiSTer's ARM: its own instruction set (not Thumb), and arithmetic
  # without the checks nothing here relies on -- one picture in twenty
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm")
    target_compile_options(os_objects PRIVATE -O3 -marm -ffast-math)
  endif()
  add_custom_command(OUTPUT os_own.o
    COMMAND ${CMAKE_LINKER} -r -o os_all.o $<TARGET_OBJECTS:os_objects>
    COMMAND ${CMAKE_OBJCOPY} --rename-section .data=osdata --rename-section .data.rel.local=osdata --rename-section .data.rel=osdata --rename-section .bss=osbss os_all.o os_own.o
    DEPENDS os_objects $<TARGET_OBJECTS:os_objects> COMMAND_EXPAND_LISTS VERBATIM)
  add_executable(openscreamer ${CMAKE_CURRENT_BINARY_DIR}/os_own.o)
  set_target_properties(openscreamer PROPERTIES LINKER_LANGUAGE C)
  set(OS_VERSION_FOR os_objects)
  set(OS_COMPILED os_objects)
  set(SDL2_LIBRARIES ${SDL2_STATIC_LDFLAGS})
  set(SDL2_LIBRARY_DIRS ${SDL2_STATIC_LIBRARY_DIRS})
else()
  add_executable(openscreamer ${OS_SOURCES})
  if(OS_A30)
    target_compile_definitions(openscreamer PRIVATE OS_A30=1)
    # keep expf/powf at their glibc 2.4 versions (the A30 has no 2.27)
    target_compile_options(openscreamer PRIVATE
      -include ${CMAKE_CURRENT_SOURCE_DIR}/src/a30_glibc.h
      -funwind-tables -fno-omit-frame-pointer)
  endif()
  set(OS_VERSION_FOR openscreamer)
  set(OS_COMPILED openscreamer)
endif()

# the version (../VERSION + commits since, see tools/version.sh), looked up at every build
add_custom_target(os_version
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/os_version.h
          -P ${CMAKE_CURRENT_SOURCE_DIR}/version.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/os_version.h)
add_dependencies(${OS_VERSION_FOR} os_version)

# The first-run asset extraction tool: reads the user's disc images on the
# device and copies the game's data folders (and Screamer 2's CD music) where
# the port expects them.  Built for the A30, and on a desktop for its checks.
option(OS_SETUP "Build the first-run asset extraction tool" OFF)
if(OS_A30)
  set(OS_SETUP ON)
endif()

if(NOT MISTER_HYBRID)
  target_include_directories(openscreamer PRIVATE ${SDL2_INCLUDE_DIRS} ${CMAKE_CURRENT_BINARY_DIR})
  if(OS_A30)
    # a picture/rotation check that needs no game data (port/a30/probe.c)
    add_executable(a30probe a30/probe.c src/a30.c)
    target_compile_definitions(a30probe PRIVATE OS_A30=1 OS_PORT_IMPL=1)
    target_include_directories(a30probe PRIVATE src ${SDL2_INCLUDE_DIRS})
    target_link_directories(a30probe PRIVATE ${SDL2_LIBRARY_DIRS})
    target_link_libraries(a30probe PRIVATE ${SDL2_LIBRARIES} m)
  endif()
  if(OS_SETUP)
    add_executable(openscreamer-setup
      src/setup/setup_main.c src/setup/iso.c src/setup/container.c
      src/setup/art.c src/setup/ui.c)
    target_compile_definitions(openscreamer-setup PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    if(OS_A30)
      target_compile_definitions(openscreamer-setup PRIVATE OS_A30=1)
    endif()
    target_include_directories(openscreamer-setup PRIVATE src ${SDL2_INCLUDE_DIRS})
    target_link_directories(openscreamer-setup PRIVATE ${SDL2_LIBRARY_DIRS})
    target_link_libraries(openscreamer-setup PRIVATE ${SDL2_LIBRARIES} m)
  endif()
endif()
target_link_directories(openscreamer PRIVATE ${SDL2_LIBRARY_DIRS})
target_link_libraries(openscreamer PRIVATE ${SDL2_LIBRARIES} m)
if(WIN32)
  # WINDOWS (MinGW-w64, tools/release_windows.sh): no console window, and
  # nothing of the compiler's own to ship beside SDL2.dll.  SDL2 must stay a
  # DLL: linked in, its statics would be among those port.c puts back
  target_link_options(openscreamer PRIVATE -mwindows -static-libgcc)
  target_compile_options(openscreamer PRIVATE ${SDL2_CFLAGS_OTHER})
endif()

# the decoders of the CD's songs as files (src/third_party: stb_vorbis, dr_mp3, dr_wav) are
# others' code, taken as it is: their warnings are not ours to mend
set_source_files_properties(src/third_party/decoders.c PROPERTIES COMPILE_OPTIONS "-w")
# Screamer 2's race and menu routines: the game's own, written by hand (src/s2r_car.h, docs/NOTES2.md
# S2-8), the sums done on the x87 as the game's are.  S2_REFERENCE (the developer's): instead the
# routines converted to C from the game's program (src/s2_gen.inc, made by tools/s2c.py -- NOT in
# the repository, never published), the reference the hand-written ones are checked against.
option(S2_REFERENCE "Screamer 2 from the converted routines (src/s2_gen.inc, the developer's reference)" OFF)
target_compile_definitions(${OS_COMPILED} PRIVATE S2_CONVERTED)
if(S2_REFERENCE)
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/s2_gen.inc")
    message(FATAL_ERROR "S2_REFERENCE needs src/s2_gen.inc (tools/s2c.py)")
  endif()
  message(STATUS "Screamer 2: the reference -- the routines converted to C (src/s2_gen.inc)")
  target_compile_definitions(${OS_COMPILED} PRIVATE S2_REFERENCE)
  target_sources(openscreamer PRIVATE src/s2_exe.c)   # (the menu's data out of the player's STARTL.EXE: the reference's alone)
endif()
# the Linux release: pow / exp / log in their first versions, for glibc 2.27 (src/glibc_227.h)
option(OS_GLIBC_227 "Link pow, exp and log to their oldest glibc versions (the Linux release)" OFF)
if(OS_GLIBC_227)
  target_compile_options(openscreamer PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/src/glibc_227.h)
endif()
# the game's words are read both as floats and as whole numbers (F32 / I32 of one address): the
# compiler must not assume the two never meet (it moved a read of a word before the write of it)
set(S2_OPTS "-fno-strict-aliasing")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i[3-6]86")
  list(APPEND S2_OPTS "-mfpmath=387" "-fexcess-precision=standard")
endif()
# MISTER: the ARM build's -ffast-math is not for the game's routines, whose sums must be done as
# written, in the written order (long double is double there: the x87's 53 bits)
if(MISTER_HYBRID)
  list(APPEND S2_OPTS "-fno-fast-math")
endif()
# A30: the Cortex-A7's VFPv4 can fuse a multiply and an add; the game's sums
# must be made as written, one rounding at a time, so never contract them.
if(OS_A30)
  list(APPEND S2_OPTS "-fno-fast-math" "-ffp-contract=off" "-fno-tree-vectorize")
endif()
set_source_files_properties(src/s2_hooks.c PROPERTIES COMPILE_OPTIONS "${S2_OPTS}")
