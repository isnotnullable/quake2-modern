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
// cl_ogv.h -- Ogg Theora + Vorbis video decoding for HD / upscaled cinematics

#ifndef CL_OGV_H
#define CL_OGV_H

#include <stdio.h>

typedef struct ogv_s ogv_t;

// Takes ownership of f: reads at most len bytes from its current position
// (len < 0 = to end of file) and fcloses it in OGV_Close.  Returns NULL if
// the stream has no Theora video.
ogv_t	*OGV_Open (FILE *f, int len);
void	OGV_Close (ogv_t *v);

int		OGV_Width (ogv_t *v);		// picture size in pixels
int		OGV_Height (ogv_t *v);
float	OGV_Aspect (ogv_t *v);		// display aspect (width / height)
double	OGV_FrameRate (ogv_t *v);
int		OGV_AudioRate (ogv_t *v);	// 0 if there is no audio
int		OGV_AudioChannels (ogv_t *v);

// Decodes the next video frame into rgba (width*height pixels, bytes
// R,G,B,255; may be NULL to skip the conversion) and returns its frame
// number, counting from 0, or -1 at the end of the stream.  Frame numbers
// can jump: encoders leave out repeated pictures, and the previous picture
// stays up for the missing frames.
long	OGV_NextFrame (ogv_t *v, unsigned char *rgba);

// Decodes up to maxframes audio sample frames (interleaved signed 16 bit,
// OGV_AudioChannels per frame) into out.  Returns the number of frames,
// 0 at the end of the stream.
int		OGV_ReadAudio (ogv_t *v, short *out, int maxframes);

#endif
