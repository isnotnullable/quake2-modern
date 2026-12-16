/*
** r_simd.c: SIMD versions of the software renderer's hottest loops
**
** Every version gives the same pixels as the C code, bit for bit: the C code
** stays the reference, and sw_simd 0 uses it.
**
**   sw_simd -1  auto (default): the fastest version this CPU has, timed at
**               start-up on a short synthetic run
**   sw_simd 0   C only
**   sw_simd 1   SSE2 (every x86 CPU the game runs on, Bulldozer included),
**               with the fill and model skins in SSE4.1 where the CPU has it
**   sw_simd 2   AVX2 (Haswell / Zen and newer); falls back to SSE2 without it
**
** The builds target SSE2, so the SSE2 code needs nothing at run time; the
** AVX2 and SSE4.1 code is compiled for them function by function and only called when
** the CPU and the OS support it.
*/

#include "r_local.h"

#if defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) || defined(_M_X64)
#define SIMD_X86 1
#include <emmintrin.h>
#include <smmintrin.h>
#include <immintrin.h>
#ifdef _MSC_VER
#include <intrin.h>
#define TARGET_AVX2
#define TARGET_SSE41
#else
#include <cpuid.h>
#define TARGET_AVX2 __attribute__((target("avx2")))
#define TARGET_SSE41 __attribute__((target("sse4.1")))
#endif
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

cvar_t		*sw_simd;
int			r_simd_level;			// 0 C, 1 SSE2, 2 AVX2: what is in use
int			r_simd_cpu;				// the most this CPU can run
tc_bilerp_fn_t	tc_bilerp_run;		// NULL: the C loop in D_DrawSpans16_TC_P
tc_compose_fn_t	tc_compose_row;		// NULL: the C loops in TC_ComposeBand
tc_pal_fn_t		tc_pal_row;
tc_fillrow_fn_t	tc_fill_row;		// NULL: the C loop in R_TC_FillSurface
tc_aliasrun_fn_t	tc_alias_run;	// NULL: the C loop in R_AliasSpans_S

static int	r_simd_sse41;			// the CPU has SSE4.1 (for the four-pixel fill and model skins)

#ifdef SIMD_X86

/*
=================
TC_BilerpRun_SSE2

The inner loop of D_DrawSpans16_TC_P, four pixels a step: the 8-bit texel,
then the bilinear 32-bit pixel with the same integer weights as the C code
(each channel times 256-f and f, shifted down 8, across then down).  The
lanes past the end of a short run repeat its last pixel, so no lane reads
anything the C loop wouldn't.
=================
*/
static void TC_BilerpRun_SSE2 (const byte *pbase, const unsigned *pbase32, int cw, int maxx, int maxy,
	fixed16_t s, fixed16_t t, fixed16_t sstep, fixed16_t tstep, int n,
	byte *pdest, byte *pindex8, unsigned *pdest32, unsigned tag)
{
	const __m128i	zero = _mm_setzero_si128 ();
	const __m128i	w256 = _mm_set1_epi16 (256);
	const __m128i	r128 = _mm_set1_epi16 (128);	// round to nearest, as GPUs filter
	const __m128i	half = _mm_set1_epi32 (0x8000);
	const __m128i	ff = _mm_set1_epi32 (0xFF);
	const __m128i	vmaxx = _mm_set1_epi32 (maxx), vmaxy = _mm_set1_epi32 (maxy);
	const __m128i	vtag = _mm_set1_epi32 ((int)tag);
	const __m128i	rgb = _mm_set1_epi32 (0x00FFFFFF);
	int				i;

	for (i=0 ; i<n ; i+=4)
	{
		int			m = n - i < 4 ? n - i : 4, k;
		__m128i		vs, vt, x0, y0, x1, y1, fx, fy;
		int			ls[4], lt[4];
		unsigned	c[4][4];
		int			ax0[4], ay0[4], ax1[4], ay1[4];

		for (k=0 ; k<4 ; k++)
		{
			int j = i + (k < m ? k : m - 1);
			ls[k] = s + j*sstep;
			lt[k] = t + j*tstep;
		}
		for (k=0 ; k<m ; k++)
			pdest[i+k] = pindex8[i+k] = pbase[(ls[k] >> 16) + (lt[k] >> 16) * cw];

		vs = _mm_sub_epi32 (_mm_loadu_si128 ((const __m128i *)ls), half);
		vs = _mm_andnot_si128 (_mm_srai_epi32 (vs, 31), vs);		// max (s - 0.5, 0)
		vt = _mm_sub_epi32 (_mm_loadu_si128 ((const __m128i *)lt), half);
		vt = _mm_andnot_si128 (_mm_srai_epi32 (vt, 31), vt);
		x0 = _mm_srai_epi32 (vs, 16);
		y0 = _mm_srai_epi32 (vt, 16);
		fx = _mm_and_si128 (_mm_srai_epi32 (vs, 8), ff);
		fy = _mm_and_si128 (_mm_srai_epi32 (vt, 8), ff);
		x1 = _mm_sub_epi32 (x0, _mm_cmplt_epi32 (x0, vmaxx));		// x0 < maxx ? x0 + 1 : x0
		y1 = _mm_sub_epi32 (y0, _mm_cmplt_epi32 (y0, vmaxy));
		_mm_storeu_si128 ((__m128i *)ax0, x0);	_mm_storeu_si128 ((__m128i *)ay0, y0);
		_mm_storeu_si128 ((__m128i *)ax1, x1);	_mm_storeu_si128 ((__m128i *)ay1, y1);
		for (k=0 ; k<4 ; k++)
		{
			const unsigned *r0 = pbase32 + ay0[k]*cw, *r1 = pbase32 + ay1[k]*cw;
			c[0][k] = r0[ax0[k]];	c[1][k] = r0[ax1[k]];
			c[2][k] = r1[ax0[k]];	c[3][k] = r1[ax1[k]];
		}
		{
			__m128i	c00 = _mm_loadu_si128 ((const __m128i *)c[0]);
			__m128i	c01 = _mm_loadu_si128 ((const __m128i *)c[1]);
			__m128i	c10 = _mm_loadu_si128 ((const __m128i *)c[2]);
			__m128i	c11 = _mm_loadu_si128 ((const __m128i *)c[3]);
			// 16-bit weights, each pixel's over its four channel lanes
			__m128i	fx16 = _mm_packs_epi32 (fx, fx), fy16 = _mm_packs_epi32 (fy, fy);
			__m128i	fxa = _mm_unpacklo_epi16 (fx16, fx16), fya = _mm_unpacklo_epi16 (fy16, fy16);
			__m128i	fxl = _mm_unpacklo_epi32 (fxa, fxa), fxh = _mm_unpackhi_epi32 (fxa, fxa);
			__m128i	fyl = _mm_unpacklo_epi32 (fya, fya), fyh = _mm_unpackhi_epi32 (fya, fya);
			__m128i	ifxl = _mm_sub_epi16 (w256, fxl), ifxh = _mm_sub_epi16 (w256, fxh);
			__m128i	ifyl = _mm_sub_epi16 (w256, fyl), ifyh = _mm_sub_epi16 (w256, fyh);
			__m128i	lo, hi, top, bot;

			// a*(256-f) + b*f is at most 255*256: fits an unsigned 16-bit lane
			top = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (c00, zero), ifxl), _mm_mullo_epi16 (_mm_unpacklo_epi8 (c01, zero), fxl)), r128), 8);
			bot = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (c10, zero), ifxl), _mm_mullo_epi16 (_mm_unpacklo_epi8 (c11, zero), fxl)), r128), 8);
			lo = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (top, ifyl), _mm_mullo_epi16 (bot, fyl)), r128), 8);
			top = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (c00, zero), ifxh), _mm_mullo_epi16 (_mm_unpackhi_epi8 (c01, zero), fxh)), r128), 8);
			bot = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (c10, zero), ifxh), _mm_mullo_epi16 (_mm_unpackhi_epi8 (c11, zero), fxh)), r128), 8);
			hi = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (top, ifyh), _mm_mullo_epi16 (bot, fyh)), r128), 8);
			lo = _mm_or_si128 (_mm_and_si128 (_mm_packus_epi16 (lo, hi), rgb), vtag);
			if (m == 4)
				_mm_storeu_si128 ((__m128i *)(pdest32 + i), lo);
			else
			{
				unsigned o[4];
				_mm_storeu_si128 ((__m128i *)o, lo);
				for (k=0 ; k<m ; k++)
					pdest32[i+k] = o[k];
			}
		}
	}
}

