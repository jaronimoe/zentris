# Cross-compiles for the Miyoo Mini (SigmaStar SSD202D, Cortex-A7, Linux, hard float) with
# the community toolchain from github.com/shauninman/miyoomini-toolchain-buildroot, which
# unpacks into /opt/miyoomini-toolchain (the path it was built for).
#
#   cmake -S . -B build-miyoo -DCMAKE_TOOLCHAIN_FILE=cmake/miyoomini.cmake -DCMAKE_BUILD_TYPE=Release
#   cmake --build build-miyoo -j
#
# Elsewhere: -DMIYOO_TOOLCHAIN=<path> or the MIYOO_TOOLCHAIN environment variable.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7l)

if(NOT MIYOO_TOOLCHAIN)
  if(DEFINED ENV{MIYOO_TOOLCHAIN})
    set(MIYOO_TOOLCHAIN $ENV{MIYOO_TOOLCHAIN})
  else()
    set(MIYOO_TOOLCHAIN /opt/miyoomini-toolchain)
  endif()
endif()
set(MIYOO_TOOLCHAIN ${MIYOO_TOOLCHAIN} CACHE PATH "Miyoo Mini toolchain root")
# try_compile projects get the toolchain file again; hand them the root too.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES MIYOO_TOOLCHAIN)

set(_miyoo_prefix ${MIYOO_TOOLCHAIN}/usr/bin/arm-linux-gnueabihf-)
set(CMAKE_C_COMPILER ${_miyoo_prefix}gcc)
set(CMAKE_CXX_COMPILER ${_miyoo_prefix}g++)
set(CMAKE_STRIP ${_miyoo_prefix}strip CACHE FILEPATH "")

set(CMAKE_FIND_ROOT_PATH ${MIYOO_TOOLCHAIN}/usr/arm-linux-gnueabihf/sysroot)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(CMAKE_C_FLAGS_INIT "-marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard")
set(CMAKE_CXX_FLAGS_INIT "-marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard")

set(ZENTRIS_BUILD_MIYOO ON CACHE BOOL "Build the Miyoo Mini (Onion OS) app")
