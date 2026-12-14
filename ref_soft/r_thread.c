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
** The topology comes from GetSystemCpuSetInformation (cores, last-level
** cache, NUMA node and efficiency class per logical CPU) plus the L3 sizes
** from GetLogicalProcessorInformationEx, so new CPUs need no table.
*/

#include "r_local.h"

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
static int RT_NumCPUs (void)
{
	long n = sysconf (_SC_NPROCESSORS_ONLN);
	return n > 0 ? (int)n : 1;
}
#endif

#define MAX_RTHREADS	32

int					r_numthreads = 1;		// total, including the caller

static cvar_t		*sw_threads;
static int			rt_workers;				// pool threads (r_numthreads - 1)
static rt_thread_t	rt_handles[MAX_RTHREADS];
static rt_sem_t		rt_start, rt_done;
static volatile int	rt_quit;

static void			(*volatile rt_fn)(int job, void *arg);
static void *volatile rt_arg;
static volatile int	rt_numjobs;
static volatile long rt_next;
static volatile long rt_finished;

static void RT_Work (void)
{
	int job;

	while ((job = RT_AtomicInc (&rt_next) - 1) < rt_numjobs)
		rt_fn (job, rt_arg);
}

#ifdef _WIN32
static DWORD WINAPI RT_Thread (LPVOID unused)
#else
static void *RT_Thread (void *unused)
#endif
{
	for (;;)
	{
		RT_SemWait (rt_start);
		if (rt_quit)
			break;
		RT_Work ();
		if (RT_AtomicInc (&rt_finished) == rt_workers)
			RT_SemPost (rt_done, 1);
	}
	return 0;
}

void R_ThreadsShutdown (void)
{
	int i;

	if (!rt_workers)
		return;

	rt_quit = 1;
	RT_SemPost (rt_start, rt_workers);
	for (i=0 ; i<rt_workers ; i++)
	{
#ifdef _WIN32
		WaitForSingleObject (rt_handles[i], INFINITE);
		CloseHandle (rt_handles[i]);
#else
		pthread_join (rt_handles[i], NULL);
#endif
	}
	RT_SemDestroy (rt_start);
	RT_SemDestroy (rt_done);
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
	static cvar_t *sw_threadaffinity;

	if (!sw_threads)
	{
		sw_threads = ri.Cvar_Get ("sw_threads", "0", CVAR_ARCHIVE);
		sw_threadaffinity = ri.Cvar_Get ("sw_threadaffinity", "0", CVAR_ARCHIVE);
		sw_threads->modified = true;
	}
	if (!sw_threads->modified && !sw_threadaffinity->modified)
		return;
	sw_threads->modified = false;
	sw_threadaffinity->modified = false;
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
#endif
	if (sw_threads->value > 0)
		want = (int)sw_threads->value;
	if (want > MAX_RTHREADS)
		want = MAX_RTHREADS;
	if (want < 1)
		want = 1;

	R_ThreadsShutdown ();

#ifdef _WIN32
	// the main thread draws its share too, so it joins the chosen CPUs
	if (sel_count)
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
		RT_SemCreate (rt_start);
		RT_SemCreate (rt_done);
		for (i=0 ; i<want-1 ; i++)
		{
#ifdef _WIN32
			rt_handles[i] = CreateThread (NULL, 256*1024, RT_Thread, NULL, CREATE_SUSPENDED, NULL);
			if (!rt_handles[i])
				break;
			if (sel_count)
				RT_PinThread (rt_handles[i], sel[(i + 1) % sel_count]);	// sel[0] is the main thread's
			ResumeThread (rt_handles[i]);
#else
			if (pthread_create (&rt_handles[i], NULL, RT_Thread, NULL))
				break;
#endif
		}
		rt_workers = i;
		r_numthreads = rt_workers + 1;
	}

#ifdef _WIN32
	if (topo_count)
		ri.Con_Printf (PRINT_ALL, "cpu topology: %s\n", topo_desc[0] ? topo_desc : "not used");
	ri.Con_Printf (PRINT_ALL, "software renderer: %i thread(s), affinity mode %i%s\n", r_numthreads, mode,
		sel_count ? ", pinned" : ", unpinned");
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

void R_RunJobs (void (*fn)(int job, void *arg), int numjobs, void *arg)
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

	RT_SemPost (rt_start, rt_workers);	// a full barrier: the setup above is visible
	RT_Work ();
	RT_SemWait (rt_done);					// all workers are done with this batch
}
