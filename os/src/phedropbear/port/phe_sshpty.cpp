// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sshpty.cpp -- the terminal of an SSH session (dropbear's sshpty.h): a terminal of phettyd without a shell, whose programs are the ones sshd
// starts. dropbear waits with select(), so each direction is a pipe with a thread of ours at its other end. A third thread per program waits for
// its end: a terminal's last output is delivered first, then dropbear hears of it (there is no SIGCHLD).
#include <e32std.h>
#include <e32debug.h>
#include <fcntl.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../../phetty/phetty.h"

extern "C" {
int phe_cloexec_pipe(int fd[2]);
void phe_child_ended(void);
void dropbear_log(int priority, const char* format, ...);
}

const TInt KPtys = 4;				// terminals of one connection
const TInt KStack = 0x4000;

struct TPty
	{
	RPheTty iTty;				// of the main thread: the terminal goes with this session
	TInt iId;				// 0 = free
	TInt iKeysOut, iKeysIn;			// keys: written by dropbear ("master"), read by the thread
	TInt iTextOut, iTextIn;			// text: written by the thread, read by dropbear
	TInt iPid;
	RThread iWriter;			// terminal -> dropbear
	TRequestStatus iWriterEnd;
	TRequestStatus* volatile iEnded;	// the writer waits for it: the program has ended
	};
static TPty gPty[KPtys];

static TInt KeysThread(TAny* aPty)		// dropbear -> terminal; ends when dropbear closes its end
	{
	TPty& p = *(TPty*)aPty;
	const TInt fd = p.iKeysIn, id = p.iId;
	RPheTty tty;
	TBuf8<256> b;
	TInt r = tty.ConnectNoStart();
	while (r == KErrNone)
		{
		const TInt n = read(fd, (TUint8*)b.Ptr(), b.MaxLength());
		if (n <= 0)
			break;
		b.SetLength(n);
		r = tty.Bytes(id, b);
		}
	tty.Close();
	close(fd);
	return r;
	}

static TInt TextThread(TAny* aPty)		// terminal -> dropbear
	{
	TPty& p = *(TPty*)aPty;
	const TInt fd = p.iTextOut, id = p.iId;
	RPheTty tty;
	TBuf8<4 + 2048> b;
	TUint32 from = 0;
	TRequestStatus ended = KRequestPending, rs;
	p.iEnded = &ended;
	RThread::Rendezvous(KErrNone);
	TInt r = tty.ConnectNoStart();
	TBool last = EFalse;
	while (r == KErrNone)
		{
		tty.Read(id, b, from, !last, rs);
		if (last)
			User::WaitForRequest(rs);
		else
			{
			User::WaitForRequest(rs, ended);
			if (ended != KRequestPending)
				{
				last = ETrue;
				if (rs == KRequestPending)
					tty.ReadCancel();
				User::WaitForRequest(rs);
				if (rs.Int() < 4)
					continue;		// cancelled: what is left comes without waiting
				}
			}
		r = rs.Int() < 0 ? rs.Int() : KErrNone;
		if (r != KErrNone || b.Length() < 4)
			break;
		Mem::Copy(&from, b.Ptr(), 4);
		const TInt n = b.Length() - 4;
		from += n;
		if (n == 0 && last)
			break;
		for (TInt done = 0; done < n; )
			{
			const TInt w = write(fd, b.Ptr() + 4 + done, n - done);
			if (w <= 0)
				{
				r = KErrDisconnected;
				break;
				}
			done += w;
			}
		}
	tty.Close();
	close(fd);
	if (!last)
		User::WaitForRequest(ended);		// its memory is this stack
	return r;
	}

static TInt WatchThread(TAny* aPid)		// aPid: the process, or -1 - index of its terminal
	{
	TInt pid = (TInt)(TIntPtr)aPid;
	TPty* pty = pid < 0 ? &gPty[-1 - pid] : NULL;
	if (pty)
		pid = pty->iPid;
	RThread::Rendezvous(KErrNone);
	RProcess p;
	if (p.Open(TProcessId((TUint)pid)) == KErrNone)
		{
		TRequestStatus s;
		p.Logon(s);
		User::WaitForRequest(s);
		p.Close();
		}
	if (pty)
		{
		TRequestStatus end;
		pty->iWriter.Logon(end);
		TRequestStatus* e = pty->iEnded;
		pty->iWriter.RequestComplete(e, KErrNone);
		User::WaitForRequest(end);
		pty->iPid = 0;
		}
	phe_child_ended();
	return KErrNone;
	}

