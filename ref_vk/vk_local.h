/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
/*
** VK_LOCAL.H
**
** The Vulkan back end of ref_vk.
**
** ref_vk draws with the same scene code as ref_gl (the ref_gl sources, built a
** second time with REF_VK defined), so the two renderers show the same
** picture and every fix or feature in one reaches the other.  What is
** different is underneath: the fixed-function OpenGL 1.1 calls that code
** makes (qgl*) are implemented in qgl_vk.c on top of this back end.
**
**   qgl_vk.c      GL state (blend, depth, alpha test, texture units, matrix
**                 stacks, current colour and texcoords) and Begin/End
**                 primitives, turned into indexed triangle lists
**   vk_backend.c  instance, device, swapchain, frames in flight, textures
**                 and uploads, the pipeline cache, and batching: draws with
**                 the same state are merged into one vkCmdDrawIndexed
**
** Frames: the scene and the 2D layer are drawn into an offscreen colour
** target (vk.scene) that is blitted to the swapchain image at the end of
** the frame.  The offscreen target keeps its contents between frames like
** the old GL back buffer did, serves screenshots, and lets later passes
** (water reflections) render into other targets and come back with
** VKB_SuspendPass / VKB_ResumePass.
**
** Uploads: every texture upload in a frame is recorded into that frame's
** upload command buffer, which is submitted ahead of its draw command
** buffer.  A texture that is re-specified (TexImage2D) after it was drawn
** with in the same frame gets a new image, so earlier draws keep the old
** picture, exactly as GL would show it.
*/
#ifndef VK_LOCAL_H
#define VK_LOCAL_H

// include ../client/ref.h (or gl_local.h) first: q_shared.h has no include
// guard, and its qboolean must come before SDL's true/false
#define VK_NO_PROTOTYPES
#include "../third_party/vulkan/include/vulkan/vulkan_core.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#define VK_FRAMES_IN_FLIGHT		2
#define VK_MAX_TEXTURES			4096		// GL texture names 0..4095
#define VK_MAX_SWAPCHAIN_IMAGES	8

// ------------------------------------------------------- function loading

#define VK_GLOBAL_FUNCS \
	VKF(vkCreateInstance) \
	VKF(vkEnumerateInstanceExtensionProperties) \
	VKF(vkEnumerateInstanceLayerProperties)

#define VK_INSTANCE_FUNCS \
	VKF(vkDestroyInstance) \
	VKF(vkEnumeratePhysicalDevices) \
	VKF(vkGetPhysicalDeviceProperties) \
	VKF(vkGetPhysicalDeviceFeatures) \
	VKF(vkGetPhysicalDeviceQueueFamilyProperties) \
	VKF(vkGetPhysicalDeviceMemoryProperties) \
	VKF(vkGetPhysicalDeviceFormatProperties) \
	VKF(vkEnumerateDeviceExtensionProperties) \
	VKF(vkCreateDevice) \
	VKF(vkGetDeviceProcAddr) \
	VKF(vkDestroySurfaceKHR) \
	VKF(vkGetPhysicalDeviceSurfaceSupportKHR) \
	VKF(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) \
	VKF(vkGetPhysicalDeviceSurfaceFormatsKHR) \
	VKF(vkGetPhysicalDeviceSurfacePresentModesKHR)

