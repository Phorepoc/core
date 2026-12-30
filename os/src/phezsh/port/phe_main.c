/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_main.c -- zsh's main() (in place of Src/main.c): a start/exit line on the debug log ("[zsh] ..."), then zsh.
 * A P.I.P.S. process starts in its private folder (Z:\Private\<uid>: read only, usually missing), where "/" is the
 * ROM drive: a shell started without a directory from its parent (PHE_CWD, phe_spawn) starts on C:, so "/tmp" is
 * C:\tmp for zsh and for every program it starts. The environment a parent gave posix_spawn arrives in main()'s envp
 * only (P.I.P.S. leaves environ alone): it goes into environ here, so zsh imports it.
 * The mount points: the backend resolves /mnt/<x>/... to drive X: (backend_board/utilityfuns.cpp), and /mnt itself is
 * C:\mnt. As on Unix, a mount point is an empty directory on the root file system: zsh keeps one per drive that
 * is there (ls /mnt lists the drives, cd .. from /mnt/e lands in /mnt) and removes those of drives that are gone.
 */
#include "zsh.mdh"
#include "phe_bin.h"

void phe_debug(const char *fmt, int a, int b);

static void mount_points(void)
{
	char drive[] = "A:\\", point[] = "C:\\mnt\\a";
	char c;
	int i;

	mkdir("C:\\tmp", 0777);		/* a fresh disk has none, and TMPDIR below says so */
	mkdir("C:\\mnt", 0755);
	for (c = 'a'; c <= 'z'; c++) {
		DIR *d;
		drive[0] = c - 'a' + 'A';
		point[7] = c;
		if ((d = opendir(drive)) != NULL) {
			closedir(d);
			mkdir(point, 0755);
		} else {
			rmdir(point);		/* only an empty one: a mount point, never a folder of someone's files */
		}
	}
	/* /dev: the backend opens /dev/null, /dev/zero, /dev/random, /dev/urandom and /dev/tty as devices (backend_board/fdesc.cpp); C:\dev holds an empty
	 * file of each name so that ls /dev lists them (the tools' stat reports them as character devices) */
	mkdir("C:\\dev", 0755);
	for (i = 0; i < 5; i++) {
		static const char *const dev[5] = { "C:\\dev\\null", "C:\\dev\\zero", "C:\\dev\\random", "C:\\dev\\urandom",
						    "C:\\dev\\tty" };
		int fd = open(dev[i], O_WRONLY | O_CREAT, 0666);	/* the native name: a file, not the device */
		if (fd >= 0)
			close(fd);
	}
	phe_bin_populate();	/* /bin: C:\bin lists the shell's programs (phe_bin.cpp) */
	/* TMPDIR: P.I.P.S. gives each process its own private tmp folder (C:/Private/<sid>/tmp), which every child inherits
	 * and none may open (mktemp -d: Permission denied); /tmp is the shared C:/tmp */
	{
		const char *t = getenv("TMPDIR");
		if (!t || !*t || strncasecmp(t, "C:", 2) == 0)
			setenv("TMPDIR", "/tmp", 1);
	}
}

int main(int argc, char **argv, char **envp)
{
	int r, i;
	const char *cwd;

	for (i = 0; envp && envp[i]; i++) {
		const char *eq = strchr(envp[i], '=');
		char *name;
		if (!eq || eq == envp[i] || !(name = malloc(eq - envp[i] + 1)))
			continue;
		memcpy(name, envp[i], eq - envp[i]);
		name[eq - envp[i]] = 0;
		setenv(name, eq + 1, 1);
		free(name);
	}
	cwd = getenv("PHE_CWD");
	phe_parent(envp);			/* $PPID, which zsh asks for with getppid() (unistd.h) */
	unsetenv("PHE_PPID");

	phe_debug("[zsh] start, %d arg(s), pid %d", argc, (int)getpid());
	mount_points();
	if (!cwd || !*cwd || chdir(cwd) < 0)
		chdir("C:\\");
	r = zsh_main(argc, argv);
	phe_debug("[zsh] main returned %d (pid %d)", r, (int)getpid());
	return r;
}
