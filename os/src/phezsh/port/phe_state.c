/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_state.c -- a subshell knows what its shell knows.
 *
 * Where zsh forks, a second zsh is started here (EKA2 has no fork), and a new process has the environment and nothing else.
 * So the shell writes down its state and the subshell's command (compiled) as one block, sends it through a pipe (PHE_STATE =
 * the fd of the reading end), and the subshell takes it over before it runs the command: parameters with their types and
 * attributes, functions, aliases, options, the positional parameters, $?, $$, $!, traps that a subshell keeps, the
 * directory stack. Both ends are the same program, so numbers, options and compiled functions go over as they are in memory.
 *
 * As in a forked subshell, local parameters are visible with their values, traps other than functions are gone, and
 * nothing the subshell changes comes back.
 */
#include "zsh.mdh"
#include "phe_state.h"
#include <signal.h>
#include <sys/stat.h>

/* ---- the block ---- */

static char *out;
static int out_len, out_size;

static void put(const void *p, int n)
{
	if (out_len + n > out_size) {
		int size = (out_len + n) * 2 + 4096;

		out = zrealloc(out, size);
		out_size = size;
	}
	memcpy(out + out_len, p, n);
	out_len += n;
}

static void put_int(int v) { put(&v, sizeof v); }
static void put_num(zlong v) { put(&v, sizeof v); }

static void put_str(const char *s)		/* 0 stays 0 */
{
	int n = s ? (int)strlen(s) : -1;

	put_int(n);
	if (n > 0)
		put(s, n);
}

static void put_arr(char **a)
{
	put_int(a ? arrlen(a) : 0);
	for (; a && *a; a++)
		put_str(*a);
}

static const char *in, *in_end;

static void get(void *p, int n)
{
	if (n > in_end - in) {			/* cannot happen: the length came first */
		memset(p, 0, n);
		in = in_end;
		return;
	}
	memcpy(p, in, n);
	in += n;
}

static int get_int(void) { int v; get(&v, sizeof v); return v; }
static zlong get_num(void) { zlong v; get(&v, sizeof v); return v; }

static char *get_str(void)			/* permanent storage */
{
	int n = get_int();
	char *s;

	if (n < 0 || n > in_end - in)
		return 0;
	s = zalloc(n + 1);
	get(s, n);
	s[n] = 0;
	return s;
}

static char **get_arr(void)
{
	int n = get_int(), i;
	char **a = zshcalloc((n + 1) * sizeof *a);

	for (i = 0; i < n; i++)
		if (!(a[i] = get_str()))
			a[i] = ztrdup("");
	return a;
}

/* ---- compiled code ---- */

static void put_prog(Eprog p)
{
	if (!p || p == &dummy_eprog) {
		put_int(p ? 0 : -1);
		return;
	}
	put_int(p->len - p->npats * (int)sizeof(Patprog));
	put_int(p->npats);
	put_int((int)(p->strs - (char *)p->prog));
	put(p->prog, p->len - p->npats * (int)sizeof(Patprog));
}

/* the one command of p that starts at beg (a stage of a pipeline, a job in the background, a list in brackets) as a program of
 * its own: the heads of a list, of its only sublist and of a pipeline of one, then p from there to its end. Whatever follows the
 * command stays unused. */
static void put_command(Eprog p, Wordcode beg)
{
	wordcode head[3];
	int n = p->len - p->npats * (int)sizeof(Patprog) - (int)((char *)beg - (char *)p->prog);

	head[0] = WCB_LIST(Z_SYNC | Z_END, 0);
	head[1] = WCB_SUBLIST(WC_SUBLIST_END, 0, 0);
	head[2] = WCB_PIPE(WC_PIPE_END, (wordcode)lineno + 1);
	put_int(n + (int)sizeof head);
	put_int(p->npats);
	put_int((int)(p->strs - (char *)beg) + (int)sizeof head);
	put(head, sizeof head);
	put(beg, n);
}

