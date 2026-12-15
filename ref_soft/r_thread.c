/*
** r_thread.c - a small worker pool for the software renderer
**
** R_RunJobs(fn, n, arg) runs fn(0..n-1, arg) across the pool and the calling
** thread, and returns when all jobs are done.  Jobs are handed out through an
** atomic counter, so uneven jobs balance themselves.
**
** sw_threads 0 = automatic, 1 = single-threaded, N = N threads in total.
**
** sw_threadaffinity picks which CPUs the pool runs on (Windows; elsewhere
** threads are left to the OS):
**   0  auto: every logical CPU of the fastest efficiency class, so the
**      E-cores of Intel hybrid chips are left out; elsewhere this is the
**      same as 1.  (Narrowing to one NUMA node, one CCD or physical cores
**      only was measured slower on a 32-core Threadripper 2990WX: this
**      work is throughput-bound and splits cleanly by screen rows.)
**   1  no pinning: every logical CPU, scheduled by the OS (the old way)
**   2  one L3 group (one CCX on Zen 1/2, one CCD on Zen 3+)
**   3  one NUMA node
**   4  every physical core (no SMT siblings), pinned
**   5  every logical CPU, pinned
**
** sw_maincore picks the CPU for the main thread, which runs the game,
** client, sound and its own share of the rendering:
**  -1  auto: the CPUs with the highest SchedulingClass (Windows' own
**      ranking) are timed with a short benchmark the first time the pool is
**      built, and the fastest core wins (one boosts higher on most chips:
**      Intel's favoured cores, AMD's CPPC preferred cores).  The render
**      workers are then kept off that core.
**  -2  off: the main thread is not pinned to one core (the old way)
**   N  logical CPU N (as Task Manager numbers them in the first group)
** The topology comes from GetSystemCpuSetInformation (cores, last-level
** cache, NUMA node and efficiency class per logical CPU) plus the L3 sizes
** from GetLogicalProcessorInformationEx, so new CPUs need no table.
*/

#include "r_local.h"
#include <time.h>

#ifdef _WIN32
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0601
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE				rt_thread_t;
typedef HANDLE				rt_sem_t;
#define RT_SemCreate(s)		((s) = CreateSemaphore (NULL, 0, 0x7FFFFFFF, NULL))
#define RT_SemPost(s, n)	ReleaseSemaphore ((s), (n), NULL)
#define RT_SemWait(s)		WaitForSingleObject ((s), INFINITE)
#define RT_SemDestroy(s)	CloseHandle (s)
#define RT_AtomicInc(p)		InterlockedIncrement ((volatile LONG *)(p))
#define RT_AtomicXchg(p, v)	InterlockedExchange ((volatile LONG *)(p), (v))
#define RT_AtomicLoad(p)	(*(volatile LONG *)(p))	// a plain load: x86 loads are ordered, and spinning on a locked op would fight for the line
#define RT_Pause()			YieldProcessor ()
static int RT_NumCPUs (void)
{
	SYSTEM_INFO si;
	DWORD n = GetActiveProcessorCount (ALL_PROCESSOR_GROUPS);
	if (n)
		return n;
	GetSystemInfo (&si);
	return si.dwNumberOfProcessors;
}

/*
** CPU topology
*/
#define MAX_TOPO_CPUS	256

typedef struct
{
	WORD	group;
	BYTE	index;			// within the group
	BYTE	core;			// CoreIndex (same for SMT siblings)
	BYTE	llc;			// LastLevelCacheIndex
	BYTE	node;			// NumaNodeIndex
	BYTE	eff;			// EfficiencyClass: higher = faster core
	BYTE	primary;		// first logical CPU of its core
	BYTE	sched;			// SchedulingClass: higher = preferred
	DWORD	l3size;
} topocpu_t;

static topocpu_t	topo[MAX_TOPO_CPUS];
static int			topo_count;
static int			sel[MAX_TOPO_CPUS];	// chosen CPUs, indices into topo
static int			sel_count;
static char			topo_desc[256];

typedef BOOL (WINAPI *GSCSI_t)(PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);

