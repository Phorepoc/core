// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sshd.c -- sshd: dropbear's server with what it needs of a system without fork().
//
//	sshd [-p PORT]			wait for connections (22); each one is served by a process of its own, "sshd -i", that gets the connection as
//					descriptor 0 (the C library's posix_spawn hands a socket over when a dup2 action names it)
//	sshd add-key 'ssh-ed25519 ...'	allow a login with this key. Only for a caller that may write the device's data
//	sshd list-keys | remove-keys	show the keys that are allowed (type and comment) | remove them all
//
// Logins are by key only. Keys and host keys are in the private folder of this program; the host key is made at the first connection.
#undef main
#undef signal
#undef sigaction
#undef select
#undef getgroups
#undef vfork
#undef close
#undef dup2
#undef execv
#undef pipe
#undef stat
#undef getpwnam
#undef link
#undef setsid
#undef syslog
#include <errno.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <spawn.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>

#define HOME_DIR "/private/e7017131"
#define USER_DIR "/data"				// where a login begins
#define KEY_FILE HOME_DIR "/authorized_keys"
#define ROM_KEYS "z:/resource/ssh/authorized_keys"
#define MAX_SESSIONS 8

int phe_session_main(int argc, char **argv);				// dropbear's main(): svr-main.c
int phe_spawn(pid_t *pid, const char *path, char *const argv[], char *const envp[], posix_spawn_file_actions_t *fa, int in, int out);	// phezsh/port/phe_spawn.c
int phe_sshd_trusted(void);						// phe_sshpty.cpp
void phe_debug_text(const char *text);					// phe_sshpty.cpp
extern char **environ;

// ---- vfork() and exec
jmp_buf phe_fork_jb;
int phe_fork_pending;
pid_t phe_fork_pid;
static int child_fd[3] = { -1, -1, -1 };
static void (*on_child)(int);

int phe_child_close(int fd)
{
	return phe_fork_pending ? 0 : close(fd);
}

int phe_child_dup2(int from, int to)
{
	if (!phe_fork_pending)
		return dup2(from, to);
	if (to >= 0 && to < 3)
		child_fd[to] = from;
	return to;
}

// A descriptor marked close-on-exec does not reach a child: with the writing end of its own input a program would never see its end
int phe_cloexec_pipe(int fd[2])
{
	if (pipe(fd) < 0)
		return -1;
	fcntl(fd[0], F_SETFD, FD_CLOEXEC);
	fcntl(fd[1], F_SETFD, FD_CLOEXEC);
	return 0;
}

int phe_child_execv(const char *file, char *const argv[])
{
	posix_spawn_file_actions_t fa;
	int r, i, in = child_fd[0], out = child_fd[1], err = child_fd[2];
	const int tty = in < -1 ? PHE_PTY_SLAVE(in) : -1;	// its own inverse

	phe_fork_pending = 0;		// from here on it is the server again
	child_fd[0] = child_fd[1] = child_fd[2] = -1;
	posix_spawn_file_actions_init(&fa);
	if (tty < 0) {
		for (i = 0; i < 3; i++) {
			const int fd = i == 0 ? in : i == 1 ? out : err;
			if (fd >= 0)
				fcntl(fd, F_SETFD, 0);
		}
		if (err >= 0) {
			posix_spawn_file_actions_adddup2(&fa, err, 2);
			if (err < 10)		// phe_spawn closes the copies from 10 on
				posix_spawn_file_actions_addclose(&fa, err);
		}
	}
	r = phe_spawn(&phe_fork_pid, file, argv, environ, &fa, tty < 0 ? in : 0, tty < 0 ? out : 0);
	posix_spawn_file_actions_destroy(&fa);
	if (r) {
		char why[300];
		const int n = snprintf(why, sizeof why, "sshd: %s: %s\n", file, strerror(r));
		write(2, why, n < (int)sizeof why ? n : (int)sizeof why - 1);
		phe_fork_pid = -1;
	} else if (tty >= 0)
		phe_pty_child(tty, (int)phe_fork_pid);		// with its terminal, and the watch for its end
	else
		phe_watch_child((int)phe_fork_pid, on_child);
	longjmp(phe_fork_jb, 1);
}

// ---- signals
void (*phe_sshd_signal(int sig, void (*handler)(int)))(int)
{
	if (sig == SIGCHLD || phe_fork_pending)		// the "child" resets its handlers: they are the server's
		return SIG_DFL;
	return phe_signal(sig, handler);
}