static Eprog get_prog(void)			/* as dupeprog() makes one */
{
	int n = get_int(), i;
	Eprog p;

	if (n <= 0)
		return n ? 0 : &dummy_eprog;
	p = zshcalloc(sizeof *p);
	p->flags = EF_REAL;
	p->nref = 1;
	p->npats = get_int();
	i = get_int();
	p->len = n + p->npats * (int)sizeof(Patprog);
	p->pats = zshcalloc(p->len);
	p->prog = (Wordcode)(p->pats + p->npats);
	p->strs = (char *)p->prog + i;
	get(p->prog, n);
	for (i = 0; i < p->npats; i++)
		p->pats[i] = dummy_patprog1;
	return p;
}

/* ---- every node of a hash table ---- */

typedef int (*NodeWriter)(HashNode);		/* 0 = the node was left out */

static void put_table(HashTable t, NodeWriter w)
{
	int i, n = 0, at = out_len;
	HashNode h;

	put_int(0);
	for (i = 0; t && i < t->hsize; i++)
		for (h = t->nodes[i]; h; h = h->next)
			n += w(h);
	memcpy(out + at, &n, sizeof n);
}

/* ---- parameters ---- */

#define ATTRIBUTES	(PM_LEFT | PM_RIGHT_B | PM_RIGHT_Z | PM_LOWER | PM_UPPER | PM_TAGGED | PM_UNIQUE | PM_HIDE | PM_HIDEVAL)

static int put_param(HashNode h)
{
	Param pm = (Param)h;
	int f = pm->node.flags, type = PM_TYPE(f);

	if ((f & (PM_SPECIAL | PM_AUTOLOAD)) || ((f & PM_UNSET) && !(f & (PM_READONLY | PM_DECLARED))))
		return 0;
	if ((f & PM_TIED) && type == PM_ARRAY)
		return 0;			/* it comes with its scalar */
	if (type == PM_SCALAR && (f & PM_EXPORTED) && !(f & (ATTRIBUTES | PM_READONLY | PM_TIED)))
		return 0;			/* the environment has it */
	put_str(pm->node.nam);
	put_int(f);
	put_int(pm->level);
	put_int(pm->base);
	put_int(pm->width);
	if (f & PM_UNSET)			/* declared or read-only, but without a value */
		return 1;
	switch (type) {
	case PM_SCALAR:
		if (f & PM_TIED) {
			Param arr = (Param)gethashnode2(paramtab, pm->ename);

			put_str(pm->ename);
			put_int(((struct tieddata *)pm->u.data)->joinchar);
			put_int(arr ? arr->node.flags : 0);
			put_arr(*((struct tieddata *)pm->u.data)->arrptr);
		} else
			put_str(pm->gsu.s->getfn(pm));
		break;
	case PM_INTEGER:
		put_num(pm->gsu.i->getfn(pm));
		break;
	case PM_EFLOAT:
	case PM_FFLOAT: {
		double d = pm->gsu.f->getfn(pm);

		put(&d, sizeof d);
		break;
	}
	case PM_ARRAY:
		put_arr(pm->gsu.a->getfn(pm));
		break;
	case PM_HASHED:
		put_arr(paramvalarr(pm->gsu.h->getfn(pm), SCANPM_WANTKEYS | SCANPM_WANTVALS));
		break;
	}
	return 1;
}

/* the name is free for a parameter of the shell's: one of this shell's own (HOST, MAILCHECK ...) goes, a special one of
 * that name was hidden by a local one */
static void make_room(char *name)
{
	Param pm = (Param)gethashnode2(paramtab, name);

	if (!pm)
		return;
	if (pm->node.flags & (PM_SPECIAL | PM_AUTOLOAD))
		paramtab->removenode(paramtab, name);
	else {
		pm->node.flags &= ~PM_READONLY;
		unsetparam_pm(pm, 0, 1);
	}
}

