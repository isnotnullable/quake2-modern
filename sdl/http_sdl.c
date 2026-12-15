/*
Copyright (C) 1997-2001 Id Software, Inc.

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
/*
=======================================================================

HTTP DOWNLOADS AND WORKER THREADS (for the mod installer)

Sys_HttpDownload fetches one URL into a file: WinHTTP on Windows, the
system's libcurl elsewhere (loaded at run time, so building needs no curl
headers and a system without libcurl just can't download).  It blocks, so
the installer runs it on a worker thread from Sys_StartThread.  Redirects
are followed; http and https only.
=======================================================================
*/

#include "../qcommon/qcommon.h"
#include "sdl_local.h"

/*
=================
Threads
=================
*/
void *Sys_StartThread (int (*fn) (void *), void *arg)
{
	return SDL_CreateThread ((SDL_ThreadFunction)fn, "q2worker", arg);
}

int Sys_WaitThread (void *thread)
{
	int status = 0;

	if (thread)
		SDL_WaitThread ((SDL_Thread *)thread, &status);
	return status;
}

static qboolean Http_SchemeOK (const char *url)
{
	return !Q_strncasecmp ((char *)url, "https://", 8) || !Q_strncasecmp ((char *)url, "http://", 7);
}

#ifdef _WIN32
/*
=======================================================================
Windows: WinHTTP
=======================================================================
*/
#include <windows.h>
#include <winhttp.h>