/*
=================
TC_BilerpRun_AVX2

The same, eight pixels a step, with the four texels of every pixel read by
gathers.
=================
*/
TARGET_AVX2
static void TC_BilerpRun_AVX2 (const byte *pbase, const unsigned *pbase32, int cw, int maxx, int maxy,
	fixed16_t s, fixed16_t t, fixed16_t sstep, fixed16_t tstep, int n,
	byte *pdest, byte *pindex8, unsigned *pdest32, unsigned tag)
{
	const __m256i	zero = _mm256_setzero_si256 ();
	const __m256i	w256 = _mm256_set1_epi16 (256);
	const __m256i	r128 = _mm256_set1_epi16 (128);	// round to nearest, as GPUs filter
	const __m256i	half = _mm256_set1_epi32 (0x8000);
	const __m256i	ff = _mm256_set1_epi32 (0xFF);
	const __m256i	vmaxx = _mm256_set1_epi32 (maxx), vmaxy = _mm256_set1_epi32 (maxy);
	const __m256i	vcw = _mm256_set1_epi32 (cw);
	const __m256i	vtag = _mm256_set1_epi32 ((int)tag);
	const __m256i	rgb = _mm256_set1_epi32 (0x00FFFFFF);
	const __m256i	lane = _mm256_setr_epi32 (0, 1, 2, 3, 4, 5, 6, 7);
	const __m256i	one = _mm256_set1_epi32 (1);
	const __m256i	vsstep = _mm256_set1_epi32 (sstep), vtstep = _mm256_set1_epi32 (tstep);
	int				i;

	for (i=0 ; i<n ; i+=8)
	{
		int			m = n - i < 8 ? n - i : 8, k;
		__m256i		j = _mm256_min_epi32 (lane, _mm256_set1_epi32 (m - 1));
		__m256i		vs0 = _mm256_add_epi32 (_mm256_set1_epi32 (s + i*sstep), _mm256_mullo_epi32 (j, vsstep));
		__m256i		vt0 = _mm256_add_epi32 (_mm256_set1_epi32 (t + i*tstep), _mm256_mullo_epi32 (j, vtstep));
		__m256i		vs, vt, x0, y0, x1, y1, fx, fy, o0, o1;
		int			idx[8];

		_mm256_storeu_si256 ((__m256i *)idx, _mm256_add_epi32 (_mm256_srai_epi32 (vs0, 16),
			_mm256_mullo_epi32 (_mm256_srai_epi32 (vt0, 16), vcw)));
		for (k=0 ; k<m ; k++)
			pdest[i+k] = pindex8[i+k] = pbase[idx[k]];

		vs = _mm256_max_epi32 (_mm256_sub_epi32 (vs0, half), zero);
		vt = _mm256_max_epi32 (_mm256_sub_epi32 (vt0, half), zero);
		x0 = _mm256_srai_epi32 (vs, 16);
		y0 = _mm256_srai_epi32 (vt, 16);
		fx = _mm256_and_si256 (_mm256_srai_epi32 (vs, 8), ff);
		fy = _mm256_and_si256 (_mm256_srai_epi32 (vt, 8), ff);
		x1 = _mm256_min_epi32 (_mm256_add_epi32 (x0, one), _mm256_max_epi32 (x0, vmaxx));
		y1 = _mm256_min_epi32 (_mm256_add_epi32 (y0, one), _mm256_max_epi32 (y0, vmaxy));
		o0 = _mm256_mullo_epi32 (y0, vcw);
		o1 = _mm256_mullo_epi32 (y1, vcw);
		{
			__m256i	c00 = _mm256_i32gather_epi32 ((const int *)pbase32, _mm256_add_epi32 (o0, x0), 4);
			__m256i	c01 = _mm256_i32gather_epi32 ((const int *)pbase32, _mm256_add_epi32 (o0, x1), 4);
			__m256i	c10 = _mm256_i32gather_epi32 ((const int *)pbase32, _mm256_add_epi32 (o1, x0), 4);
			__m256i	c11 = _mm256_i32gather_epi32 ((const int *)pbase32, _mm256_add_epi32 (o1, x1), 4);
			// in each 128-bit half the SSE2 layout: pixels 0-3, then 4-7
			__m256i	fx16 = _mm256_packs_epi32 (fx, fx), fy16 = _mm256_packs_epi32 (fy, fy);
			__m256i	fxa = _mm256_unpacklo_epi16 (fx16, fx16), fya = _mm256_unpacklo_epi16 (fy16, fy16);
			__m256i	fxl = _mm256_unpacklo_epi32 (fxa, fxa), fxh = _mm256_unpackhi_epi32 (fxa, fxa);
			__m256i	fyl = _mm256_unpacklo_epi32 (fya, fya), fyh = _mm256_unpackhi_epi32 (fya, fya);
			__m256i	ifxl = _mm256_sub_epi16 (w256, fxl), ifxh = _mm256_sub_epi16 (w256, fxh);
			__m256i	ifyl = _mm256_sub_epi16 (w256, fyl), ifyh = _mm256_sub_epi16 (w256, fyh);
			__m256i	lo, hi, top, bot;

			top = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c00, zero), ifxl), _mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c01, zero), fxl)), r128), 8);
			bot = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c10, zero), ifxl), _mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c11, zero), fxl)), r128), 8);
			lo = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (top, ifyl), _mm256_mullo_epi16 (bot, fyl)), r128), 8);
			top = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c00, zero), ifxh), _mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c01, zero), fxh)), r128), 8);
			bot = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c10, zero), ifxh), _mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c11, zero), fxh)), r128), 8);
			hi = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (top, ifyh), _mm256_mullo_epi16 (bot, fyh)), r128), 8);
			lo = _mm256_or_si256 (_mm256_and_si256 (_mm256_packus_epi16 (lo, hi), rgb), vtag);
			if (m == 8)
				_mm256_storeu_si256 ((__m256i *)(pdest32 + i), lo);
			else
			{
				unsigned o[8];
				_mm256_storeu_si256 ((__m256i *)o, lo);
				for (k=0 ; k<m ; k++)
					pdest32[i+k] = o[k];
			}
		}
	}
}