static void get_param(void)
{
	char *name = get_str();
	int f = get_int(), level = get_int(), base = get_int(), width = get_int(), type = PM_TYPE(f);
	Param pm = 0;

	make_room(name);
	if (f & PM_UNSET) {
		if ((pm = createparam(name, type | (f & ATTRIBUTES)))) {
			pm->base = base;
			pm->width = width;
			pm->level = level;
			pm->node.flags |= f & (PM_READONLY | PM_DECLARED | PM_UNSET | PM_EXPORTED);
		}
		zsfree(name);
		return;
	}
	if (type == PM_SCALAR && (f & PM_TIED)) {
		char *array = get_str(), sep = (char)get_int(), join[3], *args[5];
		int af = get_int();
		char **val = get_arr();
		struct options ops;

		make_room(array);
		join[0] = sep;			/* typeset wants it metafied */
		join[1] = join[2] = 0;
		if (imeta(sep)) {
			join[0] = Meta;
			join[1] = sep ^ 32;
		}
		memset(&ops, 0, sizeof ops);
		ops.ind['T'] = ops.ind['g'] = 1;
		args[0] = name;
		args[1] = array;
		args[2] = join;
		args[3] = 0;
		bin_typeset("typeset", args, NULL, &ops, 0);
		if (gethashnode2(paramtab, array)) {
			((Param)gethashnode2(paramtab, array))->node.flags |= af & (ATTRIBUTES | PM_READONLY) & ~PM_READONLY;
			setaparam(array, val);
			((Param)gethashnode2(paramtab, array))->node.flags |= af & PM_READONLY;
		}
		pm = (Param)gethashnode2(paramtab, name);
		zsfree(array);
	} else {
		pm = createparam(name, type | (f & ATTRIBUTES));
		if (pm) {
			pm->base = base;
			pm->width = width;
		}
		switch (type) {
		case PM_SCALAR: {
			char *v = get_str();

			if (pm)
				pm->gsu.s->setfn(pm, v ? v : ztrdup(""));
			break;
		}
		case PM_INTEGER: {
			zlong v = get_num();

			if (pm)
				pm->gsu.i->setfn(pm, v);
			break;
		}
		case PM_EFLOAT:
		case PM_FFLOAT: {
			double v;

			get(&v, sizeof v);
			if (pm)
				pm->gsu.f->setfn(pm, v);
			break;
		}
		case PM_ARRAY:
			setaparam(name, get_arr());
			pm = (Param)gethashnode2(paramtab, name);	/* it may be a new one */
			break;
		case PM_HASHED:
			sethparam(name, get_arr());
			pm = (Param)gethashnode2(paramtab, name);
			break;
		}
	}
	if (pm) {
		pm->level = level;		/* a local one, for "typeset" in the function that goes on here */
		pm->node.flags |= f & (ATTRIBUTES | PM_READONLY | PM_DECLARED);
		if ((f & PM_EXPORTED) && (type == PM_ARRAY || type == PM_HASHED))
			pm->node.flags |= PM_EXPORTED;		/* only the word: the environment has no arrays */
		else if (f & PM_EXPORTED)
			export_param(pm);
	}
	zsfree(name);
}

/* parameters of the shell itself that people set: with the environment they come only when they are exported */
static const char *const special[] = {
	"IFS", "PS1", "PS2", "PS3", "PS4", "RPS1", "RPS2", "SPROMPT", "NULLCMD", "READNULLCMD", "WORDCHARS", "OPTARG", "OPTIND", "HISTCHARS",
	"KEYBOARD_HACK", "SECONDS", "LISTMAX", "LOGCHECK", "FUNCNEST", "COLUMNS", "LINES", "TERM", "LANG", "LC_ALL", "LC_COLLATE", "LC_CTYPE",
	"LC_MESSAGES", "LC_NUMERIC", "LC_TIME", "cdpath", "fignore", "fpath", "mailpath", "manpath", "module_path", "path", "psvar", 0
};

static void put_special(void)
{
	const char *const *s;

	for (s = special; *s; s++) {
		Param pm = (Param)gethashnode2(paramtab, *s);
		int f = pm ? pm->node.flags : PM_UNSET;

		if (pm && !(f & PM_SPECIAL)) {
			put_int(0);			/* hidden by one that put_param() wrote */
			continue;
		}
		if ((f & PM_EXPORTED) && !(f & PM_UNSET)) {
			put_int(0);
			continue;
		}
		if (f & PM_UNSET) {
			put_int(1);
			continue;
		}
		switch (PM_TYPE(f)) {
		case PM_SCALAR:
			put_int(2);
			put_str(pm->gsu.s->getfn(pm));
			break;
		case PM_INTEGER:
			put_int(3);
			put_num(pm->gsu.i->getfn(pm));
			break;
		case PM_ARRAY:
			put_int(4);
			put_arr(pm->gsu.a->getfn(pm));
			break;
		default:
			put_int(0);
		}
	}
}