static TInt Start(TThreadFunction aFunction, TAny* aArg, RThread* aKeep = NULL)
	{
	RThread t;
	TInt r = t.Create(KNullDesC, aFunction, KStack, NULL, aArg);	// the heap of this thread
	if (r != KErrNone)
		return r;
	TRequestStatus s;
	if (aKeep)
		t.Rendezvous(s);
	t.Resume();
	if (aKeep)
		{
		User::WaitForRequest(s);
		*aKeep = t;
		}
	else
		t.Close();
	return KErrNone;
	}

extern "C" {

void phe_watch_child(int pid, void (*)(int))
	{
	Start(WatchThread, (TAny*)(TIntPtr)pid);
	}

int pty_allocate(int* master, int* slave, char* name, int len)
	{
	TInt i = 0;
	while (i < KPtys && gPty[i].iId)
		i++;
	if (i == KPtys)
		return 0;
	TPty& p = gPty[i];
	TInt r = p.iTty.Connect();
	if (r == KErrNone)
		r = p.iTty.New(0, 0, EPheShellNone);
	if (r <= 0)
		{
		RDebug::Printf("PH: [sshd] no terminal: %d", r);
		p.iTty.Close();
		return 0;
		}
	int keys[2], text[2];
	if (phe_cloexec_pipe(keys) < 0)
		{
		p.iTty.Close();
		return 0;
		}
	if (phe_cloexec_pipe(text) < 0)
		{
		close(keys[0]);
		close(keys[1]);
		p.iTty.Close();
		return 0;
		}
	p.iId = r;
	p.iPid = 0;
	p.iKeysIn = keys[0];
	p.iKeysOut = keys[1];
	p.iTextIn = text[0];
	p.iTextOut = text[1];
	Start(TextThread, &p, &p.iWriter);
	Start(KeysThread, &p);
	*master = p.iKeysOut;
	*slave = -2 - i;			// PHE_PTY_SLAVE: the child's standard descriptors are this terminal
	snprintf(name, len, "/dev/pts/%d", i);
	return 1;
	}

void phe_pty_ends(int master, int* readfd, int* writefd, int* maxfd)
	{
	for (TInt i = 0; i < KPtys; i++)
		if (gPty[i].iId && gPty[i].iKeysOut == master)
			{
			*writefd = master;
			*readfd = gPty[i].iTextIn;
			if (*maxfd < *readfd)
				*maxfd = *readfd;
			fcntl(*readfd, F_SETFL, fcntl(*readfd, F_GETFL, 0) | O_NONBLOCK);
			fcntl(master, F_SETFL, fcntl(master, F_GETFL, 0) | O_NONBLOCK);
			}
	}

void phe_pty_child(int index, int pid)
	{
	TPty& p = gPty[index];
	p.iPid = pid;
	const TInt r = p.iTty.Adopt(p.iId, (TUint)pid);
	if (r != KErrNone)
		RDebug::Printf("PH: [sshd] terminal %d for process %d: %d", p.iId, pid, r);
	Start(WatchThread, (TAny*)(TIntPtr)(-1 - index));
	}

void pty_release(const char* name)
	{
	const TInt i = name[strlen(name) - 1] - '0';
	if (i < 0 || i >= KPtys || !gPty[i].iId)
		return;
	TPty& p = gPty[i];
	p.iTty.Close();				// the terminal goes with it, and phettyd hangs up on the programs that still run on it
	p.iWriter.Close();
	p.iId = 0;
	}

void pty_make_controlling_tty(int*, const char*)
	{
	}

void pty_setowner(struct passwd*, const char*)
	{
	}

void pty_change_window_size(int master, int row, int col, int, int)
	{
	for (TInt i = 0; i < KPtys; i++)
		if (gPty[i].iId && gPty[i].iKeysOut == master)
			gPty[i].iTty.Resize(gPty[i].iId, col, row);
	}

int phe_sshd_trusted(void)
	{
	return User::CreatorHasCapability(ECapabilityWriteDeviceData) ? 1 : 0;
	}

void phe_debug_text(const char* text)
	{
	RDebug::Printf("%s", text);
	}
}
