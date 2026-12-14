/*
Copyright (C) 2026 Quake 2 modern contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
// cl_ogv.c -- Ogg Theora + Vorbis video decoding
//
// Plays the HD cinematics (the .ogv files a Steam install of the 2023
// remaster ships) and the AI-upscaled versions made from the original .cin
// files.  Built on libogg, libtheora and libvorbis (third_party/, BSD
// licensed, GPL compatible).  The demuxer follows Xiph's player_example.c.
//
// This file only depends on the C library, so it can be tested on its own.

#include <stdlib.h>
#include <string.h>
#include <ogg/ogg.h>
#include <theora/theoradec.h>
#include <vorbis/codec.h>
#include "cl_ogv.h"

struct ogv_s
{
	FILE			*f;
	int				remaining;		// bytes left that belong to the file

	ogg_sync_state	oy;

	ogg_stream_state to;			// theora stream
	th_info			ti;
	th_comment		tc;
	th_setup_info	*ts;
	th_dec_ctx		*td;
	int				has_theora;

	ogg_stream_state vo;			// vorbis stream
	vorbis_info		vi;
	vorbis_comment	vc;
	vorbis_dsp_state vd;
	vorbis_block	vb;
	int				has_vorbis;		// 1 = headers seen, 2 = decoder ready

	long			last_frame;		// number of the last decoded video frame
};

static int OGV_Buffer (ogv_t *v)
{
	char	*buf;
	int		want = 16384, got;

	if (v->remaining == 0)
		return 0;
	if (v->remaining > 0 && want > v->remaining)
		want = v->remaining;
	buf = ogg_sync_buffer (&v->oy, want);
	got = (int)fread (buf, 1, want, v->f);
	if (got <= 0)
	{
		v->remaining = 0;
		return 0;
	}
	if (v->remaining > 0)
		v->remaining -= got;
	ogg_sync_wrote (&v->oy, got);
	return got;
}

static int OGV_NextPage (ogv_t *v, ogg_page *og)
{
	while (ogg_sync_pageout (&v->oy, og) != 1)
	{
		if (!OGV_Buffer (v))
			return 0;
	}
	return 1;
}

// hand a page to the stream it belongs to; pages of other streams are dropped
static void OGV_QueuePage (ogv_t *v, ogg_page *og)
{
	if (v->has_theora && ogg_page_serialno (og) == v->to.serialno)
		ogg_stream_pagein (&v->to, og);
	else if (v->has_vorbis && ogg_page_serialno (og) == v->vo.serialno)
		ogg_stream_pagein (&v->vo, og);
}

// next packet of a stream, reading more of the file as needed
static int OGV_NextPacket (ogv_t *v, ogg_stream_state *os, ogg_packet *op)
{
	ogg_page	og;
	int			r;

	for (;;)
	{
		r = ogg_stream_packetout (os, op);
		if (r == 1)
			return 1;
		if (r < 0)
			continue;	// hole in the data, take the next one
		if (!OGV_NextPage (v, &og))
			return 0;
		OGV_QueuePage (v, &og);
	}
}

void OGV_Close (ogv_t *v)
{
	if (!v)
		return;
	if (v->td)
		th_decode_free (v->td);
	if (v->ts)
		th_setup_free (v->ts);
	if (v->has_theora)
		ogg_stream_clear (&v->to);
	th_info_clear (&v->ti);
	th_comment_clear (&v->tc);
	if (v->has_vorbis)
	{
		if (v->has_vorbis == 2)
		{
			vorbis_block_clear (&v->vb);
			vorbis_dsp_clear (&v->vd);
		}
		ogg_stream_clear (&v->vo);
	}
	vorbis_comment_clear (&v->vc);
	vorbis_info_clear (&v->vi);
	ogg_sync_clear (&v->oy);
	if (v->f)
		fclose (v->f);
	free (v);
}

ogv_t *OGV_Open (FILE *f, int len)
{
	ogv_t			*v;
	ogg_page		og;
	ogg_packet		op;
	ogg_stream_state test;
	int				theora_p = 0, vorbis_p = 0, r;

	if (!f)
		return NULL;
	v = calloc (1, sizeof(*v));
	if (!v)
	{
		fclose (f);
		return NULL;
	}
	v->f = f;
	v->remaining = len;
	v->last_frame = -1;
	ogg_sync_init (&v->oy);
	th_info_init (&v->ti);
	th_comment_init (&v->tc);
	vorbis_info_init (&v->vi);
	vorbis_comment_init (&v->vc);

	// 1. the beginning-of-stream pages identify the logical streams
	for (;;)
	{
		if (!OGV_NextPage (v, &og))
			goto fail;
		if (!ogg_page_bos (&og))
		{
			OGV_QueuePage (v, &og);
			break;
		}
		ogg_stream_init (&test, ogg_page_serialno (&og));
		ogg_stream_pagein (&test, &og);
		if (ogg_stream_packetpeek (&test, &op) != 1)
		{
			ogg_stream_clear (&test);
			continue;
		}
		if (!v->has_theora && th_decode_headerin (&v->ti, &v->tc, &v->ts, &op) >= 0)
		{
			ogg_stream_packetout (&test, &op);
			memcpy (&v->to, &test, sizeof(test));
			v->has_theora = 1;
			theora_p = 1;
		}
		else if (!v->has_vorbis && vorbis_synthesis_headerin (&v->vi, &v->vc, &op) >= 0)
		{
			ogg_stream_packetout (&test, &op);
			memcpy (&v->vo, &test, sizeof(test));
			v->has_vorbis = 1;
			vorbis_p = 1;
		}
		else
			ogg_stream_clear (&test);
	}

	if (!v->has_theora)
		goto fail;

	// 2. the rest of the header packets
	for (;;)
	{
		while (theora_p < 3 && ogg_stream_packetpeek (&v->to, &op) == 1)
		{
			r = th_decode_headerin (&v->ti, &v->tc, &v->ts, &op);
			if (r < 0)
				goto fail;
			if (r == 0)
			{	// first video data packet: headers are complete, keep it
				theora_p = 3;
				break;
			}
			ogg_stream_packetout (&v->to, &op);
			theora_p++;
		}
		while (v->has_vorbis && vorbis_p < 3 && ogg_stream_packetout (&v->vo, &op) == 1)
		{
			if (vorbis_synthesis_headerin (&v->vi, &v->vc, &op) < 0)
			{	// broken audio: play the video silently
				ogg_stream_clear (&v->vo);
				v->has_vorbis = 0;
				break;
			}
			vorbis_p++;
		}
		if (theora_p >= 3 && (!v->has_vorbis || vorbis_p >= 3))
			break;
		if (!OGV_NextPage (v, &og))
			goto fail;
		OGV_QueuePage (v, &og);
	}

	v->td = th_decode_alloc (&v->ti, v->ts);
	if (!v->td)
		goto fail;
	if (v->has_vorbis)
	{
		if (vorbis_synthesis_init (&v->vd, &v->vi) == 0)
		{
			vorbis_block_init (&v->vd, &v->vb);
			v->has_vorbis = 2;
		}
		else
		{
			ogg_stream_clear (&v->vo);
			v->has_vorbis = 0;
		}
	}
	return v;

fail:
	OGV_Close (v);
	return NULL;
}

int OGV_Width (ogv_t *v)
{
	return v->ti.pic_width;
}

int OGV_Height (ogv_t *v)
{
	return v->ti.pic_height;
}

float OGV_Aspect (ogv_t *v)
{
	double	w = v->ti.pic_width, h = v->ti.pic_height;

	if (h <= 0)
		return 4.0f / 3.0f;
	if (v->ti.aspect_numerator && v->ti.aspect_denominator)
		w *= (double)v->ti.aspect_numerator / v->ti.aspect_denominator;
	return (float)(w / h);
}

double OGV_FrameRate (ogv_t *v)
{
	if (!v->ti.fps_numerator || !v->ti.fps_denominator)
		return 30.0;
	return (double)v->ti.fps_numerator / v->ti.fps_denominator;
}

int OGV_AudioRate (ogv_t *v)
{
	return v->has_vorbis == 2 ? v->vi.rate : 0;
}

int OGV_AudioChannels (ogv_t *v)
{
	return v->has_vorbis == 2 ? v->vi.channels : 0;
}

/*
YCbCr (BT.601, studio range, which is what Theora uses) to RGB.  Chroma is
sampled once per 2x2 (4:2:0), 2x1 (4:2:2) or 1x1 (4:4:4) block.
*/
static unsigned char	ogv_clamp[1024];
static int				ogv_tables;
static int				ogv_y[256], ogv_rv[256], ogv_gu[256], ogv_gv[256], ogv_bu[256];

