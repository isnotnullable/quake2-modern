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

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
// d_polyset.c: routines for drawing sets of polygons sharing the same
// texture (used for Alias models)

#include "r_local.h"

int	rand1k[] = {
#include "rand1k.h"
};

#define MASK_1K	0x3FF

int		rand1k_index = 0;

// TODO: put in span spilling to shrink list size
// !!! if this is changed, it must be changed in d_polysa.s too !!!
#define DPS_MAXSPANS			MAXHEIGHT+1	
									// 1 extra for spanpackage that marks end

// !!! if this is changed, it must be changed in asm_draw.h too !!!
typedef struct {
	void			*pdest;
	short			*pz;
	int				count;
	byte			*ptex;
	int				sfrac, tfrac, light, zi;
} spanpackage_t;

typedef struct {
	int		isflattop;
	int		numleftedges;
	int		*pleftedgevert0;
	int		*pleftedgevert1;
	int		*pleftedgevert2;
	int		numrightedges;
	int		*prightedgevert0;
	int		*prightedgevert1;
	int		*prightedgevert2;
} edgetable;

aliastriangleparms_t aliastriangleparms;

int	r_p0[6], r_p1[6], r_p2[6];

byte		*d_pcolormap;

int			d_aflatcolor;
int			d_xdenom;

edgetable	*pedgetable;

edgetable	edgetables[12] = {
	{0, 1, r_p0, r_p2, NULL, 2, r_p0, r_p1, r_p2 },
	{0, 2, r_p1, r_p0, r_p2,   1, r_p1, r_p2, NULL},
	{1, 1, r_p0, r_p2, NULL, 1, r_p1, r_p2, NULL},
	{0, 1, r_p1, r_p0, NULL, 2, r_p1, r_p2, r_p0 },
	{0, 2, r_p0, r_p2, r_p1,   1, r_p0, r_p1, NULL},
	{0, 1, r_p2, r_p1, NULL, 1, r_p2, r_p0, NULL},
	{0, 1, r_p2, r_p1, NULL, 2, r_p2, r_p0, r_p1 },
	{0, 2, r_p2, r_p1, r_p0,   1, r_p2, r_p0, NULL},
	{0, 1, r_p1, r_p0, NULL, 1, r_p1, r_p2, NULL},
	{1, 1, r_p2, r_p1, NULL, 1, r_p0, r_p1, NULL},
	{1, 1, r_p1, r_p0, NULL, 1, r_p2, r_p0, NULL},
	{0, 1, r_p0, r_p2, NULL, 1, r_p0, r_p1, NULL},
};

// FIXME: some of these can become statics
int				a_sstepxfrac, a_tstepxfrac, r_lstepx, a_ststepxwhole;
int				r_sstepx, r_tstepx, r_lstepy, r_sstepy, r_tstepy;
int				r_zistepx, r_zistepy;
int				d_aspancount, d_countextrastep;

spanpackage_t			*a_spans;
spanpackage_t			*d_pedgespanpackage;
static int				ystart;
byte					*d_pdest, *d_ptex;
short					*d_pz;
int						d_sfrac, d_tfrac, d_light, d_zi;
int						d_ptexextrastep, d_sfracextrastep;
int						d_tfracextrastep, d_lightextrastep, d_pdestextrastep;
int						d_lightbasestep, d_pdestbasestep, d_ptexbasestep;
int						d_sfracbasestep, d_tfracbasestep;
int						d_ziextrastep, d_zibasestep;
int						d_pzextrastep, d_pzbasestep;

typedef struct {
	int		quotient;
	int		remainder;
} adivtab_t;

static adivtab_t	adivtab[32*32] = {
#include "adivtab.h"
};

byte	*skintable[MAX_LBM_HEIGHT];
int		skinwidth;
byte	*skinstart;

void	(*d_pdrawspans)(spanpackage_t *pspanpackage);

void R_PolysetDrawSpans8_33 (spanpackage_t *pspanpackage);
void R_PolysetDrawSpans8_66 (spanpackage_t *pspanpackage);
void R_PolysetDrawSpans8_Opaque (spanpackage_t *pspanpackage);
#if !id386
static qboolean R_AliasBlendQueued (spanpackage_t *pspanpackage, int blend);
#endif

void R_PolysetDrawThreshSpans8 (spanpackage_t *pspanpackage);
void R_PolysetCalcGradients (int skinwidth);
void R_DrawNonSubdiv (void);
void R_PolysetSetEdgeTable (void);
void R_RasterizeAliasPolySmooth (void);
void R_PolysetScanLeftEdge(int height);
void R_PolysetScanLeftEdge_C(int height);

// ======================
// PGM
// 64 65 66 67 68 69 70 71   72 73 74 75 76 77 78 79
byte iractive = 0;
byte irtable[256] = { 79, 78, 77, 76, 75, 74, 73, 72,		// black/white
					  71, 70, 69, 68, 67, 66, 65, 64,
					  64, 65, 66, 67, 68, 69, 70, 71,		// dark taupe
					  72, 73, 74, 75, 76, 77, 78, 79,

					  64, 65, 66, 67, 68, 69, 70, 71,		// slate grey
					  72, 73, 74, 75, 76, 77, 78, 79,
					  208, 208, 208, 208, 208, 208, 208, 208,	// unused?'
					  64, 66, 68, 70, 72, 74, 76, 78,		// dark yellow
					  
					  64, 65, 66, 67, 68, 69, 70, 71,		// dark red
					  72, 73, 74, 75, 76, 77, 78, 79,
					  64, 65, 66, 67, 68, 69, 70, 71,		// grey/tan
					  72, 73, 74, 75, 76, 77, 78, 79,

					  64, 66, 68, 70, 72, 74, 76, 78,		// chocolate
					  68, 67, 66, 65, 64, 65, 66, 67,		// mauve / teal
					  68, 69, 70, 71, 72, 73, 74, 75,
					  76, 76, 77, 77, 78, 78, 79, 79,		

					  64, 65, 66, 67, 68, 69, 70, 71,		// more mauve
					  72, 73, 74, 75, 76, 77, 78, 79,
					  64, 65, 66, 67, 68, 69, 70, 71,		// olive
					  72, 73, 74, 75, 76, 77, 78, 79,

					  64, 65, 66, 67, 68, 69, 70, 71,		// maroon
					  72, 73, 74, 75, 76, 77, 78, 79,
					  64, 65, 66, 67, 68, 69, 70, 71,		// sky blue
					  72, 73, 74, 75, 76, 77, 78, 79,
					  
					  64, 65, 66, 67, 68, 69, 70, 71,		// olive again
					  72, 73, 74, 75, 76, 77, 78, 79,
					  64, 65, 66, 67, 68, 69, 70, 71,		// nuclear green
					  64, 65, 66, 67, 68, 69, 70, 71,		// bright yellow

					  64, 65, 66, 67, 68, 69, 70, 71,		// fire colors
					  72, 73, 74, 75, 76, 77, 78, 79,
					  208, 208, 64, 64, 70, 71, 72, 64,		// mishmash1
					  66, 68, 70, 64, 65, 66, 67, 68};		// mishmash2
// PGM
// ======================

/*
================
R_PolysetUpdateTables
================
*/
void R_PolysetUpdateTables (void)
{
	int		i;
	byte	*s;
	
	if (r_affinetridesc.skinwidth != skinwidth ||
		r_affinetridesc.pskin != skinstart)
	{
		skinwidth = r_affinetridesc.skinwidth;
		skinstart = r_affinetridesc.pskin;
		s = skinstart;
		for (i=0 ; i<MAX_LBM_HEIGHT ; i++, s+=skinwidth)
			skintable[i] = s;
	}
}


/*
================
R_DrawTriangle
================
*/
#if !id386
static qboolean R_AliasQueueTri (void);
#endif

void R_DrawTriangle( void )
{
	spanpackage_t spans[DPS_MAXSPANS];

	int dv1_ab, dv0_ac;
	int dv0_ab, dv1_ac;

	/*
	d_xdenom = ( aliastriangleparms.a->v[1] - aliastriangleparms.b->v[1] ) * ( aliastriangleparms.a->v[0] - aliastriangleparms.c->v[0] ) -
			   ( aliastriangleparms.a->v[0] - aliastriangleparms.b->v[0] ) * ( aliastriangleparms.a->v[1] - aliastriangleparms.c->v[1] );
	*/

	dv0_ab = aliastriangleparms.a->u - aliastriangleparms.b->u;
	dv1_ab = aliastriangleparms.a->v - aliastriangleparms.b->v;

	if ( !( dv0_ab | dv1_ab ) )
		return;

	dv0_ac = aliastriangleparms.a->u - aliastriangleparms.c->u;
	dv1_ac = aliastriangleparms.a->v - aliastriangleparms.c->v;

	if ( !( dv0_ac | dv1_ac ) )
		return;

	d_xdenom = ( dv0_ac * dv1_ab ) - ( dv0_ab * dv1_ac );

	if ( d_xdenom < 0 )
	{
#if !id386
		if (R_AliasQueueTri ())
			return;
#endif
		a_spans = spans;

		r_p0[0] = aliastriangleparms.a->u;		// u
		r_p0[1] = aliastriangleparms.a->v;		// v
		r_p0[2] = aliastriangleparms.a->s;		// s
		r_p0[3] = aliastriangleparms.a->t;		// t
		r_p0[4] = aliastriangleparms.a->l;		// light
		r_p0[5] = aliastriangleparms.a->zi;		// iz

		r_p1[0] = aliastriangleparms.b->u;
		r_p1[1] = aliastriangleparms.b->v;
		r_p1[2] = aliastriangleparms.b->s;
		r_p1[3] = aliastriangleparms.b->t;
		r_p1[4] = aliastriangleparms.b->l;
		r_p1[5] = aliastriangleparms.b->zi;

		r_p2[0] = aliastriangleparms.c->u;
		r_p2[1] = aliastriangleparms.c->v;
		r_p2[2] = aliastriangleparms.c->s;
		r_p2[3] = aliastriangleparms.c->t;
		r_p2[4] = aliastriangleparms.c->l;
		r_p2[5] = aliastriangleparms.c->zi;

		R_PolysetSetEdgeTable ();
		R_RasterizeAliasPolySmooth ();
	}
}


/*
===================
R_PolysetScanLeftEdge_C
====================
*/
void R_PolysetScanLeftEdge_C(int height)
{
	do
	{
		d_pedgespanpackage->pdest = d_pdest;
		d_pedgespanpackage->pz = d_pz;
		d_pedgespanpackage->count = d_aspancount;
		d_pedgespanpackage->ptex = d_ptex;

		d_pedgespanpackage->sfrac = d_sfrac;
		d_pedgespanpackage->tfrac = d_tfrac;

	// FIXME: need to clamp l, s, t, at both ends?
		d_pedgespanpackage->light = d_light;
		d_pedgespanpackage->zi = d_zi;

		d_pedgespanpackage++;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_pdest += d_pdestextrastep;
			d_pz += d_pzextrastep;
			d_aspancount += d_countextrastep;
			d_ptex += d_ptexextrastep;
			d_sfrac += d_sfracextrastep;
			d_ptex += d_sfrac >> 16;

			d_sfrac &= 0xFFFF;
			d_tfrac += d_tfracextrastep;
			if (d_tfrac & 0x10000)
			{
				d_ptex += r_affinetridesc.skinwidth;
				d_tfrac &= 0xFFFF;
			}
			d_light += d_lightextrastep;
			d_zi += d_ziextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_pdest += d_pdestbasestep;
			d_pz += d_pzbasestep;
			d_aspancount += ubasestep;
			d_ptex += d_ptexbasestep;
			d_sfrac += d_sfracbasestep;
			d_ptex += d_sfrac >> 16;
			d_sfrac &= 0xFFFF;
			d_tfrac += d_tfracbasestep;
			if (d_tfrac & 0x10000)
			{
				d_ptex += r_affinetridesc.skinwidth;
				d_tfrac &= 0xFFFF;
			}
			d_light += d_lightbasestep;
			d_zi += d_zibasestep;
		}
	} while (--height);
}