static void RT_ReadTopology (void)
{
	GSCSI_t		pGSCSI;
	ULONG		len = 0;
	byte		*buf, *p;
	DWORD		len2 = 0;
	int			i, j;

	topo_count = 0;
	pGSCSI = (GSCSI_t)GetProcAddress (GetModuleHandleA ("kernel32.dll"), "GetSystemCpuSetInformation");
	if (!pGSCSI)
		return;		// before Windows 10: no pinning

	pGSCSI (NULL, 0, &len, GetCurrentProcess (), 0);
	if (!len || !(buf = malloc (len)))
		return;
	if (pGSCSI ((PSYSTEM_CPU_SET_INFORMATION)buf, len, &len, GetCurrentProcess (), 0))
	{
		for (p = buf ; p < buf + len && topo_count < MAX_TOPO_CPUS ; p += ((PSYSTEM_CPU_SET_INFORMATION)p)->Size)
		{
			PSYSTEM_CPU_SET_INFORMATION c = (PSYSTEM_CPU_SET_INFORMATION)p;
			topocpu_t *t;
			if (c->Type != CpuSetInformation)
				continue;
			t = &topo[topo_count++];
			t->group = c->CpuSet.Group;
			t->index = c->CpuSet.LogicalProcessorIndex;
			t->core = c->CpuSet.CoreIndex;
			t->llc = c->CpuSet.LastLevelCacheIndex;
			t->node = c->CpuSet.NumaNodeIndex;
			t->eff = c->CpuSet.EfficiencyClass;
			t->sched = c->CpuSet.SchedulingClass;
			t->l3size = 0;
		}
	}
	free (buf);

	for (i=0 ; i<topo_count ; i++)
	{
		topo[i].primary = 1;
		for (j=0 ; j<i ; j++)
			if (topo[j].core == topo[i].core && topo[j].group == topo[i].group)
				topo[i].primary = 0;
	}

	// L3 sizes, by the cache's processor mask
	GetLogicalProcessorInformationEx (RelationCache, NULL, &len2);
	if (len2 && (buf = malloc (len2)))
	{
		if (GetLogicalProcessorInformationEx (RelationCache, (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)buf, &len2))
		{
			for (p = buf ; p < buf + len2 ; p += ((PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)p)->Size)
			{
				PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX e = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)p;
				if (e->Relationship != RelationCache || e->Cache.Level != 3)
					continue;
				for (i=0 ; i<topo_count ; i++)
					if (topo[i].group == e->Cache.GroupMask.Group
						&& (e->Cache.GroupMask.Mask & ((KAFFINITY)1 << topo[i].index)))
						topo[i].l3size = e->Cache.CacheSize;
			}
		}
		free (buf);
	}
}

/*
** RT_SelectCPUs: fill sel[] for an affinity mode
*/
static int RT_Keep (int i, int mode, int bestllc, int bestnode, int besteff)
{
	topocpu_t *t = &topo[i];

	switch (mode)
	{
	case 0:	return t->eff == besteff;
	case 2:	return t->llc == bestllc;
	case 3:	return t->node == bestnode;
	case 4:	return t->primary;
	default: return 1;
	}
}

