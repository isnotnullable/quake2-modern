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

MOD INSTALLER

Installs mods from the list in modlist.txt (next to the executable; the
source is mods/modlist.txt).  Each file is downloaded from the mod's own
site, or its backup mirror when that fails, and is used only if its
SHA-256 matches the list: a mod's game library is code from the internet,
and the checksums keep it to the exact files that were reviewed.  Zip
archives are unpacked with miniz; nothing is written outside the mod's own
game folder, and old self-extracting installers are never run.  What was
written is recorded in <game>/q2m-installed.txt, so "remove" deletes only
that.

The download runs on a worker thread; the menus read the progress.
=======================================================================
*/

#include "client.h"
#include "../third_party/miniz/miniz.h"

#define MODLIST_NAME	"modlist.txt"
#define RECORD_NAME		"q2m-installed.txt"
#define TEMP_NAME		"q2m-download.tmp"

/*
=======================================================================

SHA-256 (FIPS 180-4)

=======================================================================
*/
typedef struct
{
	unsigned int	h[8];
	unsigned char	block[64];
	unsigned int	used;
	unsigned long long	total;
} sha256_t;

static const unsigned int sha_k[64] =
{
	0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
	0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
	0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
	0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
	0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
	0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
	0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
	0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

#define ROR(x,n)	(((x) >> (n)) | ((x) << (32 - (n))))

static void Sha256_Block (sha256_t *s, const unsigned char *p)
{
	unsigned int w[64], a, b, c, d, e, f, g, h, t1, t2;
	int i;

	for (i = 0; i < 16; i++)
		w[i] = (p[i*4] << 24) | (p[i*4+1] << 16) | (p[i*4+2] << 8) | p[i*4+3];
	for (i = 16; i < 64; i++)
		w[i] = w[i-16] + (ROR(w[i-15],7) ^ ROR(w[i-15],18) ^ (w[i-15] >> 3))
			+ w[i-7] + (ROR(w[i-2],17) ^ ROR(w[i-2],19) ^ (w[i-2] >> 10));

	a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3];
	e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
	for (i = 0; i < 64; i++)
	{
		t1 = h + (ROR(e,6) ^ ROR(e,11) ^ ROR(e,25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
		t2 = (ROR(a,2) ^ ROR(a,13) ^ ROR(a,22)) + ((a & b) ^ (a & c) ^ (b & c));
		h = g; g = f; f = e; e = d + t1;
		d = c; c = b; b = a; a = t1 + t2;
	}
	s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
	s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void Sha256_Init (sha256_t *s)
{
	static const unsigned int h0[8] =
		{ 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };

	memcpy (s->h, h0, sizeof(h0));
	s->used = 0;
	s->total = 0;
}

static void Sha256_Update (sha256_t *s, const unsigned char *p, size_t n)
{
	s->total += n;
	while (n)
	{
		size_t take = 64 - s->used;

		if (take > n)
			take = n;
		memcpy (s->block + s->used, p, take);
		s->used += (unsigned)take;
		p += take;
		n -= take;
		if (s->used == 64)
		{
			Sha256_Block (s, s->block);
			s->used = 0;
		}
	}
}

static void Sha256_Hex (sha256_t *s, char out[65])
{
	unsigned long long bits = s->total * 8;
	unsigned char pad = 0x80, zero = 0, len[8];
	int i;

	Sha256_Update (s, &pad, 1);
	while (s->used != 56)
		Sha256_Update (s, &zero, 1);
	for (i = 0; i < 8; i++)
		len[i] = (unsigned char)(bits >> (56 - i * 8));
	Sha256_Update (s, len, 8);
	for (i = 0; i < 8; i++)
		sprintf (out + i * 8, "%08x", s->h[i]);
}

static qboolean Sha256_File (const char *path, char out[65])
{
	sha256_t		s;
	unsigned char	buf[16384];
	size_t			n;
	FILE			*f = fopen (path, "rb");

	if (!f)
		return false;
	Sha256_Init (&s);
	while ((n = fread (buf, 1, sizeof(buf), f)) > 0)
		Sha256_Update (&s, buf, n);
	fclose (f);
	Sha256_Hex (&s, out);
	return true;
}

/*
=======================================================================

THE MOD LIST

  mod <id>
  {
      name "Rocket Arena 2"
      game arena                  // its game folder
      about "One line on what it is"
      licence "freeware"
      needs xatrix                // an expansion's folder, optional
      depends <id>                // another mod in the list, optional
      data pak0.pak               // a file that must already be in its folder
                                  // (one you get elsewhere), optional
      builtin 1                   // its game library comes with this build;
                                  // files, if any, are its data to download
      file
      {
          url "https://..."       // tried in order
          mirror "https://..."    // after every url failed
          sha256 <64 hex digits>
          size <bytes>
          type zip                // zip: unpacked; file: kept as is
          root "arena/"           // zip: the part of the archive that is the
                                  // game folder; the rest is skipped
          dest "pak0.pak"         // file: its name in the game folder
      }
  }
=======================================================================
*/

typedef struct
{
	char	urls[4][256];
	int		numurls;
	char	mirror[256];
	char	sha256[65];
	int		size;
	qboolean zip;
	char	root[MAX_QPATH];
	char	dest[MAX_QPATH];
} modfile_t;

typedef struct
{
	char		id[32];
	char		name[64];
	char		game[MAX_QPATH];
	char		about[128];
	char		licence[64];
	char		needs[32];
	char		depends[32];
	qboolean	builtin;
	char		data[MAX_QPATH];
	modfile_t	files[4];
	int			numfiles;
} moddef_t;

#define MAX_MODS	32
static moddef_t	mods[MAX_MODS];
static int		num_mods;
static qboolean	mods_loaded;

static qboolean Mods_ValidGameDir (const char *dir)
{
	const char *p;

	if (!dir[0] || strlen (dir) >= MAX_QPATH - 1 || !Q_stricmp ((char *)dir, BASEDIRNAME))
		return false;
	for (p = dir; *p; p++)
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-'))
			return false;
	return true;
}

static void Mods_Copy (char *dest, const char *src, int size)
{
	strncpy (dest, src, size - 1);
	dest[size - 1] = 0;
}

static void Mods_Load (void)
{
	char		path[MAX_OSPATH], *buf, *data, *tok;
	FILE		*f;
	int			len;
	moddef_t	*m;
	modfile_t	*mf;

	mods_loaded = true;
	num_mods = 0;

	Com_sprintf (path, sizeof(path), "%s/%s", Cvar_VariableString ("basedir"), MODLIST_NAME);
	f = fopen (path, "rb");
	if (!f)
		return;
	fseek (f, 0, SEEK_END);
	len = ftell (f);
	fseek (f, 0, SEEK_SET);
	buf = Z_Malloc (len + 1);
	len = (int)fread (buf, 1, len, f);
	buf[len] = 0;
	fclose (f);

	data = buf;
	while (1)
	{
		tok = COM_Parse (&data);
		if (!data)
			break;
		if (strcmp (tok, "mod") || num_mods >= MAX_MODS)
			break;
		m = &mods[num_mods];
		memset (m, 0, sizeof(*m));
		Mods_Copy (m->id, COM_Parse (&data), sizeof(m->id));
		if (strcmp (COM_Parse (&data), "{"))
			break;
		while (data)
		{
			tok = COM_Parse (&data);
			if (!data || !strcmp (tok, "}"))
				break;
			if (!strcmp (tok, "file"))
			{
				if (strcmp (COM_Parse (&data), "{"))
					break;
				mf = m->numfiles < 4 ? &m->files[m->numfiles++] : &m->files[3];
				memset (mf, 0, sizeof(*mf));
				mf->zip = true;
				while (data)
				{
					tok = COM_Parse (&data);
					if (!data || !strcmp (tok, "}"))
						break;
					if (!strcmp (tok, "url"))
					{
						tok = COM_Parse (&data);
						if (mf->numurls < 4)
							Mods_Copy (mf->urls[mf->numurls++], tok, 256);
					}
					else if (!strcmp (tok, "mirror"))
						Mods_Copy (mf->mirror, COM_Parse (&data), sizeof(mf->mirror));
					else if (!strcmp (tok, "sha256"))
						Mods_Copy (mf->sha256, COM_Parse (&data), sizeof(mf->sha256));
					else if (!strcmp (tok, "size"))
						mf->size = atoi (COM_Parse (&data));
					else if (!strcmp (tok, "type"))
						mf->zip = !strcmp (COM_Parse (&data), "zip");
					else if (!strcmp (tok, "root"))
						Mods_Copy (mf->root, COM_Parse (&data), sizeof(mf->root));
					else if (!strcmp (tok, "dest"))
						Mods_Copy (mf->dest, COM_Parse (&data), sizeof(mf->dest));
					else
						COM_Parse (&data);	// unknown key: skip its value
				}
			}
			else if (!strcmp (tok, "name"))
				Mods_Copy (m->name, COM_Parse (&data), sizeof(m->name));
			else if (!strcmp (tok, "game"))
				Mods_Copy (m->game, COM_Parse (&data), sizeof(m->game));
			else if (!strcmp (tok, "about"))
				Mods_Copy (m->about, COM_Parse (&data), sizeof(m->about));
			else if (!strcmp (tok, "licence"))
				Mods_Copy (m->licence, COM_Parse (&data), sizeof(m->licence));
			else if (!strcmp (tok, "needs"))
				Mods_Copy (m->needs, COM_Parse (&data), sizeof(m->needs));
			else if (!strcmp (tok, "depends"))
				Mods_Copy (m->depends, COM_Parse (&data), sizeof(m->depends));
			else if (!strcmp (tok, "data"))
				Mods_Copy (m->data, COM_Parse (&data), sizeof(m->data));
			else if (!strcmp (tok, "builtin"))
				m->builtin = atoi (COM_Parse (&data));
			else
				COM_Parse (&data);
		}
		if (m->id[0] && m->name[0] && Mods_ValidGameDir (m->game))
			num_mods++;
	}
	Z_Free (buf);
}

int CL_Mods_Count (void)
{
	if (!mods_loaded)
		Mods_Load ();
	return num_mods;
}

static moddef_t *Mods_Find (const char *id)
{
	int i;

	for (i = 0; i < num_mods; i++)
		if (!Q_stricmp (mods[i].id, (char *)id))
			return &mods[i];
	return NULL;
}

/*
=======================================================================

STATE

=======================================================================
*/

static qboolean Mods_FileExists (const char *path)
{
	FILE *f = fopen (path, "rb");

	if (!f)
		return false;
	fclose (f);
	return true;
}

// a built-in mod with nothing to download (its data, if any, is already
// in its folder)
static qboolean Mods_NoDownload (moddef_t *m)
{
	return m->builtin && !m->numfiles;
}

static qboolean Mods_Installed (moddef_t *m)
{
	char path[MAX_OSPATH];

	if (Mods_NoDownload (m))
		Com_sprintf (path, sizeof(path), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, Sys_GameLibraryName ());
	else
		Com_sprintf (path, sizeof(path), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, RECORD_NAME);
	return Mods_FileExists (path);
}

// the file a mod needs from elsewhere (data), when it names one
static qboolean Mods_HaveData (moddef_t *m)
{
	char path[MAX_OSPATH];

	if (!m->data[0])
		return true;
	if (strstr (m->data, "..") || strchr (m->data, '/') || strchr (m->data, '\\') || strchr (m->data, ':'))
		return false;
	Com_sprintf (path, sizeof(path), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, m->data);
	return Mods_FileExists (path);
}

// an expansion pack is there when its folder has its pak0.pak
static qboolean Mods_HaveExpansion (const char *dir)
{
	char path[MAX_OSPATH];

	if (!dir[0])
		return true;
	Com_sprintf (path, sizeof(path), "%s/%s/pak0.pak", Cvar_VariableString ("basedir"), dir);
	return Mods_FileExists (path);
}

static const char *Mods_ExpansionName (const char *dir)
{
	if (!Q_stricmp ((char *)dir, "xatrix"))
		return "The Reckoning";
	if (!Q_stricmp ((char *)dir, "rogue"))
		return "Ground Zero";
	return dir;
}

/*
=======================================================================

THE WORKER

=======================================================================
*/
typedef struct
{
	moddef_t		*mod;
	volatile int	file;			// file number being fetched
	volatile int	received;		// bytes of it
	volatile int	cancel;
	volatile int	done;			// 1 when the thread has finished
	qboolean		ok;
	char			message[256];	// what happened (or is happening)
	char			gamedir[MAX_OSPATH];
	void			*thread;
} modjob_t;

static modjob_t	job;
static qboolean	job_running;

// a zip entry's name inside the game folder, or false to skip it
static qboolean Mods_SafeName (const char *entry, const char *root, char *out, int size)
{
	const char	*p, *rel;
	int			rootlen = strlen (root);

	if (rootlen && Q_strncasecmp ((char *)entry, (char *)root, rootlen))
		return false;
	rel = entry + rootlen;
	if (!*rel || rel[strlen (rel) - 1] == '/' || rel[strlen (rel) - 1] == '\\')
		return false;	// a folder
	if (rel[0] == '/' || rel[0] == '\\' || strchr (rel, ':'))
		return false;
	for (p = rel; *p; p++)
		if (p[0] == '.' && p[1] == '.')
			return false;
	// never replace the installer's own record
	if (!Q_stricmp ((char *)rel, RECORD_NAME))
		return false;
	Mods_Copy (out, rel, size);
	for (p = out; *p; p++)
		if (*p == '\\')
			*(char *)p = '/';
	return true;
}

static int Mods_Worker (void *arg)
{
	moddef_t	*m = job.mod;
	char		gamedir[MAX_OSPATH], tmp[MAX_OSPATH], target[MAX_OSPATH], rel[MAX_QPATH];
	char		hash[65], err[128];
	FILE		*record = NULL;
	int			i, u, n;
	qboolean	got;

	Mods_Copy (gamedir, job.gamedir, sizeof(gamedir));
	Com_sprintf (tmp, sizeof(tmp), "%s/%s", gamedir, TEMP_NAME);
	FS_CreatePath (tmp);

	for (i = 0; i < m->numfiles && !job.cancel; i++)
	{
		modfile_t *mf = &m->files[i];

		job.file = i;
		got = false;
		err[0] = 0;
		for (u = 0; u <= mf->numurls && !got && !job.cancel; u++)
		{
			const char *url = u < mf->numurls ? mf->urls[u] : mf->mirror;

			if (!url[0])
				continue;
			Com_sprintf (job.message, sizeof(job.message), "downloading %s", url);
			if (!Sys_HttpDownload (url, tmp, &job.received, &job.cancel, err, sizeof(err)))
				continue;
			if (!Sha256_File (tmp, hash) || Q_stricmp (hash, mf->sha256))
			{
				Com_sprintf (err, sizeof(err), "%s is not the reviewed file (checksum differs)", url);
				continue;
			}
			got = true;
		}
		if (!got)
		{
			Com_sprintf (job.message, sizeof(job.message), "failed: %s", err[0] ? err : "no link");
			goto fail;
		}

		if (!record)
		{
			Com_sprintf (target, sizeof(target), "%s/%s", gamedir, RECORD_NAME);
			record = fopen (target, "a");
			if (!record)
			{
				Com_sprintf (job.message, sizeof(job.message), "failed: can't write in %s", gamedir);
				goto fail;
			}
		}

		if (!mf->zip)
		{
			if (!Mods_SafeName (mf->dest, "", rel, sizeof(rel)))
			{
				Com_sprintf (job.message, sizeof(job.message), "failed: bad file name in the list");
				goto fail;
			}
			Com_sprintf (target, sizeof(target), "%s/%s", gamedir, rel);
			FS_CreatePath (target);
			remove (target);
			if (rename (tmp, target))
			{
				Com_sprintf (job.message, sizeof(job.message), "failed: can't write %s", rel);
				goto fail;
			}
			fprintf (record, "%s\n", rel);
			continue;
		}

		// unpack
		{
			mz_zip_archive	zip;
			mz_uint			e;

			memset (&zip, 0, sizeof(zip));
			if (!mz_zip_reader_init_file (&zip, tmp, 0))
			{
				Com_sprintf (job.message, sizeof(job.message), "failed: not a zip archive");
				goto fail;
			}
			n = 0;
			for (e = 0; e < mz_zip_reader_get_num_files (&zip) && !job.cancel; e++)
			{
				mz_zip_archive_file_stat st;

				if (!mz_zip_reader_file_stat (&zip, e, &st) || st.m_is_directory)
					continue;
				if (!Mods_SafeName (st.m_filename, mf->root, rel, sizeof(rel)))
					continue;
				Com_sprintf (target, sizeof(target), "%s/%s", gamedir, rel);
				FS_CreatePath (target);
				Com_sprintf (job.message, sizeof(job.message), "unpacking %s", rel);
				if (!mz_zip_reader_extract_to_file (&zip, e, target, 0))
				{
					mz_zip_reader_end (&zip);
					Com_sprintf (job.message, sizeof(job.message), "failed: can't unpack %s", rel);
					goto fail;
				}
				fprintf (record, "%s\n", rel);
				n++;
			}
			mz_zip_reader_end (&zip);
			remove (tmp);
			if (!n)
			{
				Com_sprintf (job.message, sizeof(job.message), "failed: nothing to unpack under \"%s\"", mf->root);
				goto fail;
			}
		}
	}
	if (job.cancel)
	{
		Com_sprintf (job.message, sizeof(job.message), "cancelled");
		goto fail;
	}

	fclose (record);
	Com_sprintf (job.message, sizeof(job.message), "%s is installed", m->name);
	job.ok = true;
	job.done = 1;
	return 0;

fail:
	// whatever was written stays listed in the record, so "remove" can take
	// it away; the record itself only marks the mod installed once complete
	if (record)
	{
		fprintf (record, "#incomplete\n");
		fclose (record);
	}
	remove (tmp);
	job.ok = false;
	job.done = 1;
	return 1;
}

/*
=================
CL_Mods_Frame

Every client frame: collects a finished worker.
=================
*/
void CL_Mods_Frame (void)
{
	if (!job_running || !job.done)
		return;
	Sys_WaitThread (job.thread);
	job.thread = NULL;
	job_running = false;
	Com_Printf ("%s\n", job.message);
}

/*
=======================================================================

WHAT THE MENUS ASK

=======================================================================
*/

const char *CL_Mods_Name (int i)
{
	return (i >= 0 && i < num_mods) ? mods[i].name : "";
}

const char *CL_Mods_Game (int i)
{
	return (i >= 0 && i < num_mods) ? mods[i].game : "";
}

const char *CL_Mods_About (int i)
{
	return (i >= 0 && i < num_mods) ? mods[i].about : "";
}

static qboolean Mods_Complete (moddef_t *m)
{
	char	path[MAX_OSPATH], line[MAX_QPATH + 16];
	FILE	*f;
	qboolean complete = true;

	if (Mods_NoDownload (m))
		return Mods_Installed (m) && Mods_HaveData (m);
	Com_sprintf (path, sizeof(path), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, RECORD_NAME);
	f = fopen (path, "r");
	if (!f)
		return false;
	while (fgets (line, sizeof(line), f))
		if (!strncmp (line, "#incomplete", 11))
			complete = false;
	fclose (f);
	return complete;
}

/*
=================
CL_Mods_Describe

A mod's status line for the menus.
=================
*/
void CL_Mods_Describe (int i, char *out, int size)
{
	moddef_t	*m;
	int			total = 0, f;

	if (i < 0 || i >= num_mods)
	{
		out[0] = 0;
		return;
	}
	m = &mods[i];

	if (job_running && job.mod == m)
	{
		if (!strncmp (job.message, "downloading", 11) && m->files[job.file].size > 0)
			Com_sprintf (out, size, "downloading: %i%%",
				(int)(100.0 * job.received / m->files[job.file].size));
		else
			Mods_Copy (out, job.message, size);
		return;
	}
	if (Mods_Complete (m))
	{
		Com_sprintf (out, size, Mods_NoDownload (m) ? "comes with this build" : "installed");
		return;
	}
	if (Mods_NoDownload (m) && Mods_Installed (m))
	{
		Com_sprintf (out, size, "needs %s in its %s folder", m->data, m->game);
		return;
	}
	if (Mods_Installed (m))
	{
		Com_sprintf (out, size, "install did not finish: remove, then install again");
		return;
	}
	if (m->needs[0] && !Mods_HaveExpansion (m->needs))
	{
		Com_sprintf (out, size, "needs %s", Mods_ExpansionName (m->needs));
		return;
	}
	for (f = 0; f < m->numfiles; f++)
		total += m->files[f].size;
	if (!m->numfiles || !m->files[0].sha256[0])
		Com_sprintf (out, size, "not available yet");
	else
		Com_sprintf (out, size, "%.1f MB download%s%s", total / 1048576.0,
			m->depends[0] ? ", with " : "", m->depends[0] ? m->depends : "");
}

qboolean CL_Mods_IsInstalled (int i)
{
	return i >= 0 && i < num_mods && Mods_Complete (&mods[i]);
}

qboolean CL_Mods_Busy (void)
{
	return job_running;
}

static qboolean Mods_StartJob (moddef_t *m, char *err, int errsize)
{
	if (job_running)
	{
		Com_sprintf (err, errsize, "another mod is installing");
		return false;
	}
	if (Mods_NoDownload (m))
	{
		Com_sprintf (err, errsize, "%s comes with this build", m->name);
		return false;
	}
	if (m->needs[0] && !Mods_HaveExpansion (m->needs))
	{
		Com_sprintf (err, errsize, "%s needs %s", m->name, Mods_ExpansionName (m->needs));
		return false;
	}
	if (!m->numfiles || !m->files[0].sha256[0])
	{
		Com_sprintf (err, errsize, "%s isn't available yet", m->name);
		return false;
	}

	memset (&job, 0, sizeof(job));
	job.mod = m;
	Com_sprintf (job.gamedir, sizeof(job.gamedir), "%s/%s", Cvar_VariableString ("basedir"), m->game);
	Com_sprintf (job.message, sizeof(job.message), "starting");
	job.thread = Sys_StartThread (Mods_Worker, NULL);
	if (!job.thread)
	{
		Com_sprintf (err, errsize, "can't start the download");
		return false;
	}
	job_running = true;
	return true;
}

/*
=================
CL_Mods_Install

Installs a mod; a mod it depends on comes first (installed then, the next
"install" carries on with this one).
=================
*/
qboolean CL_Mods_Install (int i, char *err, int errsize)
{
	moddef_t *m, *dep;

	err[0] = 0;
	if (i < 0 || i >= num_mods)
		return false;
	m = &mods[i];
	if (m->depends[0] && (dep = Mods_Find (m->depends)) != NULL && !Mods_Complete (dep))
		return Mods_StartJob (dep, err, errsize);
	return Mods_StartJob (m, err, errsize);
}

void CL_Mods_Cancel (void)
{
	if (job_running)
		job.cancel = 1;
}

/*
=================
CL_Mods_Remove

Deletes exactly the files the installer wrote.
=================
*/
qboolean CL_Mods_Remove (int i, char *err, int errsize)
{
	moddef_t	*m;
	char		path[MAX_OSPATH], line[MAX_QPATH + 16], rel[MAX_QPATH], file[MAX_OSPATH];
	FILE		*f;
	int			n = 0;

	err[0] = 0;
	if (i < 0 || i >= num_mods)
		return false;
	m = &mods[i];
	if (Mods_NoDownload (m) || (job_running && job.mod == m))
	{
		Com_sprintf (err, errsize, Mods_NoDownload (m) ? "it comes with this build" : "it is installing");
		return false;
	}
	if (!Q_stricmp (Cvar_VariableString ("gamedir"), m->game))
	{
		Com_sprintf (err, errsize, "it is the game in use: switch back to Quake 2 first");
		return false;
	}

	Com_sprintf (path, sizeof(path), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, RECORD_NAME);
	f = fopen (path, "r");
	if (!f)
		return false;
	while (fgets (line, sizeof(line), f))
	{
		line[strcspn (line, "\r\n")] = 0;
		if (line[0] == '#' || !Mods_SafeName (line, "", rel, sizeof(rel)))
			continue;
		Com_sprintf (file, sizeof(file), "%s/%s/%s", Cvar_VariableString ("basedir"), m->game, rel);
		if (!remove (file))
			n++;
	}
	fclose (f);
	remove (path);
	Com_Printf ("%s removed (%i files)\n", m->name, n);
	return true;
}

/*
=================
CL_Mods_Use

Switches to a mod (index -1: back to Quake 2).  The game cvar is latched,
so it applies when a game is next started or joined.
=================
*/
void CL_Mods_Use (int i)
{
	if (i < 0 || i >= num_mods)
		Cvar_Set ("game", "");
	else
		Cvar_Set ("game", mods[i].game);
}

/*
=================
Console: mods, mod_install <id>, mod_remove <id>, mod_cancel
=================
*/
static int Mods_Index (const char *id)
{
	moddef_t *m;

	CL_Mods_Count ();
	m = Mods_Find (id);
	return m ? (int)(m - mods) : -1;
}

static void CL_Mods_f (void)
{
	char	desc[128];
	int		i;

	mods_loaded = false;	// read the list again
	if (!CL_Mods_Count ())
	{
		Com_Printf ("no %s next to the game\n", MODLIST_NAME);
		return;
	}
	for (i = 0; i < num_mods; i++)
	{
		CL_Mods_Describe (i, desc, sizeof(desc));
		Com_Printf ("%-12s %-24s %s\n", mods[i].id, mods[i].name, desc);
	}
}

static void CL_ModInstall_f (void)
{
	char	err[128];
	int		i = Mods_Index (Cmd_Argv (1));

	if (i < 0)
	{
		Com_Printf ("usage: mod_install <id>   (\"mods\" lists them)\n");
		return;
	}
	if (!CL_Mods_Install (i, err, sizeof(err)) && err[0])
		Com_Printf ("%s\n", err);
}

static void CL_ModRemove_f (void)
{
	char	err[128];
	int		i = Mods_Index (Cmd_Argv (1));

	if (i < 0)
	{
		Com_Printf ("usage: mod_remove <id>\n");
		return;
	}
	if (!CL_Mods_Remove (i, err, sizeof(err)) && err[0])
		Com_Printf ("can't remove: %s\n", err);
}

static void CL_ModCancel_f (void)
{
	CL_Mods_Cancel ();
}

void CL_Mods_Init (void)
{
	Cmd_AddCommand ("mods", CL_Mods_f);
	Cmd_AddCommand ("mod_install", CL_ModInstall_f);
	Cmd_AddCommand ("mod_remove", CL_ModRemove_f);
	Cmd_AddCommand ("mod_cancel", CL_ModCancel_f);
}

void CL_Mods_Shutdown (void)
{
	if (job_running)
	{
		job.cancel = 1;
		Sys_WaitThread (job.thread);
		job_running = false;
	}
}
