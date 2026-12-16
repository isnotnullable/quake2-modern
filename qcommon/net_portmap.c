/*
Copyright (C) 2026 quake2-modern contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
/*
==============================================================================

AUTOMATIC ROUTER PORT OPENING (UPnP IGD and NAT-PMP)

When a multiplayer game is hosted, ask the home router to forward the
server's UDP port to this computer, so friends can join without anyone
setting up port forwarding by hand.  Two protocols are tried, in order:

  UPnP IGD   SSDP discovery on 239.255.255.250:1900, the device description
             over HTTP, then SOAP AddPortMapping / GetExternalIPAddress on
             the WANIPConnection (v1 or v2) or WANPPPConnection service.
  NAT-PMP    RFC 6886, UDP to the default gateway on port 5351 (Apple
             routers, and most routers that speak PCP answer it too).

All of the work happens on a background thread so the server starts at
once; the main thread only reads the result (NET_PortMap_Frame prints it,
NET_PortMap_Status hands it to the client for the on-screen notice).  The
mapping is leased for an hour and renewed every half hour, and removed when
the server shuts down, so a crash leaves at most an hour-long mapping.

The result is said in plain words, for people who have never heard of port
forwarding: "others can join you at <ip>:<port>", or what went wrong and
what to do (UPnP off, another computer using the port, or a second router /
carrier-grade NAT in front of this one, where no port mapping can help).

cvars:
  net_upnp          1 = open the port when hosting (default), 0 = never
  net_upnp_ssdp     debugging: send discovery to this ip:port instead of
                    the multicast group (for tests against a mock router)
  net_natpmp_gw     debugging: use this NAT-PMP gateway ip[:port] instead
                    of the default gateway
command:
  portmap           show the state; "portmap retry" tries again

==============================================================================
*/

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
typedef SOCKET pm_sock_t;
#define PM_BADSOCK		INVALID_SOCKET
#define pm_closesocket	closesocket
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
typedef int pm_sock_t;
#define PM_BADSOCK		(-1)
#define pm_closesocket	close
#endif

#include <ctype.h>
#include "qcommon.h"

#ifndef PM_LEASE
#define PM_LEASE		3600		// seconds a mapping lasts
#endif
#ifndef PM_RENEW
#define PM_RENEW		1800		// seconds between renewals (tests set it lower)
#endif
#define PM_DESC			"Quake II"

static void PM_Copy (char *dst, const char *src, int size)
{
	if (size <= 0)
		return;
	strncpy (dst, src, size - 1);
	dst[size - 1] = 0;
}

/*
==============================================================================

THREADS AND TIME

==============================================================================
*/

#ifdef _WIN32
typedef HANDLE pm_thread_t;
static CRITICAL_SECTION	pm_lock;
static void PM_LockInit (void)	{ InitializeCriticalSection (&pm_lock); }
static void PM_Lock (void)		{ EnterCriticalSection (&pm_lock); }
static void PM_Unlock (void)	{ LeaveCriticalSection (&pm_lock); }
static void PM_Sleep (int ms)	{ Sleep (ms); }
static unsigned PM_Millis (void){ return GetTickCount (); }
static DWORD WINAPI PM_ThreadMain (LPVOID arg);
static qboolean PM_StartThread (pm_thread_t *t)
{
	*t = CreateThread (NULL, 0, PM_ThreadMain, NULL, 0, NULL);
	return *t != NULL;
}
static qboolean PM_JoinThread (pm_thread_t t, int ms)
{
	qboolean done = WaitForSingleObject (t, ms) == WAIT_OBJECT_0;
	CloseHandle (t);
	return done;
}
#else
typedef pthread_t pm_thread_t;
static pthread_mutex_t	pm_lock = PTHREAD_MUTEX_INITIALIZER;
static void PM_LockInit (void)	{ }
static void PM_Lock (void)		{ pthread_mutex_lock (&pm_lock); }
static void PM_Unlock (void)	{ pthread_mutex_unlock (&pm_lock); }
static void PM_Sleep (int ms)	{ usleep (ms * 1000); }
static unsigned PM_Millis (void)
{
	struct timeval tv;
	gettimeofday (&tv, NULL);
	return (unsigned)(tv.tv_sec * 1000u + tv.tv_usec / 1000u);
}
static void *PM_ThreadMain (void *arg);
static volatile int pm_thread_done;
static qboolean PM_StartThread (pm_thread_t *t)
{
	pm_thread_done = 0;
	return pthread_create (t, NULL, PM_ThreadMain, NULL) == 0;
}
static qboolean PM_JoinThread (pm_thread_t t, int ms)
{
	while (!pm_thread_done && ms > 0)
	{
		usleep (20000);
		ms -= 20;
	}
	if (pm_thread_done)
	{
		pthread_join (t, NULL);
		return true;
	}
	pthread_detach (t);
	return false;
}
#endif

/*
==============================================================================

SHARED STATE

The main thread writes the request fields, the worker writes the result
fields; both under pm_lock.

==============================================================================
*/

static struct
{
	// request (main thread)
	int			want_port;		// 0 = no mapping wanted
	int			request;		// bumped to ask for a fresh attempt
	qboolean	quit;

	// result (worker)
	pmstate_t	state;
	int			port;			// the port the result is about
	int			done_request;
	char		extip[48];		// router's public address
	char		lanip[48];		// this computer on the home network
	char		method[16];		// "UPnP" or "NAT-PMP"
	int			error;			// router's error code, if it refused
	int			serial;			// bumped on every new result
} pm;