static void RT_SelectCPUs (int mode)
{
	int		i, besteff = 0, bestnode = 0, bestllc = -1, nnodes = 0, nllc = 0;
	int		nodecount[256], llccount[256];
	DWORD	maxl3 = 0, minl3 = 0xFFFFFFFF;
	int		bestnodescore = -1, bestllcscore = -1;

	sel_count = 0;
	if (!topo_count)
		return;

	memset (nodecount, 0, sizeof(nodecount));
	memset (llccount, 0, sizeof(llccount));

	for (i=0 ; i<topo_count ; i++)
		if (topo[i].eff > besteff)
			besteff = topo[i].eff;

	// NUMA node: the one with local memory and the most fast cores
	for (i=0 ; i<topo_count ; i++)
		if (topo[i].eff == besteff)
			nodecount[topo[i].node]++;
	for (i=0 ; i<256 ; i++)
	{
		ULONGLONG mem = 1;
		int score;
		if (!nodecount[i])
			continue;
		nnodes++;
		if (!GetNumaAvailableMemoryNodeEx ((USHORT)i, &mem))
			mem = 1;
		score = nodecount[i] + (mem ? 1000 : 0);
		if (score > bestnodescore)
		{
			bestnodescore = score;
			bestnode = i;
		}
	}

	// L3 group: biggest cache (X3D), then the most fast cores, on that node
	for (i=0 ; i<topo_count ; i++)
	{
		if (topo[i].l3size > maxl3) maxl3 = topo[i].l3size;
		if (topo[i].l3size < minl3) minl3 = topo[i].l3size;
		if (topo[i].eff == besteff && topo[i].node == bestnode)
			llccount[topo[i].llc]++;
	}
	for (i=0 ; i<topo_count ; i++)
	{
		int score;
		if (topo[i].eff != besteff || topo[i].node != bestnode)
			continue;
		score = (topo[i].l3size == maxl3 ? 10000 : 0) + llccount[topo[i].llc];
		if (score > bestllcscore)
		{
			bestllcscore = score;
			bestllc = topo[i].llc;
		}
	}
	for (i=0 ; i<256 ; i++)
		if (llccount[i])
			nllc++;

	// auto only narrows to one L3 group when the groups differ (X3D);
	// otherwise all of the node's fast cores are worth having
	if (mode == 0 && maxl3 == minl3)
		bestllc = -1;

	for (i=0 ; i<topo_count ; i++)
		if (RT_Keep (i, mode, bestllc, bestnode, besteff))
			sel[sel_count++] = i;

	Com_sprintf (topo_desc, sizeof(topo_desc), "%i logical CPUs, %i NUMA node(s), %i L3 group(s) on the chosen node, L3 %iK-%iK%s",
		topo_count, nnodes, nllc, (int)(minl3 >> 10), (int)(maxl3 >> 10),
		besteff ? ", hybrid (P/E) cores" : "");
}

static void RT_PinThread (HANDLE h, int cpu)
{
	GROUP_AFFINITY ga;
	memset (&ga, 0, sizeof(ga));
	ga.Group = topo[cpu].group;
	ga.Mask = (KAFFINITY)1 << topo[cpu].index;
	SetThreadGroupAffinity (h, &ga, NULL);
}

/*
** RT_BenchCPU: time a fixed, dependent integer/float loop on one CPU.
** The best of a few runs, in QueryPerformanceCounter ticks.
*/
static LONGLONG RT_BenchCPU (int cpu)
{
	LARGE_INTEGER	t0, t1;
	LONGLONG		best = 0x7FFFFFFFFFFFFFFFLL;
	volatile unsigned	sink;
	int				run, i;

	RT_PinThread (GetCurrentThread (), cpu);
	Sleep (0);		// let the scheduler move us
	for (run=0 ; run<4 ; run++)
	{
		unsigned	x = 12345 + run;
		float		f = 1.0f;
		QueryPerformanceCounter (&t0);
		for (i=0 ; i<300000 ; i++)
		{
			x = x * 1664525 + 1013904223;
			f = f * 0.999f + (float)(x >> 24);
		}
		QueryPerformanceCounter (&t1);
		sink = x + (unsigned)f;
		if (run && t1.QuadPart - t0.QuadPart < best)	// run 0 warms the clock up
			best = t1.QuadPart - t0.QuadPart;
	}
	(void)sink;
	return best;
}

/*
** RT_PickMainCore: the fastest physical core among cand[], or -1
*/
static int		rt_maincore = -1;		// topo index, -1 = none
static char		rt_maindesc[128];