/*
=================
TC_ComposeRow_AVX2 / TC_PalRow_AVX2

One row of TC_ComposeBand (r_tc.c), eight pixels a step: a true-colour
pixel still tagged this frame and still under the same 8-bit pixel goes
through the gamma tables, any other through the 8-bit palette.  The tables
are read by gathers; the same values as the C loop.
=================
*/
TARGET_AVX2
static void TC_ComposeRow_AVX2 (unsigned *d, const byte *s8, const byte *i8, const unsigned *tc, int w,
	unsigned tag, const unsigned *gr, const unsigned *gg, const unsigned *gb, const unsigned *pal8)
{
	const __m256i	ff = _mm256_set1_epi32 (0xFF);
	const __m256i	vtag = _mm256_set1_epi32 ((int)tag);
	int				x = 0;

	for ( ; x + 8 <= w ; x += 8)
	{
		__m256i	v = _mm256_loadu_si256 ((const __m256i *)(tc + x));
		__m256i	a = _mm256_cvtepu8_epi32 (_mm_loadl_epi64 ((const __m128i *)(s8 + x)));
		__m256i	b = _mm256_cvtepu8_epi32 (_mm_loadl_epi64 ((const __m128i *)(i8 + x)));
		__m256i	m = _mm256_and_si256 (_mm256_cmpeq_epi32 (_mm256_srli_epi32 (v, 24), vtag), _mm256_cmpeq_epi32 (a, b));
		int		mm = _mm256_movemask_ps (_mm256_castsi256_ps (m));
		__m256i	out;

		if (mm == 0xFF)
			out = _mm256_or_si256 (_mm256_or_si256 (
				_mm256_i32gather_epi32 ((const int *)gr, _mm256_and_si256 (_mm256_srli_epi32 (v, 16), ff), 4),
				_mm256_i32gather_epi32 ((const int *)gg, _mm256_and_si256 (_mm256_srli_epi32 (v, 8), ff), 4)),
				_mm256_i32gather_epi32 ((const int *)gb, _mm256_and_si256 (v, ff), 4));
		else if (mm == 0)
			out = _mm256_i32gather_epi32 ((const int *)pal8, a, 4);
		else
		{
			__m256i t = _mm256_or_si256 (_mm256_or_si256 (
				_mm256_i32gather_epi32 ((const int *)gr, _mm256_and_si256 (_mm256_srli_epi32 (v, 16), ff), 4),
				_mm256_i32gather_epi32 ((const int *)gg, _mm256_and_si256 (_mm256_srli_epi32 (v, 8), ff), 4)),
				_mm256_i32gather_epi32 ((const int *)gb, _mm256_and_si256 (v, ff), 4));
			out = _mm256_blendv_epi8 (_mm256_i32gather_epi32 ((const int *)pal8, a, 4), t, m);
		}
		_mm256_storeu_si256 ((__m256i *)(d + x), out);
	}
	for ( ; x<w ; x++)
	{
		unsigned v = tc[x];
		if ((v >> 24) == tag && s8[x] == i8[x])
			d[x] = gr[(v >> 16) & 0xFF] | gg[(v >> 8) & 0xFF] | gb[v & 0xFF];
		else
			d[x] = pal8[s8[x]];
	}
}

TARGET_AVX2
static void TC_PalRow_AVX2 (unsigned *d, const byte *s8, int w, const unsigned *pal)
{
	int x = 0;

	for ( ; x + 8 <= w ; x += 8)
		_mm256_storeu_si256 ((__m256i *)(d + x), _mm256_i32gather_epi32 ((const int *)pal,
			_mm256_cvtepu8_epi32 (_mm_loadl_epi64 ((const __m128i *)(s8 + x))), 4));
	for ( ; x<w ; x++)
		d[x] = pal[s8[x]];
}