static qboolean		pm_inited;
static qboolean		pm_running;
static pm_thread_t	pm_thread;
static int			pm_reported;	// last serial printed by the main thread

cvar_t	*net_upnp;
static cvar_t	*net_upnp_ssdp;
static cvar_t	*net_natpmp_gw;
static char		pm_ssdp_override[64];
static char		pm_natpmp_override[64];

static void PM_SetResult (pmstate_t state, int port, const char *method, int error)
{
	PM_Lock ();
	pm.state = state;
	pm.port = port;
	PM_Copy (pm.method, method ? method : "", sizeof(pm.method));
	pm.error = error;
	pm.serial++;
	PM_Unlock ();
}

/*
==============================================================================

ADDRESSES

==============================================================================
*/

static qboolean PM_ParseIP (const char *s, unsigned *ip)
{
	unsigned a, b, c, d;
	char extra;
	if (sscanf (s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &extra) != 4)
		return false;
	if (a > 255 || b > 255 || c > 255 || d > 255)
		return false;
	*ip = (a << 24) | (b << 16) | (c << 8) | d;	// host order
	return true;
}

// true for addresses nobody outside can reach: RFC 1918 private ranges,
// carrier-grade NAT (100.64/10), loopback, link-local and 0.0.0.0
qboolean NET_PortMap_IsPrivate (const char *s)
{
	unsigned ip;
	if (!PM_ParseIP (s, &ip))
		return true;
	if ((ip >> 24) == 10 || (ip >> 24) == 127 || (ip >> 24) == 0)
		return true;
	if ((ip & 0xfff00000) == 0xac100000)	// 172.16/12
		return true;
	if ((ip & 0xffff0000) == 0xc0a80000)	// 192.168/16
		return true;
	if ((ip & 0xffc00000) == 0x64400000)	// 100.64/10, carrier-grade NAT
		return true;
	if ((ip & 0xffff0000) == 0xa9fe0000)	// 169.254/16
		return true;
	return false;
}

static void PM_SetSockAddr (struct sockaddr_in *sa, unsigned ip, int port)
{
	memset (sa, 0, sizeof(*sa));
	sa->sin_family = AF_INET;
	sa->sin_addr.s_addr = htonl (ip);
	sa->sin_port = htons ((unsigned short)port);
}