static int RT_PickMainCore (const int *cand, int ncand)
{
	static int		cached = -2, cachedkey;
	int				i, bestsched = -1, best = -1, key = 0, tested = 0;
	LONGLONG		t, bestt = 0x7FFFFFFFFFFFFFFFLL, worstt = 0;
	GROUP_AFFINITY	old;

	for (i=0 ; i<ncand ; i++)
	{
		key = key * 31 + cand[i] + 1;
		if (topo[cand[i]].sched > bestsched)
			bestsched = topo[cand[i]].sched;
	}
	if (cached != -2 && cachedkey == key)
		return cached;

	GetThreadGroupAffinity (GetCurrentThread (), &old);
	for (i=0 ; i<ncand ; i++)
	{
		int c = cand[i];
		if (!topo[c].primary || topo[c].sched != bestsched)
			continue;
		t = RT_BenchCPU (c);
		tested++;
		if (t < bestt)
		{
			bestt = t;
			best = c;
		}
		if (t > worstt)
			worstt = t;
	}
	SetThreadGroupAffinity (GetCurrentThread (), &old, NULL);

	if (best >= 0)
		Com_sprintf (rt_maindesc, sizeof(rt_maindesc), "fastest of %i core(s), %.1f%% ahead of the slowest",
			tested, worstt ? 100.0 * (double)(worstt - bestt) / (double)worstt : 0.0);
	cached = best;
	cachedkey = key;
	return best;
}

static void RT_PinToSelection (HANDLE h)
{
	GROUP_AFFINITY ga;
	int i;
	memset (&ga, 0, sizeof(ga));
	ga.Group = topo[sel[0]].group;
	for (i=0 ; i<sel_count ; i++)
		if (topo[sel[i]].group == ga.Group)
			ga.Mask |= (KAFFINITY)1 << topo[sel[i]].index;
	SetThreadGroupAffinity (h, &ga, NULL);
}
#else
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
typedef pthread_t			rt_thread_t;
typedef sem_t *				rt_sem_t;
#define RT_SemCreate(s)		((s) = malloc (sizeof(sem_t)), sem_init ((s), 0, 0))
#define RT_SemPost(s, n)	do { int _i; for (_i=0 ; _i<(n) ; _i++) sem_post (s); } while (0)
#define RT_SemWait(s)		while (sem_wait (s) != 0)
#define RT_SemDestroy(s)	(sem_destroy (s), free (s))
#define RT_AtomicInc(p)		__sync_add_and_fetch ((p), 1)
#define RT_AtomicXchg(p, v)	__atomic_exchange_n ((p), (v), __ATOMIC_SEQ_CST)
#define RT_AtomicLoad(p)	__atomic_load_n ((p), __ATOMIC_SEQ_CST)	// a plain load on x86
#if defined(__i386__) || defined(__x86_64__)
#define RT_Pause()			__builtin_ia32_pause ()
#else
#define RT_Pause()			((void)0)
#endif
static int RT_NumCPUs (void)
{
	long n = sysconf (_SC_NPROCESSORS_ONLN);
	return n > 0 ? (int)n : 1;
}
#endif

#define MAX_RTHREADS	64		// sw_threads N
#define AUTO_RTHREADS	32		// sw_threads 0 (every logical CPU) stops here, as before

int					r_numthreads = 1;		// total, including the caller

static cvar_t		*sw_threads;
static int			rt_workers;				// pool threads (r_numthreads - 1)
static rt_thread_t	rt_handles[MAX_RTHREADS];
static rt_sem_t		rt_wake[MAX_RTHREADS];	// one per worker, so a token can't be taken by the wrong one
static volatile int	rt_quit;

static void			(*volatile rt_fn)(int job, void *arg);
static void *volatile rt_arg;
static volatile int	rt_numjobs;

/*
The counters every thread hits each get a cache line of their own, so a
spinning thread doesn't slow the job counter or the batch's end (on a
2990WX the lines travel between four dies).
*/
typedef struct { volatile long v; char pad[64 - sizeof(long)]; } rt_line_t;
static rt_line_t	rt_lines[3 + MAX_RTHREADS + 1];
#define rt_next		rt_lines[1].v
#define rt_finished	rt_lines[2].v
#define rt_gen		rt_lines[3].v			// batches posted
#define rt_asleep(i)	rt_lines[4 + (i)].v	// 1 while worker i is asleep, or about to be

