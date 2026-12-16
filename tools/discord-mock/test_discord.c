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
// test_discord.c -- tests for the Discord code without Discord: unit tests
// of client/discord_rpc.c, then client/cl_discord.c and sdl/discord_ipc.c
// against mock_discord.py, with the engine around them stubbed and a fake
// clock.  Built and run by run.sh (Linux, macOS).
//
// usage: test_discord <mock dir> <mock log> <scratch dir>

#include "../../client/client.h"
#include "../../client/discord_rpc.h"
#include <unistd.h>
#include <sys/stat.h>

static int	failures, checks;

#define CHECK(cond, what) do { checks++; if (!(cond)) { failures++; \
	printf ("FAIL %s:%d: %s\n", __FILE__, __LINE__, what); } } while (0)

/*
==============================================================================

ENGINE STUBS

==============================================================================
*/

client_state_t	cl;
client_static_t	cls;
viddef_t		viddef;
char			*keybindings[256];

static int		fake_ms = 100000;
static char		remote[64] = "loopback";
static int		server_state;
static char		cbuf[1024];
static int		prints;

#define MAX_TEST_CVARS	16
static cvar_t	cvars[MAX_TEST_CVARS];
static int		numcvars;

#define MAX_TEST_CMDS	8
static struct { char name[32]; xcommand_t f; } cmds[MAX_TEST_CMDS];
static int		numcmds;

static char		clipboard[512];
static pmstate_t	pm_state = PM_IDLE;
static char			pm_ext[48];

int Sys_Milliseconds (void) { return fake_ms; }
int Sys_CopyText (const char *t) { snprintf (clipboard, sizeof(clipboard), "%s", t); return 1; }
char *FS_Gamedir (void) { return "./baseq2"; }
int NET_PortMap_Status (pmstate_t *state, int *port, char *extip, char *lanip, int ipsize, int *error)
{
	*state = pm_state;
	*port = 27910;
	if (extip)
		snprintf (extip, ipsize, "%s", pm_ext);
	return 1;
}
static char		*cmd_argv[4];
static int		cmd_argc;
int Cmd_Argc (void) { return cmd_argc; }
char *Cmd_Argv (int i) { return i < cmd_argc ? cmd_argv[i] : ""; }
char *NET_AdrToString (netadr_t a) { (void)a; return remote; }
int Com_ServerState (void) { return server_state; }
void Cbuf_AddText (char *text) { strncat (cbuf, text, sizeof(cbuf) - strlen (cbuf) - 1); }
void S_StartLocalSound (char *s) { (void)s; }
char *Key_KeynumToString (int k) { static char s[8]; sprintf (s, "K%d", k); return s; }
void DrawString (int x, int y, char *s) { (void)x; (void)y; (void)s; }
void DrawAltString (int x, int y, char *s) { (void)x; (void)y; (void)s; }
void Sys_Error (char *e, ...) { printf ("Sys_Error %s\n", e); exit (2); }
void Com_Error (int code, char *e, ...) { (void)code; printf ("Com_Error %s\n", e); exit (2); }

void Com_Printf (char *fmt, ...)
{
	va_list	ap;

	prints++;
	printf ("  [console] ");
	va_start (ap, fmt);
	vprintf (fmt, ap);
	va_end (ap);
}

cvar_t *Cvar_Get (char *name, char *value, int flags)
{
	int		i;
	cvar_t	*v;

	for (i = 0 ; i < numcvars ; i++)
		if (!strcmp (cvars[i].name, name))
			return &cvars[i];
	v = &cvars[numcvars++];
	v->name = strdup (name);
	v->string = strdup (value);
	v->value = atof (value);
	v->flags = flags;
	return v;
}

static void Set (char *name, char *value)
{
	cvar_t	*v = Cvar_Get (name, "", 0);

	v->string = strdup (value);
	v->value = atof (value);
	v->modified = true;
}

char *Cvar_VariableString (char *name)
{
	int		i;

	for (i = 0 ; i < numcvars ; i++)
		if (!strcmp (cvars[i].name, name))
			return cvars[i].string;
	return "";
}