/*
===================
FloorDivMod

Returns mathematically correct (floor-based) quotient and remainder for
numer and denom, both of which should contain no fractional part. The
quotient must fit in 32 bits.
FIXME: GET RID OF THIS! (FloorDivMod)
====================
*/
void FloorDivMod (float numer, float denom, int *quotient,
		int *rem)
{
	int		q, r;
	float	x;

	if (numer >= 0.0)
	{

		x = floor(numer / denom);
		q = (int)x;
		r = (int)floor(numer - (x * denom));
	}
	else
	{
	//
	// perform operations with positive values, and fix mod to make floor-based
	//
		x = floor(-numer / denom);
		q = -(int)x;
		r = (int)floor(-numer - (x * denom));
		if (r != 0)
		{
			q--;
			r = (int)denom - r;
		}
	}

	*quotient = q;
	*rem = r;
}


/*
===================
R_PolysetSetUpForLineScan
====================
*/
void R_PolysetSetUpForLineScan(fixed8_t startvertu, fixed8_t startvertv,
		fixed8_t endvertu, fixed8_t endvertv)
{
	float		dm, dn;
	int			tm, tn;
	adivtab_t	*ptemp;

// TODO: implement x86 version

	errorterm = -1;

	tm = endvertu - startvertu;
	tn = endvertv - startvertv;

	if (((tm <= 16) && (tm >= -15)) &&
		((tn <= 16) && (tn >= -15)))
	{
		ptemp = &adivtab[((tm+15) << 5) + (tn+15)];
		ubasestep = ptemp->quotient;
		erroradjustup = ptemp->remainder;
		erroradjustdown = tn;
	}
	else
	{
		dm = tm;
		dn = tn;

		FloorDivMod (dm, dn, &ubasestep, &erroradjustup);

		erroradjustdown = dn;
	}
}



/*
================
R_PolysetCalcGradients
================
*/
#if id386 && !defined __linux__
void R_PolysetCalcGradients( int skinwidth )
{
	static float xstepdenominv, ystepdenominv, t0, t1;
	static float p01_minus_p21, p11_minus_p21, p00_minus_p20, p10_minus_p20;
	static float one = 1.0F, negative_one = -1.0F;
	static unsigned long t0_int, t1_int;

	extern unsigned long fpu_sp24_ceil_cw, fpu_ceil_cw, fpu_chop_cw;

	/*
	p00_minus_p20 = r_p0[0] - r_p2[0];
	p01_minus_p21 = r_p0[1] - r_p2[1];
	p10_minus_p20 = r_p1[0] - r_p2[0];
	p11_minus_p21 = r_p1[1] - r_p2[1];
	*/

	__asm mov eax, dword ptr [r_p0+0]
	__asm mov ebx, dword ptr [r_p0+4]
	__asm sub eax, dword ptr [r_p2+0]
	__asm sub ebx, dword ptr [r_p2+4]
	__asm mov p00_minus_p20, eax
	__asm mov p01_minus_p21, ebx
	__asm fild dword ptr p00_minus_p20
	__asm fild dword ptr p01_minus_p21
	__asm mov eax, dword ptr [r_p1+0]
	__asm mov ebx, dword ptr [r_p1+4]
	__asm sub eax, dword ptr [r_p2+0]
	__asm sub ebx, dword ptr [r_p2+4]
	__asm fstp p01_minus_p21
	__asm fstp p00_minus_p20
	__asm mov p10_minus_p20, eax
	__asm mov p11_minus_p21, ebx
	__asm fild dword ptr p10_minus_p20
	__asm fild dword ptr p11_minus_p21
	__asm fstp p11_minus_p21
	__asm fstp p10_minus_p20

	/*
	xstepdenominv = 1.0 / (float)d_xdenom;

	ystepdenominv = -xstepdenominv;
	*/

	/*
	** put FPU in single precision ceil mode
	*/
	__asm fldcw word ptr [fpu_sp24_ceil_cw]
//	__asm fldcw word ptr [fpu_ceil_cw]

	__asm fild  dword ptr d_xdenom    ; d_xdenom
	__asm fdivr one                   ; 1 / d_xdenom
	__asm fst   xstepdenominv         ; 
	__asm fmul  negative_one          ; -( 1 / d_xdenom )

// ceil () for light so positive steps are exaggerated, negative steps
// diminished,  pushing us away from underflow toward overflow. Underflow is
// very visible, overflow is very unlikely, because of ambient lighting
	/*
	t0 = r_p0[4] - r_p2[4];
	t1 = r_p1[4] - r_p2[4];
	r_lstepx = (int)
			ceil((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	r_lstepy = (int)
			ceil((t1 * p00_minus_p20 - t0 * p10_minus_p20) * ystepdenominv);
	*/
	__asm mov   eax, dword ptr [r_p0+16]
	__asm mov   ebx, dword ptr [r_p1+16]
	__asm sub   eax, dword ptr [r_p2+16]
	__asm sub   ebx, dword ptr [r_p2+16]

	__asm fstp  ystepdenominv       ; (empty)

	__asm mov   t0_int, eax
	__asm mov   t1_int, ebx
	__asm fild  t0_int              ; t0
	__asm fild  t1_int              ; t1 | t0
	__asm fxch  st(1)               ; t0 | t1
	__asm fstp  t0                  ; t1
	__asm fst   t1                  ; t1
	__asm fmul  p01_minus_p21       ; t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p01_minus_p21
	__asm fmul  p11_minus_p21       ; t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t1                  ; t1 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p00_minus_p20       ; t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p10_minus_p20       ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fxch  st(2)               ; t0 * p11_minus_p21 | t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21
	__asm fsubp st(3), st           ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fsubrp st(1), st          ; t1 * p00_minus_p20 - t0 * p10_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fxch  st(1)               ; t1 * p01_minus_p21 - t0 * p11_minus_p21 | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fmul  xstepdenominv       ; r_lstepx | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fxch  st(1)
	__asm fmul  ystepdenominv       ; r_lstepy | r_lstepx
	__asm fxch  st(1)               ; r_lstepx | r_lstepy
	__asm fistp dword ptr [r_lstepx]
	__asm fistp dword ptr [r_lstepy]

	/*
	** put FPU back into extended precision chop mode
	*/
	__asm fldcw word ptr [fpu_chop_cw]

	/*
	t0 = r_p0[2] - r_p2[2];
	t1 = r_p1[2] - r_p2[2];
	r_sstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_sstepy = (int)((t1 * p00_minus_p20 - t0* p10_minus_p20) *
			ystepdenominv);
	*/
	__asm mov eax, dword ptr [r_p0+8]
	__asm mov ebx, dword ptr [r_p1+8]
	__asm sub eax, dword ptr [r_p2+8]
	__asm sub ebx, dword ptr [r_p2+8]
	__asm mov   t0_int, eax
	__asm mov   t1_int, ebx
	__asm fild  t0_int              ; t0
	__asm fild  t1_int              ; t1 | t0
	__asm fxch  st(1)               ; t0 | t1
	__asm fstp  t0                  ; t1
	__asm fst   t1                  ; (empty)

	__asm fmul  p01_minus_p21       ; t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p01_minus_p21
	__asm fmul  p11_minus_p21       ; t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t1                  ; t1 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p00_minus_p20       ; t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p10_minus_p20       ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fxch  st(2)               ; t0 * p11_minus_p21 | t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21
	__asm fsubp st(3), st           ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fsubrp st(1), st           ; t1 * p00_minus_p20 - t0 * p10_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fxch  st(1)               ; t1 * p01_minus_p21 - t0 * p11_minus_p21 | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fmul  xstepdenominv       ; r_lstepx | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fxch  st(1)
	__asm fmul  ystepdenominv       ; r_lstepy | r_lstepx
	__asm fxch  st(1)               ; r_lstepx | r_lstepy
	__asm fistp dword ptr [r_sstepx]
	__asm fistp dword ptr [r_sstepy]

	/*
	t0 = r_p0[3] - r_p2[3];
	t1 = r_p1[3] - r_p2[3];
	r_tstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_tstepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) *
			ystepdenominv);
	*/
	__asm mov eax, dword ptr [r_p0+12]
	__asm mov ebx, dword ptr [r_p1+12]
	__asm sub eax, dword ptr [r_p2+12]
	__asm sub ebx, dword ptr [r_p2+12]

	__asm mov   t0_int, eax
	__asm mov   t1_int, ebx
	__asm fild  t0_int              ; t0
	__asm fild  t1_int              ; t1 | t0
	__asm fxch  st(1)               ; t0 | t1
	__asm fstp  t0                  ; t1
	__asm fst   t1                  ; (empty)

	__asm fmul  p01_minus_p21       ; t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p01_minus_p21
	__asm fmul  p11_minus_p21       ; t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t1                  ; t1 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p00_minus_p20       ; t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p10_minus_p20       ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fxch  st(2)               ; t0 * p11_minus_p21 | t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21
	__asm fsubp st(3), st           ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fsubrp st(1), st           ; t1 * p00_minus_p20 - t0 * p10_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fxch  st(1)               ; t1 * p01_minus_p21 - t0 * p11_minus_p21 | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fmul  xstepdenominv       ; r_lstepx | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fxch  st(1)
	__asm fmul  ystepdenominv       ; r_lstepy | r_lstepx
	__asm fxch  st(1)               ; r_lstepx | r_lstepy
	__asm fistp dword ptr [r_tstepx]
	__asm fistp dword ptr [r_tstepy]

	/*
	t0 = r_p0[5] - r_p2[5];
	t1 = r_p1[5] - r_p2[5];
	r_zistepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_zistepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) *
			ystepdenominv);
	*/
	__asm mov eax, dword ptr [r_p0+20]
	__asm mov ebx, dword ptr [r_p1+20]
	__asm sub eax, dword ptr [r_p2+20]
	__asm sub ebx, dword ptr [r_p2+20]

	__asm mov   t0_int, eax
	__asm mov   t1_int, ebx
	__asm fild  t0_int              ; t0
	__asm fild  t1_int              ; t1 | t0
	__asm fxch  st(1)               ; t0 | t1
	__asm fstp  t0                  ; t1
	__asm fst   t1                  ; (empty)

	__asm fmul  p01_minus_p21       ; t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p01_minus_p21
	__asm fmul  p11_minus_p21       ; t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t1                  ; t1 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p00_minus_p20       ; t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fld   t0                  ; t0 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fmul  p10_minus_p20       ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t0 * p11_minus_p21 | t1 * p01_minus_p21
	__asm fxch  st(2)               ; t0 * p11_minus_p21 | t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21
	__asm fsubp st(3), st           ; t0 * p10_minus_p20 | t1 * p00_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fsubrp st(1), st           ; t1 * p00_minus_p20 - t0 * p10_minus_p20 | t1 * p01_minus_p21 - t0 * p11_minus_p21
	__asm fxch  st(1)               ; t1 * p01_minus_p21 - t0 * p11_minus_p21 | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fmul  xstepdenominv       ; r_lstepx | t1 * p00_minus_p20 - t0 * p10_minus_p20
	__asm fxch  st(1)
	__asm fmul  ystepdenominv       ; r_lstepy | r_lstepx
	__asm fxch  st(1)               ; r_lstepx | r_lstepy
	__asm fistp dword ptr [r_zistepx]
	__asm fistp dword ptr [r_zistepy]

	/*
#if	id386ALIAS
	a_sstepxfrac = r_sstepx << 16;
	a_tstepxfrac = r_tstepx << 16;
#else
	a_sstepxfrac = r_sstepx & 0xFFFF;
	a_tstepxfrac = r_tstepx & 0xFFFF;
#endif
	*/
	__asm mov eax, d_pdrawspans
	__asm cmp eax, offset R_PolysetDrawSpans8_Opaque
	__asm mov eax, r_sstepx
	__asm mov ebx, r_tstepx
	__asm jne translucent
//#if id386ALIAS
	__asm shl eax, 16
	__asm shl ebx, 16
	__asm jmp done_with_steps
//#else
translucent:
	__asm and eax, 0ffffh
	__asm and ebx, 0ffffh
//#endif
done_with_steps:
	__asm mov a_sstepxfrac, eax
	__asm mov a_tstepxfrac, ebx

	/*
	a_ststepxwhole = skinwidth * (r_tstepx >> 16) + (r_sstepx >> 16);
	*/
	__asm mov ebx, r_tstepx
	__asm mov ecx, r_sstepx
	__asm sar ebx, 16
	__asm mov eax, skinwidth
	__asm mul ebx
	__asm sar ecx, 16
	__asm add eax, ecx
	__asm mov a_ststepxwhole, eax
}
#else
void R_PolysetCalcGradients (int skinwidth)
{
	float	xstepdenominv, ystepdenominv, t0, t1;
	float	p01_minus_p21, p11_minus_p21, p00_minus_p20, p10_minus_p20;

	p00_minus_p20 = r_p0[0] - r_p2[0];
	p01_minus_p21 = r_p0[1] - r_p2[1];
	p10_minus_p20 = r_p1[0] - r_p2[0];
	p11_minus_p21 = r_p1[1] - r_p2[1];

	xstepdenominv = 1.0 / (float)d_xdenom;

	ystepdenominv = -xstepdenominv;

// ceil () for light so positive steps are exaggerated, negative steps
// diminished,  pushing us away from underflow toward overflow. Underflow is
// very visible, overflow is very unlikely, because of ambient lighting
	t0 = r_p0[4] - r_p2[4];
	t1 = r_p1[4] - r_p2[4];
	r_lstepx = (int)
			ceil((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	r_lstepy = (int)
			ceil((t1 * p00_minus_p20 - t0 * p10_minus_p20) * ystepdenominv);

	t0 = r_p0[2] - r_p2[2];
	t1 = r_p1[2] - r_p2[2];
	r_sstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_sstepy = (int)((t1 * p00_minus_p20 - t0* p10_minus_p20) *
			ystepdenominv);

	t0 = r_p0[3] - r_p2[3];
	t1 = r_p1[3] - r_p2[3];
	r_tstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_tstepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) *
			ystepdenominv);

	t0 = r_p0[5] - r_p2[5];
	t1 = r_p1[5] - r_p2[5];
	r_zistepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) *
			xstepdenominv);
	r_zistepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) *
			ystepdenominv);

