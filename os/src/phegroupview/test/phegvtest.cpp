// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phegvtest.cpp -- OURS: the test client of phorepoc/phegroupview.h. It covers the whole display with a window of its own and shows the live
// pictures of up to four other window groups in it, at half size: what a task switcher or a desktop does.
//   phegvtest [seconds] [pattern]...      e.g.  phegvtest 40 *Clock* *Calendar*
//   phegvtest watch [seconds]             the load lines only
//   phegvtest draw [frames per second]    a window behind all others with something that moves, for two minutes (group "gvdraw")
// Every five seconds in the log: pictures per group and the changed area, the processor time of the window server, ALFRED and this program in
// thousandths of one processor, and the free RAM.
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <w32std.h>
#include <fbs.h>
#include <bitdev.h>
#include <hal.h>
#include <phorepoc/phegroupview.h>

const TInt KMax = 4;

/// The processor time of all threads of a process since the last call
class TLoad
	{
public:
	TLoad() : iMs(User::NTickCount()) { for (TInt i = 0; i < 3; ++i) iLast[i] = Sum(i); }
	void Print()
		{
		const TUint32 now = User::NTickCount();
		const TInt ms = Max(1, (TInt)(now - iMs));
		TInt permille[3];
		for (TInt i = 0; i < 3; ++i)
			{
			const TInt64 t = Sum(i);
			permille[i] = (TInt)((t - iLast[i]) / ms);
			iLast[i] = t;
			}
		iMs = now;
		TInt ram = 0;
		HAL::Get(HAL::EMemoryRAMFree, ram);
		RDebug::Printf("PH: [gvtest] load in 1/1000: window server %d, ALFRED %d, this program %d; free RAM %d kB", permille[0], permille[1], permille[2], ram / 1024);
		}
private:
	static TInt64 Sum(TInt aWho)
		{
		TInt64 sum = 0;
		TPtrC match(aWho == 0 ? _L("*wserv*") : aWho == 1 ? _L("*alfredserver*") : _L(""));
		TFindThread find(aWho == 2 ? _L("*") : match);
		TFullName name;
		const TProcessId self = RProcess().Id();
		while (find.Next(name) == KErrNone)
			{
			RThread t;
			if (t.Open(find) != KErrNone)
				continue;
			RProcess p;
			TTimeIntervalMicroSeconds us(0);
			if (aWho != 2 || (t.Process(p) == KErrNone && p.Id() == self))
				if (t.GetCpuTime(us) == KErrNone)
					sum += us.Int64();
			p.Close();
			t.Close();
			}
		return sum;
		}
	TUint32 iMs;
	TInt64 iLast[3];
	};

struct TShown
	{
	TInt iId;
	TInt iPictures;
	TInt64 iPixels;
	TRect iPlace;
	CFbsBitmap* iBitmaps[2];
	};

// the client's own handle of ALFRED's bitmap: each of the two is opened once
static CFbsBitmap* Bitmap(TShown& aShown, TInt aHandle)
	{
	for (TInt i = 0; i < 2; ++i)
		if (aShown.iBitmaps[i] && aShown.iBitmaps[i]->Handle() == aHandle)
			return aShown.iBitmaps[i];
	CFbsBitmap* b = new CFbsBitmap;
	if (!b || b->Duplicate(aHandle) != KErrNone)
		{
		delete b;
		return NULL;
		}
	// a third handle: ALFRED made new bitmaps (the display turned), the older one goes
	delete aShown.iBitmaps[0];
	aShown.iBitmaps[0] = aShown.iBitmaps[1];
	aShown.iBitmaps[1] = b;
	return b;
	}

// the moving picture: a bar that wanders and a counter
static void DrawL(TInt aRate)
	{
	RWsSession ws;
	User::LeaveIfError(ws.Connect());
	CWsScreenDevice* screen = new (ELeave) CWsScreenDevice(ws);
	User::LeaveIfError(screen->Construct());
	CWindowGc* gc;
	User::LeaveIfError(screen->CreateContext(gc));
	const TSize size = screen->SizeInPixels();
	RWindowGroup group(ws);
	User::LeaveIfError(group.Construct(1, EFalse));
	group.SetName(_L("gvdraw"));
	group.EnableReceiptOfFocus(EFalse);
	group.SetOrdinalPosition(-1);
	RWindow window(ws);
	User::LeaveIfError(window.Construct(group, 2));
	window.SetExtent(TPoint(0, 0), size);
	window.SetBackgroundColor(TRgb(220, 220, 200));
	window.Activate();
	const TInt n = 120 * aRate;
	const TInt h = 60;
	for (TInt i = 0; i < n; ++i)
		{
		const TRect all = i ? TRect(0, size.iHeight / 2 - h, size.iWidth, size.iHeight / 2 + h) : TRect(size);
		window.Invalidate(all);
		window.BeginRedraw(all);
		gc->Activate(window);
		gc->Clear();
		gc->SetPenStyle(CGraphicsContext::ENullPen);
		gc->SetBrushStyle(CGraphicsContext::ESolidBrush);
		gc->SetBrushColor(TRgb(180, 40, 40));
		gc->DrawRect(TRect(TPoint(i * 8 % (size.iWidth - 80), size.iHeight / 2 - h + 10), TSize(80, 2 * h - 20)));
		gc->Deactivate();
		window.EndRedraw();
		ws.Finish();
		User::After(1000000 / aRate);
		}
	RDebug::Printf("PH: [gvtest] draw: %d frames drawn", n);
	delete gc;
	window.Close();
	group.Close();
	delete screen;
	ws.Close();
	}

