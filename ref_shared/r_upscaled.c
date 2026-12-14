/*
** r_upscaled.c: loader for AI-upscaled replacement textures, see r_upscaled.h
*/
#include <stdlib.h>
#include <string.h>

#include "../client/ref.h"
#include "r_upscaled.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#include "../third_party/stb/stb_image.h"

extern refimport_t ri;

// biggest replacement accepted, per side; anything larger is ignored
#define UPSCALED_MAX_SIDE	4096

unsigned char *Upscaled_Load (const char *origname, int *width, int *height)
{
	char		path[MAX_QPATH + 16];
	const char	*dot, *slash;
	int			len, filelen, w, h, comp;
	void		*file;
	unsigned char *pic;

	*width = *height = 0;
	if (!origname || !origname[0] || !strncmp (origname, "upscaled/", 9))
		return NULL;

	// replace the extension (if any) with .png
	dot = strrchr (origname, '.');
	slash = strrchr (origname, '/');
	if (!dot || (slash && dot < slash))
		len = (int)strlen (origname);
	else
		len = (int)(dot - origname);
	if (len <= 0 || len > MAX_QPATH)
		return NULL;

	memcpy (path, "upscaled/", 9);
	memcpy (path + 9, origname, len);
	strcpy (path + 9 + len, ".png");

	filelen = ri.FS_LoadFile (path, &file);
	if (!file)
		return NULL;

	pic = stbi_load_from_memory ((const stbi_uc *)file, filelen, &w, &h, &comp, 4);
	ri.FS_FreeFile (file);

	if (!pic)
	{
		ri.Con_Printf (PRINT_ALL, "Upscaled_Load: %s: %s\n", path, stbi_failure_reason ());
		return NULL;
	}
	if (w < 1 || h < 1 || w > UPSCALED_MAX_SIDE || h > UPSCALED_MAX_SIDE)
	{
		ri.Con_Printf (PRINT_ALL, "Upscaled_Load: %s is %ix%i, ignored\n", path, w, h);
		stbi_image_free (pic);
		return NULL;
	}

	*width = w;
	*height = h;
	return pic;
}

void Upscaled_Free (unsigned char *pic)
{
	stbi_image_free (pic);
}
