# Modern build for the Win32 port of Quake 2 (32-bit x86).
#
# Works with Visual Studio (choose the Win32 platform: -A Win32) and with
# MinGW-w64 (native MSYS2 or the cross toolchain in cmake/mingw-i686.cmake).
# The 1997 MASM/inline-asm paths are not built: C_ONLY is defined, so the
# portable C rasterizers are used (and these are what the performance pass
# in ref_soft targets).
cmake_minimum_required(VERSION 3.10)
project(quake2 C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "Quake 2 3.21 is 32-bit only. Configure with -A Win32 (Visual Studio) or an i686 MinGW toolchain.")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_definitions(-DC_ONLY -D_CRT_SECURE_NO_WARNINGS -DWIN32 -D_WINDOWS)
if(MSVC)
  # /arch:SSE2 is already the default for 32-bit MSVC since VS2012
  add_compile_options(/W1)
  set(CMAKE_C_FLAGS_RELEASE "/O2 /Ob2 /DNDEBUG")
else()
  add_compile_options(-w -fno-strict-aliasing -fcommon)
  # SSE2 scalar math instead of x87.  This matters a lot for the software
  # renderer's C paths: on x87 every (int)float cast compiles to a pair of
  # FPU control-word reloads, and the span drawers do several per span.
  add_compile_options(-msse2 -mfpmath=sse)
  set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
  set(CMAKE_SHARED_LIBRARY_PREFIX "")
  # keep the stdcall/cdecl exports undecorated like the MSVC .def files
  set(DLL_LINK -static-libgcc -Wl,--enable-stdcall-fixup -Wl,--kill-at)
endif()

set(SHARED game/q_shared.c)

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

# ---------------------------------------------------------------- quake2.exe
add_executable(quake2 WIN32
  client/cl_cin.c client/cl_ogv.c client/cl_ents.c client/cl_fx.c client/cl_input.c
  client/cl_inv.c client/cl_main.c client/cl_newfx.c client/cl_parse.c
  client/cl_pred.c client/cl_scrn.c client/cl_tent.c client/cl_view.c
  client/console.c client/keys.c client/menu.c client/qmenu.c
  client/snd_dma.c client/snd_mem.c client/snd_mix.c client/x86.c
  qcommon/cmd.c qcommon/cmodel.c qcommon/common.c qcommon/crc.c
  qcommon/cvar.c qcommon/files.c qcommon/md4.c qcommon/net_chan.c
  qcommon/pmove.c
  server/sv_ccmds.c server/sv_ents.c server/sv_game.c server/sv_init.c
  server/sv_main.c server/sv_send.c server/sv_user.c server/sv_world.c
  win32/cd_win.c win32/conproc.c win32/in_win.c win32/net_wins.c
  win32/q_shwin.c win32/snd_win.c win32/sys_win.c win32/vid_dll.c
  win32/vid_menu.c win32/steam_win.c win32/q2.rc
  game/m_flash.c ${SHARED})
target_link_libraries(quake2 xiph winmm wsock32 user32 gdi32 kernel32 advapi32)
if(NOT MSVC)
  target_link_libraries(quake2 -static-libgcc)
endif()

# ------------------------------------------------------------- ref_soft.dll
add_library(ref_soft SHARED
  ref_soft/r_aclip.c ref_soft/r_alias.c ref_soft/r_bsp.c ref_soft/r_draw.c
  ref_soft/r_edge.c ref_soft/r_image.c ref_soft/r_light.c ref_soft/r_main.c
  ref_soft/r_misc.c ref_soft/r_model.c ref_soft/r_part.c ref_soft/r_poly.c
  ref_soft/r_polyse.c ref_soft/r_rast.c ref_soft/r_scan.c ref_soft/r_sprite.c
  ref_soft/r_surf.c
  win32/rw_ddraw.c win32/rw_dib.c win32/rw_imp.c win32/q_shwin.c
  ref_soft/ref_soft.def ${SHARED})
target_link_libraries(ref_soft user32 gdi32 winmm kernel32 ${DLL_LINK})

# --------------------------------------------------------------- ref_gl.dll
add_library(ref_gl SHARED
  ref_gl/gl_draw.c ref_gl/gl_image.c ref_gl/gl_light.c ref_gl/gl_mesh.c
  ref_gl/gl_model.c ref_gl/gl_rmain.c ref_gl/gl_rmisc.c ref_gl/gl_rsurf.c
  ref_gl/gl_warp.c
  win32/glw_imp.c win32/qgl_win.c win32/q_shwin.c
  ref_gl/ref_gl.def ${SHARED})
target_link_libraries(ref_gl user32 gdi32 winmm kernel32 ${DLL_LINK})

# ------------------------------------------------------------ gamex86.dll
file(GLOB GAME_SRC game/*.c)
add_library(game SHARED ${GAME_SRC} game/game.def)
set_target_properties(game PROPERTIES OUTPUT_NAME gamex86)
target_link_libraries(game user32 winmm kernel32 ${DLL_LINK})