static void get_special(void)
{
	const char *const *s;

	for (s = special; *s; s++) {
		char *name = (char *)*s, *v;

		switch (get_int()) {
		case 1:
			unsetparam(name);
			break;
		case 2:
			v = get_str();
			setsparam(name, v ? v : ztrdup(""));
			break;
		case 3:
			setiparam(name, get_num());
			break;
		case 4:
			setaparam(name, get_arr());
			break;
		}
	}
}

/* ---- functions, aliases, named directories, hashed commands, builtins that are off ---- */

static int put_func(HashNode h)
{
	Shfunc f = (Shfunc)h;
	Emulation_options e = f->sticky;

	put_str(f->node.nam);
	put_int(f->node.flags);
	put_str(f->filename);
	put_num(f->lineno);
	if (!(f->node.flags & PM_UNDEFINED))	/* else the code is only "load me", with this shell's address in it */
		put_prog(f->funcdef);
	put_prog(f->redir);
	put_int(e != 0);
	if (e) {
		put_int(e->emulation);
		put_int(e->n_on_opts);
		put_int(e->n_off_opts);
		put(e->on_opts, e->n_on_opts * (int)sizeof(OptIndex));
		put(e->off_opts, e->n_off_opts * (int)sizeof(OptIndex));
	}
	return 1;
}

static void get_func(void)
{
	Shfunc f = zshcalloc(sizeof *f);
	char *name = get_str(), *file;

	f->node.flags = get_int();
	file = get_str();
	if (file && (f->node.flags & PM_LOADDIR)) {
		dircache_set(&f->filename, file);
		zsfree(file);
	} else
		f->filename = file;
	f->lineno = get_num();
	f->funcdef = (f->node.flags & PM_UNDEFINED) ? mkautofn(f) : get_prog();
	f->redir = get_prog();
	if (get_int()) {
		Emulation_options e = f->sticky = zshcalloc(sizeof *e);

		e->emulation = get_int();
		e->n_on_opts = get_int();
		e->n_off_opts = get_int();
		if (e->n_on_opts)
			get(e->on_opts = zalloc(e->n_on_opts * sizeof(OptIndex)), e->n_on_opts * (int)sizeof(OptIndex));
		if (e->n_off_opts)
			get(e->off_opts = zalloc(e->n_off_opts * sizeof(OptIndex)), e->n_off_opts * (int)sizeof(OptIndex));
	}
	shfunctab->addnode(shfunctab, name, f);
}

static int put_alias(HashNode h)
{
	put_str(h->nam);
	put_int(h->flags);
	put_str(((Alias)h)->text);
	return 1;
}

static void get_aliases(HashTable t)
{
	int n = get_int();

	emptyhashtable(t);			/* run-help and which-command, unless the shell has them */
	while (n-- > 0) {
		char *name = get_str();
		int f = get_int();

		t->addnode(t, name, createaliasnode(get_str(), f));
	}
}

static int put_dir(HashNode h)
{
	if (h->flags & ND_USERNAME)
		return 0;
	put_str(h->nam);
	put_str(((Nameddir)h)->dir);
	return 1;
}

static int put_cmd(HashNode h)
{
	if (!(h->flags & HASHED))
		return 0;
	put_str(h->nam);
	put_str(((Cmdnam)h)->u.cmd);
	return 1;
}

static int put_off(HashNode h)
{
	if (!(h->flags & DISABLED))
		return 0;
	put_str(h->nam);
	return 1;
}

/* ---- modules, math functions, where the shell is ---- */