static void RunL()
	{
	TInt seconds = 40;
	TBuf<256> line;
	User::CommandLine(line);
	TLex lex(line);
	TPtrC word = lex.NextToken();
	if (word.CompareF(_L("watch")) == 0)
		{
		TInt n = 20;
		TLex(lex.NextToken()).Val(n);
		TLoad load;
		for (; n > 0; n -= 5)
			{
			User::After(5000000);
			load.Print();
			}
		return;
		}
	if (word.CompareF(_L("draw")) == 0)
		{
		TInt rate = 10;
		TLex(lex.NextToken()).Val(rate);
		DrawL(Max(1, rate));
		return;
		}
	if (word.Length() && TChar(word[0]).IsDigit())
		{
		TLex(word).Val(seconds);
		word.Set(lex.NextToken());
		}
	User::LeaveIfError(RFbsSession::Connect());
	RWsSession ws;
	User::LeaveIfError(ws.Connect());
	CWsScreenDevice* screen = new (ELeave) CWsScreenDevice(ws);
	User::LeaveIfError(screen->Construct());
	RPheGroupView view;
	const TInt c = view.Connect();
	RDebug::Printf("PH: [gvtest] connect %d", c);
	User::LeaveIfError(c);

	const TSize size = screen->SizeInPixels();
	TShown shown[KMax];
	Mem::FillZ(shown, sizeof(shown));
	TInt n = 0;
	while (n < KMax)
		{
		TInt id = 0;
		const TInt r = ws.FindWindowGroupIdentifier(id, word.Length() ? word : TPtrC(_L("*Clock*")));
		RDebug::Printf("PH: [gvtest] pattern %d: group %d (%d)", n, id, r);
		if (r >= 0)
			{
			shown[n].iId = r;
			const TSize half(size.iWidth / 2 - 8, size.iHeight / 2 - 8);
			shown[n].iPlace = TRect(TPoint(4 + (n & 1) * size.iWidth / 2, 4 + (n >> 1) * size.iHeight / 2), half);
			User::LeaveIfError(view.Subscribe(r));
			++n;
			}
		word.Set(lex.NextToken());
		if (!word.Length())
			break;
		}

	RWindowGroup group(ws);
	User::LeaveIfError(group.Construct(1, ETrue));
	group.EnableReceiptOfFocus(EFalse);
	group.SetOrdinalPosition(0, 1);
	RWindow window(ws);
	User::LeaveIfError(window.Construct(group, 2));
	window.SetExtent(TPoint(0, 0), size);
	window.SetBackgroundColor(TRgb(40, 60, 90));
	window.Activate();
	CWindowGc* gc;
	User::LeaveIfError(screen->CreateContext(gc));
	window.Invalidate();
	window.BeginRedraw();
	gc->Activate(window);
	gc->Clear();
	gc->Deactivate();
	window.EndRedraw();
	ws.Flush();

	RTimer timer;
	User::LeaveIfError(timer.CreateLocal());
	TRequestStatus tick, next;
	TPheGroupPicture pic;
	view.NextPicture(pic, next);
	TLoad load;
	for (TInt t = 0; t < seconds; t += 5)
		{
		timer.After(tick, 5000000);
		for (;;)
			{
			User::WaitForRequest(tick, next);
			if (next == KRequestPending)
				break;
			TInt i = n - 1;
			while (i > 0 && shown[i].iId != pic.iWindowGroupId)
				--i;
			if (next != KErrNone || (pic.iFlags & EPheGroupGone))
				{
				RDebug::Printf("PH: [gvtest] group %d: status %d flags %x", pic.iWindowGroupId, next.Int(), pic.iFlags);
				if (next != KErrNone)
					User::Leave(next.Int());
				}
			else if (CFbsBitmap* b = Bitmap(shown[i], pic.iBitmap))
				{
				if (shown[i].iPictures++ == 0)
					RDebug::Printf("PH: [gvtest] group %d: first picture %dx%d after %u ms", pic.iWindowGroupId, pic.iSize.iWidth, pic.iSize.iHeight, User::NTickCount());
				shown[i].iPixels += pic.iChanged.Width() * pic.iChanged.Height();
				window.Invalidate(shown[i].iPlace);
				window.BeginRedraw(shown[i].iPlace);
				gc->Activate(window);
				gc->DrawBitmap(shown[i].iPlace, b);
				gc->Deactivate();
				window.EndRedraw();
				ws.Finish();
				}
			view.NextPicture(pic, next);
			}
		load.Print();
		for (TInt i = 0; i < n; ++i)
			RDebug::Printf("PH: [gvtest] %d s: group %d: %d pictures, %d kpixels changed", t + 5, shown[i].iId, shown[i].iPictures, (TInt)(shown[i].iPixels / 1000));
		}
	view.CancelNextPicture();
	User::WaitForRequest(next);
	for (TInt i = 0; i < n; ++i)
		{
		delete shown[i].iBitmaps[0];
		delete shown[i].iBitmaps[1];
		}
	view.Close();
	timer.Close();
	delete gc;
	window.Close();
	group.Close();
	delete screen;
	ws.Close();
	RFbsSession::Disconnect();
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RProcess::Rendezvous(KErrNone);
	TRAPD(r, RunL());
	RDebug::Printf("PH: [gvtest] end %d", r);
	delete cleanup;
	return r;
	}
