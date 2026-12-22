# Quake 2 on SDL3: Windows, macOS and Linux.
#
# SDL3 provides the window, OpenGL context, input and audio.  Point CMake at
# an SDL3 development package if it is not installed system-wide:
#
#   Windows (Visual Studio), 64-bit; 32-bit gamex86.dll mods run through
#   bridge32 (fetched at the commit pinned below):
#     cmake -S . -B build -A x64 -DSDL3_DIR=C:/SDL3-3.x/cmake
#   Windows, cross-compiled with MinGW-w64 from Linux (64-bit):
#     cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-x86_64.cmake \
#           -DSDL3_DIR=/path/to/SDL3-3.x/x86_64-w64-mingw32/lib/cmake/SDL3
#   (-A Win32 or cmake/mingw-i686.cmake still build the old 32-bit layout,
#   gamex86.dll loaded natively; it is not shipped any more)
#   macOS (Homebrew: brew install sdl3) or Linux:
#     cmake -S . -B build
#
# The 1997 MASM/inline-asm paths are not built: C_ONLY is defined, so the
# portable C rasterizers are used (and these are what the performance pass
# in ref_soft targets).
cmake_minimum_required(VERSION 3.16)
project(quake2 C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-shared)

# Everything lands in one folder laid out like an installed game:
#   quake2(.exe), ref_soft, ref_gl, SDL3 next to each other, the game
#   library in baseq2/.  Copy pak0.pak etc. into baseq2/ to play from there.
set(Q2_OUT ${CMAKE_BINARY_DIR}/release)
foreach(cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY${cfg} ${Q2_OUT})
  set(CMAKE_LIBRARY_OUTPUT_DIRECTORY${cfg} ${Q2_OUT})
endforeach()

add_definitions(-DC_ONLY)
if(WIN32)
  add_definitions(-D_CRT_SECURE_NO_WARNINGS -DWIN32 -D_WINDOWS)
endif()
if(APPLE)
  # OpenGL still works on macOS (legacy 2.1 profile) but is marked deprecated
  add_definitions(-DGL_SILENCE_DEPRECATION)
endif()

# Real-world behaviour, not the standard's "undefined behaviour": the code
# (id's and ours) may rely on what the hardware and compiler actually do, so
# the optimizer must not assume UB never happens and delete code because of
# it.  Every target here, bridge32 included when it is built in, gets:
#   signed overflow wraps (two's complement), pointer arithmetic wraps,
#   no type-based alias analysis (pointer casts and union punning just
#   read the bytes), null checks are kept even after a dereference, and
#   loops without side effects are not assumed to end.
# MSVC does no type-based alias analysis and keeps null checks already;
# its optimizer may assume signed overflow cannot happen, and the only
# switch against that is undocumented (see below).  See "Real-world behaviour" in MODERN_CHANGES.md.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  # -fwrapv-pointer is GCC 8+ and Clang 20+; GCC's -fno-strict-overflow
  # means both wraps (Clang before 20 takes it and ignores it, so GCC only).
  # Each flag is checked, and one a compiler doesn't know is left out.
  set(realworld -fwrapv -fwrapv-pointer -fno-strict-aliasing
      -fno-delete-null-pointer-checks -fno-finite-loops)
  if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    list(APPEND realworld -fno-strict-overflow)
  endif()
  include(CheckCCompilerFlag)
  set(CMAKE_REQUIRED_FLAGS -Werror)
  foreach(flag ${realworld})
    string(MAKE_C_IDENTIFIER "Q2_HAS${flag}" var)
    check_c_compiler_flag(${flag} ${var})
    if(${var})
      add_compile_options($<$<COMPILE_LANGUAGE:C>:${flag}>)
    endif()
  endforeach()
  unset(CMAKE_REQUIRED_FLAGS)
elseif(MSVC)
  # MSVC's optimizer may assume signed overflow can't happen. Its only
  # switch against that is undocumented and has changed name over the
  # years, and current compilers reject both spellings (error C1007), so
  # each is tried and used only if this compiler takes it.
  include(CheckCCompilerFlag)
  foreach(flag /d2UndefIntOverflow- /d2SSAOptimizerUndefinedIntOverflow-)
    string(MAKE_C_IDENTIFIER "HAS${flag}" var)
    check_c_compiler_flag(${flag} ${var})
    if(${var})
      add_compile_options($<$<COMPILE_LANGUAGE:C>:${flag}>)
      break()
    endif()
  endforeach()
