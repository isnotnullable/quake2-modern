/*
** cl_bench.c: benchmark results files (tools/benchmark)
**
** With bench_out set, a timedemo records every frame's time and, when the
** demo ends, adds a run to the JSON file bench_out names (made if missing):
** the machine (CPU model and features, logical cores, RAM, OS version), and
** per run the renderer, its GPU and driver strings, the resolution, the
** build, the settings that matter for speed, the fps and every frame's time.
** No user name, computer name, path, serial number or address is written,
** so the files can go straight into the repository (benchmarks/).
** bench_quit 1 quits afterwards.  Test runs (test_background) don't write
** config.cfg, so the player's settings are untouched.
**
** These are test tools, built only when Q2_TEST_TOOLS is defined (CMake
** -DQ2_TEST_TOOLS=ON, the default for local and CI builds; the release
** build turns it off).  A server can put any console text into the
** client's command buffer (id's stufftext), and bench_out names any file
** to read and rewrite, so a released game must not have it.  Without
** Q2_TEST_TOOLS a timedemo prints its fps as in id's game and nothing more.
*/
#include "client.h"

#ifndef Q2_TEST_TOOLS
void CL_Bench_Init (void) {}
void CL_Bench_Frame (void) {}
void CL_Bench_Stage (int which, unsigned long long us) {}
void CL_Bench_Done (int frames, int msec) {}
void CL_Bench_Drop (void) {}
#else	// Q2_TEST_TOOLS
#include <time.h>
#include <SDL3/SDL.h>

#if defined(_WIN32)
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601	// GetActiveProcessorCount
#endif
#include <windows.h>
#else
#include <sys/utsname.h>
#endif

#if defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) || defined(_M_X64)
#define BENCH_X86 1
#if defined(_MSC_VER)
#include <intrin.h>
static void bench_cpuid (unsigned leaf, unsigned sub, unsigned r[4])
{
	int	v[4];
	__cpuidex (v, leaf, sub);
	r[0] = v[0]; r[1] = v[1]; r[2] = v[2]; r[3] = v[3];
}
#else
#include <cpuid.h>
static void bench_cpuid (unsigned leaf, unsigned sub, unsigned r[4])
{
	__cpuid_count (leaf, sub, r[0], r[1], r[2], r[3]);
}
#endif
#endif

static void bench_strncpyz (char *dst, const char *src, int size)
{
	strncpy (dst, src, size - 1);
	dst[size - 1] = 0;
}

static void bench_strcat (char *dst, int size, const char *src)
{
	int len = strlen (dst);
	if (len < size - 1)
		bench_strncpyz (dst + len, src, size - len);
}

extern int	vid_realwidth, vid_realheight;	// cl_scrn.c: pixels, not the UI scale

static cvar_t	*bench_out;
static cvar_t	*bench_quit;
static cvar_t	*bench_shots;		// "100,500": screenshots at these timedemo frames (for image checks)

static float	*frame_ms;
static float	*stage_ms;			// per frame: render, present, render-thread jobs
static int		num_frames, max_frames;
static unsigned long long	last_us;
static double	acc_us[2];			// this frame so far: render, present
static cvar_t	*r_jobs_ms;			// set by ref_soft: time its threads worked in the last RenderFrame

/* the client's time in re.RenderFrame (0) and re.EndFrame (1) */
void CL_Bench_Stage (int which, unsigned long long us)
{
	if (bench_out && bench_out->string[0] && which >= 0 && which < 2)
		acc_us[which] += us;
}

void CL_Bench_Init (void)
{
	bench_out = Cvar_Get ("bench_out", "", 0);
	bench_quit = Cvar_Get ("bench_quit", "0", 0);
	bench_shots = Cvar_Get ("bench_shots", "", 0);
	r_jobs_ms = Cvar_Get ("r_jobs_ms", "0", 0);
}

