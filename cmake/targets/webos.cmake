# LG webOS TV, 32-bit ARM, through the webosbrew toolchain in WEBOS_SDK.
set(JAZZ_TARGET webos)
include($ENV{WEBOS_SDK}/share/buildroot/toolchainfile.cmake)
set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-arm;-L;/opt/armel;-E;LD_LIBRARY_PATH=/opt/armel/lib/arm-linux-gnueabi:/opt/armel/usr/lib/arm-linux-gnueabi:${CMAKE_SYSROOT}/usr/lib")
set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)
set(CMAKE_BUILD_RPATH "$ORIGIN/lib")
# The toolchain's own choice is a Cortex-A9; newer TVs have 64-bit processors, which know more instructions in 32-bit programs too. For an older TV: -DWEBOS_CPU=cortex-a9
set(WEBOS_CPU cortex-a53 CACHE STRING "The oldest processor the package has to run on")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES WEBOS_CPU)
add_compile_options(-mcpu=${WEBOS_CPU} -mfpu=auto -ffp-contract=off)
if(WEBOS_CPU STREQUAL "cortex-a53")
  add_compile_options(-mtune=cortex-a76)
endif()
