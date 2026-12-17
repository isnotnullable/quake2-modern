/*
** r_prof.c - built-in sampling profiler (sw_profile)
**
** "sw_profile [seconds]" samples the instruction pointer of the main thread
** and every render worker about once a millisecond for the given time
** (default 10 s), then writes <gamedir>/swprof.txt: the load addresses of
** quake2.exe and ref_soft.dll and a histogram of sampled addresses.  It
** needs no admin rights and no external tools; addresses are turned into
** function names offline with the matching (unstripped) binaries.
*/

#include "r_local.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#define PROF_HASH		(1 << 17)
#define PROF_THREADS	(1 + 64)

// ip and module bases are full pointers: 64 bits in the x64 build
typedef struct
{
	ULONG_PTR	ip;
	DWORD	count;
	int		thread;
} profslot_t;

static profslot_t	*prof_table;
static HANDLE		prof_threads[PROF_THREADS];
static int			prof_numthreads;
static DWORD		prof_samples[PROF_THREADS];
static DWORD		prof_misses;
static volatile int	prof_stop;
static HANDLE		prof_sampler;
static int			prof_ms;
static char			prof_path[MAX_OSPATH];
static int			prof_auto_seconds;

int RT_GetThreadHandles (HANDLE *out, int max);

static void Prof_Add (ULONG_PTR ip, int thread)
{
	DWORD h = (DWORD)((((unsigned long long)ip >> 2) ^ ((unsigned long long)ip >> 32)) * 2654435761u) & (PROF_HASH - 1);
	int n;

	for (n=0 ; n<64 ; n++, h = (h + 1) & (PROF_HASH - 1))
	{
		profslot_t *s = &prof_table[h];
		if (!s->count)
		{
			s->ip = ip;
			s->thread = thread;
			s->count = 1;
			return;
		}
		if (s->ip == ip && s->thread == thread)
		{
			s->count++;
			return;
		}
	}
	prof_misses++;
}

static void Prof_Write (void)
{
	FILE	*f = fopen (prof_path, "w");
	int		i;

	if (!f)
		return;
	fprintf (f, "# sw_profile %d ms, threads %d, sw_texfilter %g, sw_threads %d, %dx%d\n",
		prof_ms, prof_numthreads, sw_texfilter->value, r_numthreads, vid.width, vid.height);
	fprintf (f, "module quake2.exe %08llx\n", (unsigned long long)(size_t)GetModuleHandleA (NULL));
	fprintf (f, "module ref_soft.dll %08llx\n", (unsigned long long)(size_t)GetModuleHandleA ("ref_soft.dll"));
	{
		// every other module, so time in system DLLs (present, waits) can
		// be told apart: "dll <name> <base> <size>"
		HANDLE			snap = CreateToolhelp32Snapshot (TH32CS_SNAPMODULE, 0);
		MODULEENTRY32	me;
		if (snap != INVALID_HANDLE_VALUE)
		{
			me.dwSize = sizeof(me);
			if (Module32First (snap, &me))
				do
					fprintf (f, "dll %s %08llx %08lx\n", me.szModule,
						(unsigned long long)(size_t)me.modBaseAddr, (unsigned long)me.modBaseSize);
				while (Module32Next (snap, &me));
			CloseHandle (snap);
		}
	}
	for (i=0 ; i<prof_numthreads ; i++)
		fprintf (f, "thread %d samples %lu\n", i, (unsigned long)prof_samples[i]);
	fprintf (f, "misses %lu\n", (unsigned long)prof_misses);
	for (i=0 ; i<PROF_HASH ; i++)
		if (prof_table[i].count)
			fprintf (f, "ip %08llx %d %lu\n", (unsigned long long)prof_table[i].ip, prof_table[i].thread,
				(unsigned long)prof_table[i].count);
	fclose (f);
}

