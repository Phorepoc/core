# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""mkswi.py -- regenerate OUR install server sources from the RCL_3 baseline (src/phorepoc/swi): installserver.mmp (pointing at the
baseline for every file but installmachine.cpp) and installmachine.cpp with the Phorepoc DEVELOPER MODE.

Developer mode (a dev device, signing handling undecided -> verification OFF by default, like
RomPatcher's install-server patch): `PhorepocDevMode = true` in Z:\\system\\data\\swipolicy.ini (config/swi/)
makes the install server treat every package as validated to a trust anchor (protected UIDs/SIDs/VIDs, protected dirs and
eclipsing all follow the trust status) and grant every capability the package's binaries request. `false` = stock Symbian
behaviour. The key is read by the install server itself (no change to the securitymanager DLL or its exports).

    py src/phorepoc/swi/mkswi.py      # rewrites installserver.mmp + installmachine.cpp + securityinfo.cpp here; fails loudly if an anchor moved
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
# output dir named like the package: emitter/mmp.py variant_for() picks the S60 product variant (SYMBIAN_UNIVERSAL_INSTALL_FRAMEWORK...)
# by the oss.FCL.sf.mw. path
OUT = os.path.join(HERE, "oss.FCL.sf.mw.appinstall-group")
os.makedirs(OUT, exist_ok=True)
SWI = os.path.join(REPO, "baseline", "symbian-rcl3", "oss.FCL.sf.mw.appinstall", "installationservices", "swi")
REL = os.path.relpath(SWI, OUT).replace("\\", "/")

# ---- installserver.mmp: baseline-relative paths re-rooted; installmachine.cpp from here
mmp = open(os.path.join(SWI, "group", "installserver.mmp"), encoding="utf-8", errors="replace").read()
def reroot(m):
    kw, path = m.group(1), m.group(2)
    if path == ".":
        return f"{kw} {REL}/group"
    return f"{kw} {REL}/group/{path}" if not path.startswith("/") else m.group(0)
mmp = re.sub(r"^(SOURCEPATH|USERINCLUDE)[ \t]+(\S+)", reroot, mmp, flags=re.M | re.I)
assert re.search(r"^SOURCE installmachine\.cpp\s*$", mmp, re.M), "installmachine.cpp not in installserver.mmp"
mmp = re.sub(r"^SOURCE installmachine\.cpp\s*$", "// SOURCE installmachine.cpp  -- OURS copy below (Phorepoc developer mode)", mmp, flags=re.M)
assert re.search(r"^SOURCE securityinfo\.cpp\s*$", mmp, re.M), "securityinfo.cpp not in installserver.mmp"
mmp = re.sub(r"^SOURCE securityinfo\.cpp\s*$", "// SOURCE securityinfo.cpp  -- OURS copy below (VFPv3 runs VFPv2 code)", mmp, flags=re.M)
assert re.search(r"^SOURCE installationprocessor\.cpp\s*$", mmp, re.M), "installationprocessor.cpp not in installserver.mmp"
mmp = re.sub(r"^SOURCE installationprocessor\.cpp\s*$", "// SOURCE installationprocessor.cpp  -- OURS copy below (64 KB hash reads)", mmp, flags=re.M)
assert re.search(r"^SOURCE sidcache\.cpp\s*$", mmp, re.M), "sidcache.cpp not in installserver.mmp"
mmp = re.sub(r"^SOURCE sidcache\.cpp\s*$", "// SOURCE sidcache.cpp  -- OURS copy below (rebuilt for a new ROM)", mmp, flags=re.M)
assert re.search(r"^SOURCE installserver\.cpp\s*$", mmp, re.M), "installserver.cpp not in installserver.mmp"
mmp = re.sub(r"^SOURCE installserver\.cpp\s*$", "// SOURCE installserver.cpp  -- OURS copy below (replaced code is given up)", mmp, flags=re.M)
mmp += "\n// Phorepoc (src/phorepoc/swi/mkswi.py): the install machine with the developer mode\nSOURCEPATH .\nSOURCE installmachine.cpp\nSOURCE securityinfo.cpp\nSOURCE installationprocessor.cpp\nSOURCE sidcache.cpp\nSOURCE installserver.cpp\n"
# the [SWI] trace (DEBUG_PRINTF, RDebug) in release builds too: OUR log.h first on the include path + PHOREPOC_SWI_TRACE.
# Without it an install that fails says only KSWInstErrGeneralError (-30478) and the reason is lost.
first = re.search(r"^USERINCLUDE\b", mmp, re.M | re.I)
assert first, "no USERINCLUDE in installserver.mmp"
mmp = mmp[:first.start()] + "USERINCLUDE .   // Phorepoc: log.h with the release-build trace\nMACRO PHOREPOC_SWI_TRACE\n" + mmp[first.start():]
log = open(os.path.join(SWI, "inc", "log.h"), encoding="utf-8", errors="replace").read()
assert log.count("#ifdef _DEBUG") == 1, "log.h _DEBUG anchor moved"
log = log.replace("#ifdef _DEBUG", "#if defined(_DEBUG) || defined(PHOREPOC_SWI_TRACE)   // Phorepoc: the trace in release builds", 1)
old = "#define DEBUG_CODE_SECTION(a) TRAP_IGNORE({ a; }) "
assert old in log, "log.h DEBUG_CODE_SECTION anchor moved"
log = log.replace(old, "#ifdef _DEBUG\n" + old + "\n#else\n#define DEBUG_CODE_SECTION(a)   // Phorepoc: debug-only code stays debug-only\n#endif", 1)
# short lines: the board's debug log keeps 160 characters of a user print; the time stamp + full source path took most of them
for b in ("buffer", "header"):
    old = b + ".AppendFormat(KSwiLineFileFormat, now.Int64(), aLine, aFile);"
    assert log.count(old) == 1, "log.h " + b + " format anchor moved"
    log = log.replace(old, b + ".AppendFormat(_L8(\"%d: \"), aLine);   // Phorepoc: \"<source line>: \" only", 1)
# RDebug::Printf/Print (DebugPrint mode 0), as the rest of the board's diagnostics
assert log.count("RDebug::RawPrint(buffer);") == 2, "log.h RawPrint anchors moved"
log = log.replace("RDebug::RawPrint(buffer);", "RDebug::Printf(\"%S\", &buffer);   // Phorepoc: mode 0 reaches the debug log", 1)
log = log.replace("RDebug::RawPrint(buffer);", "RDebug::Print(_L(\"%S\"), &buffer);   // Phorepoc: mode 0 reaches the debug log", 1)
open(os.path.join(OUT, "log.h"), "w", newline="\n").write(
    "// log.h -- GENERATED by src/phorepoc/swi/mkswi.py from the RCL_3 baseline: DEBUG_PRINTF also under PHOREPOC_SWI_TRACE\n" + log)
open(os.path.join(OUT, "installserver.mmp"), "w", newline="\n").write(
    "// installserver.mmp -- GENERATED by src/phorepoc/swi/mkswi.py from the RCL_3 baseline (do not edit)\n" + mmp)

# ---- installmachine.cpp
src = open(os.path.join(SWI, "source", "swis", "server", "installmachine.cpp"), encoding="utf-8", errors="replace").read()
HELPER = r'''
// ---- Phorepoc developer mode (src/phorepoc/swi/mkswi.py) -----------------------------------------------------------------
// `PhorepocDevMode = true` in the SWI policy file: every package is trusted and granted what it asks for. Read once.
static TBool PhorepocDevModeL()
	{
	static TInt cached = -1;
	if (cached >= 0)
		return cached;
	cached = 0;
	RFs fs;
	if (fs.Connect() != KErrNone)
		return EFalse;
	RFile f;
	if (f.Open(fs, _L("z:\\system\\data\\swipolicy.ini"), EFileRead | EFileShareReadersOnly) == KErrNone)
		{
		TInt size = 0;
		f.Size(size);
		HBufC8* buf = HBufC8::New(size);
		if (buf)
			{
			TPtr8 p = buf->Des();
			if (f.Read(p) == KErrNone)
				{
				_LIT8(KKey, "PhorepocDevMode");
				TInt at = p.FindF(KKey);
				if (at >= 0)
					{
					TPtrC8 rest = p.Mid(at + KKey().Length());
					TInt eol = rest.Locate('\n');
					if (eol >= 0)
						rest.Set(rest.Left(eol));
					_LIT8(KTrue, "true");
					cached = rest.FindF(KTrue) >= 0 ? 1 : 0;
					}
				}
			delete buf;
			}
		f.Close();
		}
	fs.Close();
	return cached;
	}
'''
anchor = "// Handle signature and certificate validation errors\nCInstallMachine::TState* CInstallMachine::TVerifyControllerState::CompleteL()"
assert anchor in src, "TVerifyControllerState::CompleteL anchor moved"
src = src.replace(anchor, HELPER + "\n" + anchor, 1)

old = "\t// check what was the result of validation\n\tswitch (iInstallMachine.iSigValidationResult)\n\t\t{"
assert old in src, "signature switch anchor moved"
src = src.replace(old,
    "\t// Phorepoc developer mode: whatever the signature result, the package is trusted (as if validated to an anchor)\n"
    "\tif (PhorepocDevModeL())\n"
    "\t\t{\n"
    "\t\tDEBUG_PRINTF2(_L8(\"Install Machine - Phorepoc developer mode: signature result %d treated as trusted\"), iInstallMachine.iSigValidationResult);\n"
    "\t\tiInstallMachine.SetTrust(ESisPackageCertificateChainValidatedToTrustAnchor);\n"
    "\t\tiInstallMachine.SetValidationStatus(EValidatedToAnchor);\n"
    "\t\treturn static_cast<TState*>(&iInstallMachine.iCheckPrerequisitesState);   // (no OCSP: nothing to revoke)\n"
    "\t\t}\n" + old, 1)

old = "void CInstallMachine::CheckAndGrantCapabilitiesL(RPointerArray<CFileDescription>& aFilesToCapabilityCheck)\n\t{"
assert old in src, "CheckAndGrantCapabilitiesL anchor moved"
src = src.replace(old, old +
    "\n\tif (PhorepocDevModeL())   // Phorepoc developer mode: every requested capability is granted\n"
    "\t\t{\n"
    "\t\t(void)aFilesToCapabilityCheck;\n"
    "\t\treturn;\n"
    "\t\t}", 1)
open(os.path.join(OUT, "installmachine.cpp"), "w", newline="\n").write(
    "// installmachine.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 install machine + the Phorepoc developer mode\n" + src)

# ---- securityinfo.cpp (also built into sisregistryclient and plan: registry/components.py _SWISEC): an executable built for
# VFPv2 was refused unless the HAL reports exactly VFPv2 (KErrWrongHeaderFormat, -10258); a VFPv3 CPU (EFpTypeVFPv3 /
# EFpTypeVFPv3D16 from K::FloatingPointTypes) executes VFPv2 code and the loader takes it
src = open(os.path.join(SWI, "source", "swis", "server", "securityinfo.cpp"), encoding="utf-8", errors="replace").read()
old = "\t\tif (VFPHardware!=EFpTypeVFPv2 && info.iHardwareFloatingPoint==EFpTypeVFPv2)"
assert old in src, "VFP check anchor moved"
src = src.replace(old,
    "\t\tif (VFPHardware!=EFpTypeVFPv2 && VFPHardware!=EFpTypeVFPv3 && VFPHardware!=EFpTypeVFPv3D16\n"
    "\t\t\t&& info.iHardwareFloatingPoint==EFpTypeVFPv2)", 1)
open(os.path.join(OUT, "securityinfo.cpp"), "w", newline="\n").write(
    "// securityinfo.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + a VFPv3 CPU takes VFPv2 executables\n" + src)
# ---- sisregistrycache.cpp (registry/components.py sisregistryserver: drop + extra): after a firmware update the stock server
# refreshes the ROM entries whose stub is still on Z: but KEEPS the ones whose stub is gone. A package that left the ROM (the
# WebKit engine of the early images, now a Catalogue SIS) then stays registered as built into ROM, and installing its SIS fails
# with KErrInvalidUpgrade (-10256; the Catalogue shows -30483). A firmware update now also drops the ROM entries no stub registered.
src = open(os.path.join(SWI, "source", "sisregistry", "server_legacy", "sisregistrycache.cpp"), encoding="utf-8", errors="replace").read()
old = "void CSisRegistryCache::BuildRomListL()\n\t{\n"
assert old in src, "BuildRomListL anchor moved"
src = src.replace(old, "static RArray<TUid>* gPhRomStubUids = NULL;   // Phorepoc: the UIDs the stubs of this ROM registered\n\n" + old +
    "\tRArray<TUid> romStubUids;\n\tCleanupClosePushL(romStubUids);\n\tgPhRomStubUids = &romStubUids;\n", 1)
old = "\tCleanupStack::PopAndDestroy(&romRegistryPath);\n\t}\n\t\nvoid CSisRegistryCache::RegisterInRomControllerL"
assert old in src, "BuildRomListL end anchor moved"
src = src.replace(old,
    "\tCleanupStack::PopAndDestroy(&romRegistryPath);\n"
    "\tgPhRomStubUids = NULL;\n"
    "\tif (isFwUpdated)   // Phorepoc: a ROM entry whose stub left the ROM is dropped\n"
    "\t\t{\n"
    "\t\tfor (TInt i = iTokens.Count() - 1; i >= 0; --i)\n"
    "\t\t\t{\n"
    "\t\t\tif (romStubUids.Find(iTokens[i]->Uid()) != KErrNotFound)\n"
    "\t\t\t\tcontinue;\n"
    "\t\t\tCSisRegistryObject* obj = NULL;\n"
    "\t\t\tTRAPD(e, obj = ObjectL(iTokens[i]->Uid(), iTokens[i]->Index()));\n"
    "\t\t\tif (e != KErrNone || !obj)\n"
    "\t\t\t\tcontinue;\n"
    "\t\t\tCleanupStack::PushL(obj);\n"
    "\t\t\tif (obj->Trust() == ESisPackageBuiltIntoRom)\n"
    "\t\t\t\t{\n"
    "\t\t\t\tDEBUG_PRINTF2(_L8(\"Sis Registry Server - ROM entry 0x%08x has no stub in this ROM: removed\"), obj->Uid().iUid);\n"
    "\t\t\t\tTRAP(e, RemoveRegistryEntryL(*obj, *iIntegrityService));\n"
    "\t\t\t\t}\n"
    "\t\t\tCleanupStack::PopAndDestroy(obj);\n"
    "\t\t\t}\n"
    "\t\t}\n"
    "\tCleanupStack::PopAndDestroy(&romStubUids);\n"
    "\t}\n\t\nvoid CSisRegistryCache::RegisterInRomControllerL", 1)
old = "\tTBool overwriteRegEntry = EFalse;\n"
assert old in src, "RegisterInRomControllerL anchor moved"
src = src.replace(old, old + "\tif (gPhRomStubUids)\n\t\tgPhRomStubUids->AppendL(object->Uid());\n", 1)
open(os.path.join(OUT, "sisregistrycache.cpp"), "w", newline="\n").write(
    "// sisregistrycache.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + a firmware update drops ROM entries without a stub\n" + src)
# ---- installationprocessor.cpp: the hash check of every extracted file (CheckHashL, the "Processing Files" state) went through
# CSecurityManager::CalculateHashLC, which reads the file 1 KB per file-server request. Let's Golf 2's 324 MB PAK took 162 s of
# its install in about 316,000 round trips. The hash is now computed here with 64 KB reads (the same digest, the same verdict).
src = open(os.path.join(SWI, "source", "swis", "server", "installationprocessor.cpp"), encoding="utf-8", errors="replace").read()
old = ("\tCFileSisDataProvider* fileDataProvider=CFileSisDataProvider::NewLC(Fs(), aCurrentFileName);\n"
       "\tTBool hashIsValid=iSecurityManager.VerifyFileHashL(*fileDataProvider,hash);\n"
       "\tCleanupStack::PopAndDestroy(fileDataProvider);\n")
assert old in src, "CheckHashL anchor moved"
src = src.replace(old,
    "\t// Phorepoc: 64 KB reads (securitymanager's CalculateHashLC reads 1 KB per file-server request: 162 s for a 324 MB file)\n"
    "\tRFile file;\n"
    "\tUser::LeaveIfError(file.Open(Fs(), aCurrentFileName, EFileRead | EFileShareReadersOnly));\n"
    "\tCleanupClosePushL(file);\n"
    "\tCMessageDigest* digest = CMessageDigestFactory::NewDigestLC(hash.Algorithm());\n"
    "\tHBufC8* buffer = HBufC8::NewLC(0x10000);\n"
    "\tTPtr8 bufferPtr(buffer->Des());\n"
    "\tfor (;;)\n"
    "\t\t{\n"
    "\t\tUser::LeaveIfError(file.Read(bufferPtr));\n"
    "\t\tif (bufferPtr.Length() == 0)\n"
    "\t\t\tbreak;\n"
    "\t\tdigest->Update(bufferPtr);\n"
    "\t\t}\n"
    "\tTBool hashIsValid = digest->Final().Compare(hash.Data()) == 0;\n"
    "\tCleanupStack::PopAndDestroy(3, &file);   // buffer, digest, file\n", 1)
open(os.path.join(OUT, "installationprocessor.cpp"), "w", newline="\n").write(
    "// installationprocessor.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + the file hash check reads 64 KB at a time\n" + src)
# ---- sidcache.cpp: the install server's list of the ROM's SIDs (an EXE whose SID a ROM EXE has may not install unless trusted to
# eclipse) is persisted in <sys>:\private\101f7295\sidcache.cache and, in RCL_3, never rebuilt: after a ROM change it still names
# the OLD ROM's EXEs (a disk once booted with Proteus in Z: refused proteus.sis: cpuhandler_arm.exe, KErrAlreadyExists). It is now
# kept with a copy of the ROM's Z:\resource\versions\sw.txt (one per ROM build, tools/sw_version.py) and dropped when they differ.
src = open(os.path.join(SWI, "source", "swis", "server", "sidcache.cpp"), encoding="utf-8", errors="replace").read()
old = ("\t\tRFile sidCacheFile;\n"
       "\t\tTInt err = sidCacheFile.Open(fs, sidCacheFileName, EFileStream|EFileRead);\n")
assert src.count(old) == 1, "sidcache.cpp ConstructL anchor moved"
src = src.replace(old,
    "\t\t// Phorepoc: the cache describes one ROM. Its sw.txt is kept beside it (sidcache.ver); another ROM = rebuild the cache\n"
    "\t\t{\n"
    "\t\t_LIT(KPhSwVersion, \"z:\\\\resource\\\\versions\\\\sw.txt\");\n"
    "\t\tTFileName verName(sidCacheFileName);\n"
    "\t\tverName.SetLength(verName.Length() - 5);\t// \"cache\" -> \"ver\"\n"
    "\t\tverName.Append(_L(\"ver\"));\n"
    "\t\tTBuf8<256> romVer, keptVer;\n"
    "\t\tRFile verFile;\n"
    "\t\tif (verFile.Open(fs, KPhSwVersion, EFileRead | EFileShareReadersOnly) == KErrNone) { verFile.Read(romVer); verFile.Close(); }\n"
    "\t\tif (verFile.Open(fs, verName, EFileRead) == KErrNone) { verFile.Read(keptVer); verFile.Close(); }\n"
    "\t\tif (romVer != keptVer)\n"
    "\t\t\t{\n"
    "\t\t\tfs.Delete(sidCacheFileName);\n"
    "\t\t\tfs.CreatePrivatePath(iSystemDrive);\n"
    "\t\t\tif (verFile.Replace(fs, verName, EFileWrite) == KErrNone) { verFile.Write(romVer); verFile.Close(); }\n"
    "\t\t\t}\n"
    "\t\t}\n" + old, 1)
open(os.path.join(OUT, "sidcache.cpp"), "w", newline="\n").write(
    "// sidcache.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + the cache is rebuilt for a new ROM\n" + src)
# ---- installserver.cpp: for the first two minutes after the start the loader gives up no code (KLoaderLazyDllDuration), and a program that
# was replaced in that time ran its old code when it was started again. The session ends that time, which the RCL_3 file does for the
# emulator only.
src = open(os.path.join(SWI, "source", "swis", "server", "installserver.cpp"), encoding="utf-8", errors="replace").read()
i = src.index("void CInstallSession::CreateL()")
assert src[i:].count("#ifdef __WINSCW__\n") == 1 and "CancelLazyDllUnload" in src[i:i + 900], "installserver.cpp CreateL anchor moved"
src = src[:i] + src[i:].replace("#ifdef __WINSCW__\n", "#if 1\t// Phorepoc: on every machine; a program that is replaced would run its old code again otherwise\n", 1)
assert src.count('#include "packageremover.h"\n') == 1
src = src.replace('#include "packageremover.h"\n', '#include "packageremover.h"\n#include <e32ldr.h>\n#ifdef SYMBIAN_ENABLE_SPLIT_HEADERS\n#include <e32ldr_private.h>\n#endif\n', 1)
open(os.path.join(OUT, "installserver.cpp"), "w", newline="\n").write(
    "// installserver.cpp -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + an installation makes the loader give up replaced code\n" + src)
# ---- sislauncherserver.cpp, sislaunchersession.cpp (registry/components.py sislauncherserver: drop + extra): to close a program that is
# to be replaced, and to find out whether it runs, the server opens every process there is and gave up at the first one it could not
# open. The kernel lets nobody open a process that is still being loaded (KErrPermissionDenied) and one can end in between
# (KErrNotFound), so an installation failed when some other program happened to start at that moment. Such a process is passed over now.
for name, old, new in (
        ("sislauncherserver.cpp", "\t\t\tUser::LeaveIfError(process.Open(findProcess));\n",
         "\t\t\tif (process.Open(findProcess) != KErrNone)\t// Phorepoc: just being loaded, or gone already\n\t\t\t\tcontinue;\n"),
        ("sislaunchersession.cpp", "\t\tUser::LeaveIfError(process.Open(findProcess));\n",
         "\t\tif (process.Open(findProcess) != KErrNone)\t// Phorepoc: just being loaded, or gone already\n\t\t\tcontinue;\n")):
    src = open(os.path.join(SWI, "source", "sislauncher", "server", name), encoding="utf-8", errors="replace").read()
    assert src.count(old) == 1, name + " anchor moved"
    open(os.path.join(OUT, name), "w", newline="\n").write(
        "// " + name + " -- GENERATED by src/phorepoc/swi/mkswi.py: the RCL_3 file + a process that cannot be opened is passed over\n" + src.replace(old, new, 1))
print("mkswi: installserver.mmp + installmachine.cpp + securityinfo.cpp + sisregistrycache.cpp + installationprocessor.cpp + sidcache.cpp + installserver.cpp + sislauncherserver.cpp + sislaunchersession.cpp written")