static void OGV_InitTables (void)
{
	int	i;

	for (i = 0; i < 1024; i++)
	{
		int c = i - 384;
		ogv_clamp[i] = c < 0 ? 0 : c > 255 ? 255 : c;
	}
	for (i = 0; i < 256; i++)
	{
		ogv_y[i] = 298 * (i - 16) + 128;
		ogv_rv[i] = 409 * (i - 128);
		ogv_gu[i] = -100 * (i - 128);
		ogv_gv[i] = -208 * (i - 128);
		ogv_bu[i] = 516 * (i - 128);
	}
	ogv_tables = 1;
}

static void OGV_Convert (ogv_t *v, th_ycbcr_buffer yuv, unsigned char *rgba)
{
	int		xdec = !(v->ti.pixel_fmt & 1), ydec = !(v->ti.pixel_fmt & 2);
	int		px = v->ti.pic_x, py = v->ti.pic_y;
	int		w = v->ti.pic_width, h = v->ti.pic_height;
	int		x, y;
	const unsigned char *clamp = ogv_clamp + 384;

	if (!ogv_tables)
		OGV_InitTables ();

	for (y = 0; y < h; y++)
	{
		const unsigned char *ys = yuv[0].data + (py + y) * yuv[0].stride + px;
		const unsigned char *us = yuv[1].data + ((py + y) >> ydec) * yuv[1].stride;
		const unsigned char *vs = yuv[2].data + ((py + y) >> ydec) * yuv[2].stride;
		unsigned char *out = rgba + y * w * 4;

		for (x = 0; x < w; x++, out += 4)
		{
			int cx = (px + x) >> xdec;
			int l = ogv_y[ys[x]];
			int u = us[cx], vv = vs[cx];

			out[0] = clamp[(l + ogv_rv[vv]) >> 8];
			out[1] = clamp[(l + ogv_gu[u] + ogv_gv[vv]) >> 8];
			out[2] = clamp[(l + ogv_bu[u]) >> 8];
			out[3] = 255;
		}
	}
}

