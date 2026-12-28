# Jazz Jackrabbit 3: gen-jj3/ from tools/lift.py, this runtime, and pcrecomp's Windows layer.
cmake_minimum_required(VERSION 3.16)
project(jazz32 C)
set(CMAKE_C_STANDARD 11)
set(GEN_DIR "" CACHE PATH "what scripts/decompile.sh wrote")
set(PCRECOMP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pcrecomp CACHE PATH "pcrecomp at the pinned commit")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(NOT EXISTS ${GEN_DIR}/include/program.h)
  message(FATAL_ERROR "No lifted game in '${GEN_DIR}': run scripts/decompile.sh first")
endif()
foreach(what ID TITLE)
  file(STRINGS ${GEN_DIR}/include/program.h line REGEX "#define PROGRAM_${what} ")
  string(REGEX REPLACE ".*\"(.*)\".*" "\\1" PROGRAM_${what} "${line}")
endforeach()
set(id ${PROGRAM_ID})
# Set by the toolchain file in cmake/targets/.
if(NOT JAZZ_TARGET)
  set(JAZZ_TARGET ubuntu)
endif()
if(NOT JAZZ_SDL)
  set(JAZZ_SDL SDL2::SDL2)
endif()
file(WRITE "${CMAKE_BINARY_DIR}/program" "${PROGRAM_ID}\n${PROGRAM_TITLE}\n")
if(JAZZ_TARGET STREQUAL "wasm")
  add_library(SDL2::SDL2 INTERFACE IMPORTED)
  target_compile_options(SDL2::SDL2 INTERFACE -sUSE_SDL=2)
  target_link_options(SDL2::SDL2 INTERFACE -sUSE_SDL=2)
  add_compile_options(-pthread -mtail-call)
  add_link_options(-pthread)
  # Every module's image is below this in wasm memory (MSVCRT, the highest, ends under it); the program's own starts above.
  add_compile_definitions(HLE_FIXED_END=0x11700000u)
else()
  find_package(SDL2 REQUIRED CONFIG)
endif()
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
set(layer ${PCRECOMP_DIR}/runtime/win32hle)
# Lifted code keeps the x86's registers and floating-point stack in locals, and the guest's memory starts at a known address (decisions §25).
add_compile_definitions(RECOMP_LOCAL_REGS RECOMP_X87_RING RECOMP_X87_LOCAL RECOMP_NO_ICALL_TRACE)
if(JAZZ_TARGET MATCHES "^(webos|wasm)$")
  add_compile_definitions(RECOMP_FLAT_MEMORY)