qboolean Sys_HttpDownload (const char *url, const char *path, volatile int *received,
	volatile int *cancel, char *err, int errsize)
{
	wchar_t			wurl[2048], host[256], urlpath[2048];
	URL_COMPONENTS	uc;
	HINTERNET		session = NULL, conn = NULL, req = NULL;
	DWORD			status = 0, len = sizeof(status), got;
	FILE			*f = NULL;
	char			buf[16384];
	qboolean		ok = false;

	err[0] = 0;
	*received = 0;
	if (!Http_SchemeOK (url))
	{
		Com_sprintf (err, errsize, "not an http(s) link");
		return false;
	}
	if (!MultiByteToWideChar (CP_UTF8, 0, url, -1, wurl, sizeof(wurl) / sizeof(wurl[0])))
	{
		Com_sprintf (err, errsize, "link too long");
		return false;
	}

	memset (&uc, 0, sizeof(uc));
	uc.dwStructSize = sizeof(uc);
	uc.lpszHostName = host;
	uc.dwHostNameLength = sizeof(host) / sizeof(host[0]);
	uc.lpszUrlPath = urlpath;
	uc.dwUrlPathLength = sizeof(urlpath) / sizeof(urlpath[0]);
	if (!WinHttpCrackUrl (wurl, 0, 0, &uc))
	{
		Com_sprintf (err, errsize, "bad link");
		return false;
	}

	session = WinHttpOpen (L"quake2-modern", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
		WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!session)	// before Windows 8.1
		session = WinHttpOpen (L"quake2-modern", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
			WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (session)
		conn = WinHttpConnect (session, host, uc.nPort, 0);
	if (conn)
		req = WinHttpOpenRequest (conn, L"GET", urlpath, NULL, WINHTTP_NO_REFERER,
			WINHTTP_DEFAULT_ACCEPT_TYPES, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
	if (!req || !WinHttpSendRequest (req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
		|| !WinHttpReceiveResponse (req, NULL))
	{
		Com_sprintf (err, errsize, "can't connect (error %lu)", GetLastError ());
		goto done;
	}
	WinHttpQueryHeaders (req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
	if (status != 200)
	{
		Com_sprintf (err, errsize, "server answered %lu", status);
		goto done;
	}

	f = fopen (path, "wb");
	if (!f)
	{
		Com_sprintf (err, errsize, "can't write %s", path);
		goto done;
	}
	while (1)
	{
		if (*cancel)
		{
			Com_sprintf (err, errsize, "cancelled");
			goto done;
		}
		if (!WinHttpReadData (req, buf, sizeof(buf), &got))
		{
			Com_sprintf (err, errsize, "download broke off (error %lu)", GetLastError ());
			goto done;
		}
		if (!got)
			break;
		if (fwrite (buf, 1, got, f) != got)
		{
			Com_sprintf (err, errsize, "disk full?");
			goto done;
		}
		*received += got;
	}
	ok = true;

done:
	if (f)
		fclose (f);
	if (req)
		WinHttpCloseHandle (req);
	if (conn)
		WinHttpCloseHandle (conn);
	if (session)
		WinHttpCloseHandle (session);
	return ok;
}

#else
/*
=======================================================================
macOS, Linux: libcurl, loaded at run time
=======================================================================
*/
typedef void CURL;
typedef size_t (*curl_write_cb) (char *ptr, size_t size, size_t nmemb, void *userdata);
typedef int (*curl_progress_cb) (void *p, long long dltotal, long long dlnow, long long ultotal, long long ulnow);

// the few libcurl constants used (stable parts of its ABI)
#define CURLOPT_WRITEDATA			10001
#define CURLOPT_URL					10002
#define CURLOPT_USERAGENT			10018
#define CURLOPT_FAILONERROR			45
#define CURLOPT_NOPROGRESS			43
#define CURLOPT_FOLLOWLOCATION		52
#define CURLOPT_MAXREDIRS			68
#define CURLOPT_CONNECTTIMEOUT		78
#define CURLOPT_WRITEFUNCTION		20011
#define CURLOPT_XFERINFOFUNCTION	20219
#define CURLOPT_XFERINFODATA		10057
#define CURLOPT_PROTOCOLS_STR		10318
#define CURL_GLOBAL_DEFAULT			3

static SDL_SharedObject	*curl_lib;
static int			(*q_curl_global_init) (long flags);
static CURL			*(*q_curl_easy_init) (void);
static int			(*q_curl_easy_setopt) (CURL *c, int option, ...);
static int			(*q_curl_easy_perform) (CURL *c);
static void			(*q_curl_easy_cleanup) (CURL *c);
static const char	*(*q_curl_easy_strerror) (int code);

static qboolean Curl_Load (void)
{
	static qboolean tried;
	static const char *names[] =
	{
#ifdef __APPLE__
		"libcurl.4.dylib", "libcurl.dylib",
#else
		"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so",
#endif
		NULL
	};
	int i;

	if (tried)
		return curl_lib != NULL;
	tried = true;

	for (i = 0; names[i] && !curl_lib; i++)
		curl_lib = SDL_LoadObject (names[i]);
	if (!curl_lib)
		return false;

	q_curl_global_init = (void *)SDL_LoadFunction (curl_lib, "curl_global_init");
	q_curl_easy_init = (void *)SDL_LoadFunction (curl_lib, "curl_easy_init");
	q_curl_easy_setopt = (void *)SDL_LoadFunction (curl_lib, "curl_easy_setopt");
	q_curl_easy_perform = (void *)SDL_LoadFunction (curl_lib, "curl_easy_perform");
	q_curl_easy_cleanup = (void *)SDL_LoadFunction (curl_lib, "curl_easy_cleanup");
	q_curl_easy_strerror = (void *)SDL_LoadFunction (curl_lib, "curl_easy_strerror");
	if (!q_curl_global_init || !q_curl_easy_init || !q_curl_easy_setopt || !q_curl_easy_perform
		|| !q_curl_easy_cleanup || !q_curl_easy_strerror)
	{
		SDL_UnloadObject (curl_lib);
		curl_lib = NULL;
		return false;
	}
	q_curl_global_init (CURL_GLOBAL_DEFAULT);
	return true;
}

typedef struct
{
	FILE			*f;
	volatile int	*received;
	volatile int	*cancel;
	qboolean		writefail;
} curljob_t;

static size_t Curl_Write (char *ptr, size_t size, size_t nmemb, void *userdata)
{
	curljob_t	*job = userdata;
	size_t		n = size * nmemb;

	if (fwrite (ptr, 1, n, job->f) != n)
	{
		job->writefail = true;
		return 0;
	}
	*job->received += (int)n;
	return n;
}

static int Curl_Progress (void *p, long long dltotal, long long dlnow, long long ultotal, long long ulnow)
{
	return *((curljob_t *)p)->cancel ? 1 : 0;	// non-zero aborts
}

qboolean Sys_HttpDownload (const char *url, const char *path, volatile int *received,
	volatile int *cancel, char *err, int errsize)
{
	curljob_t	job;
	CURL		*c;
	int			res;

	err[0] = 0;
	*received = 0;
	if (!Http_SchemeOK (url))
	{
		Com_sprintf (err, errsize, "not an http(s) link");
		return false;
	}
	if (!Curl_Load ())
	{
		Com_sprintf (err, errsize, "downloads need libcurl, which isn't installed");
		return false;
	}

	memset (&job, 0, sizeof(job));
	job.received = received;
	job.cancel = cancel;
	job.f = fopen (path, "wb");
	if (!job.f)
	{
		Com_sprintf (err, errsize, "can't write %s", path);
		return false;
	}

	c = q_curl_easy_init ();
	if (!c)
	{
		fclose (job.f);
		Com_sprintf (err, errsize, "libcurl failed to start");
		return false;
	}
	q_curl_easy_setopt (c, CURLOPT_URL, url);
	q_curl_easy_setopt (c, CURLOPT_USERAGENT, "quake2-modern");
	q_curl_easy_setopt (c, CURLOPT_FOLLOWLOCATION, 1L);
	q_curl_easy_setopt (c, CURLOPT_MAXREDIRS, 10L);
	q_curl_easy_setopt (c, CURLOPT_PROTOCOLS_STR, "http,https");
	q_curl_easy_setopt (c, CURLOPT_FAILONERROR, 1L);
	q_curl_easy_setopt (c, CURLOPT_CONNECTTIMEOUT, 30L);
	q_curl_easy_setopt (c, CURLOPT_WRITEFUNCTION, (curl_write_cb)Curl_Write);
	q_curl_easy_setopt (c, CURLOPT_WRITEDATA, &job);
	q_curl_easy_setopt (c, CURLOPT_NOPROGRESS, 0L);
	q_curl_easy_setopt (c, CURLOPT_XFERINFOFUNCTION, (curl_progress_cb)Curl_Progress);
	q_curl_easy_setopt (c, CURLOPT_XFERINFODATA, &job);

	res = q_curl_easy_perform (c);
	q_curl_easy_cleanup (c);
	fclose (job.f);

	if (res != 0)
	{
		if (*cancel)
			Com_sprintf (err, errsize, "cancelled");
		else if (job.writefail)
			Com_sprintf (err, errsize, "disk full?");
		else
			Com_sprintf (err, errsize, "%s", q_curl_easy_strerror (res));
		return false;
	}
	return true;
}
#endif
