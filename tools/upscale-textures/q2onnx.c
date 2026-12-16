/*
q2onnx: upscale every PNG of a folder with an ONNX super-resolution model
(the game-texture models of upscale-textures.ps1 -Model gtav-rgt-s and
friends), with ONNX Runtime on the GPU through DirectML on Windows, else the
CPU.  It replaces the old Python runner, so the tool needs no Python.

  q2onnx <onnxruntime dir> <model.onnx> <in dir> <out dir> [--tile 256] [--cpu]

ONNX Runtime is not linked: q2onnx loads onnxruntime.dll (libonnxruntime.so
elsewhere) from <onnxruntime dir> when it runs, so the game builds without it
and upscale-textures.ps1 downloads it only when a game-texture model is
picked.  On Windows the DLL is 64-bit only, so q2onnx is built only by 64-bit
builds.

Images go through in overlapping tiles so large ones fit in video memory.
Alpha is ignored (q2texprep finish puts the original's back).  An image that
already has a result is skipped, so an interrupted run resumes.

Plain C, one file; stb reads and writes the PNGs.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// before windows.h: under MinGW its SAL macros would clash with the ones
// this header defines for compilers other than MSVC
#include "../../third_party/onnxruntime/onnxruntime_c_api.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <sys/stat.h>
#endif

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "../../third_party/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb/stb_image_write.h"

#define PAD	16	// overlap on each side of a tile, cropped from its result

static const OrtApi	*ort;

static void Fail (const char *what, OrtStatus *st)
{
	fprintf (stderr, "q2onnx: %s: %s\n", what, st ? ort->GetErrorMessage (st) : "failed");
	exit (1);
}

#define CHECK(what, call) do { OrtStatus *st_ = (call); if (st_) Fail (what, st_); } while (0)

/*
=============
LoadOrt

Loads ONNX Runtime from dir and returns its API table.
=============
*/
static const OrtApi *LoadOrt (const char *dir)
{
	char	path[1024] = {0};
	const OrtApiBase	*(ORT_API_CALL *getbase) (void) = NULL;
	const OrtApiBase	*base = NULL;

#ifdef _WIN32
	wchar_t	wdir[1024] = {0}, wpath[1100] = {0};
	HMODULE	lib = NULL;

	MultiByteToWideChar (CP_UTF8, 0, dir, -1, wdir, 1024);
	// DirectML.dll sits next to onnxruntime.dll: let its load find it there
	SetDllDirectoryW (wdir);
	_snwprintf (wpath, 1100, L"%ls\\onnxruntime.dll", wdir);
	wpath[1099] = 0;
	lib = LoadLibraryExW (wpath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	snprintf (path, sizeof(path), "%s\\onnxruntime.dll", dir);
	if (!lib)
	{
		fprintf (stderr, "q2onnx: can't load %s (error %lu)\n", path, GetLastError ());
		exit (1);
	}
	getbase = (const OrtApiBase *(ORT_API_CALL *)(void))GetProcAddress (lib, "OrtGetApiBase");
#else
	void	*lib = NULL;

	snprintf (path, sizeof(path), "%s/libonnxruntime.so", dir);
	lib = dlopen (path, RTLD_NOW);
	if (!lib)
	{
		fprintf (stderr, "q2onnx: can't load %s: %s\n", path, dlerror ());
		exit (1);
	}
	*(void **)&getbase = dlsym (lib, "OrtGetApiBase");
#endif
	if (!getbase)
	{
		fprintf (stderr, "q2onnx: %s has no OrtGetApiBase\n", path);
		exit (1);
	}
	base = getbase ();
	ort = base->GetApi (ORT_API_VERSION);
	if (!ort)
	{
		fprintf (stderr, "q2onnx: %s is ONNX Runtime %s; need API %d or newer\n",
			path, base->GetVersionString (), ORT_API_VERSION);
		exit (1);
	}
	return ort;
}

/*
=============
OpenModel

Creates the session, on DirectML when it can.  *provider gets its name.
=============
*/
static OrtSession *OpenModel (OrtEnv *env, const char *model, int cpu, const char **provider)
{
	OrtSessionOptions	*so = NULL;
	OrtSession			*sess = NULL;
	OrtStatus			*st = NULL;
	const char			*keys[] = { "device_id" };
	const char			*vals[] = { "0" };

	CHECK ("CreateSessionOptions", ort->CreateSessionOptions (&so));
	CHECK ("SetSessionGraphOptimizationLevel", ort->SetSessionGraphOptimizationLevel (so, ORT_ENABLE_ALL));
	*provider = "CPU";
#ifdef _WIN32
	if (!cpu)
	{
		// DirectML wants these two off; the CPU doesn't mind
		CHECK ("DisableMemPattern", ort->DisableMemPattern (so));
		CHECK ("SetSessionExecutionMode", ort->SetSessionExecutionMode (so, ORT_SEQUENTIAL));
		st = ort->SessionOptionsAppendExecutionProvider (so, "DML", keys, vals, 1);
		if (st)
		{
			fprintf (stderr, "q2onnx: no DirectML (%s), using the CPU\n", ort->GetErrorMessage (st));
			ort->ReleaseStatus (st);
		}
		else
			*provider = "DirectML";
	}
#else
	(void)cpu; (void)keys; (void)vals;	// the Linux build has no GPU provider
#endif

#ifdef _WIN32
	{
		wchar_t	wmodel[1024] = {0};

		MultiByteToWideChar (CP_UTF8, 0, model, -1, wmodel, 1024);
		st = ort->CreateSession (env, wmodel, so, &sess);
	}
#else
	st = ort->CreateSession (env, model, so, &sess);
#endif
	ort->ReleaseSessionOptions (so);
	if (st)
		Fail (model, st);
	return sess;
}

/*
=============
RunTile

Runs the model on a w x h block of img (RGB, 0..1, at x, y of an iw-wide
image).  Returns the result (planar RGB) and its scale.
=============
*/
static float *RunTile (OrtSession *sess, const char *in_name, const char *out_name,
	const float *img, int iw, int x, int y, int w, int h, int *scale)
{
	OrtMemoryInfo		*mem = NULL;
	OrtValue			*in = NULL, *out = NULL;
	OrtTensorTypeAndShapeInfo	*info = NULL;
	int64_t				shape[4] = { 1, 3, h, w }, oshape[4] = {0};
	size_t				ndim = 0;
	float				*plane = NULL, *res = NULL, *data = NULL;
	size_t				n = (size_t)w * h, on = 0;
	int					i = 0, j = 0, c = 0;

	// every element is written below: no need to clear it first
	plane = malloc (n * 3 * sizeof(float));
	for (c = 0; c < 3; c++)
		for (j = 0; j < h; j++)
			for (i = 0; i < w; i++)
				plane[c * n + (size_t)j * w + i] = img[((size_t)(y + j) * iw + x + i) * 3 + c];

	CHECK ("CreateCpuMemoryInfo", ort->CreateCpuMemoryInfo (OrtArenaAllocator, OrtMemTypeDefault, &mem));
	CHECK ("CreateTensorWithDataAsOrtValue", ort->CreateTensorWithDataAsOrtValue (mem, plane,
		n * 3 * sizeof(float), shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in));
	CHECK ("Run", ort->Run (sess, NULL, &in_name, (const OrtValue *const *)&in, 1, &out_name, 1, &out));

	CHECK ("GetTensorTypeAndShape", ort->GetTensorTypeAndShape (out, &info));
	CHECK ("GetDimensionsCount", ort->GetDimensionsCount (info, &ndim));
	if (ndim != 4)
	{
		fprintf (stderr, "q2onnx: the model's output has %d dimensions, not 4\n", (int)ndim);
		exit (1);
	}
	CHECK ("GetDimensions", ort->GetDimensions (info, oshape, 4));
	ort->ReleaseTensorTypeAndShapeInfo (info);
	*scale = (int)(oshape[2] / h);
	if (oshape[1] != 3 || *scale < 1 || oshape[2] != (int64_t)h * *scale || oshape[3] != (int64_t)w * *scale)
	{
		fprintf (stderr, "q2onnx: unexpected output size\n");
		exit (1);
	}
	CHECK ("GetTensorMutableData", ort->GetTensorMutableData (out, (void **)&data));
	on = n * 3 * *scale * *scale;
	res = malloc (on * sizeof(float));
	memcpy (res, data, on * sizeof(float));

	ort->ReleaseValue (out);
	ort->ReleaseValue (in);
	ort->ReleaseMemoryInfo (mem);
	free (plane);
	return res;
}

/*
=============
Upscale

Upscales one image in tiles; returns RGB bytes, (w*scale) x (h*scale).
=============
*/
static unsigned char *Upscale (OrtSession *sess, const char *in_name, const char *out_name,
	const unsigned char *src, int w, int h, int tile, int *scale_out)
{
	float			*img = NULL;
	unsigned char	*out = NULL;
	int				scale = 0, x0 = 0, y0 = 0, i = 0;
	size_t			n = (size_t)w * h * 3;

	img = malloc (n * sizeof(float));
	for (i = 0; i < (int)n; i++)
		img[i] = src[i] / 255.0f;

	for (y0 = 0; y0 < h; y0 += tile)
		for (x0 = 0; x0 < w; x0 += tile)
		{
			int		ya = y0 - PAD < 0 ? 0 : y0 - PAD;
			int		yb = y0 + tile + PAD > h ? h : y0 + tile + PAD;
			int		xa = x0 - PAD < 0 ? 0 : x0 - PAD;
			int		xb = x0 + tile + PAD > w ? w : x0 + tile + PAD;
			int		th = y0 + tile > h ? h - y0 : tile;
			int		tw = x0 + tile > w ? w - x0 : tile;
			int		tx = x0 - xa, ty = y0 - ya, s = 0, c = 0, x = 0, y = 0;
			int		rw = xb - xa, rh = yb - ya;
			float	*res = RunTile (sess, in_name, out_name, img, w, xa, ya, rw, rh, &s);
			size_t	rn = (size_t)rw * s * rh * s;

			if (!out)
			{
				scale = s;
				// the tiles cover every pixel: no need to clear it first
				out = malloc ((size_t)w * scale * h * scale * 3);
			}
			for (y = 0; y < th * scale; y++)
				for (x = 0; x < tw * scale; x++)
					for (c = 0; c < 3; c++)
					{
						float	v = res[c * rn + (size_t)(ty * scale + y) * rw * scale + tx * scale + x];
						int		b = (int)(v * 255.0f + 0.5f);

						out[((size_t)(y0 * scale + y) * w * scale + x0 * scale + x) * 3 + c] =
							b < 0 ? 0 : b > 255 ? 255 : (unsigned char)b;
					}
			free (res);
		}
	free (img);
	*scale_out = scale;
	return out;
}

static int ListCompare (const void *a, const void *b)
{
	return strcmp (*(char *const *)a, *(char *const *)b);
}

/*
=============
ListPngs

The sorted names of dir's .png files.
=============
*/
static char **ListPngs (const char *dir, int *count)
{
	char	**names = NULL;
	int		n = 0, max = 0;

#ifdef _WIN32
	char				path[1024] = {0};
	struct _finddata_t	fd = {0};
	intptr_t			hnd = 0;

	snprintf (path, sizeof(path), "%s/*.png", dir);
	hnd = _findfirst (path, &fd);
	if (hnd != -1)
	{
		do
		{
			const char	*fname = fd.name;
#else
	DIR				*d = opendir (dir);
	struct dirent	*de = NULL;

	if (d)
	{
		while ((de = readdir (d)))
		{
			const char	*fname = de->d_name;
			size_t		len = strlen (fname);

			if (len < 5 || strcmp (fname + len - 4, ".png"))
				continue;
#endif
			if (n == max)
			{
				max = max ? max * 2 : 256;
				names = realloc (names, max * sizeof(char *));
			}
			names[n++] = strdup (fname);
#ifdef _WIN32
		} while (_findnext (hnd, &fd) == 0);
		_findclose (hnd);
	}
#else
		}
		closedir (d);
	}
#endif
	if (n)
		qsort (names, n, sizeof(char *), ListCompare);
	*count = n;
	return names;
}

static int FileSize (const char *path)
{
	FILE	*f = fopen (path, "rb");
	long	size = 0;

	if (!f)
		return 0;
	fseek (f, 0, SEEK_END);
	size = ftell (f);
	fclose (f);
	return (int)size;
}

static void MakeDir (const char *dir)
{
#ifdef _WIN32
	CreateDirectoryA (dir, NULL);
#else
	mkdir (dir, 0755);
#endif
}

static int Replace (const char *from, const char *to)
{
#ifdef _WIN32
	return MoveFileExA (from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
	return rename (from, to);
#endif
}

int main (int argc, char **argv)
{
	const char	*args[4] = {0};
	int			nargs = 0, tile = 256, cpu = 0, i = 0, count = 0, done = 0;
	OrtEnv		*env = NULL;
	OrtSession	*sess = NULL;
	OrtAllocator	*alloc = NULL;
	char		*in_name = NULL, *out_name = NULL, **names = NULL;
	const char	*provider = NULL;

	for (i = 1; i < argc; i++)
	{
		if (!strcmp (argv[i], "--tile") && i + 1 < argc)
			tile = atoi (argv[++i]);
		else if (!strcmp (argv[i], "--cpu"))
			cpu = 1;
		else if (argv[i][0] == '-' && argv[i][1] == '-')
		{
			fprintf (stderr, "q2onnx: unknown option %s\n", argv[i]);
			return 1;
		}
		else if (nargs < 4)
			args[nargs++] = argv[i];
		else
			nargs = 5;
	}
	if (nargs != 4 || tile < 16)
	{
		fprintf (stderr, "usage: q2onnx <onnxruntime dir> <model.onnx> <in dir> <out dir> [--tile 256] [--cpu]\n");
		return 1;
	}

	LoadOrt (args[0]);
	CHECK ("CreateEnv", ort->CreateEnv (ORT_LOGGING_LEVEL_ERROR, "q2onnx", &env));
	sess = OpenModel (env, args[1], cpu, &provider);
	CHECK ("GetAllocatorWithDefaultOptions", ort->GetAllocatorWithDefaultOptions (&alloc));
	CHECK ("SessionGetInputName", ort->SessionGetInputName (sess, 0, alloc, &in_name));
	CHECK ("SessionGetOutputName", ort->SessionGetOutputName (sess, 0, alloc, &out_name));
	{
		const char	*m = args[1] + strlen (args[1]);

		while (m > args[1] && m[-1] != '/' && m[-1] != '\\')
			m--;
		printf ("q2onnx: %s on %s\n", m, provider);
	}
	fflush (stdout);

	MakeDir (args[3]);
	names = ListPngs (args[2], &count);
	for (i = 0; i < count; i++)
	{
		char			src[1024] = {0}, dst[1024] = {0}, part[1100] = {0};
		unsigned char	*pix = NULL, *res = NULL;
		int				w = 0, h = 0, comp = 0, scale = 0;

		snprintf (src, sizeof(src), "%s/%s", args[2], names[i]);
		snprintf (dst, sizeof(dst), "%s/%s", args[3], names[i]);
		if (FileSize (dst) > 0)
			continue;
		pix = stbi_load (src, &w, &h, &comp, 3);
		if (!pix)
		{
			fprintf (stderr, "q2onnx: can't read %s\n", src);
			return 1;
		}
		res = Upscale (sess, in_name, out_name, pix, w, h, tile, &scale);
		snprintf (part, sizeof(part), "%s.part.png", dst);
		if (!stbi_write_png (part, w * scale, h * scale, 3, res, w * scale * 3) || Replace (part, dst))
		{
			fprintf (stderr, "q2onnx: can't write %s\n", dst);
			return 1;
		}
		stbi_image_free (pix);
		free (res);
		pix = NULL;
		res = NULL;
		done++;
		if ((i + 1) % 50 == 0 || i + 1 == count)
		{
			printf ("%d/%d\n", i + 1, count);
			fflush (stdout);
		}
	}
	printf ("q2onnx: %d upscaled, %d already done\n", done, count - done);

	ort->ReleaseStatus (ort->AllocatorFree (alloc, in_name));
	ort->ReleaseStatus (ort->AllocatorFree (alloc, out_name));
	for (i = 0; i < count; i++)
		free (names[i]);
	free (names);
	ort->ReleaseSession (sess);
	ort->ReleaseEnv (env);
	return 0;
}
