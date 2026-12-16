/*
Copyright (C) 2026 Quake 2 modern contributors

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.
*/
// discord_rpc.c -- see discord_rpc.h.  Plain C, no engine dependencies.

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "discord_rpc.h"

/*
==============================================================================

FRAMES

==============================================================================
*/

static void PutLE32 (unsigned char *p, unsigned v)
{
	p[0] = v & 255; p[1] = (v >> 8) & 255; p[2] = (v >> 16) & 255; p[3] = v >> 24;
}

static unsigned GetLE32 (const unsigned char *p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24);
}

int DRPC_EncodeFrame (int op, const char *json, unsigned char *out, int outsize)
{
	int		len = (int)strlen (json);

	if (len > DRPC_MAX_PAYLOAD || len + 8 > outsize)
		return -1;
	PutLE32 (out, op);
	PutLE32 (out + 4, len);
	memcpy (out + 8, json, len);
	return len + 8;
}

int DRPC_DecodeFrame (const unsigned char *buf, int len, int *op,
					  const char **json, int *jsonlen)
{
	unsigned	o, l;

	if (len < 8)
		return 0;
	o = GetLE32 (buf);
	l = GetLE32 (buf + 4);
	if (o > DRPC_OP_PONG || l > DRPC_MAX_PAYLOAD)
		return -1;
	if ((unsigned)len - 8 < l)
		return 0;
	*op = o;
	*json = (const char *)buf + 8;
	*jsonlen = l;
	return l + 8;
}

/*
==============================================================================

JSON READING

Just enough to find a value by path in Discord's replies: a cursor over the
text, skipping whatever isn't on the path.  Malformed input makes a lookup
fail, never read past the end.

==============================================================================
*/

typedef struct
{
	const char	*p, *end;
	int			depth;
} jcur_t;

static void J_Space (jcur_t *c)
{
	while (c->p < c->end && (*c->p == ' ' || *c->p == '\t' || *c->p == '\n' || *c->p == '\r'))
		c->p++;
}

static int Hex (int ch)
{
	if (ch >= '0' && ch <= '9') return ch - '0';
	if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
	if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
	return -1;
}

// reads a string at the cursor (which is on its '"'); out may be NULL
static int J_String (jcur_t *c, char *out, int outsize)
{
	int		n = 0, ch, i, h;

	if (c->p >= c->end || *c->p != '"')
		return 0;
	c->p++;
	while (c->p < c->end && *c->p != '"')
	{
		ch = (unsigned char)*c->p++;
		if (ch == '\\')
		{
			if (c->p >= c->end)
				return 0;
			ch = *c->p++;
			switch (ch)
			{
			case 'n': ch = '\n'; break;
			case 't': ch = '\t'; break;
			case 'r': ch = '\r'; break;
			case 'b': ch = '\b'; break;
			case 'f': ch = '\f'; break;
			case 'u':
				if (c->end - c->p < 4)
					return 0;
				for (i = 0, ch = 0 ; i < 4 ; i++)
				{
					if ((h = Hex (c->p[i])) < 0)
						return 0;
					ch = ch * 16 + h;
				}
				c->p += 4;
				if (ch >= 0xd800 && ch < 0xdc00 && c->end - c->p >= 6
					&& c->p[0] == '\\' && c->p[1] == 'u')
					c->p += 6;		// the low half of a surrogate pair
				if (ch < 32 || ch > 126)
					ch = '?';
				break;
			default:	// '"', '\\', '/'
				break;
			}
		}
		else if (ch >= 0x80)
		{
			// one '?' for each UTF-8 character: skip its continuation bytes
			while (c->p < c->end && ((unsigned char)*c->p & 0xc0) == 0x80)
				c->p++;
			ch = '?';
		}
		if (out && n < outsize - 1)
			out[n++] = ch;
	}
	if (c->p >= c->end)
		return 0;
	c->p++;
	if (out && outsize > 0)
		out[n] = 0;
	return 1;
}

static int J_Skip (jcur_t *c);