static void PM_IPString (unsigned ip, char *out, int size)
{
	Com_sprintf (out, size, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

// the local address the system would use to talk to ip: the LAN address
// the router has to forward to
static qboolean PM_LocalAddressFor (unsigned ip, char *out, int size)
{
	struct sockaddr_in	sa;
	socklen_t			len = sizeof(sa);
	pm_sock_t			s = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);

	if (s == PM_BADSOCK)
		return false;
	PM_SetSockAddr (&sa, ip, 9);
	if (connect (s, (struct sockaddr *)&sa, sizeof(sa)) != 0
		|| getsockname (s, (struct sockaddr *)&sa, &len) != 0)
	{
		pm_closesocket (s);
		return false;
	}
	pm_closesocket (s);
	PM_IPString (ntohl (sa.sin_addr.s_addr), out, size);
	return true;
}

static qboolean PM_DefaultGateway (unsigned *gw)
{
#ifdef _WIN32
	MIB_IPFORWARDROW row;
	if (GetBestRoute (inet_addr ("8.8.8.8"), 0, &row) != NO_ERROR)
		return false;
	*gw = ntohl (row.dwForwardNextHop);
	return *gw != 0;
#elif defined(__linux__)
	FILE	*f = fopen ("/proc/net/route", "r");
	char	line[256], iface[64];
	unsigned dest, gateway, flags;

	if (!f)
		return false;
	while (fgets (line, sizeof(line), f))
	{
		if (sscanf (line, "%63s %x %x %x", iface, &dest, &gateway, &flags) == 4
			&& dest == 0 && (flags & 2) && gateway)
		{
			fclose (f);
			*gw = ntohl (gateway);
			return true;
		}
	}
	fclose (f);
	return false;
#else
	return false;	// other systems: UPnP only
#endif
}

/*
==============================================================================

SOCKETS WITH TIMEOUTS

==============================================================================
*/

static qboolean PM_WaitReadable (pm_sock_t s, int ms)
{
	fd_set			fds;
	struct timeval	tv;
	FD_ZERO (&fds);
	FD_SET (s, &fds);
	tv.tv_sec = ms / 1000;
	tv.tv_usec = (ms % 1000) * 1000;
	return select ((int)s + 1, &fds, NULL, NULL, &tv) > 0;
}

static void PM_SetNonBlocking (pm_sock_t s, qboolean on)
{
#ifdef _WIN32
	u_long v = on;
	ioctlsocket (s, FIONBIO, &v);
#else
	int fl = fcntl (s, F_GETFL, 0);
	fcntl (s, F_SETFL, on ? (fl | O_NONBLOCK) : (fl & ~O_NONBLOCK));
#endif
}

static pm_sock_t PM_TcpConnect (unsigned ip, int port, int ms)
{
	struct sockaddr_in	sa;
	fd_set				wfds, efds;
	struct timeval		tv;
	pm_sock_t			s = socket (AF_INET, SOCK_STREAM, IPPROTO_TCP);
	int					err = 0;
	socklen_t			len = sizeof(err);

	if (s == PM_BADSOCK)
		return PM_BADSOCK;
	PM_SetSockAddr (&sa, ip, port);
	PM_SetNonBlocking (s, true);
	connect (s, (struct sockaddr *)&sa, sizeof(sa));
	FD_ZERO (&wfds); FD_SET (s, &wfds);
	FD_ZERO (&efds); FD_SET (s, &efds);
	tv.tv_sec = ms / 1000;
	tv.tv_usec = (ms % 1000) * 1000;
	if (select ((int)s + 1, NULL, &wfds, &efds, &tv) <= 0 || FD_ISSET (s, &efds)
		|| getsockopt (s, SOL_SOCKET, SO_ERROR, (char *)&err, &len) != 0 || err)
	{
		pm_closesocket (s);
		return PM_BADSOCK;
	}
	PM_SetNonBlocking (s, false);
	return s;
}

/*
==============================================================================

HTTP (just enough for a router: one request per connection)

==============================================================================
*/

typedef struct
{
	unsigned	ip;
	int			port;
	char		path[256];
} pm_url_t;

// "http://192.168.1.1:5000/rootDesc.xml"; relative to base when it does not
// start with http://
static qboolean PM_ParseURL (const char *s, const pm_url_t *base, pm_url_t *u)
{
	char		host[64];
	const char	*p;
	int			i;

	while (*s == ' ' || *s == '\t')
		s++;
	if (Q_strncasecmp ((char *)s, "http://", 7))
	{
		if (!base)
			return false;
		*u = *base;
		if (*s == '/')
			PM_Copy (u->path, (char *)s, sizeof(u->path));
		else
			Com_sprintf (u->path, sizeof(u->path), "/%s", s);
		return true;
	}
	s += 7;
	for (i = 0, p = s; *p && *p != ':' && *p != '/' && i < (int)sizeof(host) - 1; p++)
		host[i++] = *p;
	host[i] = 0;
	if (!PM_ParseIP (host, &u->ip))
		return false;		// routers always give a literal address
	u->port = 80;
	if (*p == ':')
	{
		u->port = atoi (p + 1);
		while (*p && *p != '/')
			p++;
	}
	PM_Copy (u->path, *p ? (char *)p : "/", sizeof(u->path));
	// cut trailing whitespace (SSDP headers end in \r)
	for (i = (int)strlen (u->path) - 1; i >= 0 && isspace ((unsigned char)u->path[i]); i--)
		u->path[i] = 0;
	return u->port > 0 && u->port < 65536;
}

static const char *PM_FindNoCase (const char *hay, const char *needle)
{
	size_t n = strlen (needle);
	for ( ; *hay ; hay++)
		if (!Q_strncasecmp ((char *)hay, (char *)needle, (int)n))
			return hay;
	return NULL;
}

// undo "Transfer-Encoding: chunked" in place
static int PM_Dechunk (char *body, int len)
{
	char	*in = body, *out = body, *end = body + len;
	while (in < end)
	{
		char	*next;
		long	n = strtol (in, &next, 16);
		if (next == in)
			break;
		in = strstr (next, "\r\n");
		if (!in)
			break;
		in += 2;
		if (n <= 0 || in + n > end)
			break;
		memmove (out, in, n);
		out += n;
		in += n + 2;
	}
	*out = 0;
	return (int)(out - body);
}

// returns the HTTP status (0 on failure); the body (headers stripped) in out
static int PM_HttpRequest (const pm_url_t *u, const char *soapaction,
	const char *body, char *out, int outsize)
{
	char		req[4096];
	pm_sock_t	s;
	int			len, total = 0, status = 0;
	unsigned	start = PM_Millis ();
	char		*hdrend, *p;

	if (soapaction)
		Com_sprintf (req, sizeof(req),
			"POST %s HTTP/1.1\r\nHost: %u.%u.%u.%u:%i\r\n"
			"Content-Type: text/xml; charset=\"utf-8\"\r\n"
			"SOAPAction: \"%s\"\r\nContent-Length: %i\r\nConnection: close\r\n\r\n%s",
			u->path, u->ip >> 24, (u->ip >> 16) & 255, (u->ip >> 8) & 255, u->ip & 255,
			u->port, soapaction, (int)strlen (body), body);
	else
		Com_sprintf (req, sizeof(req),
			"GET %s HTTP/1.1\r\nHost: %u.%u.%u.%u:%i\r\nConnection: close\r\n\r\n",
			u->path, u->ip >> 24, (u->ip >> 16) & 255, (u->ip >> 8) & 255, u->ip & 255,
			u->port);
	len = (int)strlen (req);

	s = PM_TcpConnect (u->ip, u->port, 2000);
	if (s == PM_BADSOCK)
		return 0;
	if (send (s, req, len, 0) != len)
	{
		pm_closesocket (s);
		return 0;
	}
	while (total < outsize - 1)
	{
		int n;
		int left = 4000 - (int)(PM_Millis () - start);
		if (left <= 0 || !PM_WaitReadable (s, left))
			break;
		n = recv (s, out + total, outsize - 1 - total, 0);
		if (n <= 0)
			break;
		total += n;
	}
	pm_closesocket (s);
	out[total] = 0;

	if (sscanf (out, "HTTP/%*d.%*d %d", &status) != 1)
		return 0;
	hdrend = strstr (out, "\r\n\r\n");
	if (!hdrend)
		return 0;
	*hdrend = 0;
	p = (char *)PM_FindNoCase (out, "transfer-encoding:");
	len = total - (int)(hdrend + 4 - out);
	if (p && PM_FindNoCase (p, "chunked"))
		len = PM_Dechunk (hdrend + 4, len);
	memmove (out, hdrend + 4, len);
	out[len] = 0;
	return status;
}

/*
==============================================================================

XML (just enough for the device description and SOAP replies)

Tags are matched by local name, so <s:Body>, <u:NewExternalIPAddress> and
<NewExternalIPAddress> all match "Body" / "NewExternalIPAddress".

==============================================================================
*/

// finds <name ...> at or after p; returns a pointer just past the '>'
static const char *PM_XmlOpen (const char *p, const char *end, const char *name)
{
	size_t n = strlen (name);
	for ( ; p && p < end && (p = strchr (p, '<')) && p < end ; p++)
	{
		const char *t = p + 1, *colon;
		if (*t == '/' || *t == '?' || *t == '!')
			continue;
		// skip a namespace prefix
		for (colon = t; *colon && *colon != ':' && *colon != '>' && !isspace ((unsigned char)*colon); colon++)
			;
		if (*colon == ':')
			t = colon + 1;
		if (!Q_strncasecmp ((char *)t, (char *)name, (int)n)
			&& (t[n] == '>' || t[n] == '/' || isspace ((unsigned char)t[n])))
		{
			const char *gt = strchr (t, '>');
			return gt ? gt + 1 : NULL;
		}
	}
	return NULL;
}

// finds </name> at or after p
static const char *PM_XmlClose (const char *p, const char *end, const char *name)
{
	size_t n = strlen (name);
	for ( ; p && p < end && (p = strstr (p, "</")) && p < end ; p++)
	{
		const char *t = p + 2, *colon;
		for (colon = t; *colon && *colon != ':' && *colon != '>'; colon++)
			;
		if (*colon == ':')
			t = colon + 1;
		if (!Q_strncasecmp ((char *)t, (char *)name, (int)n) && (t[n] == '>' || isspace ((unsigned char)t[n])))
			return p;
	}
	return NULL;
}

// copies the trimmed text of the first <name> in [p, end) into out
static qboolean PM_XmlText (const char *p, const char *end, const char *name, char *out, int size)
{
	const char *a = PM_XmlOpen (p, end, name), *b;
	int i = 0;

	out[0] = 0;
	if (!a)
		return false;
	b = PM_XmlClose (a, end, name);
	if (!b)
		return false;
	while (a < b && isspace ((unsigned char)*a))
		a++;
	while (b > a && isspace ((unsigned char)b[-1]))
		b--;
	for ( ; a < b && i < size - 1 ; a++)
		out[i++] = *a;
	out[i] = 0;
	return true;
}

/*
==============================================================================

UPnP INTERNET GATEWAY DEVICE

==============================================================================
*/

typedef struct
{
	pm_url_t	control;
	char		service[96];	// urn:schemas-upnp-org:service:WANIPConnection:1
	qboolean	valid;
} pm_igd_t;

static pm_igd_t	pm_igd;			// cached between attempts, worker thread only

#define PM_MAX_LOCATIONS	6

// SSDP M-SEARCH; fills up to PM_MAX_LOCATIONS description URLs
static int PM_SsdpDiscover (pm_url_t *locs)
{
	static const char *targets[] = {
		"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
		"urn:schemas-upnp-org:device:InternetGatewayDevice:2",
		"urn:schemas-upnp-org:service:WANIPConnection:1",
		"urn:schemas-upnp-org:service:WANPPPConnection:1",
	};
	struct sockaddr_in	dst;
	pm_sock_t			s;
	char				buf[2048];
	int					i, round, count = 0;
	unsigned			ip;
	int					port = 1900;

	s = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s == PM_BADSOCK)
		return 0;

	ip = 0xeffffffa;	// 239.255.255.250
	if (pm_ssdp_override[0])
	{
		char host[64], *colon;
		PM_Copy (host, pm_ssdp_override, sizeof(host));
		colon = strchr (host, ':');
		if (colon)
		{
			*colon = 0;
			port = atoi (colon + 1);
		}
		PM_ParseIP (host, &ip);
	}
	else
	{
		unsigned char ttl = 2;
		setsockopt (s, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&ttl, sizeof(ttl));
	}
	PM_SetSockAddr (&dst, ip, port);

	// two rounds of the searches: SSDP is UDP and routers are often slow
	for (round = 0 ; round < 2 && !count ; round++)
	{
		unsigned start;
		for (i = 0 ; i < (int)(sizeof(targets) / sizeof(targets[0])) ; i++)
		{
			Com_sprintf (buf, sizeof(buf),
				"M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
				"MAN: \"ssdp:discover\"\r\nMX: 1\r\nST: %s\r\n\r\n", targets[i]);
			sendto (s, buf, (int)strlen (buf), 0, (struct sockaddr *)&dst, sizeof(dst));
		}
		start = PM_Millis ();
		for (;;)
		{
			int left = 1500 - (int)(PM_Millis () - start), n, j;
			const char *loc;
			pm_url_t u;
			if (left <= 0 || pm.quit || !PM_WaitReadable (s, left))
				break;
			n = recv (s, buf, sizeof(buf) - 1, 0);
			if (n <= 0)
				continue;
			buf[n] = 0;
			loc = PM_FindNoCase (buf, "\nlocation:");
			if (!loc)
				continue;
			loc += 10;
			{
				char line[300];
				int k = 0;
				while (*loc && *loc != '\r' && *loc != '\n' && k < (int)sizeof(line) - 1)
					line[k++] = *loc++;
				line[k] = 0;
				if (!PM_ParseURL (line, NULL, &u))
					continue;
			}
			for (j = 0 ; j < count ; j++)
				if (locs[j].ip == u.ip && locs[j].port == u.port && !strcmp (locs[j].path, u.path))
					break;
			if (j == count && count < PM_MAX_LOCATIONS)
				locs[count++] = u;
			if (count && left > 400)
				start = PM_Millis () - 1100;	// got one: wait only a little longer for others
		}
	}
	pm_closesocket (s);
	return count;
}

