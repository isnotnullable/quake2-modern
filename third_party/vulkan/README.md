Khronos Vulkan headers (C API only), from
https://github.com/KhronosGroup/Vulkan-Headers tag v1.4.309.

Only the C headers ref_vk needs are kept: include/vulkan/vulkan_core.h,
include/vulkan/vk_platform.h and the include/vk_video headers that
vulkan_core.h includes.  ref_vk defines VK_NO_PROTOTYPES and loads every
function at run time through SDL_Vulkan_GetVkGetInstanceProcAddr, so no
Vulkan SDK or import library is needed to build.

Licence: Apache-2.0 (see LICENSE.md and LICENSES/).  Quake 2 is GPL v2 "or
any later version"; builds that include ref_vk are distributed under GPL v3,
which is compatible with Apache-2.0.