//#if	id386ALIAS
#if id386
	if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
	{
		a_sstepxfrac = r_sstepx << 16;
		a_tstepxfrac = r_tstepx << 16;
	}
	else
#endif
	{
//#else
		a_sstepxfrac = r_sstepx & 0xFFFF;
		a_tstepxfrac = r_tstepx & 0xFFFF;
	}
//#endif

	a_ststepxwhole = skinwidth * (r_tstepx >> 16) + (r_sstepx >> 16);
}
#endif

/*
================
R_PolysetDrawThreshSpans8

Random fizzle fade rasterizer
================
*/
void R_PolysetDrawThreshSpans8 (spanpackage_t *pspanpackage)
{
	R_FlushAliasJobs ();	// keep the order of writes with the queued opaque spans
	int		lcount;
	byte	*lpdest;
	byte	*lptex;
	int		lsfrac, ltfrac;
	int		llight;
	int		lzi;
	short	*lpz;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount)
		{
			lpdest = pspanpackage->pdest;
			lptex = pspanpackage->ptex;
			lpz = pspanpackage->pz;
			lsfrac = pspanpackage->sfrac;
			ltfrac = pspanpackage->tfrac;
			llight = pspanpackage->light;
			lzi = pspanpackage->zi;

			do
			{
				if ((lzi >> 16) >= *lpz)
				{
					rand1k_index = (rand1k_index + 1) & MASK_1K;

					if (rand1k[rand1k_index] <= r_affinetridesc.vis_thresh)
					{
						*lpdest = ((byte *)vid.colormap)[*lptex + (llight & 0xFF00)];
						*lpz = lzi >> 16;
					}
				}

				lpdest++;
				lzi += r_zistepx;
				lpz++;
				llight += r_lstepx;
				lptex += a_ststepxwhole;
				lsfrac += a_sstepxfrac;
				lptex += lsfrac >> 16;
				lsfrac &= 0xFFFF;
				ltfrac += a_tstepxfrac;
				if (ltfrac & 0x10000)
				{
					lptex += r_affinetridesc.skinwidth;
					ltfrac &= 0xFFFF;
				}
			} while (--lcount);
		}

		pspanpackage++;
	} while (pspanpackage->count != -999999);
}



/*
================
R_AliasTCColor

True-colour lit, bilinear skin sample for the translucent model drawers
(the opaque drawer has its own copy in R_AliasSpans_S).
================
*/
static unsigned R_AliasTCColor (const byte *lptex, int lsfrac, int ltfrac, int llight)
{
	const unsigned	*skin32 = r_aliasskin32;
	const int		skinwidth = r_affinetridesc.skinwidth;
	const int		skinlast = r_affinetridesc.skinwidth * r_affinetridesc.skinheight - 1;
	int				i0 = lptex - (const byte *)r_affinetridesc.pskin, i1, i2, i3, fac;
	unsigned		c, r8, g8, b8, alpha;

	if ((unsigned)i0 > (unsigned)skinlast)
		i0 = i0 < 0 ? 0 : skinlast;
	i1 = i0 + 1 > skinlast ? skinlast : i0 + 1;
	i2 = i0 + skinwidth > skinlast ? skinlast : i0 + skinwidth;
	i3 = i2 + 1 > skinlast ? skinlast : i2 + 1;
	{
		// transparent texels (index 255, alpha 0) are left out, as GL's
		// blended skins do, so smoke and similar effects have no square edge
		const unsigned	t[4] = { skin32[i0], skin32[i1], skin32[i2], skin32[i3] };
		const int		fx = (lsfrac >> 8) & 0xFF, fy = (ltfrac >> 8) & 0xFF;
		const int		w[4] = { (256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy };
		unsigned		r = 0, g = 0, b = 0, sum = 0;
		int				k;
		for (k=0 ; k<4 ; k++)
		{
			int wk;
			if (!(t[k] >> 24))
				continue;
			wk = w[k] >> 8;
			r += ((t[k] >> 16) & 0xFF) * wk;
			g += ((t[k] >> 8) & 0xFF) * wk;
			b += (t[k] & 0xFF) * wk;
			sum += wk;
		}
		if (!sum)
			return 0;		// alpha 0: fully transparent here
		c = (((r + sum/2) / sum) << 16) | (((g + sum/2) / sum) << 8) | ((b + sum/2) / sum);
		alpha = sum > 255 ? 255 : sum;
	}
	if (tc_wallfb[*lptex])
	{
		r8 = (c >> 16) & 0xFF;
		g8 = (c >> 8) & 0xFF;
		b8 = c & 0xFF;
	}
	else
	{
		fac = tc_fac[(llight >> 4) & 1023];
		r8 = (((c >> 16) & 0xFF) * TC_LCAP ((fac * r_aliastint[0]) >> 8) + 128) >> 8;	if (r8 > 255) r8 = 255;
		g8 = (((c >> 8) & 0xFF) * TC_LCAP ((fac * r_aliastint[1]) >> 8) + 128) >> 8;	if (g8 > 255) g8 = 255;
		b8 = ((c & 0xFF) * TC_LCAP ((fac * r_aliastint[2]) >> 8) + 128) >> 8;			if (b8 > 255) b8 = 255;
	}
	return (alpha << 24) | (r8 << 16) | (g8 << 8) | b8;
}

/*
================
R_PolysetDrawSpans8
================
*/
void R_PolysetDrawSpans8_33( spanpackage_t *pspanpackage)
{
#if !id386
	if (R_AliasBlendQueued (pspanpackage, 33))
		return;
#endif
	R_FlushAliasJobs ();	// keep the order of writes with the queued opaque spans
	int		lcount;
	byte	*lpdest;
	byte	*lptex;
	int		lsfrac, ltfrac;
	int		llight;
	int		lzi;
	short	*lpz;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount)
		{
			lpdest = pspanpackage->pdest;
			lptex = pspanpackage->ptex;
			lpz = pspanpackage->pz;
			lsfrac = pspanpackage->sfrac;
			ltfrac = pspanpackage->tfrac;
			llight = pspanpackage->light;
			lzi = pspanpackage->zi;

			do
			{
				if ((lzi >> 16) >= *lpz)
				{
					int temp = vid.colormap[*lptex + ( llight & 0xFF00 )];

					if (r_tc_frame && r_aliasskin32)
					{
						int ofs = lpdest - (byte *)d_viewbuffer;
						unsigned cur = TC_CURRENT (ofs);
						*lpdest = vid.alphamap[temp+ *lpdest*256];
						{ unsigned c = R_AliasTCColor (lptex, lsfrac, ltfrac, llight); TC_PUT (ofs, TC_Lerp (cur, c, (r_alias_tcalpha * ((c >> 24) + 1)) >> 8), *lpdest); }
					}
					else
						*lpdest = vid.alphamap[temp+ *lpdest*256];
				}
				lpdest++;
				lzi += r_zistepx;
				lpz++;
				llight += r_lstepx;
				lptex += a_ststepxwhole;
				lsfrac += a_sstepxfrac;
				lptex += lsfrac >> 16;
				lsfrac &= 0xFFFF;
				ltfrac += a_tstepxfrac;
				if (ltfrac & 0x10000)
				{
					lptex += r_affinetridesc.skinwidth;
					ltfrac &= 0xFFFF;
				}
			} while (--lcount);
		}

		pspanpackage++;
	} while (pspanpackage->count != -999999);
}

void R_PolysetDrawSpansConstant8_33( spanpackage_t *pspanpackage)
{
	R_FlushAliasJobs ();	// keep the order of writes with the queued opaque spans
	int		lcount;
	byte	*lpdest;
	int		lzi;
	short	*lpz;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount)
		{
			lpdest = pspanpackage->pdest;
			lpz = pspanpackage->pz;
			lzi = pspanpackage->zi;

			do
			{
				if ((lzi >> 16) >= *lpz)
				{
					if (r_tc_frame)
					{
						int ofs = lpdest - (byte *)d_viewbuffer;
						unsigned cur = TC_CURRENT (ofs);
						*lpdest = vid.alphamap[r_aliasblendcolor + *lpdest*256];
						TC_PUT (ofs, TC_Lerp (cur, tc_pal[r_aliasblendcolor & 255], r_alias_tcalpha), *lpdest);
					}
					else
						*lpdest = vid.alphamap[r_aliasblendcolor + *lpdest*256];
				}
				lpdest++;
				lzi += r_zistepx;
				lpz++;
			} while (--lcount);
		}

		pspanpackage++;
	} while (pspanpackage->count != -999999);
}

void R_PolysetDrawSpans8_66(spanpackage_t *pspanpackage)
{
#if !id386
	if (R_AliasBlendQueued (pspanpackage, 66))
		return;
#endif
	R_FlushAliasJobs ();	// keep the order of writes with the queued opaque spans
	int		lcount;
	byte	*lpdest;
	byte	*lptex;
	int		lsfrac, ltfrac;
	int		llight;
	int		lzi;
	short	*lpz;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount)
		{
			lpdest = pspanpackage->pdest;
			lptex = pspanpackage->ptex;
			lpz = pspanpackage->pz;
			lsfrac = pspanpackage->sfrac;
			ltfrac = pspanpackage->tfrac;
			llight = pspanpackage->light;
			lzi = pspanpackage->zi;

			do
			{
				if ((lzi >> 16) >= *lpz)
				{
					int temp = vid.colormap[*lptex + ( llight & 0xFF00 )];

					if (r_tc_frame && r_aliasskin32)
					{
						int ofs = lpdest - (byte *)d_viewbuffer;
						unsigned cur = TC_CURRENT (ofs);
						*lpdest = vid.alphamap[temp*256 + *lpdest];
						{ unsigned c = R_AliasTCColor (lptex, lsfrac, ltfrac, llight); TC_PUT (ofs, TC_Lerp (cur, c, (r_alias_tcalpha * ((c >> 24) + 1)) >> 8), *lpdest); }
					}
					else
						*lpdest = vid.alphamap[temp*256 + *lpdest];
					// true colour draws translucent models like GL (no depth
					// write), so their transparent texels can't hide what is
					// drawn behind them later (sprites, particles)
					if (!r_tc_frame)
						*lpz = lzi >> 16;
				}
				lpdest++;
				lzi += r_zistepx;
				lpz++;
				llight += r_lstepx;
				lptex += a_ststepxwhole;
				lsfrac += a_sstepxfrac;
				lptex += lsfrac >> 16;
				lsfrac &= 0xFFFF;
				ltfrac += a_tstepxfrac;
				if (ltfrac & 0x10000)
				{
					lptex += r_affinetridesc.skinwidth;
					ltfrac &= 0xFFFF;
				}
			} while (--lcount);
		}

		pspanpackage++;
	} while (pspanpackage->count != -999999);
}

