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
** QGL_VK.C
**
** The OpenGL 1.1 calls ref_gl's scene code makes, implemented on the
** Vulkan back end.  Only the calls and the state that code uses are here:
** texture units (two, ARB multitexture), texture environment, blending,
** alpha test, depth test/mask/func/range, culling, polygon mode, scissor,
** viewport, the modelview and projection matrix stacks, Begin/End
** primitives and the vertex arrays of the alias model path.
**
** Every Begin/End becomes an indexed triangle (or line) list handed to
** VKB_Draw together with a snapshot of the state; the back end merges
** consecutive draws with the same state.
*/
#include <string.h>
#include <stdlib.h>
#include "../ref_gl/gl_local.h"
#include "vk_local.h"

// ------------------------------------------------------------ GL state

#define MAX_MODELVIEW	32
#define MAX_PROJECTION	8

typedef struct
{
	qboolean	blend, alphatest, depthtest, cullface, scissortest;
	qboolean	tex2d[2];
	int			blendsrc, blenddst;
	qboolean	depthmask;
	int			depthfunc;
	int			alphafunc;
	float		alpharef;
	int			cullmode;
	int			polymode;
	float		depthnear, depthfar;
	int			viewport[4];
	int			scissor[4];
	float		clearcolor[4];
	float		cleardepth;
	int			clearstencil;

	int			activetmu;
	int			bound[2];
	int			texenv[2];

	int			matrixmode;
	float		modelview[MAX_MODELVIEW][16];
	float		projection[MAX_PROJECTION][16];
	int			mvdepth, projdepth;

	float		color[4];
	float		st[2][2];
	float		q0;				// unit 0's q, from glTexCoord4f

	// GL_CLIP_PLANE0, kept in eye space like GL
	qboolean	clipplane;
	float		clipeye[4];

	// vertex arrays (alias models)
	qboolean	vertexarray, colorarray;
	int			vsize, vstride;
	const float	*vptr;
	int			csize, cstride;
	const float	*cptr;

	// primitive being built
	int			primmode;
	qboolean	inprim;
} glstate_vk_t;

static glstate_vk_t	gs;

static vkvert_t		*prim_verts;
static int			prim_num, prim_max;
static unsigned		*prim_indexes;
static int			prim_maxindexes;

// ------------------------------------------------------------ matrices

