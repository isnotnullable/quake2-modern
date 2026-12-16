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
** VK_BACKEND.C
**
** Vulkan 1.1 device, swapchain, frames, textures, pipelines and batched
** drawing for ref_vk.  See vk_local.h for the overall design.
*/
#include <string.h>
#include <stdlib.h>
#include "../client/ref.h"
#include "vk_local.h"
#include <SDL3/SDL_timer.h>

#include "shaders/q2_vert.h"
#include "shaders/q2_vert_clip.h"
#include "shaders/q2_frag.h"

/*
** vk_speeds 1: every 200 frames, print where the CPU spent each frame on
** average: waiting for the GPU (fence), waiting for a swapchain image,
** recording the frame, submitting and presenting.
*/
enum { SPD_FENCE, SPD_ACQUIRE, SPD_RECORD, SPD_SUBMIT, SPD_PRESENT, SPD_FRAME, SPD_OUTSIDE, SPD_SLOT, SPD_NUM };
static double	spd_ms[SPD_NUM];
static int		spd_frames, spd_draws, spd_batches, spd_newimages;
static double	spd_upload_kb;
static Uint64	spd_last_end, spd_rec_start;

static double SPD_Ms( Uint64 from, Uint64 to )
{
	return ( double ) ( to - from ) * 1000.0 / ( double ) SDL_GetPerformanceFrequency();
}

extern refimport_t ri;

#define VKF(name) PFN_##name q##name;
VKF(vkGetInstanceProcAddr)
VK_GLOBAL_FUNCS
VK_INSTANCE_FUNCS
VK_DEVICE_FUNCS
#undef VKF

vktex_t	vk_textures[VK_MAX_TEXTURES];

#define STAGING_CHUNK		(16*1024*1024)
#define STAGING_FLUSH		(192*1024*1024)	// submit uploads past this much
#define VERTEX_CHUNK		(4*1024*1024)
#define INDEX_CHUNK			(1024*1024)
#define MAX_CHUNKS			64
#define MAX_PIPELINES		256
#define MAX_SAMPLERS		256
#define MAX_DESCRIPTOR_SETS	16384

typedef struct
{
	VkBuffer		buf;
	VkDeviceMemory	mem;
	byte			*map;
	VkDeviceSize	size, used;
} vkbuf_t;

typedef struct
{
	vkbuf_t		chunks[MAX_CHUNKS];
	int			num, cur;
	VkDeviceSize chunksize;
	VkBufferUsageFlags usage;
} vkring_t;

typedef struct
{
	VkCommandPool	pool;
	VkCommandBuffer	upload_cb, draw_cb;
	VkFence			fence;
	VkSemaphore		acquire_sem;
	qboolean		submitted;
	int				serial;			// submission number of the last submit
	vkring_t		staging, vertices, indexes;
	VkDeviceSize	staged;			// bytes staged since the last flush
} vkframe_t;

typedef enum { GB_IMAGE, GB_BUFFER, GB_DESC } garbagetype_t;

typedef struct garbage_s
{
	garbagetype_t	type;
	int				safe_serial;	// may go once this submission is done
	vkimage_t		*img;
	VkBuffer		buf;
	VkDeviceMemory	mem;
	struct garbage_s *next;
} garbage_t;

typedef struct
{
	VkInstance			instance;
	VkPhysicalDevice	phys;
	VkDevice			device;
	VkQueue				queue;
	uint32_t			qfamily;
	VkPhysicalDeviceProperties props;
	VkPhysicalDeviceMemoryProperties memprops;
	qboolean			fillmodenonsolid;
	qboolean			clipdistance;	// shaderClipDistance: q2_vert_clip is in use
	char				version[64];

	SDL_Window			*window;
	VkSurfaceKHR		surface;
	VkSwapchainKHR		swapchain;
	VkFormat			swapformat;
	VkExtent2D			swapextent;
	uint32_t			numswapimages;
	VkImage				swapimages[VK_MAX_SWAPCHAIN_IMAGES];
	VkSemaphore			present_sem[VK_MAX_SWAPCHAIN_IMAGES];
	qboolean			recreate_swapchain;
	int					swapinterval;

	// offscreen scene target
	int					width, height;
	VkFormat			depthformat;
	vkimage_t			color, depth;
	VkRenderPass		rp_clear, rp_load;
	VkFramebuffer		framebuffer;

	VkDescriptorSetLayout setlayout;
	VkPipelineLayout	pipelayout;
	VkDescriptorPool	descpool;
	VkShaderModule		vs, fs;
	struct { unsigned key; VkPipeline pipe; } pipelines[MAX_PIPELINES];
	int					numpipelines;
	struct { int key; VkSampler sampler; } samplers[MAX_SAMPLERS];
	int					numsamplers;
	vkimage_t			white;

	vkframe_t			frames[VK_FRAMES_IN_FLIGHT];
	int					curframe;
	qboolean			slot_acquired;
	qboolean			upload_open;
	vkimage_t			**touched;		// images in TRANSFER_DST in the upload cb
	int					numtouched, maxtouched;
	VkFence				flushfence;
	VkCommandPool		oneshotpool;
	VkCommandBuffer		oneshotcb;		// allocated once, reset with the pool

	int					submit_count;	// submissions so far
	int					completed;		// submissions known to be finished
	garbage_t			*garbage;

	// frame
	qboolean			in_frame;
	qboolean			pass_active;
	uint32_t			imageindex;
	qboolean			have_image;

	// batching
	qboolean			pending;
	vkdrawstate_t		pstate;
	VkDescriptorSet		psets[2];
	VkBuffer			pvbuf, pibuf;
	int					pbasevertex, pfirstindex, pnumindexes;
	// what is bound in the draw command buffer
	VkPipeline			bound_pipe;
	VkBuffer			bound_vbuf, bound_ibuf;
	VkDescriptorSet		bound_sets[2];
	vkpush_t			bound_push;
	qboolean			bound_push_valid;
	VkViewport			bound_viewport;
	VkRect2D			bound_scissor;
	qboolean			bound_dyn_valid;
} vkstate_t;

static vkstate_t vk;

static void VK_Error( const char *what, VkResult r )
{
	ri.Sys_Error( ERR_FATAL, "Vulkan: %s failed (%d)", what, (int) r );
}

/*
==============================================================================

MEMORY AND BUFFERS

==============================================================================
*/

static uint32_t VK_MemoryType( uint32_t typebits, VkMemoryPropertyFlags want )
{
	uint32_t i;

	for ( i = 0; i < vk.memprops.memoryTypeCount; i++ )
		if ( ( typebits & ( 1u << i ) ) && ( vk.memprops.memoryTypes[i].propertyFlags & want ) == want )
			return i;
	return UINT32_MAX;
}

static VkDeviceMemory VK_Alloc( VkMemoryRequirements *req, VkMemoryPropertyFlags want )
{
	VkMemoryAllocateInfo	ai;
	VkDeviceMemory			mem;
	VkResult				r;

	memset( &ai, 0, sizeof( ai ) );
	ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	ai.allocationSize = req->size;
	ai.memoryTypeIndex = VK_MemoryType( req->memoryTypeBits, want );
	if ( ai.memoryTypeIndex == UINT32_MAX && ( want & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ) )
		ai.memoryTypeIndex = VK_MemoryType( req->memoryTypeBits, 0 );
	if ( ai.memoryTypeIndex == UINT32_MAX )
		ri.Sys_Error( ERR_FATAL, "Vulkan: no suitable memory type" );
	r = qvkAllocateMemory( vk.device, &ai, NULL, &mem );
	if ( r != VK_SUCCESS )
		VK_Error( "vkAllocateMemory", r );
	return mem;
}

static void VK_CreateBuffer( vkbuf_t *b, VkDeviceSize size, VkBufferUsageFlags usage )
{
	VkBufferCreateInfo		bi;
	VkMemoryRequirements	req;
	VkResult				r;

	memset( b, 0, sizeof( *b ) );
	memset( &bi, 0, sizeof( bi ) );
	bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bi.size = size;
	bi.usage = usage;
	bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	r = qvkCreateBuffer( vk.device, &bi, NULL, &b->buf );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateBuffer", r );
	qvkGetBufferMemoryRequirements( vk.device, b->buf, &req );
	b->mem = VK_Alloc( &req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT );
	qvkBindBufferMemory( vk.device, b->buf, b->mem, 0 );
	r = qvkMapMemory( vk.device, b->mem, 0, VK_WHOLE_SIZE, 0, ( void ** ) &b->map );
	if ( r != VK_SUCCESS )
		VK_Error( "vkMapMemory", r );
	b->size = size;
	b->used = 0;
}

static void VK_DestroyBuffer( vkbuf_t *b )
{
	if ( b->buf )
		qvkDestroyBuffer( vk.device, b->buf, NULL );
	if ( b->mem )
	{
		qvkUnmapMemory( vk.device, b->mem );
		qvkFreeMemory( vk.device, b->mem, NULL );
	}
	memset( b, 0, sizeof( *b ) );
}

static void VK_RingInit( vkring_t *ring, VkDeviceSize chunksize, VkBufferUsageFlags usage )
{
	memset( ring, 0, sizeof( *ring ) );
	ring->chunksize = chunksize;
	ring->usage = usage;
}

static void VK_RingReset( vkring_t *ring )
{
	int i;

	for ( i = 0; i < ring->num; i++ )
		ring->chunks[i].used = 0;
	ring->cur = 0;
}

static void VK_RingFree( vkring_t *ring )
{
	int i;

	for ( i = 0; i < ring->num; i++ )
		VK_DestroyBuffer( &ring->chunks[i] );
	ring->num = ring->cur = 0;
}

/*
** VK_RingAlloc
**
** size bytes from the ring, aligned.  Returns the chunk and the offset in
** it.  Chunks stay allocated and are reused once the frame comes round.
*/
static vkbuf_t *VK_RingAlloc( vkring_t *ring, VkDeviceSize size, VkDeviceSize align, VkDeviceSize *offset )
{
	vkbuf_t		*c;
	VkDeviceSize ofs;

	for ( ; ring->cur < ring->num; ring->cur++ )
	{
		c = &ring->chunks[ring->cur];
		ofs = ( ( c->used + align - 1 ) / align ) * align;
		if ( ofs + size <= c->size )
		{
			c->used = ofs + size;
			*offset = ofs;
			return c;
		}
	}
	if ( ring->num == MAX_CHUNKS )
		ri.Sys_Error( ERR_FATAL, "Vulkan: out of streaming buffer chunks" );
	c = &ring->chunks[ring->num++];
	VK_CreateBuffer( c, size > ring->chunksize ? size : ring->chunksize, ring->usage );
	ring->cur = ring->num - 1;
	c->used = size;
	*offset = 0;
	return c;
}

/*
==============================================================================

GARBAGE

Objects the GPU may still be using are destroyed once every submission
that could have used them has finished.

==============================================================================
*/