int phe_sshd_sigaction(int sig, const struct sigaction *act, struct sigaction *old)
{
	if (sig != SIGCHLD)
		return sigaction(sig, act, old);
	if (act)
		on_child = act->sa_handler == SIG_DFL || act->sa_handler == SIG_IGN ? 0 : act->sa_handler;
	return 0;
}

void phe_child_ended(void)				// phe_sshpty.cpp: in the thread that watched it
{
	if (on_child)
		on_child(SIGCHLD);
}

// ---- the user
struct passwd *phe_getpwnam(const char *name)
{
	static struct passwd p;
	static char user[64];

	snprintf(user, sizeof user, "%s", name);
	memset(&p, 0, sizeof p);
	p.pw_name = user;
	p.pw_passwd = (char *)"!!";			// no password opens it
	p.pw_uid = geteuid();
	p.pw_gid = getegid();
	p.pw_dir = (char *)USER_DIR;
	p.pw_shell = (char *)"/bin/zsh";
	return &p;
}

char *phe_getusershell(void)
{
	return (char *)"/bin/zsh";
}

// The file system knows no owners; what protects the key file is the private folder it is in
int phe_private_stat(const char *name, struct stat *st)
{
	if (stat(name, st) < 0)
		return -1;
	if (!strncmp(name, HOME_DIR, sizeof HOME_DIR - 1) || !strcmp(name, "/private")) {
		st->st_uid = geteuid();
		st->st_mode &= ~(S_IWGRP | S_IWOTH);
	}
	return 0;
}

int phe_link(const char *from, const char *to)
{
	(void)from;
	(void)to;
	errno = ENOSYS;
	return -1;
}

void phe_sshd_log(int priority, const char *fmt, const char *text)
{
	char line[200];

	(void)priority;
	(void)fmt;					// dropbear always gives "%s"
	snprintf(line, sizeof line, "PH: [sshd] %s", text);
	phe_debug_text(line);
}

static void say(const char *what, int n)
{
	char line[160];

	snprintf(line, sizeof line, "PH: [sshd] %s %d", what, n);
	phe_debug_text(line);
}

// ---- keys
// A public key is fields with their lengths in front, the first is the type: a key that lost a part on its way does not add up
static int whole_key(const char *type, const char *text)
{
	static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	static unsigned char key[4096];
	size_t n = 0, at = 0, fields = 0, len = strlen(text);
	unsigned long bits = 0;
	int have = 0;

	if (!len || len % 4 || len / 4 * 3 > sizeof key)
		return 0;
	if (text[len - 1] == '=' && text[--len - 1] == '=')
		len--;
	while (len--) {
		const char *d = strchr(digits, *text++);
		if (!d || !*d)
			return 0;
		bits = (bits << 6 | (unsigned long)(d - digits)) & 0xffffff;
		if ((have += 6) >= 8)
			key[n++] = (unsigned char)(bits >> (have -= 8));
	}
	while (n - at >= 4) {
		size_t part = (size_t)key[at] << 24 | key[at + 1] << 16 | key[at + 2] << 8 | key[at + 3];
		at += 4;
		if (part > n - at || (!fields && (part != strlen(type) || memcmp(key + at, type, part))))
			return 0;
		at += part;
		fields++;
	}
	return at == n && fields >= (strcmp(type, "ssh-ed25519") ? 3 : 2);
}

static int add_key(int argc, char **argv)
{
	FILE *f;
	int i;

	if (!phe_sshd_trusted()) {
		fputs("sshd: the program that started this one may not change the device's data\n", stderr);
		return 1;
	}
	if (argc < 4 || (strncmp(argv[2], "ssh-", 4) && strncmp(argv[2], "ecdsa-", 6) && strncmp(argv[2], "sk-", 3))) {
		fputs("use: sshd add-key KEYTYPE KEY [COMMENT] (the line of an id_*.pub file)\n", stderr);
		return 2;
	}
	if (!whole_key(argv[2], argv[3])) {
		fputs("sshd: this is not a whole key\n", stderr);
		return 1;
	}
	mkdir(HOME_DIR, 0700);
	if (!(f = fopen(KEY_FILE, "a"))) {
		perror("sshd: " KEY_FILE);
		return 1;
	}
	for (i = 2; i < argc; i++)
		fprintf(f, "%s%s", i > 2 ? " " : "", argv[i]);
	fputc('\n', f);
	if (fclose(f)) {
		perror("sshd: " KEY_FILE);
		return 1;
	}
	return 0;
}