static void M_Identity( float *m )
{
	memset( m, 0, sizeof( float ) * 16 );
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// out = a * b, column major like GL
static void M_Multiply( const float *a, const float *b, float *out )
{
	float	r[16];
	int		i, j;

	for ( i = 0; i < 4; i++ )
		for ( j = 0; j < 4; j++ )
			r[j*4+i] = a[0*4+i]*b[j*4+0] + a[1*4+i]*b[j*4+1] + a[2*4+i]*b[j*4+2] + a[3*4+i]*b[j*4+3];
	memcpy( out, r, sizeof( r ) );
}

static float *M_Current( void )
{
	if ( gs.matrixmode == GL_PROJECTION )
		return gs.projection[gs.projdepth];
	return gs.modelview[gs.mvdepth];
}

static void M_MultCurrent( const float *m )
{
	float *c = M_Current();

	M_Multiply( c, m, c );
}

// out = inverse of m (general 4x4, column major); false if singular
static qboolean M_Invert( const float *m, float *out )
{
	float	inv[16], det;
	int		i;

	inv[0] = m[5]*m[10]*m[15] - m[5]*m[11]*m[14] - m[9]*m[6]*m[15] + m[9]*m[7]*m[14] + m[13]*m[6]*m[11] - m[13]*m[7]*m[10];
	inv[4] = -m[4]*m[10]*m[15] + m[4]*m[11]*m[14] + m[8]*m[6]*m[15] - m[8]*m[7]*m[14] - m[12]*m[6]*m[11] + m[12]*m[7]*m[10];
	inv[8] = m[4]*m[9]*m[15] - m[4]*m[11]*m[13] - m[8]*m[5]*m[15] + m[8]*m[7]*m[13] + m[12]*m[5]*m[11] - m[12]*m[7]*m[9];
	inv[12] = -m[4]*m[9]*m[14] + m[4]*m[10]*m[13] + m[8]*m[5]*m[14] - m[8]*m[6]*m[13] - m[12]*m[5]*m[10] + m[12]*m[6]*m[9];
	inv[1] = -m[1]*m[10]*m[15] + m[1]*m[11]*m[14] + m[9]*m[2]*m[15] - m[9]*m[3]*m[14] - m[13]*m[2]*m[11] + m[13]*m[3]*m[10];
	inv[5] = m[0]*m[10]*m[15] - m[0]*m[11]*m[14] - m[8]*m[2]*m[15] + m[8]*m[3]*m[14] + m[12]*m[2]*m[11] - m[12]*m[3]*m[10];
	inv[9] = -m[0]*m[9]*m[15] + m[0]*m[11]*m[13] + m[8]*m[1]*m[15] - m[8]*m[3]*m[13] - m[12]*m[1]*m[11] + m[12]*m[3]*m[9];
	inv[13] = m[0]*m[9]*m[14] - m[0]*m[10]*m[13] - m[8]*m[1]*m[14] + m[8]*m[2]*m[13] + m[12]*m[1]*m[10] - m[12]*m[2]*m[9];
	inv[2] = m[1]*m[6]*m[15] - m[1]*m[7]*m[14] - m[5]*m[2]*m[15] + m[5]*m[3]*m[14] + m[13]*m[2]*m[7] - m[13]*m[3]*m[6];
	inv[6] = -m[0]*m[6]*m[15] + m[0]*m[7]*m[14] + m[4]*m[2]*m[15] - m[4]*m[3]*m[14] - m[12]*m[2]*m[7] + m[12]*m[3]*m[6];
	inv[10] = m[0]*m[5]*m[15] - m[0]*m[7]*m[13] - m[4]*m[1]*m[15] + m[4]*m[3]*m[13] + m[12]*m[1]*m[7] - m[12]*m[3]*m[5];
	inv[14] = -m[0]*m[5]*m[14] + m[0]*m[6]*m[13] + m[4]*m[1]*m[14] - m[4]*m[2]*m[13] - m[12]*m[1]*m[6] + m[12]*m[2]*m[5];
	inv[3] = -m[1]*m[6]*m[11] + m[1]*m[7]*m[10] + m[5]*m[2]*m[11] - m[5]*m[3]*m[10] - m[9]*m[2]*m[7] + m[9]*m[3]*m[6];
	inv[7] = m[0]*m[6]*m[11] - m[0]*m[7]*m[10] - m[4]*m[2]*m[11] + m[4]*m[3]*m[10] + m[8]*m[2]*m[7] - m[8]*m[3]*m[6];
	inv[11] = -m[0]*m[5]*m[11] + m[0]*m[7]*m[9] + m[4]*m[1]*m[11] - m[4]*m[3]*m[9] - m[8]*m[1]*m[7] + m[8]*m[3]*m[5];
	inv[15] = m[0]*m[5]*m[10] - m[0]*m[6]*m[9] - m[4]*m[1]*m[10] + m[4]*m[2]*m[9] + m[8]*m[1]*m[6] - m[8]*m[2]*m[5];

	det = m[0]*inv[0] + m[1]*inv[4] + m[2]*inv[8] + m[3]*inv[12];
	if ( det == 0 )
		return false;
	det = 1.0f / det;
	for ( i = 0; i < 16; i++ )
		out[i] = inv[i] * det;
	return true;
}

// a plane (row vector) carried through m: out = p * m
static void M_PlaneTimes( const float *p, const float *m, float *out )
{
	int j;

	for ( j = 0; j < 4; j++ )
		out[j] = p[0]*m[j*4+0] + p[1]*m[j*4+1] + p[2]*m[j*4+2] + p[3]*m[j*4+3];
}

// ------------------------------------------------------------ helpers

static float Clamp01( float f )
{
	return f < 0 ? 0 : f > 1 ? 1 : f;
}

static int BlendIndex( GLenum f )
{
	switch ( f )
	{
	case GL_ZERO:					return 0;
	case GL_ONE:					return 1;
	case GL_SRC_COLOR:				return 2;
	case GL_ONE_MINUS_SRC_COLOR:	return 3;
	case GL_SRC_ALPHA:				return 4;
	case GL_ONE_MINUS_SRC_ALPHA:	return 5;
	case GL_DST_ALPHA:				return 6;
	case GL_ONE_MINUS_DST_ALPHA:	return 7;
	case GL_DST_COLOR:				return 8;
	case GL_ONE_MINUS_DST_COLOR:	return 9;
	case GL_SRC_ALPHA_SATURATE:		return 10;
	}
	return 1;
}

static int TexEnvIndex( int mode )
{
	switch ( mode )
	{
	case GL_REPLACE:	return 0;
	case GL_MODULATE:	return 1;
	case GL_ADD:		return 2;
	case GL_DECAL:		return 3;
	}
	return 1;
}

static vktex_t *BoundTexture( void )
{
	int name = gs.bound[gs.activetmu];

	if ( name < 0 || name >= VK_MAX_TEXTURES )
		return NULL;
	return &vk_textures[name];
}

static void TexDefaults( vktex_t *t )
{
	if ( !t->min_filter )
	{
		t->min_filter = GL_NEAREST_MIPMAP_LINEAR;
		t->mag_filter = GL_LINEAR;
		t->wrap_s = t->wrap_t = GL_REPEAT;
	}
}

static int SamplerKey( vktex_t *t )
{
	int key = 0;

	TexDefaults( t );
	if ( t->mag_filter != GL_NEAREST )
		key |= 1;
	switch ( t->min_filter )
	{
	case GL_NEAREST:				break;
	case GL_LINEAR:					key |= 2; break;
	case GL_NEAREST_MIPMAP_NEAREST:	key |= 1 << 2; break;
	case GL_LINEAR_MIPMAP_NEAREST:	key |= 2 | ( 1 << 2 ); break;
	case GL_NEAREST_MIPMAP_LINEAR:	key |= 2 << 2; break;
	default:						key |= 2 | ( 2 << 2 ); break;
	}
	if ( t->wrap_s == GL_CLAMP || t->wrap_s == 0x812F /* GL_CLAMP_TO_EDGE */ )
		key |= 16;
	return key;
}

/*
** BuildState
**
** Snapshot of the GL state for one draw.
*/
static void BuildState( vkdrawstate_t *st, int topology )
{
	float		fixz[16], pm[16];
	int			i, fbh = VKB_Height(), fbw = VKB_Width();
	unsigned	key = 0, flags = 0;

	memset( st, 0, sizeof( *st ) );

	if ( gs.blend )
		key |= PK_BLEND | ( BlendIndex( gs.blendsrc ) << PK_SRC_SHIFT ) | ( BlendIndex( gs.blenddst ) << PK_DST_SHIFT );
	if ( gs.depthtest )
	{
		key |= PK_DEPTHTEST | ( ( gs.depthfunc - GL_NEVER ) << PK_DEPTHFUNC_SHIFT );
		if ( gs.depthmask )
			key |= PK_DEPTHWRITE;
	}
	if ( gs.cullface )
		key |= ( gs.cullmode == GL_BACK ? 2 : 1 ) << PK_CULL_SHIFT;
	if ( gs.polymode == GL_LINE && topology == 0 )
		key |= PK_LINEMODE;
	key |= topology << PK_TOPO_SHIFT;
	st->pipekey = key;

	// GL clip space z is -1..1, Vulkan's 0..1
	M_Identity( fixz );
	fixz[10] = 0.5f;
	fixz[14] = 0.5f;
	M_Multiply( fixz, gs.projection[gs.projdepth], pm );
	M_Multiply( pm, gs.modelview[gs.mvdepth], st->push.mvp );

	for ( i = 0; i < 2; i++ )
	{
		vktex_t *t;

		st->tex[i] = -1;
		if ( !gs.tex2d[i] )
			continue;
		if ( gs.bound[i] < 0 || gs.bound[i] >= VK_MAX_TEXTURES )
			continue;
		t = &vk_textures[gs.bound[i]];
		if ( !t->img )
			continue;		// incomplete texture: GL disables the unit
		st->tex[i] = gs.bound[i];
		st->samplerkey[i] = SamplerKey( t );
		if ( i == 0 )
			flags |= PF_TEX0 | ( TexEnvIndex( gs.texenv[0] ) << PF_TEX0_MODE_SHIFT ) | ( t->noalpha ? PF_TEX0_NOALPHA : 0 );
		else
			flags |= PF_TEX1 | ( TexEnvIndex( gs.texenv[1] ) << PF_TEX1_MODE_SHIFT ) | ( t->noalpha ? PF_TEX1_NOALPHA : 0 );
	}
	if ( gs.alphatest )
	{
		flags |= PF_ALPHATEST | ( ( gs.alphafunc - GL_NEVER ) << PF_ALPHAFUNC_SHIFT );
		st->push.alpharef = gs.alpharef;
	}
	if ( gs.clipplane && VKB_HasClipDistance() )
	{
		// eye space plane to the vertices' own space: p * modelview
		flags |= PF_CLIPPLANE;
		M_PlaneTimes( gs.clipeye, gs.modelview[gs.mvdepth], st->push.clip );
	}
	st->push.flags = flags;

	// GL's viewport origin is bottom left: flip with a negative height
	st->viewport.x = ( float ) gs.viewport[0];
	st->viewport.y = ( float ) ( fbh - gs.viewport[1] );
	st->viewport.width = ( float ) gs.viewport[2];
	st->viewport.height = -( float ) gs.viewport[3];
	st->viewport.minDepth = gs.depthnear;
	st->viewport.maxDepth = gs.depthfar;

	if ( gs.scissortest )
	{
		int x0 = gs.scissor[0], y0 = fbh - ( gs.scissor[1] + gs.scissor[3] );
		int x1 = x0 + gs.scissor[2], y1 = y0 + gs.scissor[3];

		if ( x0 < 0 ) x0 = 0;
		if ( y0 < 0 ) y0 = 0;
		if ( x1 > fbw ) x1 = fbw;
		if ( y1 > fbh ) y1 = fbh;
		if ( x1 < x0 ) x1 = x0;
		if ( y1 < y0 ) y1 = y0;
		st->scissor.offset.x = x0;
		st->scissor.offset.y = y0;
		st->scissor.extent.width = x1 - x0;
		st->scissor.extent.height = y1 - y0;
	}
	else
	{
		st->scissor.extent.width = fbw;
		st->scissor.extent.height = fbh;
	}
}

// ------------------------------------------------------------ primitives

static void PrimVertex( float x, float y, float z, const float *color )
{
	vkvert_t *v;

	if ( !gs.inprim )
		return;
	if ( prim_num == prim_max )
	{
		prim_max = prim_max ? prim_max * 2 : 4096;
		prim_verts = realloc( prim_verts, prim_max * sizeof( vkvert_t ) );
	}
	v = &prim_verts[prim_num++];
	v->xyz[0] = x;
	v->xyz[1] = y;
	v->xyz[2] = z;
	v->st0[0] = gs.st[0][0];
	v->st0[1] = gs.st[0][1];
	v->st0[2] = gs.q0;
	v->st1[0] = gs.st[1][0];
	v->st1[1] = gs.st[1][1];
	memcpy( v->rgba, color ? color : gs.color, sizeof( v->rgba ) );
}

static unsigned *PrimIndexes( int n )
{
	if ( n > prim_maxindexes )
	{
		prim_maxindexes = n * 2;
		prim_indexes = realloc( prim_indexes, prim_maxindexes * sizeof( unsigned ) );
	}
	return prim_indexes;
}

static void APIENTRY vk_Begin( GLenum mode )
{
	gs.primmode = mode;
	gs.inprim = true;
	prim_num = 0;
}

static void APIENTRY vk_End( void )
{
	vkdrawstate_t	st;
	unsigned		*idx;
	int				i, n = 0, topology = 0, num = prim_num;

	if ( !gs.inprim )
		return;
	gs.inprim = false;
	if ( !VKB_InFrame() )
		return;

	switch ( gs.primmode )
	{
	case GL_TRIANGLES:
		num -= num % 3;
		idx = PrimIndexes( num );
		for ( i = 0; i < num; i++ )
			idx[n++] = i;
		break;
	case GL_QUADS:
		idx = PrimIndexes( num / 4 * 6 );
		for ( i = 0; i + 3 < num; i += 4 )
		{
			idx[n++] = i; idx[n++] = i+1; idx[n++] = i+2;
			idx[n++] = i; idx[n++] = i+2; idx[n++] = i+3;
		}
		break;
	case GL_POLYGON:
	case GL_TRIANGLE_FAN:
		idx = PrimIndexes( num * 3 );
		for ( i = 1; i + 1 < num; i++ )
		{
			idx[n++] = 0; idx[n++] = i; idx[n++] = i+1;
		}
		break;
	case GL_TRIANGLE_STRIP:
		idx = PrimIndexes( num * 3 );
		for ( i = 0; i + 2 < num; i++ )
		{
			if ( i & 1 )
			{
				idx[n++] = i+1; idx[n++] = i; idx[n++] = i+2;
			}
			else
			{
				idx[n++] = i; idx[n++] = i+1; idx[n++] = i+2;
			}
		}
		break;
	case GL_QUAD_STRIP:
		idx = PrimIndexes( num * 3 );
		for ( i = 0; i + 3 < num; i += 2 )
		{
			idx[n++] = i; idx[n++] = i+1; idx[n++] = i+3;
			idx[n++] = i; idx[n++] = i+3; idx[n++] = i+2;
		}
		break;
	case GL_LINES:
		topology = 1;
		num -= num & 1;
		idx = PrimIndexes( num );
		for ( i = 0; i < num; i++ )
			idx[n++] = i;
		break;
	case GL_LINE_STRIP:
	case GL_LINE_LOOP:
		topology = 1;
		idx = PrimIndexes( num * 2 + 2 );
		for ( i = 0; i + 1 < num; i++ )
		{
			idx[n++] = i; idx[n++] = i+1;
		}
		if ( gs.primmode == GL_LINE_LOOP && num > 2 )
		{
			idx[n++] = num-1; idx[n++] = 0;
		}
		break;
	default:	// GL_POINTS: only used with point parameters, which ref_vk doesn't offer
		return;
	}
	if ( !n )
		return;

	BuildState( &st, topology );
	VKB_Draw( &st, prim_verts, prim_num, prim_indexes, n );
}

static void APIENTRY vk_Vertex2f( GLfloat x, GLfloat y )
{
	PrimVertex( x, y, 0, NULL );
}

static void APIENTRY vk_Vertex3f( GLfloat x, GLfloat y, GLfloat z )
{
	PrimVertex( x, y, z, NULL );
}

static void APIENTRY vk_Vertex3fv( const GLfloat *v )
{
	PrimVertex( v[0], v[1], v[2], NULL );
}

static void APIENTRY vk_TexCoord2f( GLfloat s, GLfloat t )
{
	gs.st[0][0] = s;
	gs.st[0][1] = t;
	gs.q0 = 1;
}

// projective coordinates for unit 0 (the water reflection); r is unused
static void APIENTRY vk_TexCoord4f( GLfloat s, GLfloat t, GLfloat r, GLfloat q )
{
	gs.st[0][0] = s;
	gs.st[0][1] = t;
	gs.q0 = q;
}

static void APIENTRY vk_MTexCoord2fSGIS( GLenum target, GLfloat s, GLfloat t )
{
	int unit = ( target == GL_TEXTURE1_SGIS || target == GL_TEXTURE1_ARB ) ? 1 : 0;

	gs.st[unit][0] = s;
	gs.st[unit][1] = t;
	if ( !unit )
		gs.q0 = 1;
}

static void APIENTRY vk_Color4f( GLfloat r, GLfloat g, GLfloat b, GLfloat a )
{
	gs.color[0] = Clamp01( r );
	gs.color[1] = Clamp01( g );
	gs.color[2] = Clamp01( b );
	gs.color[3] = Clamp01( a );
}

static void APIENTRY vk_Color3f( GLfloat r, GLfloat g, GLfloat b )
{
	vk_Color4f( r, g, b, 1 );
}

static void APIENTRY vk_Color3fv( const GLfloat *v )
{
	vk_Color4f( v[0], v[1], v[2], 1 );
}

static void APIENTRY vk_Color4fv( const GLfloat *v )
{
	vk_Color4f( v[0], v[1], v[2], v[3] );
}

static void APIENTRY vk_Color4ubv( const GLubyte *v )
{
	vk_Color4f( v[0] / 255.0f, v[1] / 255.0f, v[2] / 255.0f, v[3] / 255.0f );
}

// ------------------------------------------------------------ vertex arrays

static void APIENTRY vk_EnableClientState( GLenum array )
{
	if ( array == GL_VERTEX_ARRAY )
		gs.vertexarray = true;
	else if ( array == GL_COLOR_ARRAY )
		gs.colorarray = true;
}

static void APIENTRY vk_VertexPointer( GLint size, GLenum type, GLsizei stride, const GLvoid *ptr )
{
	gs.vsize = size;
	gs.vstride = stride ? stride : size * sizeof( float );
	gs.vptr = ptr;
}

static void APIENTRY vk_ColorPointer( GLint size, GLenum type, GLsizei stride, const GLvoid *ptr )
{
	gs.csize = size;
	gs.cstride = stride ? stride : size * sizeof( float );
	gs.cptr = ptr;
}

static void APIENTRY vk_ArrayElement( GLint i )
{
	const float	*v, *c;
	float		color[4];

	if ( !gs.vertexarray || !gs.vptr )
		return;
	v = ( const float * ) ( ( const byte * ) gs.vptr + i * gs.vstride );
	if ( gs.colorarray && gs.cptr )
	{
		c = ( const float * ) ( ( const byte * ) gs.cptr + i * gs.cstride );
		color[0] = Clamp01( c[0] );
		color[1] = Clamp01( c[1] );
		color[2] = Clamp01( c[2] );
		color[3] = gs.csize == 4 ? Clamp01( c[3] ) : 1.0f;
		// GL: the array also sets the current colour
		memcpy( gs.color, color, sizeof( color ) );
		PrimVertex( v[0], v[1], gs.vsize > 2 ? v[2] : 0, color );
	}
	else
		PrimVertex( v[0], v[1], gs.vsize > 2 ? v[2] : 0, NULL );
}

static void APIENTRY vk_LockArraysEXT( GLint first, GLsizei count )
{
}

static void APIENTRY vk_UnlockArraysEXT( void )
{
}

// ------------------------------------------------------------ state

static void SetCap( GLenum cap, qboolean on )
{
	switch ( cap )
	{
	case GL_BLEND:			gs.blend = on; break;
	case GL_ALPHA_TEST:		gs.alphatest = on; break;
	case GL_DEPTH_TEST:		gs.depthtest = on; break;
	case GL_CULL_FACE:		gs.cullface = on; break;
	case GL_SCISSOR_TEST:	gs.scissortest = on; break;
	case GL_TEXTURE_2D:		gs.tex2d[gs.activetmu] = on; break;
	case GL_CLIP_PLANE0:	gs.clipplane = on; break;
	default:				break;		// point smooth, shared palette ...
	}
}

static void APIENTRY vk_Enable( GLenum cap )
{
	SetCap( cap, true );
}

static void APIENTRY vk_Disable( GLenum cap )
{
	SetCap( cap, false );
}

static void APIENTRY vk_BlendFunc( GLenum s, GLenum d )
{
	gs.blendsrc = s;
	gs.blenddst = d;
}

static void APIENTRY vk_AlphaFunc( GLenum func, GLclampf ref )
{
	gs.alphafunc = func;
	gs.alpharef = ref;
}

static void APIENTRY vk_DepthMask( GLboolean flag )
{
	gs.depthmask = flag ? true : false;
}

static void APIENTRY vk_DepthFunc( GLenum func )
{
	gs.depthfunc = func;
}

static void APIENTRY vk_DepthRange( GLclampd n, GLclampd f )
{
	gs.depthnear = ( float ) n;
	gs.depthfar = ( float ) f;
}

static void APIENTRY vk_CullFace( GLenum mode )
{
	gs.cullmode = mode;
}

static void APIENTRY vk_PolygonMode( GLenum face, GLenum mode )
{
	gs.polymode = mode;
}

static void APIENTRY vk_ShadeModel( GLenum mode )
{
	// smooth always: flat-shaded primitives here have one colour anyway
}

static void APIENTRY vk_Viewport( GLint x, GLint y, GLsizei w, GLsizei h )
{
	gs.viewport[0] = x;
	gs.viewport[1] = y;
	gs.viewport[2] = w;
	gs.viewport[3] = h;
}

static void APIENTRY vk_Scissor( GLint x, GLint y, GLsizei w, GLsizei h )
{
	gs.scissor[0] = x;
	gs.scissor[1] = y;
	gs.scissor[2] = w;
	gs.scissor[3] = h;
}

static void APIENTRY vk_ClearColor( GLclampf r, GLclampf g, GLclampf b, GLclampf a )
{
	gs.clearcolor[0] = r;
	gs.clearcolor[1] = g;
	gs.clearcolor[2] = b;
	gs.clearcolor[3] = a;
}

static void APIENTRY vk_Clear( GLbitfield mask )
{
	VkRect2D	r;
	int			fbh = VKB_Height();

	if ( !VKB_InFrame() )
		return;
	if ( gs.scissortest )
	{
		r.offset.x = gs.scissor[0];
		r.offset.y = fbh - ( gs.scissor[1] + gs.scissor[3] );
		r.extent.width = gs.scissor[2];
		r.extent.height = gs.scissor[3];
	}
	else
	{
		r.offset.x = r.offset.y = 0;
		r.extent.width = VKB_Width();
		r.extent.height = fbh;
	}
	VKB_Clear( &r, ( mask & GL_COLOR_BUFFER_BIT ) != 0, gs.clearcolor,
		( mask & GL_DEPTH_BUFFER_BIT ) && gs.depthmask, gs.cleardepth,
		( mask & GL_STENCIL_BUFFER_BIT ) != 0, gs.clearstencil );
}

static void APIENTRY vk_DrawBuffer( GLenum mode )
{
}

static void APIENTRY vk_Finish( void )
{
	VKB_Finish();	// gl_finish: wait for the frame before this one
}

static void APIENTRY vk_PointSize( GLfloat size )
{
}

static GLenum APIENTRY vk_GetError( void )
{
	return GL_NO_ERROR;
}

// ------------------------------------------------------------ matrices

static void APIENTRY vk_MatrixMode( GLenum mode )
{
	gs.matrixmode = mode;
}

static void APIENTRY vk_LoadIdentity( void )
{
	M_Identity( M_Current() );
}

static void APIENTRY vk_LoadMatrixf( const GLfloat *m )
{
	memcpy( M_Current(), m, sizeof( float ) * 16 );
}

static void APIENTRY vk_PushMatrix( void )
{
	if ( gs.matrixmode == GL_PROJECTION )
	{
		if ( gs.projdepth + 1 < MAX_PROJECTION )
		{
			memcpy( gs.projection[gs.projdepth+1], gs.projection[gs.projdepth], sizeof( float ) * 16 );
			gs.projdepth++;
		}
	}
	else if ( gs.mvdepth + 1 < MAX_MODELVIEW )
	{
		memcpy( gs.modelview[gs.mvdepth+1], gs.modelview[gs.mvdepth], sizeof( float ) * 16 );
		gs.mvdepth++;
	}
}

static void APIENTRY vk_PopMatrix( void )
{
	if ( gs.matrixmode == GL_PROJECTION )
	{
		if ( gs.projdepth > 0 )
			gs.projdepth--;
	}
	else if ( gs.mvdepth > 0 )
		gs.mvdepth--;
}

static void APIENTRY vk_Translatef( GLfloat x, GLfloat y, GLfloat z )
{
	float m[16];

	M_Identity( m );
	m[12] = x;
	m[13] = y;
	m[14] = z;
	M_MultCurrent( m );
}

static void APIENTRY vk_Scalef( GLfloat x, GLfloat y, GLfloat z )
{
	float m[16];

	M_Identity( m );
	m[0] = x;
	m[5] = y;
	m[10] = z;
	M_MultCurrent( m );
}

static void APIENTRY vk_Rotatef( GLfloat angle, GLfloat x, GLfloat y, GLfloat z )
{
	float	m[16], len, c, s, t;

	len = sqrt( x*x + y*y + z*z );
	if ( len == 0 )
		return;
	x /= len;
	y /= len;
	z /= len;
	c = cos( angle * M_PI / 180.0 );
	s = sin( angle * M_PI / 180.0 );
	t = 1 - c;

	M_Identity( m );
	m[0] = x*x*t + c;	m[4] = x*y*t - z*s;	m[8] = x*z*t + y*s;
	m[1] = y*x*t + z*s;	m[5] = y*y*t + c;	m[9] = y*z*t - x*s;
	m[2] = x*z*t - y*s;	m[6] = y*z*t + x*s;	m[10] = z*z*t + c;
	M_MultCurrent( m );
}

static void APIENTRY vk_Ortho( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f )
{
	float m[16];

	M_Identity( m );
	m[0] = ( float ) ( 2 / ( r - l ) );
	m[5] = ( float ) ( 2 / ( t - b ) );
	m[10] = ( float ) ( -2 / ( f - n ) );
	m[12] = ( float ) ( -( r + l ) / ( r - l ) );
	m[13] = ( float ) ( -( t + b ) / ( t - b ) );
	m[14] = ( float ) ( -( f + n ) / ( f - n ) );
	M_MultCurrent( m );
}

static void APIENTRY vk_Frustum( GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f )
{
	float m[16];

	memset( m, 0, sizeof( m ) );
	m[0] = ( float ) ( 2 * n / ( r - l ) );
	m[5] = ( float ) ( 2 * n / ( t - b ) );
	m[8] = ( float ) ( ( r + l ) / ( r - l ) );
	m[9] = ( float ) ( ( t + b ) / ( t - b ) );
	m[10] = ( float ) ( -( f + n ) / ( f - n ) );
	m[11] = -1;
	m[14] = ( float ) ( -2 * f * n / ( f - n ) );
	M_MultCurrent( m );
}

static void APIENTRY vk_GetFloatv( GLenum pname, GLfloat *params )
{
	if ( pname == GL_MODELVIEW_MATRIX )
		memcpy( params, gs.modelview[gs.mvdepth], sizeof( float ) * 16 );
	else if ( pname == GL_PROJECTION_MATRIX )
		memcpy( params, gs.projection[gs.projdepth], sizeof( float ) * 16 );
}

static void APIENTRY vk_GetIntegerv( GLenum pname, GLint *params )
{
	if ( pname == GL_MAX_TEXTURE_SIZE )
		*params = VKB_MaxTextureSize();
	else if ( pname == GL_VIEWPORT )
		memcpy( params, gs.viewport, sizeof( gs.viewport ) );
	else
		*params = 0;
}

static const GLubyte * APIENTRY vk_GetString( GLenum name )
{
	switch ( name )
	{
	case GL_VENDOR:		return ( const GLubyte * ) "Vulkan";
	case GL_RENDERER:	return ( const GLubyte * ) VKB_DeviceName();
	case GL_VERSION:	return ( const GLubyte * ) VKB_VersionString();
	case GL_EXTENSIONS:	return ( const GLubyte * ) "GL_ARB_multitexture GL_EXT_compiled_vertex_array";
	}
	return ( const GLubyte * ) "";
}

// ------------------------------------------------------------ textures

static void APIENTRY vk_SelectTextureSGIS( GLenum target )
{
	gs.activetmu = ( target == GL_TEXTURE1_SGIS || target == GL_TEXTURE1_ARB ) ? 1 : 0;
}

static void APIENTRY vk_ClientActiveTextureARB( GLenum target )
{
	// texture coordinates come from vk_MTexCoord2fSGIS by unit
}

static void APIENTRY vk_BindTexture( GLenum target, GLuint texture )
{
	gs.bound[gs.activetmu] = texture;
}

static void APIENTRY vk_TexEnvf( GLenum target, GLenum pname, GLfloat param )
{
	if ( pname == GL_TEXTURE_ENV_MODE )
		gs.texenv[gs.activetmu] = ( int ) param;
}

static void APIENTRY vk_TexParameterf( GLenum target, GLenum pname, GLfloat param )
{
	vktex_t *t = BoundTexture();

	if ( !t )
		return;
	TexDefaults( t );
	switch ( pname )
	{
	case GL_TEXTURE_MIN_FILTER:	t->min_filter = ( int ) param; break;
	case GL_TEXTURE_MAG_FILTER:	t->mag_filter = ( int ) param; break;
	case GL_TEXTURE_WRAP_S:		t->wrap_s = ( int ) param; break;
	case GL_TEXTURE_WRAP_T:		t->wrap_t = ( int ) param; break;
	}
}

static void APIENTRY vk_TexParameteri( GLenum target, GLenum pname, GLint param )
{
	vk_TexParameterf( target, pname, ( GLfloat ) param );
}

static qboolean FormatHasNoAlpha( GLint f )
{
	return f == 3 || f == GL_RGB || f == GL_R3_G3_B2 || ( f >= GL_RGB4 && f <= GL_RGB16 )
		|| f == 1 || f == GL_LUMINANCE || ( f >= GL_LUMINANCE4 && f <= GL_LUMINANCE16 );
}

// any of the formats ref_gl hands over, as RGBA8
static const byte *ToRGBA( int w, int h, GLenum format, const GLvoid *pixels )
{
	static byte	*buf;
	static int	bufsize;
	const byte	*in = pixels;
	byte		*out;
	int			i, n = w * h;

	if ( !pixels || format == GL_RGBA )
		return pixels;
	if ( n * 4 > bufsize )
	{
		bufsize = n * 4;
		buf = realloc( buf, bufsize );
	}
	out = buf;
	for ( i = 0; i < n; i++, out += 4 )
	{
		switch ( format )
		{
		case GL_RGB:
			out[0] = in[0]; out[1] = in[1]; out[2] = in[2]; out[3] = 255; in += 3;
			break;
		case GL_LUMINANCE:
			out[0] = out[1] = out[2] = in[0]; out[3] = 255; in += 1;
			break;
		case GL_ALPHA:
			out[0] = out[1] = out[2] = 255; out[3] = in[0]; in += 1;
			break;
		case GL_LUMINANCE_ALPHA:
			out[0] = out[1] = out[2] = in[0]; out[3] = in[1]; in += 2;
			break;
		default:		// GL_COLOR_INDEX: never, ref_vk offers no paletted textures
			out[0] = out[1] = out[2] = out[3] = 255;
			break;
		}
	}
	return buf;
}

static void APIENTRY vk_TexImage2D( GLenum target, GLint level, GLint internalformat, GLsizei width,
	GLsizei height, GLint border, GLenum format, GLenum type, const GLvoid *pixels )
{
	vktex_t *t = BoundTexture();

	if ( !t )
		return;
	TexDefaults( t );
	if ( level == 0 )
		t->noalpha = FormatHasNoAlpha( internalformat );
	VKB_TexImage( gs.bound[gs.activetmu], level, width, height, ToRGBA( width, height, format, pixels ) );
}

static void APIENTRY vk_TexSubImage2D( GLenum target, GLint level, GLint x, GLint y, GLsizei width,
	GLsizei height, GLenum format, GLenum type, const GLvoid *pixels )
{
	if ( !BoundTexture() )
		return;
	VKB_TexSubImage( gs.bound[gs.activetmu], level, x, y, width, height, ToRGBA( width, height, format, pixels ) );
}

static void APIENTRY vk_DeleteTextures( GLsizei n, const GLuint *textures )
{
	int i, j;

	for ( i = 0; i < n; i++ )
	{
		VKB_DeleteTexture( textures[i] );
		if ( textures[i] < VK_MAX_TEXTURES )
			memset( &vk_textures[textures[i]], 0, sizeof( vktex_t ) );
		for ( j = 0; j < 2; j++ )
			if ( gs.bound[j] == ( int ) textures[i] )
				gs.bound[j] = 0;
	}
}

static void APIENTRY vk_ClipPlane( GLenum plane, const GLdouble *equation )
{
	float	p[4], inv[16];
	int		i;

	if ( plane != GL_CLIP_PLANE0 )
		return;
	// GL keeps the plane in eye space: p * inverse(modelview at this call)
	for ( i = 0; i < 4; i++ )
		p[i] = ( float ) equation[i];
	if ( !M_Invert( gs.modelview[gs.mvdepth], inv ) )
		return;
	M_PlaneTimes( p, inv, gs.clipeye );
}

static void APIENTRY vk_CopyTexSubImage2D( GLenum target, GLint level, GLint xoffset, GLint yoffset,
	GLint x, GLint y, GLsizei width, GLsizei height )
{
	if ( level == 0 && VKB_InFrame() )
		VKB_CopyToTexture( gs.bound[gs.activetmu], xoffset, yoffset, x, y, width, height );
}

static void APIENTRY vk_ReadPixels( GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
	GLenum type, GLvoid *pixels )
{
	if ( format == GL_RGB && type == GL_UNSIGNED_BYTE )
		VKB_ReadPixels( x, y, width, height, pixels );
}

// ------------------------------------------------------------ binding

void ( APIENTRY * qglAlphaFunc )(GLenum func, GLclampf ref);
void ( APIENTRY * qglArrayElement )(GLint i);
void ( APIENTRY * qglBegin )(GLenum mode);
void ( APIENTRY * qglBindTexture )(GLenum target, GLuint texture);
void ( APIENTRY * qglBlendFunc )(GLenum sfactor, GLenum dfactor);
void ( APIENTRY * qglClear )(GLbitfield mask);
void ( APIENTRY * qglClearColor )(GLclampf red, GLclampf green, GLclampf blue, GLclampf alpha);
void ( APIENTRY * qglColor3f )(GLfloat red, GLfloat green, GLfloat blue);
void ( APIENTRY * qglColor3fv )(const GLfloat *v);
void ( APIENTRY * qglColor4f )(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
void ( APIENTRY * qglColor4fv )(const GLfloat *v);
void ( APIENTRY * qglColor4ubv )(const GLubyte *v);
void ( APIENTRY * qglColorPointer )(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer);
void ( APIENTRY * qglCullFace )(GLenum mode);
void ( APIENTRY * qglDeleteTextures )(GLsizei n, const GLuint *textures);
void ( APIENTRY * qglDepthFunc )(GLenum func);
void ( APIENTRY * qglDepthMask )(GLboolean flag);
void ( APIENTRY * qglDepthRange )(GLclampd zNear, GLclampd zFar);
void ( APIENTRY * qglDisable )(GLenum cap);
void ( APIENTRY * qglDrawBuffer )(GLenum mode);
void ( APIENTRY * qglEnable )(GLenum cap);
void ( APIENTRY * qglEnableClientState )(GLenum array);
void ( APIENTRY * qglEnd )(void);
void ( APIENTRY * qglFinish )(void);
void ( APIENTRY * qglFrustum )(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar);
GLenum ( APIENTRY * qglGetError )(void);
void ( APIENTRY * qglGetFloatv )(GLenum pname, GLfloat *params);
void ( APIENTRY * qglGetIntegerv )(GLenum pname, GLint *params);
const GLubyte * ( APIENTRY * qglGetString )(GLenum name);
void ( APIENTRY * qglLoadIdentity )(void);
void ( APIENTRY * qglLoadMatrixf )(const GLfloat *m);
void ( APIENTRY * qglMatrixMode )(GLenum mode);
void ( APIENTRY * qglOrtho )(GLdouble left, GLdouble right, GLdouble bottom, GLdouble top, GLdouble zNear, GLdouble zFar);
void ( APIENTRY * qglPointSize )(GLfloat size);
void ( APIENTRY * qglPolygonMode )(GLenum face, GLenum mode);
void ( APIENTRY * qglPopMatrix )(void);
void ( APIENTRY * qglPushMatrix )(void);
void ( APIENTRY * qglReadPixels )(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, GLvoid *pixels);
void ( APIENTRY * qglRotatef )(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);
void ( APIENTRY * qglScalef )(GLfloat x, GLfloat y, GLfloat z);
void ( APIENTRY * qglScissor )(GLint x, GLint y, GLsizei width, GLsizei height);
void ( APIENTRY * qglShadeModel )(GLenum mode);
void ( APIENTRY * qglTexCoord2f )(GLfloat s, GLfloat t);
void ( APIENTRY * qglTexCoord4f )(GLfloat s, GLfloat t, GLfloat r, GLfloat q);
void ( APIENTRY * qglClipPlane )(GLenum plane, const GLdouble *equation);
void ( APIENTRY * qglCopyTexSubImage2D )(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height);
void ( APIENTRY * qglTexEnvf )(GLenum target, GLenum pname, GLfloat param);
void ( APIENTRY * qglTexImage2D )(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const GLvoid *pixels);
void ( APIENTRY * qglTexParameterf )(GLenum target, GLenum pname, GLfloat param);
void ( APIENTRY * qglTexParameteri )(GLenum target, GLenum pname, GLint param);
void ( APIENTRY * qglTexSubImage2D )(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const GLvoid *pixels);
void ( APIENTRY * qglTranslatef )(GLfloat x, GLfloat y, GLfloat z);
void ( APIENTRY * qglVertex2f )(GLfloat x, GLfloat y);
void ( APIENTRY * qglVertex3f )(GLfloat x, GLfloat y, GLfloat z);
void ( APIENTRY * qglVertex3fv )(const GLfloat *v);
void ( APIENTRY * qglVertexPointer )(GLint size, GLenum type, GLsizei stride, const GLvoid *pointer);
void ( APIENTRY * qglViewport )(GLint x, GLint y, GLsizei width, GLsizei height);

void ( APIENTRY * qglLockArraysEXT)( int, int);
void ( APIENTRY * qglUnlockArraysEXT) ( void );
void ( APIENTRY * qglPointParameterfEXT)( GLenum param, GLfloat value );
void ( APIENTRY * qglPointParameterfvEXT)( GLenum param, const GLfloat *value );
void ( APIENTRY * qglColorTableEXT)( int, int, int, int, int, const void * );
void ( APIENTRY * qglMTexCoord2fSGIS)( GLenum, GLfloat, GLfloat );
void ( APIENTRY * qglSelectTextureSGIS)( GLenum );
void ( APIENTRY * qglActiveTextureARB)( GLenum );
void ( APIENTRY * qglClientActiveTextureARB)( GLenum );

static void ResetState( void )
{
	int i;

	memset( &gs, 0, sizeof( gs ) );
	gs.blendsrc = GL_ONE;
	gs.blenddst = GL_ZERO;
	gs.depthmask = true;
	gs.depthfunc = GL_LESS;
	gs.alphafunc = GL_ALWAYS;
	gs.cullmode = GL_BACK;
	gs.polymode = GL_FILL;
	gs.depthnear = 0;
	gs.depthfar = 1;
	gs.q0 = 1;
	gs.cleardepth = 1;
	gs.texenv[0] = gs.texenv[1] = GL_MODULATE;
	gs.matrixmode = GL_MODELVIEW;
	M_Identity( gs.modelview[0] );
	M_Identity( gs.projection[0] );
	for ( i = 0; i < 4; i++ )
		gs.color[i] = 1;
}

qboolean QGL_Init( const char *dllname )
{
	if ( !SDL_InitSubSystem( SDL_INIT_VIDEO ) )
	{
		ri.Con_Printf( PRINT_ALL, "QGL_Init: SDL video init failed: %s\n", SDL_GetError() );
		return false;
	}
	ResetState();

	qglAlphaFunc = vk_AlphaFunc;
	qglArrayElement = vk_ArrayElement;
	qglBegin = vk_Begin;
	qglBindTexture = vk_BindTexture;
	qglBlendFunc = vk_BlendFunc;
	qglClear = vk_Clear;
	qglClearColor = vk_ClearColor;
	qglColor3f = vk_Color3f;
	qglColor3fv = vk_Color3fv;
	qglColor4f = vk_Color4f;
	qglColor4fv = vk_Color4fv;
	qglColor4ubv = vk_Color4ubv;
	qglColorPointer = vk_ColorPointer;
	qglCullFace = vk_CullFace;
	qglDeleteTextures = vk_DeleteTextures;
	qglDepthFunc = vk_DepthFunc;
	qglDepthMask = vk_DepthMask;
	qglDepthRange = vk_DepthRange;
	qglDisable = vk_Disable;
	qglDrawBuffer = vk_DrawBuffer;
	qglEnable = vk_Enable;
	qglEnableClientState = vk_EnableClientState;
	qglEnd = vk_End;
	qglFinish = vk_Finish;
	qglFrustum = vk_Frustum;
	qglGetError = vk_GetError;
	qglGetFloatv = vk_GetFloatv;
	qglGetIntegerv = vk_GetIntegerv;
	qglGetString = vk_GetString;
	qglLoadIdentity = vk_LoadIdentity;
	qglLoadMatrixf = vk_LoadMatrixf;
	qglMatrixMode = vk_MatrixMode;
	qglOrtho = vk_Ortho;
	qglPointSize = vk_PointSize;
	qglPolygonMode = vk_PolygonMode;
	qglPopMatrix = vk_PopMatrix;
	qglPushMatrix = vk_PushMatrix;
	qglReadPixels = vk_ReadPixels;
	qglRotatef = vk_Rotatef;
	qglScalef = vk_Scalef;
	qglScissor = vk_Scissor;
	qglShadeModel = vk_ShadeModel;
	qglTexCoord2f = vk_TexCoord2f;
	qglTexCoord4f = vk_TexCoord4f;
	qglClipPlane = vk_ClipPlane;
	qglCopyTexSubImage2D = vk_CopyTexSubImage2D;
	qglTexEnvf = vk_TexEnvf;
	qglTexImage2D = vk_TexImage2D;
	qglTexParameterf = vk_TexParameterf;
	qglTexParameteri = vk_TexParameteri;
	qglTexSubImage2D = vk_TexSubImage2D;
	qglTranslatef = vk_Translatef;
	qglVertex2f = vk_Vertex2f;
	qglVertex3f = vk_Vertex3f;
	qglVertex3fv = vk_Vertex3fv;
	qglVertexPointer = vk_VertexPointer;
	qglViewport = vk_Viewport;

	// extensions: R_Init asks for these through GLimp_GetProcAddress
	qglLockArraysEXT = NULL;
	qglUnlockArraysEXT = NULL;
	qglPointParameterfEXT = NULL;
	qglPointParameterfvEXT = NULL;
	qglColorTableEXT = NULL;
	qglMTexCoord2fSGIS = NULL;
	qglSelectTextureSGIS = NULL;
	qglActiveTextureARB = NULL;
	qglClientActiveTextureARB = NULL;
	return true;
}

void QGL_Shutdown( void )
{
	free( prim_verts );
	free( prim_indexes );
	prim_verts = NULL;
	prim_indexes = NULL;
	prim_num = prim_max = prim_maxindexes = 0;
}

void *GLimp_GetProcAddress( const char *name )
{
	if ( !strcmp( name, "glMTexCoord2fSGIS" ) || !strcmp( name, "glMultiTexCoord2fARB" ) )
		return ( void * ) vk_MTexCoord2fSGIS;
	if ( !strcmp( name, "glSelectTextureSGIS" ) || !strcmp( name, "glActiveTextureARB" ) )
		return ( void * ) vk_SelectTextureSGIS;
	if ( !strcmp( name, "glClientActiveTextureARB" ) )
		return ( void * ) vk_ClientActiveTextureARB;
	if ( !strcmp( name, "glLockArraysEXT" ) )
		return ( void * ) vk_LockArraysEXT;
	if ( !strcmp( name, "glUnlockArraysEXT" ) )
		return ( void * ) vk_UnlockArraysEXT;
	return NULL;
}

void GLimp_EnableLogging( qboolean enable )
{
}

void GLimp_LogNewFrame( void )
{
}