long OGV_NextFrame (ogv_t *v, unsigned char *rgba)
{
	ogg_packet		op;
	ogg_int64_t		gp = -1;
	th_ycbcr_buffer	yuv;
	int				r;
	long			frame;

	for (;;)
	{
		if (!OGV_NextPacket (v, &v->to, &op))
			return -1;
		r = th_decode_packetin (v->td, &op, &gp);
		if (r == 0 || r == TH_DUPFRAME)
			break;
		// anything else (a stray header, a bad packet) is skipped
	}
	// the packet's own granule position, where the muxer gave it one (the
	// last packet of each page), is authoritative: encoders such as ffmpeg's
	// leave out the packets of unchanged frames, and only the granule shows
	// the gap.  Other packets follow on from the previous frame.
	if (op.granulepos >= 0)
		gp = op.granulepos;
	else
		gp = -1;
	frame = gp >= 0 ? (long)th_granule_frame (v->td, gp) : -1;
	if (frame < 0)
		frame = v->last_frame + 1;
	if (frame <= v->last_frame)
		frame = v->last_frame + 1;
	v->last_frame = frame;
	if (rgba && th_decode_ycbcr_out (v->td, yuv) == 0)
		OGV_Convert (v, yuv, rgba);
	return frame;
}

int OGV_ReadAudio (ogv_t *v, short *out, int maxframes)
{
	ogg_packet	op;
	float		**pcm;
	int			got = 0, n, i, c, ch;

	if (v->has_vorbis != 2)
		return 0;
	ch = v->vi.channels;

	while (got < maxframes)
	{
		n = vorbis_synthesis_pcmout (&v->vd, &pcm);
		if (n > 0)
		{
			if (n > maxframes - got)
				n = maxframes - got;
			for (i = 0; i < n; i++)
			{
				for (c = 0; c < ch; c++)
				{
					int s = (int)(pcm[c][i] * 32767.0f);
					if (s > 32767)
						s = 32767;
					else if (s < -32768)
						s = -32768;
					*out++ = (short)s;
				}
			}
			vorbis_synthesis_read (&v->vd, n);
			got += n;
			continue;
		}
		if (!OGV_NextPacket (v, &v->vo, &op))
			break;
		if (vorbis_synthesis (&v->vb, &op) == 0)
			vorbis_synthesis_blockin (&v->vd, &v->vb);
	}
	return got;
}