static int put_module(HashNode h)
{
	Module m = (Module)h;
	LinkNode n;
	int on = (m->node.flags & MOD_LINKED) && m->u.linked && !(m->node.flags & (MOD_UNLOAD | MOD_ALIAS)), *e = 0;
	char **f = 0;

	if (m->node.flags & MOD_ALIAS)
		return 0;
	put_str(m->node.nam);
	put_int(m->autoloads ? countlinknodes(m->autoloads) : 0);
	if (m->autoloads)
		for (n = firstnode(m->autoloads); n; incnode(n))
			put_str((char *)getdata(n));
	if (on && !m->u.linked->features(m, &f) && !m->u.linked->enables(m, &e)) {
		put_int(arrlen(f));
		put(e, arrlen(f) * (int)sizeof *e);
	} else
		put_int(on ? 0 : -1);
	return 1;
}

static void get_module(void)
{
	char *name = get_str();
	char **autoloads = get_arr();
	int n = get_int(), *e = 0;
	Module m = (Module)modulestab->getnode2(modulestab, name);

	/* what is loaded by itself here but not there any more */
	if (m && !(m->node.flags & MOD_ALIAS) && m->autoloads) {
		char **off = zhalloc((countlinknodes(m->autoloads) + 1) * sizeof *off);
		int o = 0;
		LinkNode a;

		for (a = firstnode(m->autoloads); a; incnode(a)) {
			char **p = autoloads;

			while (*p && strcmp(*p, (char *)getdata(a)))
				p++;
			if (!*p)
				off[o++] = dyncat("-", (char *)getdata(a));
		}
		off[o] = 0;
		if (o)
			autofeatures("zmodload", name, off, 0, 1);
	}
	if (*autoloads)
		autofeatures("zmodload", name, autoloads, 0, 1 /* FEAT_IGNORE of module.c: some are there already */);
	freearray(autoloads);
	if (n >= 0 && !require_module(name, NULL, 1) && n > 0) {
		e = zalloc(n * sizeof *e);
		get(e, n * (int)sizeof *e);
		m = (Module)modulestab->getnode2(modulestab, name);
		if (m && (m->node.flags & MOD_LINKED) && m->u.linked)
			m->u.linked->enables(m, &e);
		zfree(e, n * sizeof *e);
	} else if (n > 0)
		in += n * (int)sizeof *e;
	zsfree(name);
}

static void put_math(void)			/* functions -M */
{
	MathFunc p;
	int n = 0;

	for (p = mathfuncs; p; p = p->next)
		n += (p->flags & MFF_USERFUNC) != 0;
	put_int(n);
	for (p = mathfuncs; p; p = p->next)
		if (p->flags & MFF_USERFUNC) {
			put_str(p->name);
			put_int(p->flags);
			put_str(p->module);
			put_int(p->minargs);
			put_int(p->maxargs);
		}
}

static void get_math(void)
{
	MathFunc *end = &mathfuncs;
	int n;

	while (*end)
		end = &(*end)->next;
	for (n = get_int(); n > 0; n--) {
		MathFunc p = zshcalloc(sizeof *p);

		p->name = get_str();
		p->flags = get_int();
		p->module = get_str();
		p->minargs = get_int();
		p->maxargs = get_int();
		*end = p;
		end = &p->next;
	}
}

/* the jobs of an interactive shell, which "jobs" shows in a subshell too: "jobs | grep make" */
extern struct job *oldjobtab;
extern int oldmaxjob;

static void put_jobs(void)
{
	struct job *t = jobtab;
	int most = maxjob, i;

	if (!isset(MONITOR)) {
		t = oldjobtab;
		most = oldjobtab ? oldmaxjob : 0;
	}
	if (isset(POSIXJOBS))
		most = 0;
	put_int(most);
	for (i = 1; i <= most; i++) {
		struct process *p;
		int n = 0;

		if (!t[i].stat || (t == jobtab && i == thisjob)) {
			put_int(0);
			continue;
		}
		put_int(t[i].stat);
		put_int((int)t[i].gleader);
		put_int((int)t[i].other);
		put_str(t[i].pwd);
		for (p = t[i].procs; p; p = p->next)
			n++;
		put_int(n);
		for (p = t[i].procs; p; p = p->next)
			put(p, sizeof *p);
	}
}

