/*
** cl_capture.c: frame-exact demo capture for the renderer test suite
**
**   capture <demo> [<out prefix>]
**
** plays a demo at a fixed virtual frame rate (capture_fps, default 100):
** every frame steps game time by exactly 1000/capture_fps ms, whatever
** the renderer's real speed, and every frame is drawn and read back.  The
** client's effect randomness (particles, trails, explosions) comes from a
** private generator seeded the same way on every run, and the clocks the
** screen uses (console notify lines, blinking) follow the virtual time, so
** frame N shows the same game moment in every renderer and on every run.
**
** For each frame the 64-bit hash of its pixels goes to <out>.frames.csv
** (frame, client time, server frame, hash).  With capture_send set to
** host:port the frames also go over TCP to tools/rendertest's rtcompare,
** which compares the renderers frame by frame as they play.  With
** capture_cmd set the raw RGB frames are piped into that command (an
** encoder such as ffmpeg; %w %h %r and %o in it become the width, height,
** frame rate and the out prefix).  Frames the demo hasn't reached yet
** (loading, connecting) are not captured.
**
**   capture_fps     virtual frames a second (a divisor of 1000), 100
**   capture_send    host:port of rtcompare, or ""
**   capture_cmd     encoder command line, or "" for hashes only
**   capture_quit    1: quit when the demo ends
**   capture_frames  0: the whole demo; N: stop after N frames
**   capture_seed    the effects' random seed, 1
**
** capture is a test tool, built only when Q2_TEST_TOOLS is defined (CMake
** -DQ2_TEST_TOOLS=ON, the default for local and CI builds; the release
** build turns it off).  A server can put any console text into the
** client's command buffer (id's stufftext), and capture_cmd goes to the
** system shell while the out prefix and capture_send name any file or
** host, so a released game must not have them.  Without Q2_TEST_TOOLS
** only the effects' random numbers below are built, and the rest are stubs.
*/
#ifdef Q2_TEST_TOOLS
#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif
#endif	// Q2_TEST_TOOLS
#define CL_CAPTURE_C
#include "client.h"

#ifdef Q2_TEST_TOOLS

#ifdef _WIN32
#define popen	_popen
#define pclose	_pclose
typedef SOCKET	capsock_t;
#define BAD_SOCK	INVALID_SOCKET
#define closesock	closesocket
#else
typedef int		capsock_t;
#define BAD_SOCK	(-1)
#define closesock	close
#endif

static cvar_t	*capture_fps, *capture_send, *capture_cmd, *capture_quit, *capture_frames, *capture_seed;
static cvar_t	*r_capture;

static qboolean	capturing;
static char		capture_prefix[MAX_OSPATH];
static FILE		*hash_file, *pipe_out;
static capsock_t	sock = BAD_SOCK;
static byte		*frame_rgb;
static int		frame_size, frame_w, frame_h, frames_done;
static int		virtual_realtime;
static qboolean	view_drawn;
static float	saved_fixedtime;
#endif	// Q2_TEST_TOOLS

/*
=============================================================================

Effects random numbers: a private generator, so the renderer, the sound
code or the C library's own state can't shift the particles

=============================================================================
*/
static unsigned	fx_state = 0x2545F491;

void CL_FxSeed (unsigned seed)
{
	fx_state = seed ? seed : 0x2545F491;
}

/* 0..0x7fff, like the Windows C library's rand(), on every platform */
int CL_FxRand (void)
{
	// xorshift32
	fx_state ^= fx_state << 13;
	fx_state ^= fx_state >> 17;
	fx_state ^= fx_state << 5;
	return (fx_state >> 9) & 0x7fff;
}

float CL_FxFrand (void)
{
	return (CL_FxRand () & 32767) * (1.0 / 32767);	// as frand ()
}

float CL_FxCrand (void)
{
	return (CL_FxRand () & 32767) * (2.0 / 32767) - 1;	// as crand ()
}

#ifndef Q2_TEST_TOOLS
/*
=============================================================================

A release build: no capture command, no capture_* cvars

=============================================================================
*/
qboolean CL_Capturing (void) { return false; }
int CL_CaptureMsec (void) { return 10; }
int CL_CaptureRealtime (int msec) { return msec; }
void CL_CaptureViewDrawn (void) {}
void CL_CaptureFrame (void) {}
void CL_CaptureError (void) {}
void CL_CaptureDisconnect (void) {}
void CL_Capture_Init (void) {}

#else	// Q2_TEST_TOOLS
/*
=============================================================================
*/

qboolean CL_Capturing (void)
{
	return capturing;
}

/* ms of game time each frame steps */
int CL_CaptureMsec (void)
{
	int	fps = capture_fps ? (int)capture_fps->value : 100;
	if (fps <= 0 || fps > 1000)
		fps = 100;
	return 1000 / fps;
}

/* the screen's clock while capturing: virtual, advanced by every frame */
int CL_CaptureRealtime (int msec)
{
	virtual_realtime += msec;
	return virtual_realtime;
}

/* V_RenderView drew the 3D view this frame */
void CL_CaptureViewDrawn (void)
{
	view_drawn = true;
}

