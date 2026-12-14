# ogvenc: Xiph's reference Theora+Vorbis encoder (libtheora's
# examples/encoder_example.c), used by upscale.ps1 / upscale.sh.
#
# ffmpeg's libtheora wrapper leaves out frames now and then (the Ogg
# granule positions then skip, and players that count packets run short),
# so the upscaled videos are encoded with this instead.
#
#   cmake -S tools/upscale-cinematics/ogvenc -B build-ogvenc
#   cmake --build build-ogvenc --config Release
#
# Downloads libogg, libvorbis and libtheora (BSD licensed) at configure time.
cmake_minimum_required(VERSION 3.14)
project(ogvenc C)
include(FetchContent)

FetchContent_Declare(ogg
  URL https://github.com/xiph/ogg/releases/download/v1.3.5/libogg-1.3.5.tar.gz
  URL_HASH SHA256=0eb4b4b9420a0f51db142ba3f9c64b333f826532dc0f48c6410ae51f4799b664)
FetchContent_Declare(vorbis
  URL https://github.com/xiph/vorbis/releases/download/v1.3.7/libvorbis-1.3.7.tar.gz
  URL_HASH SHA256=0e982409a9c3fc82ee06e08205b1355e5c6aa4c36bca58146ef399621b0ce5ab)
FetchContent_Declare(theora
  URL https://downloads.xiph.org/releases/theora/libtheora-1.2.0.tar.gz)
FetchContent_GetProperties(ogg)
if(NOT ogg_POPULATED)
  FetchContent_Populate(ogg)
  FetchContent_Populate(vorbis)
  FetchContent_Populate(theora)
endif()

file(WRITE ${CMAKE_BINARY_DIR}/config_types.h
"#ifndef __CONFIG_TYPES_H__\n#define __CONFIG_TYPES_H__\n#include <stdint.h>\n"
"typedef int16_t ogg_int16_t;\ntypedef uint16_t ogg_uint16_t;\ntypedef int32_t ogg_int32_t;\n"
"typedef uint32_t ogg_uint32_t;\ntypedef int64_t ogg_int64_t;\ntypedef uint64_t ogg_uint64_t;\n#endif\n")
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/ogg)
file(RENAME ${CMAKE_BINARY_DIR}/config_types.h ${CMAKE_BINARY_DIR}/ogg/config_types.h)

# the example's own rint() clashes with modern C runtimes
file(READ ${theora_SOURCE_DIR}/examples/encoder_example.c EX)
string(REPLACE "static double rint(double x)" "static double ex_rint_unused(double x)" EX "${EX}")
file(WRITE ${CMAKE_BINARY_DIR}/encoder_example.c "${EX}")

file(GLOB TH ${theora_SOURCE_DIR}/lib/*.c)
list(FILTER TH EXCLUDE REGEX "apiwrapper|encoder_disabled")
file(GLOB VO ${vorbis_SOURCE_DIR}/lib/*.c)
list(FILTER VO EXCLUDE REGEX "psytune|tone\\.c|barkmel|vorbisfile")
set(EXTRA)
if(WIN32)
  set(EXTRA ${theora_SOURCE_DIR}/examples/getopt.c ${theora_SOURCE_DIR}/examples/getopt1.c)
endif()

add_executable(ogvenc ${CMAKE_BINARY_DIR}/encoder_example.c ${EXTRA} ${TH} ${VO}
  ${ogg_SOURCE_DIR}/src/framing.c ${ogg_SOURCE_DIR}/src/bitwise.c)
target_include_directories(ogvenc PRIVATE ${CMAKE_BINARY_DIR} ${ogg_SOURCE_DIR}/include
  ${vorbis_SOURCE_DIR}/include ${vorbis_SOURCE_DIR}/lib ${theora_SOURCE_DIR}/include
  ${theora_SOURCE_DIR}/examples)
if(MSVC)
  target_compile_definitions(ogvenc PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_link_libraries(ogvenc m)
  target_compile_options(ogvenc PRIVATE -O2 -w)
endif()
if(MINGW)
  target_link_options(ogvenc PRIVATE -static)
endif()