float Cvar_VariableValue (char *name)
{
	int		i;

	for (i = 0 ; i < numcvars ; i++)
		if (!strcmp (cvars[i].name, name))
			return cvars[i].value;
	return 0;
}

void Cmd_AddCommand (char *name, xcommand_t f)
{
	strcpy (cmds[numcmds].name, name);
	cmds[numcmds++].f = f;
}

static void Run (const char *name)
{
	int		i;

	for (i = 0 ; i < numcmds ; i++)
		if (!strcmp (cmds[i].name, name))
		{
			cmds[i].f ();
			return;
		}
	printf ("no command %s\n", name);
	failures++;
}

/*
==============================================================================

UNIT TESTS: discord_rpc.c

==============================================================================
*/

static void TestUnits (void)
{
	unsigned char	f[256];
	char			out[512], addr[128];
	const char		*j;
	int				n, op, jl;
	drpc_activity_t	a;
	const char		*doc = "{\"cmd\":\"DISPATCH\",\"data\":{\"list\":[1,{\"x\":\"}\"},[]],"
		"\"n\":-12.5e3,\"t\":true,\"user\":{\"id\":\"4242\",\"name\":\"a\\\"b\\u00e9c\\ud83d\\ude00d\xc3\xa9" "e\"}},"
		"\"evt\":\"ACTIVITY_JOIN_REQUEST\"}";

	printf ("unit tests\n");

	// frames
	n = DRPC_EncodeFrame (DRPC_OP_FRAME, "{}", f, sizeof(f));
	CHECK (n == 10 && f[0] == 1 && f[4] == 2 && f[8] == '{', "encode frame");
	CHECK (DRPC_DecodeFrame (f, 9, &op, &j, &jl) == 0, "partial frame waits");
	CHECK (DRPC_DecodeFrame (f, n, &op, &j, &jl) == 10 && op == 1 && jl == 2, "decode frame");
	f[0] = 9;
	CHECK (DRPC_DecodeFrame (f, n, &op, &j, &jl) == -1, "bad opcode");
	f[0] = 1; f[7] = 1;
	CHECK (DRPC_DecodeFrame (f, n, &op, &j, &jl) == -1, "oversized frame");
	CHECK (DRPC_EncodeFrame (DRPC_OP_FRAME, "{\"a\":1}", f, 10) == -1, "encode overflow");

	// JSON lookups
	CHECK (DRPC_JsonGet (doc, strlen (doc), "evt", out, sizeof(out)) && !strcmp (out, "ACTIVITY_JOIN_REQUEST"), "key after nested data");
	CHECK (DRPC_JsonGet (doc, strlen (doc), "data.user.id", out, sizeof(out)) && !strcmp (out, "4242"), "nested path");
	CHECK (DRPC_JsonGet (doc, strlen (doc), "data.user.name", out, sizeof(out)) && !strcmp (out, "a\"b?c?d?e"), out);
	CHECK (DRPC_JsonGet (doc, strlen (doc), "data.n", out, sizeof(out)) && !strcmp (out, "-12.5e3"), "number");
	CHECK (!DRPC_JsonGet (doc, strlen (doc), "data.list", out, sizeof(out)), "array isn't a value");
	CHECK (!DRPC_JsonGet (doc, strlen (doc), "data.missing", out, sizeof(out)), "missing key");
	CHECK (!DRPC_JsonGet (doc, 30, "evt", out, sizeof(out)), "truncated JSON");
	CHECK (!DRPC_JsonGet ("{\"a\":\"xyz", 9, "a", out, sizeof(out)), "unterminated string");
	CHECK (DRPC_JsonGet ("{\"a\":\"abcdef\"}", 14, "a", out, 4) && !strcmp (out, "abc"), "value cut to buffer");

	// messages
	memset (&a, 0, sizeof(a));
	a.details = "Deathmatch: The \"Edge\" (q2dm1)";
	a.state = "In a server";
	a.start = 1765000000;
	a.party_id = "q2m1-0000abcd";
	a.party_size = 3;
	a.party_max = 8;
	a.join_secret = "q2m1:203.0.113.5:27910";
	n = DRPC_SetActivity (out, sizeof(out), 77, &a, 5);
	CHECK (n > 0 && strstr (out, "\"pid\":77") && strstr (out, "The \\\"Edge\\\"")
		&& strstr (out, "\"size\":[3,8]") && strstr (out, "\"join\":\"q2m1:203.0.113.5:27910\"")
		&& strstr (out, "\"start\":1765000000") && strstr (out, "\"nonce\":\"5\""), out);
	CHECK (DRPC_JsonGet (out, n, "args.activity.party.id", addr, sizeof(addr)) && !strcmp (addr, "q2m1-0000abcd"), "activity parses back");
	n = DRPC_SetActivity (out, sizeof(out), 77, NULL, 6);
	CHECK (n > 0 && !strstr (out, "activity"), "clear activity");
	CHECK (DRPC_SetActivity (out, 40, 77, &a, 5) == -1, "activity overflow");
	DRPC_ReplyJoinRequest (out, sizeof(out), "4242", 1, 9);
	CHECK (strstr (out, "SEND_ACTIVITY_JOIN_INVITE") && strstr (out, "\"user_id\":\"4242\""), out);
	DRPC_ReplyJoinRequest (out, sizeof(out), "4242", 0, 9);
	CHECK (strstr (out, "CLOSE_ACTIVITY_REQUEST") != NULL, out);
	DRPC_Subscribe (out, sizeof(out), "ACTIVITY_JOIN", 1, 1);
	CHECK (!strcmp (out, "{\"cmd\":\"SUBSCRIBE\",\"evt\":\"ACTIVITY_JOIN\",\"args\":{},\"nonce\":\"1\"}"), out);
	a.details = "\x80\xe4odd\x01";		// Quake's coloured font, a control character
	a.party_id = NULL;
	a.join_secret = NULL;
	DRPC_SetActivity (out, sizeof(out), 1, &a, 1);
	CHECK (strstr (out, "\"details\":\" dodd \"") && !strstr (out, "party") && !strstr (out, "secrets"), out);

	// secrets
	CHECK (DRPC_MakeSecret (out, sizeof(out), "203.0.113.5:27910") && !strcmp (out, "q2m1:203.0.113.5:27910"), "make secret");
	CHECK (DRPC_ParseSecret ("q2m1:play.example.org:27910", addr, sizeof(addr)) && !strcmp (addr, "play.example.org:27910"), "host name secret");
	CHECK (!DRPC_ParseSecret ("q2m1:1.2.3.4:27910;quit", addr, sizeof(addr)), "command injection refused");
	CHECK (!DRPC_ParseSecret ("q2m1:1.2.3.4 +exec x:1", addr, sizeof(addr)), "spaces refused");
	CHECK (!DRPC_ParseSecret ("q2m1:1.2.3.4:0", addr, sizeof(addr)), "port 0 refused");
	CHECK (!DRPC_ParseSecret ("q2m1:1.2.3.4:70000", addr, sizeof(addr)), "port too big refused");
	CHECK (!DRPC_ParseSecret ("q2m1:1.2.3.4", addr, sizeof(addr)), "no port refused");
	CHECK (!DRPC_ParseSecret ("other:1.2.3.4:27910", addr, sizeof(addr)), "foreign secret refused");
	CHECK (!DRPC_ParseSecret ("q2m1:-x:27910", addr, sizeof(addr)), "leading dash refused");
	CHECK (!DRPC_MakeSecret (out, sizeof(out), "loopback"), "no port, no secret");

	// addresses
	CHECK (DRPC_IsPrivateAddress ("192.168.1.5:27910"), "192.168 private");
	CHECK (DRPC_IsPrivateAddress ("10.0.0.1:27910"), "10/8 private");
	CHECK (DRPC_IsPrivateAddress ("172.20.1.1"), "172.16/12 private");
	CHECK (DRPC_IsPrivateAddress ("127.0.0.1:27910"), "loopback private");
	CHECK (DRPC_IsPrivateAddress ("localhost:27910"), "localhost private");
	CHECK (DRPC_IsPrivateAddress ("100.64.0.1:27910"), "CGNAT private");
	CHECK (!DRPC_IsPrivateAddress ("172.32.0.1:27910"), "172.32 public");
	CHECK (!DRPC_IsPrivateAddress ("203.0.113.5:27910"), "public address");
	CHECK (!DRPC_IsPrivateAddress ("10.example.org:27910"), "host name is public");
}