static void get_jobs(void)
{
	int i;

	if (!(oldmaxjob = get_int()))
		return;
	oldjobtab = zshcalloc((oldmaxjob + 1) * sizeof *oldjobtab);
	for (i = 1; i <= oldmaxjob; i++) {
		struct job *j = oldjobtab + i;
		struct process **end = &j->procs;
		int n;

		if (!(j->stat = get_int()))
			continue;
		j->gleader = get_int();
		j->other = get_int();
		j->pwd = get_str();
		for (n = get_int(); n > 0; n--) {
			struct process *p = zalloc(sizeof *p);

			get(p, sizeof *p);
			p->next = 0;
			*end = p;
			end = &p->next;
		}
	}
}

static void put_place(void)			/* $funcstack and its brothers, $zsh_eval_context, loops */
{
	Funcstack f;
	int n = 0;

	for (f = funcstack; f; f = f->prev)
		n++;
	put_int(n);
	for (f = funcstack; f; f = f->prev) {
		put_str(f->name);
		put_str(f->filename);
		put_str(f->caller);
		put_num(f->flineno);
		put_num(f->lineno);
		put_int(f->tp);
	}
	put_arr(zsh_eval_context);
	put_int(locallevel);
	put_int(sourcelevel);
	put_int(loops);
}

static void get_place(void)
{
	Funcstack *end = &funcstack;
	int n;

	for (n = get_int(); n > 0; n--) {
		Funcstack f = zshcalloc(sizeof *f);

		f->name = get_str();
		f->filename = get_str();
		f->caller = get_str();
		f->flineno = get_num();
		f->lineno = get_num();
		f->tp = get_int();
		*end = f;
		end = &f->prev;
	}
	zsh_eval_context = get_arr();		/* execode() goes on from here */
	locallevel = get_int();
	sourcelevel = get_int();
	loops = get_int();
}

/* ---- the whole ---- */

/* options that say what this process is, not what the user chose */
static const int own_option[] = { INTERACTIVE, SHINSTDIN, SINGLECOMMAND, LOGINSHELL, PRIVILEGED, RCS, GLOBALRCS, MONITOR, USEZLE, 0 };

static void put_sigs(void)
{
	int i;

	/* what entersubsh() leaves: functions (TRAPINT), and ignored signals where POSIX wants them */
	for (i = 0; i <= SIGCOUNT; i++)
		put_int((sigtrapped[i] & ZSIG_FUNC) ? ZSIG_FUNC : (isset(POSIXTRAPS) && (sigtrapped[i] & ZSIG_IGNORED)) ? ZSIG_IGNORED : 0);
	for (; i < TRAPCOUNT; i++) {			/* ZERR, DEBUG and the real time signals stay */
		put_int(sigtrapped[i] & (ZSIG_FUNC | ZSIG_IGNORED | ZSIG_TRAPPED));
		if (sigtrapped[i] && !(sigtrapped[i] & ZSIG_FUNC))
			put_prog(siglists[i]);
	}
}

static void get_sigs(void)
{
	int i, f;

	for (i = 0; i < TRAPCOUNT; i++) {
		if (!(f = get_int()))
			continue;
		if (f & ZSIG_FUNC)
			settrap(i, NULL, ZSIG_FUNC);
		else
			settrap(i, i > SIGCOUNT ? get_prog() : NULL, 0);
	}
}

/* descriptors the user opened (exec 7>file): the process inherits them, but zsh asks its own table which there are */
static void put_fds(void)
{
	int i;

	for (i = 3; i <= max_zsh_fd; i++)
		if (fdtable[i] == FDT_EXTERNAL || (i < 10 && fdtable[i] != FDT_UNUSED))
			put_int(i);
	put_int(0);
}

static void get_fds(void)
{
	int fd;

	while ((fd = get_int()) > 0)
		if (fd < fdtable_size) {
			fdtable[fd] = FDT_EXTERNAL;
			if (fd > max_zsh_fd)
				max_zsh_fd = fd;
		}
}