// reads a device description and finds the WAN connection service
static qboolean PM_ReadDescription (const pm_url_t *loc, pm_igd_t *igd)
{
	static char	xml[65536];
	char		urlbase[256], type[96], ctl[256];
	pm_url_t	base = *loc;
	const char	*p, *end;
	static const char *wanted[] = {
		"urn:schemas-upnp-org:service:WANIPConnection:2",
		"urn:schemas-upnp-org:service:WANIPConnection:1",
		"urn:schemas-upnp-org:service:WANPPPConnection:1",
	};
	int			w;

	if (PM_HttpRequest (loc, NULL, NULL, xml, sizeof(xml)) != 200)
		return false;
	end = xml + strlen (xml);
	if (PM_XmlText (xml, end, "URLBase", urlbase, sizeof(urlbase)) && urlbase[0])
		PM_ParseURL (urlbase, loc, &base);

	for (w = 0 ; w < 3 ; w++)
	{
		for (p = xml ; (p = PM_XmlOpen (p, end, "service")) ; )
		{
			const char *close = PM_XmlClose (p, end, "service");
			if (!close)
				break;
			if (PM_XmlText (p, close, "serviceType", type, sizeof(type))
				&& !Q_stricmp (type, (char *)wanted[w])
				&& PM_XmlText (p, close, "controlURL", ctl, sizeof(ctl))
				&& PM_ParseURL (ctl, &base, &igd->control))
			{
				PM_Copy (igd->service, type, sizeof(igd->service));
				igd->valid = true;
				return true;
			}
			p = close;
		}
	}
	return false;
}