/*
==============================================================================

AGAINST THE MOCK

==============================================================================
*/

static const char	*mocklog;

// steps the client for up to ms of fake time (10 ms a step, with a real
// pause so the mock can answer) until the mock's log has n lines holding s
static int CountInLog (const char *s)
{
	FILE	*f = fopen (mocklog, "r");
	char	line[8192];
	int		n = 0;

	if (!f)
		return 0;
	while (fgets (line, sizeof(line), f))
		if (strstr (line, s))
			n++;
	fclose (f);
	return n;
}

static int Step (int ms, const char *s, int n)
{
	int		t;

	for (t = 0 ; t <= ms ; t += 10)
	{
		CL_Discord_Frame ();
		if (s && CountInLog (s) >= n)
			return 1;
		fake_ms += 10;
		usleep (2000);
	}
	return s ? 0 : 1;
}

// the last SET_ACTIVITY the mock saw
static void LastActivity (char *out, int size)
{
	FILE	*f = fopen (mocklog, "r");
	char	line[8192];

	out[0] = 0;
	if (!f)
		return;
	while (fgets (line, sizeof(line), f))
		if (strstr (line, "SET_ACTIVITY"))
		{
			strncpy (out, line, size - 1);
			out[size - 1] = 0;
		}
	fclose (f);
}