char *phe_state_make(Eprog prog, Wordcode beg, const char *context, int pipes, int *len)
{
	LinkNode n;
	mode_t mask = umask(0);
	char *block;

	umask(mask);
	out = 0;
	out_len = out_size = 0;
	pushheap();
	put_int(0);				/* the length, below */
	put_table(modulestab, put_module);
	put_table(paramtab, put_param);
	put_special();
	put_table(shfunctab, put_func);
	put_table(aliastab, put_alias);
	put_table(sufaliastab, put_alias);
	put_table(nameddirtab, put_dir);
	put_table(cmdnamtab, put_cmd);
	put_table(builtintab, put_off);
	put_math();
	put_sigs();
	put_fds();
	put_arr(pparams);
	put_str(argzero);
	put_str(posixzero);
	put_str(scriptname);
	put_str(scriptfilename);
	put_str(pwd);
	put_str(oldpwd);
	put_int(dirstack ? countlinknodes(dirstack) : 0);
	if (dirstack)
		for (n = firstnode(dirstack); n; incnode(n))
			put_str((char *)getdata(n));
	put_int((int)mask);
	put_num(mypid);
	put_num(ppid);
	put_num(lastpid);
	put_num(zsh_subshell + 1);
	put_num(lineno);
	put_int(lastval);
	put_int(optcind);
	put_int(emulation);
	put(opts, OPT_SIZE);
	put_jobs();
	put_place();
	put_int(noerrexit);			/* in "( ... ) || x" no failure ends the subshell */
	put_str(context);
	put_int(beg ? 1 | pipes : 0);
	if (beg)
		put_command(prog, beg);
	else
		put_prog(prog);
	popheap();
	memcpy(out, &out_len, sizeof out_len);
	block = out;
	*len = out_len;
	out = 0;
	return zrealloc(block, *len);
}

void phe_state_drop(char *block, int len)
{
	zfree(block, len);
}

/* A subshell that died before it read everything is no reason for this shell to die as well */
void phe_state_send(int fd, const char *block, int len)
{
	struct sigaction ign, old;

	memset(&ign, 0, sizeof ign);
	ign.sa_handler = SIG_IGN;
	sigaction(SIGPIPE, &ign, &old);
	write_loop(fd, block, len);
	sigaction(SIGPIPE, &old, 0);
}

/* "> a > b" and "< a < b": what goes into the pipe is written to every file, or the files one after the other into the pipe.
 * s = "w" or "r", the pipe, the files; "t" is the terminal, which a new process opens for itself */
static void multio(const char *s)
{
	char buf[4096];
	int fd[64], n = 0, i, len, tee = *s++ == 'w', most = 0;

	while (n < 64 && *s) {
		if (*s == 't') {
			fd[n++] = -1;
			s++;
		} else
			fd[n++] = (int)strtol(s, (char **)&s, 10);
		if (fd[n - 1] > most)
			most = fd[n - 1];
		if (*s == ',')
			s++;
	}
	for (len = 0; len < most; len++) {	/* a pipe that stays open here never ends */
		for (i = 0; i < n && fd[i] != len; i++)
			;
		if (i == n)
			close(len);
	}
	for (i = 1; i < n; i++)
		if (fd[i] < 0)
			fd[i] = open("/dev/tty", (tee ? O_WRONLY : O_RDONLY) | O_NOCTTY);
	if (tee) {
		while ((len = read(fd[0], buf, sizeof buf)) != 0) {
			if (len < 0 && errno != EINTR)
				break;
			for (i = 1; i < n && len > 0; i++)
				write_loop(fd[i], buf, len);
		}
	} else
		for (i = 1; i < n; i++)
			while ((len = read(fd[i], buf, sizeof buf)) != 0) {
				if (len < 0 && errno != EINTR)
					break;
				if (len > 0)
					write_loop(fd[0], buf, len);
			}
	_exit(0);
}

static int state_fd = -1;
int phe_state_forked;

void phe_state_init(void)
{
	const char *s = getenv("PHE_MULTIO");

	if (s)
		multio(s);
	s = getenv("PHE_STATE");
	if (s) {
		state_fd = atoi(s);
		unsetenv("PHE_STATE");		/* mine alone: not for the programs started from here */
	}
}

