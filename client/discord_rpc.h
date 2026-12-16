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
// discord_rpc.h -- Discord's local IPC protocol, written for this project
// from Discord's public RPC documentation; no Discord code or SDK is used.
//
// Two halves, neither of which knows about the engine, so both can be
// tested on their own (tools/discord-mock):
//   discord_rpc.c  frames, the little JSON this needs, activity messages,
//                  join secrets
//   sdl/discord_ipc.c  the pipe (Windows) or Unix socket to the Discord app,
//                  and the discord-<appid> URL scheme registration

#ifndef DISCORD_RPC_H
#define DISCORD_RPC_H

// IPC opcodes
#define DRPC_OP_HANDSHAKE	0
#define DRPC_OP_FRAME		1
#define DRPC_OP_CLOSE		2
#define DRPC_OP_PING		3
#define DRPC_OP_PONG		4

#define DRPC_MAX_PAYLOAD	65536	// anything bigger is treated as garbage
#define DRPC_SECRET_PREFIX	"q2m1:"

typedef struct
{
	const char	*details;		// first line, "" or NULL for none
	const char	*state;			// second line
	long long	start;			// unix seconds, 0 for none
	const char	*party_id;		// NULL for no party
	int			party_size, party_max;
	const char	*join_secret;	// NULL for no Join button
	// up to 2 link buttons (label, https URL); Discord ignores them when
	// there's a join secret
	int			num_buttons;
	const char	*button_label[2], *button_url[2];
} drpc_activity_t;

// frames: 8-byte header (opcode, length; little-endian 32-bit) + JSON
int DRPC_EncodeFrame (int op, const char *json, unsigned char *out, int outsize);
// returns bytes used (header + payload), 0 if more data is needed, -1 if
// the stream is garbage; *json points into buf and is not terminated
int DRPC_DecodeFrame (const unsigned char *buf, int len, int *op,
					  const char **json, int *jsonlen);

// the string or number at a dotted path ("data.user.id"); 1 if found.
// Non-ASCII characters come out as '?'.
int DRPC_JsonGet (const char *json, int len, const char *path,
				  char *out, int outsize);

// messages; each returns the JSON length, or -1 if it didn't fit
int DRPC_Handshake (char *out, int outsize, const char *client_id);
int DRPC_SetActivity (char *out, int outsize, int pid,
					  const drpc_activity_t *a, int nonce);	// a NULL clears
int DRPC_Subscribe (char *out, int outsize, const char *evt, int on, int nonce);
int DRPC_ReplyJoinRequest (char *out, int outsize, const char *user_id,
						   int accept, int nonce);

// join secrets: "q2m1:<host>:<port>".  Parse is strict, as the address goes
// to "connect": host is letters, digits, '.' and '-' only.  1 if valid.
int DRPC_MakeSecret (char *out, int outsize, const char *hostport);
int DRPC_ParseSecret (const char *secret, char *hostport, int outsize);

// "host:port" as a join secret takes it (see DRPC_ParseSecret)
int DRPC_ValidHostPort (const char *hostport);

// a dotted IPv4 address (port allowed) on a LAN, loopback or link-local
// network, which is never advertised.  Host names count as public.
int DRPC_IsPrivateAddress (const char *hostport);

// 32-bit FNV-1a, for party ids
unsigned DRPC_Hash (const char *s);

// ---- transport (sdl/discord_ipc.c)
int  DIPC_Open (void);		// 1 if connected to a running Discord
void DIPC_Close (void);
int  DIPC_Write (const void *data, int len);	// 1 if all of it went
int  DIPC_Read (void *data, int len);	// bytes, 0 none waiting, -1 closed
int  DIPC_Pid (void);
// register (on) or remove the discord-<appid> URL scheme that lets Discord
// start the game; 1 on success
int  DIPC_RegisterScheme (const char *appid, int on);

#endif