endif()

if(MSVC)
  add_compile_options(/W1)
  set(CMAKE_C_FLAGS_RELEASE "/O2 /Ob2 /DNDEBUG")
else()
  add_compile_options(-w -fcommon)
  # no fused multiply-adds: a*b+c rounds twice on every CPU, so floating
  # point gives the same bits on x86 and ARM (q_shared.c's maths, the
  # renderers' frame hashes)
  add_compile_options(-ffp-contract=off)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(i.86|x86)$" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    # SSE2 scalar math instead of x87.  This matters a lot for the software
    # renderer's C paths: on x87 every (int)float cast compiles to a pair of
    # FPU control-word reloads, and the span drawers do several per span.
    add_compile_options(-msse2 -mfpmath=sse)
  endif()
  set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
  set(CMAKE_SHARED_LIBRARY_PREFIX "")
  set(CMAKE_SHARED_MODULE_PREFIX "")
  if(WIN32)
    # keep the stdcall/cdecl exports undecorated like the MSVC .def files
    set(DLL_LINK -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--kill-at)
  endif()
endif()

# Find SDL3 (and each other) next to the executable at run time
if(APPLE)
  set(CMAKE_BUILD_RPATH "@executable_path")
  set(CMAKE_INSTALL_RPATH "@executable_path")
elseif(UNIX)
  set(CMAKE_BUILD_RPATH "$ORIGIN")
  set(CMAKE_INSTALL_RPATH "$ORIGIN")
endif()

set(SHARED game/q_shared.c)
if(WIN32)
  set(PLATFORM_SH win32/q_shwin.c)
  set(PLATFORM_NET win32/net_wins.c)
else()
  set(PLATFORM_SH sdl/q_shunix.c linux/glob.c)
  set(PLATFORM_NET linux/net_udp.c)
endif()

# --------------------------------------------- Ogg Theora / Vorbis decoders
# For the HD and AI-upscaled cinematics (client/cl_ogv.c).  Xiph's libogg,
# libvorbis and libtheora, BSD licensed (GPL compatible), decoder parts only,
# vendored in third_party/ with their licences.
add_library(xiph STATIC
  third_party/ogg/src/bitwise.c third_party/ogg/src/framing.c
  third_party/vorbis/lib/analysis.c third_party/vorbis/lib/bitrate.c
  third_party/vorbis/lib/block.c third_party/vorbis/lib/codebook.c
  third_party/vorbis/lib/envelope.c third_party/vorbis/lib/floor0.c
  third_party/vorbis/lib/floor1.c third_party/vorbis/lib/info.c
  third_party/vorbis/lib/lookup.c third_party/vorbis/lib/lpc.c
  third_party/vorbis/lib/lsp.c third_party/vorbis/lib/mapping0.c
  third_party/vorbis/lib/mdct.c third_party/vorbis/lib/psy.c
  third_party/vorbis/lib/registry.c third_party/vorbis/lib/res0.c
  third_party/vorbis/lib/sharedbook.c third_party/vorbis/lib/smallft.c
  third_party/vorbis/lib/synthesis.c third_party/vorbis/lib/window.c
  third_party/theora/lib/bitpack.c third_party/theora/lib/decinfo.c
  third_party/theora/lib/decode.c third_party/theora/lib/dequant.c
  third_party/theora/lib/fragment.c third_party/theora/lib/huffdec.c
  third_party/theora/lib/idct.c third_party/theora/lib/info.c
  third_party/theora/lib/internal.c third_party/theora/lib/quant.c
  third_party/theora/lib/state.c)
target_include_directories(xiph PUBLIC
  third_party/ogg/include third_party/vorbis/include third_party/theora/include
  PRIVATE third_party/vorbis/lib)

# ---------------------------------------------------------------- quake2
# Build id (git commit count and hash) for the version string, refreshed on
# every build.
set(Q2_GEN ${CMAKE_BINARY_DIR}/generated)
add_custom_target(buildinfo
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${Q2_GEN}/q2_buildinfo.h
          -P ${CMAKE_SOURCE_DIR}/cmake/buildinfo.cmake
  BYPRODUCTS ${Q2_GEN}/q2_buildinfo.h
  COMMENT "Updating build id")