/*
=================
TC_FillRow_AVX2

One texel row of R_TC_FillSurface (r_tc.c), eight texels a step: the
palette colour times the light, interpolated across the row's lightmap
columns (rowr/g/b), as the C loop does it.  Fullbright colours keep the
palette colour.  Needs smax >= 8.
=================
*/
TARGET_AVX2
static void TC_FillRow_AVX2 (unsigned *dest, const byte *srow, int smax, int sx, int w, int bshift,
	const int *rowr, const int *rowg, const int *rowb)
{
	const __m256i	lane = _mm256_setr_epi32 (0, 1, 2, 3, 4, 5, 6, 7);
	const __m256i	ff = _mm256_set1_epi32 (0xFF);
	const __m256i	v255 = _mm256_set1_epi32 (255);
	const __m256i	v128 = _mm256_set1_epi32 (128);
	const __m256i	one = _mm256_set1_epi32 (1);
	const __m256i	fmask = _mm256_set1_epi32 ((1 << bshift) - 1);
	const __m128i	vbshift = _mm_cvtsi32_si128 (bshift);
	const __m128i	vbshift1 = _mm_cvtsi32_si128 (bshift + 1);	// light at texel centres: (2 fx + 1) / 2 bs, rounded
	const __m256i	vhalf = _mm256_set1_epi32 (1 << bshift);
	int				x = 0;

	for ( ; x + 8 <= w ; x += 8)
	{
		__m256i		vx = _mm256_add_epi32 (_mm256_set1_epi32 (x), lane);
		__m256i		lx = _mm256_srl_epi32 (vx, vbshift);
		__m256i		fx = _mm256_and_si256 (vx, fmask);
		__m256i		fx2 = _mm256_add_epi32 (_mm256_add_epi32 (fx, fx), one);
		__m256i		lx1 = _mm256_add_epi32 (lx, one);
		__m256i		tex, p, r, g, b, l0, l1, fb;
		byte		t8[8];
		const byte	*ts;

		if (sx + 8 <= smax)
			ts = srow + sx;
		else
		{
			int k, j = sx;
			for (k=0 ; k<8 ; k++)
			{
				t8[k] = srow[j];
				if (++j >= smax)
					j = 0;
			}
			ts = t8;
		}
		sx += 8;
		if (sx >= smax)
			sx -= smax;

		tex = _mm256_cvtepu8_epi32 (_mm_loadl_epi64 ((const __m128i *)ts));
		p = _mm256_i32gather_epi32 ((const int *)tc_wallpal, tex, 4);
		r = _mm256_and_si256 (p, ff);
		g = _mm256_and_si256 (_mm256_srli_epi32 (p, 8), ff);
		b = _mm256_and_si256 (_mm256_srli_epi32 (p, 16), ff);

		// light: row[lx] + (((row[lx+1] - row[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1)), per channel
		l0 = _mm256_i32gather_epi32 (rowr, lx, 4);	l1 = _mm256_i32gather_epi32 (rowr, lx1, 4);
		l0 = _mm256_add_epi32 (l0, _mm256_sra_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (_mm256_sub_epi32 (l1, l0), fx2), vhalf), vbshift1));
		l0 = _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (r, l0), v128), 8), v255);
		fb = _mm256_cmpeq_epi32 (_mm256_and_si256 (_mm256_i32gather_epi32 ((const int *)tc_wallfb, tex, 1), ff), one);
		r = _mm256_blendv_epi8 (l0, r, fb);

		l0 = _mm256_i32gather_epi32 (rowg, lx, 4);	l1 = _mm256_i32gather_epi32 (rowg, lx1, 4);
		l0 = _mm256_add_epi32 (l0, _mm256_sra_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (_mm256_sub_epi32 (l1, l0), fx2), vhalf), vbshift1));
		l0 = _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (g, l0), v128), 8), v255);
		g = _mm256_blendv_epi8 (l0, g, fb);

		l0 = _mm256_i32gather_epi32 (rowb, lx, 4);	l1 = _mm256_i32gather_epi32 (rowb, lx1, 4);
		l0 = _mm256_add_epi32 (l0, _mm256_sra_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (_mm256_sub_epi32 (l1, l0), fx2), vhalf), vbshift1));
		l0 = _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (b, l0), v128), 8), v255);
		b = _mm256_blendv_epi8 (l0, b, fb);

		_mm256_storeu_si256 ((__m256i *)(dest + x), _mm256_or_si256 (_mm256_or_si256 (
			_mm256_slli_epi32 (r, 16), _mm256_slli_epi32 (g, 8)), b));
	}
	for ( ; x<w ; x++)
	{
		int			lx = x >> bshift, fx = x & ((1 << bshift) - 1);
		int			tex = srow[sx];
		unsigned	p = tc_wallpal[tex];
		int			r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;

		if (!tc_wallfb[tex])
		{
			int lr = rowr[lx] + (((rowr[lx+1] - rowr[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			int lg = rowg[lx] + (((rowg[lx+1] - rowg[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			int lb = rowb[lx] + (((rowb[lx+1] - rowb[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			r = (r * lr + 128) >> 8;	if (r > 255) r = 255;
			g = (g * lg + 128) >> 8;	if (g > 255) g = 255;
			b = (b * lb + 128) >> 8;	if (b > 255) b = 255;
		}
		dest[x] = (r << 16) | (g << 8) | b;
		if (++sx >= smax)
			sx = 0;
	}
}

/*
=================
TC_AliasRun_AVX2

One span of an opaque true-colour model (R_AliasSpans_S in r_polyse.c),
eight pixels a step.  The C loop steps the skin pointer and fractions one
pixel at a time; pixel k's are worked out directly (the fractions' carries
are whole divisions, as each step adds less than one).  Where the z test
passes: the 8-bit pixel, its depth, and the bilinear skin colour times the
light and tint, the same as the C loop.  The skin bytes and the colormap
are read one pixel at a time, only for pixels that pass, as C reads them.
=================
*/
TARGET_AVX2
static void TC_AliasRun_AVX2 (const tc_aliasrun_t *a, int count, byte *pdest, short *pz,
	const byte *ptex, int sfrac, int tfrac, int light, int zi)
{
	const __m256i	lane = _mm256_setr_epi32 (0, 1, 2, 3, 4, 5, 6, 7);
	const __m256i	zero = _mm256_setzero_si256 ();
	const __m256i	w256 = _mm256_set1_epi16 (256);
	const __m256i	ff = _mm256_set1_epi32 (0xFF);
	const __m256i	ffff = _mm256_set1_epi32 (0xFFFF);
	const __m256i	v255 = _mm256_set1_epi32 (255);
	const __m256i	vlast = _mm256_set1_epi32 (a->skinlast);
	const __m256i	vsw = _mm256_set1_epi32 (a->skinwidth);
	const __m256i	one = _mm256_set1_epi32 (1);
	const __m256i	vtag = _mm256_set1_epi32 ((int)(tc_tag << 24));
	const __m256i	t0 = _mm256_set1_epi32 (a->tint[0]), t1 = _mm256_set1_epi32 (a->tint[1]), t2 = _mm256_set1_epi32 (a->tint[2]);
	const __m256i	lcap = _mm256_set1_epi32 (tc_lightcap);
	const __m256i	r128 = _mm256_set1_epi16 (128), v128 = _mm256_set1_epi32 (128);	// round to nearest, as GPUs do
	const int		base = (int)(ptex - a->skin8);
	int				i;

	for (i=0 ; i<count ; i+=8)
	{
		int			m = count - i < 8 ? count - i : 8, k, mm;
		__m256i		vk = _mm256_add_epi32 (_mm256_set1_epi32 (i), lane);
		__m256i		vzi = _mm256_add_epi32 (_mm256_set1_epi32 (zi), _mm256_mullo_epi32 (vk, _mm256_set1_epi32 (a->zistepx)));
		__m256i		vz = _mm256_srai_epi32 (vzi, 16);
		__m256i		zb, pass, sacc, tacc, off, vl, i0, i1, i2, i3, fx, fy, fb, fac;
		short		zs[8];
		int			o[8], tex8[8], col8[8], ln[8];
		byte		*d = pdest + i;
		short		*z = pz + i;

		for (k=0 ; k<8 ; k++)
			zs[k] = k < m ? z[k] : 0x7FFF;
		zb = _mm256_cvtepi16_epi32 (_mm_loadu_si128 ((const __m128i *)zs));
		pass = _mm256_andnot_si256 (_mm256_cmpgt_epi32 (zb, vz), _mm256_cmpgt_epi32 (_mm256_set1_epi32 (m), lane));
		mm = _mm256_movemask_ps (_mm256_castsi256_ps (pass));
		if (!mm)
			continue;

		sacc = _mm256_add_epi32 (_mm256_set1_epi32 (sfrac), _mm256_mullo_epi32 (vk, _mm256_set1_epi32 (a->sstepxfrac)));
		tacc = _mm256_add_epi32 (_mm256_set1_epi32 (tfrac), _mm256_mullo_epi32 (vk, _mm256_set1_epi32 (a->tstepxfrac)));
		off = _mm256_add_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (vk, _mm256_set1_epi32 (a->ststepxwhole)),
			_mm256_srli_epi32 (sacc, 16)), _mm256_mullo_epi32 (_mm256_srli_epi32 (tacc, 16), vsw));
		vl = _mm256_add_epi32 (_mm256_set1_epi32 (light), _mm256_mullo_epi32 (vk, _mm256_set1_epi32 (a->lstepx)));
		_mm256_storeu_si256 ((__m256i *)o, off);
		_mm256_storeu_si256 ((__m256i *)ln, vl);
		{
			int zz[8];
			_mm256_storeu_si256 ((__m256i *)zz, vz);
			for (k=0 ; k<m ; k++)
				if (mm & (1 << k))
				{
					tex8[k] = ptex[o[k]];
					col8[k] = a->colormap[tex8[k] + (ln[k] & 0xFF00)];
					d[k] = (byte)col8[k];
					z[k] = (short)zz[k];
				}
				else
					tex8[k] = col8[k] = 0;
			for ( ; k<8 ; k++)
				tex8[k] = col8[k] = 0;
		}

		// the skin texels, clamped to the skin as the C code does
		i0 = _mm256_add_epi32 (_mm256_set1_epi32 (base), off);
		i0 = _mm256_max_epi32 (_mm256_min_epi32 (i0, vlast), zero);
		i1 = _mm256_min_epi32 (_mm256_add_epi32 (i0, one), vlast);
		i2 = _mm256_min_epi32 (_mm256_add_epi32 (i0, vsw), vlast);
		i3 = _mm256_min_epi32 (_mm256_add_epi32 (i2, one), vlast);
		fx = _mm256_and_si256 (_mm256_srli_epi32 (_mm256_and_si256 (sacc, ffff), 8), ff);
		fy = _mm256_and_si256 (_mm256_srli_epi32 (_mm256_and_si256 (tacc, ffff), 8), ff);
		{
			__m256i	c00 = _mm256_mask_i32gather_epi32 (zero, (const int *)a->skin32, i0, pass, 4);
			__m256i	c01 = _mm256_mask_i32gather_epi32 (zero, (const int *)a->skin32, i1, pass, 4);
			__m256i	c10 = _mm256_mask_i32gather_epi32 (zero, (const int *)a->skin32, i2, pass, 4);
			__m256i	c11 = _mm256_mask_i32gather_epi32 (zero, (const int *)a->skin32, i3, pass, 4);
			__m256i	fx16 = _mm256_packs_epi32 (fx, fx), fy16 = _mm256_packs_epi32 (fy, fy);
			__m256i	fxa = _mm256_unpacklo_epi16 (fx16, fx16), fya = _mm256_unpacklo_epi16 (fy16, fy16);
			__m256i	fxl = _mm256_unpacklo_epi32 (fxa, fxa), fxh = _mm256_unpackhi_epi32 (fxa, fxa);
			__m256i	fyl = _mm256_unpacklo_epi32 (fya, fya), fyh = _mm256_unpackhi_epi32 (fya, fya);
			__m256i	ifxl = _mm256_sub_epi16 (w256, fxl), ifxh = _mm256_sub_epi16 (w256, fxh);
			__m256i	ifyl = _mm256_sub_epi16 (w256, fyl), ifyh = _mm256_sub_epi16 (w256, fyh);
			__m256i	lo, hi, top, bot, c, r, g, b, vt8, vc8;
			int		ofs = (int)(d - a->viewbuffer);

			top = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c00, zero), ifxl), _mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c01, zero), fxl)), r128), 8);
			bot = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c10, zero), ifxl), _mm256_mullo_epi16 (_mm256_unpacklo_epi8 (c11, zero), fxl)), r128), 8);
			lo = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (top, ifyl), _mm256_mullo_epi16 (bot, fyl)), r128), 8);
			top = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c00, zero), ifxh), _mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c01, zero), fxh)), r128), 8);
			bot = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c10, zero), ifxh), _mm256_mullo_epi16 (_mm256_unpackhi_epi8 (c11, zero), fxh)), r128), 8);
			hi = _mm256_srli_epi16 (_mm256_add_epi16 (_mm256_add_epi16 (_mm256_mullo_epi16 (top, ifyh), _mm256_mullo_epi16 (bot, fyh)), r128), 8);
			c = _mm256_packus_epi16 (lo, hi);		// 0x00RRGGBB per pixel (alpha byte dropped below)
			r = _mm256_and_si256 (_mm256_srli_epi32 (c, 16), ff);
			g = _mm256_and_si256 (_mm256_srli_epi32 (c, 8), ff);
			b = _mm256_and_si256 (c, ff);

			vt8 = _mm256_loadu_si256 ((const __m256i *)tex8);
			vc8 = _mm256_loadu_si256 ((const __m256i *)col8);
			fb = _mm256_cmpeq_epi32 (_mm256_and_si256 (_mm256_i32gather_epi32 ((const int *)tc_wallfb, vt8, 1), ff), one);
			fac = _mm256_i32gather_epi32 (tc_fac, _mm256_and_si256 (_mm256_srai_epi32 (vl, 4), _mm256_set1_epi32 (1023)), 4);
			r = _mm256_blendv_epi8 (_mm256_min_epu32 (_mm256_srli_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (r, _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_mullo_epi32 (fac, t0), 8), lcap)), v128), 8), v255), r, fb);
			g = _mm256_blendv_epi8 (_mm256_min_epu32 (_mm256_srli_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (g, _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_mullo_epi32 (fac, t1), 8), lcap)), v128), 8), v255), g, fb);
			b = _mm256_blendv_epi8 (_mm256_min_epu32 (_mm256_srli_epi32 (_mm256_add_epi32 (_mm256_mullo_epi32 (b, _mm256_min_epi32 (_mm256_srai_epi32 (_mm256_mullo_epi32 (fac, t2), 8), lcap)), v128), 8), v255), b, fb);
			c = _mm256_or_si256 (_mm256_or_si256 (_mm256_slli_epi32 (r, 16), _mm256_slli_epi32 (g, 8)), _mm256_or_si256 (b, vtag));
			_mm256_maskstore_epi32 ((int *)(tc_buffer + ofs), pass, c);
			{
				int cc[8];
				_mm256_storeu_si256 ((__m256i *)cc, vc8);
				for (k=0 ; k<m ; k++)
					if (mm & (1 << k))
						tc_index8[ofs + k] = (byte)cc[k];
			}
		}
	}
}

