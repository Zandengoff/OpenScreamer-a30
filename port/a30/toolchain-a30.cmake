# Miyoo A30 cross-toolchain for OpenScreamer.
#
# The common settings live in the canonical /a30build/toolchain-a30.cmake
# shipped by a30-toolchain:latest.  This wrapper adds only the two link flags
# this port needs for its one-process state restore: no PIE, and dynamic
# symbols so the saved/restored .data/.bss can still be resolved.
#
# Usage (inside a30-toolchain:latest):
#   cmake -S port -B port/build-a30 \
#     -DCMAKE_TOOLCHAIN_FILE=/src/port/a30/toolchain-a30.cmake -DOS_A30=ON

include(/a30build/toolchain-a30.cmake)

set(_a30_link_flags "${CMAKE_EXE_LINKER_FLAGS_INIT} -no-pie -rdynamic")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_a30_link_flags}" CACHE STRING "" FORCE)
