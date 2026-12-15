/*
** rtcompare: frame-by-frame renderer comparison (tools/rendertest)
**
**   rtcompare --port 5800 --streams 3 --out results/demo1 [options]
**
** Waits for <streams> copies of quake2 running "capture" with capture_send
** 127.0.0.1:<port>, one per renderer, then reads them in lock step: frame
** N of every stream is the same moment of the demo (the capture steps game
** time by a fixed amount per frame).  Nothing is stored but the results:
**
**   <out>.csv          one line per frame: every stream's pixel hash, and
**                      for every pair of streams the mean RGB difference
**                      (0-255, overall and per channel), the share of
**                      pixels that differ at all, visibly (> 16 levels in
**                      any channel) and strongly (> 64), and the largest
**                      difference
**   <out>.json         the summary: identical frames, averages, the
**                      percentiles of the per-frame difference, the worst
**                      frames
**   <out>-worst-<a>-<b>-<frame>.png
**                      the worst frames of each pair at full size: the two
**                      renderers and their RGB difference (amplified)
**   <out>.mp4          (with --video N) every Nth frame as a grid: each
**                      renderer on top, the RGB difference of each pair
**                      below; N = 4 at 100 fps plays at the game's speed
**
** RGB difference pictures: each channel is |a - b| times --amp (4), so
** black is identical, and the colour says which channel differs (red: the
** red channel, white: all three).
**
** Options:
**   --order soft,gl,vk  stream order (by renderer name)
**   --video N           review video of every Nth frame (0: none, the default)
**   --worst K           worst frames kept a pair (5)
**   --amp A             difference amplification in pictures (4)
**   --ffmpeg PATH       ffmpeg for the video and the pictures ("ffmpeg")
**   --hashes-only       no comparisons (one stream: hashes and frame count)
**
** Build: CMake builds it next to quake2 (rtcompare / rtcompare.exe).
** Plain C, no libraries but the socket API.
*/
#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#define popen	_popen
#define pclose	_pclose
typedef SOCKET	sock_t;
#define BAD_SOCK	INVALID_SOCKET
#define closesock	closesocket
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
typedef int		sock_t;
#define BAD_SOCK	(-1)
#define closesock	close
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_STREAMS	4
#define MAX_PAIRS	6
#define MAX_WORST	32
#define WORST_GAP	100		// worst frames at least this many frames apart (1 s at 100 fps)

typedef unsigned char byte;

typedef struct
{
	sock_t	s;
	char	name[48];
	int		w, h, fps;
	int		frame, time, serverframe;
	byte	*rgb;
	unsigned long long	hash;
} stream_t;

typedef struct
{
	int		frame, time;
	double	mad;
	byte	*a, *b;		// copies of the two frames
} worst_t;

typedef struct
{
	int		a, b;
	char	label[100];
	// this frame
	double	mad, ch[3], pct_any, pct16, pct64;
	int		maxd;
	// totals
	long long	frames, identical;
	double		sum_mad, sum_ch[3], sum_pct_any, sum_pct16, sum_pct64;
	int			max_ever;
	float		*mad_hist;	// every frame's mad, for percentiles
	long long	mad_cap;
	worst_t		worst[MAX_WORST];
	int			num_worst;
} pair_t;

static stream_t	streams[MAX_STREAMS];
static pair_t	pairs[MAX_PAIRS];
static int		num_streams = 2, num_pairs;
static int		video_every = 0, worst_keep = 5, amp = 4, hashes_only = 0;
static const char	*ffmpeg = "ffmpeg", *out = "rtcompare";
static char		order[128] = "soft,gl,vk";

/*
=============================================================================
I/O
=============================================================================
*/
static int RecvAll (sock_t s, void *data, int len)
{
	char	*p = data;
	while (len > 0)
	{
		int n = recv (s, p, len > (1 << 20) ? (1 << 20) : len, 0);
		if (n <= 0)
			return 0;
		p += n;
		len -= n;
	}
	return 1;
}