/*
Waking a sleeping thread costs tens of microseconds, and a frame runs a
dozen batches with short serial gaps between them, so on many cores the
wake-ups add up.  Workers spin on rt_gen for up to sw_threadspin
microseconds after a batch before going to sleep on their own semaphore;
the main thread wakes only the ones asleep (rt_asleep), and spins for the
batch to finish.  Each side writes its own variable before reading the
other's, with full barriers, so a batch is never missed.  A shared
semaphore would not do: a fast worker could finish the batch, go back to
sleep and take the token meant for a slow one.
*/
static long			rt_gen_start;		// rt_gen when the pool was made: a new worker's first wait
static volatile int	rt_spin_us = 0;	// sw_threadspin
static cvar_t		*sw_threadspin;

static void RT_Work (void)
{
	int job;

	while ((job = RT_AtomicInc (&rt_next) - 1) < rt_numjobs)
		rt_fn (job, rt_arg);
}

#ifdef _WIN32
static DWORD WINAPI RT_Thread (LPVOID arg)
#else
static void *RT_Thread (void *arg)
#endif
{
	int		me = (int)(size_t)arg;
	long	gen = rt_gen_start;

	for (;;)
	{
		// wait for the next batch: spin a while, then sleep
		if (RT_AtomicLoad (&rt_gen) == gen && rt_spin_us > 0)
		{
			double	t0 = R_Microseconds ();
			int		n = 0;
			while (RT_AtomicLoad (&rt_gen) == gen && !rt_quit)
			{
				RT_Pause ();
				if (!(++n & 63) && R_Microseconds () - t0 > rt_spin_us)
					break;
			}
		}
		while (RT_AtomicLoad (&rt_gen) == gen && !rt_quit)
		{
			RT_AtomicXchg (&rt_asleep(me), 1);
			if (RT_AtomicLoad (&rt_gen) == gen && !rt_quit)
				RT_SemWait (rt_wake[me]);	// a stale token only costs one more trip round this loop
			RT_AtomicXchg (&rt_asleep(me), 0);
		}
		if (rt_quit)
			break;
		gen = RT_AtomicLoad (&rt_gen);
		RT_Work ();
		RT_AtomicInc (&rt_finished);
	}
	return 0;
}

void R_ThreadsShutdown (void)
{
	int i;

	if (!rt_workers)
		return;

	rt_quit = 1;
	RT_AtomicInc (&rt_gen);
	for (i=0 ; i<rt_workers ; i++)
		RT_SemPost (rt_wake[i], 1);
	for (i=0 ; i<rt_workers ; i++)
	{
#ifdef _WIN32
		WaitForSingleObject (rt_handles[i], INFINITE);
		CloseHandle (rt_handles[i]);
#else
		pthread_join (rt_handles[i], NULL);
#endif
	}
	for (i=0 ; i<rt_workers ; i++)
		RT_SemDestroy (rt_wake[i]);
	rt_workers = 0;
	rt_quit = 0;
	r_numthreads = 1;
}