static unsigned long long Capture_Hash (const byte *p, int n)
{
	// FNV-1a over 64-bit words, then the tail bytes: fast, and any
	// changed pixel changes it
	unsigned long long	h = 1469598103934665603ULL, w;
	int					i;

	for (i=0 ; i + 8 <= n ; i += 8)
	{
		memcpy (&w, p + i, 8);
		h ^= w;
		h *= 1099511628211ULL;
		h ^= h >> 29;
	}
	for ( ; i < n ; i++)
	{
		h ^= p[i];
		h *= 1099511628211ULL;
	}
	return h;
}

/*
=============================================================================

TCP to rtcompare: a 64-byte hello ("RTCH", width, height, fps, renderer
name), then per frame a 16-byte header ("RTCF", frame, client time,
server frame; little-endian ints) and the RGB pixels

=============================================================================
*/
static qboolean Sock_SendAll (const void *data, int len)
{
	const char	*p = data;
	while (len > 0)
	{
		int n = send (sock, p, len > (1 << 20) ? (1 << 20) : len, 0);
		if (n <= 0)
			return false;
		p += n;
		len -= n;
	}
	return true;
}

static void Put32 (byte *p, int v)
{
	p[0] = v & 255; p[1] = (v >> 8) & 255; p[2] = (v >> 16) & 255; p[3] = (v >> 24) & 255;
}

