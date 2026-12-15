/*
harness.c -- runs qcommon/net_portmap.c outside the engine against
mock_router.py.  Usage: harness <scenario-name> <expected-state> [hold-ms]
Built and run by run.sh.  GPL v2 or later, like the rest of the engine.
*/
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include "../../qcommon/qcommon.h"

/* ------------------------------------------------ engine stubs */
#define MAXCV 16
static cvar_t	cvars[MAXCV];
static int		ncvars;

cvar_t *Cvar_Get (char *name, char *value, int flags)
{
	int i;
	const char *env;
	for (i = 0 ; i < ncvars ; i++)
		if (!strcmp (cvars[i].name, name))
			return &cvars[i];
	env = getenv (name);
	cvars[ncvars].name = strdup (name);
	cvars[ncvars].string = strdup (env ? env : value);
	cvars[ncvars].value = atof (cvars[ncvars].string);
	return &cvars[ncvars++];
}
void Cmd_AddCommand (char *name, xcommand_t f) { }
int Cmd_Argc (void) { return 1; }
char *Cmd_Argv (int i) { return ""; }
void Com_Printf (char *fmt, ...)
{
	va_list ap;
	va_start (ap, fmt);
	printf ("  | ");
	vprintf (fmt, ap);
	va_end (ap);
}
void Com_Error (int code, char *fmt, ...) { exit (2); }
void Sys_Error (char *fmt, ...) { exit (2); }

/* ------------------------------------------------ test */
static const char *names[] = { "IDLE", "OFF", "WORKING", "OPEN", "DIRECT",
	"DOUBLENAT", "NOROUTER", "REFUSED", "CONFLICT" };

static pmstate_t wait_result (int ms)
{
	pmstate_t	state;
	int			port;
	for ( ; ms > 0 ; ms -= 20)
	{
		NET_PortMap_Frame ();
		NET_PortMap_Status (&state, &port, NULL, NULL, 0, NULL);
		if (state != PM_WORKING && state != PM_IDLE)
			return state;
		usleep (20000);
	}
	return PM_WORKING;
}

int main (int argc, char **argv)
{
	pmstate_t	state;
	const char	*expect = argc > 2 ? argv[2] : "OPEN";
	char		ext[48], lan[48];
	int			port;

	setvbuf (stdout, NULL, _IONBF, 0);
	NET_PortMap_Init ();
	NET_PortMap_Open (27910);
	state = wait_result (10000);
	NET_PortMap_Status (&state, &port, ext, lan, sizeof(ext), NULL);
	printf ("  scenario %-14s -> %-9s ext=%s lan=%s\n", argv[1], names[state], ext, lan);
	if (strcmp (names[state], expect))
	{
		printf ("FAIL: expected %s\n", expect);
		return 1;
	}
	if (argc > 3)
		usleep (atoi (argv[3]) * 1000);	/* stay up so the lease is renewed */
	NET_PortMap_Close ();
	usleep (500000);		/* worker removes the mapping */
	NET_PortMap_Shutdown ();
	return 0;
}