elseif(JAZZ_TARGET MATCHES "^(ubuntu|raspberrypi)$" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  add_compile_definitions(RECOMP_MEM_BASE=0x1000000000)
endif()
set(headers ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/compat ${GEN_DIR}/include ${PCRECOMP_DIR}/runtime/recomp32 ${layer})

if(JAZZ_TARGET STREQUAL "windows")
  # pcrecomp's POSIX for Windows hosts: mmap on VirtualAlloc and the rest, forced into every C file.
  list(APPEND headers ${layer}/win)
  add_compile_options("SHELL:-include ${layer}/win/posix.h")
  # pcrecomp's shared globals are weak: in a PE object each file would keep its own copy. selectany keeps one, as with MSVC.
  add_compile_options(-Dweak=selectany -fcommon)
  set(host_extra ${layer}/win/posix.c ${CMAKE_CURRENT_SOURCE_DIR}/windows_host.c)
endif()
if(JAZZ_TARGET STREQUAL "switch")
  list(APPEND headers ${CMAKE_CURRENT_SOURCE_DIR}/switch)
  set(host_extra ${CMAKE_CURRENT_SOURCE_DIR}/switch/mman.c)
  add_compile_options("SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/switch/posix.h")
endif()

get_target_property(sdl_include ${JAZZ_SDL} INTERFACE_INCLUDE_DIRECTORIES)
foreach(dir ${sdl_include})
  if(dir MATCHES "/SDL2$")
    get_filename_component(parent ${dir} DIRECTORY)
    list(APPEND headers ${parent})         # <SDL2/SDL.h> as pcrecomp writes it
  endif()
endforeach()

file(GLOB_RECURSE gen CONFIGURE_DEPENDS ${GEN_DIR}/src/*.c)
add_library(gen OBJECT ${gen})
target_include_directories(gen PRIVATE ${headers})
target_link_libraries(gen PRIVATE ${JAZZ_SDL})
target_compile_options(gen PRIVATE -Wall -Werror -Wno-unused-label -Wno-unused-variable -Wno-unused-but-set-variable -Wno-infinite-recursion -O1 -foptimize-sibling-calls -fno-strict-aliasing "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/machine.h")
# -foptimize-sibling-calls: a tail call into another piece of a split body must be a jump, or a loop across pieces grows the host stack.
target_compile_definitions(gen PRIVATE RECOMP_GENERATED_CODE=)
# The software renderer and the music mixer are MMX code: these get the host's vectors for it (decisions §22).
file(GLOB mmx ${GEN_DIR}/src/softdrv/*.c ${GEN_DIR}/src/galaxy/*.c)
set(vectors --include=${CMAKE_CURRENT_SOURCE_DIR}/mmx.h)
if(JAZZ_TARGET STREQUAL "wasm")
  list(APPEND vectors -msimd128 -msse2)
endif()
set_source_files_properties(${mmx} PROPERTIES COMPILE_OPTIONS "${vectors}")
# Fire's code patches itself, and gcc 12 needs over 7 GB for one such body with its registers in locals.
file(GLOB fire ${GEN_DIR}/src/fire/*.c)
set_source_files_properties(${fire} PROPERTIES COMPILE_OPTIONS "-URECOMP_LOCAL_REGS;-URECOMP_X87_LOCAL")
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(gen PRIVATE -Wno-self-assign)            # mov eax, eax lifts to eax = eax
endif()

# gdidc.c is compiled as a part of gdi.c; bink.c and mss.c keep only their stubs.
set(parts advapi32 bink d3d d3d_raster ddraw dinput dsound gdi32 guest_mem hle_path host host_lite kernel32 kernel32_crt kernel32_ext lz32 module mss
          ole32 pe_loader screen storage user32 winmm wsock32)
list(TRANSFORM parts PREPEND ${layer}/)
list(TRANSFORM parts APPEND .c)
add_library(layer OBJECT ${parts} ${host_extra})
target_include_directories(layer PRIVATE ${headers})
target_link_libraries(layer PRIVATE ${JAZZ_SDL})
target_compile_options(layer PRIVATE -w -O2 -fno-strict-aliasing)
# Where our runtime takes over: time, and addresses that are no function.
set_source_files_properties(${layer}/kernel32.c PROPERTIES COMPILE_DEFINITIONS hle_ticks_ms=pcrecomp_ticks_ms)
set_source_files_properties(${layer}/host_lite.c PROPERTIES COMPILE_DEFINITIONS recomp_lookup_manual=pcrecomp_lookup_manual)
set_source_files_properties(${layer}/ddraw.c PROPERTIES COMPILE_DEFINITIONS nanosleep=clock_vblank_sleep)
set_source_files_properties(${layer}/screen.c PROPERTIES COMPILE_DEFINITIONS "SDL_SetWindowMouseRect=mouse_window_rect;hle_input_mouse=panel_mouse")
set_source_files_properties(${layer}/user32.c PROPERTIES COMPILE_DEFINITIONS win32hle_register=user32_register)

add_executable(${id} main.c modules.c seh.c garbage.c unicode.c time.c clock.c sound.c script.c walk.c extras.c windows.c virtual.c fixes.c maps.c menu.c letters.c panel.c controls.c colour.c mouse.c pad.c files.c opengl32.c opengl32_calls.c gles.c $<TARGET_OBJECTS:gen> $<TARGET_OBJECTS:layer>)
target_include_directories(${id} PRIVATE ${headers})
target_compile_options(${id} PRIVATE -Wall -Wextra -Werror -O2 -fno-strict-aliasing)
if(JAZZ_TARGET MATCHES "^(raspberrypi|webos|switch|wasm)$")
  target_compile_definitions(${id} PRIVATE ONLY_GLES=1)             # OpenGL ES 2.0 is all these surely have
endif()
add_library(gdi OBJECT gdi.c)
target_include_directories(gdi PRIVATE ${headers})
target_link_libraries(gdi PRIVATE ${JAZZ_SDL})
target_compile_options(gdi PRIVATE -w -O2 -fno-strict-aliasing)
target_link_libraries(${id} PRIVATE gdi ${JAZZ_SDL} Threads::Threads m)
add_executable(mmx-test EXCLUDE_FROM_ALL ../tests/mmx.c)
target_include_directories(mmx-test PRIVATE ${headers})
target_compile_options(mmx-test PRIVATE -w -O1)
target_compile_definitions(mmx-test PRIVATE RECOMP_GENERATED_CODE=)

if(JAZZ_TARGET STREQUAL "webos")
  target_compile_definitions(${id} PRIVATE TARGET_WEBOS=1)
  # On a 32-bit host a guest address is a host address: the program loads high, so the game's 0x400000 is free.
  set_target_properties(gen layer gdi ${id} PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_link_options(${id} PRIVATE -pie -Wl,--wrap=hle_vm_reserve)
  target_sources(${id} PRIVATE flat_align.c)   # VirtualAlloc 64 KB-aligned, as Windows gives it
endif()
if(JAZZ_TARGET STREQUAL "windows")
  target_sources(${id} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/targets/windows.rc windows_paths.c)
  # pcrecomp's overlay needs paths that start with '/': windows_paths.c keeps writes out of the game's folder instead.
  target_link_options(${id} PRIVATE -Wl,--wrap=hle_host_path -Wl,--wrap=hle_host_path_for_write)
elseif(JAZZ_TARGET STREQUAL "macos")
  target_link_options(${id} PRIVATE -Wl,-rpath,@executable_path)
  if(CMAKE_HOST_APPLE)
    target_link_libraries(${id} PRIVATE objc)                       # pcrecomp's screen asks AppKit for full screen
  else()
    # The cross build has no Apple SDK: a stub of the system's libobjc names the three calls the screen makes.
    target_link_options(${id} PRIVATE -L${CMAKE_CURRENT_SOURCE_DIR}/../cmake/targets/macos-stubs -lobjc)
  endif()
elseif(JAZZ_TARGET STREQUAL "switch")
  nx_generate_nacp(OUTPUT ${id}.nacp NAME "${PROGRAM_TITLE}" AUTHOR "recompiled from your own copy" VERSION "1.0")
  nx_create_nro(${id} NACP ${id}.nacp)
elseif(JAZZ_TARGET STREQUAL "wasm" AND JAZZ_WASM_NODE)
  # For finding faults: the same program run by Node on the real files, with function names for its profiler.
  target_link_options(${id} PRIVATE -sPTHREAD_POOL_SIZE=4 -sINITIAL_MEMORY=768MB -sMAXIMUM_MEMORY=2GB -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB -sDEFAULT_PTHREAD_STACK_SIZE=4MB -sGLOBAL_BASE=292552704 -sEXIT_RUNTIME=1
    -sENVIRONMENT=node -sNODERAWFS=1 --profiling-funcs)
elseif(JAZZ_TARGET STREQUAL "wasm")
  # The modules sit at their own addresses in wasm memory: everything of the program's own starts above them (HLE_FIXED_END).
  target_link_options(${id} PRIVATE -sPTHREAD_POOL_SIZE=4 -sINITIAL_MEMORY=768MB -sMAXIMUM_MEMORY=2GB -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=8MB -sDEFAULT_PTHREAD_STACK_SIZE=4MB -sGLOBAL_BASE=292552704 -sEXIT_RUNTIME=1
    -sPROXY_TO_PTHREAD=1 -sMODULARIZE=1 -sEXPORT_NAME=createJazz -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,callMain -sINVOKE_RUN=0 -sENVIRONMENT=web,worker -lidbfs.js)
  set_target_properties(${id} PROPERTIES OUTPUT_NAME jazz)          # the page loads jazz.js
  file(STRINGS ${GEN_DIR}/include/program.h line REGEX "#define PROGRAM_FILE ")
  string(REGEX REPLACE ".*\"(.*)\".*" "\\1" PROGRAM_FILE "${line}")
  file(WRITE "${CMAKE_BINARY_DIR}/edition.js" "const PROGRAM = 'System/${PROGRAM_FILE}', EDITION = '${PROGRAM_ID}', TITLE = '${PROGRAM_TITLE}';\n")
  add_custom_target(page ALL COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/../web" "${CMAKE_BINARY_DIR}")
endif()
