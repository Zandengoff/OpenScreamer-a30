# Miyoo A30 cross-toolchain (ARMv7-A hard-float, Cortex-A7).
#
# Usage (inside the paperboat-a30:build image):
#   cmake -S port -B port/build-a30 \
#     -DCMAKE_TOOLCHAIN_FILE=port/a30/toolchain-a30.cmake -DOS_A30=ON
#
# The image provides arm-linux-gnueabihf-gcc (8.3) and the A30 root filesystem
# at /workspace/miyooa30.  -mfpu must be spelled out: the -march shorthand
# does not change GCC 8.3's default FPU.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)

set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)

set(CMAKE_C_FLAGS_INIT "-march=armv7-a -mfpu=neon-vfpv4 -mfloat-abi=hard -O2 -ffunction-sections -fdata-sections")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static-libgcc -no-pie -rdynamic -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH /workspace/miyooa30)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY BOTH)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE BOTH)