/*
=================
TC_FillRow_SSE41 / TC_AliasRun_SSE41

TC_FillRow_AVX2 and TC_AliasRun_AVX2 four pixels a step, for CPUs without
AVX2 or with slow gathers (Zen 1, Zen+, Bulldozer): the table reads are
plain loads, the arithmetic the same.  SSE4.1 for the 32-bit multiplies,
blends and min/max; every x86 CPU since 2008 has it.
=================
*/
TARGET_SSE41
static void TC_FillRow_SSE41 (unsigned *dest, const byte *srow, int smax, int sx, int w, int bshift,
	const int *rowr, const int *rowg, const int *rowb)
{
	const __m128i	ff = _mm_set1_epi32 (0xFF);
	const __m128i	v255 = _mm_set1_epi32 (255);
	const __m128i	v128 = _mm_set1_epi32 (128);
	const __m128i	fmask = _mm_set1_epi32 ((1 << bshift) - 1);
	const __m128i	lane = _mm_setr_epi32 (0, 1, 2, 3);
	const __m128i	vbshift = _mm_cvtsi32_si128 (bshift);
	const __m128i	vbshift1 = _mm_cvtsi32_si128 (bshift + 1);
	const __m128i	vhalf = _mm_set1_epi32 (1 << bshift);
	int				x = 0;

	for ( ; x + 4 <= w ; x += 4)
	{
		int			t0, t1, t2, t3, l0, l1, l2, l3;
		__m128i		fx, fx2, p, r, g, b, a0, a1, fb;

		t0 = srow[sx];	if (++sx >= smax) sx = 0;
		t1 = srow[sx];	if (++sx >= smax) sx = 0;
		t2 = srow[sx];	if (++sx >= smax) sx = 0;
		t3 = srow[sx];	if (++sx >= smax) sx = 0;
		l0 = x >> bshift;	l1 = (x+1) >> bshift;	l2 = (x+2) >> bshift;	l3 = (x+3) >> bshift;
		fx = _mm_and_si128 (_mm_add_epi32 (_mm_set1_epi32 (x), lane), fmask);
		fx2 = _mm_add_epi32 (_mm_add_epi32 (fx, fx), _mm_set1_epi32 (1));
		p = _mm_setr_epi32 ((int)tc_wallpal[t0], (int)tc_wallpal[t1], (int)tc_wallpal[t2], (int)tc_wallpal[t3]);
		fb = _mm_cmpgt_epi32 (_mm_setr_epi32 (tc_wallfb[t0], tc_wallfb[t1], tc_wallfb[t2], tc_wallfb[t3]), _mm_setzero_si128 ());
		r = _mm_and_si128 (p, ff);
		g = _mm_and_si128 (_mm_srli_epi32 (p, 8), ff);
		b = _mm_and_si128 (_mm_srli_epi32 (p, 16), ff);

		// light: row[lx] + (((row[lx+1] - row[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1)), per channel
		a0 = _mm_setr_epi32 (rowr[l0], rowr[l1], rowr[l2], rowr[l3]);
		a1 = _mm_setr_epi32 (rowr[l0+1], rowr[l1+1], rowr[l2+1], rowr[l3+1]);
		a0 = _mm_add_epi32 (a0, _mm_sra_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (_mm_sub_epi32 (a1, a0), fx2), vhalf), vbshift1));
		r = _mm_blendv_epi8 (_mm_min_epi32 (_mm_srai_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (r, a0), v128), 8), v255), r, fb);

		a0 = _mm_setr_epi32 (rowg[l0], rowg[l1], rowg[l2], rowg[l3]);
		a1 = _mm_setr_epi32 (rowg[l0+1], rowg[l1+1], rowg[l2+1], rowg[l3+1]);
		a0 = _mm_add_epi32 (a0, _mm_sra_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (_mm_sub_epi32 (a1, a0), fx2), vhalf), vbshift1));
		g = _mm_blendv_epi8 (_mm_min_epi32 (_mm_srai_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (g, a0), v128), 8), v255), g, fb);

		a0 = _mm_setr_epi32 (rowb[l0], rowb[l1], rowb[l2], rowb[l3]);
		a1 = _mm_setr_epi32 (rowb[l0+1], rowb[l1+1], rowb[l2+1], rowb[l3+1]);
		a0 = _mm_add_epi32 (a0, _mm_sra_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (_mm_sub_epi32 (a1, a0), fx2), vhalf), vbshift1));
		b = _mm_blendv_epi8 (_mm_min_epi32 (_mm_srai_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (b, a0), v128), 8), v255), b, fb);

		_mm_storeu_si128 ((__m128i *)(dest + x), _mm_or_si128 (_mm_or_si128 (
			_mm_slli_epi32 (r, 16), _mm_slli_epi32 (g, 8)), b));
	}
	for ( ; x<w ; x++)
	{
		int			lx = x >> bshift, fx = x & ((1 << bshift) - 1);
		int			tex = srow[sx];
		unsigned	p = tc_wallpal[tex];
		int			r = p & 0xFF, g = (p >> 8) & 0xFF, b = (p >> 16) & 0xFF;

		if (!tc_wallfb[tex])
		{
			int lr = rowr[lx] + (((rowr[lx+1] - rowr[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			int lg = rowg[lx] + (((rowg[lx+1] - rowg[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			int lb = rowb[lx] + (((rowb[lx+1] - rowb[lx]) * (2*fx + 1) + (1 << bshift)) >> (bshift + 1));
			r = (r * lr + 128) >> 8;	if (r > 255) r = 255;
			g = (g * lg + 128) >> 8;	if (g > 255) g = 255;
			b = (b * lb + 128) >> 8;	if (b > 255) b = 255;
		}
		dest[x] = (r << 16) | (g << 8) | b;
		if (++sx >= smax)
			sx = 0;
	}
}

TARGET_SSE41
static void TC_AliasRun_SSE41 (const tc_aliasrun_t *a, int count, byte *pdest, short *pz,
	const byte *ptex, int sfrac, int tfrac, int light, int zi)
{
	const __m128i	lane = _mm_setr_epi32 (0, 1, 2, 3);
	const __m128i	zero = _mm_setzero_si128 ();
	const __m128i	w256 = _mm_set1_epi16 (256);
	const __m128i	ff = _mm_set1_epi32 (0xFF);
	const __m128i	ffff = _mm_set1_epi32 (0xFFFF);
	const __m128i	v255 = _mm_set1_epi32 (255);
	const __m128i	vlast = _mm_set1_epi32 (a->skinlast);
	const __m128i	vsw = _mm_set1_epi32 (a->skinwidth);
	const __m128i	one = _mm_set1_epi32 (1);
	const __m128i	vtag = _mm_set1_epi32 ((int)(tc_tag << 24));
	const __m128i	t0 = _mm_set1_epi32 (a->tint[0]), t1 = _mm_set1_epi32 (a->tint[1]), t2 = _mm_set1_epi32 (a->tint[2]);
	const __m128i	lcap = _mm_set1_epi32 (tc_lightcap);
	const __m128i	r128 = _mm_set1_epi16 (128), v128 = _mm_set1_epi32 (128);	// round to nearest, as GPUs do
	const int		base = (int)(ptex - a->skin8);
	const unsigned	*skin32 = a->skin32;
	int				i;

	for (i=0 ; i<count ; i+=4)
	{
		int			m = count - i < 4 ? count - i : 4, k, mm = 0;
		__m128i		vk = _mm_add_epi32 (_mm_set1_epi32 (i), lane);
		__m128i		sacc, tacc, off, vl, i0, i1, i2, i3, fx, fy, fb, fac;
		int			o[4], ln[4], j0[4], j1[4], j2[4], j3[4], fbv[4], fv[4];
		unsigned	c[4][4];
		int			cc[4];
		byte		*d = pdest + i;
		short		*z = pz + i;
		int			ofs = (int)(d - a->viewbuffer);

		// the z test, one pixel at a time (as C)
		for (k=0 ; k<m ; k++)
			if (((zi + (i + k) * a->zistepx) >> 16) >= z[k])
				mm |= 1 << k;
		if (!mm)
			continue;

		sacc = _mm_add_epi32 (_mm_set1_epi32 (sfrac), _mm_mullo_epi32 (vk, _mm_set1_epi32 (a->sstepxfrac)));
		tacc = _mm_add_epi32 (_mm_set1_epi32 (tfrac), _mm_mullo_epi32 (vk, _mm_set1_epi32 (a->tstepxfrac)));
		off = _mm_add_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (vk, _mm_set1_epi32 (a->ststepxwhole)),
			_mm_srli_epi32 (sacc, 16)), _mm_mullo_epi32 (_mm_srli_epi32 (tacc, 16), vsw));
		vl = _mm_add_epi32 (_mm_set1_epi32 (light), _mm_mullo_epi32 (vk, _mm_set1_epi32 (a->lstepx)));
		fac = _mm_and_si128 (_mm_srai_epi32 (vl, 4), _mm_set1_epi32 (1023));
		_mm_storeu_si128 ((__m128i *)o, off);
		_mm_storeu_si128 ((__m128i *)ln, vl);
		_mm_storeu_si128 ((__m128i *)fv, fac);

		// the skin texels, clamped to the skin as the C code does
		i0 = _mm_add_epi32 (_mm_set1_epi32 (base), off);
		i0 = _mm_max_epi32 (_mm_min_epi32 (i0, vlast), zero);
		i1 = _mm_min_epi32 (_mm_add_epi32 (i0, one), vlast);
		i2 = _mm_min_epi32 (_mm_add_epi32 (i0, vsw), vlast);
		i3 = _mm_min_epi32 (_mm_add_epi32 (i2, one), vlast);
		_mm_storeu_si128 ((__m128i *)j0, i0);	_mm_storeu_si128 ((__m128i *)j1, i1);
		_mm_storeu_si128 ((__m128i *)j2, i2);	_mm_storeu_si128 ((__m128i *)j3, i3);

		for (k=0 ; k<4 ; k++)
		{
			if (k < m && (mm & (1 << k)))
			{
				int tex8 = ptex[o[k]];
				cc[k] = a->colormap[tex8 + (ln[k] & 0xFF00)];
				d[k] = (byte)cc[k];
				z[k] = (short)((zi + (i + k) * a->zistepx) >> 16);
				fbv[k] = tc_wallfb[tex8];
				c[0][k] = skin32[j0[k]];	c[1][k] = skin32[j1[k]];
				c[2][k] = skin32[j2[k]];	c[3][k] = skin32[j3[k]];
				fv[k] = tc_fac[fv[k]];
			}
			else
			{
				cc[k] = fbv[k] = fv[k] = 0;
				c[0][k] = c[1][k] = c[2][k] = c[3][k] = 0;
			}
		}

		fx = _mm_and_si128 (_mm_srli_epi32 (_mm_and_si128 (sacc, ffff), 8), ff);
		fy = _mm_and_si128 (_mm_srli_epi32 (_mm_and_si128 (tacc, ffff), 8), ff);
		{
			__m128i	c00 = _mm_loadu_si128 ((const __m128i *)c[0]);
			__m128i	c01 = _mm_loadu_si128 ((const __m128i *)c[1]);
			__m128i	c10 = _mm_loadu_si128 ((const __m128i *)c[2]);
			__m128i	c11 = _mm_loadu_si128 ((const __m128i *)c[3]);
			__m128i	fx16 = _mm_packs_epi32 (fx, fx), fy16 = _mm_packs_epi32 (fy, fy);
			__m128i	fxa = _mm_unpacklo_epi16 (fx16, fx16), fya = _mm_unpacklo_epi16 (fy16, fy16);
			__m128i	fxl = _mm_unpacklo_epi32 (fxa, fxa), fxh = _mm_unpackhi_epi32 (fxa, fxa);
			__m128i	fyl = _mm_unpacklo_epi32 (fya, fya), fyh = _mm_unpackhi_epi32 (fya, fya);
			__m128i	ifxl = _mm_sub_epi16 (w256, fxl), ifxh = _mm_sub_epi16 (w256, fxh);
			__m128i	ifyl = _mm_sub_epi16 (w256, fyl), ifyh = _mm_sub_epi16 (w256, fyh);
			__m128i	lo, hi, top, bot, cv, r, g, b;
			unsigned	out[4];

			top = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (c00, zero), ifxl), _mm_mullo_epi16 (_mm_unpacklo_epi8 (c01, zero), fxl)), r128), 8);
			bot = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpacklo_epi8 (c10, zero), ifxl), _mm_mullo_epi16 (_mm_unpacklo_epi8 (c11, zero), fxl)), r128), 8);
			lo = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (top, ifyl), _mm_mullo_epi16 (bot, fyl)), r128), 8);
			top = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (c00, zero), ifxh), _mm_mullo_epi16 (_mm_unpackhi_epi8 (c01, zero), fxh)), r128), 8);
			bot = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (_mm_unpackhi_epi8 (c10, zero), ifxh), _mm_mullo_epi16 (_mm_unpackhi_epi8 (c11, zero), fxh)), r128), 8);
			hi = _mm_srli_epi16 (_mm_add_epi16 (_mm_add_epi16 (_mm_mullo_epi16 (top, ifyh), _mm_mullo_epi16 (bot, fyh)), r128), 8);
			cv = _mm_packus_epi16 (lo, hi);
			r = _mm_and_si128 (_mm_srli_epi32 (cv, 16), ff);
			g = _mm_and_si128 (_mm_srli_epi32 (cv, 8), ff);
			b = _mm_and_si128 (cv, ff);

			fb = _mm_cmpgt_epi32 (_mm_loadu_si128 ((const __m128i *)fbv), zero);
			fac = _mm_loadu_si128 ((const __m128i *)fv);
			r = _mm_blendv_epi8 (_mm_min_epu32 (_mm_srli_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (r, _mm_min_epi32 (_mm_srai_epi32 (_mm_mullo_epi32 (fac, t0), 8), lcap)), v128), 8), v255), r, fb);
			g = _mm_blendv_epi8 (_mm_min_epu32 (_mm_srli_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (g, _mm_min_epi32 (_mm_srai_epi32 (_mm_mullo_epi32 (fac, t1), 8), lcap)), v128), 8), v255), g, fb);
			b = _mm_blendv_epi8 (_mm_min_epu32 (_mm_srli_epi32 (_mm_add_epi32 (_mm_mullo_epi32 (b, _mm_min_epi32 (_mm_srai_epi32 (_mm_mullo_epi32 (fac, t2), 8), lcap)), v128), 8), v255), b, fb);
			cv = _mm_or_si128 (_mm_or_si128 (_mm_slli_epi32 (r, 16), _mm_slli_epi32 (g, 8)), _mm_or_si128 (b, vtag));
			_mm_storeu_si128 ((__m128i *)out, cv);
			for (k=0 ; k<m ; k++)
				if (mm & (1 << k))
				{
					tc_buffer[ofs + k] = out[k];
					tc_index8[ofs + k] = (byte)cc[k];
				}
		}
	}
}