static void take_over(void)
{
	char own[OPT_SIZE];
	const int *o;
	int i, n;
	HashNode h;

	for (n = get_int(); n > 0; n--)
		get_module();
	/* what the shell does not have, its subshell does not have either (ZSH_ARGZERO, MAILCHECK ... after an unset) */
	for (i = 0; i < paramtab->hsize; i++) {
		HashNode next;

		for (h = paramtab->nodes[i]; h; h = next) {
			next = h->next;
			if (!(h->flags & (PM_SPECIAL | PM_AUTOLOAD | PM_EXPORTED | PM_UNSET))) {
				h->flags &= ~PM_READONLY;
				unsetparam_pm((Param)h, 0, 1);
			}
		}
	}
	for (n = get_int(); n > 0; n--)
		get_param();
	get_special();
	for (n = get_int(); n > 0; n--)
		get_func();
	get_aliases(aliastab);
	get_aliases(sufaliastab);
	for (n = get_int(); n > 0; n--) {
		char *name = get_str();
		Nameddir nd = zshcalloc(sizeof *nd);

		nd->dir = get_str();
		nd->diff = (int)(strlen(nd->dir) - strlen(name));
		nameddirtab->addnode(nameddirtab, name, nd);
	}
	for (n = get_int(); n > 0; n--) {
		char *name = get_str();
		Cmdnam c = zshcalloc(sizeof *c);

		c->node.flags = HASHED;
		c->u.cmd = get_str();
		cmdnamtab->addnode(cmdnamtab, name, c);
	}
	for (n = get_int(); n > 0; n--) {
		char *name = get_str();

		if ((h = builtintab->getnode2(builtintab, name)))
			h->flags |= DISABLED;
		zsfree(name);
	}
	get_math();
	get_sigs();
	get_fds();
	freearray(pparams);
	pparams = get_arr();
	argzero = get_str();
	posixzero = get_str();
	scriptname = get_str();
	scriptfilename = get_str();
	zsfree(pwd);
	pwd = get_str();
	zsfree(oldpwd);
	oldpwd = get_str();
	for (n = get_int(); n > 0; n--)
		zaddlinknode(dirstack, get_str());
	umask((mode_t)get_int());
	mypid = get_num();
	ppid = get_num();
	lastpid = get_num();
	zsh_subshell = get_num();
	lineno = get_num();
	lastval = get_int();
	optcind = get_int();
	emulation = get_int();
	memcpy(own, opts, OPT_SIZE);
	get(opts, OPT_SIZE);
	for (o = own_option; *o; o++)
		opts[*o] = own[*o];
	get_jobs();
	get_place();
	inittyptab();				/* IFS and the options decide what separates words */
}

int phe_state_run(void)
{
	int len = 0, n;
	char *block, *context;
	Eprog prog;

	if (state_fd < 0)
		return 0;
	n = read_loop(state_fd, (char *)&len, sizeof len);
	if (n != sizeof len || len <= (int)sizeof len) {
		zerr("the state of the shell did not arrive");
		lastval = 1;
		return 1;
	}
	block = zalloc(len);
	n = read_loop(state_fd, block + sizeof len, len - sizeof len);
	close(state_fd);
	state_fd = -1;
	if (n != len - (int)sizeof len) {
		zerr("the state of the shell did not arrive");
		lastval = 1;
		return 1;
	}
	in = block + sizeof len;
	in_end = block + len;
	take_over();
	noerrexit = get_int();
	context = get_str();
	phe_state_forked = get_int();
	prog = get_prog();
	zfree(block, len);
	errflag = 0;
	pushheap();
	if (!context) {				/* "( ... )" and its like are not a context of their own */
		struct estate s;

		s.prog = prog;
		s.pc = prog->prog;
		s.strs = prog->strs;
		useeprog(prog);
		if (phe_state_forked)
			thisjob = initjob();	/* as clearjobtab() leaves it */
		execlist(&s, phe_state_forked, 1);
	} else
		execode(prog, 0, 1, context);
	popheap();
	return 1;
}