static void VK_DestroyImageNow( vkimage_t *img )
{
	vkdesc_t *d, *next;

	for ( d = img->descs; d; d = next )
	{
		next = d->next;
		qvkFreeDescriptorSets( vk.device, vk.descpool, 1, &d->set );
		free( d );
	}
	img->descs = NULL;
	if ( img->view )
		qvkDestroyImageView( vk.device, img->view, NULL );
	if ( img->image )
		qvkDestroyImage( vk.device, img->image, NULL );
	if ( img->memory )
		qvkFreeMemory( vk.device, img->memory, NULL );
	img->view = VK_NULL_HANDLE;
	img->image = VK_NULL_HANDLE;
	img->memory = VK_NULL_HANDLE;
}

static void VK_RetireImage( vkimage_t *img )
{
	garbage_t *g = calloc( 1, sizeof( *g ) );

	g->type = GB_IMAGE;
	g->img = img;
	// the frame being recorded (submit_count+1) may already use it
	g->safe_serial = vk.submit_count + 1;
	g->next = vk.garbage;
	vk.garbage = g;
}

static void VK_CollectGarbage( qboolean all )
{
	garbage_t **link, *g;

	link = &vk.garbage;
	while ( ( g = *link ) != NULL )
	{
		if ( all || g->safe_serial <= vk.completed )
		{
			*link = g->next;
			if ( g->type == GB_IMAGE )
			{
				VK_DestroyImageNow( g->img );
				free( g->img );
			}
			free( g );
		}
		else
			link = &g->next;
	}
}

/*
==============================================================================

ONE-SHOT COMMANDS (setup, screenshots)

==============================================================================
*/

static VkCommandBuffer VK_BeginOneShot( void )
{
	VkCommandBufferAllocateInfo	ai;
	VkCommandBufferBeginInfo	bi;
	VkCommandBuffer				cb;

	// one command buffer, reused: resetting the pool returns it to the
	// initial state but doesn't free it, so allocating one per call (every
	// frame during frame capture) grew without limit until a 32-bit build
	// ran out of address space after about 95,000 frames
	if ( !vk.oneshotcb )
	{
		memset( &ai, 0, sizeof( ai ) );
		ai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		ai.commandPool = vk.oneshotpool;
		ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		ai.commandBufferCount = 1;
		if ( qvkAllocateCommandBuffers( vk.device, &ai, &vk.oneshotcb ) != VK_SUCCESS )
			vk.oneshotcb = VK_NULL_HANDLE;
	}
	cb = vk.oneshotcb;

	memset( &bi, 0, sizeof( bi ) );
	bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	qvkBeginCommandBuffer( cb, &bi );
	return cb;
}

static void VK_EndOneShot( VkCommandBuffer cb )
{
	VkSubmitInfo si;

	qvkEndCommandBuffer( cb );
	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	si.commandBufferCount = 1;
	si.pCommandBuffers = &cb;
	qvkResetFences( vk.device, 1, &vk.flushfence );
	qvkQueueSubmit( vk.queue, 1, &si, vk.flushfence );
	qvkWaitForFences( vk.device, 1, &vk.flushfence, VK_TRUE, UINT64_MAX );
	qvkResetCommandPool( vk.device, vk.oneshotpool, 0 );
	// everything submitted before this has finished too
	vk.completed = vk.submit_count;
}

static void VK_ImageBarrier( VkCommandBuffer cb, VkImage image, VkImageAspectFlags aspect,
	VkImageLayout from, VkImageLayout to,
	VkPipelineStageFlags srcstage, VkAccessFlags srcaccess,
	VkPipelineStageFlags dststage, VkAccessFlags dstaccess )
{
	VkImageMemoryBarrier b;

	memset( &b, 0, sizeof( b ) );
	b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	b.srcAccessMask = srcaccess;
	b.dstAccessMask = dstaccess;
	b.oldLayout = from;
	b.newLayout = to;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.image = image;
	b.subresourceRange.aspectMask = aspect;
	b.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
	b.subresourceRange.layerCount = 1;
	qvkCmdPipelineBarrier( cb, srcstage, dststage, 0, 0, NULL, 0, NULL, 1, &b );
}

/*
==============================================================================

IMAGES

==============================================================================
*/

static void VK_CreateImage( vkimage_t *img, int width, int height, int levels, VkFormat format,
	VkImageUsageFlags usage, VkImageAspectFlags aspect )
{
	VkImageCreateInfo		ii;
	VkImageViewCreateInfo	vi;
	VkMemoryRequirements	req;
	VkResult				r;

	memset( img, 0, sizeof( *img ) );
	img->width = width;
	img->height = height;
	img->levels = levels;
	img->used_serial = -1;

	memset( &ii, 0, sizeof( ii ) );
	ii.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	ii.imageType = VK_IMAGE_TYPE_2D;
	ii.format = format;
	ii.extent.width = width;
	ii.extent.height = height;
	ii.extent.depth = 1;
	ii.mipLevels = levels;
	ii.arrayLayers = 1;
	ii.samples = VK_SAMPLE_COUNT_1_BIT;
	ii.tiling = VK_IMAGE_TILING_OPTIMAL;
	ii.usage = usage;
	ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	r = qvkCreateImage( vk.device, &ii, NULL, &img->image );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateImage", r );

	qvkGetImageMemoryRequirements( vk.device, img->image, &req );
	img->memory = VK_Alloc( &req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT );
	qvkBindImageMemory( vk.device, img->image, img->memory, 0 );

	memset( &vi, 0, sizeof( vi ) );
	vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
	vi.image = img->image;
	vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
	vi.format = format;
	vi.subresourceRange.aspectMask = aspect;
	vi.subresourceRange.levelCount = levels;
	vi.subresourceRange.layerCount = 1;
	r = qvkCreateImageView( vk.device, &vi, NULL, &img->view );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateImageView", r );
}

/*
==============================================================================

SAMPLERS AND DESCRIPTOR SETS

sampler key: bit 0 mag linear, bit 1 min linear, bits 2-3 mip mode
(0 none, 1 nearest, 2 linear), bit 4 clamp, bits 5-8 max lod

==============================================================================
*/

static VkSampler VK_Sampler( int key )
{
	VkSamplerCreateInfo	si;
	VkSampler			s;
	int					i, mip = ( key >> 2 ) & 3, maxlod = ( key >> 5 ) & 15;
	VkResult			r;

	for ( i = 0; i < vk.numsamplers; i++ )
		if ( vk.samplers[i].key == key )
			return vk.samplers[i].sampler;

	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	si.magFilter = ( key & 1 ) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	si.minFilter = ( key & 2 ) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	si.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	si.addressModeU = si.addressModeV = si.addressModeW =
		( key & 16 ) ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
	si.minLod = 0;
	// no mipmaps: 0.25 keeps the min/mag filter choice working, as the
	// Vulkan spec suggests for GL-style non-mipmapped filtering
	si.maxLod = ( mip == 0 || maxlod == 0 ) ? 0.25f : ( float ) maxlod;
	si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
	r = qvkCreateSampler( vk.device, &si, NULL, &s );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateSampler", r );
	if ( vk.numsamplers == MAX_SAMPLERS )
		ri.Sys_Error( ERR_FATAL, "Vulkan: too many samplers" );
	vk.samplers[vk.numsamplers].key = key;
	vk.samplers[vk.numsamplers].sampler = s;
	vk.numsamplers++;
	return s;
}

static VkDescriptorSet VK_DescriptorSet( vkimage_t *img, int samplerkey )
{
	vkdesc_t					*d;
	VkDescriptorSetAllocateInfo	ai;
	VkDescriptorImageInfo		ii;
	VkWriteDescriptorSet		w;
	VkResult					r;

	for ( d = img->descs; d; d = d->next )
		if ( d->samplerkey == samplerkey )
			return d->set;

	d = calloc( 1, sizeof( *d ) );
	d->samplerkey = samplerkey;

	memset( &ai, 0, sizeof( ai ) );
	ai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	ai.descriptorPool = vk.descpool;
	ai.descriptorSetCount = 1;
	ai.pSetLayouts = &vk.setlayout;
	r = qvkAllocateDescriptorSets( vk.device, &ai, &d->set );
	if ( r != VK_SUCCESS )
		VK_Error( "vkAllocateDescriptorSets", r );

	memset( &ii, 0, sizeof( ii ) );
	ii.sampler = VK_Sampler( samplerkey );
	ii.imageView = img->view;
	ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

	memset( &w, 0, sizeof( w ) );
	w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	w.dstSet = d->set;
	w.descriptorCount = 1;
	w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	w.pImageInfo = &ii;
	qvkUpdateDescriptorSets( vk.device, 1, &w, 0, NULL );

	d->next = img->descs;
	img->descs = d;
	return d->set;
}

/*
==============================================================================

FRAME SLOTS AND UPLOADS

==============================================================================
*/

static void VK_AcquireSlot( void )
{
	vkframe_t *f;

	if ( vk.slot_acquired )
		return;
	f = &vk.frames[vk.curframe];
	if ( f->submitted )
	{
		Uint64 t0 = SDL_GetPerformanceCounter();
		qvkWaitForFences( vk.device, 1, &f->fence, VK_TRUE, UINT64_MAX );
		spd_ms[SPD_FENCE] += SPD_Ms( t0, SDL_GetPerformanceCounter() );
		if ( f->serial > vk.completed )
			vk.completed = f->serial;
		f->submitted = false;
	}
	VK_CollectGarbage( false );
	qvkResetCommandPool( vk.device, f->pool, 0 );
	VK_RingReset( &f->staging );
	VK_RingReset( &f->vertices );
	VK_RingReset( &f->indexes );
	f->staged = 0;
	vk.upload_open = false;
	vk.numtouched = 0;
	vk.slot_acquired = true;
}

static VkCommandBuffer VK_UploadCB( void )
{
	vkframe_t *f;

	VK_AcquireSlot();
	f = &vk.frames[vk.curframe];
	if ( !vk.upload_open )
	{
		VkCommandBufferBeginInfo bi;

		memset( &bi, 0, sizeof( bi ) );
		bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
		qvkBeginCommandBuffer( f->upload_cb, &bi );
		vk.upload_open = true;
	}
	return f->upload_cb;
}

static void VK_Touch( vkimage_t *img )
{
	int i;

	for ( i = vk.numtouched - 1; i >= 0; i-- )
		if ( vk.touched[i] == img )
			return;
	if ( vk.numtouched == vk.maxtouched )
	{
		vk.maxtouched = vk.maxtouched ? vk.maxtouched * 2 : 256;
		vk.touched = realloc( vk.touched, vk.maxtouched * sizeof( *vk.touched ) );
	}
	vk.touched[vk.numtouched++] = img;
}

/*
** VK_CloseUploads
**
** Moves every image written in the upload command buffer back to the
** shader-read layout and ends the command buffer.
*/
static void VK_CloseUploads( void )
{
	vkframe_t	*f = &vk.frames[vk.curframe];
	int			i;

	if ( !vk.upload_open )
		return;
	for ( i = 0; i < vk.numtouched; i++ )
		VK_ImageBarrier( f->upload_cb, vk.touched[i]->image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT );
	vk.numtouched = 0;
	qvkEndCommandBuffer( f->upload_cb );
	vk.upload_open = false;
}

