#!/bin/sh
# Compiles the ref_vk shaders to SPIR-V C arrays (q2_vert.h, q2_vert_clip.h,
# q2_frag.h).
# The generated headers are committed, so building the game does not need
# glslangValidator; run this only after editing a shader.
#   Debian/Ubuntu: sudo apt install glslang-tools
set -e
cd "$(dirname "$0")"
glslangValidator -V --target-env vulkan1.1 --vn q2_vert -o q2_vert.h q2.vert
glslangValidator -V --target-env vulkan1.1 -DCLIP --vn q2_vert_clip -o q2_vert_clip.h q2.vert
glslangValidator -V --target-env vulkan1.1 --vn q2_frag -o q2_frag.h q2.frag