add_executable(quake2 WIN32
  client/cl_cin.c client/cl_ogv.c client/cl_ents.c client/cl_fx.c client/cl_input.c
  client/cl_bench.c client/cl_capture.c client/cl_inv.c client/cl_preset.c client/cl_subs.c client/cl_mods.c client/cl_main.c client/cl_newfx.c client/cl_parse.c
  client/cl_portmap.c client/cl_pred.c client/cl_scrn.c client/cl_tent.c client/cl_view.c
  client/console.c client/keys.c client/menu.c client/qmenu.c
  client/snd_dma.c client/snd_mem.c client/snd_mix.c client/x86.c
  client/vid_menu.c client/cl_discord.c client/discord_rpc.c client/cl_links.c
  qcommon/cmd.c qcommon/cmodel.c qcommon/common.c qcommon/crc.c
  qcommon/cvar.c qcommon/files.c qcommon/md4.c qcommon/net_chan.c
  qcommon/net_portmap.c qcommon/pmove.c
  server/sv_ccmds.c server/sv_ents.c server/sv_game.c server/sv_init.c
  server/sv_main.c server/sv_send.c server/sv_user.c server/sv_world.c
  server/sv_bridge32.c server/sv_gamebench.c
  sdl/sys_sdl.c sdl/vid_sdl.c sdl/in_sdl.c sdl/snd_sdl.c sdl/cd_null.c sdl/http_sdl.c
  third_party/miniz/miniz.c
  sdl/discord_ipc.c sdl/gamedata.c sdl/links_sdl.c
  ${PLATFORM_SH} ${PLATFORM_NET}
  game/m_flash.c ${SHARED})
if(WIN32)
  target_sources(quake2 PRIVATE win32/q2.rc win32/steam_win.c)
  target_link_libraries(quake2 winmm ws2_32 wsock32 iphlpapi advapi32 winhttp)
  if(NOT MSVC)
    target_link_libraries(quake2 -static-libgcc)
  endif()
else()
  find_package(Threads REQUIRED)
  target_link_libraries(quake2 m Threads::Threads)
endif()
target_link_libraries(quake2 xiph SDL3::SDL3-shared)
add_dependencies(quake2 buildinfo)

# The engine's test tools: the capture command and capture_* cvars
# (tools/rendertest, tools/regression) and the timedemo results file,
# bench_out (tools/benchmark).  A server can put any console text into a
# client's command buffer (id's stufftext), and these reach the system shell
# (capture_cmd) or write files at any path, so the release build
# (.github/workflows/release.yml) turns them off.  On by default, so local
# and CI builds keep them.
option(Q2_TEST_TOOLS "Build the capture and benchmark test tools into the engine (not for release builds)" ON)
if(Q2_TEST_TOOLS)
  target_compile_definitions(quake2 PRIVATE Q2_TEST_TOOLS)
endif()

# 64-bit builds can run 32-bit gamex86.dll mods through bridge32, an x86-32
# emulator library (github.com/isnotnullable/bridge32, MIT).  On by default
# for 64-bit Windows, opt-in (-DQ2_BRIDGE32=ON) on 64-bit Linux and macOS.
# Point BRIDGE32_DIR at a checkout, or leave it empty to fetch the pinned
# commit (bridge32 PR #53: its 1.0 candidate, plus writes held to the
# game's folder and off program files, which sv_bridge32.c uses).
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  if(WIN32)
    option(Q2_BRIDGE32 "Load 32-bit gamex86.dll mods through bridge32" ON)
  else()
    option(Q2_BRIDGE32 "Load 32-bit gamex86.dll mods through bridge32" OFF)
  endif()
else()
  set(Q2_BRIDGE32 OFF)
