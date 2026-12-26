// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phefile.cpp -- the file commands beside the serial monitor (phemon.cpp), for an image with a file server and no display:
// "run phefile dir c:\". A program of its own, because the monitor itself has to start without a file server and so may
// not import efsrv. One command per run; the output goes to the kernel's debug port, which is the monitor's serial line.
//
// "check <drive>:" writes a file on the drive, closes it, reads it back and compares it: the test of a new disk driver.
#include <e32std.h>
#include <e32base.h>
#include <e32svr.h>
#include <e32debug.h>
#include <f32file.h>

const TInt KBlock = 0x1000;
static TBuf8<KBlock> gBlock;
static TBuf8<KBlock> gBack;

static void Print(TRefByValue<const TDesC8> aFmt, ...)
	{
	VA_LIST list;
	VA_START(list, aFmt);
	TBuf8<KMaxFileName + 64> b;
	b.AppendFormatList(aFmt, list);
	VA_END(list);
	b.Append(_L8("\r\n"));
	RDebug::RawPrint(b);
	}

static TInt Drives(RFs& aFs)
	{
	TDriveList list;
	TInt r = aFs.DriveList(list);
	for (TInt d = 0; r == KErrNone && d < KMaxDrives; ++d)
		{
		if (!list[d])
			continue;
		TVolumeInfo v;
		TBuf<16> fsName;
		TBuf8<16> fsName8;
		const TInt e = aFs.Volume(v, d);
		if (aFs.FileSystemName(fsName, d) == KErrNone)
			fsName8.Copy(fsName);
		if (e == KErrNone)
			Print(_L8("%c:  %-8S  type %d  %d KB, %d KB free"), 'a' + d, &fsName8, v.iDrive.iType, (TInt)(v.iSize >> 10), (TInt)(v.iFree >> 10));
		else
			Print(_L8("%c:  %-8S  not ready (%d)"), 'a' + d, &fsName8, e);
		}
	return r;
	}

static TInt Dir(RFs& aFs, const TDesC& aPath)
	{
	RDir dir;
	TInt r = dir.Open(aFs, aPath, KEntryAttNormal | KEntryAttMatchMask);
	if (r != KErrNone)
		return r;
	TInt files = 0;
	TEntry e;
	while ((r = dir.Read(e)) == KErrNone)
		{
		TBuf8<KMaxFileName> name;
		name.Copy(e.iName);
		if (e.IsDir())
			Print(_L8("     <dir>  %S"), &name);
		else
			Print(_L8("%10d  %S"), (TInt)e.iSize, &name);
		++files;
		}
	dir.Close();
	Print(_L8("%d entries"), files);
	return r == KErrEof ? KErrNone : r;
	}

static TInt Type(RFs& aFs, const TDesC& aName)
	{
	RFile f;
	TInt r = f.Open(aFs, aName, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone)
		return r;
	do
		{
		r = f.Read(gBlock, 128);					// (one kernel trace line at most)
		if (r == KErrNone && gBlock.Length())
			RDebug::RawPrint(gBlock);
		}
	while (r == KErrNone && gBlock.Length());
	RDebug::RawPrint(_L8("\r\n"));
	f.Close();
	return r;
	}

static TInt Write(RFs& aFs, const TDesC& aName, const TDesC& aText)
	{
	aFs.MkDirAll(aName);
	RFile f;
	TInt r = f.Replace(aFs, aName, EFileWrite);
	if (r != KErrNone)
		return r;
	gBlock.Copy(aText.Left(KBlock));
	r = f.Write(gBlock);
	if (r == KErrNone)
		r = f.Flush();
	f.Close();
	return r;
	}

static TInt Copy(RFs& aFs, const TDesC& aFrom, const TDesC& aTo)
	{
	aFs.MkDirAll(aTo);
	RFile from, to;
	TInt r = from.Open(aFs, aFrom, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone)
		return r;
	r = to.Replace(aFs, aTo, EFileWrite);
	TInt total = 0;
	while (r == KErrNone && (r = from.Read(gBlock)) == KErrNone && gBlock.Length())
		{
		total += gBlock.Length();
		r = to.Write(gBlock);
		}
	if (r == KErrNone)
		r = to.Flush();
	to.Close();
	from.Close();
	if (r == KErrNone)
		Print(_L8("%d bytes"), total);
	return r;
	}

// 64 blocks whose content depends on the block number: a driver that mixes sectors up does not pass
static void Pattern(TDes8& aBuf, TUint32 aBlock)
	{
	aBuf.SetLength(KBlock);
	TUint32 x = aBlock * 2654435761u + 1;
	for (TInt i = 0; i < KBlock; ++i)
		{
		x = x * 1664525u + 1013904223u;
		aBuf[i] = (TUint8)(x >> 24);
		}
	}
static TInt Check(RFs& aFs, const TDesC& aDrive)
	{
	const TInt KBlocks = 64;
	TFileName name(aDrive.Left(2));
	name.Append(_L("\\phefile.tmp"));
	RFile f;
	TInt r = f.Replace(aFs, name, EFileWrite);
	for (TInt i = 0; r == KErrNone && i < KBlocks; ++i)
		{
		Pattern(gBlock, i);
		r = f.Write(gBlock);
		}
	if (r == KErrNone)
		r = f.Flush();
	f.Close();
	if (r != KErrNone)
		{
		aFs.Delete(name);
		return r;
		}
	r = f.Open(aFs, name, EFileRead);
	for (TInt i = KBlocks - 1; r == KErrNone && i >= 0; --i)
		{
		Pattern(gBlock, i);
		r = f.Read(i * KBlock, gBack);
		if (r == KErrNone && gBack != gBlock)
			{
			Print(_L8("block %d differs"), i);
			r = KErrCorrupt;
			}
		}
	f.Close();
	aFs.Delete(name);
	if (r == KErrNone)
		Print(_L8("check ok: %d KB written, read back and compared"), KBlocks * KBlock / 1024);
	return r;
	}

GLDEF_C TInt E32Main()
	{
	TBuf<256> line;
	if (User::CommandLineLength() <= line.MaxLength())
		User::CommandLine(line);
	TLex lex(line);
	const TPtrC cmd = lex.NextToken();
	const TPtrC a = lex.NextToken();
	RFs fs;
	TInt r = fs.Connect();
	if (r != KErrNone)
		{
		Print(_L8("no file server (%d)"), r);
		return r;
		}
	if (cmd == _L("drives"))
		r = Drives(fs);
	else if (cmd == _L("dir") && a.Length())
		r = Dir(fs, a);
	else if (cmd == _L("type") && a.Length())
		r = Type(fs, a);
	else if (cmd == _L("write") && a.Length())
		{
		lex.SkipSpace();
		r = Write(fs, a, lex.Remainder());
		}
	else if (cmd == _L("copy") && a.Length())
		r = Copy(fs, a, lex.NextToken());
	else if (cmd == _L("del") && a.Length())
		r = fs.Delete(a);
	else if (cmd == _L("check") && a.Length() >= 2)
		r = Check(fs, a);
	else
		{
		Print(_L8("phefile drives | dir <path> | type <file> | write <file> <text> | copy <from> <to> | del <file> | check <drive>:"));
		r = KErrArgument;
		}
	if (r != KErrNone)
		Print(_L8("failed (%d)"), r);
	fs.Close();
	return r;
	}