// a SOAP call; returns the HTTP status, the UPnP error code in *upnperr
static int PM_Soap (const pm_igd_t *igd, const char *action, const char *args,
	char *out, int outsize, int *upnperr)
{
	char	body[2048], soapaction[160], code[16];
	int		status;

	Com_sprintf (body, sizeof(body),
		"<?xml version=\"1.0\"?>\r\n"
		"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
		"s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\">"
		"<s:Body><u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>\r\n",
		action, igd->service, args, action);
	Com_sprintf (soapaction, sizeof(soapaction), "%s#%s", igd->service, action);
	status = PM_HttpRequest (&igd->control, soapaction, body, out, outsize);
	*upnperr = 0;
	if (status != 200 && PM_XmlText (out, out + strlen (out), "errorCode", code, sizeof(code)))
		*upnperr = atoi (code);
	return status;
}

static int PM_UpnpAdd (const pm_igd_t *igd, int port, const char *lanip, int lease, int *upnperr)
{
	char	args[768], reply[4096];
	Com_sprintf (args, sizeof(args),
		"<NewRemoteHost></NewRemoteHost><NewExternalPort>%i</NewExternalPort>"
		"<NewProtocol>UDP</NewProtocol><NewInternalPort>%i</NewInternalPort>"
		"<NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
		"<NewPortMappingDescription>" PM_DESC "</NewPortMappingDescription>"
		"<NewLeaseDuration>%i</NewLeaseDuration>",
		port, port, lanip, lease);
	return PM_Soap (igd, "AddPortMapping", args, reply, sizeof(reply), upnperr);
}

static void PM_UpnpDelete (const pm_igd_t *igd, int port)
{
	char	args[256], reply[4096];
	int		err;
	Com_sprintf (args, sizeof(args),
		"<NewRemoteHost></NewRemoteHost><NewExternalPort>%i</NewExternalPort>"
		"<NewProtocol>UDP</NewProtocol>", port);
	PM_Soap (igd, "DeletePortMapping", args, reply, sizeof(reply), &err);
}

static qboolean PM_UpnpExternalIP (const pm_igd_t *igd, char *out, int size)
{
	char	reply[4096];
	int		err;
	out[0] = 0;
	if (PM_Soap (igd, "GetExternalIPAddress", "", reply, sizeof(reply), &err) != 200)
		return false;
	return PM_XmlText (reply, reply + strlen (reply), "NewExternalIPAddress", out, size) && out[0];
}

/*
==============================================================================

NAT-PMP (RFC 6886)

==============================================================================
*/

static qboolean PM_NatPmpGateway (unsigned *ip, int *port)
{
	*port = 5351;
	if (pm_natpmp_override[0])
	{
		char host[64], *colon;
		PM_Copy (host, pm_natpmp_override, sizeof(host));
		colon = strchr (host, ':');
		if (colon)
		{
			*colon = 0;
			*port = atoi (colon + 1);
		}
		return PM_ParseIP (host, ip);
	}
	return PM_DefaultGateway (ip);
}