endif()
if(Q2_BRIDGE32)
  set(BRIDGE32_DIR "" CACHE PATH "bridge32 source tree (empty: download it)")
  set(BRIDGE32_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  if(BRIDGE32_DIR)
    add_subdirectory(${BRIDGE32_DIR} ${CMAKE_BINARY_DIR}/bridge32 EXCLUDE_FROM_ALL)
  else()
    include(FetchContent)
    FetchContent_Declare(bridge32
      GIT_REPOSITORY https://github.com/isnotnullable/bridge32.git
      GIT_TAG 06d07a6378949f01c100c0789d2095ec56d8f197)
    FetchContent_GetProperties(bridge32)
    if(NOT bridge32_POPULATED)
      FetchContent_Populate(bridge32)
      add_subdirectory(${bridge32_SOURCE_DIR} ${bridge32_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
  endif()
  target_compile_definitions(quake2 PRIVATE USE_BRIDGE32)
  target_link_libraries(quake2 bridge32)
endif()
target_include_directories(quake2 PRIVATE ${Q2_GEN})

# ------------------------------------------------------------- ref_soft
add_library(ref_soft MODULE
  ref_soft/r_aclip.c ref_soft/r_alias.c ref_soft/r_bsp.c ref_soft/r_draw.c
  ref_soft/r_edge.c ref_soft/r_image.c ref_soft/r_light.c ref_soft/r_main.c
  ref_soft/r_misc.c ref_soft/r_model.c ref_soft/r_part.c ref_soft/r_poly.c
  ref_soft/r_polyse.c ref_soft/r_rast.c ref_soft/r_scan.c ref_soft/r_sprite.c
  ref_soft/r_surf.c ref_soft/r_tc.c ref_soft/r_simd.c ref_soft/r_thread.c ref_soft/r_prof.c
  ref_soft/r_mirror.c ref_shared/r_reflect.c ref_shared/r_upscaled.c
  sdl/rw_sdl.c ${PLATFORM_SH} ${SHARED})
find_package(Threads REQUIRED)
target_link_libraries(ref_soft SDL3::SDL3-shared Threads::Threads ${DLL_LINK})

# --------------------------------------------------------------- ref_gl
add_library(ref_gl MODULE
  ref_gl/gl_draw.c ref_gl/gl_image.c ref_gl/gl_light.c ref_gl/gl_mesh.c
  ref_gl/gl_model.c ref_gl/gl_rmain.c ref_gl/gl_rmisc.c ref_gl/gl_rsurf.c
  ref_gl/gl_warp.c ref_gl/gl_reflect.c ref_shared/r_upscaled.c
  ref_shared/r_reflect.c
  sdl/glimp_sdl.c sdl/qgl_sdl.c ${PLATFORM_SH} ${SHARED})
target_link_libraries(ref_gl SDL3::SDL3-shared ${DLL_LINK})

# --------------------------------------------------------------- ref_vk
# Vulkan renderer: ref_gl's scene code built again with REF_VK, on the
# Vulkan back end in ref_vk/ (see ref_vk/vk_local.h).  Vulkan is loaded at
# run time through SDL, so only the headers in third_party/vulkan are needed.
add_library(ref_vk MODULE
  ref_gl/gl_draw.c ref_gl/gl_image.c ref_gl/gl_light.c ref_gl/gl_mesh.c
  ref_gl/gl_model.c ref_gl/gl_rmain.c ref_gl/gl_rmisc.c ref_gl/gl_rsurf.c
  ref_gl/gl_warp.c ref_gl/gl_reflect.c ref_shared/r_upscaled.c ref_shared/r_reflect.c
  ref_vk/vk_backend.c ref_vk/qgl_vk.c
  sdl/vkimp_sdl.c ${PLATFORM_SH} ${SHARED})
target_compile_definitions(ref_vk PRIVATE REF_VK VK_REFLECT)
target_include_directories(ref_vk PRIVATE third_party/vulkan/include)
target_link_libraries(ref_vk SDL3::SDL3-shared ${DLL_LINK})

if(WIN32)
  target_sources(ref_soft PRIVATE ref_soft/ref_soft.def)
  target_sources(ref_gl PRIVATE ref_gl/ref_gl.def)
  target_sources(ref_vk PRIVATE ref_gl/ref_gl.def)
  target_link_libraries(ref_soft winmm)
  target_link_libraries(ref_gl winmm)
  target_link_libraries(ref_vk winmm)
else()
  target_link_libraries(ref_soft m)
  target_link_libraries(ref_gl m)
  target_link_libraries(ref_vk m)
endif()

# ------------------------------------------------- texture upscale helper
# tools/upscale-textures: unpacks the game's textures for Real-ESRGAN and
# assembles the results for the r_upscaled / r_upscaled_pics options
add_executable(q2texprep tools/upscale-textures/q2texprep.c)
if(WIN32 AND NOT MSVC)
  target_link_libraries(q2texprep -static-libgcc)
elseif(UNIX)
  target_link_libraries(q2texprep m)
endif()

# tools/upscale-textures: runs the game-texture ONNX models with ONNX Runtime,
# which it loads at run time (the x64 DirectML build on Windows, so 64-bit
# builds only)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  add_executable(q2onnx tools/upscale-textures/q2onnx.c)
  if(WIN32 AND NOT MSVC)
    target_link_libraries(q2onnx -static-libgcc)
  elseif(UNIX)
    target_link_libraries(q2onnx m ${CMAKE_DL_LIBS})
  endif()
endif()

# ------------------------------------------------ renderer test comparer
# tools/rendertest: compares the renderers' captured frames as they play
add_executable(rtcompare tools/rendertest/rtcompare.c)
if(WIN32)
  target_link_libraries(rtcompare ws2_32)
  if(NOT MSVC)
    target_link_libraries(rtcompare -static-libgcc)
  endif()
else()
  target_link_libraries(rtcompare m)
endif()

# ----------------------------------------------------------- game library
# 32-bit Windows keeps id's name (gamex86.dll) so existing mods load;
# everything else is game.dll / game.dylib / game.so.
file(GLOB GAME_SRC game/*.c)
add_library(game MODULE ${GAME_SRC})
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  set_target_properties(game PROPERTIES OUTPUT_NAME gamex86)
endif()
foreach(cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
  set_target_properties(game PROPERTIES LIBRARY_OUTPUT_DIRECTORY${cfg} ${Q2_OUT}/baseq2)
endforeach()
if(WIN32)
  target_sources(game PRIVATE game/game.def)
  target_link_libraries(game winmm ${DLL_LINK})
else()
  target_link_libraries(game m)
endif()

# The Modern game: id's game code again plus the Modern-only extras, built
# with Q2_MODERN into its own game folder (modern/), loaded like a mod. The
# Pure game above stays id's code exactly.
file(GLOB GAME_MODERN_SRC game_modern/*.c)
add_library(game_modern MODULE ${GAME_SRC} ${GAME_MODERN_SRC})
target_compile_definitions(game_modern PRIVATE Q2_MODERN)
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  set_target_properties(game_modern PROPERTIES OUTPUT_NAME gamex86)
else()
  set_target_properties(game_modern PROPERTIES OUTPUT_NAME game)
endif()
foreach(cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
  set_target_properties(game_modern PROPERTIES LIBRARY_OUTPUT_DIRECTORY${cfg} ${Q2_OUT}/modern)
endforeach()
if(WIN32)
  target_sources(game_modern PRIVATE game/game.def)
  target_link_libraries(game_modern winmm ${DLL_LINK})
else()
  target_link_libraries(game_modern m)
endif()

# id's Capture the Flag (ctf/, from the 3.21 source), built into ctf/ so the
# mod installer offers it with only its maps and sounds to download.
file(GLOB GAME_CTF_SRC ctf/*.c)
add_library(game_ctf MODULE ${GAME_CTF_SRC})
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  set_target_properties(game_ctf PROPERTIES OUTPUT_NAME gamex86)
else()
  set_target_properties(game_ctf PROPERTIES OUTPUT_NAME game)
endif()
foreach(cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
  set_target_properties(game_ctf PROPERTIES LIBRARY_OUTPUT_DIRECTORY${cfg} ${Q2_OUT}/ctf)
endforeach()
if(WIN32)
  target_sources(game_ctf PRIVATE ctf/ctf.def)
  target_link_libraries(game_ctf winmm ${DLL_LINK})
else()
  target_link_libraries(game_ctf m)
endif()

if(APPLE)
  # SDL_LoadObject looks for ref_*.dylib / game.dylib
  set_target_properties(ref_soft ref_gl ref_vk game game_modern game_ctf PROPERTIES SUFFIX ".dylib")
endif()

# ------------------------------------------- the mod installer's mod list
add_custom_command(TARGET quake2 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_SOURCE_DIR}/mods/modlist.txt ${Q2_OUT}/modlist.txt
  COMMENT "Copying the mod list next to quake2")

# ---------------------------------------------- SDL3 next to the executable
add_custom_command(TARGET quake2 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          $<TARGET_FILE:SDL3::SDL3-shared> ${Q2_OUT}/
  COMMENT "Copying the SDL3 library next to quake2")
if(APPLE OR (UNIX AND NOT WIN32))
  # the versioned name the libraries were linked against (libSDL3.0.dylib,
  # libSDL3.so.0)
  add_custom_command(TARGET quake2 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_SONAME_FILE:SDL3::SDL3-shared> ${Q2_OUT}/)
endif()