static int Get32 (const byte *p)
{
	return (int)((unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24));
}

/* the same hash the engine writes to <capture>.frames.csv */
static unsigned long long Hash (const byte *p, int n)
{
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

static int OrderOf (const char *name)
{
	const char	*p = order;
	int			i = 0, len = (int)strlen (name);
	while (*p)
	{
		if (!strncmp (p, name, len) && (p[len] == ',' || !p[len]))
			return i;
		while (*p && *p != ',')
			p++;
		if (*p == ',')
			p++;
		i++;
	}
	return 100;
}

/*
=============================================================================
Pictures: a 5x7 font for the labels, RGB difference, the review grid
=============================================================================
*/
static const char	*font_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.%:-/()= ";
static const byte	font[][7] = {
	{14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},{30,17,17,17,17,17,30},
	{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{14,17,16,23,17,17,15},{17,17,17,31,17,17,17},
	{14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
	{17,27,21,21,17,17,17},{17,17,25,21,19,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
	{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
	{17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
	{17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
	{14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{31,2,4,2,1,17,14},
	{2,6,10,18,31,2,2},{31,16,30,1,1,17,14},{6,8,16,30,17,17,14},{31,1,2,4,8,8,8},
	{14,17,17,14,17,17,14},{14,17,17,15,1,2,12},
	{0,0,0,0,0,12,12},{24,25,2,4,8,19,3},{0,12,12,0,12,12,0},{0,0,0,31,0,0,0},
	{1,1,2,4,8,16,16},{2,4,8,8,8,4,2},{8,4,2,2,2,4,8},{0,0,31,0,31,0,0},{0,0,0,0,0,0,0}
};

static void PutText (byte *img, int iw, int ih, int x, int y, int scale, const char *text)
{
	for ( ; *text ; text++, x += 6 * scale)
	{
		char		c = *text;
		const char	*f;
		int			r, col, i, j;

		if (c >= 'a' && c <= 'z')
			c -= 32;
		f = strchr (font_chars, c);
		if (!f)
			continue;
		for (r=0 ; r<9 ; r++)			// a dark box behind each letter
			for (col=0 ; col<7 ; col++)
				for (i=0 ; i<scale ; i++)
					for (j=0 ; j<scale ; j++)
					{
						int px = x + (col - 1) * scale + j, py = y + (r - 1) * scale + i;
						if (px < 0 || py < 0 || px >= iw || py >= ih)
							continue;
						byte *d = img + (py * iw + px) * 3;
						int on = r >= 1 && r <= 7 && col >= 1 && col <= 5
							&& (font[f - font_chars][r - 1] >> (5 - col)) & 1;
						if (on)
							d[0] = d[1] = d[2] = 255;
						else
						{
							d[0] /= 3; d[1] /= 3; d[2] /= 3;
						}
					}
	}
}

static void RGBDiff (const byte *a, const byte *b, byte *d, int n)
{
	int i;
	for (i=0 ; i<n ; i++)
	{
		int v = abs ((int)a[i] - (int)b[i]) * amp;
		d[i] = v > 255 ? 255 : (byte)v;
	}
}

/* src (sw x sh) averaged 2x2 into dst at (dx, dy) of a dw-wide image */
static void Half (const byte *src, int sw, int sh, byte *dst, int dw, int dx, int dy)
{
	int x, y, c;
	for (y=0 ; y<sh/2 ; y++)
		for (x=0 ; x<sw/2 ; x++)
			for (c=0 ; c<3 ; c++)
			{
				const byte *s = src + ((2*y) * sw + 2*x) * 3 + c;
				dst[((dy + y) * dw + dx + x) * 3 + c] = (byte)((s[0] + s[3] + s[sw*3] + s[sw*3 + 3] + 2) >> 2);
			}
}

static FILE *OpenEncoder (const char *args, int w, int h, int fps, const char *file)
{
	char	cmd[2048];
#ifdef _WIN32
	snprintf (cmd, sizeof(cmd), "\"\"%s\" -v error -y -f rawvideo -pix_fmt rgb24 -s %dx%d -r %d -i - %s \"%s\"\"",
		ffmpeg, w, h, fps, args, file);
	return popen (cmd, "wb");
#else
	snprintf (cmd, sizeof(cmd), "\"%s\" -v error -y -f rawvideo -pix_fmt rgb24 -s %dx%d -r %d -i - %s \"%s\"",
		ffmpeg, w, h, fps, args, file);
	return popen (cmd, "w");
#endif
}

static void SavePNG (const byte *rgb, int w, int h, const char *file)
{
	FILE	*f = OpenEncoder ("-frames:v 1", w, h, 1, file);
	if (!f)
	{
		fprintf (stderr, "rtcompare: can't run %s for %s\n", ffmpeg, file);
		return;
	}
	fwrite (rgb, 1, (size_t)w * h * 3, f);
	pclose (f);
}

/*
=============================================================================
Comparison
=============================================================================
*/
static void ComparePair (pair_t *p, const byte *a, const byte *b, int n)
{
	long long	sum[3] = { 0, 0, 0 }, any = 0, v16 = 0, v64 = 0;
	int			i, maxd = 0;

	for (i=0 ; i<n ; i += 3)
	{
		int dr = abs ((int)a[i] - (int)b[i]);
		int dg = abs ((int)a[i+1] - (int)b[i+1]);
		int db = abs ((int)a[i+2] - (int)b[i+2]);
		int m = dr > dg ? dr : dg;
		if (db > m)
			m = db;
		sum[0] += dr;
		sum[1] += dg;
		sum[2] += db;
		if (m)
		{
			any++;
			if (m > 16)
				v16++;
			if (m > 64)
				v64++;
			if (m > maxd)
				maxd = m;
		}
	}
	n /= 3;
	p->ch[0] = (double)sum[0] / n;
	p->ch[1] = (double)sum[1] / n;
	p->ch[2] = (double)sum[2] / n;
	p->mad = (p->ch[0] + p->ch[1] + p->ch[2]) / 3;
	p->pct_any = 100.0 * any / n;
	p->pct16 = 100.0 * v16 / n;
	p->pct64 = 100.0 * v64 / n;
	p->maxd = maxd;
}

static void KeepWorst (pair_t *p, int frame, int time, const byte *a, const byte *b, size_t size)
{
	int		i, slot = -1;

	if (p->mad <= 0 || !worst_keep)
		return;
	// one near this frame already: keep the larger
	for (i=0 ; i<p->num_worst ; i++)
		if (abs (p->worst[i].frame - frame) < WORST_GAP)
		{
			if (p->worst[i].mad >= p->mad)
				return;
			slot = i;
			break;
		}
	if (slot < 0)
	{
		if (p->num_worst < worst_keep)
		{
			slot = p->num_worst++;
			p->worst[slot].a = malloc (size);
			p->worst[slot].b = malloc (size);
		}
		else
		{
			slot = 0;		// replace the smallest
			for (i=1 ; i<p->num_worst ; i++)
				if (p->worst[i].mad < p->worst[slot].mad)
					slot = i;
			if (p->worst[slot].mad >= p->mad)
				return;
		}
	}
	p->worst[slot].frame = frame;
	p->worst[slot].time = time;
	p->worst[slot].mad = p->mad;
	if (p->worst[slot].a && p->worst[slot].b)
	{
		memcpy (p->worst[slot].a, a, size);
		memcpy (p->worst[slot].b, b, size);
	}
}

static int CmpFloat (const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;
	return x < y ? -1 : x > y;
}

static double Percentile (const float *sorted, long long n, double q)
{
	long long i;
	if (!n)
		return 0;
	i = (long long)(q * (n - 1) + 0.5);
	return sorted[i];
}

/*
=============================================================================
*/
static void Usage (void)
{
	fprintf (stderr, "usage: rtcompare --port N --streams K --out PREFIX [--order soft,gl,vk]\n"
		"       [--video N] [--worst K] [--amp A] [--ffmpeg PATH] [--hashes-only]\n");
	exit (2);
}

int main (int argc, char **argv)
{
	int					port = 5800, i, j, k, w = 0, h = 0, fps = 0;
	sock_t				ls;
	struct sockaddr_in	a;
	FILE				*csv, *video = NULL, *js;
	char				name[1024];
	size_t				size;
	long long			frames = 0;
	byte				*grid = NULL, *tmp = NULL;
	int					gw = 0, gh = 0, cols = 0, mismatch = 0, ended = 0;
	const char			*stop = "every stream ended";

	for (i=1 ; i<argc ; i++)
	{
		if (!strcmp (argv[i], "--port") && i+1 < argc) port = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--streams") && i+1 < argc) num_streams = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--out") && i+1 < argc) out = argv[++i];
		else if (!strcmp (argv[i], "--order") && i+1 < argc) snprintf (order, sizeof(order), "%s", argv[++i]);
		else if (!strcmp (argv[i], "--video") && i+1 < argc) video_every = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--worst") && i+1 < argc) worst_keep = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--amp") && i+1 < argc) amp = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--ffmpeg") && i+1 < argc) ffmpeg = argv[++i];
		else if (!strcmp (argv[i], "--hashes-only")) hashes_only = 1;
		else Usage ();
	}
	if (num_streams < 1 || num_streams > MAX_STREAMS || (num_streams < 2 && !hashes_only))
		Usage ();
	if (worst_keep > MAX_WORST)
		worst_keep = MAX_WORST;

#ifdef _WIN32
	{
		WSADATA wsa;
		WSAStartup (MAKEWORD (2, 2), &wsa);
	}
#endif
	ls = socket (AF_INET, SOCK_STREAM, 0);
	{
		int one = 1;
		setsockopt (ls, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
	}
	memset (&a, 0, sizeof(a));
	a.sin_family = AF_INET;
	a.sin_port = htons ((unsigned short)port);
	a.sin_addr.s_addr = htonl (INADDR_LOOPBACK);
	if (ls == BAD_SOCK || bind (ls, (struct sockaddr *)&a, sizeof(a)) || listen (ls, MAX_STREAMS))
	{
		fprintf (stderr, "rtcompare: can't listen on 127.0.0.1:%d\n", port);
		return 1;
	}
	printf ("rtcompare: waiting for %d streams on 127.0.0.1:%d\n", num_streams, port);
	fflush (stdout);

	for (i=0 ; i<num_streams ; i++)
	{
		byte	hello[64];
		int		bufsize = 8 << 20;
		sock_t	s = accept (ls, NULL, NULL);
		if (s == BAD_SOCK || !RecvAll (s, hello, 64) || memcmp (hello, "RTCH", 4))
		{
			fprintf (stderr, "rtcompare: bad connection\n");
			return 1;
		}
		setsockopt (s, SOL_SOCKET, SO_RCVBUF, (const char *)&bufsize, sizeof(bufsize));
		streams[i].s = s;
		streams[i].w = Get32 (hello + 4);
		streams[i].h = Get32 (hello + 8);
		streams[i].fps = Get32 (hello + 12);
		hello[63] = 0;
		snprintf (streams[i].name, sizeof(streams[i].name), "%s", (char *)hello + 16);
		printf ("rtcompare: %s connected, %dx%d at %d fps\n", streams[i].name, streams[i].w, streams[i].h, streams[i].fps);
		fflush (stdout);
	}
	closesock (ls);

	// sort by --order, then check they match
	for (i=0 ; i<num_streams ; i++)
		for (j=i+1 ; j<num_streams ; j++)
			if (OrderOf (streams[j].name) < OrderOf (streams[i].name))
			{
				stream_t t = streams[i];
				streams[i] = streams[j];
				streams[j] = t;
			}
	w = streams[0].w;
	h = streams[0].h;
	fps = streams[0].fps;
	for (i=1 ; i<num_streams ; i++)
		if (streams[i].w != w || streams[i].h != h || streams[i].fps != fps)
		{
			fprintf (stderr, "rtcompare: %s is %dx%d at %d fps, %s %dx%d at %d\n", streams[i].name,
				streams[i].w, streams[i].h, streams[i].fps, streams[0].name, w, h, fps);
			return 1;
		}
	size = (size_t)w * h * 3;
	for (i=0 ; i<num_streams ; i++)
		streams[i].rgb = malloc (size);

	if (!hashes_only)
		for (i=0 ; i<num_streams ; i++)
			for (j=i+1 ; j<num_streams ; j++)
			{
				pair_t *p = &pairs[num_pairs++];
				p->a = i;
				p->b = j;
				snprintf (p->label, sizeof(p->label), "%s_%s", streams[i].name, streams[j].name);
			}

	snprintf (name, sizeof(name), "%s.csv", out);
	csv = fopen (name, "w");
	if (!csv)
	{
		fprintf (stderr, "rtcompare: can't write %s\n", name);
		return 1;
	}
	fprintf (csv, "frame,time,serverframe");
	for (i=0 ; i<num_streams ; i++)
		fprintf (csv, ",hash_%s", streams[i].name);
	for (k=0 ; k<num_pairs ; k++)
	{
		const char *l = pairs[k].label;
		fprintf (csv, ",%s_mad,%s_r,%s_g,%s_b,%s_pct_any,%s_pct16,%s_pct64,%s_max", l, l, l, l, l, l, l, l);
	}
	fprintf (csv, "\n");

	if (video_every > 0 && !hashes_only)
	{
		cols = num_streams > num_pairs ? num_streams : num_pairs;
		gw = cols * (w / 2);
		gh = 2 * (h / 2);
		grid = malloc ((size_t)gw * gh * 3);
		tmp = malloc (size);
		snprintf (name, sizeof(name), "%s.mp4", out);
		video = OpenEncoder ("-c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p", gw, gh,
			fps / video_every > 0 ? fps / video_every : 1, name);
		if (!video)
			fprintf (stderr, "rtcompare: can't run %s: no video\n", ffmpeg);
	}

	for (;;)
	{
		int got = 0;
		for (i=0 ; i<num_streams ; i++)
		{
			byte hdr[16];
			if (!RecvAll (streams[i].s, hdr, 16) || memcmp (hdr, "RTCF", 4) || !RecvAll (streams[i].s, streams[i].rgb, (int)size))
			{
				ended |= 1 << i;
				continue;
			}
			streams[i].frame = Get32 (hdr + 4);
			streams[i].time = Get32 (hdr + 8);
			streams[i].serverframe = Get32 (hdr + 12);
			got++;
		}
		if (got < num_streams)
		{
			if (got)
			{
				stop = "a stream ended before the others";
				mismatch = 1;
			}
			break;
		}
		for (i=1 ; i<num_streams ; i++)
			if (streams[i].time != streams[0].time || streams[i].frame != streams[0].frame)
			{
				fprintf (stderr, "rtcompare: frame %lld: %s is at frame %d time %d, %s at frame %d time %d\n",
					frames, streams[i].name, streams[i].frame, streams[i].time, streams[0].name,
					streams[0].frame, streams[0].time);
				stop = "the streams are not at the same game time";
				mismatch = 1;
			}
		if (mismatch)
			break;

		fprintf (csv, "%d,%d,%d", streams[0].frame, streams[0].time, streams[0].serverframe);
		for (i=0 ; i<num_streams ; i++)
		{
			streams[i].hash = Hash (streams[i].rgb, (int)size);
			fprintf (csv, ",%016llx", streams[i].hash);
		}
		for (k=0 ; k<num_pairs ; k++)
		{
			pair_t		*p = &pairs[k];
			const byte	*pa = streams[p->a].rgb, *pb = streams[p->b].rgb;

			if (streams[p->a].hash == streams[p->b].hash && !memcmp (pa, pb, size))
			{
				p->mad = p->ch[0] = p->ch[1] = p->ch[2] = p->pct_any = p->pct16 = p->pct64 = 0;
				p->maxd = 0;
				p->identical++;
			}
			else
				ComparePair (p, pa, pb, (int)size);
			fprintf (csv, ",%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d", p->mad, p->ch[0], p->ch[1], p->ch[2],
				p->pct_any, p->pct16, p->pct64, p->maxd);
			p->frames++;
			p->sum_mad += p->mad;
			for (j=0 ; j<3 ; j++)
				p->sum_ch[j] += p->ch[j];
			p->sum_pct_any += p->pct_any;
			p->sum_pct16 += p->pct16;
			p->sum_pct64 += p->pct64;
			if (p->maxd > p->max_ever)
				p->max_ever = p->maxd;
			if (p->frames > p->mad_cap)
			{
				p->mad_cap = p->mad_cap ? p->mad_cap * 2 : 65536;
				p->mad_hist = realloc (p->mad_hist, p->mad_cap * sizeof(float));
			}
			p->mad_hist[p->frames - 1] = (float)p->mad;
			KeepWorst (p, streams[0].frame, streams[0].time, pa, pb, size);
		}
		fprintf (csv, "\n");

		if (video && frames % video_every == 0)
		{
			char	label[128];
			memset (grid, 0, (size_t)gw * gh * 3);
			for (i=0 ; i<num_streams ; i++)
			{
				Half (streams[i].rgb, w, h, grid, gw, i * (w / 2), 0);
				PutText (grid, gw, gh, i * (w / 2) + 8, 8, 2, streams[i].name);
			}
			for (k=0 ; k<num_pairs ; k++)
			{
				pair_t *p = &pairs[k];
				RGBDiff (streams[p->a].rgb, streams[p->b].rgb, tmp, (int)size);
				Half (tmp, w, h, grid, gw, k * (w / 2), h / 2);
				snprintf (label, sizeof(label), "%s-%s DIFF X%d", streams[p->a].name, streams[p->b].name, amp);
				PutText (grid, gw, gh, k * (w / 2) + 8, h / 2 + 8, 2, label);
				snprintf (label, sizeof(label), "MEAN %.2f  VISIBLE %.1f%%", p->mad, p->pct16);
				PutText (grid, gw, gh, k * (w / 2) + 8, h / 2 + 30, 2, label);
			}
			snprintf (label, sizeof(label), "FRAME %d  T %.2f", streams[0].frame, streams[0].time / 1000.0);
			PutText (grid, gw, gh, 8, h / 2 - 24, 2, label);
			if (fwrite (grid, 1, (size_t)gw * gh * 3, video) != (size_t)gw * gh * 3)
			{
				pclose (video);
				video = NULL;
			}
		}

		frames++;
		if (frames % 1000 == 0)
		{
			printf ("rtcompare: %lld frames", frames);
			for (k=0 ; k<num_pairs ; k++)
				printf (", %s %.2f", pairs[k].label, pairs[k].sum_mad / pairs[k].frames);
			printf ("\n");
			fflush (stdout);
		}
	}
	fclose (csv);
	if (video)
		pclose (video);
	for (i=0 ; i<num_streams ; i++)
		closesock (streams[i].s);

	// worst frames: the two renderers and their RGB difference, side by side
	for (k=0 ; k<num_pairs ; k++)
	{
		pair_t	*p = &pairs[k];
		byte	*strip = malloc (size * 3);
		for (i=0 ; i<p->num_worst && strip ; i++)
		{
			worst_t *wf = &p->worst[i];
			int y;
			if (!wf->a || !wf->b)
				continue;
			RGBDiff (wf->a, wf->b, tmp ? tmp : (tmp = malloc (size)), (int)size);
			for (y=0 ; y<h ; y++)
			{
				memcpy (strip + ((size_t)y * w * 3) * 3, wf->a + (size_t)y * w * 3, (size_t)w * 3);
				memcpy (strip + ((size_t)y * w * 3) * 3 + w * 3, wf->b + (size_t)y * w * 3, (size_t)w * 3);
				memcpy (strip + ((size_t)y * w * 3) * 3 + w * 6, tmp + (size_t)y * w * 3, (size_t)w * 3);
			}
			PutText (strip, w * 3, h, 8, 8, 2, streams[p->a].name);
			PutText (strip, w * 3, h, w + 8, 8, 2, streams[p->b].name);
			{
				char label[128];
				snprintf (label, sizeof(label), "RGB DIFF X%d  MEAN %.2f  FRAME %d", amp, wf->mad, wf->frame);
				PutText (strip, w * 3, h, 2 * w + 8, 8, 2, label);
			}
			snprintf (name, sizeof(name), "%s-worst-%s-%06d.png", out, p->label, wf->frame);
			SavePNG (strip, w * 3, h, name);
		}
		free (strip);
	}

	// summary
	snprintf (name, sizeof(name), "%s.json", out);
	js = fopen (name, "w");
	if (js)
	{
		fprintf (js, "{\n  \"frames\": %lld,\n  \"width\": %d,\n  \"height\": %d,\n  \"fps\": %d,\n", frames, w, h, fps);
		fprintf (js, "  \"complete\": %s,\n  \"stopped\": \"%s\",\n  \"renderers\": [", mismatch ? "false" : "true", stop);
		for (i=0 ; i<num_streams ; i++)
			fprintf (js, "%s\"%s\"", i ? ", " : "", streams[i].name);
		fprintf (js, "],\n  \"pairs\": [");
		for (k=0 ; k<num_pairs ; k++)
		{
			pair_t	*p = &pairs[k];
			double	n = p->frames ? (double)p->frames : 1;
			if (p->frames)
				qsort (p->mad_hist, p->frames, sizeof(float), CmpFloat);
			fprintf (js, "%s\n    {\"a\": \"%s\", \"b\": \"%s\", \"frames\": %lld, \"identical\": %lld,",
				k ? "," : "", streams[p->a].name, streams[p->b].name, p->frames, p->identical);
			fprintf (js, " \"mean_diff\": %.4f, \"mean_r\": %.4f, \"mean_g\": %.4f, \"mean_b\": %.4f,",
				p->sum_mad / n, p->sum_ch[0] / n, p->sum_ch[1] / n, p->sum_ch[2] / n);
			fprintf (js, " \"pct_any\": %.4f, \"pct_visible\": %.4f, \"pct_strong\": %.4f, \"max\": %d,",
				p->sum_pct_any / n, p->sum_pct16 / n, p->sum_pct64 / n, p->max_ever);
			fprintf (js, " \"p50\": %.4f, \"p95\": %.4f, \"p99\": %.4f, \"worst\": %.4f, \"worst_frames\": [",
				Percentile (p->mad_hist, p->frames, 0.5), Percentile (p->mad_hist, p->frames, 0.95),
				Percentile (p->mad_hist, p->frames, 0.99), p->frames ? p->mad_hist[p->frames - 1] : 0);
			for (i=0 ; i<p->num_worst ; i++)
				fprintf (js, "%s{\"frame\": %d, \"time\": %d, \"mean_diff\": %.4f}", i ? ", " : "",
					p->worst[i].frame, p->worst[i].time, p->worst[i].mad);
			fprintf (js, "]}");
		}
		fprintf (js, "\n  ]\n}\n");
		fclose (js);
	}

	printf ("rtcompare: %lld frames (%s)\n", frames, stop);
	for (k=0 ; k<num_pairs ; k++)
	{
		pair_t *p = &pairs[k];
		printf ("  %s: %lld of %lld frames identical, mean difference %.3f of 255, visibly different pixels %.2f%%\n",
			p->label, p->identical, p->frames, p->frames ? p->sum_mad / p->frames : 0,
			p->frames ? p->sum_pct16 / p->frames : 0);
	}
	return mismatch ? 3 : 0;
}