/*
** R_ThreadsFrame
**
** Called once a frame, outside any parallel section: (re)size the pool when
** sw_threads changes.
*/
void R_ThreadsFrame (void)
{
	int want, i, mode;
	static cvar_t *sw_threadaffinity, *sw_maincore;
#ifdef _WIN32
	int		order[MAX_TOPO_CPUS], norder = 0;
	DWORD_PTR	workermask = 0;
#endif

	if (!sw_threads)
	{
		sw_threads = ri.Cvar_Get ("sw_threads", "0", CVAR_ARCHIVE);
		sw_threadaffinity = ri.Cvar_Get ("sw_threadaffinity", "0", CVAR_ARCHIVE);
		sw_maincore = ri.Cvar_Get ("sw_maincore", "-1", CVAR_ARCHIVE);
		sw_threadspin = ri.Cvar_Get ("sw_threadspin", "0", 0);	// us a worker spins between batches; 0 = sleep at once (fastest on the 2990WX)
		sw_threads->modified = true;
	}
	rt_spin_us = (int)sw_threadspin->value;
	if (!sw_threads->modified && !sw_threadaffinity->modified && !sw_maincore->modified)
		return;
	sw_threads->modified = false;
	sw_threadaffinity->modified = false;
	sw_maincore->modified = false;
	mode = (int)sw_threadaffinity->value;

	want = RT_NumCPUs ();
#ifdef _WIN32
	if (!topo_count)
		RT_ReadTopology ();
	sel_count = 0;
	if (mode != 1)
		RT_SelectCPUs (mode);
	if (mode == 0 && sel_count == topo_count)
		sel_count = 0;		// nothing to exclude: leave scheduling to the OS
	if (sel_count)
		want = sel_count;

	// the main thread's core
	rt_maincore = -1;
	rt_maindesc[0] = 0;
	if (topo_count && sw_maincore->value >= 0)
	{
		for (i=0 ; i<topo_count ; i++)
			if (topo[i].group == 0 && topo[i].index == (int)sw_maincore->value)
				rt_maincore = i;
		Com_sprintf (rt_maindesc, sizeof(rt_maindesc), "set by sw_maincore");
	}
	else if (topo_count && sw_maincore->value == -1)
	{
		int cand[MAX_TOPO_CPUS], ncand = 0, maxeff = 0;
		if (sel_count)
		{
			memcpy (cand, sel, sel_count * sizeof(int));
			ncand = sel_count;
		}
		else
		{
			for (i=0 ; i<topo_count ; i++)
				if (topo[i].eff > maxeff)
					maxeff = topo[i].eff;
			for (i=0 ; i<topo_count ; i++)
				if (topo[i].eff == maxeff)
					cand[ncand++] = i;
		}
		rt_maincore = RT_PickMainCore (cand, ncand);
	}

	if (rt_maincore >= 0 && sel_count)
	{
		// workers: the selection minus the main core, its SMT sibling last
		int sib = -1;
		for (i=0 ; i<sel_count ; i++)
		{
			int c = sel[i];
			if (c == rt_maincore)
				continue;
			if (topo[c].core == topo[rt_maincore].core && topo[c].group == topo[rt_maincore].group)
				sib = c;
			else
				order[norder++] = c;
		}
		if (sib >= 0)
			order[norder++] = sib;
	}
	else if (rt_maincore >= 0)
	{
		// unpinned workers: anywhere but the main core
		DWORD_PTR proc, sys;
		if (topo[rt_maincore].group == 0 && GetProcessAffinityMask (GetCurrentProcess (), &proc, &sys))
			workermask = proc & ~((DWORD_PTR)1 << topo[rt_maincore].index);
	}
#endif
	if (sw_threads->value > 0)
		want = (int)sw_threads->value;
	else if (want > AUTO_RTHREADS)
		want = AUTO_RTHREADS;
	if (want > MAX_RTHREADS)
		want = MAX_RTHREADS;
	if (want < 1)
		want = 1;

	R_ThreadsShutdown ();

#ifdef _WIN32
	// the main thread draws its share too, so it joins the chosen CPUs
	if (rt_maincore >= 0)
		RT_PinThread (GetCurrentThread (), rt_maincore);
	else if (sel_count)
		RT_PinToSelection (GetCurrentThread ());
	else if (topo_count)
	{
		DWORD_PTR proc, sys;
		if (GetProcessAffinityMask (GetCurrentProcess (), &proc, &sys))
			SetThreadAffinityMask (GetCurrentThread (), proc);
	}
#endif

	if (want > 1)
	{
		rt_gen_start = rt_gen;
		for (i=0 ; i<want-1 ; i++)
		{
#ifdef _WIN32
			RT_SemCreate (rt_wake[i]);
			rt_asleep(i) = 0;
			rt_handles[i] = CreateThread (NULL, 256*1024, RT_Thread, (LPVOID)(size_t)i, CREATE_SUSPENDED, NULL);
			if (!rt_handles[i])
			{
				RT_SemDestroy (rt_wake[i]);
				break;
			}
			if (norder)
				RT_PinThread (rt_handles[i], order[i % norder]);
			else if (sel_count)
				RT_PinThread (rt_handles[i], sel[(i + 1) % sel_count]);	// sel[0] is the main thread's
			else if (workermask)
				SetThreadAffinityMask (rt_handles[i], workermask);
			ResumeThread (rt_handles[i]);
#else
			RT_SemCreate (rt_wake[i]);
			rt_asleep(i) = 0;
			if (pthread_create (&rt_handles[i], NULL, RT_Thread, (void *)(size_t)i))
			{
				RT_SemDestroy (rt_wake[i]);
				break;
			}
#endif
		}
		rt_workers = i;
		r_numthreads = rt_workers + 1;
	}

	// for benchmark results (cl_bench.c): no GPU involved
	{
		char	desc[64];
		Com_sprintf (desc, sizeof(desc), "%d render threads", r_numthreads);
		ri.Cvar_Get ("r_gpu", "", 0);
		ri.Cvar_Get ("r_driver", "", 0);
		ri.Cvar_Set ("r_gpu", "software");
		ri.Cvar_Set ("r_driver", desc);
	}

#ifdef _WIN32
	if (topo_count)
		ri.Con_Printf (PRINT_ALL, "cpu topology: %s\n", topo_desc[0] ? topo_desc : "not used");
	ri.Con_Printf (PRINT_ALL, "software renderer: %i thread(s), affinity mode %i%s\n", r_numthreads, mode,
		sel_count ? ", pinned" : ", unpinned");
	if (rt_maincore >= 0)
		ri.Con_Printf (PRINT_ALL, "main thread: cpu %i (%s)\n", topo[rt_maincore].index, rt_maindesc);
	else if (topo_count)
		ri.Con_Printf (PRINT_ALL, "main thread: not pinned\n");
#else
	ri.Con_Printf (PRINT_ALL, "software renderer: %i thread(s)\n", r_numthreads);
#endif
}