#define VK_DEVICE_FUNCS \
	VKF(vkDestroyDevice) \
	VKF(vkGetDeviceQueue) \
	VKF(vkDeviceWaitIdle) \
	VKF(vkQueueSubmit) \
	VKF(vkQueueWaitIdle) \
	VKF(vkCreateSwapchainKHR) \
	VKF(vkDestroySwapchainKHR) \
	VKF(vkGetSwapchainImagesKHR) \
	VKF(vkAcquireNextImageKHR) \
	VKF(vkQueuePresentKHR) \
	VKF(vkCreateCommandPool) \
	VKF(vkDestroyCommandPool) \
	VKF(vkResetCommandPool) \
	VKF(vkAllocateCommandBuffers) \
	VKF(vkResetCommandBuffer) \
	VKF(vkBeginCommandBuffer) \
	VKF(vkEndCommandBuffer) \
	VKF(vkCreateFence) \
	VKF(vkDestroyFence) \
	VKF(vkWaitForFences) \
	VKF(vkResetFences) \
	VKF(vkCreateSemaphore) \
	VKF(vkDestroySemaphore) \
	VKF(vkAllocateMemory) \
	VKF(vkFreeMemory) \
	VKF(vkMapMemory) \
	VKF(vkUnmapMemory) \
	VKF(vkCreateBuffer) \
	VKF(vkDestroyBuffer) \
	VKF(vkGetBufferMemoryRequirements) \
	VKF(vkBindBufferMemory) \
	VKF(vkCreateImage) \
	VKF(vkDestroyImage) \
	VKF(vkGetImageMemoryRequirements) \
	VKF(vkBindImageMemory) \
	VKF(vkCreateImageView) \
	VKF(vkDestroyImageView) \
	VKF(vkCreateSampler) \
	VKF(vkDestroySampler) \
	VKF(vkCreateRenderPass) \
	VKF(vkDestroyRenderPass) \
	VKF(vkCreateFramebuffer) \
	VKF(vkDestroyFramebuffer) \
	VKF(vkCreateShaderModule) \
	VKF(vkDestroyShaderModule) \
	VKF(vkCreateDescriptorSetLayout) \
	VKF(vkDestroyDescriptorSetLayout) \
	VKF(vkCreatePipelineLayout) \
	VKF(vkDestroyPipelineLayout) \
	VKF(vkCreateGraphicsPipelines) \
	VKF(vkDestroyPipeline) \
	VKF(vkCreateDescriptorPool) \
	VKF(vkDestroyDescriptorPool) \
	VKF(vkAllocateDescriptorSets) \
	VKF(vkFreeDescriptorSets) \
	VKF(vkUpdateDescriptorSets) \
	VKF(vkCmdBeginRenderPass) \
	VKF(vkCmdEndRenderPass) \
	VKF(vkCmdBindPipeline) \
	VKF(vkCmdBindDescriptorSets) \
	VKF(vkCmdBindVertexBuffers) \
	VKF(vkCmdBindIndexBuffer) \
	VKF(vkCmdPushConstants) \
	VKF(vkCmdSetViewport) \
	VKF(vkCmdSetScissor) \
	VKF(vkCmdDrawIndexed) \
	VKF(vkCmdClearAttachments) \
	VKF(vkCmdClearColorImage) \
	VKF(vkCmdPipelineBarrier) \
	VKF(vkCmdCopyBufferToImage) \
	VKF(vkCmdCopyImageToBuffer) \
	VKF(vkCmdCopyImage) \
	VKF(vkCmdBlitImage)

#define VKF(name) extern PFN_##name q##name;
VKF(vkGetInstanceProcAddr)
VK_GLOBAL_FUNCS
VK_INSTANCE_FUNCS
VK_DEVICE_FUNCS
#undef VKF

// ------------------------------------------------------------- textures

typedef struct vkimage_s
{
	VkImage			image;
	VkImageView		view;
	VkDeviceMemory	memory;
	int				width, height, levels;
	struct vkdesc_s	*descs;			// descriptor sets made for this image
	int				used_serial;	// last frame that drew with it
} vkimage_t;

typedef struct vkdesc_s
{
	int				samplerkey;
	VkDescriptorSet	set;
	struct vkdesc_s	*next;
} vkdesc_t;

typedef struct
{
	vkimage_t		*img;			// NULL until TexImage2D
	int				defined_levels;	// mip levels given so far
	qboolean		noalpha;		// GL_RGB-like internal format: alpha reads 1
	// GL sampler state
	int				min_filter, mag_filter, wrap_s, wrap_t;
} vktex_t;