static int list_keys(void)
{
	static char line[4096];
	FILE *f = fopen(KEY_FILE, "r");
	int n = 0;

	if (f) {
		while (fgets(line, sizeof line, f)) {
			char *type = strtok(line, " \r\n"), *key = strtok(0, " \r\n"), *comment = strtok(0, "\r\n");
			if (!type || !key)
				continue;
			printf("%s ...%s %s\n", type, strlen(key) > 12 ? key + strlen(key) - 12 : key, comment ? comment : "");
			n++;
		}
		fclose(f);
	}
	if (!n)
		puts("no key: nobody can log in");
	return 0;
}

// An image can bring the keys of its owner: they count as long as no key is stored on the device
static void first_keys(void)
{
	char part[512];
	size_t n;
	FILE *to, *from = fopen(KEY_FILE, "r");

	if (from || !(from = fopen(ROM_KEYS, "r"))) {
		if (from)
			fclose(from);
		return;
	}
	if ((to = fopen(KEY_FILE, "w")) != 0) {
		while ((n = fread(part, 1, sizeof part, from)) > 0)
			fwrite(part, 1, n, to);
		if (fclose(to))
			unlink(KEY_FILE);
	}
	fclose(from);
}

// ---- the listener
static int listen_on(int port)
{
	struct sockaddr_in a;
	int on = 1, s = socket(AF_INET, SOCK_STREAM, 0);

	if (s < 0)
		return -1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 5) < 0) {
		const int e = errno;
		close(s);
		errno = e;
		return -1;
	}
	fcntl(s, F_SETFD, FD_CLOEXEC);
	return s;
}

static int serve(int port)
{
	char *const args[] = { "sshd", "-i", "-R", "-s", "-j", "-k", "-D", HOME_DIR, 0 };
	int s, c, r, st, sessions = 0, told = 0;
	posix_spawn_file_actions_t fa;
	pid_t pid;

	mkdir(HOME_DIR, 0700);
	mkdir(USER_DIR, 0777);			// a new drive has none yet: a login would begin in /
	first_keys();
	for (;;) {
		while ((s = listen_on(port)) < 0) {		// no network yet
			if (!told++)
				say("cannot listen yet, error", errno);
			sleep(5);
		}
		told = 0;
		say("waiting for connections on port", port);
		for (;;) {
			c = accept(s, 0, 0);
			while (waitpid(-1, &st, WNOHANG) > 0)
				sessions--;
			if (c < 0) {
				say("accept: error", errno);
				break;				// the network went away: listen again
			}
			if (sessions >= MAX_SESSIONS) {
				say("refused, sessions running:", sessions);
				close(c);
				continue;
			}
			posix_spawn_file_actions_init(&fa);
			posix_spawn_file_actions_adddup2(&fa, c, 0);
			r = posix_spawn(&pid, "sshd", &fa, 0, args, environ);
			posix_spawn_file_actions_destroy(&fa);
			if (r)
				say("session not started, error", r);
			else
				sessions++;
			close(c);
		}
		close(s);
		sleep(2);
	}
}

int phe_tool_main(int argc, char **argv)
{
	int port = 22;

	if (argc > 1 && !strcmp(argv[1], "-i"))
		return phe_session_main(argc, argv);
	if (argc > 1 && !strcmp(argv[1], "add-key"))
		return add_key(argc, argv);
	if (argc > 1 && !strcmp(argv[1], "list-keys"))
		return list_keys();
	if (argc > 1 && !strcmp(argv[1], "remove-keys")) {
		if (phe_sshd_trusted())
			return unlink(KEY_FILE) < 0 && errno != ENOENT;
		fputs("sshd: the program that started this one may not change the device's data\n", stderr);
		return 1;
	}
	if (argc == 3 && !strcmp(argv[1], "-p"))
		port = atoi(argv[2]);
	else if (argc > 1)
		port = 0;
	if (port <= 0 || port > 65535) {
		fputs("use: sshd [-p PORT] | sshd add-key KEYTYPE KEY [COMMENT] | sshd list-keys | sshd remove-keys\n", stderr);
		return 2;
	}
	return serve(port);
}