static int J_SkipContainer (jcur_t *c, char close)
{
	if (++c->depth > 64)
		return 0;
	c->p++;
	J_Space (c);
	if (c->p < c->end && *c->p == close)
	{
		c->p++;
		c->depth--;
		return 1;
	}
	for (;;)
	{
		if (close == '}')
		{
			J_Space (c);
			if (!J_String (c, NULL, 0))
				return 0;
			J_Space (c);
			if (c->p >= c->end || *c->p != ':')
				return 0;
			c->p++;
		}
		if (!J_Skip (c))
			return 0;
		J_Space (c);
		if (c->p >= c->end)
			return 0;
		if (*c->p == ',')
		{
			c->p++;
			continue;
		}
		if (*c->p != close)
			return 0;
		c->p++;
		c->depth--;
		return 1;
	}
}

// skips one value of any kind
static int J_Skip (jcur_t *c)
{
	J_Space (c);
	if (c->p >= c->end)
		return 0;
	if (*c->p == '"')
		return J_String (c, NULL, 0);
	if (*c->p == '{')
		return J_SkipContainer (c, '}');
	if (*c->p == '[')
		return J_SkipContainer (c, ']');
	// number, true, false, null
	if (!strchr ("-0123456789tfn", *c->p))
		return 0;
	while (c->p < c->end && strchr ("+-.0123456789eEtruefalsn", *c->p))
		c->p++;
	return 1;
}

int DRPC_JsonGet (const char *json, int len, const char *path,
				  char *out, int outsize)
{
	jcur_t		c;
	char		key[64], want[64];
	const char	*dot, *start;
	int			n, found;

	if (outsize < 1)
		return 0;
	out[0] = 0;
	c.p = json;
	c.end = json + len;
	c.depth = 0;

	while (*path)
	{
		dot = strchr (path, '.');
		n = dot ? (int)(dot - path) : (int)strlen (path);
		if (n >= (int)sizeof(want))
			return 0;
		memcpy (want, path, n);
		want[n] = 0;
		path += n + (dot ? 1 : 0);

		// find the key in the object at the cursor
		J_Space (&c);
		if (c.p >= c.end || *c.p != '{')
			return 0;
		c.p++;
		found = 0;
		for (;;)
		{
			J_Space (&c);
			if (c.p < c.end && *c.p == '}')
				return 0;
			if (!J_String (&c, key, sizeof(key)))
				return 0;
			J_Space (&c);
			if (c.p >= c.end || *c.p != ':')
				return 0;
			c.p++;
			if (!strcmp (key, want))
			{
				found = 1;
				break;
			}
			if (!J_Skip (&c))
				return 0;
			J_Space (&c);
			if (c.p < c.end && *c.p == ',')
				c.p++;
			else
				return 0;
		}
		if (!found)
			return 0;
	}

	// the value
	J_Space (&c);
	if (c.p >= c.end)
		return 0;
	if (*c.p == '"')
		return J_String (&c, out, outsize);
	if (*c.p == '{' || *c.p == '[' || *c.p == 'n')
		return 0;		// objects, arrays and null aren't values here
	start = c.p;
	if (!J_Skip (&c))
		return 0;
	n = (int)(c.p - start);
	if (n > outsize - 1)
		n = outsize - 1;
	memcpy (out, start, n);
	out[n] = 0;
	return 1;
}

/*
==============================================================================

JSON WRITING

==============================================================================
*/

typedef struct
{
	char	*p;
	int		size, len;
	int		overflow;
} jout_t;

static void W_Raw (jout_t *w, const char *s)
{
	int		n = (int)strlen (s);

	if (w->len + n >= w->size)
	{
		w->overflow = 1;
		return;
	}
	memcpy (w->p + w->len, s, n + 1);
	w->len += n;
}

static void W_Char (jout_t *w, char ch)
{
	char	s[2];

	s[0] = ch;
	s[1] = 0;
	W_Raw (w, s);
}