/* AVX2 needs the CPU flag and the OS saving the YMM registers (XGETBV) */

static int R_SimdDetect (void)
{
	unsigned	a, b, c, d;
	int			avx2 = 0;

#ifdef _MSC_VER
	int			r[4];
	__cpuid (r, 1);
	r_simd_sse41 = (r[2] >> 19) & 1;
	__cpuid (r, 0);
	if (r[0] >= 7)
	{
		__cpuid (r, 1);
		c = r[2];
		if ((c & (1u << 27)) && (c & (1u << 28)))	// OSXSAVE, AVX
		{
			unsigned long long xcr0 = _xgetbv (0);
			if ((xcr0 & 6) == 6)
			{
				__cpuidex (r, 7, 0);
				avx2 = (r[1] >> 5) & 1;
			}
		}
	}
#else
	if (__get_cpuid (1, &a, &b, &c, &d))
		r_simd_sse41 = (c >> 19) & 1;
	if (__get_cpuid_max (0, NULL) >= 7 && __get_cpuid (1, &a, &b, &c, &d)
		&& (c & (1u << 27)) && (c & (1u << 28)))
	{
		unsigned lo, hi;
		__asm__ __volatile__ ("xgetbv" : "=a" (lo), "=d" (hi) : "c" (0));
		if ((lo & 6) == 6)
		{
			__cpuid_count (7, 0, a, b, c, d);
			avx2 = (b >> 5) & 1;
		}
	}
#endif
	return avx2 ? 2 : 1;
}

