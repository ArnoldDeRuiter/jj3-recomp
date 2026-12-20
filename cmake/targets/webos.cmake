# LG webOS TV, 32-bit ARM, through the webosbrew toolchain in WEBOS_SDK.
set(JAZZ_TARGET webos)
include($ENV{WEBOS_SDK}/share/buildroot/toolchainfile.cmake)
set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-arm;-L;/opt/armel;-E;LD_LIBRARY_PATH=/opt/armel/lib/arm-linux-gnueabi:/opt/armel/usr/lib/arm-linux-gnueabi:${CMAKE_SYSROOT}/usr/lib")
set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
set(CMAKE_BUILD_RPATH "$ORIGIN/lib")