static DWORD WINAPI Prof_Thread (LPVOID unused)
{
	DWORD start = GetTickCount ();
	int i;

	HMODULE	winmm = LoadLibraryA ("winmm.dll");
	UINT (WINAPI *pBegin)(UINT) = winmm ? (void *)GetProcAddress (winmm, "timeBeginPeriod") : NULL;
	UINT (WINAPI *pEnd)(UINT) = winmm ? (void *)GetProcAddress (winmm, "timeEndPeriod") : NULL;

	if (pBegin)
		pBegin (1);	// 1 ms sleeps
	while (!prof_stop && GetTickCount () - start < (DWORD)prof_ms)
	{
		for (i=0 ; i<prof_numthreads ; i++)
		{
			CONTEXT ctx;
			if (SuspendThread (prof_threads[i]) == (DWORD)-1)
				continue;
			ctx.ContextFlags = CONTEXT_CONTROL;
			if (GetThreadContext (prof_threads[i], &ctx))
			{
#ifdef _WIN64
				Prof_Add (ctx.Rip, i);
#else
				Prof_Add (ctx.Eip, i);
#endif
				prof_samples[i]++;
			}
			ResumeThread (prof_threads[i]);
		}
		Sleep (1);
	}
	if (pEnd)
		pEnd (1);

	if (!prof_stop)
		Prof_Write ();
	return 0;
}

static void Prof_Finish (void)
{
	int i;

	if (!prof_sampler)
		return;
	WaitForSingleObject (prof_sampler, INFINITE);
	CloseHandle (prof_sampler);
	prof_sampler = NULL;
	for (i=0 ; i<prof_numthreads ; i++)
		CloseHandle (prof_threads[i]);
	prof_numthreads = 0;
	free (prof_table);
	prof_table = NULL;
}

void R_Profile_f (void)
{
	HANDLE	workers[64];
	int		n, i;

	if (prof_sampler)
	{
		if (WaitForSingleObject (prof_sampler, 0) != WAIT_OBJECT_0)
		{
			ri.Con_Printf (PRINT_ALL, "sw_profile: already running\n");
			return;
		}
		Prof_Finish ();
	}

	if (prof_auto_seconds)
	{
		prof_ms = prof_auto_seconds * 1000;
		prof_auto_seconds = 0;
	}
	else
		prof_ms = ri.Cmd_Argc () > 1 ? atoi (ri.Cmd_Argv (1)) * 1000 : 10000;
	if (prof_ms <= 0)
		prof_ms = 10000;
	Com_sprintf (prof_path, sizeof(prof_path), "%s/swprof.txt", ri.FS_Gamedir ());

	prof_table = calloc (PROF_HASH, sizeof(profslot_t));
	if (!prof_table)
		return;
	memset (prof_samples, 0, sizeof(prof_samples));
	prof_misses = 0;
	prof_stop = 0;

	prof_numthreads = 0;
	DuplicateHandle (GetCurrentProcess (), GetCurrentThread (), GetCurrentProcess (),
		&prof_threads[prof_numthreads++], 0, FALSE, DUPLICATE_SAME_ACCESS);
	n = RT_GetThreadHandles (workers, 64);
	for (i=0 ; i<n && prof_numthreads < PROF_THREADS ; i++)
		DuplicateHandle (GetCurrentProcess (), workers[i], GetCurrentProcess (),
			&prof_threads[prof_numthreads++], 0, FALSE, DUPLICATE_SAME_ACCESS);

	prof_sampler = CreateThread (NULL, 64*1024, Prof_Thread, NULL, 0, NULL);
	SetThreadPriority (prof_sampler, THREAD_PRIORITY_TIME_CRITICAL);
	ri.Con_Printf (PRINT_ALL, "sw_profile: sampling %d threads for %d s -> %s\n",
		prof_numthreads, prof_ms / 1000, prof_path);
}

/*
** R_ProfileFrame: "+set sw_profile_auto N" starts an N-second profile at the
** first frame that renders a world (e.g. when a timedemo starts), with no
** key presses needed.
*/
void R_ProfileFrame (void)
{
	static cvar_t *sw_profile_auto;

	if (!sw_profile_auto)
		sw_profile_auto = ri.Cvar_Get ("sw_profile_auto", "0", 0);
	if (sw_profile_auto->value <= 0 || !r_worldmodel || prof_sampler)
		return;

	prof_auto_seconds = (int)sw_profile_auto->value;
	ri.Cvar_Set ("sw_profile_auto", "0");
	R_Profile_f ();
}

void R_ProfileShutdown (void)
{
	if (!prof_sampler)
		return;
	prof_stop = 1;
	Prof_Finish ();
}

#else

void R_ProfileFrame (void)
{
}

void R_Profile_f (void)
{
	ri.Con_Printf (PRINT_ALL, "sw_profile: Windows only for now\n");
}

void R_ProfileShutdown (void)
{
}

#endif