static qboolean Sock_Open (const char *hostport, int w, int h)
{
	char				host[64], *colon;
	struct sockaddr_in	a;
	byte				hello[64];
	int					bufsize = 8 << 20;

#ifdef _WIN32
	WSADATA	wsa;
	WSAStartup (MAKEWORD (2, 2), &wsa);
#endif
	Com_sprintf (host, sizeof(host), "%s", hostport);
	colon = strchr (host, ':');
	if (!colon)
		return false;
	*colon = 0;
	memset (&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons ((unsigned short)atoi (colon + 1));
	a.sin_addr.s_addr = inet_addr (host);
	sock = socket (AF_INET, SOCK_STREAM, 0);
	if (sock == BAD_SOCK)
		return false;
	setsockopt (sock, SOL_SOCKET, SO_SNDBUF, (const char *)&bufsize, sizeof(bufsize));
	if (connect (sock, (struct sockaddr *)&a, sizeof(a)) != 0)
	{
		closesock (sock);
		sock = BAD_SOCK;
		return false;
	}
	memset (hello, 0, sizeof(hello));
	memcpy (hello, "RTCH", 4);
	Put32 (hello + 4, w);
	Put32 (hello + 8, h);
	Put32 (hello + 12, 1000 / CL_CaptureMsec ());
	Com_sprintf ((char *)hello + 16, 48, "%s", Cvar_VariableString ("vid_ref"));
	return Sock_SendAll (hello, sizeof(hello));
}

static void Capture_Stop (const char *why)
{
	if (!capturing)
		return;
	capturing = false;
	Cvar_Set ("r_capture", "0");
	Cvar_SetValue ("fixedtime", saved_fixedtime);
	if (pipe_out)
	{
		pclose (pipe_out);
		pipe_out = NULL;
	}
	if (sock != BAD_SOCK)
	{
		closesock (sock);
		sock = BAD_SOCK;
	}
	if (hash_file)
	{
		fclose (hash_file);
		hash_file = NULL;
	}
	free (frame_rgb);
	frame_rgb = NULL;
	frame_size = 0;
	Com_Printf ("capture: %i frames (%s)\n", frames_done, why);
	if (capture_quit->value)
		Cbuf_AddText ("quit\n");
}

/* after re.EndFrame, from SCR_UpdateScreen */
void CL_CaptureFrame (void)
{
	int		w, h;

	if (!capturing)
		return;
	if (!view_drawn)
		return;		// loading, connecting, or nothing new drawn
	view_drawn = false;

	if (!re.ReadFrame)
	{
		Capture_Stop ("this renderer can't read frames back");
		return;
	}
	w = viddef.width;
	h = viddef.height;
	{
		extern int vid_realwidth, vid_realheight;
		if (vid_realwidth > 0 && vid_realheight > 0)
		{
			w = vid_realwidth;
			h = vid_realheight;
		}
	}
	if (w * h * 3 != frame_size)
	{
		if (frames_done)
		{
			Capture_Stop ("the video mode changed");
			return;
		}
		free (frame_rgb);
		frame_size = w * h * 3;
		frame_rgb = malloc (frame_size);
		frame_w = w;
		frame_h = h;
	}
	if (!frame_rgb || !re.ReadFrame (frame_rgb, w, h))
	{
		Capture_Stop ("the frame couldn't be read back");
		return;
	}

	if (!frames_done)
	{
		char	name[MAX_OSPATH];

		Com_sprintf (name, sizeof(name), "%s.frames.csv", capture_prefix);
		FS_CreatePath (name);
		hash_file = fopen (name, "w");
		if (!hash_file)
		{
			Capture_Stop (va ("can't write %s", name));
			return;
		}
		fprintf (hash_file, "# capture: %s, %dx%d, %d fps, renderer %s, seed %d\n",
			capture_prefix, w, h, 1000 / CL_CaptureMsec (), Cvar_VariableString ("vid_ref"),
			(int)capture_seed->value);
		fprintf (hash_file, "frame,time,serverframe,hash\n");

		if (capture_send->string[0] && !Sock_Open (capture_send->string, w, h))
		{
			Capture_Stop (va ("can't connect to rtcompare at %s", capture_send->string));
			return;
		}

		if (capture_cmd->string[0])
		{
			char		cmd[1024], *o = cmd;
			const char	*s;

			for (s = capture_cmd->string ; *s && o < cmd + sizeof(cmd) - 64 ; s++)
			{
				if (s[0] == '%' && s[1])
				{
					s++;
					switch (*s)
					{
					case 'w': o += sprintf (o, "%d", w); continue;
					case 'h': o += sprintf (o, "%d", h); continue;
					case 'r': o += sprintf (o, "%d", 1000 / CL_CaptureMsec ()); continue;
					case 'o':
						{
							int len = strlen (capture_prefix);
							if (o + len >= cmd + sizeof(cmd) - 64)
								break;
							strcpy (o, capture_prefix);
							o += len;
						}
						continue;
					case '%': *o++ = '%'; continue;
					}
				}
				*o++ = *s;
			}
			*o = 0;
#ifdef _WIN32
			pipe_out = popen (cmd, "wb");
#else
			pipe_out = popen (cmd, "w");
#endif
			if (!pipe_out)
			{
				Capture_Stop (va ("can't start: %s", cmd));
				return;
			}
		}
	}

	fprintf (hash_file, "%d,%d,%d,%016llx\n", frames_done, cl.time, cl.frame.serverframe,
		Capture_Hash (frame_rgb, frame_size));
	if (pipe_out && fwrite (frame_rgb, 1, frame_size, pipe_out) != (size_t)frame_size)
	{
		Capture_Stop ("the encoder stopped taking frames");
		return;
	}
	if (sock != BAD_SOCK)
	{
		byte	hdr[16];
		memcpy (hdr, "RTCF", 4);
		Put32 (hdr + 4, frames_done);
		Put32 (hdr + 8, cl.time);
		Put32 (hdr + 12, cl.frame.serverframe);
		if (!Sock_SendAll (hdr, 16) || !Sock_SendAll (frame_rgb, frame_size))
		{
			Capture_Stop ("rtcompare closed the connection");
			return;
		}
	}
	frames_done++;
	if (capture_frames->value > 0 && frames_done >= capture_frames->value)
	{
		Capture_Stop ("capture_frames reached");
		Cbuf_AddText ("killserver\n");
	}
}

/* an error (such as a missing demo or map), from Com_Error */
void CL_CaptureError (void)
{
	Capture_Stop ("an error ended it");
}

/* the demo ended (or anything else disconnected), from CL_Disconnect */
void CL_CaptureDisconnect (void)
{
	Capture_Stop ("the demo ended");
}

/*
==================
CL_Capture_f
==================
*/
static void CL_Capture_f (void)
{
	char	*demo;

	if (Cmd_Argc () < 2)
	{
		Com_Printf ("usage: capture <demo> [<out prefix>]\n"
			"plays the demo at capture_fps frames of game time a second and\n"
			"records every frame (see capture_cmd, capture_frames, capture_quit)\n");
		return;
	}
	if (capturing)
		Capture_Stop ("a new capture started");

	demo = Cmd_Argv (1);
	if (Cmd_Argc () > 2)
		Com_sprintf (capture_prefix, sizeof(capture_prefix), "%s", Cmd_Argv (2));
	else
	{
		char	base[MAX_QPATH];
		COM_FileBase (demo, base);
		Com_sprintf (capture_prefix, sizeof(capture_prefix), "%s/capture/%s-%s", FS_Gamedir (), base,
			Cvar_VariableString ("vid_ref"));
	}

	saved_fixedtime = Cvar_VariableValue ("fixedtime");
	Cvar_SetValue ("fixedtime", CL_CaptureMsec ());
	Cvar_Set ("r_capture", "1");
	Cvar_Set ("timedemo", "0");
	CL_FxSeed ((unsigned)capture_seed->value);
	virtual_realtime = 0;
	frames_done = 0;
	view_drawn = false;
	capturing = true;
	Com_Printf ("capture: %s at %d fps of game time into %s\n", demo, 1000 / CL_CaptureMsec (), capture_prefix);
	Cbuf_AddText (va ("demomap \"%s\"\n", demo));
}

void CL_Capture_Init (void)
{
	capture_fps = Cvar_Get ("capture_fps", "100", 0);
	capture_send = Cvar_Get ("capture_send", "", 0);
	capture_cmd = Cvar_Get ("capture_cmd", "", 0);
	capture_quit = Cvar_Get ("capture_quit", "0", 0);
	capture_frames = Cvar_Get ("capture_frames", "0", 0);
	capture_seed = Cvar_Get ("capture_seed", "1", 0);
	r_capture = Cvar_Get ("r_capture", "0", 0);
	Cmd_AddCommand ("capture", CL_Capture_f);
}
#endif	// Q2_TEST_TOOLS