extern vktex_t	vk_textures[VK_MAX_TEXTURES];

// ------------------------------------------------------------- drawing

typedef struct
{
	float	xyz[3];
	float	st0[3];			// s, t, q (q is 1 except for glTexCoord4f)
	float	st1[2];
	float	rgba[4];
} vkvert_t;

// pipeline key bits
#define PK_BLEND			0x00000001
#define PK_SRC_SHIFT		1			// 4 bits: VkBlendFactor
#define PK_DST_SHIFT		5			// 4 bits
#define PK_DEPTHTEST		0x00000200
#define PK_DEPTHWRITE		0x00000400
#define PK_DEPTHFUNC_SHIFT	11			// 3 bits: VkCompareOp
#define PK_CULL_SHIFT		14			// 2 bits: 0 none 1 front 2 back
#define PK_LINEMODE			0x00010000	// polygon mode line
#define PK_TOPO_SHIFT		17			// 2 bits: 0 tris 1 lines 2 points
#define PK_COLORMASK_OFF	0x00080000

// push-constant flags for the fragment shader
#define PF_TEX0				0x0001
#define PF_TEX0_MODE_SHIFT	1			// 2 bits: 0 replace 1 modulate 2 add 3 decal
#define PF_TEX0_NOALPHA		0x0008
#define PF_TEX1				0x0010
#define PF_TEX1_MODE_SHIFT	5
#define PF_TEX1_NOALPHA		0x0080
#define PF_ALPHATEST		0x0100
#define PF_ALPHAFUNC_SHIFT	9			// 3 bits: GL alpha func - GL_NEVER
#define PF_CLIPPLANE		0x1000		// user clip plane (GL_CLIP_PLANE0) in push.clip

typedef struct
{
	float		mvp[16];
	unsigned	flags;
	float		alpharef;
	float		pad[2];
	float		clip[4];		// GL_CLIP_PLANE0 in object space
} vkpush_t;

typedef struct
{
	unsigned	pipekey;
	vkpush_t	push;
	int			tex[2];			// GL texture names, -1 = none
	int			samplerkey[2];
	VkViewport	viewport;
	VkRect2D	scissor;
} vkdrawstate_t;

// ------------------------------------------------------------- backend api

qboolean	VKB_Init( void );					// instance (no window needed)
qboolean	VKB_SetWindow( SDL_Window *window, int width, int height );
void		VKB_ReleaseWindow( void );
void		VKB_Shutdown( void );
const char	*VKB_DeviceName( void );
const char	*VKB_VersionString( void );
void		VKB_SetSwapInterval( int interval );

qboolean	VKB_BeginFrame( void );
void		VKB_EndFrame( void );
qboolean	VKB_InFrame( void );
void		VKB_Finish( void );
int			VKB_Width( void );
int			VKB_Height( void );

void		VKB_SuspendPass( void );			// for passes into other targets
void		VKB_ResumePass( void );

void		VKB_Draw( const vkdrawstate_t *st, const vkvert_t *verts, int numverts,
					  const unsigned *indexes, int numindexes );
void		VKB_Clear( const VkRect2D *rect, qboolean color, const float rgba[4],
					   qboolean depth, float depthvalue, qboolean stencil, int stencilvalue );

// textures: GL names, RGBA8 data (NULL = leave undefined)
void		VKB_TexImage( int name, int level, int width, int height, const byte *rgba );
void		VKB_TexSubImage( int name, int level, int x, int y, int width, int height, const byte *rgba );
void		VKB_DeleteTexture( int name );
int			VKB_MaxTextureSize( void );
qboolean	VKB_HasClipDistance( void );	// GL_CLIP_PLANE0 works (shaderClipDistance)

// reads the last finished frame: RGB rows from the bottom up like glReadPixels
void		VKB_CopyToTexture( int name, int xoffset, int yoffset, int x, int y, int width, int height );
void		VKB_ReadPixels( int x, int y, int width, int height, byte *rgb );

#endif