/* each timedemo frame, from V_RenderView */
void CL_Bench_Frame (void)
{
	unsigned long long	now;

	// a timedemo draws every demo frame once, so frame N is the same image
	// on every run: the screenshot is taken before the next frame is drawn
	if (bench_shots && bench_shots->string[0])
	{
		const char	*p = bench_shots->string;
		while (*p)
		{
			if (atoi (p) == cl.timedemo_frames)
			{
				Cbuf_AddText ("screenshot\n");
				break;
			}
			while (*p && *p != ',')
				p++;
			if (*p == ',')
				p++;
		}
	}

	if (!bench_out || !bench_out->string[0])
		return;
	now = Sys_Microseconds ();
	if (cl.timedemo_frames <= 1 || !last_us)
	{
		num_frames = 0;		// a new timedemo
		last_us = now;
		acc_us[0] = acc_us[1] = 0;
		return;
	}
	if (num_frames == max_frames)
	{
		int		m = max_frames ? max_frames * 2 : 4096;
		float	*n = realloc (frame_ms, m * sizeof(float));
		float	*n3 = n ? realloc (stage_ms, m * 3 * sizeof(float)) : NULL;
		if (n)
			frame_ms = n;
		if (!n || !n3)
			return;
		stage_ms = n3;
		max_frames = m;
	}
	stage_ms[num_frames*3 + 0] = acc_us[0] / 1000.0f;
	stage_ms[num_frames*3 + 1] = acc_us[1] / 1000.0f;
	stage_ms[num_frames*3 + 2] = r_jobs_ms ? r_jobs_ms->value : 0;
	acc_us[0] = acc_us[1] = 0;
	frame_ms[num_frames++] = (now - last_us) / 1000.0f;
	last_us = now;
}

/* JSON string: printable ASCII only, quotes and backslashes escaped */
static void json_str (FILE *f, const char *s)
{
	fputc ('"', f);
	for ( ; s && *s; s++)
	{
		unsigned char c = *s;
		if (c == '"' || c == '\\')
			fprintf (f, "\\%c", c);
		else if (c >= 32 && c < 127)
			fputc (c, f);
	}
	fputc ('"', f);
}

static void cpu_model (char *out, int size)
{
#ifdef BENCH_X86
	unsigned	r[4], brand[12];
	int			i;
	char		*s;

	bench_cpuid (0x80000000, 0, r);
	if (r[0] >= 0x80000004)
	{
		for (i = 0; i < 3; i++)
			bench_cpuid (0x80000002 + i, 0, brand + i * 4);
		memcpy (out, brand, size < 48 ? size : 48);
		out[size < 48 ? size - 1 : 47] = 0;
		for (s = out; *s == ' '; s++)
			;
		memmove (out, s, strlen (s) + 1);
		for (i = strlen (out) - 1; i >= 0 && out[i] == ' '; i--)
			out[i] = 0;
		return;
	}
#endif
	bench_strncpyz (out, "unknown", size);
}

/* instruction sets the software renderer can use (Bulldozer: AVX, no AVX2) */
static void cpu_features (char *out, int size)
{
	out[0] = 0;
#ifdef BENCH_X86
	{
		unsigned	r1[4], r7[4] = {0}, r0[4];
		bench_cpuid (0, 0, r0);
		bench_cpuid (1, 0, r1);
		if (r0[0] >= 7)
			bench_cpuid (7, 0, r7);
		if (r1[3] & (1u<<26)) bench_strcat (out, size, "sse2 ");
		if (r1[2] & (1u<<0))  bench_strcat (out, size, "sse3 ");
		if (r1[2] & (1u<<9))  bench_strcat (out, size, "ssse3 ");
		if (r1[2] & (1u<<19)) bench_strcat (out, size, "sse4.1 ");
		if (r1[2] & (1u<<20)) bench_strcat (out, size, "sse4.2 ");
		if (r1[2] & (1u<<28)) bench_strcat (out, size, "avx ");
		if (r1[2] & (1u<<12)) bench_strcat (out, size, "fma ");
		if (r7[1] & (1u<<5))  bench_strcat (out, size, "avx2 ");
		if (r7[1] & (1u<<16)) bench_strcat (out, size, "avx512f ");
	}
#elif defined(__aarch64__) || defined(_M_ARM64)
	bench_strcat (out, size, "neon ");
#endif
	if (out[0])
		out[strlen (out) - 1] = 0;
}