void R_PolysetDrawSpansConstant8_66( spanpackage_t *pspanpackage)
{
	R_FlushAliasJobs ();	// keep the order of writes with the queued opaque spans
	int		lcount;
	byte	*lpdest;
	int		lzi;
	short	*lpz;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount)
		{
			lpdest = pspanpackage->pdest;
			lpz = pspanpackage->pz;
			lzi = pspanpackage->zi;

			do
			{
				if ((lzi >> 16) >= *lpz)
				{
					if (r_tc_frame)
					{
						int ofs = lpdest - (byte *)d_viewbuffer;
						unsigned cur = TC_CURRENT (ofs);
						*lpdest = vid.alphamap[r_aliasblendcolor*256 + *lpdest];
						TC_PUT (ofs, TC_Lerp (cur, tc_pal[r_aliasblendcolor & 255], r_alias_tcalpha), *lpdest);
					}
					else
						*lpdest = vid.alphamap[r_aliasblendcolor*256 + *lpdest];
				}
				lpdest++;
				lzi += r_zistepx;
				lpz++;
			} while (--lcount);
		}

		pspanpackage++;
	} while (pspanpackage->count != -999999);
}

#if !id386
/*
================
Opaque alias spans, deferred and multithreaded

Every call queues the triangle's span packages together with the state the
drawer needs (aliasspanstate_t).  R_FlushAliasJobs replays the queue in
order on all threads, each drawing only the scanlines in its band, so the
z-buffer test sees exactly the same order of writes per pixel as before.
Translucent models in true colour (explosions, smoke) queue the same way
with blend set, so a big explosion in front of the view is drawn by every
thread too.  Any other kind of drawing (shells, 8-bit translucency, sprites,
beams, particles) flushes the queue first.
================
*/
typedef struct
{
	int				aspancount, errorterm, erroradjustup, erroradjustdown;
	int				countextrastep, ubasestep;
	int				zistepx, lstepx, ststepxwhole, sstepxfrac, tstepxfrac;
	int				skinwidth, skinlast;
	int				irmode;
	const byte		*skin8;
	const unsigned	*skin32;
	const unsigned	*skinup;	// r_upscaled: skin32 at 2x or 4x, sampled in its place, or NULL
	int				upshift;	// skinup has 1 << upshift texels per skin texel
	const unsigned	*skingl;	// r_aliasskingl, glw x glh, or NULL
	int				glw, glh;
	int				first;		// index of its first span package
	int				row0;		// screen row of the first package
	int				rows;		// number of packages
	int				tint[3];	// light hue, 256 = white
	int				blend;		// 0 opaque, 33 or 66 translucent (true colour)
	int				tcalpha;	// r_alias_tcalpha for blend
	aliaspersp_t	persp;		// the triangle's planes: perspective-correct skin and light when ok
} aliasspanstate_t;

static aliasspanstate_t	*aliasjobs;
static int				num_aliasjobs, max_aliasjobs;
static spanpackage_t	*aliaspkgs;
static int				num_aliaspkgs, max_aliaspkgs;

/*
TC_SkinTaps: the four texels and the fractions for a bilinear skin sample
at texel i0 plus (fx, fy)/256, in the 2x or 4x skin when there is one.
Its texel K sits at 8-bit position (K + 1/2) / 2^shift - 1/2, so the
picture lines up with the 8-bit one (which puts texel k at k and blends
toward k+1).
*/
#if defined(__GNUC__)
static inline __attribute__((always_inline))
#elif defined(_MSC_VER)
static __forceinline
#else
static inline
#endif
void TC_SkinTaps (const aliasspanstate_t *st, int i0, int *fx, int *fy, int idx[4])
{
	const int	skinwidth = st->skinwidth, skinlast = st->skinlast;

	if ((unsigned)i0 > (unsigned)skinlast)
		i0 = i0 < 0 ? 0 : skinlast;
	if (!st->skinup)
	{
		idx[0] = i0;
		idx[1] = i0 + 1 > skinlast ? skinlast : i0 + 1;
		idx[2] = i0 + skinwidth > skinlast ? skinlast : i0 + skinwidth;
		idx[3] = idx[2] + 1 > skinlast ? skinlast : idx[2] + 1;
	}
	else
	{
		const int	sh = st->upshift, half = ((1 << sh) - 1) << 7;
		const int	w2 = skinwidth << sh, h2 = (skinlast + 1) / skinwidth << sh;
		const int	u = ((i0 % skinwidth) << (8 + sh)) + (*fx << sh) + half;
		const int	v = ((i0 / skinwidth) << (8 + sh)) + (*fy << sh) + half;
		int			x0 = u >> 8, y0 = v >> 8, x1, y1;

		if (x0 >= w2) x0 = w2 - 1;
		if (y0 >= h2) y0 = h2 - 1;
		x1 = x0 + 1 < w2 ? x0 + 1 : x0;
		y1 = y0 + 1 < h2 ? y0 + 1 : y0;
		*fx = u & 0xFF;
		*fy = v & 0xFF;
		idx[0] = y0*w2 + x0;	idx[1] = y0*w2 + x1;
		idx[2] = y1*w2 + x0;	idx[3] = y1*w2 + x1;
	}
}

/* R_AliasTCColor with the queued state in place of the globals */
static unsigned R_AliasTCColor_S (const aliasspanstate_t *st, const byte *lptex, int lsfrac, int ltfrac, int llight)
{
	const unsigned	*skin32 = st->skinup ? st->skinup : st->skin32;
	int				idx[4], fx = (lsfrac >> 8) & 0xFF, fy = (ltfrac >> 8) & 0xFF, fac;
	unsigned		c, r8, g8, b8, alpha;

	TC_SkinTaps (st, lptex - st->skin8, &fx, &fy, idx);
	{
		const unsigned	t[4] = { skin32[idx[0]], skin32[idx[1]], skin32[idx[2]], skin32[idx[3]] };
		const int		w[4] = { (256 - fx) * (256 - fy), fx * (256 - fy), (256 - fx) * fy, fx * fy };
		unsigned		r = 0, g = 0, b = 0, sum = 0;
		int				k;
		for (k=0 ; k<4 ; k++)
		{
			int wk;
			if (!(t[k] >> 24))
				continue;
			wk = w[k] >> 8;
			r += ((t[k] >> 16) & 0xFF) * wk;
			g += ((t[k] >> 8) & 0xFF) * wk;
			b += (t[k] & 0xFF) * wk;
			sum += wk;
		}
		if (!sum)
			return 0;
		c = (((r + sum/2) / sum) << 16) | (((g + sum/2) / sum) << 8) | ((b + sum/2) / sum);
		alpha = sum > 255 ? 255 : sum;
	}
	if (tc_wallfb[*lptex])
	{
		r8 = (c >> 16) & 0xFF;
		g8 = (c >> 8) & 0xFF;
		b8 = c & 0xFF;
	}
	else
	{
		fac = tc_fac[(llight >> 4) & 1023];
		r8 = (((c >> 16) & 0xFF) * TC_LCAP ((fac * st->tint[0]) >> 8) + 128) >> 8;	if (r8 > 255) r8 = 255;
		g8 = (((c >> 8) & 0xFF) * TC_LCAP ((fac * st->tint[1]) >> 8) + 128) >> 8;	if (g8 > 255) g8 = 255;
		b8 = ((c & 0xFF) * TC_LCAP ((fac * st->tint[2]) >> 8) + 128) >> 8;			if (b8 > 255) b8 = 255;
	}
	return (alpha << 24) | (r8 << 16) | (g8 << 8) | b8;
}