/*
** VK_FlushUploads
**
** Submits the uploads recorded so far and waits for them, to bound the
** staging memory a big level load needs.  Safe in the middle of a frame:
** uploads run before the frame's draws anyway.
*/
static void VK_FlushUploads( void )
{
	vkframe_t		*f = &vk.frames[vk.curframe];
	VkSubmitInfo	si;

	if ( !vk.upload_open )
		return;
	VK_CloseUploads();
	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	si.commandBufferCount = 1;
	si.pCommandBuffers = &f->upload_cb;
	qvkResetFences( vk.device, 1, &vk.flushfence );
	qvkQueueSubmit( vk.queue, 1, &si, vk.flushfence );
	qvkWaitForFences( vk.device, 1, &vk.flushfence, VK_TRUE, UINT64_MAX );
	qvkResetCommandBuffer( f->upload_cb, 0 );
	VK_RingReset( &f->staging );
	f->staged = 0;
	vk.completed = vk.submit_count;
}

static void VK_UploadRegion( vkimage_t *img, int level, int x, int y, int w, int h, const byte *rgba )
{
	vkframe_t			*f;
	VkCommandBuffer		cb;
	vkbuf_t				*chunk;
	VkDeviceSize		ofs, size = ( VkDeviceSize ) w * h * 4;
	VkBufferImageCopy	region;
	int					i;
	qboolean			touched = false;

	VK_AcquireSlot();
	f = &vk.frames[vk.curframe];
	if ( f->staged + size > STAGING_FLUSH && f->staged > 0 )
		VK_FlushUploads();

	cb = VK_UploadCB();
	chunk = VK_RingAlloc( &f->staging, size, 16, &ofs );
	memcpy( chunk->map + ofs, rgba, size );
	f->staged += size;
	spd_upload_kb += size / 1024.0;

	for ( i = 0; i < vk.numtouched; i++ )
		if ( vk.touched[i] == img )
			touched = true;
	if ( !touched )
	{
		// wait for earlier frames' reads, then make it writable
		VK_ImageBarrier( cb, img->image, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
		VK_Touch( img );
	}

	memset( &region, 0, sizeof( region ) );
	region.bufferOffset = ofs;
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.mipLevel = level;
	region.imageSubresource.layerCount = 1;
	region.imageOffset.x = x;
	region.imageOffset.y = y;
	region.imageExtent.width = w;
	region.imageExtent.height = h;
	region.imageExtent.depth = 1;
	qvkCmdCopyBufferToImage( cb, chunk->buf, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region );
}

static int VK_MipCount( int w, int h )
{
	int n = 1;

	while ( w > 1 || h > 1 )
	{
		w >>= 1;
		h >>= 1;
		n++;
	}
	return n;
}

static vkimage_t *VK_NewTextureImage( int width, int height )
{
	vkimage_t		*img = calloc( 1, sizeof( *img ) );
	VkCommandBuffer	cb;

	spd_newimages++;
	VK_CreateImage( img, width, height, VK_MipCount( width, height ), VK_FORMAT_R8G8B8A8_UNORM,
		VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
		VK_IMAGE_ASPECT_COLOR_BIT );
	cb = VK_UploadCB();
	VK_ImageBarrier( cb, img->image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
	VK_Touch( img );
	return img;
}

void VKB_TexImage( int name, int level, int width, int height, const byte *rgba )
{
	vktex_t *t;

	if ( name < 0 || name >= VK_MAX_TEXTURES || width <= 0 || height <= 0 || !vk.device )
		return;
	t = &vk_textures[name];

	if ( level == 0 )
	{
		// same size and not drawn with in this frame: write in place;
		// otherwise a new image, so earlier draws keep the old one
		if ( !t->img || t->img->width != width || t->img->height != height
			|| t->img->used_serial == vk.submit_count + 1 )
		{
			if ( t->img )
				VK_RetireImage( t->img );
			t->img = VK_NewTextureImage( width, height );
		}
		t->defined_levels = 1;
	}
	else
	{
		if ( !t->img || level >= t->img->levels )
			return;
		if ( level + 1 > t->defined_levels )
			t->defined_levels = level + 1;
	}
	if ( rgba )
		VK_UploadRegion( t->img, level, 0, 0, width, height, rgba );
}

void VKB_TexSubImage( int name, int level, int x, int y, int width, int height, const byte *rgba )
{
	vktex_t *t;

	if ( name < 0 || name >= VK_MAX_TEXTURES || !rgba || width <= 0 || height <= 0 )
		return;
	t = &vk_textures[name];
	if ( !t->img || level >= t->img->levels )
		return;
	if ( x < 0 || y < 0 || x + width > ( t->img->width >> level ) || y + height > ( t->img->height >> level ) )
	{
		// clip like GL would refuse it
		if ( x + width > ( t->img->width >> level ) )
			width = ( t->img->width >> level ) - x;
		if ( y + height > ( t->img->height >> level ) )
			height = ( t->img->height >> level ) - y;
		if ( x < 0 || y < 0 || width <= 0 || height <= 0 )
			return;
	}
	VK_UploadRegion( t->img, level, x, y, width, height, rgba );
}

void VKB_DeleteTexture( int name )
{
	vktex_t *t;

	if ( name < 0 || name >= VK_MAX_TEXTURES )
		return;
	t = &vk_textures[name];
	if ( t->img )
		VK_RetireImage( t->img );
	t->img = NULL;
	t->defined_levels = 0;
}

int VKB_MaxTextureSize( void )
{
	int m = vk.props.limits.maxImageDimension2D;

	return m > 0 ? m : 4096;
}

/*
==============================================================================

PIPELINES

==============================================================================
*/

static const VkBlendFactor vk_blendfactors[16] =
{
	VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE,
	VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
	VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
	VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
	VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
	VK_BLEND_FACTOR_SRC_ALPHA_SATURATE,
	VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE
};

static VkPipeline VK_Pipeline( unsigned key )
{
	VkGraphicsPipelineCreateInfo			pi;
	VkPipelineShaderStageCreateInfo			stages[2];
	VkVertexInputBindingDescription			binding;
	VkVertexInputAttributeDescription		attrs[4];
	VkPipelineVertexInputStateCreateInfo	vin;
	VkPipelineInputAssemblyStateCreateInfo	ia;
	VkPipelineViewportStateCreateInfo		vp;
	VkPipelineRasterizationStateCreateInfo	rs;
	VkPipelineMultisampleStateCreateInfo	ms;
	VkPipelineDepthStencilStateCreateInfo	ds;
	VkPipelineColorBlendAttachmentState		cba;
	VkPipelineColorBlendStateCreateInfo		cb;
	VkPipelineDynamicStateCreateInfo		dyn;
	VkDynamicState							dynstates[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipeline								pipe;
	VkResult								r;
	int										i, cull, topo;

	for ( i = 0; i < vk.numpipelines; i++ )
		if ( vk.pipelines[i].key == key )
			return vk.pipelines[i].pipe;

	memset( stages, 0, sizeof( stages ) );
	stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
	stages[0].module = vk.vs;
	stages[0].pName = "main";
	stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
	stages[1].module = vk.fs;
	stages[1].pName = "main";

	binding.binding = 0;
	binding.stride = sizeof( vkvert_t );
	binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
	attrs[0].location = 0; attrs[0].binding = 0; attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;    attrs[0].offset = offsetof( vkvert_t, xyz );
	attrs[1].location = 1; attrs[1].binding = 0; attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT;    attrs[1].offset = offsetof( vkvert_t, st0 );
	attrs[2].location = 2; attrs[2].binding = 0; attrs[2].format = VK_FORMAT_R32G32_SFLOAT;       attrs[2].offset = offsetof( vkvert_t, st1 );
	attrs[3].location = 3; attrs[3].binding = 0; attrs[3].format = VK_FORMAT_R32G32B32A32_SFLOAT; attrs[3].offset = offsetof( vkvert_t, rgba );

	memset( &vin, 0, sizeof( vin ) );
	vin.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vin.vertexBindingDescriptionCount = 1;
	vin.pVertexBindingDescriptions = &binding;
	vin.vertexAttributeDescriptionCount = 4;
	vin.pVertexAttributeDescriptions = attrs;

	topo = ( key >> PK_TOPO_SHIFT ) & 3;
	memset( &ia, 0, sizeof( ia ) );
	ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
	ia.topology = topo == 1 ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST :
				  topo == 2 ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	memset( &vp, 0, sizeof( vp ) );
	vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	vp.viewportCount = 1;
	vp.scissorCount = 1;

	cull = ( key >> PK_CULL_SHIFT ) & 3;
	memset( &rs, 0, sizeof( rs ) );
	rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rs.polygonMode = ( ( key & PK_LINEMODE ) && vk.fillmodenonsolid ) ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
	rs.cullMode = cull == 1 ? VK_CULL_MODE_FRONT_BIT : cull == 2 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
	// the viewport is flipped (negative height) so GL's winding holds
	rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rs.lineWidth = 1.0f;

	memset( &ms, 0, sizeof( ms ) );
	ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

	memset( &ds, 0, sizeof( ds ) );
	ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	ds.depthTestEnable = ( key & PK_DEPTHTEST ) ? VK_TRUE : VK_FALSE;
	ds.depthWriteEnable = ( key & PK_DEPTHWRITE ) ? VK_TRUE : VK_FALSE;
	ds.depthCompareOp = ( VkCompareOp ) ( ( key >> PK_DEPTHFUNC_SHIFT ) & 7 );
	ds.maxDepthBounds = 1.0f;

	memset( &cba, 0, sizeof( cba ) );
	cba.blendEnable = ( key & PK_BLEND ) ? VK_TRUE : VK_FALSE;
	cba.srcColorBlendFactor = cba.srcAlphaBlendFactor = vk_blendfactors[( key >> PK_SRC_SHIFT ) & 15];
	cba.dstColorBlendFactor = cba.dstAlphaBlendFactor = vk_blendfactors[( key >> PK_DST_SHIFT ) & 15];
	cba.colorBlendOp = cba.alphaBlendOp = VK_BLEND_OP_ADD;
	cba.colorWriteMask = ( key & PK_COLORMASK_OFF ) ? 0 :
		VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

	memset( &cb, 0, sizeof( cb ) );
	cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	cb.attachmentCount = 1;
	cb.pAttachments = &cba;

	memset( &dyn, 0, sizeof( dyn ) );
	dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
	dyn.dynamicStateCount = 2;
	dyn.pDynamicStates = dynstates;

	memset( &pi, 0, sizeof( pi ) );
	pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	pi.stageCount = 2;
	pi.pStages = stages;
	pi.pVertexInputState = &vin;
	pi.pInputAssemblyState = &ia;
	pi.pViewportState = &vp;
	pi.pRasterizationState = &rs;
	pi.pMultisampleState = &ms;
	pi.pDepthStencilState = &ds;
	pi.pColorBlendState = &cb;
	pi.pDynamicState = &dyn;
	pi.layout = vk.pipelayout;
	pi.renderPass = vk.rp_load;		// compatible with rp_clear
	pi.subpass = 0;

	r = qvkCreateGraphicsPipelines( vk.device, VK_NULL_HANDLE, 1, &pi, NULL, &pipe );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateGraphicsPipelines", r );
	if ( vk.numpipelines == MAX_PIPELINES )
		ri.Sys_Error( ERR_FATAL, "Vulkan: too many pipelines" );
	vk.pipelines[vk.numpipelines].key = key;
	vk.pipelines[vk.numpipelines].pipe = pipe;
	vk.numpipelines++;
	return pipe;
}

/*
==============================================================================

BATCHED DRAWING

==============================================================================
*/

static void VK_FlushBatch( void )
{
	VkCommandBuffer	cb;
	VkPipeline		pipe;
	VkDeviceSize	zero = 0;

	if ( !vk.pending )
		return;
	vk.pending = false;
	if ( !vk.pnumindexes )
		return;
	cb = vk.frames[vk.curframe].draw_cb;

	pipe = VK_Pipeline( vk.pstate.pipekey );
	if ( pipe != vk.bound_pipe )
	{
		qvkCmdBindPipeline( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe );
		vk.bound_pipe = pipe;
	}
	if ( vk.pvbuf != vk.bound_vbuf )
	{
		qvkCmdBindVertexBuffers( cb, 0, 1, &vk.pvbuf, &zero );
		vk.bound_vbuf = vk.pvbuf;
	}
	if ( vk.pibuf != vk.bound_ibuf )
	{
		qvkCmdBindIndexBuffer( cb, vk.pibuf, 0, VK_INDEX_TYPE_UINT32 );
		vk.bound_ibuf = vk.pibuf;
	}
	if ( vk.psets[0] != vk.bound_sets[0] || vk.psets[1] != vk.bound_sets[1] )
	{
		qvkCmdBindDescriptorSets( cb, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipelayout, 0, 2, vk.psets, 0, NULL );
		vk.bound_sets[0] = vk.psets[0];
		vk.bound_sets[1] = vk.psets[1];
	}
	if ( !vk.bound_push_valid || memcmp( &vk.bound_push, &vk.pstate.push, sizeof( vkpush_t ) ) )
	{
		qvkCmdPushConstants( cb, vk.pipelayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			0, sizeof( vkpush_t ), &vk.pstate.push );
		vk.bound_push = vk.pstate.push;
		vk.bound_push_valid = true;
	}
	if ( !vk.bound_dyn_valid || memcmp( &vk.bound_viewport, &vk.pstate.viewport, sizeof( VkViewport ) ) )
		qvkCmdSetViewport( cb, 0, 1, &vk.pstate.viewport );
	if ( !vk.bound_dyn_valid || memcmp( &vk.bound_scissor, &vk.pstate.scissor, sizeof( VkRect2D ) ) )
		qvkCmdSetScissor( cb, 0, 1, &vk.pstate.scissor );
	vk.bound_viewport = vk.pstate.viewport;
	vk.bound_scissor = vk.pstate.scissor;
	vk.bound_dyn_valid = true;

	qvkCmdDrawIndexed( cb, vk.pnumindexes, 1, vk.pfirstindex, vk.pbasevertex, 0 );
	spd_batches++;
}

static void VK_ResetBound( void )
{
	vk.bound_pipe = VK_NULL_HANDLE;
	vk.bound_vbuf = vk.bound_ibuf = VK_NULL_HANDLE;
	vk.bound_sets[0] = vk.bound_sets[1] = VK_NULL_HANDLE;
	vk.bound_push_valid = false;
	vk.bound_dyn_valid = false;
}

static VkDescriptorSet VK_TextureSet( int name, int samplerkey )
{
	vktex_t		*t;
	vkimage_t	*img;
	int			maxlod;

	if ( name < 0 || name >= VK_MAX_TEXTURES || !vk_textures[name].img )
		img = &vk.white;
	else
	{
		t = &vk_textures[name];
		img = t->img;
		maxlod = t->defined_levels - 1;
		if ( maxlod > 15 )
			maxlod = 15;
		if ( maxlod < 0 )
			maxlod = 0;
		samplerkey = ( samplerkey & 31 ) | ( maxlod << 5 );
	}
	img->used_serial = vk.submit_count + 1;
	return VK_DescriptorSet( img, samplerkey );
}

void VKB_Draw( const vkdrawstate_t *st, const vkvert_t *verts, int numverts,
			   const unsigned *indexes, int numindexes )
{
	vkframe_t		*f;
	VkDescriptorSet	sets[2];
	vkbuf_t			*vchunk, *ichunk;
	VkDeviceSize	vofs, iofs;
	int				i, base;
	unsigned		*dst;

	if ( !vk.pass_active || numverts <= 0 || numindexes <= 0 )
		return;
	f = &vk.frames[vk.curframe];

	spd_draws++;
	sets[0] = VK_TextureSet( st->tex[0], st->samplerkey[0] );
	sets[1] = VK_TextureSet( st->tex[1], st->samplerkey[1] );

	// room in the current chunks?  (a new chunk means a new batch)
	vchunk = VK_RingAlloc( &f->vertices, numverts * sizeof( vkvert_t ), sizeof( vkvert_t ), &vofs );
	ichunk = VK_RingAlloc( &f->indexes, numindexes * sizeof( unsigned ), sizeof( unsigned ), &iofs );
	memcpy( vchunk->map + vofs, verts, numverts * sizeof( vkvert_t ) );

	if ( vk.pending && vk.pvbuf == vchunk->buf && vk.pibuf == ichunk->buf
		&& vk.psets[0] == sets[0] && vk.psets[1] == sets[1]
		&& ( int ) ( iofs / sizeof( unsigned ) ) == vk.pfirstindex + vk.pnumindexes
		&& !memcmp( &vk.pstate, st, sizeof( *st ) ) )
	{
		base = ( int ) ( vofs / sizeof( vkvert_t ) ) - vk.pbasevertex;
	}
	else
	{
		VK_FlushBatch();
		vk.pending = true;
		vk.pstate = *st;
		vk.psets[0] = sets[0];
		vk.psets[1] = sets[1];
		vk.pvbuf = vchunk->buf;
		vk.pibuf = ichunk->buf;
		vk.pbasevertex = ( int ) ( vofs / sizeof( vkvert_t ) );
		vk.pfirstindex = ( int ) ( iofs / sizeof( unsigned ) );
		vk.pnumindexes = 0;
		base = 0;
	}

	dst = ( unsigned * ) ( ichunk->map + iofs );
	for ( i = 0; i < numindexes; i++ )
		dst[i] = indexes[i] + base;
	vk.pnumindexes += numindexes;
}

void VKB_Clear( const VkRect2D *rect, qboolean color, const float rgba[4],
				qboolean depth, float depthvalue, qboolean stencil, int stencilvalue )
{
	VkClearAttachment	att[2];
	VkClearRect			cr;
	int					n = 0;

	if ( !vk.pass_active )
		return;
	VK_FlushBatch();

	memset( att, 0, sizeof( att ) );
	if ( color )
	{
		att[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		att[n].colorAttachment = 0;
		memcpy( att[n].clearValue.color.float32, rgba, sizeof( float ) * 4 );
		n++;
	}
	if ( depth || stencil )
	{
		att[n].aspectMask = ( depth ? VK_IMAGE_ASPECT_DEPTH_BIT : 0 ) | ( stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0 );
		att[n].clearValue.depthStencil.depth = depthvalue;
		att[n].clearValue.depthStencil.stencil = stencilvalue;
		n++;
	}
	if ( !n )
		return;

	cr.rect = *rect;
	if ( cr.rect.offset.x < 0 ) { cr.rect.extent.width += cr.rect.offset.x; cr.rect.offset.x = 0; }
	if ( cr.rect.offset.y < 0 ) { cr.rect.extent.height += cr.rect.offset.y; cr.rect.offset.y = 0; }
	if ( ( int ) ( cr.rect.offset.x + cr.rect.extent.width ) > vk.width )
		cr.rect.extent.width = vk.width - cr.rect.offset.x;
	if ( ( int ) ( cr.rect.offset.y + cr.rect.extent.height ) > vk.height )
		cr.rect.extent.height = vk.height - cr.rect.offset.y;
	if ( ( int ) cr.rect.extent.width <= 0 || ( int ) cr.rect.extent.height <= 0 )
		return;
	cr.baseArrayLayer = 0;
	cr.layerCount = 1;
	qvkCmdClearAttachments( vk.frames[vk.curframe].draw_cb, n, att, 1, &cr );
}

/*
==============================================================================

RENDER PASSES AND THE SCENE TARGET

==============================================================================
*/

static VkRenderPass VK_CreateRenderPass( qboolean cleardepth )
{
	VkAttachmentDescription	att[2];
	VkAttachmentReference	cref, dref;
	VkSubpassDescription	sub;
	VkSubpassDependency		dep[2];
	VkRenderPassCreateInfo	rp;
	VkRenderPass			pass;
	VkResult				r;

	memset( att, 0, sizeof( att ) );
	att[0].format = VK_FORMAT_R8G8B8A8_UNORM;
	att[0].samples = VK_SAMPLE_COUNT_1_BIT;
	att[0].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;		// keeps the last frame, like GL
	att[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	att[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
	att[0].initialLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	att[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

	att[1].format = vk.depthformat;
	att[1].samples = VK_SAMPLE_COUNT_1_BIT;
	att[1].loadOp = cleardepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
	att[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[1].stencilLoadOp = att[1].loadOp;
	att[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
	att[1].initialLayout = cleardepth ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	att[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	cref.attachment = 0;
	cref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	dref.attachment = 1;
	dref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

	memset( &sub, 0, sizeof( sub ) );
	sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
	sub.colorAttachmentCount = 1;
	sub.pColorAttachments = &cref;
	sub.pDepthStencilAttachment = &dref;

	memset( dep, 0, sizeof( dep ) );
	dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
	dep[0].dstSubpass = 0;
	dep[0].srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
		| VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT
		| VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
	dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT
		| VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
	dep[1].srcSubpass = 0;
	dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
	dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
	dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
	dep[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
	dep[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT;

	memset( &rp, 0, sizeof( rp ) );
	rp.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
	rp.attachmentCount = 2;
	rp.pAttachments = att;
	rp.subpassCount = 1;
	rp.pSubpasses = &sub;
	rp.dependencyCount = 2;
	rp.pDependencies = dep;
	r = qvkCreateRenderPass( vk.device, &rp, NULL, &pass );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateRenderPass", r );
	return pass;
}

static void VK_CreateSceneTarget( int width, int height )
{
	VkFramebufferCreateInfo	fi;
	VkImageView				views[2];
	VkCommandBuffer			cb;
	VkClearColorValue		black;
	VkImageSubresourceRange	range;
	VkResult				r;

	vk.width = width;
	vk.height = height;

	VK_CreateImage( &vk.color, width, height, 1, VK_FORMAT_R8G8B8A8_UNORM,
		VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
		VK_IMAGE_ASPECT_COLOR_BIT );
	VK_CreateImage( &vk.depth, width, height, 1, vk.depthformat,
		VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
		VK_IMAGE_ASPECT_DEPTH_BIT );

	views[0] = vk.color.view;
	views[1] = vk.depth.view;
	memset( &fi, 0, sizeof( fi ) );
	fi.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
	fi.renderPass = vk.rp_clear;
	fi.attachmentCount = 2;
	fi.pAttachments = views;
	fi.width = width;
	fi.height = height;
	fi.layers = 1;
	r = qvkCreateFramebuffer( vk.device, &fi, NULL, &vk.framebuffer );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateFramebuffer", r );

	// start black, in the layout every frame ends in
	cb = VK_BeginOneShot();
	VK_ImageBarrier( cb, vk.color.image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
	memset( &black, 0, sizeof( black ) );
	black.float32[3] = 1.0f;
	memset( &range, 0, sizeof( range ) );
	range.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	range.levelCount = 1;
	range.layerCount = 1;
	qvkCmdClearColorImage( cb, vk.color.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range );
	VK_ImageBarrier( cb, vk.color.image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT );
	VK_EndOneShot( cb );
}

static void VK_DestroySceneTarget( void )
{
	if ( vk.framebuffer )
		qvkDestroyFramebuffer( vk.device, vk.framebuffer, NULL );
	vk.framebuffer = VK_NULL_HANDLE;
	VK_DestroyImageNow( &vk.color );
	VK_DestroyImageNow( &vk.depth );
}

/*
==============================================================================

SWAPCHAIN

==============================================================================
*/

static void VK_DestroySwapchain( void )
{
	uint32_t i;

	for ( i = 0; i < VK_MAX_SWAPCHAIN_IMAGES; i++ )
	{
		if ( vk.present_sem[i] )
			qvkDestroySemaphore( vk.device, vk.present_sem[i], NULL );
		vk.present_sem[i] = VK_NULL_HANDLE;
	}
	if ( vk.swapchain )
		qvkDestroySwapchainKHR( vk.device, vk.swapchain, NULL );
	vk.swapchain = VK_NULL_HANDLE;
	vk.numswapimages = 0;
}

static qboolean VK_CreateSwapchain( void )
{
	VkSurfaceCapabilitiesKHR	caps;
	VkSurfaceFormatKHR			formats[64];
	VkPresentModeKHR			modes[16];
	uint32_t					nformats = 64, nmodes = 16, i, count;
	VkSwapchainCreateInfoKHR	si;
	VkSemaphoreCreateInfo		semi;
	VkSwapchainKHR				old = vk.swapchain;
	VkPresentModeKHR			mode = VK_PRESENT_MODE_FIFO_KHR;
	VkResult					r;
	int							pw, ph;

	qvkGetPhysicalDeviceSurfaceCapabilitiesKHR( vk.phys, vk.surface, &caps );
	qvkGetPhysicalDeviceSurfaceFormatsKHR( vk.phys, vk.surface, &nformats, formats );
	qvkGetPhysicalDeviceSurfacePresentModesKHR( vk.phys, vk.surface, &nmodes, modes );

	if ( caps.currentExtent.width != 0xFFFFFFFF )
		vk.swapextent = caps.currentExtent;
	else
	{
		SDL_GetWindowSizeInPixels( vk.window, &pw, &ph );
		vk.swapextent.width = pw;
		vk.swapextent.height = ph;
	}
	if ( vk.swapextent.width == 0 || vk.swapextent.height == 0 )
		return false;	// minimized

	// plain UNORM like the GL framebuffer: no sRGB conversion on the way out
	vk.swapformat = formats[0].format;
	if ( nformats == 1 && formats[0].format == VK_FORMAT_UNDEFINED )
		vk.swapformat = VK_FORMAT_B8G8R8A8_UNORM;
	for ( i = 0; i < nformats; i++ )
	{
		if ( ( formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM )
			&& formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR )
		{
			vk.swapformat = formats[i].format;
			break;
		}
	}

	// gl_swapinterval 0 means uncapped, like OpenGL without vsync: prefer
	// IMMEDIATE.  MAILBOX is the fallback; NVIDIA's Windows driver releases
	// a replaced mailbox image only at the next vblank, which capped the
	// frame rate at twice the refresh rate.
	// vid_vsync 2 is adaptive vsync: FIFO_RELAXED tears only a late frame
	if ( vk.swapinterval == 2 )
	{
		for ( i = 0; i < nmodes; i++ )
			if ( modes[i] == VK_PRESENT_MODE_FIFO_RELAXED_KHR )
				mode = modes[i];
	}
	else if ( vk.swapinterval == 0 )
	{
		for ( i = 0; i < nmodes; i++ )
			if ( modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR )
				mode = modes[i];
		if ( mode == VK_PRESENT_MODE_FIFO_KHR )
			for ( i = 0; i < nmodes; i++ )
				if ( modes[i] == VK_PRESENT_MODE_MAILBOX_KHR )
					mode = modes[i];
	}

	if ( !( caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT ) )
		ri.Sys_Error( ERR_FATAL, "Vulkan: the swapchain can't be a copy destination" );

	count = caps.minImageCount + 1;
	if ( mode == VK_PRESENT_MODE_MAILBOX_KHR && count < 4 )
		count = 4;	// a spare image so a frame never waits for the replaced one
	if ( caps.maxImageCount && count > caps.maxImageCount )
		count = caps.maxImageCount;
	if ( count > VK_MAX_SWAPCHAIN_IMAGES )
		count = VK_MAX_SWAPCHAIN_IMAGES;

	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	si.surface = vk.surface;
	si.minImageCount = count;
	si.imageFormat = vk.swapformat;
	si.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
	si.imageExtent = vk.swapextent;
	si.imageArrayLayers = 1;
	si.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	si.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	si.preTransform = ( caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR )
		? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
	si.compositeAlpha = ( caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR )
		? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
	si.presentMode = mode;
	si.clipped = VK_TRUE;
	si.oldSwapchain = old;

	r = qvkCreateSwapchainKHR( vk.device, &si, NULL, &vk.swapchain );
	if ( old )
	{
		uint32_t j;

		for ( j = 0; j < VK_MAX_SWAPCHAIN_IMAGES; j++ )
		{
			if ( vk.present_sem[j] )
				qvkDestroySemaphore( vk.device, vk.present_sem[j], NULL );
			vk.present_sem[j] = VK_NULL_HANDLE;
		}
		qvkDestroySwapchainKHR( vk.device, old, NULL );
	}
	if ( r != VK_SUCCESS )
	{
		vk.swapchain = VK_NULL_HANDLE;
		ri.Con_Printf( PRINT_ALL, "Vulkan: vkCreateSwapchainKHR failed (%d)\n", ( int ) r );
		return false;
	}

	vk.numswapimages = VK_MAX_SWAPCHAIN_IMAGES;
	qvkGetSwapchainImagesKHR( vk.device, vk.swapchain, &vk.numswapimages, vk.swapimages );

	memset( &semi, 0, sizeof( semi ) );
	semi.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
	for ( i = 0; i < vk.numswapimages; i++ )
		qvkCreateSemaphore( vk.device, &semi, NULL, &vk.present_sem[i] );

	ri.Con_Printf( PRINT_ALL, "...swapchain %ux%u, %u images, %s\n", vk.swapextent.width, vk.swapextent.height,
		vk.numswapimages, mode == VK_PRESENT_MODE_FIFO_KHR ? "vsync" :
		mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR ? "adaptive vsync" :
		mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox" : "immediate" );
	vk.recreate_swapchain = false;
	return true;
}

static qboolean VK_RecreateSwapchain( void )
{
	qvkDeviceWaitIdle( vk.device );
	vk.completed = vk.submit_count;
	return VK_CreateSwapchain();
}

void VKB_SetSwapInterval( int interval )
{
	if ( interval < 0 )
		interval = 0;
	if ( interval == vk.swapinterval )
		return;
	vk.swapinterval = interval;
	vk.recreate_swapchain = true;
}

/*
==============================================================================

INSTANCE AND DEVICE

==============================================================================
*/

static VkDebugUtilsMessengerEXT	vk_messenger;
static int						vk_validation_errors;

static VKAPI_ATTR VkBool32 VKAPI_CALL VK_DebugCallback( VkDebugUtilsMessageSeverityFlagBitsEXT severity,
	VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT *data, void *user )
{
	if ( severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT )
		vk_validation_errors++;
	ri.Con_Printf( PRINT_ALL, "Vulkan validation: %s\n", data->pMessage );
	return VK_FALSE;
}

static void *VK_InstanceProc( const char *name )
{
	return ( void * ) qvkGetInstanceProcAddr( vk.instance, name );
}

qboolean VKB_Init( void )
{
	VkApplicationInfo		app;
	VkInstanceCreateInfo	ci;
	const char * const		*sdlexts;
	Uint32					nsdlexts = 0;
	const char				*exts[16];
	uint32_t				nexts;
	VkResult				r;

	memset( &vk, 0, sizeof( vk ) );
	memset( vk_textures, 0, sizeof( vk_textures ) );
	vk.swapinterval = 1;

	if ( !SDL_Vulkan_LoadLibrary( NULL ) )
	{
		ri.Con_Printf( PRINT_ALL, "...no Vulkan driver: %s\n", SDL_GetError() );
		return false;
	}
	qvkGetInstanceProcAddr = ( PFN_vkGetInstanceProcAddr ) SDL_Vulkan_GetVkGetInstanceProcAddr();
	if ( !qvkGetInstanceProcAddr )
	{
		SDL_Vulkan_UnloadLibrary();
		return false;
	}

#define VKF(name) q##name = ( PFN_##name ) VK_InstanceProc( #name );
	VK_GLOBAL_FUNCS
#undef VKF
	if ( !qvkCreateInstance )
	{
		SDL_Vulkan_UnloadLibrary();
		return false;
	}

	sdlexts = SDL_Vulkan_GetInstanceExtensions( &nsdlexts );
	if ( !sdlexts )
	{
		ri.Con_Printf( PRINT_ALL, "...SDL_Vulkan_GetInstanceExtensions failed: %s\n", SDL_GetError() );
		SDL_Vulkan_UnloadLibrary();
		return false;
	}
	if ( nsdlexts > 14 )
		nsdlexts = 14;
	memcpy( exts, sdlexts, nsdlexts * sizeof( *exts ) );
	nexts = nsdlexts;

	memset( &app, 0, sizeof( app ) );
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.pApplicationName = "Quake 2";
	app.applicationVersion = 1;
	app.pEngineName = "Quake 2";
	app.engineVersion = 1;
	app.apiVersion = VK_API_VERSION_1_1;

	memset( &ci, 0, sizeof( ci ) );
	ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	ci.pApplicationInfo = &app;
	ci.enabledExtensionCount = nexts;
	ci.ppEnabledExtensionNames = exts;

	// vk_validation 1 turns on the Khronos validation layer (needs the SDK)
	{
		cvar_t		*validation = ri.Cvar_Get( "vk_validation", "0", 0 );
		const char	*layer = "VK_LAYER_KHRONOS_validation";

		if ( validation->value )
		{
			ci.enabledLayerCount = 1;
			ci.ppEnabledLayerNames = &layer;
			exts[nexts++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
			ci.enabledExtensionCount = nexts;
		}
		r = qvkCreateInstance( &ci, NULL, &vk.instance );
		if ( r == VK_ERROR_LAYER_NOT_PRESENT || r == VK_ERROR_EXTENSION_NOT_PRESENT )
		{
			ri.Con_Printf( PRINT_ALL, "...validation layer not installed\n" );
			ci.enabledLayerCount = 0;
			ci.enabledExtensionCount = nsdlexts;
			r = qvkCreateInstance( &ci, NULL, &vk.instance );
		}
		else if ( r == VK_SUCCESS && validation->value )
		{
			PFN_vkCreateDebugUtilsMessengerEXT create =
				( PFN_vkCreateDebugUtilsMessengerEXT ) qvkGetInstanceProcAddr( vk.instance, "vkCreateDebugUtilsMessengerEXT" );
			VkDebugUtilsMessengerCreateInfoEXT mi;

			memset( &mi, 0, sizeof( mi ) );
			mi.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
			mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
			mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
			mi.pfnUserCallback = VK_DebugCallback;
			if ( create && create( vk.instance, &mi, NULL, &vk_messenger ) == VK_SUCCESS )
				ri.Con_Printf( PRINT_ALL, "...Vulkan validation on\n" );
		}
	}
	if ( r != VK_SUCCESS )
	{
		ri.Con_Printf( PRINT_ALL, "...vkCreateInstance failed (%d)\n", ( int ) r );
		SDL_Vulkan_UnloadLibrary();
		return false;
	}

#define VKF(name) q##name = ( PFN_##name ) VK_InstanceProc( #name );
	VK_INSTANCE_FUNCS
#undef VKF
	return true;
}

static qboolean VK_HasDeviceExtension( VkPhysicalDevice phys, const char *name )
{
	VkExtensionProperties	*exts;
	uint32_t				n = 0, i;
	qboolean				found = false;

	qvkEnumerateDeviceExtensionProperties( phys, NULL, &n, NULL );
	exts = calloc( n ? n : 1, sizeof( *exts ) );
	qvkEnumerateDeviceExtensionProperties( phys, NULL, &n, exts );
	for ( i = 0; i < n; i++ )
		if ( !strcmp( exts[i].extensionName, name ) )
			found = true;
	free( exts );
	return found;
}

static qboolean VK_PickDevice( void )
{
	VkPhysicalDevice			devs[16];
	uint32_t					ndevs = 16, i, q, nq;
	VkQueueFamilyProperties		qprops[32];
	cvar_t						*vk_device = ri.Cvar_Get( "vk_device", "-1", CVAR_ARCHIVE );
	int							best = -1, bestscore = -1, bestq = 0, score;
	VkPhysicalDeviceProperties	p;

	if ( qvkEnumeratePhysicalDevices( vk.instance, &ndevs, devs ) < 0 || !ndevs )
	{
		ri.Con_Printf( PRINT_ALL, "...no Vulkan devices\n" );
		return false;
	}

	for ( i = 0; i < ndevs; i++ )
	{
		VkBool32	present = VK_FALSE;
		int			qf = -1;

		qvkGetPhysicalDeviceProperties( devs[i], &p );
		ri.Con_Printf( PRINT_ALL, "...device %u: %s\n", i, p.deviceName );
		if ( p.apiVersion < VK_API_VERSION_1_1 )
			continue;
		if ( !VK_HasDeviceExtension( devs[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME ) )
			continue;

		nq = 32;
		qvkGetPhysicalDeviceQueueFamilyProperties( devs[i], &nq, qprops );
		for ( q = 0; q < nq; q++ )
		{
			if ( !( qprops[q].queueFlags & VK_QUEUE_GRAPHICS_BIT ) )
				continue;
			qvkGetPhysicalDeviceSurfaceSupportKHR( devs[i], q, vk.surface, &present );
			if ( present )
			{
				qf = q;
				break;
			}
		}
		if ( qf < 0 )
			continue;

		score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 :
				p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 :
				p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
		if ( ( int ) vk_device->value == ( int ) i )
			score = 100;
		if ( score > bestscore )
		{
			bestscore = score;
			best = i;
			bestq = qf;
		}
	}
	if ( best < 0 )
	{
		ri.Con_Printf( PRINT_ALL, "...no Vulkan 1.1 device can draw to this window\n" );
		return false;
	}
	vk.phys = devs[best];
	vk.qfamily = bestq;
	qvkGetPhysicalDeviceProperties( vk.phys, &vk.props );
	qvkGetPhysicalDeviceMemoryProperties( vk.phys, &vk.memprops );
	Com_sprintf( vk.version, sizeof( vk.version ), "Vulkan %u.%u.%u, driver 0x%x",
		VK_VERSION_MAJOR( vk.props.apiVersion ), VK_VERSION_MINOR( vk.props.apiVersion ),
		VK_VERSION_PATCH( vk.props.apiVersion ), vk.props.driverVersion );
	ri.Con_Printf( PRINT_ALL, "...using %s (%s)\n", vk.props.deviceName, vk.version );
	return true;
}

static VkFormat VK_DepthFormat( void )
{
	static const VkFormat candidates[] =
	{
		VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM
	};
	VkFormatProperties	fp;
	int					i;

	for ( i = 0; i < 4; i++ )
	{
		qvkGetPhysicalDeviceFormatProperties( vk.phys, candidates[i], &fp );
		if ( fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT )
			return candidates[i];
	}
	return VK_FORMAT_D32_SFLOAT;
}

static void VK_CreateDevice( void )
{
	VkDeviceQueueCreateInfo		qi;
	VkDeviceCreateInfo			di;
	VkPhysicalDeviceFeatures	have, want;
	float						prio = 1.0f;
	const char					*exts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	VkResult					r;

	qvkGetPhysicalDeviceFeatures( vk.phys, &have );
	memset( &want, 0, sizeof( want ) );
	want.fillModeNonSolid = have.fillModeNonSolid;
	vk.fillmodenonsolid = have.fillModeNonSolid;
	want.shaderClipDistance = have.shaderClipDistance;	// GL_CLIP_PLANE0 (water reflections)
	vk.clipdistance = have.shaderClipDistance;

	memset( &qi, 0, sizeof( qi ) );
	qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	qi.queueFamilyIndex = vk.qfamily;
	qi.queueCount = 1;
	qi.pQueuePriorities = &prio;

	memset( &di, 0, sizeof( di ) );
	di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	di.queueCreateInfoCount = 1;
	di.pQueueCreateInfos = &qi;
	di.enabledExtensionCount = 1;
	di.ppEnabledExtensionNames = exts;
	di.pEnabledFeatures = &want;
	r = qvkCreateDevice( vk.phys, &di, NULL, &vk.device );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateDevice", r );

#define VKF(name) q##name = ( PFN_##name ) qvkGetDeviceProcAddr( vk.device, #name ); \
	if ( !q##name ) ri.Sys_Error( ERR_FATAL, "Vulkan: no " #name );
	VK_DEVICE_FUNCS
#undef VKF

	qvkGetDeviceQueue( vk.device, vk.qfamily, 0, &vk.queue );
	vk.depthformat = VK_DepthFormat();
}

static VkShaderModule VK_Shader( const uint32_t *code, size_t size )
{
	VkShaderModuleCreateInfo	si;
	VkShaderModule				m;
	VkResult					r;

	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	si.codeSize = size;
	si.pCode = code;
	r = qvkCreateShaderModule( vk.device, &si, NULL, &m );
	if ( r != VK_SUCCESS )
		VK_Error( "vkCreateShaderModule", r );
	return m;
}

static void VK_CreateDeviceObjects( void )
{
	VkCommandPoolCreateInfo			pci;
	VkCommandBufferAllocateInfo		cai;
	VkFenceCreateInfo				fci;
	VkSemaphoreCreateInfo			sci;
	VkDescriptorSetLayoutBinding	b;
	VkDescriptorSetLayoutCreateInfo	lci;
	VkDescriptorSetLayout			layouts[2];
	VkPushConstantRange				pcr;
	VkPipelineLayoutCreateInfo		plci;
	VkDescriptorPoolSize			ps;
	VkDescriptorPoolCreateInfo		dpci;
	VkCommandBuffer					cbs[2];
	static const byte				white[4] = { 255, 255, 255, 255 };
	int								i;

	memset( &pci, 0, sizeof( pci ) );
	pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	pci.queueFamilyIndex = vk.qfamily;
	memset( &fci, 0, sizeof( fci ) );
	fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	memset( &sci, 0, sizeof( sci ) );
	sci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

	for ( i = 0; i < VK_FRAMES_IN_FLIGHT; i++ )
	{
		vkframe_t *f = &vk.frames[i];

		qvkCreateCommandPool( vk.device, &pci, NULL, &f->pool );
		memset( &cai, 0, sizeof( cai ) );
		cai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
		cai.commandPool = f->pool;
		cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		cai.commandBufferCount = 2;
		qvkAllocateCommandBuffers( vk.device, &cai, cbs );
		f->upload_cb = cbs[0];
		f->draw_cb = cbs[1];
		qvkCreateFence( vk.device, &fci, NULL, &f->fence );
		qvkCreateSemaphore( vk.device, &sci, NULL, &f->acquire_sem );
		VK_RingInit( &f->staging, STAGING_CHUNK, VK_BUFFER_USAGE_TRANSFER_SRC_BIT );
		VK_RingInit( &f->vertices, VERTEX_CHUNK, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT );
		VK_RingInit( &f->indexes, INDEX_CHUNK, VK_BUFFER_USAGE_INDEX_BUFFER_BIT );
	}
	qvkCreateCommandPool( vk.device, &pci, NULL, &vk.oneshotpool );
	qvkCreateFence( vk.device, &fci, NULL, &vk.flushfence );

	// one combined image sampler per set; set 0 = texture unit 0, set 1 = unit 1
	memset( &b, 0, sizeof( b ) );
	b.binding = 0;
	b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	b.descriptorCount = 1;
	b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	memset( &lci, 0, sizeof( lci ) );
	lci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	lci.bindingCount = 1;
	lci.pBindings = &b;
	qvkCreateDescriptorSetLayout( vk.device, &lci, NULL, &vk.setlayout );

	layouts[0] = layouts[1] = vk.setlayout;
	pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
	pcr.offset = 0;
	pcr.size = sizeof( vkpush_t );
	memset( &plci, 0, sizeof( plci ) );
	plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	plci.setLayoutCount = 2;
	plci.pSetLayouts = layouts;
	plci.pushConstantRangeCount = 1;
	plci.pPushConstantRanges = &pcr;
	qvkCreatePipelineLayout( vk.device, &plci, NULL, &vk.pipelayout );

	ps.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	ps.descriptorCount = MAX_DESCRIPTOR_SETS;
	memset( &dpci, 0, sizeof( dpci ) );
	dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
	dpci.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
	dpci.maxSets = MAX_DESCRIPTOR_SETS;
	dpci.poolSizeCount = 1;
	dpci.pPoolSizes = &ps;
	qvkCreateDescriptorPool( vk.device, &dpci, NULL, &vk.descpool );

	if ( vk.clipdistance )
		vk.vs = VK_Shader( q2_vert_clip, sizeof( q2_vert_clip ) );
	else
		vk.vs = VK_Shader( q2_vert, sizeof( q2_vert ) );
	vk.fs = VK_Shader( q2_frag, sizeof( q2_frag ) );

	vk.rp_clear = VK_CreateRenderPass( true );
	vk.rp_load = VK_CreateRenderPass( false );

	// the texture that disabled units and missing textures sample
	{
		vkimage_t *img = VK_NewTextureImage( 1, 1 );

		vk.white = *img;
		free( img );
		vk.touched[vk.numtouched - 1] = &vk.white;
		VK_UploadRegion( &vk.white, 0, 0, 0, 1, 1, white );
		VK_FlushUploads();
	}
}

/*
** VKB_SetWindow
**
** Called for every new game window: surface, (first time) device, swapchain
** and the offscreen target at the window's size in pixels.
*/
qboolean VKB_SetWindow( SDL_Window *window, int width, int height )
{
	VKB_ReleaseWindow();

	vk.window = window;
	if ( !SDL_Vulkan_CreateSurface( window, vk.instance, NULL, &vk.surface ) )
	{
		ri.Con_Printf( PRINT_ALL, "...SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError() );
		vk.window = NULL;
		return false;
	}

	if ( !vk.device )
	{
		if ( !VK_PickDevice() )
		{
			VKB_ReleaseWindow();
			return false;
		}
		VK_CreateDevice();
		VK_CreateDeviceObjects();
	}
	else
	{
		VkBool32 present = VK_FALSE;

		qvkGetPhysicalDeviceSurfaceSupportKHR( vk.phys, vk.qfamily, vk.surface, &present );
		if ( !present )
		{
			ri.Con_Printf( PRINT_ALL, "...the Vulkan device can't draw to the new window\n" );
			VKB_ReleaseWindow();
			return false;
		}
	}

	if ( !VK_CreateSwapchain() )
		vk.recreate_swapchain = true;	// minimized: try again each frame
	VK_CreateSceneTarget( width, height );
	return true;
}

void VKB_ReleaseWindow( void )
{
	if ( vk.device )
	{
		qvkDeviceWaitIdle( vk.device );
		vk.completed = vk.submit_count;
		VK_DestroySwapchain();
		VK_DestroySceneTarget();
	}
	if ( vk.surface )
		qvkDestroySurfaceKHR( vk.instance, vk.surface, NULL );
	vk.surface = VK_NULL_HANDLE;
	vk.window = NULL;
}

static vkbuf_t	rb;			// VKB_ReadPixels' readback buffer, kept
static byte		*rb_copy;

void VKB_Shutdown( void )
{
	int i;

	if ( vk.device )
	{
		qvkDeviceWaitIdle( vk.device );
		vk.completed = vk.submit_count;
		if ( rb.buf )
			VK_DestroyBuffer( &rb );
		free( rb_copy );
		rb_copy = NULL;
		for ( i = 0; i < VK_MAX_TEXTURES; i++ )
			VKB_DeleteTexture( i );
		VK_CollectGarbage( true );
	}
	VKB_ReleaseWindow();

	if ( vk.device )
	{
		VK_DestroyImageNow( &vk.white );
		for ( i = 0; i < vk.numpipelines; i++ )
			qvkDestroyPipeline( vk.device, vk.pipelines[i].pipe, NULL );
		for ( i = 0; i < vk.numsamplers; i++ )
			qvkDestroySampler( vk.device, vk.samplers[i].sampler, NULL );
		for ( i = 0; i < VK_FRAMES_IN_FLIGHT; i++ )
		{
			vkframe_t *f = &vk.frames[i];

			VK_RingFree( &f->staging );
			VK_RingFree( &f->vertices );
			VK_RingFree( &f->indexes );
			qvkDestroyFence( vk.device, f->fence, NULL );
			qvkDestroySemaphore( vk.device, f->acquire_sem, NULL );
			qvkDestroyCommandPool( vk.device, f->pool, NULL );
		}
		qvkDestroyCommandPool( vk.device, vk.oneshotpool, NULL );
		qvkDestroyFence( vk.device, vk.flushfence, NULL );
		qvkDestroyRenderPass( vk.device, vk.rp_clear, NULL );
		qvkDestroyRenderPass( vk.device, vk.rp_load, NULL );
		qvkDestroyShaderModule( vk.device, vk.vs, NULL );
		qvkDestroyShaderModule( vk.device, vk.fs, NULL );
		qvkDestroyDescriptorPool( vk.device, vk.descpool, NULL );
		qvkDestroyPipelineLayout( vk.device, vk.pipelayout, NULL );
		qvkDestroyDescriptorSetLayout( vk.device, vk.setlayout, NULL );
		qvkDestroyDevice( vk.device, NULL );
	}
	if ( vk.instance && vk_messenger )
	{
		PFN_vkDestroyDebugUtilsMessengerEXT destroy =
			( PFN_vkDestroyDebugUtilsMessengerEXT ) qvkGetInstanceProcAddr( vk.instance, "vkDestroyDebugUtilsMessengerEXT" );

		if ( destroy )
			destroy( vk.instance, vk_messenger, NULL );
		vk_messenger = VK_NULL_HANDLE;
		ri.Con_Printf( PRINT_ALL, "Vulkan validation: %d errors\n", vk_validation_errors );
	}
	if ( vk.instance )
		qvkDestroyInstance( vk.instance, NULL );
	free( vk.touched );
	SDL_Vulkan_UnloadLibrary();
	memset( &vk, 0, sizeof( vk ) );
	memset( vk_textures, 0, sizeof( vk_textures ) );
}

const char *VKB_DeviceName( void )
{
	return vk.props.deviceName;
}

const char *VKB_VersionString( void )
{
	return vk.version;
}

/*
==============================================================================

FRAMES

==============================================================================
*/

static void VK_BeginPass( VkRenderPass pass )
{
	VkRenderPassBeginInfo	bi;
	VkClearValue			clear[2];

	memset( clear, 0, sizeof( clear ) );
	clear[1].depthStencil.depth = 1.0f;
	memset( &bi, 0, sizeof( bi ) );
	bi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
	bi.renderPass = pass;
	bi.framebuffer = vk.framebuffer;
	bi.renderArea.extent.width = vk.width;
	bi.renderArea.extent.height = vk.height;
	bi.clearValueCount = 2;
	bi.pClearValues = clear;
	qvkCmdBeginRenderPass( vk.frames[vk.curframe].draw_cb, &bi, VK_SUBPASS_CONTENTS_INLINE );
	VK_ResetBound();
	vk.pass_active = true;
}

qboolean VKB_BeginFrame( void )
{
	vkframe_t					*f;
	VkCommandBufferBeginInfo	bi;
	VkResult					r;

	Uint64						tb;
	qboolean					minimized;

	if ( !vk.device || vk.in_frame )
		return false;
	tb = SDL_GetPerformanceCounter();
	if ( spd_last_end )
		spd_ms[SPD_OUTSIDE] += SPD_Ms( spd_last_end, tb );
	VK_AcquireSlot();
	spd_ms[SPD_SLOT] += SPD_Ms( tb, SDL_GetPerformanceCounter() );
	f = &vk.frames[vk.curframe];

	vk.have_image = false;
	// a minimized window has no size to present at: draw the frame (it
	// still goes to the offscreen image) but leave the swapchain alone, as
	// recreating it every frame waited for the GPU each time
	minimized = vk.window && ( SDL_GetWindowFlags( vk.window ) & SDL_WINDOW_MINIMIZED );
	if ( ( vk.recreate_swapchain || !vk.swapchain ) && !minimized )
		VK_RecreateSwapchain();
	if ( vk.swapchain && !minimized )
	{
		Uint64 t0 = SDL_GetPerformanceCounter();
		r = qvkAcquireNextImageKHR( vk.device, vk.swapchain, UINT64_MAX, f->acquire_sem, VK_NULL_HANDLE, &vk.imageindex );
		if ( r == VK_ERROR_OUT_OF_DATE_KHR )
		{
			if ( VK_RecreateSwapchain() )
				r = qvkAcquireNextImageKHR( vk.device, vk.swapchain, UINT64_MAX, f->acquire_sem, VK_NULL_HANDLE, &vk.imageindex );
		}
		if ( r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR )
			vk.have_image = true;
		if ( r == VK_SUBOPTIMAL_KHR )
			vk.recreate_swapchain = true;
		spd_ms[SPD_ACQUIRE] += SPD_Ms( t0, SDL_GetPerformanceCounter() );
	}
	spd_rec_start = SDL_GetPerformanceCounter();

	memset( &bi, 0, sizeof( bi ) );
	bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	qvkBeginCommandBuffer( f->draw_cb, &bi );

	vk.in_frame = true;
	vk.pending = false;
	VK_BeginPass( vk.rp_clear );
	return true;
}

qboolean VKB_HasClipDistance( void )
{
	return vk.clipdistance;
}

/*
** VKB_CopyToTexture
**
** glCopyTexSubImage2D: a part of the frame drawn so far into a texture's
** level 0.  x, y are GL window coordinates (bottom left), and the texture
** gets the rows bottom first like GL, so GL texture coordinates work.
*/
void VKB_CopyToTexture( int name, int xoffset, int yoffset, int x, int y, int width, int height )
{
	vktex_t			*t;
	VkCommandBuffer	cb;
	VkImageBlit		blit;

	if ( !vk.in_frame || name < 0 || name >= VK_MAX_TEXTURES || width <= 0 || height <= 0 )
		return;
	t = &vk_textures[name];
	if ( !t->img || xoffset + width > t->img->width || yoffset + height > t->img->height
		|| x < 0 || y < 0 || x + width > vk.width || y + height > vk.height )
		return;

	// the colour image ends a pass as a copy source
	VKB_SuspendPass();
	cb = vk.frames[vk.curframe].draw_cb;
	VK_ImageBarrier( cb, t->img->image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );

	memset( &blit, 0, sizeof( blit ) );
	blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.srcSubresource.layerCount = 1;
	blit.srcOffsets[0].x = x;
	blit.srcOffsets[0].y = vk.height - ( y + height );
	blit.srcOffsets[1].x = x + width;
	blit.srcOffsets[1].y = vk.height - y;
	blit.srcOffsets[1].z = 1;
	blit.dstSubresource = blit.srcSubresource;
	// upside down: the region's bottom row becomes texture row yoffset
	blit.dstOffsets[0].x = xoffset;
	blit.dstOffsets[0].y = yoffset + height;
	blit.dstOffsets[1].x = xoffset + width;
	blit.dstOffsets[1].y = yoffset;
	blit.dstOffsets[1].z = 1;
	qvkCmdBlitImage( cb, vk.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		t->img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST );

	VK_ImageBarrier( cb, t->img->image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT );
	t->img->used_serial = vk.submit_count + 1;
	VKB_ResumePass();
}

void VKB_SuspendPass( void )
{
	if ( !vk.pass_active )
		return;
	VK_FlushBatch();
	qvkCmdEndRenderPass( vk.frames[vk.curframe].draw_cb );
	vk.pass_active = false;
}

void VKB_ResumePass( void )
{
	if ( vk.in_frame && !vk.pass_active )
		VK_BeginPass( vk.rp_load );
}

void VKB_EndFrame( void )
{
	vkframe_t			*f;
	VkCommandBuffer		cbs[2];
	VkSubmitInfo		si;
	VkPipelineStageFlags waitstage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkPresentInfoKHR	pi;
	int					n = 0;
	VkResult			r;
	Uint64				t0, t1;
	static cvar_t		*vk_speeds;

	if ( !vk.in_frame )
		return;
	f = &vk.frames[vk.curframe];

	VKB_SuspendPass();

	if ( vk.have_image )
	{
		VkImage		dst = vk.swapimages[vk.imageindex];
		VkImageBlit	blit;

		VK_ImageBarrier( f->draw_cb, dst, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT );
		memset( &blit, 0, sizeof( blit ) );
		blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		blit.srcSubresource.layerCount = 1;
		blit.srcOffsets[1].x = vk.width;
		blit.srcOffsets[1].y = vk.height;
		blit.srcOffsets[1].z = 1;
		blit.dstSubresource = blit.srcSubresource;
		blit.dstOffsets[1].x = vk.swapextent.width;
		blit.dstOffsets[1].y = vk.swapextent.height;
		blit.dstOffsets[1].z = 1;
		qvkCmdBlitImage( f->draw_cb, vk.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
			( vk.width == ( int ) vk.swapextent.width && vk.height == ( int ) vk.swapextent.height )
			? VK_FILTER_NEAREST : VK_FILTER_LINEAR );
		VK_ImageBarrier( f->draw_cb, dst, VK_IMAGE_ASPECT_COLOR_BIT,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
			VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0 );
	}
	qvkEndCommandBuffer( f->draw_cb );
	t0 = SDL_GetPerformanceCounter();
	spd_ms[SPD_RECORD] += SPD_Ms( spd_rec_start, t0 );

	if ( vk.upload_open )
	{
		VK_CloseUploads();
		cbs[n++] = f->upload_cb;
	}
	cbs[n++] = f->draw_cb;

	memset( &si, 0, sizeof( si ) );
	si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	if ( vk.have_image )
	{
		si.waitSemaphoreCount = 1;
		si.pWaitSemaphores = &f->acquire_sem;
		si.pWaitDstStageMask = &waitstage;
		si.signalSemaphoreCount = 1;
		si.pSignalSemaphores = &vk.present_sem[vk.imageindex];
	}
	si.commandBufferCount = n;
	si.pCommandBuffers = cbs;
	qvkResetFences( vk.device, 1, &f->fence );
	r = qvkQueueSubmit( vk.queue, 1, &si, f->fence );
	if ( r != VK_SUCCESS )
		VK_Error( "vkQueueSubmit", r );
	f->submitted = true;
	f->serial = ++vk.submit_count;
	t1 = SDL_GetPerformanceCounter();
	spd_ms[SPD_SUBMIT] += SPD_Ms( t0, t1 );

	if ( vk.have_image )
	{
		memset( &pi, 0, sizeof( pi ) );
		pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		pi.waitSemaphoreCount = 1;
		pi.pWaitSemaphores = &vk.present_sem[vk.imageindex];
		pi.swapchainCount = 1;
		pi.pSwapchains = &vk.swapchain;
		pi.pImageIndices = &vk.imageindex;
		r = qvkQueuePresentKHR( vk.queue, &pi );
		if ( r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR )
			vk.recreate_swapchain = true;
	}
	t0 = SDL_GetPerformanceCounter();
	spd_ms[SPD_PRESENT] += SPD_Ms( t1, t0 );
	if ( spd_last_end )
		spd_ms[SPD_FRAME] += SPD_Ms( spd_last_end, t0 );
	spd_last_end = t0;
	if ( ++spd_frames >= 200 )
	{
		if ( !vk_speeds )
			vk_speeds = ri.Cvar_Get( "vk_speeds", "0", 0 );
		if ( vk_speeds->value )
			ri.Con_Printf( PRINT_ALL, "vk_speeds: frame %.2f ms (%.0f fps): gpu wait %.2f, acquire %.2f, "
				"record %.2f, submit %.2f, present %.2f, slot setup %.2f, outside the renderer %.2f; "
				"%d draws in %d batches, %.1f new images, %.0f KB uploaded\n",
				spd_ms[SPD_FRAME] / spd_frames, spd_frames * 1000.0 / ( spd_ms[SPD_FRAME] + 0.0001 ),
				spd_ms[SPD_FENCE] / spd_frames, spd_ms[SPD_ACQUIRE] / spd_frames,
				spd_ms[SPD_RECORD] / spd_frames, spd_ms[SPD_SUBMIT] / spd_frames,
				spd_ms[SPD_PRESENT] / spd_frames, spd_ms[SPD_SLOT] / spd_frames,
				spd_ms[SPD_OUTSIDE] / spd_frames, spd_draws / spd_frames, spd_batches / spd_frames,
				( double ) spd_newimages / spd_frames, spd_upload_kb / spd_frames );
		memset( spd_ms, 0, sizeof( spd_ms ) );
		spd_frames = spd_draws = spd_batches = spd_newimages = 0;
		spd_upload_kb = 0;
	}

	vk.in_frame = false;
	vk.have_image = false;
	vk.slot_acquired = false;
	vk.curframe = ( vk.curframe + 1 ) % VK_FRAMES_IN_FLIGHT;
}

/*
VKB_Finish: gl_finish ("sync every frame") for Vulkan.  OpenGL's glFinish
at the start of a view waits for the GPU to finish the frames before it,
so the CPU doesn't run ahead and input reaches the screen sooner.  Here
that is waiting for the other in-flight frame's fence; the frame slot's
own bookkeeping still happens when it is next acquired.
*/
void VKB_Finish( void )
{
	int i;

	for ( i = 0; i < VK_FRAMES_IN_FLIGHT; i++ )
	{
		vkframe_t *f = &vk.frames[i];

		if ( i != vk.curframe && f->submitted )
		{
			Uint64 t0 = SDL_GetPerformanceCounter();
			qvkWaitForFences( vk.device, 1, &f->fence, VK_TRUE, UINT64_MAX );
			spd_ms[SPD_FENCE] += SPD_Ms( t0, SDL_GetPerformanceCounter() );
		}
	}
}

qboolean VKB_InFrame( void )
{
	return vk.in_frame && vk.pass_active;
}

int VKB_Width( void )
{
	return vk.width;
}

int VKB_Height( void )
{
	return vk.height;
}

/*
** VKB_ReadPixels
**
** Copies the finished scene image back for a screenshot.
*/
void VKB_ReadPixels( int x, int y, int width, int height, byte *rgb )
{
	vkbuf_t				buf;
	VkCommandBuffer		cb;
	VkBufferImageCopy	region;
	int					row, col;
	byte				*src;

	if ( !vk.device || vk.in_frame || width <= 0 || height <= 0 )
		return;
	if ( x < 0 || y < 0 || x + width > vk.width || y + height > vk.height )
		return;

	qvkDeviceWaitIdle( vk.device );
	vk.completed = vk.submit_count;
	// one buffer kept for every read (frame capture reads every frame), in
	// host-cached memory where the driver has it: reading write-combined
	// memory a byte at a time took about 0.4 s a frame on a GTX 1080 Ti
	if ( !rb.buf || rb.size != ( VkDeviceSize ) vk.width * vk.height * 4 )
	{
		VkBufferCreateInfo		bi;
		VkMemoryRequirements	req;
		VkMemoryAllocateInfo	ai;

		if ( rb.buf )
			VK_DestroyBuffer( &rb );
		memset( &bi, 0, sizeof( bi ) );
		bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		bi.size = ( VkDeviceSize ) vk.width * vk.height * 4;
		bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		if ( qvkCreateBuffer( vk.device, &bi, NULL, &rb.buf ) != VK_SUCCESS )
			return;
		qvkGetBufferMemoryRequirements( vk.device, rb.buf, &req );
		memset( &ai, 0, sizeof( ai ) );
		ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		ai.allocationSize = req.size;
		ai.memoryTypeIndex = VK_MemoryType( req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
			| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT );
		if ( ai.memoryTypeIndex == UINT32_MAX )
			ai.memoryTypeIndex = VK_MemoryType( req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
				| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT );
		if ( ai.memoryTypeIndex == UINT32_MAX || qvkAllocateMemory( vk.device, &ai, NULL, &rb.mem ) != VK_SUCCESS )
		{
			qvkDestroyBuffer( vk.device, rb.buf, NULL );
			memset( &rb, 0, sizeof( rb ) );
			return;
		}
		qvkBindBufferMemory( vk.device, rb.buf, rb.mem, 0 );
		if ( qvkMapMemory( vk.device, rb.mem, 0, VK_WHOLE_SIZE, 0, ( void ** ) &rb.map ) != VK_SUCCESS )
		{
			VK_DestroyBuffer( &rb );
			return;
		}
		rb.size = bi.size;
		free( rb_copy );
		rb_copy = malloc( ( size_t ) bi.size );
	}
	buf = rb;

	cb = VK_BeginOneShot();
	memset( &region, 0, sizeof( region ) );
	region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.layerCount = 1;
	region.imageExtent.width = vk.width;
	region.imageExtent.height = vk.height;
	region.imageExtent.depth = 1;
	qvkCmdCopyImageToBuffer( cb, vk.color.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf.buf, 1, &region );
	VK_EndOneShot( cb );

	// one linear copy out of the mapped memory, then the conversion
	if ( rb_copy )
	{
		memcpy( rb_copy, buf.map, ( size_t ) buf.size );
		buf.map = rb_copy;
	}

	// GL rows start at the bottom
	for ( row = 0; row < height; row++ )
	{
		src = buf.map + ( ( size_t ) ( vk.height - 1 - ( y + row ) ) * vk.width + x ) * 4;
		for ( col = 0; col < width; col++, src += 4 )
		{
			*rgb++ = src[0];
			*rgb++ = src[1];
			*rgb++ = src[2];
		}
	}
}
