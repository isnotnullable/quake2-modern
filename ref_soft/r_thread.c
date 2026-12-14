/*
** r_thread.c - a small worker pool for the software renderer
**
** R_RunJobs(fn, n, arg) runs fn(0..n-1, arg) across the pool and the calling
** thread, and returns when all jobs are done.  Jobs are handed out through an
** atomic counter, so uneven jobs balance themselves.
**
** sw_threads 0 = automatic (logical CPUs, at most 32), 1 = single-threaded,
** N = N threads in total.
*/

#include "r_local.h"

#ifdef _WIN32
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
	int want, i;

	if (!sw_threads)
	{
		sw_threads = ri.Cvar_Get ("sw_threads", "0", CVAR_ARCHIVE);
		sw_threads->modified = true;
	}
	if (!sw_threads->modified)
		return;
	sw_threads->modified = false;

	want = (int)sw_threads->value;
	if (want <= 0)
		want = RT_NumCPUs ();
	if (want > MAX_RTHREADS)
		want = MAX_RTHREADS;
	if (want < 1)
		want = 1;

	if (want == r_numthreads)
		return;

	R_ThreadsShutdown ();
	if (want == 1)
		return;

	RT_SemCreate (rt_start);
	RT_SemCreate (rt_done);
	for (i=0 ; i<want-1 ; i++)
	{
#ifdef _WIN32
		rt_handles[i] = CreateThread (NULL, 256*1024, RT_Thread, NULL, 0, NULL);
		if (!rt_handles[i])
			break;
#else
		if (pthread_create (&rt_handles[i], NULL, RT_Thread, NULL))
			break;
#endif
	}
	rt_workers = i;
	r_numthreads = rt_workers + 1;
	ri.Con_Printf (PRINT_ALL, "software renderer: %i threads\n", r_numthreads);
}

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