// one request/response with the RFC's retry schedule (250 ms doubling),
// cut short at three tries so an absent gateway costs under two seconds
static int PM_NatPmpCall (unsigned gw, int gwport, const unsigned char *req, int reqlen,
	unsigned char *resp, int respsize, int opcode)
{
	struct sockaddr_in	dst;
	pm_sock_t			s = socket (AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	int					tries, wait = 250;

	if (s == PM_BADSOCK)
		return 0;
	PM_SetSockAddr (&dst, gw, gwport);
	if (connect (s, (struct sockaddr *)&dst, sizeof(dst)) != 0)
	{
		pm_closesocket (s);
		return 0;
	}
	for (tries = 0 ; tries < 3 && !pm.quit ; tries++, wait *= 2)
	{
		unsigned start = PM_Millis ();
		send (s, (const char *)req, reqlen, 0);
		for (;;)
		{
			int left = wait - (int)(PM_Millis () - start), n;
			if (left <= 0 || !PM_WaitReadable (s, left))
				break;
			n = recv (s, (char *)resp, respsize, 0);
			if (n >= 4 && resp[0] == 0 && resp[1] == 128 + opcode)
			{
				pm_closesocket (s);
				return n;
			}
			if (n < 0)
			{
				// ICMP port unreachable: nothing listens there
				pm_closesocket (s);
				return 0;
			}
		}
	}
	pm_closesocket (s);
	return 0;
}

// lease 0 deletes; returns the NAT-PMP result code, or -1 for no answer
static int PM_NatPmpMap (unsigned gw, int gwport, int port, int lease, int *extport)
{
	unsigned char	req[12], resp[16];
	int				n;

	memset (req, 0, sizeof(req));
	req[1] = 1;					// map UDP
	req[4] = port >> 8;	req[5] = port & 255;
	req[6] = lease ? port >> 8 : 0;
	req[7] = lease ? port & 255 : 0;
	req[8] = lease >> 24;	req[9] = (lease >> 16) & 255;
	req[10] = (lease >> 8) & 255;	req[11] = lease & 255;
	n = PM_NatPmpCall (gw, gwport, req, 12, resp, sizeof(resp), 1);
	if (n < 16)
		return -1;
	*extport = (resp[10] << 8) | resp[11];
	return (resp[2] << 8) | resp[3];
}

static qboolean PM_NatPmpExternalIP (unsigned gw, int gwport, char *out, int size)
{
	unsigned char	req[2] = { 0, 0 }, resp[16];
	int				n = PM_NatPmpCall (gw, gwport, req, 2, resp, sizeof(resp), 0);
	if (n < 12 || resp[2] || resp[3])
		return false;
	PM_IPString (((unsigned)resp[8] << 24) | (resp[9] << 16) | (resp[10] << 8) | resp[11], out, size);
	return true;
}

/*
==============================================================================

WORKER

==============================================================================
*/

typedef enum { PMM_NONE, PMM_UPNP, PMM_NATPMP } pmmethod_t;

static pmmethod_t	pm_mapped_by;
static int			pm_mapped_port;
static unsigned		pm_natpmp_ip;
static int			pm_natpmp_port;

static void PM_RemoveMapping (void)
{
	if (pm_mapped_by == PMM_UPNP && pm_igd.valid)
		PM_UpnpDelete (&pm_igd, pm_mapped_port);
	else if (pm_mapped_by == PMM_NATPMP)
	{
		int ext;
		PM_NatPmpMap (pm_natpmp_ip, pm_natpmp_port, pm_mapped_port, 0, &ext);
	}
	pm_mapped_by = PMM_NONE;
	pm_mapped_port = 0;
}

static void PM_SetAddresses (const char *extip, const char *lanip)
{
	PM_Lock ();
	PM_Copy (pm.extip, extip, sizeof(pm.extip));
	PM_Copy (pm.lanip, lanip, sizeof(pm.lanip));
	PM_Unlock ();
}

// try UPnP; returns true if the router answered at all (mapped or refused)
static qboolean PM_TryUpnp (int port, qboolean renew)
{
	pm_url_t	locs[PM_MAX_LOCATIONS];
	char		lanip[48], extip[48];
	int			i, n, status, err;
	qboolean	discovered = false;

	for (i = 0 ; i < 2 ; i++)
	{
		if (!pm_igd.valid || i == 1)
		{
			// (re)discover; on the second pass the cached device failed
			if (renew || discovered)
				return false;
			discovered = true;
			n = PM_SsdpDiscover (locs);
			pm_igd.valid = false;
			for (i = 0 ; i < n && !PM_ReadDescription (&locs[i], &pm_igd) ; i++)
				;
			i = 0;
			if (!pm_igd.valid)
				return false;
		}

		if (!PM_LocalAddressFor (pm_igd.control.ip, lanip, sizeof(lanip)))
			continue;

		status = PM_UpnpAdd (&pm_igd, port, lanip, PM_LEASE, &err);
		if (status != 200 && err == 725)		// OnlyPermanentLeasesSupported
			status = PM_UpnpAdd (&pm_igd, port, lanip, 0, &err);
		if (status == 200)
		{
			PM_UpnpExternalIP (&pm_igd, extip, sizeof(extip));
			PM_SetAddresses (extip, lanip);
			pm_mapped_by = PMM_UPNP;
			pm_mapped_port = port;
			if (!renew)
				PM_SetResult (extip[0] && NET_PortMap_IsPrivate (extip) ? PM_DOUBLENAT : PM_OPEN,
					port, "UPnP", 0);
			return true;
		}
		if (status && err)
		{
			// the router answered but said no
			PM_SetAddresses ("", lanip);
			if (err == 718)		// ConflictInMappingEntry
				PM_SetResult (PM_CONFLICT, port, "UPnP", err);
			else
				PM_SetResult (PM_REFUSED, port, "UPnP", err);
			return true;
		}
		// no usable answer from the cached device: rediscover once
	}
	return false;
}

static qboolean PM_TryNatPmp (int port, qboolean renew)
{
	unsigned	gw;
	int			gwport, ext = 0, result;
	char		lanip[48], extip[48];

	if (!PM_NatPmpGateway (&gw, &gwport))
		return false;
	result = PM_NatPmpMap (gw, gwport, port, PM_LEASE, &ext);
	if (result < 0)
		return false;
	PM_LocalAddressFor (gw, lanip, sizeof(lanip));
	if (result != 0 || ext != port)
	{
		// refused, or the router gave a different public port: Quake 2
		// clients connect to the port we tell them, so treat it as taken
		if (result == 0)
			PM_NatPmpMap (gw, gwport, port, 0, &ext);
		PM_SetAddresses ("", lanip);
		PM_SetResult (result == 0 ? PM_CONFLICT : PM_REFUSED, port, "NAT-PMP", result);
		return true;
	}
	if (!PM_NatPmpExternalIP (gw, gwport, extip, sizeof(extip)))
		extip[0] = 0;
	pm_natpmp_ip = gw;
	pm_natpmp_port = gwport;
	pm_mapped_by = PMM_NATPMP;
	pm_mapped_port = port;
	PM_SetAddresses (extip, lanip);
	if (!renew)
		PM_SetResult (extip[0] && NET_PortMap_IsPrivate (extip) ? PM_DOUBLENAT : PM_OPEN,
			port, "NAT-PMP", 0);
	return true;
}

static void PM_Attempt (int port)
{
	char		lanip[48];
	unsigned	gw;

	PM_SetResult (PM_WORKING, port, NULL, 0);

	// a computer with a public address needs no router help (skipped when
	// a test router is set with net_upnp_ssdp / net_natpmp_gw)
	if (!pm_ssdp_override[0] && !pm_natpmp_override[0]
		&& PM_LocalAddressFor (0x08080808, lanip, sizeof(lanip)) && !NET_PortMap_IsPrivate (lanip))
	{
		PM_SetAddresses (lanip, lanip);
		PM_SetResult (PM_DIRECT, port, NULL, 0);
		return;
	}

	if (PM_TryUpnp (port, false) || pm.quit)
		return;
	if (PM_TryNatPmp (port, false) || pm.quit)
		return;

	lanip[0] = 0;
	if (PM_DefaultGateway (&gw))
		PM_LocalAddressFor (gw, lanip, sizeof(lanip));
	else
		PM_LocalAddressFor (0x08080808, lanip, sizeof(lanip));
	PM_SetAddresses ("", lanip);
	PM_SetResult (PM_NOROUTER, port, NULL, 0);
}

#ifdef _WIN32
static DWORD WINAPI PM_ThreadMain (LPVOID arg)
#else
static void *PM_ThreadMain (void *arg)
#endif
{
	unsigned	renew_at = 0;

	for (;;)
	{
		int			want, request;
		qboolean	quit;

		PM_Lock ();
		want = pm.want_port;
		request = pm.request;
		quit = pm.quit;
		PM_Unlock ();

		if (quit)
			break;

		if (pm_mapped_by && pm_mapped_port != want)
			PM_RemoveMapping ();

		if (want && request != pm.done_request)
		{
			PM_Lock ();
			pm.done_request = request;
			PM_Unlock ();
			if (!pm_mapped_by)
			{
				PM_Attempt (want);
				renew_at = PM_Millis () + PM_RENEW * 1000;
			}
			else
				PM_SetResult (pm.state, want, pm.method, 0);	// re-report
		}
		else if (!want && pm.state != PM_IDLE && pm.state != PM_OFF)
			PM_SetResult (PM_IDLE, 0, NULL, 0);

		if (pm_mapped_by && (int)(PM_Millis () - renew_at) >= 0)
		{
			// renew the lease the same way it was made
			int port = pm_mapped_port;
			if (pm_mapped_by == PMM_UPNP)
				PM_TryUpnp (port, true);
			else
				PM_TryNatPmp (port, true);
			renew_at = PM_Millis () + PM_RENEW * 1000;
		}

		PM_Sleep (100);
	}

	if (pm_mapped_by)
		PM_RemoveMapping ();
#ifndef _WIN32
	pm_thread_done = 1;
#endif
	return 0;
}

/*
==============================================================================

MAIN THREAD

==============================================================================
*/

static void PM_EnsureThread (void)
{
	if (pm_running)
		return;
	pm.quit = false;
	pm_running = PM_StartThread (&pm_thread);
	if (!pm_running)
		Com_Printf ("portmap: couldn't start the worker thread\n");
}

/*
====================
NET_PortMap_Open

The server opened its UDP port for other players: ask the router to
forward it here.
====================
*/
void NET_PortMap_Open (int port)
{
	if (!pm_inited || port <= 0)
		return;
	if (!net_upnp->value)
	{
		NET_PortMap_Close ();
		PM_SetResult (PM_OFF, port, NULL, 0);
		return;
	}
	PM_Copy (pm_ssdp_override, net_upnp_ssdp->string, sizeof(pm_ssdp_override));
	PM_Copy (pm_natpmp_override, net_natpmp_gw->string, sizeof(pm_natpmp_override));
	PM_Lock ();
	pm.want_port = port;
	pm.request++;
	PM_Unlock ();
	PM_EnsureThread ();
}

/*
====================
NET_PortMap_Close

The server stopped: take the mapping away (in the background).
====================
*/
void NET_PortMap_Close (void)
{
	if (!pm_inited)
		return;
	PM_Lock ();
	pm.want_port = 0;
	PM_Unlock ();
}

/*
====================
NET_PortMap_Status

The latest result, for the on-screen notice.  Returns the result's serial
number, which changes with every new result.
====================
*/
int NET_PortMap_Status (pmstate_t *state, int *port, char *extip, char *lanip, int ipsize, int *error)
{
	int serial;
	PM_Lock ();
	*state = pm.state;
	*port = pm.port;
	if (extip)
		PM_Copy (extip, pm.extip, ipsize);
	if (lanip)
		PM_Copy (lanip, pm.lanip, ipsize);
	if (error)
		*error = pm.error;
	serial = pm.serial;
	PM_Unlock ();
	return serial;
}

/*
====================
NET_PortMap_Describe

The result in plain words, two lines: what others can do, and what the
host can do about it.  line2 may come back empty.
====================
*/
void NET_PortMap_Describe (char *line1, int size1, char *line2, int size2)
{
	pmstate_t	state;
	int			port, error;
	char		extip[48], lanip[48];

	NET_PortMap_Status (&state, &port, extip, lanip, sizeof(extip), &error);
	line1[0] = line2[0] = 0;

	switch (state)
	{
	case PM_IDLE:
		Com_sprintf (line1, size1, "Not hosting a multiplayer game.");
		break;
	case PM_OFF:
		Com_sprintf (line1, size1, "Automatic port opening is off (net_upnp 0).");
		Com_sprintf (line2, size2, "Players outside your home need UDP port %i forwarded to you.", port);
		break;
	case PM_WORKING:
		Com_sprintf (line1, size1, "Asking your router to open UDP port %i...", port);
		break;
	case PM_OPEN:
		if (extip[0])
			Com_sprintf (line1, size1, "Others can join you at %s:%i", extip, port);
		else
			Com_sprintf (line1, size1, "Your router opened UDP port %i for this game.", port);
		Com_sprintf (line2, size2, "Players on your own network: %s:%i", lanip, port);
		break;
	case PM_DIRECT:
		Com_sprintf (line1, size1, "Others can join you at %s:%i", extip, port);
		Com_sprintf (line2, size2, "(no router in the way; allow Quake II through your firewall if asked)");
		break;
	case PM_DOUBLENAT:
		Com_sprintf (line1, size1, "Players outside your home probably can't join: there is a second router");
		Com_sprintf (line2, size2, "or your provider shares one address (CGNAT). Same network: %s:%i", lanip, port);
		break;
	case PM_NOROUTER:
		Com_sprintf (line1, size1, "Couldn't open the port: your router didn't answer (UPnP is probably off).");
		Com_sprintf (line2, size2, "Turn UPnP on in the router, or forward UDP port %i to %s.", port, lanip[0] ? lanip : "this PC");
		break;
	case PM_REFUSED:
		Com_sprintf (line1, size1, "Your router refused to open UDP port %i (error %i).", port, error);
		Com_sprintf (line2, size2, "Forward UDP port %i to %s in the router's settings.", port, lanip[0] ? lanip : "this PC");
		break;
	case PM_CONFLICT:
		Com_sprintf (line1, size1, "Another computer on your network already has UDP port %i.", port);
		Com_sprintf (line2, size2, "Host with another port: +set port %i, or close the other game.", port + 1);
		break;
	}
}

static void PM_Print (void)
{
	char line1[160], line2[160];
	NET_PortMap_Describe (line1, sizeof(line1), line2, sizeof(line2));
	Com_Printf ("%s\n", line1);
	if (line2[0])
		Com_Printf ("%s\n", line2);
}

/*
====================
NET_PortMap_Frame

Print each new result once.
====================
*/
void NET_PortMap_Frame (void)
{
	pmstate_t	state;
	int			port, serial;

	if (!pm_inited)
		return;
	serial = NET_PortMap_Status (&state, &port, NULL, NULL, 0, NULL);
	if (serial == pm_reported)
		return;
	pm_reported = serial;
	if (state == PM_IDLE || state == PM_WORKING)
		return;
	PM_Print ();
}

static void PM_Command_f (void)
{
	if (Cmd_Argc () > 1 && !Q_stricmp (Cmd_Argv (1), "retry"))
	{
		int port;
		pmstate_t state;
		NET_PortMap_Status (&state, &port, NULL, NULL, 0, NULL);
		if (!port || state == PM_IDLE)
		{
			Com_Printf ("Not hosting a multiplayer game.\n");
			return;
		}
		NET_PortMap_Open (port);	// a failed attempt is made again
		return;
	}
	PM_Print ();
}

void NET_PortMap_Init (void)
{
	if (pm_inited)
		return;
	PM_LockInit ();
	net_upnp = Cvar_Get ("net_upnp", "1", CVAR_ARCHIVE);
	net_upnp_ssdp = Cvar_Get ("net_upnp_ssdp", "", 0);
	net_natpmp_gw = Cvar_Get ("net_natpmp_gw", "", 0);
	Cmd_AddCommand ("portmap", PM_Command_f);
	pm_inited = true;
}

/*
====================
NET_PortMap_Shutdown

Quitting: remove the mapping, waiting at most a couple of seconds for the
router.
====================
*/
void NET_PortMap_Shutdown (void)
{
	if (!pm_inited || !pm_running)
		return;
	PM_Lock ();
	pm.want_port = 0;
	pm.quit = true;
	PM_Unlock ();
	PM_JoinThread (pm_thread, 2500);
	pm_running = false;
}