// a quoted string, at most max characters of it (Discord's field limits)
static void W_Str (jout_t *w, const char *s, int max)
{
	int		n;

	W_Char (w, '"');
	for (n = 0 ; *s && n < max ; s++, n++)
	{
		unsigned char ch = (unsigned char)*s;

		if (ch == '"' || ch == '\\')
		{
			W_Char (w, '\\');
			W_Char (w, ch);
		}
		else if (ch < 32 || ch > 126)
		{
			// Quake text is 8-bit: high-bit characters are the coloured
			// font, so they go out as their plain ASCII
			ch &= 127;
			if (ch < 32 || ch == 127)
				ch = ' ';
			if (ch == '"' || ch == '\\')
				W_Char (w, '\\');
			W_Char (w, ch);
		}
		else
			W_Char (w, ch);
	}
	W_Char (w, '"');
}

static void W_Int (jout_t *w, long long v)
{
	char	s[32];

	sprintf (s, "%lld", v);
	W_Raw (w, s);
}

static int W_Done (jout_t *w)
{
	return w->overflow ? -1 : w->len;
}

static void W_Init (jout_t *w, char *out, int outsize)
{
	w->p = out;
	w->size = outsize;
	w->len = 0;
	w->overflow = outsize < 1;
	if (outsize > 0)
		out[0] = 0;
}

int DRPC_Handshake (char *out, int outsize, const char *client_id)
{
	jout_t	w;

	W_Init (&w, out, outsize);
	W_Raw (&w, "{\"v\":1,\"client_id\":");
	W_Str (&w, client_id, 32);
	W_Raw (&w, "}");
	return W_Done (&w);
}

int DRPC_SetActivity (char *out, int outsize, int pid,
					  const drpc_activity_t *a, int nonce)
{
	jout_t	w;

	W_Init (&w, out, outsize);
	W_Raw (&w, "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":");
	W_Int (&w, pid);
	if (a)
	{
		W_Raw (&w, ",\"activity\":{\"type\":0");
		if (a->details && a->details[0])
		{
			W_Raw (&w, ",\"details\":");
			W_Str (&w, a->details, 128);
		}
		if (a->state && a->state[0])
		{
			W_Raw (&w, ",\"state\":");
			W_Str (&w, a->state, 128);
		}
		if (a->start > 0)
		{
			W_Raw (&w, ",\"timestamps\":{\"start\":");
			W_Int (&w, a->start);
			W_Raw (&w, "}");
		}
		if (a->party_id && a->party_id[0])
		{
			W_Raw (&w, ",\"party\":{\"id\":");
			W_Str (&w, a->party_id, 128);
			if (a->party_max > 0)
			{
				W_Raw (&w, ",\"size\":[");
				W_Int (&w, a->party_size < 1 ? 1 : a->party_size);
				W_Raw (&w, ",");
				W_Int (&w, a->party_max);
				W_Raw (&w, "]");
			}
			W_Raw (&w, "}");
		}
		if (a->join_secret && a->join_secret[0])
		{
			W_Raw (&w, ",\"secrets\":{\"join\":");
			W_Str (&w, a->join_secret, 128);
			W_Raw (&w, "}");
		}
		if (!a->join_secret || !a->join_secret[0])
		{
			int	i, n = a->num_buttons > 2 ? 2 : a->num_buttons;

			for (i = 0 ; i < n ; i++)
			{
				W_Raw (&w, i ? ",{\"label\":" : ",\"buttons\":[{\"label\":");
				W_Str (&w, a->button_label[i], 32);
				W_Raw (&w, ",\"url\":");
				W_Str (&w, a->button_url[i], 512);
				W_Raw (&w, "}");
			}
			if (n > 0)
				W_Raw (&w, "]");
		}
		W_Raw (&w, ",\"instance\":false}");
	}
	W_Raw (&w, "},\"nonce\":\"");
	W_Int (&w, nonce);
	W_Raw (&w, "\"}");
	return W_Done (&w);
}

int DRPC_Subscribe (char *out, int outsize, const char *evt, int on, int nonce)
{
	jout_t	w;

	W_Init (&w, out, outsize);
	W_Raw (&w, on ? "{\"cmd\":\"SUBSCRIBE\",\"evt\":" : "{\"cmd\":\"UNSUBSCRIBE\",\"evt\":");
	W_Str (&w, evt, 64);
	W_Raw (&w, ",\"args\":{},\"nonce\":\"");
	W_Int (&w, nonce);
	W_Raw (&w, "\"}");
	return W_Done (&w);
}

int DRPC_ReplyJoinRequest (char *out, int outsize, const char *user_id,
						   int accept, int nonce)
{
	jout_t	w;

	W_Init (&w, out, outsize);
	W_Raw (&w, accept ? "{\"cmd\":\"SEND_ACTIVITY_JOIN_INVITE\"" : "{\"cmd\":\"CLOSE_ACTIVITY_REQUEST\"");
	W_Raw (&w, ",\"args\":{\"user_id\":");
	W_Str (&w, user_id, 32);
	W_Raw (&w, "},\"nonce\":\"");
	W_Int (&w, nonce);
	W_Raw (&w, "\"}");
	return W_Done (&w);
}

/*
==============================================================================

JOIN SECRETS AND ADDRESSES

==============================================================================
*/

// "host:port" with a plain host name or dotted address and a port 1-65535
static int ValidHostPort (const char *s)
{
	const char	*colon = strrchr (s, ':');
	const char	*p;
	long		port;
	char		*end;

	if (!colon || colon == s || colon - s > 253)
		return 0;
	for (p = s ; p < colon ; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')
			|| (*p >= '0' && *p <= '9') || *p == '.' || *p == '-'))
			return 0;
	if (s[0] == '-' || s[0] == '.')
		return 0;
	if (!colon[1] || strlen (colon + 1) > 5)
		return 0;
	for (p = colon + 1 ; *p ; p++)
		if (*p < '0' || *p > '9')
			return 0;
	port = strtol (colon + 1, &end, 10);
	return port >= 1 && port <= 65535;
}