static void os_version (char *out, int size)
{
#if defined(_WIN32)
	typedef LONG (WINAPI *rtlgetversion_t) (OSVERSIONINFOW *);
	OSVERSIONINFOW		v;
	rtlgetversion_t		fn = (rtlgetversion_t)(void *)GetProcAddress (GetModuleHandleA ("ntdll.dll"), "RtlGetVersion");

	memset (&v, 0, sizeof(v));
	v.dwOSVersionInfoSize = sizeof(v);
	if (fn && fn (&v) == 0)
		Com_sprintf (out, size, "Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
	else
		bench_strncpyz (out, "Windows", size);
#else
	struct utsname	u;
	if (uname (&u) == 0)
		Com_sprintf (out, size, "%s %s %s", u.sysname, u.release, u.machine);	// no host name
	else
		bench_strncpyz (out, "unknown", size);
#endif
}

static int cmp_float (const void *a, const void *b)
{
	float x = *(const float *)a, y = *(const float *)b;
	return x < y ? -1 : x > y;
}

/* the run as one JSON object */
static void write_run (FILE *f, int frames, float seconds)
{
	float		*sorted;
	float		median = 0, p99 = 0;
	int			i;
	time_t		t = time (NULL);
	struct tm	*tm = gmtime (&t);
	char		date[32];

	strftime (date, sizeof(date), "%Y-%m-%dT%H:%M:%SZ", tm);

	sorted = malloc ((num_frames ? num_frames : 1) * sizeof(float));
	if (sorted && num_frames)
	{
		memcpy (sorted, frame_ms, num_frames * sizeof(float));
		qsort (sorted, num_frames, sizeof(float), cmp_float);
		median = sorted[num_frames / 2];
		p99 = sorted[(num_frames * 99) / 100];
	}
	free (sorted);

	fprintf (f, "    {\n      \"date\": ");
	json_str (f, date);
	fprintf (f, ",\n      \"build\": ");
	json_str (f, Com_VersionString ());
	fprintf (f, ",\n      \"demo\": ");
	json_str (f, Cvar_VariableString ("bench_demo"));
	fprintf (f, ",\n      \"renderer\": ");
	json_str (f, Cvar_VariableString ("vid_ref"));
	fprintf (f, ",\n      \"gpu\": ");
	json_str (f, Cvar_VariableString ("r_gpu"));
	fprintf (f, ",\n      \"driver\": ");
	json_str (f, Cvar_VariableString ("r_driver"));
	fprintf (f, ",\n      \"width\": %d,\n      \"height\": %d", vid_realwidth, vid_realheight);
	fprintf (f, ",\n      \"settings\": {\"sw_texfilter\": %g, \"sw_threads\": %g, \"r_reflect\": %g, \"vid_vsync\": %g, \"vid_maxfps\": %g, \"r_upscaled\": %g, \"sw_simd\": %g, \"sw_threadspin\": %g, \"sw_threadaffinity\": %g}",
		Cvar_VariableValue ("sw_texfilter"), Cvar_VariableValue ("sw_threads"),
		Cvar_VariableValue ("r_reflect"), Cvar_VariableValue ("vid_vsync"),
		Cvar_VariableValue ("vid_maxfps"), Cvar_VariableValue ("r_upscaled"),
		Cvar_VariableValue ("sw_simd"), Cvar_VariableValue ("sw_threadspin"),
		Cvar_VariableValue ("sw_threadaffinity"));
	fprintf (f, ",\n      \"frames\": %d,\n      \"seconds\": %.3f,\n      \"fps\": %.1f", frames, seconds,
		seconds > 0 ? frames / seconds : 0);
	fprintf (f, ",\n      \"median_ms\": %.2f,\n      \"p99_ms\": %.2f", median, p99);
	fprintf (f, ",\n      \"frame_ms\": [");
	for (i = 0; i < num_frames; i++)
		fprintf (f, "%s%.2f", i ? (i % 20 ? "," : ",\n        ") : "\n        ", frame_ms[i]);
	fprintf (f, "\n      ]");
	{
		// where each frame went, the frame before the one frame_ms[i] ends:
		// the 3D view (re.RenderFrame), presenting it (re.EndFrame) and, for
		// the software renderer, the time its threads worked inside the view
		static const char *names[3] = { "render_ms", "present_ms", "jobs_ms" };
		int k;
		for (k = 0; k < 3; k++)
		{
			fprintf (f, ",\n      \"%s\": [", names[k]);
			for (i = 0; i < num_frames; i++)
				fprintf (f, "%s%.2f", i ? (i % 20 ? "," : ",\n        ") : "\n        ", stage_ms[i*3 + k]);
			fprintf (f, "\n      ]");
		}
	}
	fprintf (f, "\n    }");
}

/* the logical CPUs this process can run on: SDL sees one processor group,
** and a 32-bit process at most 32 */
static int bench_usable_cores (void)
{
#if defined(_WIN32)
	DWORD n = GetActiveProcessorCount (ALL_PROCESSOR_GROUPS);
	if (n > 0)
		return (int)n;
#endif
	return SDL_GetNumLogicalCPUCores ();
}

/* every logical CPU in the machine. A 32-bit process on 64-bit Windows
** (WOW64) is shown at most 32 by GetSystemInfo and GetActiveProcessorCount,
** but GetSystemCpuSetInformation (Windows 10) lists them all: each entry
** starts with its DWORD size and DWORD type, 0 = CpuSetInformation. */
static int bench_logical_cores (void)
{
#if defined(_WIN32)
	typedef BOOL (WINAPI *gscsi_t) (void *, ULONG, PULONG, HANDLE, ULONG);
	gscsi_t	gscsi = (gscsi_t)GetProcAddress (GetModuleHandleA ("kernel32.dll"), "GetSystemCpuSetInformation");
	ULONG	len = 0;
	byte	*buf, *p;
	int		n = 0;

	if (gscsi)
	{
		gscsi (NULL, 0, &len, GetCurrentProcess (), 0);
		if (len && (buf = malloc (len)) != NULL)
		{
			if (gscsi (buf, len, &len, GetCurrentProcess (), 0))
				for (p = buf ; p + 8 <= buf + len && *(DWORD *)p ; p += *(DWORD *)p)
					if (((DWORD *)p)[1] == 0)
						n++;
			free (buf);
		}
		if (n > 0)
			return n;
	}
#endif
	return bench_usable_cores ();
}

/* an error ended the run (no map, no demo...): don't sit hidden forever */
void CL_Bench_Drop (void)
{
	CL_CaptureError ();	// the same for a capture (capture_quit)
	if (bench_quit && bench_quit->value)
		Cbuf_AddText ("quit\n");
}

/* when a timedemo ends, from CL_Disconnect */
void CL_Bench_Done (int frames, int msec)
{
	char	*old = NULL;
	long	len = 0;
	FILE	*f;
	char	path[MAX_OSPATH];

	if (!bench_out || !bench_out->string[0] || frames <= 0)
	{
		if (bench_quit && bench_quit->value)
			Cbuf_AddText ("quit\n");
		return;
	}

	bench_strncpyz (path, bench_out->string, sizeof(path));

	// an existing file: keep it, and add this run before its closing "]}"
	f = fopen (path, "rb");
	if (f)
	{
		fseek (f, 0, SEEK_END);
		len = ftell (f);
		fseek (f, 0, SEEK_SET);
		old = malloc (len + 1);
		if (old && fread (old, 1, len, f) == (size_t)len)
			old[len] = 0;
		else
		{
			free (old);
			old = NULL;
		}
		fclose (f);
	}

	f = fopen (path, "wb");
	if (!f)
	{
		Com_Printf ("bench: couldn't write %s\n", path);
		free (old);
		return;
	}

	if (old)
	{
		char *end = strrchr (old, ']');
		if (end)
			*end = 0;
		while (end && end > old && (end[-1] == '\n' || end[-1] == ' '))
			*--end = 0;
		fprintf (f, "%s,\n", old);
	}
	else
	{
		char	cpu[64], feat[128], os[128];

		cpu_model (cpu, sizeof(cpu));
		cpu_features (feat, sizeof(feat));
		os_version (os, sizeof(os));
		fprintf (f, "{\n  \"format\": 1,\n  \"system\": {\n    \"cpu\": ");
		json_str (f, cpu);
		fprintf (f, ",\n    \"cpu_features\": ");
		json_str (f, feat);
		fprintf (f, ",\n    \"logical_cores\": %d,\n    \"usable_cores\": %d,\n    \"ram_mb\": %d,\n    \"os\": ",
			bench_logical_cores (), bench_usable_cores (), SDL_GetSystemRAM ());
		json_str (f, os);
		fprintf (f, "\n  },\n  \"runs\": [\n");
	}
	write_run (f, frames, msec / 1000.0f);
	fprintf (f, "\n  ]\n}\n");
	fclose (f);
	free (old);

	Com_Printf ("bench: %d frames, %.1f fps -> %s\n", frames, msec > 0 ? frames * 1000.0f / msec : 0, path);
	num_frames = 0;
	last_us = 0;

	if (bench_quit->value)
		Cbuf_AddText ("quit\n");
}
#endif	// Q2_TEST_TOOLS
