/*
** r_upscaled.h: optional AI-upscaled replacement textures (r_upscaled cvar)
**
** The replacements are made on the player's own machine from their own game
** files (tools/upscale-textures) and live outside the paks, as
** upscaled/<original path>.png, e.g. upscaled/textures/e1u1/floor1_1.png
** for textures/e1u1/floor1_1.wal.  Shared by the GL and software renderers.
*/
#ifndef R_UPSCALED_H
#define R_UPSCALED_H

/*
** Two cvars, both 0 by default, both applied on renderer restart:
**   r_upscaled       1 = world: wall textures, skies, model skins, sprites
**   r_upscaled_pics  1 = menu, HUD and console pics
*/

/*
** Loads the replacement for an original image name ("textures/e1u1/floor1_1.wal",
** "models/monsters/soldier/skin.pcx", "env/unit1_up.tga" ...).  Returns
** malloc'd RGBA (4 bytes per pixel, alpha 0 = transparent) and its size, or
** NULL when there is no replacement.  Free the result with Upscaled_Free.
*/
unsigned char *Upscaled_Load (const char *origname, int *width, int *height);
void Upscaled_Free (unsigned char *pic);

#endif