int DRPC_ValidHostPort (const char *hostport)
{
	return ValidHostPort (hostport);
}

int DRPC_MakeSecret (char *out, int outsize, const char *hostport)
{
	if (!ValidHostPort (hostport))
		return 0;
	if ((int)(strlen (DRPC_SECRET_PREFIX) + strlen (hostport)) >= outsize)
		return 0;
	sprintf (out, "%s%s", DRPC_SECRET_PREFIX, hostport);
	return 1;
}

int DRPC_ParseSecret (const char *secret, char *hostport, int outsize)
{
	int		n = (int)strlen (DRPC_SECRET_PREFIX);

	if (strncmp (secret, DRPC_SECRET_PREFIX, n))
		return 0;
	secret += n;
	if ((int)strlen (secret) >= outsize || !ValidHostPort (secret))
		return 0;
	strcpy (hostport, secret);
	return 1;
}

int DRPC_IsPrivateAddress (const char *hostport)
{
	int		a, b, c, d;
	char	tail;

	if (!strncmp (hostport, "localhost", 9) && (hostport[9] == 0 || hostport[9] == ':'))
		return 1;
	tail = 0;
	if (sscanf (hostport, "%d.%d.%d.%d%c", &a, &b, &c, &d, &tail) < 4)
		return 0;		// a host name
	if (tail && tail != ':')
		return 0;
	if (a == 10 || a == 127 || a == 0)
		return 1;
	if (a == 172 && b >= 16 && b <= 31)
		return 1;
	if (a == 192 && b == 168)
		return 1;
	if (a == 169 && b == 254)
		return 1;
	if (a == 100 && b >= 64 && b <= 127)
		return 1;		// carrier-grade NAT
	return 0;
}

unsigned DRPC_Hash (const char *s)
{
	unsigned	h = 2166136261u;

	while (*s)
	{
		h ^= (unsigned char)*s++;
		h *= 16777619u;
	}
	return h;
}