static void SetMap (char *title, char *bsp, char *maxclients, int players)
{
	int		i;

	memset (cl.configstrings, 0, sizeof(cl.configstrings));
	strcpy (cl.configstrings[CS_NAME], title);
	strcpy (cl.configstrings[CS_MODELS+1], bsp);
	strcpy (cl.configstrings[CS_MAXCLIENTS], maxclients);
	for (i = 0 ; i < players ; i++)
		strcpy (cl.configstrings[CS_PLAYERSKINS+i], "player\\male/grunt");
}

static void TestClient (const char *mockdir, const char *scratch)
{
	char	act[8192], path[600];
	int		before;
	struct stat	st;

	printf ("client against the mock\n");

	// Discord isn't running: no socket anywhere it looks
	setenv ("XDG_RUNTIME_DIR", scratch, 1);
	setenv ("TMPDIR", scratch, 1);
	unsetenv ("TMP");
	unsetenv ("TEMP");
	setenv ("XDG_DATA_HOME", scratch, 1);

	CL_Discord_Init ();
	Set ("cl_discord_appid", "123456789012345678");
	Set ("cl_discord", "1");
	cls.state = ca_disconnected;
	prints = 0;
	Step (60000, NULL, 0);
	CHECK (prints == 0, "silent while Discord is away");

	// Discord starts: found within the backoff (at most 2 min)
	setenv ("XDG_RUNTIME_DIR", mockdir, 1);
	CHECK (Step (130000, "\"client_id\":\"123456789012345678\"", 1), "handshake after Discord starts");
	CHECK (Step (2000, "In the menus", 1), "menu presence");
	CHECK (CountInLog ("SUBSCRIBE") == 0, "no join subscription with cl_discord 1");

	// single player
	cls.state = ca_active;
	server_state = 2;
	Set ("skill", "2");
	SetMap ("Outer Base", "maps/base1.bsp", "1", 1);
	CHECK (Step (6000, "Single player: Outer Base (base1)", 1), "single-player presence");
	LastActivity (act, sizeof(act));
	CHECK (strstr (act, "\"state\":\"Hard\"") && !strstr (act, "party"), act);

	// rate limit: two changes 1 s apart, the second waits for 5 s
	SetMap ("The Edge", "maps/q2dm1.bsp", "1", 1);
	Step (100, NULL, 0);
	SetMap ("Outer Base", "maps/base1.bsp", "1", 1);
	before = CountInLog ("SET_ACTIVITY");
	Step (1000, NULL, 0);
	CHECK (CountInLog ("SET_ACTIVITY") == before, "rate limited");
	CHECK (Step (6000, "SET_ACTIVITY", before + 1), "sent once the limit allows");

	// a remote server on a LAN: party, no Join
	server_state = 0;
	strcpy (remote, "192.168.1.20:27910");
	cbuf[0] = 0;
	Set ("cl_discord", "2");
	SetMap ("The Edge", "maps/q2dm1.bsp", "8", 3);
	CHECK (Step (6000, "Multiplayer: The Edge (q2dm1)", 1), "multiplayer presence");
	LastActivity (act, sizeof(act));
	CHECK (strstr (act, "\"size\":[3,8]") && !strstr (act, "secrets"), act);
	snprintf (path, sizeof(path), "%s/applications/discord-123456789012345678.desktop", scratch);
	CHECK (stat (path, &st) == 0, "launch command registered with cl_discord 2");

	// a public server: Join.  Subscribing (above) started the mock's
	// script: a ping, a good and a bad Join, and an Ask to Join request
	strcpy (remote, "203.0.113.5:27910");
	CHECK (Step (6000, "q2m1:203.0.113.5:27910", 1), "join secret for a public server");
	CHECK (Step (3000, "4 {\"ping\": 1}", 1), "ping answered");
	CHECK (!strcmp (cbuf, "connect 198.51.100.7:27911\n"), cbuf);

	// the request: accept closes the connection (mock), then reconnect
	Step (500, NULL, 0);
	Run ("discord_accept");
	CHECK (Step (2000, "\"user_id\":\"4242\"", 1), "request accepted");
	before = CountInLog ("SET_ACTIVITY");
	CHECK (Step (130000, "\"client_id\"", 2), "reconnected after Discord closed");
	CHECK (Step (6000, "SET_ACTIVITY", before + 1), "presence sent again");

	// hosting without cl_discord_address: no Join
	server_state = 2;
	strcpy (remote, "loopback");
	Set ("deathmatch", "1");
	SetMap ("The Edge", "maps/q2dm1.bsp", "8", 1);
	CHECK (Step (6000, "Deathmatch: The Edge (q2dm1)", 1), "hosting presence");
	LastActivity (act, sizeof(act));
	CHECK (strstr (act, "\"state\":\"Hosting\"") && !strstr (act, "secrets"), act);
	Set ("cl_discord_address", "203.0.113.9");
	SetMap ("The Edge", "maps/q2dm1.bsp", "8", 2);
	CHECK (Step (6000, "q2m1:203.0.113.9:27910", 1), "hosting with cl_discord_address");

	// mode 3: a "Join game" button with the invite link instead of a secret
	server_state = 0;
	strcpy (remote, "203.0.113.5:27910");
	Set ("cl_discord", "3");
	SetMap ("The Edge", "maps/q2dm1.bsp", "8", 4);
	CHECK (Step (6000, "\"buttons\":[{\"label\":\"Join game\",\"url\":\"" INVITE_PAGE "join/#203.0.113.5:27910\"}", 1), "join button");
	LastActivity (act, sizeof(act));
	CHECK (!strstr (act, "secrets") && strstr (act, "Get Q2 Modern"), act);
	CHECK (stat (path, &st) != 0, "no Discord launch command in mode 3");

	// off: presence cleared, launch command removed, nothing more sent
	Set ("cl_discord", "0");
	Step (100, NULL, 0);
	LastActivity (act, sizeof(act));
	CHECK (!strstr (act, "activity"), "presence cleared when turned off");
	CHECK (stat (path, &st) != 0, "launch command removed");
	before = CountInLog ("");
	Step (30000, NULL, 0);
	CHECK (CountInLog ("") == before, "nothing sent while off");
}