/*
R_AliasSpanPersp: one span of a model triangle in true colour with its skin
and light perspective-correct, as OpenGL draws them: at every pixel s, t and
the light are their planes over 1/z, so a big triangle close to the view
(the view weapon) no longer bends its skin.  Depth and coverage are the
affine span's, as before.
*/
#define TC_GLTEXROUNDF	0.5f	// texture positions to the nearest 1/256 texel
static void R_AliasSpanPersp (const aliasspanstate_t *st, int lcount, byte *lpdest, short *lpz, int lzi)
{
	const aliaspersp_t	*pp = &st->persp;
	const byte		*colormap = (const byte *)vid.colormap;
	const byte		*skin8 = st->skin8;
	const unsigned	*skintc;
	const int		skinwidth = st->skinwidth;
	const int		skinheight = (st->skinlast + 1) / skinwidth;
	const int		zistepx = st->zistepx;
	const unsigned	tag = tc_tag << 24;
	const int		ofs0 = lpdest - (byte *)d_viewbuffer;
	const double	dx = ofs0 % r_screenwidth - pp->x0, dy = ofs0 / r_screenwidth - pp->y0;
	double			q = pp->f[0][0] + pp->f[0][1] * dx + pp->f[0][2] * dy;
	double			sq = pp->f[1][0] + pp->f[1][1] * dx + pp->f[1][2] * dy;
	double			tq = pp->f[2][0] + pp->f[2][1] * dx + pp->f[2][2] * dy;
	double			lq = pp->f[3][0] + pp->f[3][1] * dx + pp->f[3][2] * dy;
	// OpenGL's texture position for the skin it uploaded, as glw x glh
	// texels x 256, from s: ((s + 1/2) / skinwidth * glw - 1/2) * 256, to
	// the nearest; plus a whole number of skin widths so it is never below
	// 0 (it wraps, so that changes nothing) and truncating rounds
	const float		ku = st->skingl ? 256.0f * st->glw / skinwidth : 0, kv = st->skingl ? 256.0f * st->glh / skinheight : 0;
	const float		ou = 0.5f * ku - 128 + TC_GLTEXROUNDF + 256.0f * st->glw;
	const float		ov = 0.5f * kv - 128 + TC_GLTEXROUNDF + 256.0f * st->glh;
	const float		dq = pp->f[0][1], dsq = pp->f[1][1], dtq = pp->f[2][1], dlq = pp->f[3][1];
	const float		q0 = q, sq0 = sq, tq0 = tq, lq0 = lq;
	const int		gwm = st->glw - 1, ghm = st->glh - 1;
	int				i;

	for (i=0 ; i<lcount ; i++, lpdest++, lpz++, lzi += zistepx)
	{
		const float		qi = q0 + dq * i;
		float			iz, ss, tt, x;
		int				s8, t8, si, ti, llight, idx[4], fx, fy, ofs;
		const byte		*lptex;
		unsigned		c;

		if ((lzi >> 16) < *lpz)
			continue;
		if (qi <= 0)
			continue;
		iz = 1.0f / qi;
		ss = (sq0 + dsq * i) * iz;
		tt = (tq0 + dtq * i) * iz;
		// 24.8 skin position, to the nearest 1/256 texel
		// a pixel centre just outside the triangle, where 1/z is nearly 0,
		// can put s, t or the light far out of range: s and t to the skin,
		// and everything clamped before the conversion, which gives INT_MIN
		// for anything past 2^31 (a skin pointer below the skin, and a
		// crash on Windows)
		if (!(ss >= 0)) ss = 0; else if (ss > skinwidth) ss = skinwidth;
		if (!(tt >= 0)) tt = 0; else if (tt > skinheight) tt = skinheight;
		x = ss * 256.0f + 0.5f;	s8 = x > 0 ? (x < 16777216.0f ? (int)x : 16777215) : 0;
		x = tt * 256.0f + 0.5f;	t8 = x > 0 ? (x < 16777216.0f ? (int)x : 16777215) : 0;
		x = (lq0 + dlq * i) * iz + 0.5f;	llight = x > 0 ? (x < 16777216.0f ? (int)x : 16777215) : 0;
		si = s8 >> 8;
		ti = t8 >> 8;
		if (si >= skinwidth) { si = skinwidth - 1; s8 = (si << 8) | 0xFF; }
		if (ti >= skinheight) { ti = skinheight - 1; t8 = (ti << 8) | 0xFF; }
		fx = s8 & 0xFF;
		fy = t8 & 0xFF;
		lptex = skin8 + ti * skinwidth + si;
		ofs = lpdest - (byte *)d_viewbuffer;

		if (st->skingl && !st->blend)
		{
			// as OpenGL samples the skin it uploaded: bilinear between
			// texel centres, wrapping
			// in range for the conversion (they wrap, so any value will do
			// out there)
			const float	uf = ss * ku + ou, vf = tt * kv + ov;
			const int	u8 = uf > 0 && uf < 1073741824.0f ? (int)uf : 0;
			const int	v8 = vf > 0 && vf < 1073741824.0f ? (int)vf : 0;
			const int	x0 = (u8 >> 8) & gwm, x1 = (x0 + 1) & gwm;
			const int	y0 = (v8 >> 8) & ghm, y1 = (y0 + 1) & ghm;
			idx[0] = y0 * st->glw + x0;	idx[1] = y0 * st->glw + x1;
			idx[2] = y1 * st->glw + x0;	idx[3] = y1 * st->glw + x1;
			fx = u8 & 0xFF;
			fy = v8 & 0xFF;
			skintc = st->skingl;
		}
		else if (!st->blend)
		{
			skintc = st->skinup ? st->skinup : st->skin32;
			TC_SkinTaps (st, lptex - skin8, &fx, &fy, idx);
		}

		if (st->blend)
		{
			// translucent: as R_PolysetDrawSpans8_33/66
			int			temp = colormap[*lptex + (llight & 0xFF00)];
			unsigned	cur = TC_CURRENT (ofs);

			*lpdest = st->blend == 33 ? vid.alphamap[temp + *lpdest*256] : vid.alphamap[temp*256 + *lpdest];
			c = R_AliasTCColor_S (st, lptex, fx << 8, fy << 8, llight);
			TC_PUT (ofs, TC_Lerp (cur, c, (st->tcalpha * ((c >> 24) + 1)) >> 8), *lpdest);
			continue;
		}

		*lpdest = colormap[*lptex + (llight & 0xFF00)];
		*lpz = lzi >> 16;
		{
			const unsigned	c00 = skintc[idx[0]], c01 = skintc[idx[1]];
			const unsigned	c10 = skintc[idx[2]], c11 = skintc[idx[3]];
			unsigned		rb0, g0, rb1, g1, rb, g, r8, g8, b8;

			rb0 = (((c00 & 0xFF00FF) * (256 - fx) + (c01 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
			g0  = (((c00 & 0x00FF00) * (256 - fx) + (c01 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
			rb1 = (((c10 & 0xFF00FF) * (256 - fx) + (c11 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
			g1  = (((c10 & 0x00FF00) * (256 - fx) + (c11 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
			rb  = ((rb0 * (256 - fy) + rb1 * fy + 0x800080) >> 8) & 0xFF00FF;
			g   = ((g0  * (256 - fy) + g1  * fy + 0x008000) >> 8) & 0x00FF00;

			if (tc_wallfb[*lptex])
			{
				r8 = rb >> 16;
				g8 = g >> 8;
				b8 = rb & 0xFF;
			}
			else
			{
				const int fac = tc_fac[(llight >> 4) & 1023];
				r8 = ((rb >> 16) * TC_LCAP ((fac * st->tint[0]) >> 8) + 128) >> 8;	if (r8 > 255) r8 = 255;
				g8 = ((g >> 8) * TC_LCAP ((fac * st->tint[1]) >> 8) + 128) >> 8;		if (g8 > 255) g8 = 255;
				b8 = ((rb & 0xFF) * TC_LCAP ((fac * st->tint[2]) >> 8) + 128) >> 8;	if (b8 > 255) b8 = 255;
			}
			tc_buffer[ofs] = (r8 << 16) | (g8 << 8) | b8 | tag;
			tc_index8[ofs] = *lpdest;
		}
	}
}

static void R_AliasSpans_S (const aliasspanstate_t *st, spanpackage_t *pspanpackage, int v0, int v1)
{
	int		lcount;
	const byte	*colormap = (const byte *)vid.colormap;
	const int	irmode = st->irmode;
	const int	zistepx = st->zistepx, lstepx = st->lstepx;
	const int	ststepxwhole = st->ststepxwhole;
	const int	sstepxfrac = st->sstepxfrac, tstepxfrac = st->tstepxfrac;
	const int	skinwidth = st->skinwidth;
	const unsigned	*skin32 = st->skin32;
	const unsigned	*skintc = st->skinup ? st->skinup : skin32;
	const byte		*skin8 = st->skin8;
	const int		skinlast = st->skinlast;
	const unsigned	tag = tc_tag << 24;
	int			d_aspancount = st->aspancount, errorterm = st->errorterm;
	const int	erroradjustup = st->erroradjustup, erroradjustdown = st->erroradjustdown;
	const int	d_countextrastep = st->countextrastep, ubasestep = st->ubasestep;
	int			row = st->row0;
	int			rows = st->rows;

	do
	{
		lcount = d_aspancount - pspanpackage->count;

		errorterm += erroradjustup;
		if (errorterm >= 0)
		{
			d_aspancount += d_countextrastep;
			errorterm -= erroradjustdown;
		}
		else
		{
			d_aspancount += ubasestep;
		}

		if (lcount && row >= v0 && row < v1)
		{
			int		lsfrac, ltfrac;
			byte	*lpdest;
			byte	*lptex;
			int		llight;
			int		lzi;
			short	*lpz;

			lpdest = pspanpackage->pdest;
			lptex = pspanpackage->ptex;
			lpz = pspanpackage->pz;
			lsfrac = pspanpackage->sfrac;
			ltfrac = pspanpackage->tfrac;
			llight = pspanpackage->light;
			lzi = pspanpackage->zi;

			if (st->persp.ok && skin32 && !irmode && lcount > 0)
				R_AliasSpanPersp (st, lcount, lpdest, lpz, lzi);
			else if (tc_alias_run && skin32 && !st->skinup && !irmode && !st->blend && lcount > 0)
			{
				// AVX2 (r_simd.c): the same pixels as the loop below
				tc_aliasrun_t	ar;
				ar.colormap = colormap;
				ar.skin8 = skin8;
				ar.skin32 = skin32;
				ar.skinwidth = skinwidth;
				ar.skinlast = skinlast;
				ar.zistepx = zistepx;
				ar.lstepx = lstepx;
				ar.ststepxwhole = ststepxwhole;
				ar.sstepxfrac = sstepxfrac;
				ar.tstepxfrac = tstepxfrac;
				ar.tint[0] = st->tint[0];
				ar.tint[1] = st->tint[1];
				ar.tint[2] = st->tint[2];
				ar.viewbuffer = (byte *)d_viewbuffer;
				tc_alias_run (&ar, lcount, lpdest, lpz, lptex, lsfrac, ltfrac, llight, lzi);
			}
			else
			do
			{
				if ((lzi >> 16) >= *lpz && st->blend)
				{
					// translucent, true colour: as R_PolysetDrawSpans8_33/66
					int			temp = colormap[*lptex + (llight & 0xFF00)];
					int			ofs = lpdest - (byte *)d_viewbuffer;
					unsigned	cur = TC_CURRENT (ofs), c;

					*lpdest = st->blend == 33 ? vid.alphamap[temp + *lpdest*256] : vid.alphamap[temp*256 + *lpdest];
					c = R_AliasTCColor_S (st, lptex, lsfrac, ltfrac, llight);
					TC_PUT (ofs, TC_Lerp (cur, c, (st->tcalpha * ((c >> 24) + 1)) >> 8), *lpdest);
				}
				else if ((lzi >> 16) >= *lpz)
				{
//PGM
					if (irmode)
						*lpdest = colormap[irtable[*lptex]];
					else
						*lpdest = colormap[*lptex + (llight & 0xFF00)];
//PGM
					*lpz = lzi >> 16;

					if (skin32)
					{
						int			idx[4], fx = (lsfrac >> 8) & 0xFF, fy = (ltfrac >> 8) & 0xFF, fac;
						int			ofs = lpdest - (byte *)d_viewbuffer;
						unsigned	c00, c01, c10, c11, rb0, g0, rb1, g1, rb, g, r8, g8, b8;

						TC_SkinTaps (st, lptex - skin8, &fx, &fy, idx);
						c00 = skintc[idx[0]];	c01 = skintc[idx[1]];
						c10 = skintc[idx[2]];	c11 = skintc[idx[3]];
						rb0 = (((c00 & 0xFF00FF) * (256 - fx) + (c01 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
						g0  = (((c00 & 0x00FF00) * (256 - fx) + (c01 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
						rb1 = (((c10 & 0xFF00FF) * (256 - fx) + (c11 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
						g1  = (((c10 & 0x00FF00) * (256 - fx) + (c11 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
						rb  = ((rb0 * (256 - fy) + rb1 * fy + 0x800080) >> 8) & 0xFF00FF;
						g   = ((g0  * (256 - fy) + g1  * fy + 0x008000) >> 8) & 0x00FF00;

						if (tc_wallfb[*lptex])
						{
							r8 = rb >> 16;
							g8 = g >> 8;
							b8 = rb & 0xFF;
						}
						else
						{
							fac = tc_fac[(llight >> 4) & 1023];
							r8 = ((rb >> 16) * TC_LCAP ((fac * st->tint[0]) >> 8) + 128) >> 8;	if (r8 > 255) r8 = 255;
							g8 = ((g >> 8) * TC_LCAP ((fac * st->tint[1]) >> 8) + 128) >> 8;		if (g8 > 255) g8 = 255;
							b8 = ((rb & 0xFF) * TC_LCAP ((fac * st->tint[2]) >> 8) + 128) >> 8;	if (b8 > 255) b8 = 255;
						}

						tc_buffer[ofs] = (r8 << 16) | (g8 << 8) | b8 | tag;
						tc_index8[ofs] = *lpdest;
					}
				}
				lpdest++;
				lzi += zistepx;
				lpz++;
				llight += lstepx;
				lptex += ststepxwhole;
				lsfrac += sstepxfrac;
				lptex += lsfrac >> 16;
				lsfrac &= 0xFFFF;
				ltfrac += tstepxfrac;
				if (ltfrac & 0x10000)
				{
					lptex += skinwidth;
					ltfrac &= 0xFFFF;
				}
			} while (--lcount);
		}

		pspanpackage++;
		if (++row >= v1)
			break;		// the rest belong to later bands
	} while (--rows > 0);
}

static void R_AliasBand (int band, void *arg)
{
	int nbands = (int)(size_t)arg;
	int v0 = vid.height * band / nbands;
	int v1 = vid.height * (band + 1) / nbands;
	int i;

	for (i=0 ; i<num_aliasjobs ; i++)
		if (aliasjobs[i].row0 < v1 && aliasjobs[i].row0 + aliasjobs[i].rows > v0)
			R_AliasSpans_S (&aliasjobs[i], aliaspkgs + aliasjobs[i].first, v0, v1);
}

static void R_AliasSetupQueued (void);

void R_FlushAliasJobs (void)
{
	if (!num_aliasjobs)
		return;
	R_AliasSetupQueued ();
	R_RunJobs (R_AliasBand, r_numthreads * 4, (void *)(size_t)(r_numthreads * 4));
	num_aliasjobs = 0;
	num_aliaspkgs = 0;
}

static void R_AliasQueueSpans (spanpackage_t *pspanpackage, int blend)
{
	aliasspanstate_t	st;
	int					n;

	st.aspancount = d_aspancount;
	st.errorterm = errorterm;
	st.erroradjustup = erroradjustup;
	st.erroradjustdown = erroradjustdown;
	st.countextrastep = d_countextrastep;
	st.ubasestep = ubasestep;
	st.zistepx = r_zistepx;
	st.lstepx = r_lstepx;
	st.ststepxwhole = a_ststepxwhole;
	st.sstepxfrac = a_sstepxfrac;
	st.tstepxfrac = a_tstepxfrac;
	st.skinwidth = r_affinetridesc.skinwidth;
	st.skinlast = r_affinetridesc.skinwidth * r_affinetridesc.skinheight - 1;
	st.irmode = (r_newrefdef.rdflags & RDF_IRGOGGLES) && (currententity->flags & RF_IR_VISIBLE);
	st.skin8 = (const byte *)r_affinetridesc.pskin;
	st.skin32 = (r_tc_frame && !st.irmode) ? r_aliasskin32 : NULL;
	st.skinup = st.skin32 ? r_aliasskinup : NULL;
	st.upshift = r_aliasskinupshift;
	st.skingl = st.skin32 ? r_aliasskingl : NULL;
	st.glw = r_aliasskinglw;
	st.glh = r_aliasskinglh;
	st.row0 = ((byte *)pspanpackage->pdest - (byte *)d_viewbuffer) / r_screenwidth;
	st.tint[0] = r_aliastint[0];
	st.tint[1] = r_aliastint[1];
	st.tint[2] = r_aliastint[2];
	st.blend = blend;
	st.tcalpha = r_alias_tcalpha;
	st.persp = r_aliaspersp;

	if (r_numthreads <= 1)
	{
		for (n=0 ; pspanpackage[n].count != -999999 ; n++)
			;
		st.first = 0;
		st.rows = n;
		R_AliasSpans_S (&st, pspanpackage, 0, 0x7FFFFFFF);
		return;
	}

	// copy the packages, sentinel included
	for (n=0 ; pspanpackage[n].count != -999999 ; n++)
		;
	n++;
	if (num_aliaspkgs + n > max_aliaspkgs)
	{
		max_aliaspkgs = (num_aliaspkgs + n) * 2;
		aliaspkgs = realloc (aliaspkgs, max_aliaspkgs * sizeof(*aliaspkgs));
	}
	memcpy (aliaspkgs + num_aliaspkgs, pspanpackage, n * sizeof(*aliaspkgs));
	st.first = num_aliaspkgs;
	st.rows = n - 1;
	num_aliaspkgs += n;

	if (num_aliasjobs == max_aliasjobs)
	{
		max_aliasjobs = max_aliasjobs ? max_aliasjobs * 2 : 4096;
		aliasjobs = realloc (aliasjobs, max_aliasjobs * sizeof(*aliasjobs));
	}
	aliasjobs[num_aliasjobs++] = st;
}

void R_PolysetDrawSpans8_Opaque (spanpackage_t *pspanpackage)
{
	R_AliasQueueSpans (pspanpackage, 0);
}

/* translucent true-colour spans go to the threads too (8-bit and IR stay
** on the main thread, below) */
static qboolean R_AliasBlendQueued (spanpackage_t *pspanpackage, int blend)
{
	// one thread too (R_AliasQueueSpans draws at once then), so the pixels
	// are those of the threaded drawer, perspective-correct skin included
	if (!r_tc_frame || !r_aliasskin32)
		return false;
	if ((r_newrefdef.rdflags & RDF_IRGOGGLES) && (currententity->flags & RF_IR_VISIBLE))
		return false;
	R_AliasQueueSpans (pspanpackage, blend);
	return true;
}

/*
================
Whole triangles, deferred and multithreaded

The span drawing above runs on every thread, but working out each
triangle's spans (edge table, gradients, the left-edge walk) used to run on
the main thread for every model triangle, which made it the largest serial
part of a busy frame.  So a triangle whose spans would be queued anyway is
now queued whole (R_AliasQueueTri): its three vertices and the state of its
entity.  R_FlushAliasJobs first sets up all queued triangles on every
thread, each into its own slots (R_AliasSetupBand), then draws them in queue
order by bands exactly as before, so the output is the same pixel for pixel.

The setup is the C code of R_DrawTriangle, R_PolysetSetEdgeTable,
R_PolysetCalcGradients and R_RasterizeAliasPolySmooth with its globals in a
local struct (polyctx_t); the 8-bit translucent and other drawers still use
the originals.
================
*/
typedef struct
{
	byte			*pskin;
	int				skinwidth, skinheight;
	const unsigned	*skin32;
	const unsigned	*skinup;		// its 2x or 4x copy (r_upscaled), or NULL
	int				upshift;
	const unsigned	*skingl;
	int				glw, glh;
	int				irmode;
	int				tint[3];
	int				blend, tcalpha;
	byte			*viewbuffer;
	short			*pzbuffer;
	int				screenwidth, zwidth;
} aliasent_t;

typedef struct
{
	int		p[3][6];	// u, v, s, t, light, zi
	int		xdenom;
	int		ent;		// aliasents
	int		job;		// its two aliasjobs (top and bottom part of the right edge)
	int		first;		// its slots in aliaspkgs
	aliaspersp_t	persp;	// r_aliaspersp when it was queued
} aliastri_t;

static aliasent_t	*aliasents;
static int			num_aliasents, max_aliasents;
static aliastri_t	*aliastris;
static int			num_aliastris, max_aliastris;

/* edgetables[] as vertex numbers (-1 for none) */
static const signed char edgetable_idx[12][9] = {
	{0, 1, 0, 2, -1, 2, 0, 1, 2},
	{0, 2, 1, 0, 2,  1, 1, 2, -1},
	{1, 1, 0, 2, -1, 1, 1, 2, -1},
	{0, 1, 1, 0, -1, 2, 1, 2, 0},
	{0, 2, 0, 2, 1,  1, 0, 1, -1},
	{0, 1, 2, 1, -1, 1, 2, 0, -1},
	{0, 1, 2, 1, -1, 2, 2, 0, 1},
	{0, 2, 2, 1, 0,  1, 2, 0, -1},
	{0, 1, 1, 0, -1, 1, 1, 2, -1},
	{1, 1, 2, 1, -1, 1, 0, 1, -1},
	{1, 1, 1, 0, -1, 1, 2, 0, -1},
	{0, 1, 0, 2, -1, 1, 0, 1, -1},
};

typedef struct
{
	const aliasent_t	*e;
	int		lstepx, sstepx, tstepx, zistepx, lstepy, sstepy, tstepy, zistepy;
	int		sstepxfrac, tstepxfrac, ststepxwhole;
	int		ubasestep, errorterm, erroradjustup, erroradjustdown;
	int		aspancount, countextrastep;
	spanpackage_t	*pkg;
	byte	*pdest, *ptex;
	short	*pz;
	int		sfrac, tfrac, light, zi;
	int		ptexextrastep, sfracextrastep, tfracextrastep, lightextrastep, pdestextrastep;
	int		lightbasestep, pdestbasestep, ptexbasestep, sfracbasestep, tfracbasestep;
	int		ziextrastep, zibasestep, pzextrastep, pzbasestep;
} polyctx_t;

static int R_AliasEdgeTable (const int p[3][6])
{
	int	edgetableindex = 0;

	if (p[0][1] >= p[1][1])
	{
		if (p[0][1] == p[1][1])
			return p[0][1] < p[2][1] ? 2 : 5;
		edgetableindex = 1;
	}
	if (p[0][1] == p[2][1])
		return edgetableindex ? 8 : 9;
	else if (p[1][1] == p[2][1])
		return edgetableindex ? 10 : 11;
	if (p[0][1] > p[2][1])
		edgetableindex += 2;
	if (p[1][1] > p[2][1])
		edgetableindex += 4;
	return edgetableindex;
}

static void R_AliasGradients (polyctx_t *c, const int p[3][6], int xdenom, int skinwidth)
{
	float	xstepdenominv, ystepdenominv, t0, t1;
	float	p01_minus_p21, p11_minus_p21, p00_minus_p20, p10_minus_p20;

	p00_minus_p20 = p[0][0] - p[2][0];
	p01_minus_p21 = p[0][1] - p[2][1];
	p10_minus_p20 = p[1][0] - p[2][0];
	p11_minus_p21 = p[1][1] - p[2][1];

	xstepdenominv = 1.0 / (float)xdenom;
	ystepdenominv = -xstepdenominv;

	t0 = p[0][4] - p[2][4];
	t1 = p[1][4] - p[2][4];
	c->lstepx = (int)ceil((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	c->lstepy = (int)ceil((t1 * p00_minus_p20 - t0 * p10_minus_p20) * ystepdenominv);

	t0 = p[0][2] - p[2][2];
	t1 = p[1][2] - p[2][2];
	c->sstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	c->sstepy = (int)((t1 * p00_minus_p20 - t0* p10_minus_p20) * ystepdenominv);

	t0 = p[0][3] - p[2][3];
	t1 = p[1][3] - p[2][3];
	c->tstepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	c->tstepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) * ystepdenominv);

	t0 = p[0][5] - p[2][5];
	t1 = p[1][5] - p[2][5];
	c->zistepx = (int)((t1 * p01_minus_p21 - t0 * p11_minus_p21) * xstepdenominv);
	c->zistepy = (int)((t1 * p00_minus_p20 - t0 * p10_minus_p20) * ystepdenominv);

	c->sstepxfrac = c->sstepx & 0xFFFF;
	c->tstepxfrac = c->tstepx & 0xFFFF;
	c->ststepxwhole = skinwidth * (c->tstepx >> 16) + (c->sstepx >> 16);
}

static void R_AliasLineScan (polyctx_t *c, int startu, int startv, int endu, int endv)
{
	int	tm = endu - startu, tn = endv - startv;

	c->errorterm = -1;
	if (tm <= 16 && tm >= -15 && tn <= 16 && tn >= -15)
	{
		const adivtab_t *ptemp = &adivtab[((tm+15) << 5) + (tn+15)];
		c->ubasestep = ptemp->quotient;
		c->erroradjustup = ptemp->remainder;
		c->erroradjustdown = tn;
	}
	else
	{
		FloorDivMod ((float)tm, (float)tn, &c->ubasestep, &c->erroradjustup);
		c->erroradjustdown = tn;
	}
}

static void R_AliasPutPkg (polyctx_t *c)
{
	c->pkg->pdest = c->pdest;
	c->pkg->pz = c->pz;
	c->pkg->count = c->aspancount;
	c->pkg->ptex = c->ptex;
	c->pkg->sfrac = c->sfrac;
	c->pkg->tfrac = c->tfrac;
	c->pkg->light = c->light;
	c->pkg->zi = c->zi;
	c->pkg++;
}

static void R_AliasScanLeft (polyctx_t *c, int height)
{
	const int skinwidth = c->e->skinwidth;

	do
	{
		R_AliasPutPkg (c);

		c->errorterm += c->erroradjustup;
		if (c->errorterm >= 0)
		{
			c->pdest += c->pdestextrastep;
			c->pz += c->pzextrastep;
			c->aspancount += c->countextrastep;
			c->ptex += c->ptexextrastep;
			c->sfrac += c->sfracextrastep;
			c->ptex += c->sfrac >> 16;
			c->sfrac &= 0xFFFF;
			c->tfrac += c->tfracextrastep;
			if (c->tfrac & 0x10000)
			{
				c->ptex += skinwidth;
				c->tfrac &= 0xFFFF;
			}
			c->light += c->lightextrastep;
			c->zi += c->ziextrastep;
			c->errorterm -= c->erroradjustdown;
		}
		else
		{
			c->pdest += c->pdestbasestep;
			c->pz += c->pzbasestep;
			c->aspancount += c->ubasestep;
			c->ptex += c->ptexbasestep;
			c->sfrac += c->sfracbasestep;
			c->ptex += c->sfrac >> 16;
			c->sfrac &= 0xFFFF;
			c->tfrac += c->tfracbasestep;
			if (c->tfrac & 0x10000)
			{
				c->ptex += skinwidth;
				c->tfrac &= 0xFFFF;
			}
			c->light += c->lightbasestep;
			c->zi += c->zibasestep;
		}
	} while (--height);
}

/* one left edge: from top to bottom, height rows */
static void R_AliasLeftEdge (polyctx_t *c, const int *top, const int *bottom, int first)
{
	const aliasent_t	*e = c->e;
	int		height = bottom[1] - top[1];
	int		working_lstepx;

	c->ptex = e->pskin + (top[2] >> 16) + (top[3] >> 16) * e->skinwidth;
	if (first)
	{
		c->sfrac = top[2] & 0xFFFF;
		c->tfrac = top[3] & 0xFFFF;
	}
	else
	{
		c->sfrac = 0;
		c->tfrac = 0;
	}
	c->light = top[4];
	c->zi = top[5];
	c->pdest = e->viewbuffer + top[1] * e->screenwidth + top[0];
	c->pz = e->pzbuffer + top[1] * e->zwidth + top[0];

	if (height == 1)
	{
		R_AliasPutPkg (c);
		return;
	}

	R_AliasLineScan (c, top[0], top[1], bottom[0], bottom[1]);
	c->pzbasestep = e->zwidth + c->ubasestep;
	c->pzextrastep = c->pzbasestep + 1;
	c->pdestbasestep = e->screenwidth + c->ubasestep;
	c->pdestextrastep = c->pdestbasestep + 1;

	working_lstepx = c->ubasestep < 0 ? c->lstepx - 1 : c->lstepx;

	c->countextrastep = c->ubasestep + 1;
	c->ptexbasestep = ((c->sstepy + c->sstepx * c->ubasestep) >> 16) +
			((c->tstepy + c->tstepx * c->ubasestep) >> 16) * e->skinwidth;
	c->sfracbasestep = (c->sstepy + c->sstepx * c->ubasestep) & 0xFFFF;
	c->tfracbasestep = (c->tstepy + c->tstepx * c->ubasestep) & 0xFFFF;
	c->lightbasestep = c->lstepy + working_lstepx * c->ubasestep;
	c->zibasestep = c->zistepy + c->zistepx * c->ubasestep;

	c->ptexextrastep = ((c->sstepy + c->sstepx * c->countextrastep) >> 16) +
			((c->tstepy + c->tstepx * c->countextrastep) >> 16) * e->skinwidth;
	c->sfracextrastep = (c->sstepy + c->sstepx*c->countextrastep) & 0xFFFF;
	c->tfracextrastep = (c->tstepy + c->tstepx*c->countextrastep) & 0xFFFF;
	c->lightextrastep = c->lightbasestep + working_lstepx;
	c->ziextrastep = c->zibasestep + c->zistepx;

	R_AliasScanLeft (c, height);
}

/* the state R_AliasSpans_S needs for one part of the right edge */
static void R_AliasPartState (const polyctx_t *c, aliasspanstate_t *st, int first, int rows, int row0)
{
	const aliasent_t	*e = c->e;

	st->aspancount = c->aspancount;
	st->errorterm = c->errorterm;
	st->erroradjustup = c->erroradjustup;
	st->erroradjustdown = c->erroradjustdown;
	st->countextrastep = c->countextrastep;
	st->ubasestep = c->ubasestep;
	st->zistepx = c->zistepx;
	st->lstepx = c->lstepx;
	st->ststepxwhole = c->ststepxwhole;
	st->sstepxfrac = c->sstepxfrac;
	st->tstepxfrac = c->tstepxfrac;
	st->skinwidth = e->skinwidth;
	st->skinlast = e->skinwidth * e->skinheight - 1;
	st->irmode = e->irmode;
	st->skin8 = e->pskin;
	st->skin32 = e->skin32;
	st->skinup = e->skinup;
	st->upshift = e->upshift;
	st->skingl = e->skingl;
	st->glw = e->glw;
	st->glh = e->glh;
	st->tint[0] = e->tint[0];
	st->tint[1] = e->tint[1];
	st->tint[2] = e->tint[2];
	st->blend = e->blend;
	st->tcalpha = e->tcalpha;
	st->first = first;
	st->rows = rows;
	// the scanline the part starts on, from its vertex: working it out from
	// the first span's address gave the next row when that span starts
	// just past the right edge of the screen (u == width), so the band
	// below drew the part's rows one row up, racing the band that owns them
	st->row0 = rows > 0 ? row0 : 0x7FFFFFFF;
}

static void R_AliasSetupTri (const aliastri_t *tri)
{
	polyctx_t		c;
	const signed char	*et = edgetable_idx[R_AliasEdgeTable (tri->p)];
	const int		*plefttop, *prighttop, *pleftbottom, *prightbottom;
	int				initialrightheight, height;
	aliasspanstate_t	*st = aliasjobs + tri->job;

	c.e = aliasents + tri->ent;
	R_AliasGradients (&c, tri->p, tri->xdenom, c.e->skinwidth);

	plefttop = tri->p[et[2]];
	pleftbottom = tri->p[et[3]];
	prighttop = tri->p[et[6]];
	prightbottom = tri->p[et[7]];
	initialrightheight = prightbottom[1] - prighttop[1];

	// the left edge, top part and then the bottom part
	c.pkg = aliaspkgs + tri->first;
	c.aspancount = plefttop[0] - prighttop[0];
	R_AliasLeftEdge (&c, plefttop, pleftbottom, 1);
	if (et[1] == 2)
	{
		plefttop = pleftbottom;
		pleftbottom = tri->p[et[4]];
		c.aspancount = plefttop[0] - prighttop[0];
		R_AliasLeftEdge (&c, plefttop, pleftbottom, 0);
	}

	// the right edge, top part
	R_AliasLineScan (&c, prighttop[0], prighttop[1], prightbottom[0], prightbottom[1]);
	c.aspancount = 0;
	c.countextrastep = c.ubasestep + 1;
	R_AliasPartState (&c, &st[0], tri->first, initialrightheight, prighttop[1]);

	// and its bottom part
	if (et[5] == 2)
	{
		c.aspancount = prightbottom[0] - prighttop[0];
		prighttop = prightbottom;
		prightbottom = tri->p[et[8]];
		height = prightbottom[1] - prighttop[1];
		R_AliasLineScan (&c, prighttop[0], prighttop[1], prightbottom[0], prightbottom[1]);
		c.countextrastep = c.ubasestep + 1;
		R_AliasPartState (&c, &st[1], tri->first + initialrightheight, height, prighttop[1]);
	}
	else
		R_AliasPartState (&c, &st[1], 0, 0, 0);
	st[0].persp = tri->persp;
	st[1].persp = tri->persp;
}

static void R_AliasSetupBand (int band, void *arg)
{
	int nbands = (int)(size_t)arg;
	int i0 = num_aliastris * band / nbands;
	int i1 = num_aliastris * (band + 1) / nbands;
	int i;

	for (i=i0 ; i<i1 ; i++)
		R_AliasSetupTri (&aliastris[i]);
}

/* called by R_FlushAliasJobs before the bands are drawn */
static void R_AliasSetupQueued (void)
{
	int n;

	if (!num_aliastris)
		return;
	n = r_numthreads > 1 ? r_numthreads * 4 : 1;
	if (n > num_aliastris)
		n = num_aliastris;
	R_RunJobs (R_AliasSetupBand, n, (void *)(size_t)n);
	num_aliastris = 0;
	num_aliasents = 0;
}

/*
Queues the triangle in aliastriangleparms when its spans would be queued
anyway (opaque, or true-colour translucent); false leaves it to the caller.
d_xdenom is already set and negative.
*/
static qboolean R_AliasQueueTri (void)
{
	const finalvert_t	*v[3] = { aliastriangleparms.a, aliastriangleparms.b, aliastriangleparms.c };
	aliasent_t	e;
	aliastri_t	*tri;
	int			blend, i, vmin, vmax, rows;

	if (d_pdrawspans == R_PolysetDrawSpans8_Opaque)
		blend = 0;
	else if (d_pdrawspans == R_PolysetDrawSpans8_33 || d_pdrawspans == R_PolysetDrawSpans8_66)
	{
		if (!r_tc_frame || !r_aliasskin32 || r_numthreads <= 1)
			return false;
		if ((r_newrefdef.rdflags & RDF_IRGOGGLES) && (currententity->flags & RF_IR_VISIBLE))
			return false;
		blend = d_pdrawspans == R_PolysetDrawSpans8_33 ? 33 : 66;
	}
	else
		return false;

	memset (&e, 0, sizeof(e));
	e.pskin = (byte *)r_affinetridesc.pskin;
	e.skinwidth = r_affinetridesc.skinwidth;
	e.skinheight = r_affinetridesc.skinheight;
	e.irmode = (r_newrefdef.rdflags & RDF_IRGOGGLES) && (currententity->flags & RF_IR_VISIBLE);
	e.skin32 = (r_tc_frame && !e.irmode) ? r_aliasskin32 : NULL;
	e.skinup = e.skin32 ? r_aliasskinup : NULL;
	e.upshift = r_aliasskinupshift;
	e.skingl = e.skin32 ? r_aliasskingl : NULL;
	e.glw = r_aliasskinglw;
	e.glh = r_aliasskinglh;
	e.tint[0] = r_aliastint[0];
	e.tint[1] = r_aliastint[1];
	e.tint[2] = r_aliastint[2];
	e.blend = blend;
	e.tcalpha = r_alias_tcalpha;
	e.viewbuffer = d_viewbuffer;
	e.pzbuffer = d_pzbuffer;
	e.screenwidth = r_screenwidth;
	e.zwidth = d_zwidth;
	if (!num_aliasents || memcmp (&aliasents[num_aliasents-1], &e, sizeof(e)))
	{
		if (num_aliasents == max_aliasents)
		{
			max_aliasents = max_aliasents ? max_aliasents * 2 : 256;
			aliasents = realloc (aliasents, max_aliasents * sizeof(*aliasents));
		}
		aliasents[num_aliasents++] = e;
	}

	if (num_aliastris == max_aliastris)
	{
		max_aliastris = max_aliastris ? max_aliastris * 2 : 4096;
		aliastris = realloc (aliastris, max_aliastris * sizeof(*aliastris));
	}
	tri = &aliastris[num_aliastris++];
	for (i=0 ; i<3 ; i++)
	{
		tri->p[i][0] = v[i]->u;
		tri->p[i][1] = v[i]->v;
		tri->p[i][2] = v[i]->s;
		tri->p[i][3] = v[i]->t;
		tri->p[i][4] = v[i]->l;
		tri->p[i][5] = v[i]->zi;
	}
	tri->xdenom = d_xdenom;
	tri->ent = num_aliasents - 1;
	tri->persp = r_aliaspersp;

	// two span states, and a package for every row it covers
	vmin = vmax = tri->p[0][1];
	for (i=1 ; i<3 ; i++)
	{
		if (tri->p[i][1] < vmin) vmin = tri->p[i][1];
		if (tri->p[i][1] > vmax) vmax = tri->p[i][1];
	}
	rows = vmax - vmin + 1;
	if (num_aliasjobs + 2 > max_aliasjobs)
	{
		max_aliasjobs = max_aliasjobs ? max_aliasjobs * 2 : 4096;
		aliasjobs = realloc (aliasjobs, max_aliasjobs * sizeof(*aliasjobs));
	}
	tri->job = num_aliasjobs;
	num_aliasjobs += 2;
	if (num_aliaspkgs + rows > max_aliaspkgs)
	{
		max_aliaspkgs = (num_aliaspkgs + rows) * 2;
		aliaspkgs = realloc (aliaspkgs, max_aliaspkgs * sizeof(*aliaspkgs));
	}
	tri->first = num_aliaspkgs;
	num_aliaspkgs += rows;
	return true;
}
#endif


/*
================
R_PolysetFillSpans8
================
*/
void R_PolysetFillSpans8 (spanpackage_t *pspanpackage)
{
	int				color;

// FIXME: do z buffering

	color = d_aflatcolor++;

	while (1)
	{
		int		lcount;
		byte	*lpdest;

		lcount = pspanpackage->count;

		if (lcount == -1)
			return;

		if (lcount)
		{
			lpdest = pspanpackage->pdest;

			do
			{
				*lpdest++ = color;
			} while (--lcount);
		}

		pspanpackage++;
	}
}

/*
================
R_RasterizeAliasPolySmooth
================
*/
void R_RasterizeAliasPolySmooth (void)
{
	int				initialleftheight, initialrightheight;
	int				*plefttop, *prighttop, *pleftbottom, *prightbottom;
	int				working_lstepx, originalcount;

	plefttop = pedgetable->pleftedgevert0;
	prighttop = pedgetable->prightedgevert0;

	pleftbottom = pedgetable->pleftedgevert1;
	prightbottom = pedgetable->prightedgevert1;

	initialleftheight = pleftbottom[1] - plefttop[1];
	initialrightheight = prightbottom[1] - prighttop[1];

//
// set the s, t, and light gradients, which are consistent across the triangle
// because being a triangle, things are affine
//
	R_PolysetCalcGradients (r_affinetridesc.skinwidth);
//
// rasterize the polygon
//

//
// scan out the top (and possibly only) part of the left edge
//
	d_pedgespanpackage = a_spans;

	ystart = plefttop[1];
	d_aspancount = plefttop[0] - prighttop[0];

	d_ptex = (byte *)r_affinetridesc.pskin + (plefttop[2] >> 16) +
			(plefttop[3] >> 16) * r_affinetridesc.skinwidth;
//#if	id386ALIAS
#if id386
	if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
	{
		d_sfrac = (plefttop[2] & 0xFFFF) << 16;
		d_tfrac = (plefttop[3] & 0xFFFF) << 16;
	}
//#else
	else
#endif
	{
		d_sfrac = plefttop[2] & 0xFFFF;
		d_tfrac = plefttop[3] & 0xFFFF;
	}
//#endif
	d_light = plefttop[4];
	d_zi = plefttop[5];

	d_pdest = (byte *)d_viewbuffer +
			ystart * r_screenwidth + plefttop[0];
	d_pz = d_pzbuffer + ystart * d_zwidth + plefttop[0];

	if (initialleftheight == 1)
	{
		d_pedgespanpackage->pdest = d_pdest;
		d_pedgespanpackage->pz = d_pz;
		d_pedgespanpackage->count = d_aspancount;
		d_pedgespanpackage->ptex = d_ptex;

		d_pedgespanpackage->sfrac = d_sfrac;
		d_pedgespanpackage->tfrac = d_tfrac;

	// FIXME: need to clamp l, s, t, at both ends?
		d_pedgespanpackage->light = d_light;
		d_pedgespanpackage->zi = d_zi;

		d_pedgespanpackage++;
	}
	else
	{
		R_PolysetSetUpForLineScan(plefttop[0], plefttop[1],
							  pleftbottom[0], pleftbottom[1]);

//#if	id386ALIAS
#if id386
		if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
		{
			d_pzbasestep = (d_zwidth + ubasestep) << 1;
			d_pzextrastep = d_pzbasestep + 2;
		}
//#else
		else
#endif
		{
			d_pzbasestep = d_zwidth + ubasestep;
			d_pzextrastep = d_pzbasestep + 1;
		}
//#endif

		d_pdestbasestep = r_screenwidth + ubasestep;
		d_pdestextrastep = d_pdestbasestep + 1;

	// TODO: can reuse partial expressions here

	// for negative steps in x along left edge, bias toward overflow rather than
	// underflow (sort of turning the floor () we did in the gradient calcs into
	// ceil (), but plus a little bit)
		if (ubasestep < 0)
			working_lstepx = r_lstepx - 1;
		else
			working_lstepx = r_lstepx;

		d_countextrastep = ubasestep + 1;
		d_ptexbasestep = ((r_sstepy + r_sstepx * ubasestep) >> 16) +
				((r_tstepy + r_tstepx * ubasestep) >> 16) *
				r_affinetridesc.skinwidth;
//#if	id386ALIAS
#if id386
		if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
		{
			d_sfracbasestep = (r_sstepy + r_sstepx * ubasestep) << 16;
			d_tfracbasestep = (r_tstepy + r_tstepx * ubasestep) << 16;
		}
		else
#endif
		{
//#else
			d_sfracbasestep = (r_sstepy + r_sstepx * ubasestep) & 0xFFFF;
			d_tfracbasestep = (r_tstepy + r_tstepx * ubasestep) & 0xFFFF;
		}
//#endif
		d_lightbasestep = r_lstepy + working_lstepx * ubasestep;
		d_zibasestep = r_zistepy + r_zistepx * ubasestep;

		d_ptexextrastep = ((r_sstepy + r_sstepx * d_countextrastep) >> 16) +
				((r_tstepy + r_tstepx * d_countextrastep) >> 16) *
				r_affinetridesc.skinwidth;
//#if	id386ALIAS
#if id386
		if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
		{
			d_sfracextrastep = (r_sstepy + r_sstepx*d_countextrastep) << 16;
			d_tfracextrastep = (r_tstepy + r_tstepx*d_countextrastep) << 16;
		}
		else
#endif
		{
//#else
			d_sfracextrastep = (r_sstepy + r_sstepx*d_countextrastep) & 0xFFFF;
			d_tfracextrastep = (r_tstepy + r_tstepx*d_countextrastep) & 0xFFFF;
		}
//#endif
		d_lightextrastep = d_lightbasestep + working_lstepx;
		d_ziextrastep = d_zibasestep + r_zistepx;

#if id386
		if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
		{
			R_PolysetScanLeftEdge (initialleftheight);
		}
		else
#endif
		{
			R_PolysetScanLeftEdge_C(initialleftheight);
		}
	}

//
// scan out the bottom part of the left edge, if it exists
//
	if (pedgetable->numleftedges == 2)
	{
		int		height;

		plefttop = pleftbottom;
		pleftbottom = pedgetable->pleftedgevert2;

		height = pleftbottom[1] - plefttop[1];

// TODO: make this a function; modularize this function in general

		ystart = plefttop[1];
		d_aspancount = plefttop[0] - prighttop[0];
		d_ptex = (byte *)r_affinetridesc.pskin + (plefttop[2] >> 16) +
				(plefttop[3] >> 16) * r_affinetridesc.skinwidth;
		d_sfrac = 0;
		d_tfrac = 0;
		d_light = plefttop[4];
		d_zi = plefttop[5];

		d_pdest = (byte *)d_viewbuffer + ystart * r_screenwidth + plefttop[0];
		d_pz = d_pzbuffer + ystart * d_zwidth + plefttop[0];

		if (height == 1)
		{
			d_pedgespanpackage->pdest = d_pdest;
			d_pedgespanpackage->pz = d_pz;
			d_pedgespanpackage->count = d_aspancount;
			d_pedgespanpackage->ptex = d_ptex;

			d_pedgespanpackage->sfrac = d_sfrac;
			d_pedgespanpackage->tfrac = d_tfrac;

		// FIXME: need to clamp l, s, t, at both ends?
			d_pedgespanpackage->light = d_light;
			d_pedgespanpackage->zi = d_zi;

			d_pedgespanpackage++;
		}
		else
		{
			R_PolysetSetUpForLineScan(plefttop[0], plefttop[1],
								  pleftbottom[0], pleftbottom[1]);

			d_pdestbasestep = r_screenwidth + ubasestep;
			d_pdestextrastep = d_pdestbasestep + 1;

//#if	id386ALIAS
#if id386
			if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
			{
				d_pzbasestep = (d_zwidth + ubasestep) << 1;
				d_pzextrastep = d_pzbasestep + 2;
			}
//#else
			else
#endif
			{
				d_pzbasestep = d_zwidth + ubasestep;
				d_pzextrastep = d_pzbasestep + 1;
			}
//#endif

			if (ubasestep < 0)
				working_lstepx = r_lstepx - 1;
			else
				working_lstepx = r_lstepx;

			d_countextrastep = ubasestep + 1;
			d_ptexbasestep = ((r_sstepy + r_sstepx * ubasestep) >> 16) +
					((r_tstepy + r_tstepx * ubasestep) >> 16) *
					r_affinetridesc.skinwidth;
//#if	id386ALIAS
#if id386
			if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
			{
				d_sfracbasestep = (r_sstepy + r_sstepx * ubasestep) << 16;
				d_tfracbasestep = (r_tstepy + r_tstepx * ubasestep) << 16;
			}
//#else
			else
#endif
			{
				d_sfracbasestep = (r_sstepy + r_sstepx * ubasestep) & 0xFFFF;
				d_tfracbasestep = (r_tstepy + r_tstepx * ubasestep) & 0xFFFF;
			}
//#endif
			d_lightbasestep = r_lstepy + working_lstepx * ubasestep;
			d_zibasestep = r_zistepy + r_zistepx * ubasestep;

			d_ptexextrastep = ((r_sstepy + r_sstepx * d_countextrastep) >> 16) +
					((r_tstepy + r_tstepx * d_countextrastep) >> 16) *
					r_affinetridesc.skinwidth;
//#if	id386ALIAS
#if id386
			if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
			{
				d_sfracextrastep = ((r_sstepy+r_sstepx*d_countextrastep) & 0xFFFF)<<16;
				d_tfracextrastep = ((r_tstepy+r_tstepx*d_countextrastep) & 0xFFFF)<<16;
			}
			else
#endif
//#endif
			{
				d_sfracextrastep = (r_sstepy+r_sstepx*d_countextrastep) & 0xFFFF;
				d_tfracextrastep = (r_tstepy+r_tstepx*d_countextrastep) & 0xFFFF;
			}
//#endif
			d_lightextrastep = d_lightbasestep + working_lstepx;
			d_ziextrastep = d_zibasestep + r_zistepx;

#if id386
			if ( d_pdrawspans == R_PolysetDrawSpans8_Opaque )
			{
				R_PolysetScanLeftEdge (height);
			}
			else
#endif
			{
				R_PolysetScanLeftEdge_C(height);
			}
		}
	}

// scan out the top (and possibly only) part of the right edge, updating the
// count field
	d_pedgespanpackage = a_spans;

	R_PolysetSetUpForLineScan(prighttop[0], prighttop[1],
						  prightbottom[0], prightbottom[1]);
	d_aspancount = 0;
	d_countextrastep = ubasestep + 1;
	originalcount = a_spans[initialrightheight].count;
	a_spans[initialrightheight].count = -999999; // mark end of the spanpackages
	(*d_pdrawspans) (a_spans);

// scan out the bottom part of the right edge, if it exists
	if (pedgetable->numrightedges == 2)
	{
		int				height;
		spanpackage_t	*pstart;

		pstart = a_spans + initialrightheight;
		pstart->count = originalcount;

		d_aspancount = prightbottom[0] - prighttop[0];

		prighttop = prightbottom;
		prightbottom = pedgetable->prightedgevert2;

		height = prightbottom[1] - prighttop[1];

		R_PolysetSetUpForLineScan(prighttop[0], prighttop[1],
							  prightbottom[0], prightbottom[1]);

		d_countextrastep = ubasestep + 1;
		a_spans[initialrightheight + height].count = -999999;
											// mark end of the spanpackages
		(*d_pdrawspans) (pstart);
	}
}


/*
================
R_PolysetSetEdgeTable
================
*/
void R_PolysetSetEdgeTable (void)
{
	int			edgetableindex;

	edgetableindex = 0;	// assume the vertices are already in
						//  top to bottom order

//
// determine which edges are right & left, and the order in which
// to rasterize them
//
	if (r_p0[1] >= r_p1[1])
	{
		if (r_p0[1] == r_p1[1])
		{
			if (r_p0[1] < r_p2[1])
				pedgetable = &edgetables[2];
			else
				pedgetable = &edgetables[5];

			return;
		}
		else
		{
			edgetableindex = 1;
		}
	}

	if (r_p0[1] == r_p2[1])
	{
		if (edgetableindex)
			pedgetable = &edgetables[8];
		else
			pedgetable = &edgetables[9];

		return;
	}
	else if (r_p1[1] == r_p2[1])
	{
		if (edgetableindex)
			pedgetable = &edgetables[10];
		else
			pedgetable = &edgetables[11];

		return;
	}

	if (r_p0[1] > r_p2[1])
		edgetableindex += 2;

	if (r_p1[1] > r_p2[1])
		edgetableindex += 4;

	pedgetable = &edgetables[edgetableindex];
}