#ifdef _WIN32
int RT_GetThreadHandles (HANDLE *out, int max)
{
	int i;
	for (i=0 ; i<rt_workers && i<max ; i++)
		out[i] = rt_handles[i];
	return i;
}
#endif

/*
** Time spent in R_RunJobs this frame (all threads working), for the
** benchmark's per-frame breakdown: R_RenderFrame publishes it as r_jobs_ms.
*/
double r_jobs_us;

double R_Microseconds (void)
{
#ifdef _WIN32
	static LARGE_INTEGER	freq;
	LARGE_INTEGER			t;
	if (!freq.QuadPart)
		QueryPerformanceFrequency (&freq);
	QueryPerformanceCounter (&t);
	return (double)t.QuadPart * 1e6 / (double)freq.QuadPart;
#else
	struct timespec t;
	clock_gettime (CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
#endif
}

static void R_RunJobs_ (void (*fn)(int job, void *arg), int numjobs, void *arg);

void R_RunJobs (void (*fn)(int job, void *arg), int numjobs, void *arg)
{
	double t0 = R_Microseconds ();
	R_RunJobs_ (fn, numjobs, arg);
	r_jobs_us += R_Microseconds () - t0;
}

static void R_RunJobs_ (void (*fn)(int job, void *arg), int numjobs, void *arg)
{
	int i;

	if (numjobs <= 0)
		return;

	if (!rt_workers || numjobs == 1)
	{
		for (i=0 ; i<numjobs ; i++)
			fn (i, arg);
		return;
	}

	rt_fn = fn;
	rt_arg = arg;
	rt_numjobs = numjobs;
	rt_next = 0;
	rt_finished = 0;

	{
		RT_AtomicInc (&rt_gen);				// a full barrier: the setup above is visible
		for (i=0 ; i<rt_workers ; i++)
			if (rt_asleep(i) && RT_AtomicXchg (&rt_asleep(i), 0))
				RT_SemPost (rt_wake[i], 1);
	}
	RT_Work ();
	while (RT_AtomicLoad (&rt_finished) < rt_workers)	// all workers are done with this batch
		RT_Pause ();
}
