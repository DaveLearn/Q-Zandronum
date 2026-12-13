#ifndef __FTS_COMPAT_H
#define __FTS_COMPAT_H

// Minimal stand-in for BSD <fts.h> on C libraries that lack it (musl, as
// used by Emscripten). It implements only what the engine's directory
// scanners use: pre-order traversal from one root, FTS_D / FTS_F entries,
// fts_level, fts_name, fts_path, fts_statp and skipping a directory with
// fts_set(..., FTS_SKIP). Post-order (FTS_DP) entries are not produced.

#include <dirent.h>
#include <sys/stat.h>
#include <string.h>
#include <string>
#include <vector>

enum { FTS_LOGICAL = 0x0002 };
enum { FTS_D = 1, FTS_F = 8, FTS_NS = 10, FTS_DEFAULT = 3 };
enum { FTS_SKIP = 4 };

struct FTSENT
{
	int fts_info;
	int fts_level;
	char *fts_name;
	char *fts_path;
	struct stat *fts_statp;

	std::string path;
	std::string name;
	struct stat st;
	bool skip;
};

struct FTS
{
	std::vector<FTSENT *> pending;	// next entries to return, top = back
	FTSENT *current;
};

static inline FTSENT *fts_compat_make(const std::string &path, const std::string &name, int level)
{
	FTSENT *e = new FTSENT;
	e->path = path;
	e->name = name;
	e->fts_level = level;
	e->skip = false;
	if (stat(e->path.c_str(), &e->st) != 0) e->fts_info = FTS_NS;
	else if (S_ISDIR(e->st.st_mode)) e->fts_info = FTS_D;
	else if (S_ISREG(e->st.st_mode)) e->fts_info = FTS_F;
	else e->fts_info = FTS_DEFAULT;
	e->fts_path = &e->path[0];
	e->fts_name = &e->name[0];
	e->fts_statp = &e->st;
	return e;
}

static inline FTS *fts_open(char * const *argv, int, int (*)(const FTSENT **, const FTSENT **))
{
	FTS *f = new FTS;
	f->current = NULL;
	int n = 0;
	while (argv[n]) n++;
	for (int i = n - 1; i >= 0; i--)
	{
		const char *p = argv[i];
		const char *slash = strrchr(p, '/');
		f->pending.push_back(fts_compat_make(p, slash ? slash + 1 : p, 0));
	}
	return f;
}

static inline int fts_set(FTS *, FTSENT *e, int instr)
{
	if (instr == FTS_SKIP) e->skip = true;
	return 0;
}

static inline FTSENT *fts_read(FTS *f)
{
	FTSENT *prev = f->current;
	if (prev != NULL)
	{
		// Descend into the directory we just returned, unless told not to.
		if (prev->fts_info == FTS_D && !prev->skip)
		{
			if (DIR *d = opendir(prev->path.c_str()))
			{
				std::vector<std::string> names;
				while (struct dirent *de = readdir(d))
				{
					if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
					names.push_back(de->d_name);
				}
				closedir(d);
				std::string base = prev->path;
				if (!base.empty() && base.back() != '/') base += '/';
				for (size_t i = names.size(); i-- > 0; )
				{
					f->pending.push_back(fts_compat_make(base + names[i], names[i], prev->fts_level + 1));
				}
			}
		}
		delete prev;
		f->current = NULL;
	}
	if (f->pending.empty()) return NULL;
	f->current = f->pending.back();
	f->pending.pop_back();
	return f->current;
}

static inline int fts_close(FTS *f)
{
	delete f->current;
	for (FTSENT *e : f->pending) delete e;
	delete f;
	return 0;
}

#endif