/*
==============================================================================

INVITE LINKS AND GAME DATA (cl_links.c, sdl/links_sdl.c, sdl/gamedata.c)

==============================================================================
*/

int  Sys_IsLink (const char *arg);
int  Sys_LinkAddress (const char *link, char *out, int size);
int  Sys_FirstInstance (void);
int  Sys_PassLink (const char *address);
int  Sys_TakePassedLink (char *out, int size);
int  Sys_RegisterLinks (int on);
int  Sys_FindGameData (int may_ask, char *out, int size);
int  Sys_IsGameDataDir (const char *dir);
void Sys_ForgetGameData (void);

static void MakePak (const char *dir, int good)
{
	char	path[1200];
	FILE	*f;
	int		i;

	snprintf (path, sizeof(path), "mkdir -p '%s/baseq2'", dir);
	if (system (path))
		return;
	snprintf (path, sizeof(path), "%s/baseq2/pak0.pak", dir);
	f = fopen (path, "wb");
	fwrite (good ? "PACK" : "JUNK", 1, 4, f);
	for (i = 0 ; i < 1100000 ; i++)
		fputc (0, f);
	fclose (f);
}

static void TestLinks (const char *scratch)
{
	char	out[300], path[1200], game[1100];
	int		fd2;
	FILE	*f;
	struct stat	st;

	printf ("invite links\n");
	snprintf (game, sizeof(game), "%s/game", scratch);
	snprintf (path, sizeof(path), "mkdir -p '%s'", game);
	CHECK (system (path) == 0, "scratch game folder");
	CHECK (chdir (game) == 0, "into the game folder");

	CHECK (Sys_IsLink ("q2modern://connect/1.2.3.4:27910") && Sys_IsLink ("Q2MODERN:x"), "is a link");
	CHECK (!Sys_IsLink ("+connect") && !Sys_IsLink ("q2modernx://"), "not a link");
	CHECK (Sys_LinkAddress ("q2modern://connect/203.0.113.5:27910/", out, sizeof(out)) && !strcmp (out, "203.0.113.5:27910"), out);
	CHECK (Sys_LinkAddress ("q2modern:connect/play.example.org%3A27911", out, sizeof(out)) && !strcmp (out, "play.example.org:27911"), out);
	CHECK (Sys_LinkAddress ("q2modern://203.0.113.5:27910?x=1", out, sizeof(out)) && !strcmp (out, "203.0.113.5:27910"), out);
	CHECK (!Sys_LinkAddress ("q2modern://connect/1.2.3.4:27910;quit", out, sizeof(out)), "command in a link refused");
	CHECK (!Sys_LinkAddress ("q2modern://connect/1.2.3.4%20+exec%20x:1", out, sizeof(out)), "escaped space refused");
	CHECK (!Sys_LinkAddress ("q2modern://connect/", out, sizeof(out)), "empty link refused");

	// one copy at a time; a second one passes its link on
	CHECK (Sys_FirstInstance () == 1, "first copy");
	fd2 = Sys_FirstInstance ();
	CHECK (fd2 == 0, "second copy sees the first");
	CHECK (Sys_PassLink ("203.0.113.5:27910"), "link passed");
	CHECK (Sys_TakePassedLink (out, sizeof(out)) && !strcmp (out, "203.0.113.5:27910"), "link taken");
	CHECK (!Sys_TakePassedLink (out, sizeof(out)), "taken once");
	f = fopen ("pending-connect.txt", "w");
	fputs ("1.2.3.4:27910\nquit\n", f);
	fclose (f);
	CHECK (Sys_TakePassedLink (out, sizeof(out)) && !strcmp (out, "1.2.3.4:27910"), "only the address line");
	f = fopen ("pending-connect.txt", "w");
	fputs ("1.2.3.4:27910;quit\n", f);
	fclose (f);
	CHECK (!Sys_TakePassedLink (out, sizeof(out)), "a bad passed link refused");

	// the running game picks a passed link up
	CL_Links_Init ();
	cbuf[0] = 0;
	Sys_PassLink ("198.51.100.7:27911");
	fake_ms += 1000;
	CL_Links_Frame ();
	CHECK (!strcmp (cbuf, "connect 198.51.100.7:27911\n"), cbuf);
	snprintf (path, sizeof(path), "%s/applications/q2modern.desktop", scratch);
	CHECK (stat (path, &st) == 0, "q2modern links registered (cl_links 1)");
	Set ("cl_links", "0");
	CL_Links_Frame ();
	CHECK (stat (path, &st) != 0, "q2modern links removed (cl_links 0)");

	// invite
	cls.state = ca_active;
	server_state = 0;
	SetMap ("The Edge", "maps/q2dm1.bsp", "8", 3);
	strcpy (remote, "203.0.113.5:27910");
	clipboard[0] = 0;
	Run ("invite");
	CHECK (!strcmp (clipboard, INVITE_PAGE "join/#203.0.113.5:27910"), clipboard);
	strcpy (remote, "192.168.1.20:27910");
	clipboard[0] = 0;
	Run ("invite");
	CHECK (!clipboard[0], "no invite to a LAN server");
	server_state = 2;		// hosting
	Set ("cl_discord_address", "");
	pm_state = PM_OPEN;
	strcpy (pm_ext, "198.51.100.40");
	Run ("invite");
	CHECK (!strcmp (clipboard, INVITE_PAGE "join/#198.51.100.40:27910"), clipboard);
	pm_state = PM_NOROUTER;
	clipboard[0] = 0;
	Run ("invite");
	CHECK (!clipboard[0], "no invite when the router didn't open the port");
	pm_state = PM_IDLE;
	server_state = 0;

	printf ("game data\n");
	// a Steam library in libraryfolders.vdf, and a fake game in it
	setenv ("HOME", scratch, 1);
	snprintf (path, sizeof(path), "mkdir -p '%s/.local/share/Steam/steamapps'", scratch);
	CHECK (system (path) == 0, "fake Steam");
	snprintf (path, sizeof(path), "%s/.local/share/Steam/steamapps/libraryfolders.vdf", scratch);
	f = fopen (path, "w");
	fprintf (f, "\"libraryfolders\"\n{\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"%s/My Library\"\n\t}\n}\n", scratch);
	fclose (f);
	snprintf (path, sizeof(path), "%s/My Library/steamapps/common/Quake 2", scratch);
	MakePak (path, 0);
	CHECK (!Sys_IsGameDataDir (path), "not a pak file");
	CHECK (Sys_FindGameData (0, out, sizeof(out)) == 0 && !out[0], "nothing found, nothing asked");
	MakePak (path, 1);
	CHECK (Sys_IsGameDataDir (path), "a pak file");
	CHECK (Sys_FindGameData (1, out, sizeof(out)) == 1 && !strcmp (out, path), "found in a Steam library (with spaces)");
	f = fopen ("gamedata.txt", "r");
	CHECK (f != NULL, "remembered");
	if (f)
		fclose (f);
	// remembered: found even when Steam's list is gone
	snprintf (game, sizeof(game), "%s/.local/share/Steam/steamapps/libraryfolders.vdf", scratch);
	remove (game);
	CHECK (Sys_FindGameData (0, out, sizeof(out)) == 1 && !strcmp (out, path), "the remembered folder");
	Sys_ForgetGameData ();
	CHECK (Sys_FindGameData (0, out, sizeof(out)) == 0, "forgotten");
	// data right here: nothing to do
	MakePak (".", 1);
	CHECK (Sys_FindGameData (1, out, sizeof(out)) == 1 && !out[0], "game data here");
}

int main (int argc, char **argv)
{
	if (argc != 4)
	{
		printf ("usage: test_discord <mock dir> <mock log> <scratch dir>\n");
		return 2;
	}
	mocklog = argv[2];
	viddef.width = 640;
	viddef.height = 480;

	TestUnits ();
	TestClient (argv[1], argv[3]);
	TestLinks (argv[3]);

	printf ("%d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