#endif	// SIMD_X86

static double R_SimdNow (void)
{
	return R_Microseconds ();
}

/* the C loop, as a function, only to time it against the others */
static void TC_BilerpRun_C (const byte *pbase, const unsigned *pbase32, int cw, int maxx, int maxy,
	fixed16_t s, fixed16_t t, fixed16_t sstep, fixed16_t tstep, int n,
	byte *pdest, byte *pindex8, unsigned *pdest32, unsigned tag)
{
	do
	{
		int			ss, tt, x0, y0, x1, y1, fx, fy;
		unsigned	c00, c01, c10, c11, rb0, g0, rb1, g1, rb, g;

		*pdest++ = *pindex8++ = pbase[(s >> 16) + (t >> 16) * cw];
		ss = s - 0x8000;	if (ss < 0) ss = 0;
		tt = t - 0x8000;	if (tt < 0) tt = 0;
		x0 = ss >> 16;		y0 = tt >> 16;
		fx = (ss >> 8) & 0xFF;
		fy = (tt >> 8) & 0xFF;
		x1 = x0 < maxx ? x0 + 1 : x0;
		y1 = y0 < maxy ? y0 + 1 : y0;
		c00 = pbase32[y0*cw + x0];	c01 = pbase32[y0*cw + x1];
		c10 = pbase32[y1*cw + x0];	c11 = pbase32[y1*cw + x1];
		rb0 = (((c00 & 0xFF00FF) * (256 - fx) + (c01 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
		g0  = (((c00 & 0x00FF00) * (256 - fx) + (c01 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
		rb1 = (((c10 & 0xFF00FF) * (256 - fx) + (c11 & 0xFF00FF) * fx + 0x800080) >> 8) & 0xFF00FF;
		g1  = (((c10 & 0x00FF00) * (256 - fx) + (c11 & 0x00FF00) * fx + 0x008000) >> 8) & 0x00FF00;
		rb  = ((rb0 * (256 - fy) + rb1 * fy + 0x800080) >> 8) & 0xFF00FF;
		g   = ((g0  * (256 - fy) + g1  * fy + 0x008000) >> 8) & 0x00FF00;
		*pdest32++ = rb | g | tag;
		s += sstep;
		t += tstep;
	} while (--n > 0);
}

/*
Time fn on a fixed synthetic surface: runs of 16 with steps like a wall
seen at an angle.  Microseconds, the best of three.  Also checks that it
gives what the C loop gives; a version that doesn't is never picked.
*/
#define SIMD_TW		128
#define SIMD_RUNS	3000
static double R_SimdTime (tc_bilerp_fn_t fn, const byte *p8, const unsigned *p32, int *ok)
{
	static byte		d8[16], i8[16], r8[16], ri8[16];
	static unsigned	d32[16], r32[16];
	double			best = 1e30;
	int				rep, k;
	unsigned		seed = 1;

	*ok = 1;
	for (rep=0 ; rep<4 ; rep++)
	{
		double t0 = R_SimdNow ();
		for (k=0 ; k<SIMD_RUNS ; k++)
		{
			int s, t, ss, ts, n;
			seed = seed * 1664525 + 1013904223;
			s = (seed >> 8) % ((SIMD_TW - 40) << 16);
			t = (seed >> 3) % ((SIMD_TW - 40) << 16);
			ss = (int)(seed % 0x18000) - 0x8000;
			ts = (int)((seed >> 12) % 0x10000) - 0x4000;
			n = 16 - (k & 3) * 5;
			if (s + ss * (n - 1) < 0) ss = 0;
			if (t + ts * (n - 1) < 0) ts = 0;
			fn (p8, p32, SIMD_TW, SIMD_TW - 1, SIMD_TW - 1, s, t, ss, ts, n, d8, i8, d32, 0x2A000000);
			if (rep == 0)
			{
				TC_BilerpRun_C (p8, p32, SIMD_TW, SIMD_TW - 1, SIMD_TW - 1, s, t, ss, ts, n, r8, ri8, r32, 0x2A000000);
				if (memcmp (d8, r8, n) || memcmp (i8, ri8, n) || memcmp (d32, r32, n * 4))
					*ok = 0;
			}
		}
		t0 = R_SimdNow () - t0;
		if (rep && t0 < best)	// rep 0 warms up
			best = t0;
	}
	return best;
}

static const char *simd_names[3] = { "C", "SSE2", "AVX2" };

/* level 1 also runs the SSE4.1 fill and model skins where the CPU has it */
static const char *R_SimdName (int level)
{
	return level == 1 && r_simd_sse41 ? "SSE2 + SSE4.1" : simd_names[level];
}

/*
=================
R_SimdInit

At start-up and when sw_simd changes.
=================
*/
void R_SimdInit (void)
{
	int		want = (int)sw_simd->value, level = 0;

	sw_simd->modified = false;
	tc_bilerp_run = NULL;
	tc_compose_row = NULL;
	tc_pal_row = NULL;
	tc_fill_row = NULL;
	tc_alias_run = NULL;
	r_simd_level = 0;
	r_simd_cpu = 0;

#ifdef SIMD_X86
	r_simd_cpu = R_SimdDetect ();

	if (want < 0)
	{
		// time each version this CPU has; ties go to the simpler one
		byte		*p8 = malloc (SIMD_TW * SIMD_TW);
		unsigned	*p32 = malloc (SIMD_TW * SIMD_TW * 4);
		double		t[3];
		int			ok[3], i;
		unsigned	seed = 7;

		if (!p8 || !p32)
		{
			free (p8);
			free (p32);
			level = 1;
		}
		else
		{
			for (i=0 ; i<SIMD_TW*SIMD_TW ; i++)
			{
				seed = seed * 1664525 + 1013904223;
				p8[i] = seed >> 24;
				p32[i] = seed >> 8;
			}
			t[0] = R_SimdTime (TC_BilerpRun_C, p8, p32, &ok[0]);
			t[1] = R_SimdTime (TC_BilerpRun_SSE2, p8, p32, &ok[1]);
			t[2] = r_simd_cpu >= 2 ? R_SimdTime (TC_BilerpRun_AVX2, p8, p32, &ok[2]) : 1e30;
			if (r_simd_cpu < 2)
				ok[2] = 0;
			level = 0;
			for (i=1 ; i<3 ; i++)
				if (ok[i] && t[i] < t[level] * 0.97)
					level = i;
			ri.Con_Printf (PRINT_ALL, "SIMD: %s (timed: C %.0f, SSE2 %.0f%s, AVX2 %s us)\n",
				R_SimdName (level), t[0], t[1], ok[1] ? "" : " wrong",
				r_simd_cpu >= 2 ? va ("%.0f%s", t[2], ok[2] ? "" : " wrong") : "none");
			free (p8);
			free (p32);
		}
	}
	else
	{
		level = want > r_simd_cpu ? r_simd_cpu : want;
		ri.Con_Printf (PRINT_ALL, "SIMD: %s (sw_simd %d)\n", R_SimdName (level), want);
	}

	r_simd_level = level;
	if (level == 1)
	{
		// the CPU's gathers lost to SSE2 or it has no AVX2: four pixels at a time
		tc_bilerp_run = TC_BilerpRun_SSE2;
		if (r_simd_sse41)
		{
			tc_fill_row = TC_FillRow_SSE41;
			tc_alias_run = TC_AliasRun_SSE41;
		}
	}
	else if (level == 2)
	{
		tc_bilerp_run = TC_BilerpRun_AVX2;
		tc_compose_row = TC_ComposeRow_AVX2;
		tc_pal_row = TC_PalRow_AVX2;
		tc_fill_row = TC_FillRow_AVX2;
		tc_alias_run = TC_AliasRun_AVX2;
	}
#else
	(void)want;
	(void)level;
	ri.Con_Printf (PRINT_ALL, "SIMD: C (no x86)\n");
#endif
}
