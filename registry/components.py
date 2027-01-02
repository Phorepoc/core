# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""components -- the registry build_mmp.py builds from.

Key = the LIBRARY stem clients name in their .mmp (`LIBRARY estor.lib` -> "estor").
Fields:
    mmp     path of the REAL 2010 .mmp, relative to <symbian>/symbian-2010
    rom     file name in the ROM / import-block name (default: <key>.dll|.exe by type)
    def     override .def path (relative to <symbian>/symbian-2010) when the abld
            rule can't find it
    defs    extra -D macros          flags   extra g++ flags
    nosrc   True: ignore the mmp SOURCE list (component is extra-only, e.g. a null shim)
    drop    source basenames to leave out (lower-case)
    extra   extra source files (relative to the OS root, see paths.py) -- shims / fill-ins, OURS
    x32_*   x32 (tools/emitter/build_mmp_x32.py) only: x32_mmp replaces mmp, x32_extra replaces extra,
            x32_flags / x32_drop add to flags / drop, x32_real = ignore drop/extra/nosrc (the real
            component on Path C where the older ARM line carries a null shim)
    allow_wsd   True to accept writable static data in a DLL
    static_ctors    True: _E32Dll runs the DLL's .init_array on process attach (needs WSD)
    cdriver     True: compile .c/.C sources with the gcc (C) driver -- g++ builds them as C++
    rdefs       extra -D macros for the resource compiler (rcomp) only
    stack       EXE stack size override (bytes) when the mmp's EPOCSTACKSIZE / the 8K default is too small
    device      True (build_mmp.py, ARM): an image for a stock Symbian loader (RAM-loaded, not XIP) -- C++ exceptions (the release's
                TRAP = try/catch, Leave = throw), the ARM runtime imported from drtaeabi/dfpaeabi/scppnwdl
                (only GCC's personality linked in), euser ordinals of the release .def only, ELF import format,
                the mmp's CAPABILITY / VENDORID / SID in the header

    nga         True: part of the NGA (OpenWF-C) graphics stack -- shipped only in a ROM built with NGA=1
                (tools/x32_rom_args.py); the non-NGA twins (NGA_TWINS) are then left out
    rom_as      the Sys/Bin name an NGA twin is staged under (its rom= is a distinct image file)
    arm_heap_max    build_mmp.py (ARM) EXE heap max override (bytes)

BUILTIN: providers built by their own bespoke scripts (euser/efsrv/hal/efile).
"""
import os

import build_euser_dll as BE
import devlink

G = "oss.FCL.sf.os.graphics"
OSSRV = "oss.FCL.sf.os.ossrv"
PDATA = "oss.FCL.sf.os.persistentdata"
TXT = "oss.FCL.sf.os.textandloc"
CUI = "../symbian-rcl3/oss.FCL.sf.mw.classicui"
CFW = "oss.FCL.sf.os.commsfw"
KHS = "oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/"
_SSM = "oss.FCL.sf.os.devicesrv/sysstatemgmt"
NET = "oss.FCL.sf.os.networkingsrv"
from paths import OS_ROOT, SYMBIAN, BUILD, EPOC32_ROOT  # noqa: E402
from paths import resolve as _resolve_src  # noqa: E402  ("baseline/..." -> the Symbian source)


def extended_def(release_def: str, extra_def: str, out_name: str) -> str:
    """The .def of a component whose later releases exported more than the frozen one: the release's `release_def` (a path
    under the Symbian source) followed by the exports of `extra_def` (a file of this tree, written like a .def), written to
    <build>/defs/<out_name>. The numbers of `extra_def` start after the release's last. Without the source (a machine that
    only reads the registry) the extra file stands alone."""
    base = os.path.join(SYMBIAN, release_def)
    extra = os.path.join(OS_ROOT, extra_def)
    out = os.path.join(BUILD, "defs", out_name)
    try:
        with open(base, encoding="utf-8", errors="replace") as f:     # text mode: CRLF -> LF
            text = f.read().rstrip()
    except OSError:
        return extra
    with open(extra, encoding="utf-8") as f:
        lines = [ln for ln in f.read().splitlines()
                 if ln.strip() and not ln.lstrip().startswith(";") and ln.strip() != "EXPORTS"]
    new = text + "\n" + "\n".join(lines) + "\n"
    try:
        os.makedirs(os.path.dirname(out), exist_ok=True)
        if not os.path.exists(out) or open(out, encoding="utf-8", errors="replace").read() != new:
            tmp = f"{out}.{os.getpid()}"
            with open(tmp, "w", encoding="utf-8", newline="\n") as f:
                f.write(new)
            os.replace(tmp, out)
    except OSError:
        return extra
    return out


BUILTIN = {
    "euser": ("euser.dll", BE.DEF_PATH),
    "efsrv": ("efsrv.dll", devlink.EFSRV_DEF),
    "hal": ("hal.dll", devlink.HAL_DEF),
    "efile": ("efile.exe", devlink.EFILE_DEF),
    # the ARM EABI runtime DLLs every device image imports (RVCT helpers, EHABI + C++ ABI, operator new/delete):
    "drtaeabi": ("drtaeabi.dll", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/eabi/drtaeabiu.def")),
    "dfpaeabi": ("dfpaeabi.dll", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/eabi/dfpaeabiu.def")),
    "scppnwdl": ("scppnwdl.dll", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.kernelhwsrv/kernel/eka/compsupp/eabi/scppnwdlu.def")),
}

_SFVG = "oss.FCL.sf.os.graphics/openvg/openvgrefimplementation/sfopenvg/group/"
_OENV = "oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/"
_PTHR = ("mutex.cpp", "condvar.cpp", "pthread_mutex_unlock.cpp", "pthread_mutex_trylock.cpp", "pthread_mutex_destroy.cpp",
         "pthread_getspecific.cpp", "pthread_key_create.cpp", "pthread_key_delete.cpp", "pthread_once.cpp")   # libpthread_board copies
_ALF = "oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/"
# ALF_LOG=1 phe component build -arch arm alfrenderstage alfappservercore alfdecoderserverclient_real: the release's own RDebug::Print logging
# (alflogger.h _ALF_LOGGING) -- "CAlfRenderStage: ready to rock", connect/bridge steps; per-frame lines too, so first boots only
# OURS SoP64: SOP64_LP64_SHARED=1 builds the 32-bit font/bitmap client libraries with
# the LP64 FBSERV's shared-heap layout (pointer members in 8-byte slots: toolchain/shims/fntstr_sop64) -- the bin32 set
_SOP64SH = (dict(incs_first=["toolchain/shims/fntstr_sop64", "toolchain/shims/fntstr_sop64/uc"], arm_incs_first=True,
                 defs=["__SOP64_LP64_SHARED__"]) if os.environ.get("SOP64_LP64_SHARED") == "1" else {})
# the area for large bitmaps had 64 MB instead of 256 MB on every device with 512 MB of memory or more
_FBSPILE = dict(drop=["PILE.CPP"], extra=["toolchain/shims/fbs_pile/PILE.CPP"],
                flags=["-iquote", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.graphics/fbs/fontandbitmapserver/sfbs")])
_BITGDI_FONT = dict(drop=["FONTBMP.CPP"], extra=["toolchain/shims/gdi_font/FONTBMP.CPP"])
_DIRECTGDI_FONT = dict(drop=["directgdifont.cpp"], extra=["toolchain/shims/gdi_font/directgdifont.cpp"])
# ... and the same layout as "<name>_sop64" twins, built in every 32-bit ARM build (so the published 32-bit layer carries
# them): the 64-bit image's 32-bit library set stages each under its plain name
_SOP64TWIN = dict(arm_only=True, arm32_only=True, incs_first=["toolchain/shims/fntstr_sop64", "toolchain/shims/fntstr_sop64/uc"],
                  arm_incs_first=True, defs=["__SOP64_LP64_SHARED__"])
_ALFLOG = dict(defs=["_ALF_LOGGING"]) if os.environ.get("ALF_LOG") == "1" else {}
_ALFRC = os.environ.get("ALF_RC", "c")
# ALF_TRACE (default on; =0 off): toolchain/shims/alf_fix/ph_alflog.h force-included -- the __ALFLOGSTRING* lifecycle lines become
# throttled "PH: alf: ..." RDebug::Printf lines (the kernel log keeps only PH: lines); + the *_ph.cpp wrappers that add PH: lines
# at the alf server start, the alfredserver thread and the compositor stage construction. WSD: the per-site counters.
_ALFTRACE = os.environ.get("ALF_TRACE") != "0"
_AG = "toolchain/shims/alf_fix/gen/"
_SWISEC = dict(drop=["securityinfo.cpp"], extra=["src/phorepoc/swi/oss.FCL.sf.mw.appinstall-group/securityinfo.cpp"])   # a VFPv3 CPU takes VFPv2 executables (mkswi.py)
# ALF_QUIET=1 (with ALF_TRACE on, the default): the same *_ph sources, their RDebug lines compiled out (ph_alflog.h PH_ALF_QUIET)
_ALFQUIET = _ALFTRACE and os.environ.get("ALF_QUIET") == "1"
_ALFT_FLAGS = ["-include", os.path.join(OS_ROOT, "toolchain/shims/alf_fix/ph_alflog.h")] if _ALFTRACE else []
if _ALFQUIET:
    _ALFT_FLAGS = _ALFT_FLAGS + ["-DPH_ALF_QUIET"]
# the transition-effect chain with its __ALFFXLOGSTRING lines as "PH: alf:" (ALF_TRACE)
_ALFFX = dict(flags=_ALFT_FLAGS, defs=["PH_ALFFXLOG"], allow_wsd=True) if _ALFTRACE else {}
# (audio U5) the messaging ringing-tone BIO control's Smart Messaging parser, compiled into the tone HW device
_RINGBC = "baseline/symbian-2010/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/ringbc"
# Q0 (ON by default): the userland mixer. mdasoundadapter is compiled with ph_mixsc.h force-included (RSoundSc ->
# RMixSoundSc) + phmixer.cpp, and MMRC's decision rule is replaced by "always process", so concurrent clients (music
# stream + effects + key clicks) reach the mixer instead of being denied/paused. PHOREPOC_NOMIX=1 = the stock
# (exclusive-channel) chain, for the A0 before/after measurement. REMOVE this block + the three entries' ** spreads
# to drop Q0.
_MIXQ0 = os.environ.get("PHOREPOC_NOMIX") != "1"
_MIXDIR = "toolchain/shims/mdasoundadapter_mix"
_MDASND_MIX = dict(allow_wsd=True, extra=[_MIXDIR + "/phmixer.cpp"],
                   flags=["-include", os.path.join(OS_ROOT, _MIXDIR, "ph_mixsc.h")]) if _MIXQ0 else {}
_MMRC_MIX = dict(drop=["mmrcserverrulemanager.cpp"],
                 extra=["toolchain/shims/mmrc_mixing/mmrcserverrulemanager.cpp"]) if _MIXQ0 else {}
# A0 (OFF by default, temporary): PHOREPOC_AUDIO_A0=1 turns on the release's own trace switches of the audio chain
# (compile-time defines, no source edits): adapter Open/Close/PlayData/state prints, MMRC + ACF decisions, the SW codec
# wrapper's Start/Stop/Pause, and (Q0 on) the mixer's lifecycle. Remove the _A0 spreads when A0 is done.
_A0 = os.environ.get("PHOREPOC_AUDIO_A0") == "1"
def _a0(*defs):
    return dict(defs=list(defs)) if _A0 else {}
# STLport (Open C++) on x32: a board copy of its config/stlcomp.h first on the path -- the release selects a
# compiler configuration by __GCCE__/__ARMCC__/__WINSCW__, and our __GCC32__ build fell through to none. Every
# component that uses the STL (OS_LAYER_STDCPP_SYSTEMINCLUDE) takes incs_first=STLPORT_X32
STLPORT_X32 = ["toolchain/shims/stlport_board"]
# ... and symcpp.h (std::nothrow_t + the nothrow new/delete), which GCCE's and RVCT's compiler pre-include headers
# include and our __GCC32__ prefix does not: x32_flags=STLPORT_X32_FLAGS
STLPORT_X32_FLAGS = ["-include", "symcpp.h"]
# S^3 menu code tests references against NULL (`if ( &aParam != NULL )`, hnliwutils.cpp): RVCT kept the
# test, modern g++ deletes it as undefined -> the NULL list is dereferenced. Keep such checks.
_KEEPNULL = "-fno-delete-null-pointer-checks"
# components whose sources include the trace compiler's generated OstTraceDefinitions.h (not in the
# release): our traces-off stand-in, after every real include dir -- toolchain/shims/ost_off
OST_OFF = ["-I", os.path.join(OS_ROOT, "toolchain/shims/ost_off")]   # -I: ahead of casefix, which links a package's own (tracing-on) copy
# generated headers the release carries only in its API reference export tree (featureuids.h, from
# featuredatabase.xml): searched LAST, after every real include dir
API_REF_LAST = ["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.API_REF.Public_API/epoc32/include")]
# APIs the release uses but never shipped (Music Player CR keys, the VoIP RCSE registry): OUR
# reconstructions, searched LAST -- toolchain/shims/unreleased_inc
UNRELEASED_INC = ["-idirafter", os.path.join(OS_ROOT, "toolchain/shims/unreleased_inc")]
# feature ids the RCL_3 input-method code uses that no 2010 header defines (a later S^3 feature list):
# OUR ids, outside every range features.dat knows, so FeatureManager::FeatureSupported() is false --
WEBKIT_NOT_UNIX = ["-U__unix__", "-U__unix", "-Uunix", "-U__linux__", "-U__linux", "-Ulinux", "-U__gnu_linux__"]
UNRELEASED_FEATURES = ["KFeatureIdFfVirtualFullscrPortraitQwertyInput=0x7FFF0001",
                       "KFeatureIdFfCameraLongKeyPress=0x7FFF0002"]
_XDOM = dict(flags=["-I" + os.path.join(EPOC32_ROOT, "include/xml/dom"), _KEEPNULL], defs=["__SOFTFP=", "__declspec(x)="])
_WRTXML = dict(_XDOM, flags=_XDOM["flags"] + [a for d in ("stdapis/libxml2", "xml/utils") for a in ("-idirafter", os.path.join(EPOC32_ROOT, "include", d))])


# the sbase tools built for zsh (os/src/phesbase/gen_tools.sh TOOLS, same order: UID3 = 0xE7017000 + the index)
SBASE_TOOLS = ["ls", "cat", "head", "tail", "cp", "mv", "rm", "mkdir", "rmdir", "wc", "grep", "sort", "uniq", "cut", "tr", "touch", "du", "tee", "sed", "find", "basename", "dirname", "env", "sleep", "date", "od", "cmp", "seq", "nl", "rev", "xargs", "which", "chmod", "ln", "md5sum", "sha256sum", "cksum", "split", "paste", "fold", "strings", "expr", "echo", "printf", "true", "false", "pwd", "yes", "tar", "dd", "ed", "readlink", "mktemp", "tty", "test", "whoami", "logname", "comm", "join", "cal", "expand", "unexpand", "sha1sum", "sha512sum", "sync", "unlink", "uuencode", "uudecode", "sponge", "tsort", "cols", "time", "realpath", "tac", "truncate", "tree", "timeout", "watch", "patch", "zip", "id", "column"]

_WALLPAPER_TURN = ["toolchain/shims/aknskinsrv_fix/aknssrvwallpaperscaling.cpp", "toolchain/shims/picture_turn/pictureturn.cpp"]

COMPONENTS = {
    # --- tier 1: euser-only leaves ------------------------------------------
    "palette": dict(mmp=f"{G}/graphicsdeviceinterface/colourpalette/group/palette.mmp"),
    "lookuptable": dict(mmp=f"{G}/graphicsdeviceinterface/gdi/group/lookuptable.mmp"),
    "linebreak": dict(mmp=f"{TXT}/fontservices/textbase/group/LineBreak.mmp"),
    # --- tier 2 ---------------------------------------------------------------
    # prelude's __builtin_offsetof rejects; its per-TU switch gives the classic 0x1000 form (= ARM's)
    "estor": dict(mmp=f"{PDATA}/persistentstorage/store/BMAKE/ESTOR.MMP", x32_flags=["-DPORT_FOFF_DYNAMIC"]),
    "bsul": dict(mmp=f"{OSSRV}/lowlevellibsandfws/apputils/bsul/group/bsul.mmp"),
    "centralrepository": dict(
        mmp=f"{PDATA}/persistentstorage/centralrepository/group/cenrepcli.mmp"),
    # --- tier 3 ---------------------------------------------------------------
    "bafl": dict(mmp=f"{OSSRV}/lowlevellibsandfws/apputils/group/BAFL.MMP"),
    "ecompatchdata": dict(
        mmp=f"{OSSRV}/lowlevellibsandfws/pluginfw/Framework/MMPFiles/EComPatchData.mmp"),
    "ecom": dict(mmp=f"{OSSRV}/lowlevellibsandfws/pluginfw/Framework/MMPFiles/ECom.mmp"),
    # --- tier 4: graphics -------------------------------------------------------
    "gdi": dict(mmp=f"{G}/graphicsdeviceinterface/gdi/group/GDI.MMP", **_SOP64SH),
    "fntstr": dict(mmp=f"{TXT}/fontservices/fontstore/group/FNTSTORE.MMP", **_SOP64SH),
    # rtti: aknicon dynamic_casts CFbsBitmap* -> its vtable needs the typeinfo slot
    "fbscli": dict(mmp=f"{G}/fbs/fontandbitmapserver/group/FBSCLI.MMP", rtti=True, **_FBSPILE, **_SOP64SH),
    # the FreeType font rasteriser (ECom plug-in FBSERV loads) + the release's reference TrueType fonts (DejaVu,
    # what the Symbian Foundation's public "Sirocco" ROM carried: referencefonts/group/reffonts_for_sirocco.iby) --
    "freetype": dict(mmp=f"{TXT}/fontservices/freetypefontrasteriser/group/FREETYPE.MMP", cdriver=True,
                     # ascender gave descent <= 0 and every label baseline a few pixels low)
                     drop=["ftrast2.cpp"], extra=["toolchain/shims/freetype_board/FTRAST2.CPP"]),
    "fbserv": dict(mmp=f"{G}/fbs/fontandbitmapserver/group/FBSERV.MMP"),
    # variant picks (the *_switch.mmp shims are emulator-only): generic screen
    # driver, non-GCE bitgdi, software sgresource, the stub extended-bitmap rasterizer
    "scdv": dict(mmp=f"{G}/graphicsdeviceinterface/screendriver/group/generic.mmp",
                 rom="scdv.dll",
                 # OURS: Cdsb.cpp with the flipped-surface HAL queries (a rotated DSA surface: pitch 2560, not the portrait 1472)
                 # + FastBlend.cpp: an EColor16MU bitmap is opaque whatever its fourth byte says
                 drop=["Cdsb.cpp", "FastBlend.cpp", "BMDRAW1.CPP"], extra=["toolchain/shims/scdv_cdsb/Cdsb.cpp", "toolchain/shims/scdv_fastblend/FastBlend.cpp", "toolchain/shims/scdv_onebpp/BMDRAW1.CPP"],
                 flags=["-iquote", _resolve_src(f"baseline/symbian-2010/{G}/graphicsdeviceinterface/screendriver/sgeneric"), "-iquote", _resolve_src(f"baseline/symbian-2010/{G}/graphicsdeviceinterface/screendriver/inc"), "-iquote", _resolve_src(f"baseline/symbian-2010/{G}/graphicsdeviceinterface/screendriver/sbit")]),
    # OURS (bitgdi, bitgdi_nga, directgdi + their twins): a context's font used without a copy is not closed by the
    # context's destructor (toolchain/shims/gdi_font)
    "bitgdi": dict(mmp=f"{G}/graphicsdeviceinterface/bitgdi/group/BITGDI.MMP", **_SOP64SH, **_BITGDI_FONT,
                   rom="bitgdi.dll"),
    # window server CFbsScreenDevice::GetSurface / (Set)DeviceOrientation panic BITGDI 5 in the non-GCE one. Same
    # ordinals (the shared BITGDI2.DEF); staged as bitgdi.dll in an NGA=1 ROM (NGA_TWINS "bitgdi").
    "bitgdi_nga": dict(mmp=f"{G}/graphicsdeviceinterface/bitgdi/group/bitgdi_gce.mmp", nga=True,
                       rom="bitgdi_nga.dll", rom_as="bitgdi.dll", **_SOP64SH, **_BITGDI_FONT),
    # the REAL software sgresource (RSgImage in shared chunks of the sgdevice LDD, which every board's kernel carries:
    # x86 xk_sgresource.cpp, ARM ekern_nga_glue.cpp), as the NGA twin below -- the null provider it replaces made
    # RSgDriver::Open answer KErrNotSupported, so no RSgImage (EGL pixmap surfaces, EGLImage) existed in a non-NGA image
    "sgresource": dict(
        mmp=f"{G}/graphicsresourceservices/graphicsresourceimplementation/group/sgresource_sw.mmp",
        rom="sgresource.dll",
        **{"def": f"{G}/graphicsresourceservices/graphicsresourceinterface/eabi/sgresourceu.def"}),
    # OURS: null provider -- see toolchain/shims/surfaceupdateclient_null.cpp
    "surfaceupdateclient": dict(
        mmp=f"{G}/graphicscomposition/surfaceupdate/group/surfaceupdateclient.mmp",
        nosrc=True, extra=["toolchain/shims/surfaceupdateclient_null.cpp"],
        **{"def": f"{G}/graphicscomposition/surfaceupdate/eabi/surfaceupdateclientU.def"}),
    # the extended-bitmap rasterizer = S60's SvgtFbsRasterizer (NVG icons -> nvgdecoder_sw -> the
    # software OpenVG through VGI). Was FBS's own stubrasterizer.mmp until the vector stack built.
    "fbsrasterizer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/uigraphics/AknIcon/SvgtFbsRasterizer/group/SvgtFbsRasterizer.mmp",
                          rom="fbsrasterizer.dll", defs=["__declspec(x)="] + (["PHOREPOC_RASTER_GPU"] if os.environ.get("RASTER_GPU") == "1" else []),
                          # OURS bridge: the frozen ordinal 1 CFbsRasterizer::New -> CSvgtFbsRasterizer::New
                          # (+ the release source as a board copy: missing-pieces.md "Open", the colour-icon fill)
                          drop=["svgtfbsrasterizer.cpp"], libs=["efsrv.lib", "libegl_sw.lib"],   # the persistent icon cache; VGI's EGL (RenderL)
                          extra=["toolchain/shims/svgtfbsrasterizer/factory.cpp",
                                 "toolchain/shims/svgtfbsrasterizer/SvgtFbsRasterizer.cpp"],
                          # every NVG icon + skin item then drew as nothing. Now the real one, as ARM.
                          **{"def": f"{G}/fbs/fontandbitmapserver/eabi/fbsrasterizeru.def"}),
    # --- tier 5: window server (non-NGA = CFbsScreenDevice/SCDV direct) ----------
    "ektran": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/ewsrv/ektran.mmp"),
    "ws32": dict(mmp=f"{G}/windowing/windowserver/group/w32_nonnga.mmp", rom="ws32.dll",
                 rtti=True,           # CWsBitmap : CFbsBitmap
                 # the non-NGA TAdvancedPointerEvent copy ctor/operator= are dummies -> copies of pointer events are
                 # garbage (Avkon's gesture framework: no taps); the OURS copy does what the NGA client does
                 drop=["advancedpointerevent.cpp"], extra=["toolchain/shims/ws32_board/advancedpointerevent.cpp"]),
    "wsgraphicdrawer": dict(
        mmp=f"{G}/windowing/windowserver/group/wsgraphicdrawer_nonnga.mmp",
        rom="wsgraphicdrawer.dll"),
    # (osbwin32 = emulator-only off-screen window; wserv imports nothing from it on ARM)
    # heap_max: EPOCHEAPSIZE says 3 MB, but here WSERV's own heap hosts the software OpenVG that rasterises
    # in CSvgtFbsRasterizer::RenderBitmapL and stayed white squares)
    "wserv": dict(mmp=f"{G}/windowing/windowserver/group/openwfc/wserv_nonnga.mmp", rom="wserv.exe",
                  heap_max=0x1000000,
                  drop=["INIFILE.CPP"], extra=["toolchain/shims/wserv_board/inifile_board.cpp"], libs=["centralrepository.lib"]),
    # WSERV's standard ECOM plug-ins: std render stage, flicker buffer, fader
    "wsstdplugin": dict(mmp=f"{G}/windowing/windowserver/group/stdplugin_nonnga.mmp",
                        rom="2001b70b.dll"),
    # wserv, wsgraphicdrawer, wsstdplugin, remotegc, sgresource, surfaceupdateclient -- are left out instead). A twin
    # builds to its own image file (rom=<name>_nga.<ext>) so building it never overwrites the non-NGA image the current
    # ROM ships; `rom_as` is the name the NGA ROM stages it under. Clients import by LIBRARY stem, so S60 code keeps
    # resolving to the twin's key (ws32 -> "ws32.dll") -- safe because both twins are frozen by the SAME .def.
    # Everything below is the real 2010 source, unmodified, built from its real .mmp.
    "surfacemanager": dict(
        mmp="oss.FCL.sf.adapt.NokiaGraphics/graphicscompositionref/surfacemgrref/group/surfacemanager.mmp", nga=True,
        **{"def": f"{G}/graphicshwdrivers/surfacemgr/eabi/surfacemanageru.def"}),
    "surfaceupdateserver": dict(mmp=f"{G}/graphicscomposition/surfaceupdate/group/surfaceupdateserver.mmp", nga=True),
    "surfaceupdateclient_nga": dict(
        mmp=f"{G}/graphicscomposition/surfaceupdate/group/surfaceupdateclient.mmp", nga=True,
        rom="surfaceupdateclient_nga.dll", rom_as="surfaceupdateclient.dll"),
    "wfcinterop": dict(mmp=f"{G}/graphicscomposition/openwfsupport/group/openwfc_interop.mmp", nga=True,
                       rom="wfcinterop.dll", **{"def": f"{G}/graphicscomposition/openwfsupport/eabi/WFCinteropu.def"},
                       # surfacestream.cpp: the LP64 copy on every width (its LP64 parts are #if __SYMBIAN_LP64__); it carries the
                       # fix that releases iRefCountMutex when GetBufferPtrL leaves (a leave skips destructors: longjmp)
                       drop=["contentupdateproxy.cpp", "streammap.cpp", "surfacestream.cpp"],
                       extra=["toolchain/shims/wfcinterop_board/contentupdateproxy.cpp", "toolchain/shims/wfcinterop_board/streammap.cpp",
                              "toolchain/shims/lp64_src/symbian-2010/oss.FCL.sf.os.graphics/graphicscomposition/openwfsupport/src/surfacestream.cpp"],
                       flags=["-include", "e32debug.h"]),
    # the Khronos OpenWF-C reference compositor (C, over P.I.P.S. libc/libpthread/libm)
    "libwfc": dict(mmp=f"{G}/graphicscomposition/openwfcompositionengine/group/openwfc.mmp", nga=True,
                   incs_first=["toolchain/shims/libwfc_board/inc"], arm_incs_first=True,   # PH: owfscreen.h with a larger source/scratch size (R2b, native 720x1440)
                   rom="libWFC.dll", cdriver=True, allow_wsd=True, static_ctors=True,
                   # wfcSetContextAttribi traced (src/nga/libwfc/phtrace_wfc.cpp defines the exported name)
                   defs=["__SOFTFP=", "wfcSetContextAttribi=ph_real_wfcSetContextAttribi", "wfcSetElementAttribiv=ph_real_wfcSetElementAttribiv", "wfcSetElementAttribfv=ph_real_wfcSetElementAttribfv", "wfcInsertElement=ph_real_wfcInsertElement", "wfcRemoveElement=ph_real_wfcRemoveElement", "wfcSetElementAttribi=ph_real_wfcSetElementAttribi", "wfcSetElementAttribf=ph_real_wfcSetElementAttribf"],
                   vfp=True,
                   # OURS owfnotifications.cpp: a source update wakes the composer thread (the 2010 one polled every
                   drop=["owfnotifications.cpp", "wfcscene.c", "wfccontext.c", "owfthread.c", "owfnativestreamstub.cpp", "owfimage.c"], extra=["toolchain/shims/libwfc_board/owfimage.c", "src/nga/libwfc/owfnotifications.cpp", "src/nga/libwfc/owfnativestreamstub.cpp", "src/nga/libwfc/phtrace_wfc.cpp", "src/nga/libwfc/wfcscene.c",
                         # G8: the scene composed on the GPU (phgpucompose.cpp; our wfccontext.c tries it first)
                         "src/nga/libwfc/wfccontext.c", "src/nga/libwfc/phgpucompose.cpp", "src/nga/libwfc/owfthread.c",
                         # the scratch buffers' memory on demand (wfccontext.c reserves, the CPU pipeline commits)
                         "src/nga/libwfc/phscratch.cpp"],
                   libs=["centralrepository.lib", "hal.lib"],
                   **{"def": f"{G}/graphicscomposition/openwfcinterface/eabi/libWFCu.def"}),
    # (the mmp's ARM TARGET is openwfc_ri_displaychannel.dll; libWFC links it as openwfc_ri_display.lib)
    # for the PREVIOUS one, not itself, so the next compose overlaps the vblank wait (3 composition buffers in the
    # display LDD). The 2010 mmp is {G}/graphicscomposition/
    # openwfc_ri_displaychannel/group/openwfc_ri_displaychannel.mmp.
    "openwfc_ri_display": dict(
        mmp=os.path.join(OS_ROOT, "src/nga/openwfc_ri_display/openwfc_ri_displaychannel.mmp"), nga=True,
        rom="openwfc_ri_displaychannel.dll",
        **{"def": f"{G}/graphicscomposition/openwfcompositionengine/eabi/openwfc_ri_displayu.def"}),
    "eglsynchelper": dict(mmp=f"{G}/graphicscomposition/openwfsupport/group/eglsynchelper.mmp", nga=True, cdriver=True),
    # libEGL.dll (the name every client links; the window server's eglsynchelper too): OUR frozen-ABI front over
    # phgl.dll, the Mesa backend (EGL + GLES 2.0/1.1 from the GL implementation a layer links in).
    "libegl": dict(mmp=os.path.join(OS_ROOT, "src/phgl/libegl.mmp"), nga=True, rom="libEGL.dll", defs=["__declspec(x)="],
                   **{"def": f"{G}/egl/eglinterface/eabi/libegl14U.def"}),
    # the 2010 reference implementation it replaced (reusable syncs only), kept buildable for comparison; never
    # staged (its rom name is not the one clients link)
    "libegl_ref": dict(mmp=f"{G}/egl/eglrefimpl/group/eglref.mmp", nga=True, rom="libegl_ref.dll",
                       **{"def": f"{G}/egl/eglrefimpl/eabi/lib_ref_eglu.def"}),
    "libglesv2": dict(mmp=os.path.join(OS_ROOT, "src/phgl/libglesv2.mmp"), nga=True, rom="libGLESv2.dll",
                      defs=["__declspec(x)="],
                      **{"def": f"{G}/opengles/openglesinterface/eabi/libglesv2u.def"}),
    "libglesv1_cm": dict(mmp=os.path.join(OS_ROOT, "src/phgl/libglesv1_cm.mmp"), nga=True, rom="libGLESv1_CM.dll",
                         defs=["__declspec(x)="],
                         **{"def": f"{G}/opengles/openglesinterface/eabi/libglesv1_cm11u.def"}),
    # libGLES_CM.dll: the older S60 GLES 1.x DLL (gl* -> phgl, egl* -> libEGL), linked by SDK games (King Oddball)
    "libgles_cm": dict(mmp=os.path.join(OS_ROOT, "src/phgl/libgles_cm.mmp"), nga=True, rom="libGLES_CM.dll",
                       defs=["__declspec(x)="],
                       **{"def": f"{G}/opengles/openglesinterface/eabi/opengles11u.def"}),
    # never linked. ROM_TAIL=phgl while it is being worked on (the delta upload).
    # link_wrap: every allocation of the GL implementation on one process-wide heap (src/symgl/symgl_heap.cpp: the GL
    # threads of one process may run on different heaps)
    "phgl": dict(mmp=os.path.join(OS_ROOT, "src/phgl/phgl.mmp"), nga=True, vfp=True, static_ctors=True, allow_wsd=True,
                 def_gaps=True,      # the EGL and GLES functions come from the Mesa layer; core alone builds the library without them
                 link_wrap=["malloc", "calloc", "realloc", "free", "strdup", "strndup", "asprintf", "vasprintf",
                            "_Znwj", "_Znaj", "_ZdlPv", "_ZdaPv", "_ZdlPvj",
                            "_Znwm", "_Znam", "_ZdlPvm", "_ZdaPvm"],
                 **{"def": os.path.join(OS_ROOT, "src/phgl/gen/phgl.def")}),
    "directgdi": dict(mmp=f"{G}/graphicsdeviceinterface/directgdi/group/directgdi.mmp", nga=True, **_SOP64SH, **_DIRECTGDI_FONT),
    "directgdiadapter": dict(
        mmp=f"{G}/graphicsdeviceinterface/directgdiadaptation/group/directgdiadapter_sw.mmp", nga=True,
        rom="directgdiadapter.dll", **{"def": f"{G}/graphicsdeviceinterface/directgdiinterface/eabi/directgdiadapteru.def"},
        # extended bitmaps (S60's NVG icons + skin graphics) drawn, not refused: BitGdi flattens them
        drop=["swdirectgdibitblt.cpp", "swdirectgdidrawbmp.cpp", "swdirectgdimain.cpp"],
        extra=["toolchain/shims/directgdi_sw/swdirectgdibitblt.cpp", "toolchain/shims/directgdi_sw/swdirectgdidrawbmp.cpp",
               "toolchain/shims/directgdi_sw/swdirectgdimain.cpp", "toolchain/shims/directgdi_sw/swdgdiflatten.cpp"],
        libs=["bitgdi.lib"], allow_wsd=True),
    "graphicsresource": dict(mmp=f"{G}/graphicsresourceservices/graphicsresource/group/graphicsresource.mmp", nga=True),
    "graphicsresourceadapter": dict(
        mmp=f"{G}/graphicsresourceservices/graphicsresourceadaptation/group/graphicsresourceadapter_sw.mmp", nga=True,
        rom="graphicsresourceadapter.dll",
        # sgdriverimpl.cpp: the board copy page-aligns the pixels after the metadata, so the GPU imports SgImages
        drop=["sgdriverimpl.cpp"], extra=["toolchain/shims/graphicsresourceadapter_board/sgdriverimpl.cpp"],
        **{"def": f"{G}/graphicsresourceservices/graphicsresource/eabi/graphicsresourceadapteru.def"}),
    # the REAL software sgresource in an NGA=1 ROM (the same build as "sgresource"; NGA_TWINS pairs them)
    "sgresource_nga": dict(
        mmp=f"{G}/graphicsresourceservices/graphicsresourceimplementation/group/sgresource_sw.mmp", nga=True,
        rom="sgresource_nga.dll", rom_as="sgresource.dll",
        **{"def": f"{G}/graphicsresourceservices/graphicsresourceinterface/eabi/sgresourceu.def"}),
    "ws32_nga": dict(mmp=f"{G}/windowing/windowserver/group/W32_nga.MMP", nga=True, rtti=True,
                     rom="ws32_nga.dll", rom_as="ws32.dll",
                     # RWindowBase::FixNativeOrientation as Symbian^3 devices implement it (2010: KErrNotSupported)
                     drop=["RWINDOW.CPP"], extra=["toolchain/shims/ws32_board/rwindow_nga.cpp"]),
    "wsgraphicdrawer_nga": dict(mmp=f"{G}/windowing/windowserver/group/WSGRAPHICDRAWER_nga.MMP", nga=True,
                                rom="wsgraphicdrawer_nga.dll", rom_as="wsgraphicdrawer.dll"),
    "wserv_nga": dict(mmp=f"{G}/windowing/windowserver/group/openwfc/WServ_nga.MMP", nga=True,
                      rom="wserv_nga.exe", rom_as="wserv.exe", heap_max=0x1000000,
                      arm_heap_max=0x1000000,
                      **({"drop": ["WSTOP.CPP", "INIFILE.CPP", "CLIENT.CPP", "WINBASE.CPP", "POINTER.CPP", "EVENT.CPP", "SCREEN.CPP"], "extra": [".wsdbg-build/WSTOP.CPP", "toolchain/shims/wserv_board/screen_nga.cpp", "toolchain/shims/wserv_board/inifile_board.cpp",
                                                                          "toolchain/shims/wserv_board/client_nga.cpp", "toolchain/shims/wserv_board/winbase_nga.cpp", "toolchain/shims/wserv_board/pointer_nga.cpp", "toolchain/shims/wserv_board/event_nga.cpp", "toolchain/shims/wserv_board/ph_wheel.cpp"]}
                         if os.environ.get("WSERV_DBG") == "1" else
                         {"drop": ["INIFILE.CPP", "CLIENT.CPP", "WINBASE.CPP", "POINTER.CPP", "EVENT.CPP", "DIRECT.CPP", "SCREEN.CPP", "GROUPWIN.CPP", "wnredraw.cpp", "redrawmsgwindow.cpp", "cliwin.cpp", "SCRDEV.CPP", "walkwindowtree.cpp", "ROOTWIN.CPP"], "extra": ["toolchain/shims/wserv_board/rootwin_nga.cpp", "toolchain/shims/wserv_board/GroupWin_nga.cpp", "toolchain/shims/wserv_board/Direct_nga.cpp", "toolchain/shims/wserv_board/screen_nga.cpp", "toolchain/shims/wserv_board/inifile_board.cpp", "toolchain/shims/wserv_board/client_nga.cpp", "toolchain/shims/wserv_board/winbase_nga.cpp", "toolchain/shims/wserv_board/pointer_nga.cpp", "toolchain/shims/wserv_board/event_nga.cpp", "toolchain/shims/wserv_board/ph_wheel.cpp", "toolchain/shims/wserv_board/wnredraw_nga.cpp", "toolchain/shims/wserv_board/redrawmsgwindow_nga.cpp", "toolchain/shims/wserv_board/cliwin_nga.cpp", "toolchain/shims/wserv_board/scrdev_nga.cpp", "toolchain/shims/wserv_board/walkwindowtree_nga.cpp"]}),
                      defs=["PH_WS_NGA"] + (["LOG_WSERV_EVENTS"] if os.environ.get("WSERV_EVLOG") == "1" else []) + (["PH_DRAW_TRACE"] if os.environ.get("DRAW_TRACE") == "1" else []), libs=["centralrepository.lib"],
                      flags=["-I", os.path.join(OS_ROOT, "inc")] + (["-finput-charset=ISO-8859-1"] if os.environ.get("WSERV_EVLOG") == "1" else [])),   # (EVQUEUE.CPP's trace texts are Latin-1)
    # the NGA standard render stage: displayrenderstage -> libWFC (+ the fb/debugbar stages); replaces 2001b70b
    "wsstdplugin_nga": dict(mmp=f"{G}/windowing/windowserverplugins/openwfc/group/stdplugin.mmp", nga=True,
                            rom="10286378.dll",
                            # elementwrapper.cpp SurfaceInfo() swaps the screen surface's width/height for a flipped (90/270) surface ONLY under this
                            # macro, which no 2010 mmp defines: without it a landscape game's SetBackgroundSurface(screen surface, viewport 640x360) is
                            # rejected (SetSourceRectangle KErrArgument -> client panic WSERV 76)
                            defs=["SYMBIAN_ROTATION_MODE_CHANGES"],
                            drop=["directgdigcwrapper.cpp", "openwfcwrapper.cpp", "rendertarget.cpp"],   # rendertarget: GetPixel clips to the target
                            extra=["toolchain/shims/wsstdplugin_board/openwfcwrapper.cpp",
                                   "toolchain/shims/wsstdplugin_board/directgdigcwrapper_ph.cpp",	# the text cursor in two tones: visible on every background
                                   "toolchain/shims/wsstdplugin_board/rendertarget.cpp"]),
    # OURS: phecomp, the window compositor as a render stage (os/src/phecomp; BSD-2). wsini: PHECOMP=1 at ROM time puts it first in the chain
    "phecomp": dict(mmp=os.path.join(OS_ROOT, "src/phecomp/phecomp.mmp"), nga=True, defs=["PH_DRAW_TRACE"] if os.environ.get("DRAW_TRACE") == "1" else []),   # DRAW_TRACE=1: a log line per redraw and window change
    # OURS: R1 test client: switches the window server's screen mode and back; SSM_TEST=phemodetest
    "phemodetest": dict(mmp=os.path.join(OS_ROOT, "src/phemodetest/phemodetest.mmp"), test=True),
    # OURS: windows at places of their own (inc/phorepoc/phewgplace.h): a small desktop with Clock and Calculator, started as a UI shell
    "phewgplacetest": dict(mmp=os.path.join(OS_ROOT, "src/phewgplacetest/phewgplacetest.mmp"), test=True, sis=True),
    # OURS: R2e test client: a native group (asks for screen mode 0, draws a full-screen grid); SSM_TEST=phenative
    "phenative": dict(mmp=os.path.join(OS_ROOT, "src/phenative/phenative.mmp"), test=True),
    # OURS: the HAL timer attributes against the kernel (ENanoTickPeriod x NTickCount, FastCounter / EFastCounterFrequency
    # over 2 s); SSM_TEST=phehaltick
    "phehaltick": dict(mmp=os.path.join(OS_ROOT, "src/phehaltick/phehaltick.mmp"), test=True),
    # OURS: the serial monitor (os/src/phemon): the first program of a kernel-only image, a tool in a larger one. Built only when
    # named: the images with a user interface do not carry it
    "phemon": dict(mmp=os.path.join(OS_ROOT, "src/phemon/phemon.mmp"), package_only=True),
    # OURS: the file commands beside it (drives, dir, type, write, copy, del, check), for an image with a file server
    "phefile": dict(mmp=os.path.join(OS_ROOT, "src/phemon/phefile.mmp"), package_only=True),
    # OURS: starts the services of a headless image with networking from z:\sys\data\start.txt (one program per line)
    "phesvc": dict(mmp=os.path.join(OS_ROOT, "src/phemon/phesvc.mmp"), package_only=True),
    # OURS: starts the network connection of such an image and holds it; "phenet show" = the addresses
    "phenet": dict(mmp=os.path.join(OS_ROOT, "src/phemon/phenet.mmp"), package_only=True),
    # OURS: the server "!Notifier" of such an image: notes go to the log, questions get the answer of Escape
    "phenotify": dict(mmp=os.path.join(OS_ROOT, "src/phemon/phenotify.mmp"), package_only=True),
    # the file server's start program for a headless image: the "e32strt" sources, built with the release's own switch that
    # leaves the domain manager out (no domaincli, no domainmgr process). It mounts the drives, then runs the system starter,
    # z:\\sys\\bin\\sysstart.exe. Built only when named
    "e32strt_headless": dict(mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/estart/estart.mmp",
                             rom="e32strt_headless.exe", package_only=True,
                             drop=["estart.cpp"], extra=["toolchain/shims/estart_board/estart.cpp"],
                             flags=["-DSYMBIAN_EXCLUDE_ESTART_DOMAIN_MANAGER", "-iquote",
                                    os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/estart")]),
    # OURS: user-side exception delivery test (a handled software exception + a handled page fault); SSM_TEST=pheexctest
    "pheexctest": dict(mmp=os.path.join(OS_ROOT, "src/pheexctest/pheexctest.mmp"), test=True),
    # OURS: the C++ exception runtime test (throw/unwind/catch/rethrow through pheeh.dll); SSM_TEST=phecxxtest
    # (package_only: built only when named -- the 64-bit builds' test; the 32-bit bulk builds link no C++ exception
    # runtime for an EXE's own code, so its __cxa_* references would be link stubs)
    "phecxxtest": dict(mmp=os.path.join(OS_ROOT, "src/phecxxtest/phecxxtest.mmp"), test=True, cxx_eh=True, arm_only=True,
                       package_only=True),
    # OURS: load probe (RLibrary pheeh.dll + RProcess phecxxtest.exe, results printed); SSM_TEST=phestarttest
    "phestarttest": dict(mmp=os.path.join(OS_ROOT, "src/phestarttest/phestarttest.mmp"), test=True),
    # OURS: the composition benchmark navigation, in the guest (VMware has no host key injection); SSM_TEST=phenav
    "phenav": dict(mmp=os.path.join(OS_ROOT, "src/phenav/phenav.mmp"), test=True),
    # "keyrouter.dll" (wsini KEYROUTERPLUGIN overrides) and LEAVES without it -- the NGA boot's EWsPanicFailedToInitialise
    "keyrouter": dict(mmp=f"{G}/windowing/windowserverplugins/keyeventrouting/group/keyeventrouting.mmp", nga=True,
                      drop=["keyrouter.cpp"], extra=["toolchain/shims/keyrouter_board/keyrouter.cpp"],   # no combined power/end key
                      flags=["-iquote", _resolve_src(f"baseline/symbian-2010/{G}/windowing/windowserverplugins/keyeventrouting/src")]),
    "remotegc_nga": dict(mmp=f"{G}/windowing/windowserver/group/RemoteGc_nga.mmp", nga=True,
                         rom="remotegc_nga.dll", rom_as="remotegc.dll"),
    # switcher -- WSERV's own default fader lightens: 128 / 255). Selected by wsini FADER + PLUGINS EXTENDEDFADER
    "aknextendedfader": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/AknExtendedFader/group/aknextendedfader_armv5.mmp",
                             rom="aknextendedfader_armv5.dll",
                             x32_flags=["-UAKNEXTENDEDFADER_UREL_TRACES"]),   # its mmp turns RDebug tracing on (every fade)
    # the ECOM server itself (+ its domain-manager client dependency)
    "domaincli": dict(
        mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/domainmgr/group/domaincli.mmp"),
    # the Domain Manager + the SSM startup hierarchy (KDmHierarchyIdStartup = 2): servers
    # such as viewsrv wait on it for the system state to reach "Normal"
    "domainsrv": dict(
        mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/domainmgr/group/domainsrv.mmp",
        # says "ready" only when its servers run (the state manager could connect too early and stop the start)
        drop=["domainsrv.cpp"], extra=["toolchain/shims/domainsrv/domainsrv.cpp"]),
    "domainpolicy": dict(   # the power hierarchy (id 1) domainsrv loads at construction
        mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/domainmgr/group/domainpolicy.mmp"),
    "domainpolicy2": dict(
        mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/dompolicy/group/domainpolicy2.mmp"),
    # ECOM_TRACE=1 phe component build ... ecomserver: the server's own RDebug tracing (EComDebug.h ECOM_TRACE): discovery per drive,
    # rejected plug-ins (SID / UID2 / hash mismatches), startup states
    "ecomserver": dict(
        mmp=f"{OSSRV}/lowlevellibsandfws/pluginfw/Framework/MMPFiles/EComServer.mmp",
        **(dict(defs=["ECOM_TRACE"]) if os.environ.get("ECOM_TRACE") == "1" else {})),
    # minigui: the text console implemented ON the graphical window server
    "econswserv": dict(mmp=f"{G}/windowing/windowserver/minigui/group/econswserv.mmp",
                       # one copy for every width; starts also in a program that has no cleanup stack yet
                       drop=["econswserv.cpp"], extra=["toolchain/shims/econswserv_board/econswserv.cpp"]),
    # --- central repository server + its leaves ------------------------------------
    "abclient": dict(mmp=f"{OSSRV}/genericservices/activebackupclient/group/abclient.mmp"),
    "bsulinifile": dict(mmp=f"{OSSRV}/lowlevellibsandfws/apputils/bsul/group/bsulinifile.mmp"),
    # basic.snm = the standard names / MIB enums file (charconv.iby): without it Versit's charset lookups crash on UTF-8 vCards
    # (os/tools/charconv/gen_basic_snm.sh regenerates os/data/charconv/basic.snm)
    "charconv": dict(mmp=f"{TXT}/charconvfw/charconv_fw/group/charconv.mmp",
                     rom_data=["resource" + chr(92) + "charconv" + chr(92) + "basic.snm=" + os.path.join(OS_ROOT, "data/charconv/basic.snm")]),
    # character set plug-ins whose tables are source files (the others are generated by cnvtool from .txt tables, a
    # build step the registry does not run): Korean (the CP949 table + EUC-KR, Windows-949, ISO-2022-KR, KS C 5601), UCS-2
    "cp949table": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/CP949table.mmp"),
    "euckr": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/EUCKR.mmp"),
    "win949": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win949.mmp"),
    "iso2022kr": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso2022kr.mmp"),
    "ksc5601": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/ksc5601.mmp"),
    "ucs2": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/ucs2.mmp"),
    # the other character set plug-ins: their tables are generated by cnvtool (os/tools/charconv/gen_cpp.sh ->
    # os/data/charconv/generatedcpp/, what the 2010 build's syslibs/generate_cpp extension wrote to /epoc32/build/generatedcpp).
    # Left out: the pictograph "_2" and DoCoMo / KDDI-au variants (operator builds; jisx0208_2 has no generate block upstream)
    "convutils": dict(mmp=f"{TXT}/charconvfw/charconv_fw/group/convutils.mmp"),
    "big5": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/big5.mmp"),
    "big5_shared": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/big5_shared.mmp", drop=["g_big5.cpp"], extra=["data/charconv/generatedcpp/g_big5.cpp"]),
    "cp850": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/cp850.mmp", drop=["g_cp850.cpp"], extra=["data/charconv/generatedcpp/g_cp850.cpp"]),
    "eucjp_packed": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/eucjp_packed.mmp"),
    "extended_sms_7bit": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/extended_sms_7bit.mmp", drop=["g_extended_sms_7bit.cpp"], extra=["data/charconv/generatedcpp/g_extended_sms_7bit.cpp"]),
    "gb12345": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb12345.mmp", drop=["g_gb12345.cpp"], extra=["data/charconv/generatedcpp/g_gb12345.cpp"]),
    "gb18030": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb18030.mmp"),
    "gb18030_4byte": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb18030_4byte.mmp", drop=["g_gb18030_4byte.cpp"], extra=["data/charconv/generatedcpp/g_gb18030_4byte.cpp"]),
    "gb18030_diff_gbk": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb18030_diff_gbk.mmp", drop=["g_gb18030_diff_gbk.cpp"], extra=["data/charconv/generatedcpp/g_gb18030_diff_gbk.cpp"]),
    "gb2312": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb2312.mmp"),
    "gb2312_shared": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gb2312_shared.mmp", drop=["g_gb2312.cpp"], extra=["data/charconv/generatedcpp/g_gb2312.cpp"]),
    "gbk": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gbk.mmp"),
    "gbk_shared": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gbk_shared.mmp", drop=["g_gbk.cpp"], extra=["data/charconv/generatedcpp/g_gbk.cpp"]),
    "gsm7_turkish_single": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/gsm7_turkish_single.mmp", drop=["g_gsm7_turkish_single.cpp"], extra=["data/charconv/generatedcpp/g_gsm7_turkish_single.cpp"]),
    "hz": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/hz.mmp"),
    "iscii": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iscii.mmp", drop=["g_iscii.cpp"], extra=["data/charconv/generatedcpp/g_iscii.cpp"]),
    "iso2022jp": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso2022jp.mmp"),
    "iso2022jp1": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso2022jp1.mmp"),
    "iso885910": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso885910.mmp", drop=["g_iso885910.cpp"], extra=["data/charconv/generatedcpp/g_iso885910.cpp"]),
    "iso885913": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso885913.mmp", drop=["g_iso885913.cpp"], extra=["data/charconv/generatedcpp/g_iso885913.cpp"]),
    "iso885914": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso885914.mmp", drop=["g_iso885914.cpp"], extra=["data/charconv/generatedcpp/g_iso885914.cpp"]),
    "iso885915": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso885915.mmp", drop=["g_iso885915.cpp"], extra=["data/charconv/generatedcpp/g_iso885915.cpp"]),
    "iso88592": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88592.mmp", drop=["g_iso88592.cpp"], extra=["data/charconv/generatedcpp/g_iso88592.cpp"]),
    "iso88593": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88593.mmp", drop=["g_iso88593.cpp"], extra=["data/charconv/generatedcpp/g_iso88593.cpp"]),
    "iso88594": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88594.mmp", drop=["g_iso88594.cpp"], extra=["data/charconv/generatedcpp/g_iso88594.cpp"]),
    "iso88595": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88595.mmp", drop=["g_iso88595.cpp"], extra=["data/charconv/generatedcpp/g_iso88595.cpp"]),
    "iso88596": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88596.mmp", drop=["g_iso88596.cpp"], extra=["data/charconv/generatedcpp/g_iso88596.cpp"]),
    "iso88597": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88597.mmp", drop=["g_iso88597.cpp"], extra=["data/charconv/generatedcpp/g_iso88597.cpp"]),
    "iso88598": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88598.mmp", drop=["g_iso88598.cpp"], extra=["data/charconv/generatedcpp/g_iso88598.cpp"]),
    "iso88599": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/iso88599.mmp", drop=["g_iso88599.cpp"], extra=["data/charconv/generatedcpp/g_iso88599.cpp"]),
    "jis": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/jis.mmp"),
    "jisbase_shared": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/jisbase_shared.mmp"),
    "jisx0201": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/jisx0201.mmp", drop=["g_jisx0201.cpp"], extra=["data/charconv/generatedcpp/g_jisx0201.cpp"]),
    "jisx0208": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/jisx0208.mmp", drop=["g_jisx0208.cpp"], extra=["data/charconv/generatedcpp/g_jisx0208.cpp"]),
    "jisx0212": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/jisx0212.mmp", drop=["g_jisx0212.cpp"], extra=["data/charconv/generatedcpp/g_jisx0212.cpp"]),
    "koi8r": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/KOI8R.mmp", drop=["g_KOI8R.cpp"], extra=["data/charconv/generatedcpp/g_KOI8R.cpp"]),
    "koi8u": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/KOI8U.mmp", drop=["g_KOI8U.cpp"], extra=["data/charconv/generatedcpp/g_KOI8U.cpp"]),
    "portuguese_gsm7_single": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/portuguese_gsm7_single.mmp", drop=["g_portuguese_gsm7_single.cpp"], extra=["data/charconv/generatedcpp/g_portuguese_gsm7_single.cpp"]),
    "portuguese_locking_gsm7ext": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/portuguese_locking_gsm7ext.mmp", drop=["g_portuguese_locking_gsm7ext.cpp"], extra=["data/charconv/generatedcpp/g_portuguese_locking_gsm7ext.cpp"]),
    "portuguese_locking_single": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/portuguese_locking_single.mmp", drop=["g_portuguese_locking_single.cpp"], extra=["data/charconv/generatedcpp/g_portuguese_locking_single.cpp"]),
    "spanish_gsm7_single": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/spanish_gsm7_single.mmp", drop=["g_spanish_gsm7_single.cpp"], extra=["data/charconv/generatedcpp/g_spanish_gsm7_single.cpp"]),
    "tis_620": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/TIS_620.mmp", drop=["g_TIS_620.cpp"], extra=["data/charconv/generatedcpp/g_TIS_620.cpp"]),
    "turkish_locking_gsm7ext": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/turkish_locking_gsm7ext.mmp", drop=["g_turkish_locking_gsm7ext.cpp"], extra=["data/charconv/generatedcpp/g_turkish_locking_gsm7ext.cpp"]),
    "turkish_locking_single": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/turkish_locking_single.mmp", drop=["g_turkish_locking_single.cpp"], extra=["data/charconv/generatedcpp/g_turkish_locking_single.cpp"]),
    "win1250": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1250.mmp", drop=["g_win1250.cpp"], extra=["data/charconv/generatedcpp/g_win1250.cpp"]),
    "win1251": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1251.mmp", drop=["g_win1251.cpp"], extra=["data/charconv/generatedcpp/g_win1251.cpp"]),
    "win1253": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1253.mmp", drop=["g_win1253.cpp"], extra=["data/charconv/generatedcpp/g_win1253.cpp"]),
    "win1254": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1254.mmp", drop=["g_win1254.cpp"], extra=["data/charconv/generatedcpp/g_win1254.cpp"]),
    "win1255": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1255.mmp", drop=["g_win1255.cpp"], extra=["data/charconv/generatedcpp/g_win1255.cpp"]),
    "win1256": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1256.mmp", drop=["g_win1256.cpp"], extra=["data/charconv/generatedcpp/g_win1256.cpp"]),
    "win1257": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1257.mmp", drop=["g_win1257.cpp"], extra=["data/charconv/generatedcpp/g_win1257.cpp"]),
    "win1258": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win1258.mmp", drop=["g_win1258.cpp"], extra=["data/charconv/generatedcpp/g_win1258.cpp"]),
    "win874": dict(mmp=f"{TXT}/charconvfw/charconvplugins/group/Win874.mmp", drop=["g_win874.cpp"], extra=["data/charconv/generatedcpp/g_win874.cpp"]),
    "sysutil": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/sysutil/group/sysutil.mmp"),
    "centralrepositorysrv": dict(
        mmp=f"{PDATA}/persistentstorage/centralrepository/group/cenrepsrv.mmp",
        drop=["shrepos.cpp"], extra=["src/phorepoc/cenrep/shrepos.cpp"]),   # a power-cut .tmp without its .cre is recovered   # bring-up tip: defs=["CENTREP_TRACE"] names a corrupt/missing repository on serial
    # --- tier 6: application framework (control environment) -----------------------
    "numberconversion": dict(mmp=f"{TXT}/textrendering/numberformatting/group/NumberConversion.mmp"),
    "ssmcmn": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/cmn/group/ssmcmn.mmp"),
    "viewsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/viewserver/group/VIEWSRV.MMP"),
    "viewcli": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/viewserver/group/VIEWCLI.MMP"),
    "egul": dict(mmp=f"{CUI}/lafagnosticuifoundation/uigraphicsutils/group/EGUL.MMP"),
    "cone": dict(mmp=f"{CUI}/lafagnosticuifoundation/cone/group/CONE.MMP",
                 drop=["COEPRIV.CPP"], extra=["toolchain/shims/cone_diag/COEPRIV.CPP"]),
    # resource-only: the error-resolver texts (errorres.rsg is included by eikcore & co)
    "errorres": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/commonengineresources/group/commonengineresources.mmp",
                     rsc_only=True,
                     # ...and at the path the S60 CTextResolver (commonengine) opens; same .rsg, so the same file
                     rom_data=[r"resource\errors\errorres.rsc=emitter/rsc/resource/errorres.rsc"]),
    # --- tier 7: Uikon + Avkon (S60 classicui) and their support libraries ----------
    "apmime": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/mimerecognitionfw/apmime/APMIME.MMP"),
    "apparc": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APPARC.MMP",
                   drop=["apacmdln.cpp"], extra=["toolchain/shims/apparc_board/APACMDLN.CPP"],
                   flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/apparc")]),
    "apgrfx": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APGRFX.MMP"),
    "apfile": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APFILE.MMP"),
    "aplist": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APLIST.MMP"),
    "apserv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APSERV.MMP"),
    "field": dict(mmp="oss.FCL.sf.os.textandloc/textrendering/texthandling/group/FIELD.MMP"),
    # TXTFMSTM.CPP: DoInvariantCheck() relied on RVCT's operand order (`streamLoc+Length(streamLoc,..)`), fixed copy in etext_gcc
    "etext": dict(mmp="oss.FCL.sf.os.textandloc/textrendering/texthandling/group/ETEXT.MMP",
                  drop=["TXTFMSTM.CPP"], extra=["toolchain/shims/etext_gcc/TXTFMSTM.CPP"]),
    "tagma": dict(mmp="oss.FCL.sf.os.textandloc/textrendering/textformatting/group/TAGMA.MMP"),
    "form": dict(mmp="oss.FCL.sf.os.textandloc/textrendering/textformatting/group/FORM2.MMP"),
    "clock": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/clockanim/group/CLOCK.MMP"),
    "bmpanim": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/bmpanimation/group/BmpAnim.mmp"),
    "fepbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/frontendprocessor/group/FEPBASE.MMP"),
    "eiksrvc": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuisupport/uikon/group/EIKSRVC.MMP"),
    "cdlengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/cdl/CdlEngine/group/CdlEngine.mmp"),
    "aknlayout2": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/AknLayout2.mmp"),
    "aknlayout2scalable": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/AknLayout2Scalable.mmp"),
    "fontprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/fontsupport/fontprovider/Group/FontProvider.mmp"),
    "fontutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/fontsupport/fontutils/FontUtils/group/FontUtils.mmp",
                      drop=["AknFontSpecification.cpp"], extra=["toolchain/shims/fontutils_fix/AknFontSpecification.cpp"]),
    "commonengine": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/s60compatibilityheaders/commonengine/group/commonengine.mmp"),
    "sysagt2svr": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/systemagent/group/SysAgt2Svr.mmp"),
    "sysagt2cli": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/systemagent/group/SysAgt2Cli.mmp"),
    "cenrepnotifhandler": dict(mmp="oss.FCL.sf.os.persistentdata/persistentstorage/centralrepository/cenrepnotifierhandler/group/cenrepnotifhandler.mmp"),
    "akncapserverclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/AknCapServer/group/AknCapServerClient.mmp"),
    "aknnotify": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/notifsrc/aknNotify.mmp",
                      drop=["AknSignalNotify.cpp"], extra=["src/phorepoc/avkon_lte/aknsignalnotify_ph.cpp"]),   # accepts the LTE states
    # OURS copy of AknIconSrvUtils.cpp: the installed-app icon margin is the system set's ~8%, not 12% (the same change in
    # our SvgtFbsRasterizer.cpp for vector icons) -- installed and built-in app icons draw at one size
    "aknicon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/uigraphics/AknIcon/group/AknIcon.mmp",
                    drop=["akniconsrvutils.cpp"], extra=["toolchain/shims/akniconsrv_margin/AknIconSrvUtils.cpp"],
                    # icons in 16 million colours, not 65,536
                    rss_delta={"akniconsrv.rss": "toolchain/shims/akniconsrv_margin/AknIconSrv.rss"}),
    "aknskins": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknSkins.mmp", defs=["AKNS_TRACING_ENABLED_ERROR"]),
    "eikcoctllaf": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/uiklaf/Group/EikCoCtlLaf.MMP"),
    # its DEFFILE arm is `#if defined(ARMCC)`; the def is exported under epoc32/include
    "uiklaf": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/uiklaf/Group/UIKLAF.MMP",
                   **{"def": os.path.join(EPOC32_ROOT, "include/uiklaf/private/eabi/uiklafu.def")}),
    "aknlocalskinlib": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/aknlocalskinlib.mmp"),
    "aknsoomplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/aknsoomplugin.mmp"),
    "aknswallpaperplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/aknswallpaperplugin.mmp"),
    "aknskinsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknSkinSrv.mmp", defs=["AKNS_TRACING_ENABLED_ERROR"]
                       + (["__SOP64_LP64_SHARED__"] if os.environ.get("SOP64_LP64_SHARED") == "1" else []),
                       # a photo used as wallpaper is turned as its camera noted it
                       flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/picture_turn")],
                       # SoP64: the arm64 server's chunk layout, forced first (srvinc headers include their sibling copy)
                       **(dict(arm_flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/aknskins_sop64/AknsSrvItemDef.h")],
                               drop=["aknssrvwallpaperscaling.cpp", "AknsSrvChunkLookup.cpp"],
                               extra=["toolchain/shims/aknskins_sop64/AknsSrvChunkLookup.cpp"] + _WALLPAPER_TURN)
                          if os.environ.get("SOP64_LP64_SHARED") == "1" else
                          dict(drop=["aknssrvwallpaperscaling.cpp"], extra=_WALLPAPER_TURN))),
    # SoP64 twins (see _SOP64TWIN): the 32-bit graphics clients reading the LP64 FBSERV's shared heap, the 32-bit skin
    # server client walking the LP64 skin chunk. NGA variants where the 64-bit image's 32-bit set needs NGA (bitgdi).
    "gdi_sop64": dict(mmp=f"{G}/graphicsdeviceinterface/gdi/group/GDI.MMP", drop=["FONT.CPP"],
                      extra=["toolchain/shims/fntstr_sop64/gdi/FONT.CPP"], **_SOP64TWIN),   # CFont calls on an LP64 server font
    "fntstr_sop64": dict(mmp=f"{TXT}/fontservices/fontstore/group/FNTSTORE.MMP", **_SOP64TWIN),
    "fbscli_sop64": dict(mmp=f"{G}/fbs/fontandbitmapserver/group/FBSCLI.MMP", rtti=True, **_FBSPILE, **_SOP64TWIN),
    "bitgdi_sop64": dict(mmp=f"{G}/graphicsdeviceinterface/bitgdi/group/bitgdi_gce.mmp", nga=True, **_SOP64TWIN, **_BITGDI_FONT),
    "directgdi_sop64": dict(mmp=f"{G}/graphicsdeviceinterface/directgdi/group/directgdi.mmp", nga=True, **_SOP64TWIN, **_DIRECTGDI_FONT),
    "aknskinsrv_sop64": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknSkinSrv.mmp",
                             arm_only=True, arm32_only=True, defs=["AKNS_TRACING_ENABLED_ERROR", "__SOP64_LP64_SHARED__"],
                             arm_flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/aknskins_sop64/AknsSrvItemDef.h")],
                             drop=["AknsSrvChunkLookup.cpp"], extra=["toolchain/shims/aknskins_sop64/AknsSrvChunkLookup.cpp"]),
    "aknskinrenderlib": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknSkinRenderLib.mmp", defs=["AKNS_TRACING_ENABLED_ERROR"],
                             flags=["-U__MARM_ARMV5__"],
                             x32_flags=["-D__NAKED__="]),   # x32: the non-ARM branch is an empty stub; cpudefs.h defines __NAKED__ only for MSVC/__X86GCC__  # RCL_3 fx_asm_versions.h keys its RVCT __asm paths off __MARM_ARMV5__ (master: __ARMCC__) -> take the C paths,
    "eikcdlg": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/cdlgsrc/EIKCDLG.MMP"),
    "eikcore": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuisupport/uikon/group/EIKCORE.MMP",
                    x32_flags=["-DPORT_FOFF_DYNAMIC"],
                    # root, so dynamic_cast<CAknAppUi*>(CEikAppUi*) across DLLs works (SDK apps' orientation code; King Oddball)
                    import_typeinfo=True),    # eikprivate.cpp: _FOFF(TUnlimitedFileName, iBuf[maxLength]), a run-time index
    # eikcba.cpp = OURS fix (toolchain/shims/eikcba_fix): an embedded CBA (the options menu's softkeys) keeps the
    # transparent window background it was created with -- the opaque toolbar colour showed white around its frames;
    # and the home screen's semi-transparent soft keys are one band across the bar (DrawSemiTransparency), not three boxes
    "eikcoctl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/coctlsrc/EIKCOCTL.MMP",
                     drop=["eikcba.cpp", "EIKEDWIN.CPP"], extra=["toolchain/shims/eikcba_fix/eikcba.cpp", "toolchain/shims/eikedwin_fix/eikedwin.cpp"],
                     # (-fkeep-inline-functions: CTextListItemDrawer::Font is `EXPORT_C inline` -- RVCT emitted the out-of-line body the
                     # .def exports, GCC only where something calls it, so ordinal 486 was the unimplemented-export stub)
                     flags=["-fkeep-inline-functions", "-I", os.path.join(OS_ROOT, "inc")],
                     x32_flags=["-Dabs(x)=__builtin_abs(x)"]),
    "eikctl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/eikctl/group/eikctl.mmp"),
    "eikdlg": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/dlgsrc/EIKDLG.MMP"),
    # AknEcs.cpp = OURS one-line stem of this snapshot's file (toolchain/shims/stems; the stemkit's
    # own AknEcs.cpp stem targets a newer classicui): no phone server here and the real phoneclient
    # panics 'PhSrvStartUp' -- run the emergency-call detector with a null CPhCltEmergencyCall
    # avkonu_later.def: the exports a later S60 release added after the RCL_3 .def's 4604 (CAknTasHook's performance markers, AknTasTimestamp.cpp)
    "avkon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/group/avkon.mmp",
                  drop=["aknecs.cpp", "AknAppUi.cpp", "AknAdaptiveSearchGrid.cpp", "AknDef.cpp", "akndiscreetpopupcontrol.cpp", "AknSkinnableClockFace.cpp", "AknSmileyUtils.cpp",
                        "AknSkinnableClock.cpp", "AknSignalIcon.cpp", "aknsignal.cpp", "aknsignaldataobserver.cpp", "aknindicatorpopupcontent.cpp",
                        "AknLayoutConfig.cpp"],
                  extra=["toolchain/shims/stems/AknEcs.cpp", "src/phorepoc/avkon_trace/AknAppUi.cpp", "src/phorepoc/avkon_layout/AknAdaptiveSearchGrid.cpp",
                         "src/phorepoc/avkon_later/AknTasTimestamp.cpp", "toolchain/shims/avkon_idle/AknDef.cpp",
                         "src/phorepoc/avkon_fix/akndiscreetpopupcontrol.cpp", "src/phorepoc/avkon_fix/aknlistsinst.cpp", "src/phorepoc/avkon_fix/AknSkinnableClockFace.cpp",
                         "src/phorepoc/avkon_fix/AknSmileyUtils.cpp", "src/phorepoc/avkon_fix/aknskinnableclock_ph.cpp",
                         "src/phorepoc/avkon_fix/aknlayoutconfig_ph.cpp",	# the screen modes of the display's own size (NATIVE: lines)
                         # the signal pane with a state for LTE (4G)
                         "src/phorepoc/avkon_lte/AknSignalIcon.cpp", "src/phorepoc/avkon_lte/aknsignal_ph.cpp",
                         "src/phorepoc/avkon_lte/aknsignaldataobserver_ph.cpp", "src/phorepoc/avkon_lte/aknindicatorpopupcontent_ph.cpp"],
                  rom_data=["resource\\apps\\phesignal.mif=" + os.path.join(OS_ROOT, "src/phorepoc/avkon_lte/data/phesignal.mif")],
                  **{"def": extended_def("symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/EABI/AVKONU.DEF",
                                         "src/phorepoc/avkon_later/eabi/avkonu_later.def", "avkonu.def")},
                  import_typeinfo=True),   # the AppUi typeinfo chain: CEikAppUi's real typeinfo from eikcore (see eikcore)
    "akntransitionutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/AknTransitionUtils/group/akntransitionutils.mmp"),
    # Open Dynamics Engine (in classicui!): aknphysics -- every Avkon menu/list kinetic scroll -- creates
    # an ODE world; + the classic C library it is written against
    "estlib": dict(mmp="oss.FCL.sf.os.ossrv/genericopenlibs/cstdlib/BMMP/ESTLIB.MMP", cdriver=True,
                   flags=["-fno-tree-loop-distribute-patterns", "-fno-builtin"],       # see libc
                   x32_drop=["jmp_marm.cia"], x32_extra=["toolchain/x32/x64user/xu_setjmp.cpp"]),
    # P.I.P.S. / Open C (openenvcore): the REAL libc family -- matrixmenu's libxml2 and all of
    # Track S4 (Qt) sit on it. EPOCALLOWDLLDATA throughout (ROM-DLL WSD). ewsd is emulator-only.
    # __SOFTFP: on ARM the compiler prefix (gcce.h) supplies it, not the stdapis headers
    "libm": dict(mmp=_OENV + "libm/group/libm.mmp", cdriver=True, allow_wsd=True, vfp=True, defs=["__SOFTFP="]),
    # ftable.cpp + inc/sysif.h: OURS copies -- the fd table as a flat, pre-reserved array (the segmented one's unlocked
    "backend": dict(mmp=_OENV + "backend/group/backend.mmp", cdriver=True, allow_wsd=True, static_ctors=True, defs=["__SOFTFP="],
                    incs_first=["toolchain/shims/backend_board/inc"], arm_incs_first=True,   # (ftable.cpp needs its sysif.h on ARM too)
                    drop=["ftable.cpp", "fdtransfer_cli.cpp", "fdtransfer_srv.cpp", "fdesc.cpp", "localif.cpp", "handlefms.cpp", "handlenms.cpp", "handlepms.cpp", "udirectorydesc.cpp", "upipedesc.cpp", "uredirdesc.cpp", "usocket.cpp", "usocketbase.cpp", "utilityfuns.cpp"], extra=["toolchain/shims/backend_board/ftable.cpp", "toolchain/shims/backend_board/fdtransfer_cli.cpp", "toolchain/shims/backend_board/fdtransfer_srv.cpp", "toolchain/shims/backend_board/utilityfuns.cpp", "toolchain/shims/backend_board/fdesc.cpp", "toolchain/shims/backend_board/localif.cpp", "toolchain/shims/backend_board/upipedesc.cpp", "toolchain/shims/backend_board/uredirdesc.cpp",
                           "toolchain/shims/backend_board/usocket.cpp", "toolchain/shims/backend_board/usocketbase.cpp", "toolchain/shims/backend_board/handlefms_ph.cpp", "toolchain/shims/backend_board/handlepms_ph.cpp", "toolchain/shims/backend_board/udirectorydesc_ph.cpp", "toolchain/shims/backend_board/handlenms.cpp"]),   # (fdesc.cpp: /dev/null = the null device, whose write() reports the bytes taken)
    # the server behind AF_UNIX sockets, message queues, semaphores and shared memory of the C library (backend starts it when it is needed)
    "libcipcserver": dict(mmp=_OENV + "backend/ipcserver/ipcsrv/group/ipcserver.mmp", rom="libcipcserver.exe", defs=["__SOFTFP="], cdriver=True),
    # mutex.cpp + condvar.cpp: OURS copies fixing the static-initializer race (_InitOnce / _staticCondInit read the state
    "libpthread": dict(mmp=_OENV + "libpthread/group/libpthread.mmp", cdriver=True, allow_wsd=True, static_ctors=True, defs=["__SOFTFP="],
                       # + lock-free pthread_getspecific (key nodes kept on delete, inserts published with a barrier)
                       drop=list(_PTHR), extra=["toolchain/shims/libpthread_board/" + f for f in _PTHR],
                       # mutextypes.h: the per-mutex data lock is an RFastLock (no exec uncontended); every TU must see it
                       incs_first=["toolchain/shims/libpthread_board/inc"], arm_incs_first=True),
    # Open C++ (STLport; ossrv/stdcpp): the STL for release code that uses it -- first user the Symbian^4 system tone
    # server (std::map). Over P.I.P.S. as its mmp says
    "libstdcpp": dict(mmp="oss.FCL.sf.os.ossrv/stdcpp/group/libstdcpp.mmp", cdriver=True, allow_wsd=True,
                      static_ctors=True, rtti=True, defs=["__SOFTFP="], incs_first=STLPORT_X32, arm_incs_first=True,
                      # (-fkeep-inline-functions: its WSD accessors are `inline` AND exported -- RVCT/GCCE's dllexport
                      # emitted an out-of-line copy, ELF GCC only where not inlined -> unresolved in other TUs)
                      x32_flags=STLPORT_X32_FLAGS + ["-fkeep-inline-functions"], arm_flags=["-fexceptions", "-include", os.path.join(OS_ROOT, "toolchain/shims/stdcpp_board/gcce_nothrow.h")] + STLPORT_X32_FLAGS,
                      supcxx_drop=["eh_exception.o"],   # (dll_main.cpp defines std::exception / bad_exception itself)
                      own_new=True, own_newdel=True,   # (libstd_cpp_init.cpp: its own operator new/delete, x86 / ARM)
                      extra=["toolchain/shims/stdcpp_board/stdcpp_x32.cpp"]),
    # (arm32_only: the runtime of 32-bit ARM EABI SDK apps -- stdnew, libstdcppv5 and the compsupp DLLs -- which no
    # 64-bit ARM image imports; arm_only alone = every ARM architecture, arm64 included)
    # Standard C++ (genericopenlibs/cppstdlib): stdnew.dll = the STDCPP target type's operator new/delete + std::exception,
    "stdnew": dict(arm_only=True, arm32_only=True, mmp="oss.FCL.sf.os.ossrv/genericopenlibs/cppstdlib/group/stdnew.mmp", cdriver=True, rtti=True,
                   # (STDCPP: __SYMBIAN_STDCPP_SUPPORT__ from the mmp; built with exceptions on as the GCCE flm does -- cxx_eh)
                   defs=["__SOFTFP="], own_new=True, own_newdel=True, cxx_eh=True, allow_wsd=True,
                   supcxx_drop=["eh_exception.o", "new_handler.o"],
                   extra=["toolchain/shims/stdcpp_board/stdnew_nothrow.cpp"]),   # (exception.cpp / set_new_handler.cpp define them)
    # libstdcppv5.dll (UID3 0x20017610): the Standard C++ library (STLport 5) SDK apps built with the STDCPP plug-in import
    "libstdcppv5": dict(arm_only=True, arm32_only=True, mmp="oss.FCL.sf.os.ossrv/genericopenlibs/cppstdlib/group/libstdcpp.mmp", cdriver=True, allow_wsd=True,
                        static_ctors=True, rtti=True, defs=["__SOFTFP="], own_new=True,
                        # the stream classes' typeinfo/vtables/VTTs (STLport's GCC config skips the library's forced
                        # instantiations; SDK apps import them -- std::stringstream died EUSRNIMP)
                        extra=["toolchain/shims/stdcpp_board/stream_instantiate.cpp", "toolchain/shims/stdcpp_board/typeinfo_ne.cpp"]),
    "sqlite3": dict(mmp="oss.FCL.sf.os.persistentdata/persistentstorage/sqlite3api/GROUP/sqlite3.mmp", cdriver=True, allow_wsd=True,
                    defs=["__SOFTFP="]),
    "libc": dict(mmp=_OENV + "libc/group/libc.mmp", cdriver=True, allow_wsd=True, static_ctors=True, defs=["__SOFTFP="],
                 # a C library must not be "optimised" into calls to itself: the loop-idiom pass turned
                 # memset()'s own loop into a memset call (infinite recursion), and builtin folding
                 # turned calloc()'s malloc+memset body into a calloc call (infinite loop)
                 flags=["-fno-tree-loop-distribute-patterns", "-fno-builtin"],
                 # x32 only: arith.h without Sudden_Underflow (x86 has gradual underflow; the ARM one flushes subnormals) -- dtoa() of subnormals
                 incs_first=["toolchain/shims/libc_gdtoa_x32"],
                 # (ARM) getenv.c's `inline __findenv` is never emitted by GCC -> the libc export slot is an unimpl stub and
                 # setenv() dies EUSRNIMP: toolchain/shims/libc_findenv/getenv.c compiles it with `inline` defined away
                 # ualloc.cpp: malloc() rounds every request to a multiple of 8 (RHybridHeap's slab cells come in 4-byte
                 # steps, so small blocks were 4 mod 8; GLib keeps lock bits in a pointer's low three bits)
                 # ucrt0.cpp: a command line's < / > redirections count only outside quotes (2010 cut every argument
                 # holding one: `zsh -c 'wc < f'` lost its redirection, awk '$1>2' its program)
                 # getaddrinfo.c: whole IPv6 addresses when any family is asked for, and "localhost" in both
                 # getnameinfo.c: takes the short IPv4 address that getsockname() and accept() return (ssh -L, libdbus)
                 # clock_funcs.cpp: clock_gettime() gave microseconds since the year 0 as nanoseconds; CLOCK_MONOTONIC
                 # refill.c: a line on standard input longer than stdio's buffer overwrote the memory behind it
                 # mmap.cpp, anon.cpp: (LP64) memory that belongs to no file, of any size
                 # sysconfig.c, hardware.cpp: the number of processors; (LP64) the size of the RAM
                 # sendmsg.c, recvmsg.c: no control data is said to have come; a descriptor to pass is an error; empty datagrams
                 drop=["getenv.c", "getaddrinfo.c", "getnameinfo.c", "ualloc.cpp", "ucrt0.cpp", "clock_funcs.cpp", "sendmsg.c", "recvmsg.c", "refill.c", "mmap.cpp", "sysconfig.c"],
                 extra=["toolchain/shims/libc_mman/mmap.cpp", "toolchain/shims/libc_mman/anon.cpp", "toolchain/shims/libc_sysconf/sysconfig.c", "toolchain/shims/libc_sysconf/hardware.cpp",
                        "toolchain/shims/libc_findenv/getenv.c", "toolchain/shims/libc_getaddrinfo/getaddrinfo.c", "toolchain/shims/libc_getnameinfo/getnameinfo.c", "toolchain/shims/libc_alloc8/ualloc.cpp",
                        "toolchain/shims/libc_cmdline/ucrt0.cpp", "toolchain/shims/libc_clock/clock_funcs.cpp",
                        "toolchain/shims/libc_msg/sendmsg.c", "toolchain/shims/libc_msg/recvmsg.c", "toolchain/shims/libc_stdin/refill.c"],
                 x32_drop=["jmp_marm.cia", "vfscanf.c", "getenv.c", "getaddrinfo.c", "getnameinfo.c", "ualloc.cpp", "ucrt0.cpp", "clock_funcs.cpp",
                           "sendmsg.c", "recvmsg.c", "refill.c", "mmap.cpp", "sysconfig.c"],
                 x32_extra=["toolchain/x32/x64user/xu_setjmp.cpp",
                            "toolchain/shims/libc_mman/mmap.cpp", "toolchain/shims/libc_mman/anon.cpp",
                            "toolchain/shims/libc_sysconf/sysconfig.c", "toolchain/shims/libc_sysconf/hardware.cpp",
                            "toolchain/x32/x64user/libc_vfscanf_x32.c",
                            "toolchain/shims/libc_findenv/getenv.c",
                            "toolchain/shims/libc_getaddrinfo/getaddrinfo.c", "toolchain/shims/libc_getnameinfo/getnameinfo.c",
                            "toolchain/shims/libc_alloc8/ualloc.cpp",
                            "toolchain/shims/libc_cmdline/ucrt0.cpp", "toolchain/shims/libc_clock/clock_funcs.cpp",
                            "toolchain/shims/libc_msg/sendmsg.c", "toolchain/shims/libc_msg/recvmsg.c", "toolchain/shims/libc_stdin/refill.c"],
                 # the names of network services: without the file getservbyname() and getaddrinfo(host, "http") find nothing
                 rom_data=["resource\\pips\\services=config/pips/services"]),
    # hands signals from process to process; the C library starts it when a program first needs it. Without it sigaction() fails in every program
    "signalserver": dict(mmp=_OENV + "backend/group/signalserver.mmp"),
    # the comms/time client DLLs backend + libc import (thin RSessionBase clients: their servers
    # are absent, so Connect() fails cleanly instead of hitting a loud unimpl stub)
    "rpipe": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/euser/rpipe.mmp"),
    "esock": dict(mmp="oss.FCL.sf.os.commsfw/datacommsserver/esockserver/group/ESOCK.MMP",
                  flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/foff_builtin.h")]),
    "insock": dict(mmp="oss.FCL.sf.os.networkingsrv/esockapiextensions/internetsockets/group/insock.mmp"),
    "tzclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/tzservices/tzserver/group/TimeZoneClient.mmp"),
    # the time-zone server (zone rules + DST from tzdb.dbz) + the SQL server its user-data store needs:
    "sqlite": dict(mmp=f"{PDATA}/persistentstorage/sql/GROUP/sqlite.mmp", cdriver=True),
    "sqlsrv": dict(mmp=f"{PDATA}/persistentstorage/sql/GROUP/SqlSrv.mmp"),
    "sqldb": dict(mmp=f"{PDATA}/persistentstorage/sql/GROUP/SqlDb.mmp"),
    "tzserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/tzservices/tzserver/group/TimeZoneServer.mmp",
                     drop=["tzlocalizationdb.cpp"], extra=["src/phorepoc/tz/tzlocalizationdb.cpp"]),   # a cut-short localization database is rebuilt (it restart-looped the boot)
    "ode": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/ode/group/ode.mmp", allow_wsd=True),   # odeStaticData + joint vtables
    "aknphysics": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/aknphysics/group/aknphysics.mmp"),
    "gfxtrans": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/graphicseffects/group/GfxTransEffect.mmp"),
    # the resolver's vibra player (ECom): touch feedback through HWRM vibra -> our vibra plug-in (src/hwrm)
    "tactilevibraplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tactilefeedback/tactilefeedbackresolver/plugins/tactilevibraplugin/group/tactilevibraplugin.mmp",
                               # + OURS: the 0-100 strength mapped onto its 0-3 levels (src/tactilevibra)
                               drop=["tactilevibraplayer.cpp"], extra=["src/tactilevibra/tactilevibraplayer.cpp"]),
    "tactilefeedbackresolver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tactilefeedback/tactilefeedbackresolver/group/tactilefeedbackresolver.mmp",
        # tree skew: the source uses KProEngSilenceMode but this snapshot's profiles-services
        # ProfileEngineInternalCRKeys.h predates it (later releases: 0x80000202, after
        # KProEngMasterVolume/Vibra). An absent key just reads KErrNotFound = "not silent".
        defs=["KProEngSilenceMode=0x80000202u"]),
    "touchfeedback": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tactilefeedback/tactilefeedbackclient/group/touchfeedback.mmp"),
    "aknlistloadertfx": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/AknListLoaderTfx/group/aknlistloadertfx.mmp"),
    "aknpictograph": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/pictographs/AknPictograph/group/AknPictograph.mmp"),
    "hlplch": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uiutils/hlplch/group/hlplch.mmp"),
    "numbergrouping": dict(mmp="oss.FCL.sf.os.textandloc/textandlocutils/numbergrouping/group/NumberGrouping.mmp"),
    "findutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uiutils/Findutil/group/FindUtil.mmp"),
    # its polymorphic implementation: CFindUtil::ConstructL RLibrary::Loads it -- without it every
    "findutilimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uiutils/Findutil/group/FindUtilImpl.mmp"),
    "jplangutil": dict(mmp="oss.FCL.sf.os.textandloc/textandlocutils/jplangutil/group/jplangutil.mmp"),
    "etul": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/uigraphicsutils/group/etul.mmp"),
    "eiksrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuisupport/uikon/group/eiksrv.mmp"),
    "featmgr": dict(mmp="oss.FCL.sf.os.persistentdata/featuremgmt/featuremgr/group/featmgr.mmp"),
    # OURS: minimal native WSERV client (absolute mmp path = outside baseline/)
    "wsclient": dict(mmp=os.path.join(OS_ROOT, "src/wsclient/wsclient.mmp")),
    "wsblit": dict(mmp=os.path.join(OS_ROOT, "src/wsblit/wsblit.mmp")),
    # the first OpenGL ES 2.0 program (GPU plan G2/G4): an ordinary GL client of libEGL.dll + libGLESv2.dll (until
    "glestri": dict(mmp=os.path.join(OS_ROOT, "src/glestri/glestri.mmp"), vfp=True, test=True, defs=["__declspec(x)="]),
    # GPU plan (d): N overlapping EGL window surfaces (one translucent) = N+1 composition layers each frame
    "phegpulayers": dict(mmp=os.path.join(OS_ROOT, "src/phegpulayers/phegpulayers.mmp"), vfp=True, test=True, defs=["__declspec(x)="]),
    # the OpenGL ES 1.1 (fixed-function) twin: libGLESv1_CM.dll
    "gles1tri": dict(mmp=os.path.join(OS_ROOT, "src/gles1tri/gles1tri.mmp"), vfp=True, test=True, defs=["__declspec(x)="]),
    # an RSgImage as an EGL pixmap surface: GL draws into it, the CPU sees it, the CPU writes it, GL sees that (EGL 1.4 3.9)
    "glpixmaptest": dict(mmp=os.path.join(OS_ROOT, "src/glpixmaptest/glpixmaptest.mmp"), vfp=True, test=True, defs=["__declspec(x)="]),
    # --- system servers the UI framework talks to ------------------------------------
    "baksrv": dict(mmp=f"{OSSRV}/lowlevellibsandfws/apputils/group/Baksrv.mmp"),
    "baksrvs": dict(mmp=f"{OSSRV}/lowlevellibsandfws/apputils/group/Baksrvs.mmp"),
    "eikbackupsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuisupport/uikon/group/EIKBACKUPSRV.MMP"),
    # S60 layout data: PRE-GENERATED CDL instances (aknlayout2/generated), as ECOM plug-ins
    "aknlayout2adaptation": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/AknLayout2Adaptation.mmp"),
    "aknlayout2hierarchy": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/aknlayout2hierarchy.mmp"),
    "layoutinst": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/../generated/layoutinst.mmp", rom="101fe2aa.dll"),
    "layoutinst_nhd4": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/../generated/Nhd4_akn_app/layoutinst_nhd4.mmp", rom="2001cb93.dll"),
    # the nHD UiAccel layout pack (AknLayoutScalable_UiAccel: the Alf widgets, Photos' cover-flow; CdlEng 1 without it)
    "layoutinst_nhd4_uiaccel": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/aknlayout2/group/../generated/Nhd4_uiaccel/uiaccel_layoutinst_nhd4.mmp", rom="2001e2b1.dll"),
    "cdlserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/layouts/cdl/CdlServer/group/CdlServer.mmp"),
    # WSERV-side animation plug-ins (RAnimDll::Load by name)
    "clocka": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/clockanim/group/CLOCKA.MMP"),
    "bmpansrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/bmpanimation/group/BmpAnSrv.mmp"),
    "aknanimdll": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/animdllsrc/AknAnimDll.mmp"),
    # silent-profile fix: error/information/confirmation tones obey KProEngActiveWarningTones (the 2010 key sound server gates only the warning tone)
    "eiksrvui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/srvuisrc/EIKSRVUI.MMP",
                     drop=["eikkeysoundserver.cpp"], extra=["toolchain/shims/eiksrvui_tone/eikkeysoundserver.cpp"],
                     flags=["-iquote", _resolve_src("baseline/symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/srvuisrc"),
                            "-iquote", _resolve_src("baseline/symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/srvuiinc")]),
    "aknnotifyplugin2": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/group/AknNotifyPlugin2.mmp"),
    "aknnotifyplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/AknNotifyPlugin_dll/group/AknNotifyPlugin.mmp"),
    "platformver": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/PlatformEnv/platformver/group/platformver.mmp"),
    "platformenv": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/PlatformEnv/group/PlatformEnv.mmp",
                        x32_drop=["driveinfopatchdata.cpp"], x32_extra=["toolchain/shims/driveinfo_board/driveinfopatchdata.cpp"],
                        **{"def": "oss.FCL.sf.os.devicesrv/commonservices/PlatformEnv/EABI/PlatformEnvCenRepU.DEF"}),
    "disknotifyhandler": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/PlatformEnv/disknotifyhandler/group/disknotifyhandler.mmp"),
    # Clock died EUSRNIMP in CDRMHelper::NewL(CCoeEnv&))
    # repository server, and the standard key storage it loads
    "rightsserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/RightsServer.mmp",
                         # a new name for the volume was taken for tampering: all rights deleted, system restarted
                         drop=["dirwatcher.cpp"], extra=["toolchain/shims/drm_watch/dirwatcher.cpp"]),
    "dcfrepsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DcfRepSrv.mmp"),
    "drmstdkeystorage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmStdKeyStorage.mmp"),
    "wmdrmfileserverclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/wmdrm/wmdrmengine/wmdrmfileserver/client/group/wmdrmfileserverclient.mmp"),
    # rtti: the release's .def exports the typeinfo of CRequestor, RPositioner, RPositionerSubSessionBase, CPositioningPtrHolder,
    # TPositionModuleStatusEvent(Base); without RTTI they are unimplemented ordinals (lbs.dll.unimpl: GAP 311-317), and a client
    # whose RTTI vtables sit over those classes (the Qt Location plug-in of a GPS application) panics EUSRNIMP on first use
    "lbs": dict(mmp="oss.FCL.sf.os.lbs/locationmgmt/locationcore/LbsClient/LbsApi/group/Lbs.mmp", rtti=True),
    "eposindicator": dict(mmp="oss.FCL.sf.os.lbs/locationmgmt/locationcore/lbslocindicatorlib/group/epos_locationindicatorlibrary.mmp"),
    # the DRM helper's server (CDRMHelper::ConstructL connects to it)
    "drmhelperserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmhelper/drmhelperserver/group/DRMHelperServer.mmp"),
    "drmhelper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmhelper/group/Drmhelper.mmp",
                      **{"def": "oss.FCL.sf.mw.drm/omadrm/drmhelper/EABI/DRMHelperU.DEF"},
                      # -- the DRM engine clients it needs are built; Clock's datetime view calls NewL
                      x32_mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmhelper/group/Drmhelper.mmp", x32_real=True),
    # the Uikon library plug-in (KUikonLibraryUid): installs the AppUi factory, dialog
    # factories, status-pane resource -- without it CEikonEnv has no iAppUiFactoryArray
    "akninit": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/initsrc/akninit.mmp"),
    # Symbian's OWN null transition-effects adapter (no TFX engine on this board)
    "gfxtransadapter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/lafagnosticuifoundation/graphicseffects/group/GfxTransAdapterStub.mmp",
                            rom="gfxtransadapter.dll"),
    "remotegc": dict(mmp=f"{G}/windowing/windowserver/group/remotegc_nonnga.mmp", rom="remotegc.dll"),
    # Content Access Framework (the skin server asks it whether a skin file is DRM-protected;
    # with no agent plug-ins everything resolves to the built-in F32 agent = plain files)
    "cafutils": dict(mmp="oss.FCL.sf.os.security/contentmgmt/contentaccessfwfordrm/group/CafUtils.mmp"),
    "caf": dict(mmp="oss.FCL.sf.os.security/contentmgmt/contentaccessfwfordrm/group/caf.mmp"),
    "f32agentui": dict(mmp="oss.FCL.sf.os.security/contentmgmt/contentaccessfwfordrm/group/f32agentui.mmp"),
    "f32agent": dict(mmp="oss.FCL.sf.os.security/contentmgmt/contentaccessfwfordrm/group/f32agent.mmp"),
    # C32 = the comms (serial) server AND its client API (RCommServ/RComm). x32_real without x32_mmp makes it the REAL
    # component on both architectures (build_mmp.py: `real = x32_real and not x32_mmp`): the drop/extra below only
    # describe the OLD null provider (toolchain/shims/c32_null/, no server half) and are ignored. On the phone the
    # server runs (RCommServ::Connect -> 0, boot 2734) and loads CSYs by name: see "ecuart" below.
    "c32": dict(mmp="oss.FCL.sf.os.commsfw/serialserver/c32serialserver/group/C32.MMP",
                drop=["cc_utl.cpp", "cs_man.cpp", "cs_port.cpp", "cs_ses.cpp", "cs_svr.cpp", "cs_time.cpp",
                      "cs_utl.cpp", "cs_v02.cpp", "cs_roles.cpp", "cs_thread.cpp", "cs_glob.cpp", "cs_log.cpp"],
                extra=["toolchain/shims/c32_null/c32_null.cpp"],
                x32_real=True),
    # ECUART.CSY: the serial CSY (RComm "COMM::<unit>" -> the serial LDD's unit): C32's LoadCommModule(ECUART) failed
    # KErrNotFound without it; it runs on the board's Comm PDDs (its UARTs, USB serial units)
    "ecuart": dict(mmp="oss.FCL.sf.os.commsfw/serialserver/serialportcsy/ECUART.MMP", rom="ecuart.csy", arm_only=True),
    "alarmshared": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/commonappservices/alarmserver/Group/AlarmShared.mmp"),
    "alarmclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/commonappservices/alarmserver/Group/AlarmClient.mmp"),
    # the alarm server itself: eiksrvs starts it once akncapserver is up (EIKSRVUI.CPP
    # DoAlarmServerStartupL) and User::Invariant()s if it cannot
    "backuprestorenotification": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/commonappservices/backuprestorenotification/group/BackupRestoreNotification.mmp"),
    "ssmadaptationcli": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/sus/group/ssmadaptationcli.mmp"),
    "alarmserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/commonappservices/alarmserver/Group/AlarmServer.mmp"),
    # SSM utility server: hosts !SusAdaptionSrv (the alarm server needs its RTC adaptation) +
    # Symbian's OWN reference adaptation plug-ins (the loader's fallback when no vendor ones exist)
    "ssmsuscli": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/sus/group/ssmsuscli.mmp"),
    "ssmutilsrv": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/sus/group/ssmutilsrv.mmp"),
    # (estart.cpp TFSStartup::StartSystem), so its mere presence flips the boot. File set = the release's ibys:
    # ssma.iby, ssmpolicyplugins.iby, ssmcompatibility.iby, ssmcmdlists.iby, ssmcustcmds/ssmutilityplugins/...
    # excluded it when domaincli did not exist yet). make_phorepoc_rom.sh uses this image for BOOT=ssm.
    "e32strt": dict(mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/estart/estart.mmp", ssm=True,
                    drop=["estart.cpp"], extra=["toolchain/shims/estart_board/estart.cpp"],
                    flags=["-iquote", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/estart")]),
    "sysstatemgr": dict(mmp=f"{_SSM}/systemstatemgr/ssm/group/ssmserver.mmp", ssm=True,
                        # names the error when the start-up hierarchy is refused (a panic tells only the place), and who asks for another state (restart, switch off)
                        drop=["main.cpp", "ssmsession.cpp"], extra=["toolchain/shims/ssm_main/main.cpp", "toolchain/shims/ssm_main/ssmsession.cpp"]),
    "ssmcmd": dict(mmp=f"{_SSM}/systemstatemgr/cmd/group/ssmcmd.mmp", rtti=True, ssm=True,   # dynamic_cast (command factory)
                   # the two property commands called the state manager synchronously and could deadlock with it (ph_ssm_call.h)
                   drop=["cmdcreateswp.cpp", "cmdreqswpchange.cpp"],
                   extra=["toolchain/shims/ssmcmd/cmdcreateswp_ph.cpp", "toolchain/shims/ssmcmd/cmdreqswpchange_ph.cpp"]),
    "ssmclecli": dict(mmp=f"{_SSM}/systemstatemgr/cle/group/clecli.mmp", ssm=True),   # static libs of sysstatemgr
    "ssmclesrv": dict(mmp=f"{_SSM}/systemstatemgr/cle/group/clesrv.mmp", ssm=True),
    "ssmmapperutility": dict(mmp=f"{_SSM}/ssmmapperutility/group/ssmmapperutility.mmp"),   # shared (syslangutil, ssmuiproviderdll): every ROM
    "ssmstartsafe": dict(mmp=f"{_SSM}/systemstatemgr/ss/group/ssmstartsafe.mmp", ssm=True),
    "ssmpolicybase": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmpolicybase/group/ssmpolicybase.mmp", ssm=True),
    "ssmstatepolicybase": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmstatepolicybase/group/ssmstatepolicybase.mmp", ssm=True),
    "ssmswppolicybase": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmswppolicybase/group/ssmswppolicybase.mmp", ssm=True),
    "ssmstartuppolicy": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmstartuppolicy/group/ssmstartuppolicy.mmp", rom="ssm.state.policy.0000.dll", ssm=True),
    "ssmshutdownpolicy": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmshutdownpolicy/group/ssmshutdownpolicy.mmp", rom="ssm.state.policy.0002.dll", ssm=True),
    "ssmfailpolicy": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmfailpolicy/group/ssmfailpolicy.mmp", rom="ssm.state.policy.0003.dll", ssm=True),
    "ssmuiswppolicy": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmuiswppolicy/group/ssmuiswppolicy.mmp", ssm=True),
    "ssmnoncriticalswppolicy": dict(mmp=f"{_SSM}/ssmpolicyplugins/ssmnoncriticalswppolicy/group/ssmnoncriticalswppolicy.mmp", ssm=True),
    "gsastatepolicynormal": dict(mmp=f"{_SSM}/systemstateplugins/gsapolicy/group/gsastatepolicynormal.mmp", rom="ssm.state.policy.0001.dll", ssm=True),
    # the SAA compatibility layer: saa*adaptation.dll installed under the generic names SSM's adaptation server loads
    "saastateadaptation": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/saastateadaptation.mmp", rom="stateadaptation.dll", ssm=True),
    "saasimadaptation": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/saasimadaptation.mmp", rom="simadaptation.dll", ssm=True),
    "saartcadaptation": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/saartcadaptation.mmp", rom="rtcadaptation.dll", ssm=True),
    "saamiscadaptation": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/saamiscadaptation.mmp", rom="miscadaptation.dll", ssm=True),
    "saaemergencycallrfadaptation": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/saaemergencycallrfadaptation.mmp", rom="emergencycallrfadaptation.dll", ssm=True),
    "startupadaptationadapter": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/startupadaptationadapter.mmp", ssm=True),
    "startupadaptationstub": dict(mmp="oss.FCL.sf.adapt.stubs/systemswstubs/startupadaptationstub/group/startupadaptationstub.mmp", ssm=True,
                                  # -> ekern/xk_power.cpp), as a licensee adaptation does; the stub only answered
                                  drop=["startupadaptationstub.cpp"], extra=["toolchain/shims/sastub_board/StartupAdaptationStub.cpp"],
                                  # the stub's own (commented-out) MACRO: builds sastubeventlistener.cpp, the P&S 0x0AA01499/1 event
                                  # channel the licensee TSY raises the SIM event through (the shim creates the listener always)
                                  defs=["__STARTER_MODULE_TEST_SUPPORT__"]),
    "ssmclayersup": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/ssmclayersup.mmp", ssm=True),
    "rfstatusswppolicy": dict(mmp=f"{_SSM}/systemstatereferenceplugins/clayer/group/rfstatusswppolicy.mmp", ssm=True),
    "customcmds": dict(mmp=f"{_SSM}/systemstatereferenceplugins/custcmd/group/customcmds.mmp", ssm=True,
                       # the SIM check of a phone without a card (or with a locked one) is not an error of the start-up
                       drop=["cmdpublishsimownedandchanged.cpp"], extra=["toolchain/shims/custcmd_fix/cmdpublishsimownedandchanged.cpp"],
                       rom_data=["private\\10202be9\\2001d2aa.txt=baseline/symbian-2010/" + _SSM + "/systemstatereferenceplugins/custcmd/group/2001d2aa.txt"]),   # ssmcompatibility.iby
    "swppolicy_simstatus": dict(mmp=f"{_SSM}/systemstatereferenceplugins/custcmd/group/swppolicy_simstatus.mmp", rom="ssm.swp.policy.simstatus.dll", ssm=True),
    # the command lists (resources only) + the custom-command / utility plug-ins they name
    # hbdevicedialogappserver, emcore, hsapplicationlauncher -- critical, unbuildable); RCL_3 starts ailaunch +
    "ssmcmdlists": dict(mmp="../symbian-rcl3/" + _SSM + "/ssmcmdlists/group/ssmcmdlists.mmp", rsc_only=True, ssm=True,
                        # its own tree's substate/SWP ids (master reaches them through its .epoc32 export)
                        rsc_incs=["baseline/symbian-rcl3/" + _SSM + "/ssmpolicyplugins/inc"],
                        rss_delta={"noncriticalcmdlist_hw.rss": "config/ssm/noncriticalcmdlist_hw.rss",
                                   "securitycheckcmdlist.rss": "config/ssm/securitycheckcmdlist.rss"}),
    "ssmsystemcmds": dict(mmp=f"{_SSM}/ssmcustcmds/ssmsystemcmds/group/ssmsystemcmds.mmp", ssm=True),
    "ssmactivitycmd": dict(mmp=f"{_SSM}/ssmcustcmds/ssmactivitycmd/group/ssmactivitycmd.mmp", ssm=True),
    "ssmdiskreserver": dict(mmp=f"{_SSM}/ssmcustcmds/ssmdiskreserver/group/ssmdiskreserver.mmp", ssm=True),
    "ssmlangselcmd": dict(mmp=f"{_SSM}/syslangutil/ssmlangselcmd/group/ssmlangselcmd.mmp", ssm=True),
    "cmncustomcmds": dict(mmp=f"{_SSM}/systemstateplugins/cmncustomcmd/group/cmncustomcmds.mmp", ssm=True),
    "conditionevaluator": dict(mmp=f"{_SSM}/systemstateplugins/conditionevaluator/group/conditionevaluator.mmp", ssm=True),
    "ssmpowersup": dict(mmp=f"{_SSM}/ssmutilityplugins/ssmpowersup/group/ssmpowersup.mmp", ssm=True),
    "ssmlocaleobserversup": dict(mmp=f"{_SSM}/ssmutilityplugins/ssmlocaleobserversup/group/ssmlocaleobserversup.mmp", ssm=True),
    # the System Health Management set SSM runs with (shma.iby; the systemstarter copies are the sysstart era):
    # sysmon + its client, startsafe, restartsys, startup properties, and loadsysmon.dll -- the proxy SSM loads
    # by name (without it every monitored start left KErrNotSupported: "sysmon lib is not installed")
    "sysmon": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/sysmonsrv.mmp", ssm=True),
    "sysmoncli": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/sysmoncli.mmp", ssm=True),
    "startupproperties": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/startupproperties.mmp"),
    "startsafe": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/startsafe.mmp", ssm=True),
    "restartsys": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/restartsys.mmp", ssm=True),
    # which starts every app registered in the DSC store (dscstore.dll, a secure DBMS database) -- S60's startup list
    # for installed apps (SWI's startuplistupdater registers them). amastart.iby; DBMS variant (bld.inf default).
    # The starter trio is SSM-only (it needs startsafe/sysmon); the DSC store is not gated -- dscadd uses it in any ROM
    "loadamastart": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/group/loadamastart.mmp", ssm=True),
    "amastart": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/group/amastartdll.mmp", ssm=True),
    "amastarter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/group/amastartexe.mmp", ssm=True),
    "dscstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/group/dscstore.mmp",
                     rom_data=["private\\100012a5\\policy\\2000836D.spd=baseline/symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/group/2000836D.spd"]),
    "loadsysmon": dict(mmp="oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/group/loadsysmon.mmp", ssm=True),
    # the S^3 lists' critical starts (RCL_3 ssmcmdlists): the accessory server, the S60 Startup application (+ its
    # fail-list custom command), the touch-screen calibration command (first boot, when the feature is on)
    "accserver": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccServer.mmp", ssm=True),
    "accsrvutil": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccSrvUtil.mmp", ssm=True),
    "acccontrol": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccControl.mmp", ssm=True),
    "asyproxy": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/ASYProxy.mmp", ssm=True),
    "asycomms": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/ASYComms.mmp", ssm=True),
    "startup": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/Startup/group/startup.mmp", ssm=True,
                    drop=["startupview.cpp"], extra=["toolchain/shims/startup/startupview_ph.cpp"]),
    "syserrcmd": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/Startup/syserrcmd/group/syserrcmd.mmp", ssm=True),
    "tsccustcmds": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/systemswuis/touchscreencalib/tsccustcmds/group/tsccustcmds.mmp", ssm=True),
    # the locale DLLs SSM's language selection loads (ssmlangselcmd; the S^3 split locale model): English (UK) --
    # the bootui boot never loaded any, euser's built-in locale stood in
    "elocl_language_en_gb": dict(mmp="oss.FCL.sf.mw.uiresources/locales/loce32/language/group/elocl_language_en_gb.mmp", rom="elocl_lan.001", ssm=True),
    "elocl_region_gb": dict(mmp="oss.FCL.sf.mw.uiresources/locales/loce32/region/group/elocl_region_gb.mmp", rom="elocl_reg.826", ssm=True,
                            flags=["-finput-charset=ISO-8859-1"]),   # a Latin-1 pound sign in a wide _LIT (RVCT read Latin-1)
    "elocl_collation_en": dict(mmp="oss.FCL.sf.mw.uiresources/locales/loce32/collation/group/elocl_collation_en.mmp", rom="elocl_col.001", ssm=True),
    # the apparc starter SSM's start-safe loads by name (WAIT_FOR_APPARC_INIT; missing -> KErrNotSupported)
    "apstart": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/apstart/apstart.mmp", ssm=True),
    # SysAp's key-sound publisher (a WSERV animation DLL, RAnimDll::Load by name in CSysApKeySndHandler)
    "nspswsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/NspsWsPlugin/group/NspsWsPlugin.mmp", ssm=True),   # SysAp (RAnimDll)
    # SSM's restart proxy (sysmon RLibrary::Loads "custrestartsys.dll", else "restartsys.dll", by ordinal 1/2): without it
    "custrestartsys": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sysstatemgmt/sysrestart/group/sysrestart.mmp", ssm=True,
                           **{"def": "../symbian-rcl3/oss.FCL.sf.os.devicesrv/systemhealthmanagement/systemhealthmgr/eabi/restartsysu.def"}),
    "keypublisherplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/mediakeys/KeyPublisherPlugin/group/KeyPublisherPlugin.mmp", ssm=True),
    "akncustcmds": dict(mmp=f"{CUI}/uifw/AknGlobalUI/akncustcmds/group/akncustcmds.mmp", ssm=True),
    # the Avkon System Startup Extension plug-in (ECOM 0x1020506C): "enable global notes" publishes KUikGlobalNotesAllowed = 1, which
    # Avkon's transition manager, AknCapServer (idle window group), the phone app's notes and the WLAN/disk notes wait for;
    # without it global queries (the roaming query) stay invisible. Run at the end of the boot by OUR SSM bridge pheextcmd
    # (S60's own plug-in runner was never published)
    "avkonstartupextensionplugin": dict(mmp=f"{CUI}/uifw/AknGlobalUI/avkonstartupextplg/group/avkonstartupextensionplugin.mmp", ssm=True),
    "pheextcmd": dict(mmp=os.path.join(OS_ROOT, "src/pheextcmd/pheextcmd.mmp"), ssm=True),
    # + its init script (Z:\private\100059C9\ScriptInit.txt, run by SSM's rfscustcmd at every UI start; a product file
    # runs only the RFS plug-ins' parts (PLUGINS), as the release's own script0/script1 do
    "rfsserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/Rfs/group/rfsMain.mmp", ssm=True,
                      rom_data=["private\\100059C9\\ScriptInit.txt=config/rfs/ScriptInit.txt"]),
    "mediatorpluginbase": dict(mmp="oss.FCL.sf.os.devicesrv/mediator/group/MediatorPluginBase.mmp", ssm=True),
    "mediatorserver": dict(mmp="oss.FCL.sf.os.devicesrv/mediator/group/MediatorServer.mmp", ssm=True),
    "rfscustcmd": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/Rfs/Plugins/rfscustcmd/group/rfscustcmd.mmp", ssm=True),
    "stateadaptationref": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstateplugins/adptplugin/group/stateadaptationref.mmp"),
    "rtcadaptationref": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstateplugins/adptplugin/group/rtcadaptationref.mmp"),
    "simadaptationref": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstateplugins/adptplugin/group/simadaptationref.mmp"),
    "miscadaptationref": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstateplugins/adptplugin/group/miscadaptationref.mmp"),
    "emergencycallrfadaptationref": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstateplugins/adptplugin/group/emergencycallrfadaptationref.mmp"),
    # the alarm alert control eiksrvs hands to the alarm server's alert session (NewAlarmL)
    "eikalert": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/EikStd/alertsrc/Eikalert.mmp"),
    # the alarm UI plug-in eikalert loads by name (organizer's thin wrapper -> AknAlarmService)
    "almalert": dict(mmp="oss.FCL.sf.app.organizer/alarmui/group/AlmAlert.mmp"),
    # the alarm window and its sound: akncapserver loads it by name for its alarm service (CAknCapServer::CreateServiceL);
    # without it an alarm goes off unseen and unheard
    "aknalarmservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/alarmui/group/AknAlarmService.mmp"),
    "calenlauncher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarengines/calenlauncher/group/CalenLauncher.mmp"),   # <- aknalarmservice
    # the HW resource manager server: the status pane's digital clock does CHWRMLight::NewL
    # untrapped, so every Avkon app with a status pane needs !HWRMServer to exist
    # (featureuids.h is GENERATED by the real build from featuredatabase.xml; the release's
    # Public_API export tree carries the generated copy -> searched LAST)
    "hwrmserver": dict(mmp=os.path.join(OS_ROOT, "src/hwrm/HWRMServer.mmp"),   # the 2010 one + PowerMgmt
                       flags=["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.API_REF.Public_API/epoc32/include")]),
    # Symbian's OWN stub HW adaptation (sf.adapt.stubs): light/vibra/power-state/fmtx ECom plug-ins
    # the light TARGET MODIFIER plug-in: HWRM's ESystemTarget = its GetFullSystemTarget() & the supported targets.
    # Without it the full system target is 0 -- SysAp's "system lights on" lit nothing and Active Idle never saw the
    # control logic will be broken if the plugin is dropped from the image"
    "hwrmdefaultlighttargetmodifierplugin": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwrmtargetmodifierplugin/group/hwrmdefaultlighttargetmodifierplugin.mmp"),
    # silent on boards without it, as the stub's): src/hwrm/PowerStatePlugin.cpp
    "hwrmstubplugins": dict(mmp="oss.FCL.sf.adapt.stubs/systemswstubs/hwrmstubplugins/group/HWRMStubPlugins.mmp",
                            # + the light plug-in = OURS: the primary display through the display HAL (backlight
                            # on/off + brightness): src/hwrm/LightPlugin.cpp
                            # + the vibra plug-in = OURS: the motor through power HAL 0x5056: src/hwrm/VibraPlugin.cpp
                            drop=["PowerStatePlugin.cpp", "LightPlugin.cpp", "VibraPlugin.cpp"],
                            extra=["src/hwrm/PowerStatePlugin.cpp", "src/hwrm/LightPlugin.cpp", "src/hwrm/VibraPlugin.cpp"],
                            libs=["hal.lib", "centralrepository.lib", "efsrv.lib"]),   # (the boot guard timeout, developer menu key 3; efsrv: the installed shells, pheshells.h)
    # OURS: the status LED (src/pheled): off after a finished start, then battery, missed calls, messages and programs' lights
    # (CHWRMLight, ECustomTarget1). Ends at once on a board without an LED (phhal.h EPhHalPowerLed)
    "pheled": dict(mmp=os.path.join(OS_ROOT, "src/pheled/pheled.mmp")),
    "pheledtest": dict(mmp=os.path.join(OS_ROOT, "src/pheled/tests/pheledtest.mmp"), test=True),   # a light, missed calls and the settings, by hand
    # OURS: official warnings of the network (cell broadcast) over everything, with sound and vibration (src/phealert)
    "phealert": dict(mmp=os.path.join(OS_ROOT, "src/phealert/phealert.mmp")),
    # OURS: its Control Panel page (Device > "Emergency alerts")
    "phealertplugin": dict(mmp=os.path.join(OS_ROOT, "src/phealertplugin/group/phealertplugin.mmp")),
    # OURS: its Control Panel page (Device > "Notification light"), not shown on a board without an LED
    "pheledplugin": dict(mmp=os.path.join(OS_ROOT, "src/pheledplugin/group/pheledplugin.mmp")),
    # key-sound anim plug-in deps: tactile click plug-in + HWRM light client (client side only)
    "tactilearearegistry": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tactilefeedback/tactilearearegistry/group/tactilearearegistry.mmp"),
    "tactileclickplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tactilefeedback/tactileclickplugin/group/tactileclickplugin.mmp"),
    # the haptics service (CHWRMHaptics: Symbian^3 Qt Mobility's feedback plug-in links it; it was a link stub, its first
    # call panicked EUSRNIMP): client, server and its plug-in framework, from the release's os.devicesrv
    "hwrmhapticsclient": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticsclient/group/hwrmhapticsclient.mmp", arm_flags=["-include", "exception"],
                             x32_flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/lp64_uncaught/uncaught.h")]),   # TAutoClose: std::uncaught_exception
    "hwrmhapticsserver": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticsserver/group/hwrmhapticsserver.mmp"),
    "hwrmhapticspluginmanager": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticspluginmanager/group/hwrmhapticspluginmanager.mmp", arm_flags=["-include", "exception"],
                             x32_flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/lp64_uncaught/uncaught.h")]),
    "hwrmhapticspluginservice": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticspluginservice/group/hwrmhapticspluginservice.mmp"),
    "hwrmhapticspacketizer": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticspacketizer/group/hwrmhapticspacketizer.mmp"),
    # OURS: the board's haptics packetizer + adaptation ECom plug-ins (src/hwrm/haptics: the release has none; the motor
    # through power HAL 0x5056), under the uids the platform's CenRep 0x200184B9 names. Without them CHWRMHaptics::OpenActuatorL
    # left -5 (no packetizer) and Qt Mobility's feedback plug-in took Soundwave down at start.
    "phehaptics": dict(mmp=os.path.join(OS_ROOT, "src/hwrm/haptics/phehaptics.mmp")),
    "hwrmhapticseffectdatagetterfw": dict(mmp="oss.FCL.sf.os.devicesrv/hwrmhaptics/hapticseffectdatagetterfw/group/hwrmhapticseffectdatagetterfw.mmp"),
    "hwrmclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/client/group/HWRMClient.mmp"),
    "hwrmcommon": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/common/group/HWRMCommon.mmp"),
    "hwrmextendedlightclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/extendedlight/group/HWRMExtendedLightClient.mmp"),
    "hwrmlightclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/light/group/HWRMLightClient.mmp"),
    # the vibra client (Symbian^4's QtSystemInfo: CHWRMVibra -- a link stub until now); the server's vibra side is
    # hwrmstubplugins' VibraPlugin (no motor on this board: requests succeed, nothing moves)
    "hwrmvibraclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/vibra/group/HWRMVibraClient.mmp",
                            drop=["HWRMVibraImpl.cpp"], extra=["toolchain/shims/hwrmvibra_board/HWRMVibraImpl.cpp"]),
    # the sensor framework (client, utilities, server). Orbit's Hb turns its UI by the orientation channel, and exactly one
    # SSY per board may register it -- the board's rom_exclude.txt leaves the other out: orientationssy (+ its compensator
    # library) computes the channel from an accelerometer SSY, for a board that has one; pheorientssy (OURS,
    # os/src/pheorientssy) reports the Control Panel's screen orientation choice, for a board without an accelerometer
    "sensrvclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sensorservices/sensorserver/group/sensrvclient.mmp"),
    "sensrvutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sensorservices/sensorserver/group/sensrvutil.mmp"),
    "sensordatacompensator": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sensorservices/sensordatacompensator/group/sensordatacompensator.mmp"),
    "orientationssy": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sensorservices/orientationssy/group/OrientationSsy.mmp", drop=["SsyChannel.cpp"], extra=["toolchain/shims/orientationssy_board/SsyChannel.cpp"]),
    "pheorientssy": dict(mmp=os.path.join(OS_ROOT, "src/pheorientssy/pheorientssy.mmp")),
    "sensrvserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/sensorservices/sensorserver/group/sensrvserver.mmp",
                         drop=["sensrvchannelbuffer.cpp"], extra=["toolchain/shims/sensrvserver/sensrvchannelbuffer.cpp"],
                         rom="sensorserver.exe"),   # KSensrvExeName
    # Symbian Foundation's no-audio stem (incubator.stemkit/breakdeps) + our one-hunk tone-player fix stood in
    # (toolchain/shims/stems/mmfclienttoneplayer.cpp, retired with it)
    # the multimedia framework's file recogniser (WAV, MP4/3GP, AAC, AMR, MIDI, AVI, Matroska, Ogg, FLAC ...): without it such files have no
    # type at all ("application/octet-stream") for the message editor, the file manager, mail attachments and received files
    "mmruf": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/Recogniser/mmpfiles/mmruf.mmp"),
    # the same for pictures (every format a decoder plug-in declares), SVG drawings, text files, web pages and saved links
    "recicl": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/RecIcl.mmp"),
    "svgrecog": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/SVG/SVGRecog/Group/SvgRecog.MMP"),
    "txtrecog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/notepad/txtrecog/group/TxtRecog.mmp"),
    "recweb": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contenthandling/webrecognisers/recweb/RECWEB.MMP"),
    "weburlrec": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contenthandling/webrecognisers/weburlrec/weburlrec.mmp"),
    "mediaclientaudio": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClientAudio.mmp",
                             rom="mediaclientaudio.dll"),
    # the common notifier app server (app UID 0x10281EF2): hosts CAknCommonNotifierWrapper plug-ins (the S60
    # connection dialogs, ...). EikSrvUi starts it through apparc once the app list knows it (_reg.rsc); missing
    "aknnfysrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/AknNfySrv/group/AknNfySrv.mmp"),
    "aknnotifierwrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/NotifierWrapper/group/aknnotifierwrapper.mmp"),
    "akndynamicsoftnoteeventmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/AknDynamicSoftNote/group/AknDynamicSoftNoteEventManager.mmp"),
    # akncapserver's own notifier library (CAknCapServer ctor: AppendNotifierLibNameL): every
    # global note/query/soft-note. Missing => LoadNotifiersL leaves -1 => "System error." note
    "aknoldstylenotif": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/OldStyleNotif/group/AknOldStyleNotif.mmp"),
    # real providers for what avkon/aknoldstylenotif had as panicking stubs (CAknEcsDetector ->
    # CPhCltEmergencyCall::NewL, the keylock notifier -> CKeyLockPolicyApi / CKeyguardAccessApi)
    "phoneclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/phoneclient/Group/PhoneClient.mmp"),
    # telephony T1: the Phone Server's emergency-number policy libraries (CPhSrvEmergencyNumberManager::ConstructL loads one; without
    # it PhoneServer's CreateAll leaves -1 and the Phone engine's client services never construct)
    # telephony T1: the Phone engine's device-mode handler library (CPEDeviceModeHandler::LoadLibraryL)
    "telephonydevicemode": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/TelephonyDeviceMode/group/TelephonyDeviceMode.mmp"),
    "dosenpolicy": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/EnPolicy/Group/DOSENPolicy.mmp"),
    "sosenpolicy": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/EnPolicy/Group/SOSENPolicy.mmp"),
    "servicehandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/applicationinterworkingfw/ServiceHandler/group/ServiceHandler.mmp"),
    "lockclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/lockclient/group/lockclient.mmp"),
    # the keyguard/devicelock server SSM starts at boot; it defines + sets KCoreAppUIsAutolockStatus = EAutolockOff.
    # Without it the key stays 0 ("uninitialized" = locked to ConnectionDialogsNotifBase::AutolockOn) and every
    # lockappappui.cpp = OURS fix (toolchain/shims/lockapp_fix): Autolock started in the background, not to the front
    # (its undrawn white window was composed at boot)
    "lockapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/lockapp/group/lockapp.mmp",
                    drop=["lockappappui.cpp"], extra=["toolchain/shims/lockapp_fix/lockappappui.cpp"]),
    "autolock": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/Autolock/group/Autolock.mmp"),
    # wave 1 NOT built: the EAP family (eapauthserver/eapgeneric/eapgeneralsettings: the 2010 EAP framework is newer than
    # the exported headers; eaptools/eaptrace not built) -- one task with the WPA work; cmpluginvpn (abstract class vs our
    # cmmanager), locsettingsui* (missing internal header), hsbrowser (Qt)
    # the Home Screen widget publisher API (Qt/Symbian apps publish a homescreen widget through it; Birthdays links it):
    # Open C++ code that throws HsException to the (RVCT-built) plug-in that calls it: `device` = the stock EH runtime
    # (drtaeabi), so the plug-in's catch sees it (cxx_eh's GCC runtime ended in an unhandled exception). __SOFTFP as libstdcpp
    "hswidgetpublisher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/hs_widget_publisher_api/group/hswidgetpublisher.mmp",
                              defs=["__SOFTFP="], incs_first=STLPORT_X32, arm_incs_first=True, rtti=True, device=True, arm_only=True, arm32_only=True,
                              arm_flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/stdcpp_board/gcce_nothrow.h")] + STLPORT_X32_FLAGS,
                              x32_flags=STLPORT_X32_FLAGS),
    "accfwuinotifier": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/accfwuinotifier/group/accfwuinotifier.mmp"),
    "unitconverterrfsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/rfsplugins/UnitconverterRFSPlugin/group/UnitconverterRFSPlugin.mmp"),
    "msgcentrerfsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/rfsplugins/msgcentrerfsplugin/group/msgcentrerfsplugin.mmp"),
    "mmkeybearer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/mediakeys/MMKeyBearer/group/MMKeyBearer.mmp"),
    "splashscreen": dict(mmp=os.path.join(OS_ROOT, "src/phebootanim/phebootanim.mmp")),   # the start-up animation, in place of the release's still picture
    "sanimsvgplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/startupanimation/sanimsvgplugin/group/sanimsvgplugin.mmp"),
    "oodmonitor": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/sysresmonitoring/oodmonitor/group/OODMonitor.mmp"),
    "gsaccessoryplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/systemsettings/GSAccessoryPlugin/group/GSAccessoryPlugin.mmp"),
    "gssensorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/systemsettings/gssensorplugin/group/gssensorplugin.mmp",
                           libs=["eikdlg.lib"]),
    # OURS: Control Panel > Device > "Power key" (short / long press action, CenRep 0xE70157B0 read by SysAp); after GSAutoKeyguardPlugin
    "phepowerkeyplugin": dict(mmp=os.path.join(OS_ROOT, "src/phepowerkeyplugin/group/phepowerkeyplugin.mmp")),
    "gsadminplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSAdminPlugin/GSAdminPlugin.mmp"),
    "gscallbarringplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSCallBarringPlugin/GSCallBarringPlugin.mmp"),
    "gscalldivertplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSCallDivertPlugin/GSCallDivertPlugin.mmp"),
    "gsdatacallplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSDataCallPlugin/GSDataCallPlugin.mmp"),
    # the list that opens with a tap on the status area: clock and alarm, battery, messages, missed calls, missed alarms
    "clockindicatorpaneplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/plugins/clockindicatorpaneplugin/group/clockindicatorpaneplugin.mmp"),
    "batindicatorpaneplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/powersaveutilities/group/batindicatorpaneplugin.mmp"),
    "msgindicatorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgavkon/msgindicatorplugin/group/Msgindicatorplugin.mmp"),
    "logsindicatorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/logsui/group/LogsIndicatorPlugin.mmp"),
    "missedalarmindicatorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/missedalarmindicatorplugin/group/missedalarmindicatorplugin.mmp"),
    "gsindicatorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSIndicatorPlugin/group/GSindicatorplugin.mmp"),
    "gsinstallationsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSInstallationsPlugin/GSInstallationsPlugin.mmp"),
    "gsopticaljoystickplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSOpticalJoystickPlugin/GSOpticalJoystickPlugin.mmp"),
    "gspdataaccesspointplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPDataAccessPointPlugin/GSPDataAccessPointPlugin.mmp"),
    "gspdataconnectionplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPDataConnectionPlugin/GSPDataConnectionPlugin.mmp"),
    "gspdatahsdpaplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPDataHSDPAPlugin/GSPDataHSDPAPlugin.mmp"),
    "gspdataplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPDataPlugin/GSPDataPlugin.mmp"),
    "gspowersavingqueryplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPowerSavingQueryPlugin/GSPowerSavingQueryPlugin.mmp"),
    # (no gssynchronisationplugin: Control Panel > Connectivity > Data transfer, a folder no published page belongs to: always empty)
    "profilescheduleevent": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/ProfileEngine/group/ProfileScheduleEvent.mmp"),
    "ringingtone3dplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/RingingTone3DPlugin/group/ringingtone3dplugin.mmp"),
    "menuinterface": dict(mmp="oss.FCL.sf.mw.homescreensrv/contentstorage/casatinterface/group/MenuInterface.mmp"),
    "gspeninputplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/gsplugin/gspeninputplugin/group/gspeninputplugin.mmp"),
    "peninputsetting": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/gsplugin/peninputsetting/group/peninputsetting.mmp"),
    "dataconnectionlogger": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connmon/dataconnectionlogger/group/dcl.mmp"),
    "flextimerclient": dict(mmp="oss.FCL.sf.mw.ipconnmgmt/keepalive/flextimer/client/group/flextimerclient.mmp"),
    "flextimerengine": dict(mmp="oss.FCL.sf.mw.ipconnmgmt/keepalive/flextimer/server/engine/group/flextimerengine.mmp"),
    "flextimerserver": dict(mmp="oss.FCL.sf.mw.ipconnmgmt/keepalive/flextimer/server/group/flextimerserver.mmp"),
    "netcfgextnhotspot": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hsclient/group/NetCfgExtnHotSpot.mmp"),
    "hssscanlist": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hsserver/group/hssscanlist.mmp"),   # STATICLIBRARY: HssScanList / HssScanInfo <- hotspotclient, hssmgmtimpl
    "hotspotclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hsclient/group/hotspotclient.mmp"),
    "hssmgmtimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hsclient/group/hssmgmtimpl.mmp"),
    "wlanagthotspotimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hspluginforagent/group/wlanagthotspotimpl.mmp"),
    "hotspotserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/hsserver/group/hotspotserver.mmp"),
    "ictsclientinterface": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/hotspotfw/internetconnectivitytestservice/group/ictsclientinterface.mmp"),
    "gsdasplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/defaultapplicationsettings/gsplugin/group/gsdasplugin.mmp"),
    "defaultappserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/defaultapplicationsettings/server/group/das_server.mmp"),
    "defaultappclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/defaultapplicationsettings/service/group/das_service.mmp"),
    "servicesdb": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/defaultapplicationsettings/services_db/group/services_db.mmp"),
    "gsrfsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/Rfs/Plugins/GSRFSPlugin/group/GSRFSPlugin.mmp"),
    "favouritesrfsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/rfsplugins/FavouritesRFSPlugin/group/FavouritesRFSPlugin.mmp"),
    "contentharvesterclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentharvester/contentharvesterclient/group/contentharvesterclient.mmp"),
    "chswiplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentharvester/contentharvesterswiplugin/group/chswiplugin.mmp"),
    "gslangplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/GSLangPlugin/GSLangPlugin.mmp"),
    "apcontrollistplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/accesspointcontrol/apcontrollistplugin/group/apcontrollistplugin.mmp"),
    "apsettingsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/apengine/apsettingsplugin/group/ApSettingsPlugin.mmp"),
    "connectionmonitorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connectionmonitorplugin/group/connectionmonitorplugin.mmp"),
    "connectionmonitorui": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connectionmonitorui/group/ConnectionMonitorUI.mmp"),
    # wave 1 providers (their users linked stubs without them)
    "remconbearerplugin": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/bearerplugin/group/remconbearerplugin.mmp"),
    "environmentalreverbutility": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effectspresets/EnvironmentalReverbUtility/group/EnvironmentalReverbUtility.mmp"),
    "serviceregistry": dict(mmp="oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/ServiceRegistry.mmp"),
    "gsserverengine": dict(mmp="oss.FCL.sf.mw.appsupport/coreapplicationuis/GSServerEngine/group/GSServerEngine.mmp"),
    "agendapluginengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/organizerplugin/aiagendapluginengine/group/AgendaPluginEngine.mmp"),
    "aicalendarplugin2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/organizerplugin/aiagendaplugin2/group/aicalendarplugin2.mmp"),
    "cseschedulerclient": dict(mmp="oss.FCL.sf.mw.videoutils/videoscheduler/SchedulerClient/group/CseSchedulerClient.mmp"),
    "power_save_display_mode": dict(mmp="oss.FCL.sf.adapt.stubs/power_save_display_mode_stub/group/power_save_display_mode.mmp"),
    # bs_config.xml (bld.inf export): without it the XCFW load fails and bsengine panics KERN-EXEC 3 at boot
    "bsengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/backsteppingsrv/group/bsengine.mmp",
                     rom_data=["private\\2000F83E\\bs_config.xml=baseline/symbian-rcl3/oss.FCL.sf.mw.homescreensrv/backsteppingsrv/data/bs_config.xml"]),
    "cseschedulerserver": dict(mmp="oss.FCL.sf.mw.videoutils/videoscheduler/SchedulerServer/group/ScheduleServer.mmp"),
    "dbrecovery": dict(mmp="oss.FCL.sf.mw.appsupport/coreapplicationuis/DbRecovery/Group/DbRecovery.mmp"),
    # ncnlist (the Network Communication Notifier: SMS first-boot -- it fetches the service centres from the SIM via smum's
    "ncnlist": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/ncnlist/group/Ncnlist.mmp"),
    "predefinedcontacts": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/contactextensions/predefinedcontacts/group/predefinedcontacts.mmp"),
    # (no profilesettingsmonitor: it needs MProfileEngineExtended2.h, which no release shipped; no released client talks to it)
    "rsfwbootmounter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/mountmanager/group/rsfwbootmounter.mmp"),
    # NOT built: satserver (a shell over satengine.dll = the SIM toolkit, needs the modem stack), dmutilserver (the SyncML
    # DM stack), epos_omasupllistener (the SUPL stack), iaupdatebg (the IAD client), lbtserver (location triggering),
    "schexe": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/taskscheduler/group/SCHEXE.MMP"),
    # screensaverappui.cpp = OURS fix (toolchain/shims/screensaver_fix): a tap does not end the screensaver while the
    # keys are locked (it lit the screen of the locked phone); screensaverview.cpp = OURS fix: a black window background (a
    # white frame before the first Draw); screensaverctrlnone.cpp = OURS fix: its minute timer leaves a lit display alone (it
    # went dark in use on the lock screen)
    "screensaver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.screensaver/group/screensaver.mmp",
                        drop=["screensaverappui.cpp", "screensaverview.cpp", "screensaverctrlnone.cpp"],
                        extra=["toolchain/shims/screensaver_fix/screensaverappui.cpp", "toolchain/shims/screensaver_fix/screensaverview.cpp",
                               "toolchain/shims/screensaver_fix/screensaverctrlnone.cpp"],
                        flags=["-I" + os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.adapt.stubs/power_save_display_mode_stub/inc")]),
    "keylockpolicyapi": dict(mmp="oss.FCL.sf.mw.securitysrv/securitydialogs/keylockpolicyapi/group/keylockpolicyapi.mmp"),
    "mediatorclient": dict(mmp="oss.FCL.sf.os.devicesrv/mediator/group/MediatorClient.mmp"),
    "tacticon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.hapticsservices/tacticonserver/client/group/tacticon.mmp"),
    "ecompluginnotifier": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/AknCapServer/group/EComPluginNotifier.mmp"),
    "syslangutil": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/syslangutil/group/syslangutil.mmp"),
    "akncapserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AknGlobalUI/AknCapServer/group/AknCapServer.mmp",
                         drop=["AknEikSgcs.cpp", "aknKeyFilter.cpp"], extra=["src/phorepoc/akncapserver_trace/AknEikSgcs.cpp", "toolchain/shims/avkon_idle/aknKeyFilter.cpp"],
                         flags=["-I", os.path.join(OS_ROOT, "inc")]),   # phorepoc/phewgpanes.h
    "apsexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/appfw/apparchitecture/group/APSEXE.MMP"),
    "featmgrserver": dict(mmp="oss.FCL.sf.os.persistentdata/featuremgmt/featuremgr/group/featmgrserver.mmp"),
    "aknskinsrvexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknSkinSrvMain.mmp",
                          rom="aknskinsrv.exe"),
    "akniconsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/uigraphics/AknIcon/group/AknIconSrvMain.mmp"),
    "eiksrvs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuisupport/uikon/group/EIKSRVS.MMP"),
    "oommonitor": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/sysresmonitoring/oommonitor/group/oommonitor.mmp",
                       rom_data=["private\\10207218\\oomconfig.xml=baseline/symbian-rcl3/oss.FCL.sf.mw.appsupport/sysresmonitoring/oommonitor/data/oomconfig.xml"]),
    # OURS: null provider (real ordinal table) -- see toolchain/shims/goommonitor_null/
    # (no null HbCore here any more, 2026-11-08: the RCL_3 eiksrvui does not use Orbit -- nothing in an S^3 image imports
    # HbCore -- and a ROM file of that name would eclipse-block the Orbit package, whose HbCore is the real one)
    "goommonitor": dict(mmp=os.path.join(OS_ROOT, "toolchain/shims/goommonitor_null/goommonitor_null.mmp"),
                        **{"def": "oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/goommonitor/eabi/goommonitoru.DEF"}),
    "bitmaptransforms": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/BitmapTransform/MmpFiles/BitmapTransforms.mmp"),
    "imageconversion": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/ImageConversion.mmp"),
    "jpegcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/JPEGCodec.mmp"),   # the root
    "pngcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/PNGCodec.mmp"),   # the root
    "gifcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/GIFCodec.mmp"),   # the root
    "bmpcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/BMPCodec.mmp"),   # the root
    "mbmcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/MBMCodec.mmp"),   # the root
    "wbmpcodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/WBMPCodec.mmp"),   # the root
    "icocodec": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/group/ICOCodec.mmp"),   # the root
    "bitmaptransformsrefplugin": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingplugins/bitmaptransform/refplugin/group/BitmapTransformsRefPlugin.mmp"),   # the root
    "imagedisplay": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ImageDisplay/MmpFiles/ImageDisplay.mmp"),   # the root
    # them -- missing, every lookup (FileNewL by content, by MIME, by type) left KErrNotFound in ECom
    "imageconversionresolver": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/ImageConversionResolver.mmp"),
    "imagetransformresolver": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ImageTransform/MmpFiles/ImageTransformResolver.mmp"),
    "imagedisplayresolver": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ImageDisplay/MmpFiles/ImageDisplayResolver.mmp"),   # the root
    "iclwrapperimagedisplay": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ImageDisplay/MmpFiles/plugins/geniclwrapper.mmp"),   # the root
    "imageprocessorperf": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/ImageProcessorPerf.mmp"),   # <- ImageConversion.mmp
    "exiflibstatic": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/ExifLibStatic.mmp"),   # <- JPEGCodec.mmp
    "gifscaler": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/GifScaler/MmpFiles/GifScaler.mmp"),   # <- GIFCodec.mmp
    "exifutility": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ExifUtility/mmpfiles/ExifUtility.mmp"),   # <- geniclwrapper.mmp
    # predictive text engine: akncapserver owns the key-mapping P&S keys and creates one at start
    # (no language cores/keymap data in the ROM yet -> it comes up with zero languages)
    # the ECom FEP 0x101FD65A that the FEP framework repository names as default: the REAL AknFep
    # stack below -- UniEditor, and any touch text entry, needs the pen-input server
    "avkonfep": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/aknfep/group/AknFep.mmp", defs=UNRELEASED_FEATURES,
                     # Shift stayed on for one key too many while Fn is locked ("+4" typed "+$" in a number field)
                     # and Shift held at an automatic capital gave a small letter
                     drop=["aknfepfnkeymanager.cpp", "aknfepuiinputstateqwerty.cpp"],
                     extra=["toolchain/shims/aknfep_fnlock/AknFepFnKeyManager.cpp",
                            "toolchain/shims/aknfep_fnlock/AknFepUiInputStateQwerty.cpp"]),
    "ptiengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/ptienginev2/group/ptienginev2.mmp",
                      # '=' and the backslash of a PC keyboard: the key after a shifted one was shifted too ("+a" typed "+A")
                      drop=["ptiengineimpl.cpp"], extra=["toolchain/shims/ptiengine_pckeys/PtiEngineImpl.cpp"]),
    # keymap DATA plug-in (English): without one CPtiDefaultCore::InitializeL leaves KErrCorrupt
    # ("cannot function without keymapping data") -> akncapserver raises the "System error." note
    "ptikeymappings_itut_01": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/ptienginev2/languages/PtiKeymappings_ITUT_01.mmp",
                                   drop=["ptikeymappings_itut_01.cpp"], extra=["toolchain/shims/ptikeymap_board/PtiKeymappings_ITUT_01.cpp"]),
    # its WSERV render plug-in (a CWsGraphicDrawer, ECOM; the server's CWsGraphic::BaseConstructL left -1 without it)
    "peninputcrp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputcrp/peninputcrp.mmp", rom="2000b5e7.dll"),
    "aknfepuiavkonplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/aknfep/UiPlugins/AknFepUiInterface/AvkonImpl/group/AknFepUiAvkonPlugin.mmp"),   # the root
    "peninputserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputserverapp/peninputserver.mmp"),   # the root
    "peninputanim": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputanim/peninputanim.mmp"),   # the root
    "peninputgenericvkb": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputgenericvkb/group/peninputgenericvkb.mmp", defs=UNRELEASED_FEATURES,
                               # GCC delta (default args on a function-pointer typedef): toolchain/shims/peninputgenericvkb_gcc
                               drop=["peninputgenericlafdatamgr.cpp"],
                               extra=["toolchain/shims/peninputgenericvkb_gcc/peninputgenericlafdatamgr.cpp"]),   # the root
    "peninputgenericitut": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputgenericitut/group/peninputgenericitut.mmp",
                                # the close key's picture in the theme's icon colour, as the other keys'
                                rss_delta={"peninputgeneralitutnew.rss": "toolchain/shims/peninputitut_rss/peninputgeneralitutnew.rss"}),   # the root
    # switch point -- GetInputMethodUiL maps a pen-input mode to a layout implementation UID; the shim asks the input-method
    # registry (phimreg) first, so phkbd (or the stock keyboard) is picked by the user's active choice. A whole-file copy of
    # peninputimeplugingeneric.cpp with three marked "PHOREPOC delta" hunks (the registry call in both GetInputMethodUiL
    # overloads, LayoutUiImplId); everything else is the 2010 source unchanged.
    "peninputimeplugingeneric": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/aknfep/peninputplugins/peninputimeplugingeneric/group/peninputimeplugingeneric.mmp", defs=UNRELEASED_FEATURES,
                                     drop=["peninputimeplugingeneric.cpp"],
                                     extra=["toolchain/shims/peninputimeplugingeneric_phim/peninputimeplugingeneric.cpp"],
                                     flags=["-iquote", os.path.join(OS_ROOT, "src/phorepoc/input/phimreg")],
                                     libs=["phimreg.lib"], allow_wsd=True),   # the root (allow_wsd: gPhImLayoutId)
    # OURS (keyboard framework): the input-method registry DLL -- installed keyboards (ECom entries + built-in stock ones),
    # the active choice and phkbd's customisation in CenRep E7015830
    "phimreg": dict(mmp=os.path.join(OS_ROOT, "src/phorepoc/input/phimreg/phimreg.mmp"),
                    **{"def": os.path.join(OS_ROOT, "src/phorepoc/input/phimreg/phimreg.def")}),
    # OURS (keyboard framework): phkbd, the N9-style QWERTY -- a pen input server layout plug-in registered with the
    # OURS (keyboard framework): the Settings (GS) entry -- default keyboard + phkbd's customisation (src/phorepoc/input/phgskbd)
    "phgskbd": dict(mmp=os.path.join(OS_ROOT, "src/phorepoc/input/phgskbd/phgskbd.mmp")),
    "phkbd": dict(mmp=os.path.join(OS_ROOT, "src/phorepoc/input/phkbd/phkbd.mmp"), allow_wsd=True,
                  flags=["-I" + os.path.join(EPOC32_ROOT, "tree/_up/symbian-rcl3/oss.fcl.sf.mw.inputmethods/inc")]),
    "peninputimepluginitut": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/aknfep/peninputplugins/peninputimepluginitut/group/peninputimepluginitut.mmp"),   # the root
    "aknfepuiinterface": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/fep/aknfep/UiPlugins/AknFepUiInterface/group/AknFepUiInterface.mmp"),   # <- AknFep.mmp
    "peninputlayouteng": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputlayouteng/peninputlayouteng.mmp",
                              # BUG FIX delta: the IME finder's RArray key (iLanguage, a PADDING byte, iMode) was
                              # built on the stack with the padding uninitialised -> lookups never matched, no IME
                              drop=["peninputimefinder.cpp"],
                              extra=["toolchain/shims/peninputlayouteng_keyfix/peninputimefinder.cpp"]),   # <- peninputserver.mmp
    "peninputlayoutinterface": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputlayoutinterface/peninputlayoutinterface.mmp"),   # <- peninputlayouteng
    "peninputlayoutcontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputlayoutcontrol/peninputlayoutcontrol.mmp", defs=UNRELEASED_FEATURES,
                                  # a text cursor in a nested group no longer stops the keyboard
                                  drop=["peninputlayoutcontrolgroup.cpp"], extra=["toolchain/shims/peninputlayoutcontrol_board/peninputlayoutcontrolgroup.cpp"]),   # <- peninputgenericvkb.mmp
    "peninputpluginutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/utils/group/peninputpluginutils.mmp"),   # <- peninputlayoutcontrol
    "peninputcommonctrls": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputcommonctrls/group/peninputcommonctrls.mmp"),   # <- peninputgenericvkb.mmp
    "peninputcommonlayout": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputcommonlayout/group/peninputcommonlayout.mmp"),   # <- peninputgenericvkb.mmp
    # OURS: file-server semantics probe (create/replace/rename/delete on C:)
    "fstest": dict(mmp=os.path.join(OS_ROOT, "src/fstest/fstest.mmp")),
    "dsatest": dict(mmp=os.path.join(OS_ROOT, "src/dsatest/dsatest.mmp"), test=True),
    # opens BrowserNG on a URL at boot (SSM_TEST=phebrlaunch): the phone has no C:\bootui.txt cycle
    "phebrlaunch": dict(mmp=os.path.join(OS_ROOT, "src/phebrlaunch/phebrlaunch.mmp"), test=True),
    "phetelprobe": dict(mmp=os.path.join(OS_ROOT, "src/phetelprobe/phetelprobe.mmp"), test=True, sis=True),
    "phelinetest": dict(mmp=os.path.join(OS_ROOT, "src/phelinetest/phelinetest.mmp"), test=True, sis=True),   # what a program finds out about the telephone; it only asks, no call
    # OURS (BLE plan, docs os/src/pheble/README.md): Bluetooth LE on Apache NimBLE 1.9.0 (os/third_party/nimble, Apache-2.0).
    # pheblerouter = an HCTL plug-in wrapping the board HCTL (LE traffic -> NimBLE, BR/EDR -> the 2010 stack); pheblehost = NimBLE +
    # the Symbian NPL + the bond store + the "!PheBle" server; pheble = the client library; phebletest = the LE scan test.
    # A board turns BLE on with corehci_symbian.ini hctl_uid= 0xE7015E11 + pheblerouter.ini (os/src/pheble/data) in its zdata.
    "pheblehost": dict(mmp=os.path.join(OS_ROOT, "src/pheble/host/pheblehost.mmp"), allow_wsd=True, defs=["__SOFTFP="],
                       cdriver=True, c_std="gnu11"),   # NimBLE and TinyCrypt are C (C11)
    "pheblerouter": dict(mmp=os.path.join(OS_ROOT, "src/pheble/router/pheblerouter.mmp")),   # <- pheblehost
    "pheble": dict(mmp=os.path.join(OS_ROOT, "src/pheble/client/pheble.mmp")),
    "phebletest": dict(mmp=os.path.join(OS_ROOT, "src/pheble/test/phebletest.mmp"), test=True, sis=True),   # <- pheble
    "phepebble_le": dict(mmp=os.path.join(OS_ROOT, "src/pheble/pebble/phepebble_le.mmp")),   # STATICLIBRARY <- phepebblesrv
    "phesmsprobe": dict(mmp=os.path.join(OS_ROOT, "src/phesmsprobe/phesmsprobe.mmp")),   # OURS: telephony T1, the SMS stack over the fake modem
    # OURS (VDU V4): the MMF video play controller for MP4/3GP (ECOM 0x101F4F47; mp4demux -> CMMFDevVideoPlay -> phevdec ->
    # NV12 -> DSA); phevidtest plays .vde-test/*.mp4 through CVideoPlayerUtility (tools/vdu/make_vde_test.sh makes them).
    # SSM_TEST=phevidtest ROM_TAIL="mmcommonutils,devvideo,puresolverutils,codecapiresolver,phevdec,pheffmpeg,phevidctl,phevidtest" (+ the MMF
    # client libs the ROM lacks: mediaclientvideo, mmfcontrollerframework, mmfstdsourceandsinkplugin, mmfaudiooutput ...)
    "phevidctl": dict(mmp=os.path.join(OS_ROOT, "src/phevidctl/phevidctl.mmp")),
    # the FFmpeg DLL (pheffmpeg) and its test moved to the codecpack repository (LGPL; installed separately)
    "phevidtest": dict(mmp=os.path.join(OS_ROOT, "src/phevidtest/phevidtest.mmp"), test=True,
                       rom_data=["resource\\phevde\\vmain.mp4=.vde-test/vmain.mp4",
                                 "resource\\phevde\\vbase.mp4=.vde-test/vbase.mp4"]),
    "svgtest": dict(mmp=os.path.join(OS_ROOT, "src/svgtest/svgtest.mmp"), test=True),
    # OURS: software-OpenVG stack probe (VGI surface -> clear/fill -> bitmap -> pixels on serial)
    "libcprobe": dict(mmp=os.path.join(OS_ROOT, "src/libcprobe/libcprobe.mmp"), defs=["__SOFTFP="]),
    "xmlprobe": dict(mmp=os.path.join(OS_ROOT, "src/xmlprobe/xmlprobe.mmp"), defs=["__SOFTFP=", "__declspec(x)="]),
    "vgprobe": dict(mmp=os.path.join(OS_ROOT, "src/vgprobe/vgprobe.mmp"), defs=["__declspec(x)="]),
    # O1: libEGL (EGL_OPENVG_API) + libOpenVG/libOpenVGU vs the reference implementation, "PH: vg" lines
    "vgegltest": dict(mmp=os.path.join(OS_ROOT, "src/vgegltest/vgegltest.mmp"), test=True, defs=["__declspec(x)="]),
    # OURS: minimal system starter (stands in for SSM during UI bring-up)
    "bootui": dict(mmp=os.path.join(OS_ROOT, "src/bootui/bootui.mmp")),
    "nettest": dict(mmp=os.path.join(OS_ROOT, "src/nettest/nettest.mmp")),
    # OURS: the WLAN regression benchmark (scan, available IAPs, an application's connection, DNS/HTTP/latency/throughput,
    # the idle disconnect + reconnect, N cycles); "[phewlantest] RESULT"
    "phewlantest": dict(mmp=os.path.join(OS_ROOT, "src/phewlantest/phewlantest.mmp"), flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.wlan/wlan_plat/wlan_management_api/inc")]),
    # OURS: the monitor program of a virtual machine (kernel-lp64 os/drivers/hv; docs in the mmp and phevmm.cpp). Built only when
    # named: no image carries it by default
    "phevmm": dict(mmp=os.path.join(OS_ROOT, "src/phevmm/phevmm.mmp"), package_only=True),
    # its network card's other side: libslirp 4.9.9 (os/third_party/libslirp, BSD-3-Clause / MIT), loaded by phevmm with net=yes
    "phevmnet": dict(mmp=os.path.join(OS_ROOT, "src/phevmm/net/phevmnet.mmp"), package_only=True, defs=["__SOFTFP="], cdriver=True, allow_wsd=True,
                     flags=["-Werror=implicit-function-declaration", "-include", os.path.join(OS_ROOT, "src/phevmm/net/port/phe_slirp.h")]),
    "phevmnettest": dict(mmp=os.path.join(OS_ROOT, "src/phevmm/net/test/phevmnettest.mmp"), test=True, package_only=True),   # its test, without a guest
    # OURS: the app over it: the machines of this device, their console in the Terminal. It goes where phevmm goes
    "phemachines": dict(mmp=os.path.join(OS_ROOT, "src/phemachines/phemachines.mmp"), package_only=True,
                        rom_data=["resource\\apps\\phemachines_icon.mif=" + os.path.join(OS_ROOT, "src/phemachines/data/phemachines_icon.mif")]),
    "phevmview": dict(mmp=os.path.join(OS_ROOT, "src/phevmview/phevmview.mmp"), package_only=True),   # the screen of a virtual machine; phevmm starts it
    "phewhere": dict(mmp=os.path.join(OS_ROOT, "src/phewhere/phewhere.mmp")),
    "commsdatcreator": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/dbcreator/commsdatcreator/group/cdccommsdatcreator.mmp", flags=["-finput-charset=ISO-8859-1"]),   # Latin-1 _LIT16 literals (cdcreaderxml.cpp)   # dbcreator: CreateTablesL = every S60 CommsDat table (cmsetup)
    "sigtest": dict(mmp=os.path.join(OS_ROOT, "src/sigtest/sigtest.mmp")),
    "phealloctest": dict(mmp=os.path.join(OS_ROOT, "src/phealloctest/phealloctest.mmp"), test=True, sis=True),   # allocator / fast-exec cost (perf 2026-10-26)
    "phetlbtest": dict(mmp=os.path.join(OS_ROOT, "src/phetlbtest/phetlbtest.mmp"), test=True, sis=True),   # every processor forgets a page that was taken out of a process
    "phebigmem": dict(mmp=os.path.join(OS_ROOT, "src/phebigmem/phebigmem.mmp"), test=True, sis=True),   # chunks above 2 GB (64-bit systems)
    "phemovetest": dict(mmp=os.path.join(OS_ROOT, "src/phemovetest/phemovetest.mmp"), test=True, sis=True),   # programs go on while the kernel moves their pages
    "phetcptest": dict(mmp=os.path.join(OS_ROOT, "src/phetcptest/phetcptest.mmp"), test=True, sis=True),
    "pheexectest": dict(mmp=os.path.join(OS_ROOT, "src/pheexectest/pheexectest.mmp"), test=True, sis=True),   # a program runs its code, not its data
    "phememtest": dict(mmp=os.path.join(OS_ROOT, "src/phememtest/phememtest.mmp"), test=True, sis=True),   # copying and filling memory: right, and how fast
    "phetimertest": dict(mmp=os.path.join(OS_ROOT, "src/phetimertest/phetimertest.mmp"), test=True, sis=True),   # timers cancelled in the moment they expire
    "phedirtest": dict(mmp=os.path.join(OS_ROOT, "src/phedirtest/phedirtest.mmp"), test=True),   # the time to find a name in a folder of many files
    "phesocktest": dict(mmp=os.path.join(OS_ROOT, "src/phesocktest/phesocktest.mmp"), cdriver=True, test=True),   # non-blocking sockets of the C library to another device
    "phewheeltest": dict(mmp=os.path.join(OS_ROOT, "src/phewheeltest/phewheeltest.mmp"), test=True, sis=True),   # the mouse wheel: steps as events, and as a drag
    "phelibctest": dict(mmp=os.path.join(OS_ROOT, "src/phelibctest/phelibctest.mmp"), cdriver=True, test=True, sis=True),   # clocks, pthread_once, thread stacks, IPv6 names of the C library
    "pheicontest": dict(mmp=os.path.join(OS_ROOT, "src/pheicontest/pheicontest.mmp"), test=True),   # pictures of a MIF file at given sizes; switches the "device has keys" property
    "sistestdll": dict(mmp=os.path.join(OS_ROOT, "src/sistest/sistestdll.mmp"), sis=True, allow_wsd=True, own_entry=True, static_ctors=True),
    "sistest": dict(mmp=os.path.join(OS_ROOT, "src/sistest/sistest.mmp"), sis=True),
    "rscdump": dict(mmp=os.path.join(OS_ROOT, "src/rscdump/rscdump.mmp")),
    "dscadd": dict(mmp=os.path.join(OS_ROOT, "src/dscadd/dscadd.mmp"),
                   flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.appsupport/applaunchservices/aftermarketappstarter/inc")]),
    "cmsetup": dict(mmp=os.path.join(OS_ROOT, "src/cmsetup/cmsetup.mmp"), flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/dbcreator/inc"), "-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/database/inc")]),
    "ntpsync": dict(mmp=os.path.join(OS_ROOT, "src/ntpsync/ntpsync.mmp")),
    "sisinst": dict(mmp=os.path.join(OS_ROOT, "src/sisinst/sisinst.mmp")),
    # OURS: ADM.exe, installs the application a Smart Installer wrapper leaves in \private\2002CCCE\import\ (the
    # wrapper's bootstrap starts it once package 0x2002CCCE is registered: make_phorepoc_rom.sh adm_stub.sis)
    "pheadm": dict(mmp=os.path.join(OS_ROOT, "src/pheadm/pheadm.mmp"), rom_as="ADM.exe"),
    # get/set one Central Repository setting from the shell (test loops)
    "phecr": dict(mmp=os.path.join(OS_ROOT, "src/phecr/phecr.mmp")),
    # (The download app -- pheget.exe, phestore.exe "Catalogue", phegettest -- moved to its own layer repository, catalogue,
    # 2026-11-06: boards name it in REPOS; its keys are catalogue, catalogue_get and catalogue_gettest.)
    # start an app through apparc like the launcher does (tests): phestart <uid-hex | exe name>
    "phestart": dict(mmp=os.path.join(OS_ROOT, "src/phestart/phestart.mmp")),
    # the process's own capabilities on the log (proves the header capabilities of an installed package): SIS test, not in the ROM
    "phecaps": dict(mmp=os.path.join(OS_ROOT, "src/phecaps/phecaps.mmp"), test=True),
    # (the browser frontend, phebrowser, lives in the s60-browser-shell repository: a layer and its own Catalogue package)
    "tonetest": dict(mmp=os.path.join(OS_ROOT, "src/tonetest/tonetest.mmp"), test=True),
    # --- vector graphics: what the default skin's backgrounds + every real icon need (next: vgrenderer,
    "svgengine": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/SVG/SVGEngine/group/SVGEngine.mmp",
                      # __int64 = an RVCT/MSVC keyword (gfx2d Gfxmath.h); imcvcodc.h (imut, the base64
                      # codec for embedded images) is exported by app.messaging, not part of our tree
                      # vgcontext.h (libVGI) marks its API __declspec(dllimport) -- RVCT/MSVC again
                      defs=["__int64=long long", "__declspec(x)="],
                      cdriver=True,       # gfx2d GfxMath.c: the fixed-point primitives (svgScalarDiv...)
                      drop=["svgmemorymanager.cpp"], extra=["toolchain/shims/svg_fix/SVGMemoryManager.cpp"],
                      flags=["-I" + os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.app.messaging/email/pop3andsmtpmtm", d)
                             for d in ("servermtmutils/inc", "clientmtms/inc")]),
    "vgrenderer": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/VGRenderer/group/VGRenderer.mmp"),
    "swvg": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/VGRenderer/SWVG/group/SWVG.mmp",
                 defs=["__int64=long long", "__declspec(x)="]),
    # the TLV renderer of vgrenderer (ESVGRendererTLV): AknIcon (_NGATESTING) sends every SVG/SVG-T icon to
    # CAknNGAFormatHandler, whose engine loads PseudoVG.dll -- without it every 3rd-party app icon and theme
    "pseudovg": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/VGRenderer/PseudoVG/group/PseudoVG.mmp",
                     # the numbers in a recorded picture start again with each one (the icon cache goes by the data)
                     drop=["pseodovgrendererimpl.cpp"], extra=["toolchain/shims/pseudovg/PseodoVGRendererImpl.cpp"],
                     defs=["__int64=long long", "__declspec(x)="]),
    # the software OpenVG = the Khronos reference implementation (sfopenvg). It wants P.I.P.S.
    # libc/libm/libstdcpp but only uses math + mem/str -> estlib provides them (`libs`). Its
    # try/catch(std::bad_alloc): we build -fno-exceptions and USE_NEW_ELEAVE makes an allocation failure a (setjmp)
    # leave, so ri_try.h maps them to a trap for it.
    # riEGLOS.cpp = OURS two-hunk fix of the snapshot's file (toolchain/shims/stems): it mapped
    # EColor16MA/MU to sRGBA/sRGBX -- Symbian's pixel words are sARGB/sXRGB.
    "sflibopenvgrefimpl": dict(mmp=_SFVG + "sfopenvg.mmp", libs=["estlib.lib", "centralrepository.lib"], allow_wsd=True, vfp=True,
                               # x32: riDefs.h wants the COMPILER's <float.h>, which -nostdinc hides
                               x32_flags=["-idirafter", "/usr/lib/gcc/x86_64-linux-gnu/13/include"],
                               # the reference 0.75-px Gaussian left edge pixels 89% opaque: a line at every skin-frame slice join
                               # riPath.cpp = curves flattened for their size on the surface (the reference: 256 lines each)
                               drop=["rieglos.cpp", "rirasterizer.cpp", "riimage.cpp", "ripixelpipe.cpp", "ripath.cpp"], extra=["toolchain/shims/stems/riEGLOS.cpp", "toolchain/shims/sfopenvg_board/riRasterizer.cpp", "toolchain/shims/sfopenvg_board/riImage.cpp", "toolchain/shims/sfopenvg_board/riPixelPipe.cpp", "toolchain/shims/sfopenvg_board/riPhvg.cpp", "toolchain/shims/sfopenvg_board/riPath.cpp"],
                               noinc=["stdapis"], flags=["-iquote", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.graphics/openvg/openvgrefimplementation/sfopenvg/sfopenvg"),
                                                         "-I" + os.path.join(OS_ROOT, "toolchain/shims/sfopenvg_inc"), "-include", "ri_try.h",
                                                         "-I" + os.path.join(OS_ROOT, "src/phvg"),
                                                         "-I" + os.path.join(EPOC32_ROOT, "include/libc")],
                               defs=["__declspec(x)="]),
    # O1: the real Symbian^3 names, still software (the same facades over sflibopenvgrefimpl)
    "libopenvg": dict(mmp=os.path.join(OS_ROOT, "src/openvg/libopenvg.mmp"), rom="libOpenVG.dll", defs=["__declspec(x)="],
                      **{"def": "oss.FCL.sf.os.graphics/openvg/openvginterface/eabi/libopenvg11u.def"}),
    "libopenvgu": dict(mmp=os.path.join(OS_ROOT, "src/openvg/libopenvgu.mmp"), rom="libOpenVGU.dll", defs=["__declspec(x)="],
                       **{"def": "oss.FCL.sf.os.graphics/openvg/openvginterface/eabi/libopenvgu11u.def"}),
    # O2: the GPU engine (OpenVG on GLES2). Loaded with RLibrary by the RI (riPhvg.cpp) only when the
    # mode property is 1; the board deltas riRasterizer/riImage/riPixelPipe/riPhvg of sflibopenvgrefimpl are its hooks.
    # nga=True: it runs on GLES2 through libEGL, which only an NGA ROM carries
    "phvg": dict(mmp=os.path.join(OS_ROOT, "src/phvg/phvg.mmp"), nga=True, vfp=True, allow_wsd=True, rom="phvg.dll",
                 defs=["__declspec(x)="], **{"def": os.path.join(OS_ROOT, "src/phvg/phvg.def")}),
    # O2 test: a clear + solid-path scene through phvg and through the reference implementation, "PH: vg2" lines
    "vgprobe2": dict(mmp=os.path.join(OS_ROOT, "src/vgprobe2/vgprobe2.mmp"), test=True, defs=["__declspec(x)="],
                     flags=["-I" + os.path.join(OS_ROOT, "src/phvg")]),
    "libopenvg_sw": dict(mmp=_SFVG + "openvg.mmp", defs=["__declspec(x)="],
                         **{"def": "oss.FCL.sf.os.graphics/openvg/openvginterface/eabi/libopenvg11u.def"}),
    "libopenvgu_sw": dict(mmp=_SFVG + "openvgu.mmp", defs=["__declspec(x)="],
                          **{"def": "oss.FCL.sf.os.graphics/openvg/openvginterface/eabi/libopenvgu11u.def"}),
    "libegl_sw": dict(mmp=_SFVG + "egl.mmp", defs=["__declspec(x)="],
                      **{"def": "oss.FCL.sf.os.graphics/egl/eglinterface/eabi/libegl13U.def"}),
    "libvgi": dict(mmp=_SFVG + "vgi.mmp", defs=["__declspec(x)="]),
    # NVG (the binary SVG-Tiny that svgtbinencode/mifconv emit) -> OpenVG. _sw = what the FBS
    # rasterizer links; the plain one (AknIcon: ContentDimensions) is pointed at the same software VG
    "nvgdecoder_sw": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/nvgdecoder/group/NVGDecoder_SW.mmp",
                          libs=["estlib.lib"], noinc=["stdapis"], defs=["__declspec(x)="],
                          flags=["-I" + os.path.join(EPOC32_ROOT, "include/libc")]),
    "nvgdecoder": dict(mmp="oss.FCL.sf.mw.svgt/svgtopt/nvgdecoder/group/nvgdecoder.mmp",
                       libs=["estlib.lib", "libopenvg_sw.lib", "libopenvgu_sw.lib"], noinc=["stdapis"],
                       defs=["__declspec(x)="],
                       flags=["-I" + os.path.join(EPOC32_ROOT, "include/libc")]),
    # imut = the messaging MTM utilities (svgengine wants its base64 codec: embedded data: images); built whole -- the sources
    # an earlier toolchain could not compile (now all do) were once dropped, leaving 194 of its ordinals unimplemented stubs
    "imut": dict(mmp="oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/servermtmutils/group/IMUT.mmp"),
    "libzcore": dict(mmp="oss.FCL.sf.os.ossrv/compressionlibs/ziplib/group/libz/libzcore.mmp", cdriver=True),
    "ezlib": dict(mmp="oss.FCL.sf.os.ossrv/compressionlibs/ziplib/group/ezlib.mmp"),
    "cxmlparser": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/cxmllibrary/group/cXmlParser.mmp", cdriver=True),
    # libxml2 (on the REAL P.I.P.S. libc) + the Symbian DOM/XPath API over it -- matrixmenu's suite XML
    # x32: C sources are gnu99 -> trio_nan() takes its C99 branch, nan(""), which -fno-builtin leaves as a
    "xmlengine": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/libxml2libs/group/xmlengine.mmp", allow_wsd=True, cdriver=True,
                      defs=["__SOFTFP=", "__declspec(x)="], x32_flags=["-Dnan(x)=__builtin_nan(x)"]),
    "xmlengineutils": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/libxml2libs/group/xmlengineutils.mmp", defs=["__SOFTFP=", "__declspec(x)="]),
    "xmlenginedom": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmldomandxpath/group/xmlenginedom.mmp", defs=["__SOFTFP=", "__declspec(x)="]),
    # providers some images' LIBRARY lists name that were never built (their imports were link stubs; tools/stub_audit.py)
    "redircli": dict(mmp="oss.FCL.sf.os.ossrv/genericopenlibs/cstdlib/RedirCli/REDIRCLI.MMP"),   # RRedirSession <- estlib
    "drmrightsinfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DrmRightsInfo.mmp"),   # DRM::CDrmRightsInfo <- mcsmenu, metadatautility
    "drmrightsinfoimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DrmRightsInfoImpl.mmp"),   # <- drmrightsinfo
    "3gpextparser": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/metadatautility/3GPExtParserLib/group/3GPExtParser.mmp"),   # C3GPExtParser <- metadatautility
    "mobilitypolicyprovider": dict(mmp="oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/servermtmutils/mobilitypolicyprovider/group/mobilitypolicyprovider.mmp"),
    "ostuser": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/debug/ost/group/ostuser.mmp", incs_first=["toolchain/shims/ostuser_gcc"], arm_incs_first=True),   # OstPrintf + the user-side trace points (its GET_PC is RVCT-only: the shim) <- comsdbgsvr
    # (-include Parser.h: this Parser.h and the XML framework's xml/parser.h share the include guard __PARSER_H__; whichever comes
    # first hides the other, and the MP4 parser's base class CParser was the XML header's victim)
    "tneengine": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/thumbnailengine/Group/TNEEngine.mmp",
                      flags=["-include", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.mw.mmmw/mmserv/thumbnailengine/TneProcessorInc/Parser.h")]),   # CTNEVideoClipInfo <- glxthumbnailcreator
    "flogger": dict(mmp="oss.FCL.sf.os.persistentdata/loggingservices/filelogger/group/FLOGGER.MMP"),
    # <- flogger (RFileLogger::Connect starts it; without it Connect fails and the CreateLog that apps call next, ignoring
    # that, is a SendReceive on a null session = KERN-EXEC 0; the platform flogger.iby ships it)
    "flogsvr": dict(mmp="oss.FCL.sf.os.persistentdata/loggingservices/filelogger/group/FLOGSVR.MMP"),
    "inetprotutil": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/httputils/group/InetProtUtil.mmp"),
    "aknswallpaperutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.uiresources/skins/AknSkins/group/AknsWallpaperUtils.mmp"),
    "senxml": dict(mmp="oss.FCL.sf.mw.websrv/webservices/wsxml/group/senxml.mmp", flags=[_KEEPNULL]),
    "xcfw": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/xcfw/group/xcfw.mmp", flags=[_KEEPNULL]),
    "rtsecmgrclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.serviceapifw/rtsecuritymanager/rtsecuritymanagerclient/group/rtsecmgrclient.mmp", flags=[_KEEPNULL]),
    # xmlframework's parser plug-ins: expat (the default "text/xml" parser -- LIW provider metadata)
    "xmlparserplugin": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmlexpatparser/group/xmlparserplugin.mmp", cdriver=True),
    "xmlcustomresolver": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmlfw/group/xmlcustomresolver.mmp"),   # how xmlframework picks a parser
    # the libxml2 SAX parser plug-in (variant "libxml2"): HSPS asks for exactly that variant -- with only the
    "xmlenginesaxplugin": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmllibxml2parser/group/xmlenginesaxplugin.mmp", cdriver=True,
                               defs=["__SOFTFP=", "__declspec(x)="]),
    "xmlframework": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmlfw/group/xmlframework.mmp"),
    "xmldom": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/legacyminidomparser/XMLDom/GROUP/XMLDOM.mmp"),
    "xmlparser": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/legacyminidomparser/XMLParser/GROUP/xmlparser.mmp"),
    "rtsecmgrutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.serviceapifw/rtsecuritymanager/rtsecuritymanagerutil/group/RTSecMgrUtil.mmp", flags=[_KEEPNULL]),
    # LIW's custom ECOM resolver: the service handler finds providers (e.g. mcsprovider) only through it
    "liwresolver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.serviceapifw/languageinterworkingfw/servicehandler/group/liwresolver.mmp",
                        flags=[_KEEPNULL]),
    "liwservicehandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.serviceapifw/languageinterworkingfw/servicehandler/group/servicehandler.mmp", flags=[_KEEPNULL]),
    # the menu framework (hierarchy navigator + matrix menu UI), RCL_3. _XDOM: S^3 code includes the
    # XML Engine DOM headers flat (<xmlengdom.h>); the 2010 xmlsrv exports them under xml/dom/
    "hnutilities": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/hierarchynavigator/hnutilities/group/hnutilities.mmp", **_XDOM),
    "hnmetadatamodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/hierarchynavigator/hnmetadatamodel/group/hnmetadatamodel.mmp", **_XDOM,
                            # OURS stems: a TLex built from a non-NUL-terminated HBufC::Ptr(); LP64 "true"/"false" vs a TInt32 boolean
                            drop=["hnxmlmodelprovider.cpp", "hnsimplecondition.cpp"], extra=["toolchain/shims/stems/hnxmlmodelprovider.cpp", "toolchain/shims/stems/hnsimplecondition.cpp"]),
    "hnpresentationmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/hierarchynavigator/hnpresentationmodel/group/hnpresentationmodel.mmp", **_XDOM),
    "hnengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/hierarchynavigator/hnengine/group/hnengine.mmp", **_XDOM),
    "mmextensionmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/menufwui/mmextensions/mmextensionmanager/group/mmextensionmanager.mmp", **_XDOM),
    "mmwidgets": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/menufwui/mmwidgets/group/mmwidgets.mmp", defs=_XDOM["defs"],
                      flags=_XDOM["flags"],
                      # black container windows: the default WSERV background is white and showed before the first draw (scroll/open flashes)
                      drop=["mmgridcontainer.cpp", "mmlistboxcontainer.cpp"], extra=["toolchain/shims/mm_fix/mmgridcontainer.cpp", "toolchain/shims/mm_fix/mmlistboxcontainer.cpp"]),
    "matrixmenu": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/menufwui/matrixmenu/group/matrixmenu.mmp", **_XDOM,
                       # no EPOCSTACKSIZE = the 8K default: enough under RVCT, but our g++ -O2 frames
                       # overflow it in CAknToolbar layout during AppUi construction
                       stack=0x10000),
    # OURS: null ALF clients (real mmps + ordinal tables; no ALF server on this board) -- toolchain/shims/alf_null
    "alfclient": dict(mmp="oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/Client/src/alfclient.mmp",
                      nosrc=True, extra=["toolchain/shims/alf_null/alfclient_null.cpp"]),
    "alfdecoderserverclient": dict(mmp="oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/AlfDecoderServerClient/src/alfdecoderserverclient.mmp",
                                   nosrc=True, extra=["toolchain/shims/alf_null/alfdecoderserverclient_null.cpp"]),
    # *_real twins are staged under their names (rom_as). The default image is unchanged.
    "ftokenclient": dict(mmp=_ALF + "TokenServer/ClientSrc/ftokenclient.mmp", alf=2),
    # + OURS fix (always): HuiFxEffectParser_ph.cpp -- a failed parse while REGISTERING an effect (no visual) dereferenced null
    "hitchcock": dict(mmp=_ALF + "coretoolkit/group/huitk_base.mmp", alf=2, libs=["estor.lib"], **_ALFFX,
                  drop=["HuiFxEffectParser.cpp"] + (["huienv.cpp", "huidisplay.cpp", "huicanvaswspainter.cpp", "huirosterimpl.cpp"] + (["huivisual.cpp"] if _ALFRC in ("1", "v") else []) + (["huicanvasvisual.cpp"] if _ALFRC in ("1", "c") else []) if _ALFTRACE else []),
                  extra=["toolchain/shims/alf_fix/HuiFxEffectParser_ph.cpp"] + ([_AG + "HuiEnv_ph.cpp", _AG + "HuiDisplay_ph.cpp", _AG + "huicanvaswspainter_ph.cpp", _AG + "HuiRosterImpl_ph.cpp"] + ([_AG + "HuiVisual_ph.cpp"] if _ALFRC in ("1", "v") else []) + ([_AG + "HuiCanvasVisual_ph.cpp"] if _ALFRC in ("1", "c") else []) if _ALFTRACE else [])),
    "alfclient_real": dict(mmp=_ALF + "Client/src/alfclient.mmp", alf=2, rom="alfclient_real.dll", rom_as="alfclient.dll"),
    "alfdecoderserverclient_real": dict(mmp=_ALF + "AlfDecoderServerClient/src/alfdecoderserverclient.mmp", alf=2, allow_wsd=_ALFTRACE, flags=_ALFT_FLAGS,
                                        libs=["centralrepository.lib"],   # GPU mode = developer menu key 8 (alfdecoderserverclient_ph.cpp)
                                        **({"drop": ["alfdecoderserverclient.cpp"], "extra": ["toolchain/shims/alf_fix/alfdecoderserverclient_ph.cpp"]} if _ALFTRACE else {}),
                                        # ALF_WATCH=1: the sampling watchdog thread (alfdecoderserverclient_ph.cpp), debugging only
                                        defs=_ALFLOG.get("defs", []) + (["PH_ALF_WATCH"] if os.environ.get("ALF_WATCH") == "1" else []),
                                        rom="alfdecoderserverclient_real.dll", rom_as="alfdecoderserverclient.dll"),
    "alfappservercore": dict(mmp=_ALF + "ServerCore/Src/alfappservercore.mmp", alf=2, allow_wsd=_ALFTRACE, flags=list(_ALFT_FLAGS) + ["-I", os.path.join(OS_ROOT, "inc")],
                             defs=_ALFLOG.get("defs", []) + (["PH_ALFFXLOG"] if _ALFTRACE else []),
                             # alfstreamerbridge_ph: the bridge thread's RunL reads the message array + var-data buffer under
                             # the queue lock too (a writer's realloc tore them: data abort in HandleSetTransparencyAlphaChannelL)
                             # alfhierarchymodel_ph: the end-of-frame hand-over between the two alf threads is one atomic word (a
                             # request stored and a frame committed at the same moment were never matched: the window server waited for ever)
                             drop=["alfstreamerserver.cpp", "alfstreamerbridge.cpp", "alfhierarchymodel.cpp"] + (["alfappui.cpp", "alfbridge.cpp", "alfscreen.cpp"] if _ALFTRACE else []),
                             extra=["toolchain/shims/alf_fix/gen/alfstreamerserver_ph.cpp", "toolchain/shims/alf_fix/gen/alfstreamerbridge_ph.cpp", "toolchain/shims/alf_fix/gen/alfhierarchymodel_ph.cpp"] + ([_AG + "alfappui_ph.cpp", _AG + "alfbridge_ph.cpp", _AG + "alfscreen_ph.cpp"] if _ALFTRACE else []) + [
                                                    "toolchain/shims/alf_fix/huitexturehandle_local.cpp"] + (["toolchain/shims/alf_fix/ph_groupview.cpp"] if _ALFTRACE else []),
                             libs=["libopenvg.lib", "wfcinterop.lib"]),   # ph_groupview.cpp
    # OURS: live pictures of window groups (phorepoc/phegroupview.h): the client library of ph_groupview.cpp, and its test
    "phegroupview": dict(mmp=os.path.join(OS_ROOT, "src/phegroupview/phegroupview.mmp")),   # (in every image: the task switcher links it)
    "phegvtest": dict(mmp=os.path.join(OS_ROOT, "src/phegroupview/test/phegvtest.mmp"), test=True),
    "inlinetext": dict(mmp="oss.FCL.sf.os.textandloc/textandlocutils/inlinetext/group/InlineText.mmp", alf=2),   # (alfclient.mmp links it)
    # the WSERV render stage (ECOM 200184B5/200184B6, wsini [alf]) -> streams the window draw commands to the alf server
    # build-only (alf="build": never in a ROM): its alfcommanddescriptions.rsg is included by alfrssendbuffer.cpp
    "alfcommanddebug": dict(mmp=_ALF + "AlfCommandDebug/group/alfcommanddebug.mmp", alf="build"),
    "alfrenderstage": dict(mmp=_ALF + "AlfRenderStage/group/alfrenderstageplugin.mmp", alf=2, allow_wsd=_ALFTRACE, flags=_ALFT_FLAGS,
                     **({"drop": ["alfrssendbuffer.cpp"], "extra": ["toolchain/shims/alf_fix/alfrssendbuffer_ph.cpp"]} if _ALFTRACE else {}), **_ALFLOG),
    # the Hitchcock VG renderer (ECOM 200184B7) over libEGL + libOpenVG (the O1-O4 stack)
    # KAlfCompositionControllerIfUid, which alfrenderstage resolves through the next stage). Board copy of
    # openwfcwrapper.cpp = the NGA stage's rotated-UI-surface delta (toolchain/shims/wsstdplugin_board) re-applied.
    # the null GOOM monitor + the session calls alfrenderstage makes (Connect(TRequestStatus&) was an unimpl stub): twin staged as
    # goommonitor.dll at ALF>=s2 until 2026-10-26; now build-only: s2 ships goommonitor_real. The default ROM's null is untouched.
    "goommonitor_alfnull": dict(mmp=os.path.join(OS_ROOT, "toolchain/shims/goommonitor_null/goommonitor_null.mmp"), alf="build", defs=["PH_ALF_GOOM"],
                                rom="goommonitor_alfnull.dll", rom_as="goommonitor.dll",
                                **{"def": "oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/goommonitor/eabi/goommonitoru.DEF"}),
    # libEGL.dll with the "PH: alf: libEGL ..." trace lines on the OpenVG route (src/phgl/libegl_front.cpp -DPH_ALF_TRACE); staged as
    # libEGL.dll at ALF>=s2 in place of the default one, which is left untouched
    "libegl_alf": dict(mmp=os.path.join(OS_ROOT, "src/phgl/libegl.mmp"), nga=True, alf=2, rom="libEGL_alf.dll", rom_as="libEGL.dll",
                       defs=["__declspec(x)="] + (["PH_ALF_TRACE"] if _ALFTRACE else []),
                       **{"def": "oss.FCL.sf.os.graphics/egl/eglinterface/eabi/libegl14U.def"}),
    "alfopenwfrs": dict(mmp=_ALF + "plugins/openwfcrs/group/alfopenwfrs.mmp", alf=1, nga=True, flags=["-I", os.path.join(OS_ROOT, "inc")], allow_wsd=_ALFTRACE,
                        # as wsstdplugin_nga: elementwrapper.cpp checks a rotated (landscape) DSA viewport only with this, else KErrArgument -> WSERV 76
                        defs=["SYMBIAN_ROTATION_MODE_CHANGES"] + (["PH_ALF_TRACE"] if _ALFTRACE else []), libs=["alfdecoderserverclient.lib"],
                        # screencaptureutil.cpp: also EColor16MA/MAP capture bitmaps (the task switcher's previews were white)
                        drop=["openwfcwrapper.cpp", "elementwrapper.cpp", "screencaptureutil.cpp"] + (["displayrenderstage.cpp", "displayrenderstagefactory.cpp"] if _ALFTRACE else []),
                        extra=["toolchain/shims/alfopenwfrs_board/openwfcwrapper.cpp", "toolchain/shims/alfopenwfrs_board/elementwrapper.cpp",
                               "toolchain/shims/alfopenwfrs_board/screencaptureutil.cpp"] + (
                            ["toolchain/shims/alf_fix/gen/displayrenderstage_ph.cpp", "toolchain/shims/alf_fix/displayrenderstagefactory_ph.cpp"] if _ALFTRACE else [])),
    # goommonitor, the window-transition effects)
    "alfhintplugin": dict(mmp=_ALF + "AlfHintPlugin/group/AlfHintPlugin.mmp", alf=3),
    "alfhintplugindrawer": dict(mmp=_ALF + "AlfHintPlugin/group/AlfHintPluginDrawer.mmp", alf=3),
    # GOOM's plug-in that makes Alf release graphics memory (with goommonitor_real at s2)
    "alfoogmplugin": dict(mmp=_ALF + "plugins/alfoogmplugin/group/alfoogmplugin.mmp", alf=2),
    "alfcrpplugin": dict(mmp=_ALF + "plugins/alfcrpplugin/group/alfcrpplugin.mmp", alf=3),
    "alfappfwproxy": dict(mmp=_ALF + "ServerStub/Proxy_src/alfappfwproxy.mmp", alf=3),
    # the real GOOM monitor (AknCapServer starts its thread) at s2 since 2026-10-26: its numbers come from our libEGL's
    # EGL_NOK_resource_profiling (src/phgl/phgmem.h). _GOOM_DEBUG compiles its traces in; tracedefs_ph.h prefixes ("PH: goom:")
    # and throttles them
    "goommonitor_real": dict(mmp=_ALF + "goommonitor/group/goommonitor.mmp", alf=2, rom="goommonitor_real.dll", rom_as="goommonitor.dll",
                             allow_wsd=True, defs=["_GOOM_DEBUG"],
                             flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/goom_trace/tracedefs_ph.h")],
                             rom_data=[r"private\10207218\goomconfig.xml=baseline/symbian-2010/oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/goommonitor/data/goomconfig.xml"]),
    "alftranseffectplugin": dict(mmp=_ALF + "plugins/alftranseffect/alftranseffectplugin/group/alftranseffectplugin.mmp", alf=3,
                                 # (alfpolicy_gcc: three functions of the list effects returned references to temporaries)
                                 **{**_ALFFX, "flags": ["-include", os.path.join(OS_ROOT, "toolchain/shims/alfpolicy_gcc/alfpolicy.h")] + _ALFFX.get("flags", [])}),
    "tfxsrvplugin": dict(mmp=_ALF + "plugins/alftranseffect/alftfxserverplugin/group/AlfTfxSrvPlugin.mmp", alf=3, **_ALFFX),
    # the REAL transition-effects adapter (GfxTransEffect -> the alf tfx server plug-in) in place of classicui's
    # GfxTransAdapterStub: matrixmenu/avkon BeginFullScreen covers view and app switches with it (without it a
    # folder switch showed its undrawn window). No server (Classic) = it reports no effects, as the stub did.
    "gfxtransadapter_alf": dict(mmp=_ALF + "plugins/alftranseffect/alfgfxtransadapter/group/gfxtransenginetfx.mmp", alf=3, **_ALFFX,
                                rom="gfxtransadapter_alf.dll", rom_as="gfxtransadapter.dll",
                                # our effect set (EPL-2.0 OR GPL-2.0-or-later; the release never shipped its .fxml files) + the default-skin selection
                                rom_data=[
                                          "resource\\effects\\manifest.mf=" + os.path.join(OS_ROOT, "data/effects/manifest.mf"),
                                          "resource\\effects\\phe_appear.fxml=" + os.path.join(OS_ROOT, "data/effects/phe_appear.fxml"),
                                          "resource\\effects\\phe_disappear.fxml=" + os.path.join(OS_ROOT, "data/effects/phe_disappear.fxml"),
                                          "resource\\effects\\phe_folder_open.fxml=" + os.path.join(OS_ROOT, "data/effects/phe_folder_open.fxml"),
                                          "resource\\effects\\phe_folder_close.fxml=" + os.path.join(OS_ROOT, "data/effects/phe_folder_close.fxml"),
                                          # Photos sets it by file name on opening an image; missing, SetEffectL leaves -1 out of the
                                          # view activation and the half-activated view panics (KERN-EXEC 3) on deactivation
                                          "resource\\effects\\photos_fullscreen_open.fxml=" + os.path.join(OS_ROOT, "data/effects/photos_fullscreen_open.fxml"),
                                          # the background fade under popups (alfbridge RegisterFadeEffectL); missing = a white wash
                                          "resource\\effects\\fade_effect.fxml=" + os.path.join(OS_ROOT, "data/effects/fade_effect.fxml"),
                                          "resource\\skins\\101f84b9\\101f84b9.sel=" + os.path.join(OS_ROOT, "data/effects/phorepoc.sel")]),
    "huirenderpluginvg": dict(mmp=_ALF + "coretoolkit/rendervg10/group/huirendervg10.mmp", alf=2, vfp=True, defs=["__SOFTFP="],
                          allow_wsd=True, libs=["surfacemanager.lib", "surfaceupdateclient.lib", "hal.lib"],   # phvgwindow.h (the alf window surface)
                          extra=["toolchain/shims/alf_fix/huitexturehandle_local.cpp"] + ([_AG + "HuiVg10RenderPlugin_ph.cpp", _AG + "HuiVg10RenderSurface_ph.cpp", _AG + "huivg10canvasrenderbuffer_ph.cpp", _AG + "HuiVg10Texture_ph.cpp"] if _ALFTRACE else []),
                          drop=["huivg10renderplugin.cpp", "huivg10rendersurface.cpp", "huivg10canvasrenderbuffer.cpp", "huivg10texture.cpp"] if _ALFTRACE else []),
    # library it links; the wrtharvester CPS plug-in publishes installed widgets to the homescreen.
    "widgetregistryclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/widgetregistry/group/WidgetRegistryClient.mmp"),
    # (both #include <libxml2_*.h> bare: an S60 platform build had stdapis/libxml2 on its system path)
    "widgetregistry": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/widgetregistry/group/WidgetRegistryServer.mmp", **_WRTXML),
    "widgetinstaller": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/widgetinstaller/group/WidgetInstaller.mmp", **_WRTXML),
    "wrtharvester": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/wrtharvester/group/wrtharvester.mmp"),
    # the WRT runtime: WidgetUi (the widget host app, on the S60 WebKit engine), the widget JS objects
    # (widgetengine: `widget.*`, `menu.*`), the launcher apparc runs for a widget's UID, and the first-boot
    # pre-installer (z:\data\WidgetPreInstall\<bundle id>\<root>\ -> c:\private\10282822\, once)
    # needs="s60web": the S60 WebKit engine and what only runs on it (BrowserNG, the WRT widget runtime). No board lists an
    # s60web layer, so no image carries them -- no browser engine goes into an image; engines are Catalogue packages
    "widgetui": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/widgets/widgetapp/group/WidgetUi.mmp", x32_flags=WEBKIT_NOT_UNIX),
    "widgetengine": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/widgetengine/group/WidgetEngine.mmp", x32_flags=WEBKIT_NOT_UNIX),
    "jsdevice": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/device/group/Device.mmp", x32_flags=WEBKIT_NOT_UNIX),
    "widgetlauncher": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/widgets/widgetlauncher/group/WidgetLauncher.mmp",
                               # the release's own sample widget (examples.WebRT, EPL), unpacked where the pre-installer looks (widgetpreinstaller);
                               # here, because without the launcher it is a menu entry that does nothing
                               rom_data=["data\\WidgetPreInstall\\org.symbian.eggtimer\\Eggtimer\\" + f.replace("/", "\\") + "=" +
                                         "baseline/symbian-2010/oss.FCL.examples.WebRT/Eggtimer/" + f
                                         for f in ("Info.plist", "index.html", "basic.css", "basic.js", "Icon.png",
                                                   "images/hourglass_black_semi.png")]),
    # Indication/Loading messages in Messaging's "Service messages" (PushMtm.iby, PushMtmResources.iby)
    # the Symbian WAP-push framework under it (wappush.iby: pushwatcher is a messaging watcher; the app handler,
    # security and SI/SL content handlers are ECom plug-ins no import reaches) + what the push MTM links
    "miscpushmsgutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/MiscPushMsgUtils/group/Miscpushmsgutils.mmp"),
    "wapmsgcli": dict(mmp="oss.FCL.sf.os.cellularsrv/wapstack/wapmessageapi/group/wapmsgcli.mmp"),
    # its plug-in, reached through ECom only: without it nothing listens on the WAP push ports (service messages, the announcement of a multimedia message)
    "swapmsg": dict(mmp="oss.FCL.sf.os.cellularsrv/wapstack/wapmessageapi/group/swapmsg.mmp"),
    "watcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/watcherfw/group/watcher.mmp"),   # debugging the watchers: add drop=["watcherlog.cpp"], extra=["toolchain/shims/watcher_dbg/watcherlog.cpp"] (their log -> the serial log, "[wlog]")
    "wappushutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/pushutils/group/pushutils.mmp"),
    # Send As (the client + its server): imported by applications that offer "share by message" -- 10 games of one set
    # refuse to load without sendas2.dll (apparc StartApp -1)
    "sendas2": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/sendas/client/group/sendas2.mmp"),
    "sendasserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/sendas/server/group/sendasserver.mmp"),
    "pushmsgentry": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/PushMsgEntry/group/Pushmsgentry.mmp"),
    "sislpushmsgutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/SISLPushMsgUtils/group/SISLPushMsgUtils.mmp"),
    "pushwatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/pushwatcher/group/pushwatcher.mmp"),
    # and File Manager's AddSendOptionL then SetItemSpecific(EFileManagerSend) -> EIKCOCTL 8 (EEikPanicNoSuchMenuItem) when a file is
    # resolver, which fills the central-repository cache SendUI reads.
    "senduiwatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/senduiservices/watcher/group/SendUiWatcher.mmp"),
    "senduiserviceresolver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/senduiservices/serviceresolver/group/senduiserviceresolver.mmp"),
    "senduilauncher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/senduiservices/launcher/group/senduilauncher.mmp"),   # runs the chosen send service (RSendUiServiceClient::LaunchSendUiL)
    "genericmtmplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/sendui/genericmtmplugin/group/GenericMtmPlugin.mmp"),   # the sending-service provider (interface 0x101F87F3): every installed MTM (SMS, MMS, BT, e-mail) as a SendUI service
    "pushapphandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/plugins/group/PushAppHandler.mmp"),
    "pushsecurity": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/plugins/group/PushSecurity.mmp"),
    "pushcontenthandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/plugins/group/PushContentHandler.mmp"),
    "sislcontenthandlers": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/SISLContentHandlers/group/Sislcontenthandlers.mmp"),
    "sl1_0stringdict00": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/wappushfw/plugins/group/Sl1_0StringDict00.mmp"),
    "httpresponse": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/wappushsupport/mmpfiles/HTTPResponse.mmp"),
    "provisioningengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/omaprovisioning/provisioning/ProvisioningEngine/Group/ProvisioningEngine.mmp"),
    "provisioningparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/omaprovisioning/provisioning/ProvisioningParser/Group/ProvisioningParser.mmp", cdriver=True, defs=["__SOFTFP="]),   # (cdriver: its WBXML dictionary is a C const object)
    # Messaging's error watcher (SMS/MMS error notes, message-store garbage collection -> the Push MTM's
    "msgerrorwatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgerrorwatcher/group/MsgErrorWatcher.mmp"),
    "pushmtmclisrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Group/PushMtmCliSrv.mmp"),
    "pushmtmutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Group/PushMtmUtil.mmp"),
    "pushmtmui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Group/PushMtmUi.mmp"),
    "pushviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Group/PushViewer.mmp"),
    "pushmtmpushcontenthandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Plugins/Group/PushMtmPushContentHandler.mmp"),
    "pushmtmwhitelistadapter": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/pushmtm/Plugins/Group/PushMtmWhiteListAdapter.mmp"),
    "widgetstartup": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/widgets/widgetstartup/Group/WidgetStartup.mmp"),
    "widgetpreinstaller": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/widgets/widgetpreinstaller/Group/WidgetPreInstaller.mmp",
                               # its USERINCLUDE ../../WidgetInstaller/inc (widgets/) lacks WidgetInstaller.h: webengine's has it
                               flags=["-idirafter", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.web/webengine/widgetinstaller/Inc")],
                               # corrected copy: takes widgets off the menu when the image has no widget launcher
                               drop=["WidgetPreInstaller.cpp"], extra=["toolchain/shims/widgetpreinstaller_fix/WidgetPreInstaller.cpp"],
                               libs=["apgrfx.lib"]),
    # Menu Content Service (the menu's data source): client, engine, server, utils, handler plug-in,
    # and its LIW (SAPI) provider + service -- hnengine talks to MCS only through LIW
    "mcsmenuutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsmenuutils.mmp", flags=[_KEEPNULL]),
    "mcsmenu": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsmenu.mmp", flags=[_KEEPNULL]),
    "mcsmenueng": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsmenueng.mmp", flags=[_KEEPNULL]),
    # SAT (SIM Application Toolkit): the REAL client library (RCL_3 phonesrv) + OURS null handler in
    # place of mcssathandler.cpp (it hard-requires a SAT server) -- toolchain/shims/mcssathandler_null
    "satclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/SatClient/group/SatClient.mmp"),
    "etelsat": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserver/etelsimtoolkit/group/etelsat.mmp"),   # RSat (the SIM toolkit ETel API), <- satengine
    "satshellcntrl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satui/satapp/Group/SatShellCntrl.mmp"),   # the SAT server loads it (its UI-client handler), <- satengine; satui.mif / satui_aif.mif (declared by the same group) now ship with SATUI.exe, the SIM toolkit menu
    "satserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/SatServer/group/SatServer.mmp"),
    # the SIM toolkit idle-text content publisher (0x102078EB): the homescreen profile widget declares it -- without it the
    # catalogue's "Time & profile" widget fails its publishers and is removed ("Problem occurred. Widget(s) removed.")
    "aisatplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satui/satplugin/group/aisatplugin.mmp"),
    "satengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/Engine/group/SatEngine.mmp"),
    "sateventmonitors": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/EventMonitors/group/EventMonitors.mmp"),
    "satsystemstate": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/SystemState/group/SatSystemState.mmp"),
    "mcssathandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcssathandler.mmp", flags=[_KEEPNULL], drop=["mcssathandler.cpp"],
                          extra=["toolchain/shims/mcssathandler_null/mcssathandler_null.cpp"]),
    "mcsextendedmenu": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsextendedmenu.mmp", flags=[_KEEPNULL]),
    "mcsmenusrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsmenusrv.mmp", flags=[_KEEPNULL],
                       rom="mcsmenuserver.exe"),   # RMenu starts it by its TARGET name
    # tree skew: S^3's widget registry added the EMimeType property; the 2010 sf.mw.web enum predates
    # it (widget UNINSTALL path only; no widget registry here) -> the registry's own "invalid id"
    "mcsmenuhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/menucontentsrv/group/mcsmenuhandler.mmp",
                           flags=[_KEEPNULL]),
    "mcsservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_menucontent/mcsservice/group/mcsservice.mmp", flags=[_KEEPNULL]),
    "mcsprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_menucontent/group/mcsprovider.mmp", flags=[_KEEPNULL]),
    "mmfolderuiextensionplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/menufwui/mmextensions/mmfolderuiextension/group/mmfolderuiextensionplugin.mmp", **_XDOM),
    "foldersuite": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/menufw/menusuites/foldersuite/group/foldersuite.mmp", rsc_only=True),   # TARGETTYPE none: data only
    # cdriver: the WBXML dictionaries (wml_*_dict.c) are C `const` objects -- as C++ they have internal linkage and nothing exports them
    "xmlinterface": dict(mmp="oss.FCL.sf.os.xmlsrv/xml/xmlparser/group/XMLInterface.mmp", cdriver=True, defs=["__SOFTFP="]),
    # DBMS (Notepad keeps its notes in a DBMS database): client + server
    "edbms": dict(mmp=f"{PDATA}/persistentstorage/dbms/bmake/EDBMS.MMP",
                  x32_flags=["-DPORT_FOFF_DYNAMIC"]),      # D32DBAS.INL: _FOFF(TDbBlob, iInline[IsInline() ? Size() : 0])
    "edbsrv": dict(mmp=f"{PDATA}/persistentstorage/dbms/bmake/EDBSRV.MMP"),
    # AIW's custom ECOM resolver: without it every CAiwServiceHandler::AttachL leaves -1 (app exits at start)
    "aiwresolver": dict(mmp=f"{CUI}/applicationinterworkingfw/ServiceHandler/group/AiwResolver.mmp"),
    # CTextResolver's error texts (CAknAppUi::HandleErrorL opens them; resources only)
    "errorresgt": dict(mmp=f"{CUI}/commonuisupport/errorresolverdata/group/ErrorResGt.mmp", rsc_only=True),
    # CommonUI's find-item menu (every S60 text editor/viewer) builds its "Call" sub-menu data at construction
    "aiwdialdata": dict(mmp="oss.FCL.sf.mw.phonesrv/phoneclientserver/aiwdialdata/group/aiwdialdata.mmp"),
    "cenrepdatabase": dict(mmp="oss.FCL.sf.mw.phonesrv/convergedcallengine/cenrepdatabase/group/cenrepdatabase.mmp"),
    "serviceprovidersettings": dict(mmp="oss.FCL.sf.mw.phonesrv/convergedcallengine/spsettings/group/serviceprovidersettings.mmp"),
    "commonui": dict(mmp=f"{CUI}/commonuis/CommonUi/group/CommonUI.mmp"),
    "sendui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/senduiservices/group/Sendui.mmp"),
    # organizer = the BRANCH_RCL_3 tip worktree (baseline/symbian-rcl3); no pin needed since Avkon itself
    "npdlib": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/notepad/notepad1/group/NpdLib.mmp",
                   flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),
    "notepad": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/notepad/notepad1/group/Notepad.mmp"),
    "calcsoft": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.utils/extras/calcsoft/group/Calcsoft.mmp"),
    # Help (the context-sensitive help viewer) + its engine and the Symbian help-file model
    # (its HTML topic view includes the browser control's headers, whose <ApEngineConsts.h> only the
    # API reference tree carries -- as a fallback after every real include dir)
    "cshelp": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.app.helps/csxhelp/group/cshelp.mmp",
                   flags=["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.API_REF.Public_API/epoc32/include/mw")],
                   # one GCC delta (default args on a function-pointer typedef): toolchain/shims/cshelp_gcc
                   drop=["csxhhtmltopiccontainer.cpp"],
                   extra=["toolchain/shims/cshelp_gcc/CSXHHtmlTopicContainer.cpp"]),
    "helpengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.helps/csxhelp/group/HelpEngine.mmp"),
    "hlpmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.helps/symhelp/helpmodel/group/HLPMODEL.MMP"),
    "ezip": dict(mmp=f"{OSSRV}/compressionlibs/ziplib/group/ezip.mmp"),
    # Notes' read-only viewer (opens a memo/text file handed over by apparc)
    "npdviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/notepad/notepad1/group/NpdViewer.mmp"),
    # the alarm editor (Clock's "new alarm", as its own application)
    "alarmeditorapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/alarmeditorapp/group/alarmeditorapp.mmp"),
    # GCC delta header, force-included (its guard wins): CurrentValueTextLC(){} returns nothing (return census)
    "clockalarmeditor": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/uilayer/clockalarmeditor/group/clockalarmeditor.mmp",
                             flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/clockalarmeditor_gcc/clockalarmeditorimpl.h")]),
    "timezonelocalization": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/tzservices/tzloc/group/TimeZoneLocalization.mmp"),
    # Search: the UI app + the search framework client
    "srchuiapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchui/searchapp/srchuiapp/group/srchuiapp.mmp"),
    "srchuigenui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchui/searchapp/srchuigenui/group/srchuigenui.mmp"),
    "srchuicommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchui/searchapp/srchuicommon/group/srchuicommon.mmp"),
    "searchclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/coresearchfw/group/searchclient.mmp"),
    "searchutilities": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/coresearchfw/group/searchutilities.mmp"),
    # the search server (searchclient's RSessionBase: without it the Search UI panics KERN-EXEC 0) and
    # its content plug-ins (ECOM) + the UI's service / result-viewer plug-ins
    "searchserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/coresearchfw/group/searchserver.mmp"),
    "notessearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/notessearchplugin/group/notessearchplugin.mmp"),
    "filessearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/filesplugin/group/filesplugin.mmp"),
    "contactssearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/contactsplugin/group/contactsplugin.mmp"),
    "calendarsearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/calendarplugin/group/calendarsearchplugin.mmp"),
    "messagessearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/messagingplugin/group/messagessearchplugin.mmp"),
    "multimediasearchplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchfw/plugins/multimediaplugin/group/multimediasearchplugin.mmp"),
    "srchuiresviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchui/searchapp/plugins/resultviewerplugin/group/srchuiresviewplugin.mmp"),
    # About (version + legal texts)
    # registered for their resources first (clock.rsg / FileManager.rsg / srchuiindevice.rsg are
    # included by clockalarmeditor / srchuigenui); their own builds are the next apps in the queue
    # Clock's server (RClkSrvInterface starts it: Clock exited -15 without) + its time-source interface,
    # the time-zone resolver and the NITZ plug-in (network time from telephony; the stub modem sends none)
    "clockserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/clockserver/server/group/clockserver.mmp"),
    "clocktimesourceinterface": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/clocktimesourceinterface/group/clocktimesourceinterface.mmp"),
    "clocktimezoneresolver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/clocktimezoneresolver/group/clocktimezoneresolver.mmp"),
    "clocknitzplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/clocknitzplugin/group/clocknitzplugin.mmp"),
    # (key clockapp: "clock" is classicui's clock.dll, the clock control library uiklaf imports)
    "clockapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/uilayer/group/clock.mmp", rom="clock.exe",
                     rsc_incs=["toolchain/shims/texts_fix"]),   # the alarm editor's texts, one spelling corrected
    # loaded by name: World clock's list of cities (add a city, set as current); File manager's scheduled backup (started by the task scheduler)
    "clockcityselectionlist": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/uilayer/clockcityselectionlist/group/clockcityselectionlist.mmp"),
    "filemanagerschbkup": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/filemanagerschbkup.mmp"),
    "filemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/FileManager.mmp",
                        # no WSERV background on the list container (its white clear showed as white frames in scrolls)
                        drop=["CFileManagerContainerBase.cpp"], extra=["toolchain/shims/fm_fix/CFileManagerContainerBase.cpp"]),
    "srchuiindeviceserviceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/searchui/searchapp/plugins/indevicesearch/group/srchuiindeviceserviceplugin.mmp"),
    # Profiles (the profile list + settings) -- on the profiles engine (mw.gsprofilesrv)
    "profileapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.profile/profilesapplication/Profiles/ProfileApp/group/ProfileApp.mmp"),
    "profilesettingsview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.profile/profilesapplication/Profiles/ProfileApp/group/ProfileSettingsView.mmp"),
    # profiles engine + FileList, MDS client, MMF client + A3F DevSound, the DRM engine clients, OBEX,
    # the messaging test stub; A3F mmfdevsound, SYMBIAN_MULTIMEDIA_A3FDEVSOUND as the Syborg ROM)
    "clkuimodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/uimodel/group/clkuimodel.mmp"),   # <- clockapp;
    "clockserverclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/clockserver/client/group/clockserverclient.mmp"),   # <- clkuimodel;
    "clkdatetimeview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/uilayer/clkdatetimeview/group/clkdatetimeview.mmp"),   # <- clockapp;
    "filelist": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/FileList/group/FileList.mmp"),   # <- clkdatetimeview;
    "profileeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/ProfileEngine/group/ProfileEng.mmp"),   # <- filelist
    # the S^3 contacts model (BRANCH_RCL_3 app.contacts worktree; 2010 master moved it under qtmobility)
    # groupsql/ = the SQLite build S^3 shipped (cntmodel.mmh #define BUILD_SQL); group/ is the legacy
    # engine, whose view-iterator proxy needs a TItemAtLParams no released header defines
    # the contacts model's default phone-number parser (ECom 0x102035FC of interface 0x102035FA): VPbkEng's phone-number matcher (what Messaging's
    "cntphone": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/cntphone/cntphone.mmp"),
    "cntmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/groupsql/CNTMODEL.MMP",
                     defs=["__declspec(x)="]),   # ARM (__EABI__): NONSHARED = RVCT __declspec(notshared)
    "cntsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/groupsql/CNTSRV.MMP"),
    "cntplsql": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/groupsql/cntplsql.mmp"),
    "pbkeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook/group/PbkEng.mmp"),   # <- profileeng
    "cntview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/cntview/cntview.mmp"),   # <- pbkeng;
    "diskspacereserver": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/commonengine/diskspacereserver/group/diskspacereserver.mmp"),   # <- pbkeng
    "dsclient": dict(mmp="oss.FCL.sf.os.devicesrv/dosservices/dosserver/group/dsclient.mmp"),   # <- diskspacereserver
    # the DOS server behind it (RSharedDataClient::Connect -> RDosServer; Phonebook2's contact store
    # leaves KErrCouldNotConnect without it) + its reference DSY (named by z:/private/101f6efa/dosserver.ini)
    # + the disk-space reservation extension -- the set the Syborg ROM ships
    "dossrv": dict(mmp="oss.FCL.sf.os.devicesrv/dosservices/dosserver/group/dosserverdll.mmp"),
    "dosserver": dict(mmp="oss.FCL.sf.os.devicesrv/dosservices/dosserver/group/dosserverexe.mmp"),
    # OURS: null DSY (the real CommonDSY's service-logic headers were never released) -- toolchain/shims/commondsy_null
    "commondsy": dict(mmp=os.path.join(OS_ROOT, "toolchain/shims/commondsy_null/commondsy_null.mmp"),
                      **{"def": "oss.FCL.sf.os.devicesrv/dosservices/commondsy/EABI/commondsyU.DEF"}),
    "diskspacereservationplugin": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/commonengine/diskspacereservationplugin/group/diskspacereservationplugin.mmp"),
    "bluetooth": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/bluetoothclientlib/btlib/bluetooth.mmp"),   # <- dsclient
    "btdevice": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/btmgr/BTDevice/BTDevice.mmp"),   # <- bluetooth
    "eirclient": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/btmgr/eirclient/group/eirclient.mmp"),   # <- bluetooth
    "hciserverclient": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/hciserverclient/group/hciserverclient.mmp"),   # <- bluetooth
    "btlogger": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btlogger/generic/group/logger.MMP"),   # <- hciserverclient
    # Symbian^3 RCL_3 worktrees of os.wlan + accesssec (master is the Qt line). The engine (wlmserver inside
    # wlmserverexe), its CommsDat interface, the agent + NIF, the management ECOM plug-ins, EAPOL (the WPA2 supplicant).
    # Kernel side (wlanldd.ldd + klibs, OURS wlanpdd) comes through link_ekern.sh, not here.
    **{k: dict(mmp="../symbian-rcl3/oss.FCL.sf.os.wlan/wlan_bearer/" + p, **kw) for k, p, kw in [
        ("wlmserverexe", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlmserverexe.mmp", {}),
        ("wlmserver", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlmserver.mmp", {}),
        ("wlmserversrv", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlmserversrv.mmp",
         {"defs": ["_DEBUG"], "drop": ["core_operation_get_available_iaps.cpp", "core_operation_roam.cpp"],
          "extra": ["toolchain/shims/wlan_offer/core_operation_get_available_iaps.cpp", "toolchain/shims/wlan_reason/core_operation_roam.cpp"]}),   # _DEBUG = the engine's DEBUG() RDebug traces (am_debug.h) while the stack is brought up
        ("wlanscanlist", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlanscanlist.mmp", {}),
        ("wlmplatform", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlmplatform.mmp", {}),
        ("wlandevicesettings", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlandevicesettings.mmp", {}),
        ("wlanmgmtimpl", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlanmgmtimpl.mmp", {}),
        ("wlancontrolimpl", "wlanengine/wlan_symbian/wlanengine_symbian_3.1/group/wlancontrolimpl.mmp", {}),
        ("wlanpsmplugin", "wlanpsmplugin/group/wlanpsmplugin.mmp", {}),
        ("wlandbif", "wlandbif_cd/group/wlandbif.mmp", {}),
        ("wlanagt", "wlanagent/group/wlanagt.mmp", dict(rom="wlanagt.agt")),
        ("wlannif", "wlannwif/group/wlanproto.mmp", dict(rom="wlannif.nif")),
        ("wlannwif", "wlannwif/group/wlannwif.mmp", {}),
    ]},
    "eapolwpxstub": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/eapol/eapol_framework/eapol_symbian/group/eapolwpxstub.mmp"),
    # eap_am_tools_symbian.cpp brace-initialises a va_list (GCC: cannot convert int to __va_list) -> the shim copy
    "eapol": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/eapol/eapol_framework/eapol_symbian/group/eapol.mmp",
                  drop=["eap_am_tools_symbian.cpp"], extra=["toolchain/shims/eapol_gcc/eap_am_tools_symbian.cpp"],
                  # GCC lowers string code to strlen calls (RVCT inlined them): unresolved, it was a link stub -> the WPA2
                  libs=["estlib.lib"],
                  defs=["USE_EAP_TRACE", "USE_EAP_DEBUG_TRACE", "USE_EAP_HARDWARE_TRACE"] if os.environ.get("EAPOL_TRACE", "0") == "1" else []),
    "wlaneapolif": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/eapol/eapol_framework/eapol_symbian/group/wlaneapolif.mmp"),
    # bluetooth.iby + hci.iby). bt_v2.prt is the ESock_Bt worker's protocol module (bt.bt_v2.esk); the HCIv2 framework
    # loads the CoreHCI / HCTL / initialisor / QDP ECOM plug-ins named in z:\private\101f7989\bluetooth\*.ini
    "bt_v2": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btstack/common/bt_v2.mmp", rom="bt_v2.prt"),
    "hcishared": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btstack/HCIShared/group/hcishared.mmp"),
    "bluetoothav": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/bluetoothclientlib/avlib/bluetoothAV.mmp", rom="bluetoothav.dll"),
    "a2dpoptimisation": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/bluetoothclientlib/a2dpoptimisation/a2dpoptimisation.mmp"),
    "btpowercontrol": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/btpowercontrol/group/btpowercontrol.mmp"),
    "corehci_base": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/corehci/group/corehci_base.mmp"),
    "hctl_base": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/hctl/group/hctl_base.mmp"),
    "initialisor_base": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/initialisor/group/initialisor_base.mmp"),
    "qdp_base": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/qdp/group/qdp_base.mmp"),
    "hciutil": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/hciutil/group/hciutil.mmp"),
    "hcicmdq": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/hcicmdq/group/HCICmdQ.mmp"),
    # the command/event classes: the base mmp is an IMPLIB, the Symbian implementation is the DLL (its DEFFILE points
    # at an /epoc32 export that our tree does not stage -> the source def)
    "commandsevents": dict(mmp="oss.FCL.sf.os.bt/bthci/hci2implementations/CommandsEvents/symbian/group/commandsevents_symbian.mmp",
                           **{"def": "oss.FCL.sf.os.bt/bthci/bthci2/CommandsEvents/eabi/commandseventsU.def"}),
    "corehci_symbian": dict(mmp="oss.FCL.sf.os.bt/bthci/hci2implementations/corehcis/symbian/group/corehci_symbian.mmp"),
    "qdp_symbian": dict(mmp="oss.FCL.sf.os.bt/bthci/hci2implementations/qdps/symbian/group/qdp_symbian.mmp"),
    "initialisor_symbian": dict(mmp="oss.FCL.sf.os.bt/bthci/hci2implementations/initialisors/symbian/group/initialisor_symbian.mmp"),
    "btmanserver": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/btmgr/BTManServer/BTManServer.mmp",
                        # the name others see until the user picks one (the release's own default: "Symbian Device")
                        rom_data=["private\\100069cc\\DefaultBtReg.ini=" + os.path.join(OS_ROOT, "data/bt/DefaultBtReg.ini")]),
    "sdpdatabase": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btsdp/database/sdpdatabase.mmp"),
    "sdpagent": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btsdp/agent/sdpagent.mmp"),
    "sdpserver": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btsdp/server/sdpserver.mmp"),
    "btextnotifiers": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btextnotifiers/src/BTExtNotifiers.mmp"),
    # the btsnoop HCI frame logger the HCTLs' HCI_LOG_FRAME hooks load by name (writes c:\logs\bt\hci.log... when present)
    "hciframelogger": dict(mmp="oss.FCL.sf.os.bt/bluetooth/btlogger/btsnoophcilogger/group/hciloggerbtsnoop.mmp"),
    # Communication Launcher client (the search result viewer opens contacts through it)
    "ccaclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccapp/ccaclient/group/ccaclient.mmp"),
    "conarc": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/filehandling/fileconverterfw/group/CONARC.MMP"),   # <- cntmodel;
    "versit": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/pimappsupport/vcardandvcal/group/VERSIT.MMP"),   # <- cntmodel;
    "sssettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/cellular/SSSettings/group/SSSettings.mmp"),   # <- profileeng;
    "customapi": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/common_tsy/customapi/group/CustomAPI.mmp"),   # <- sssettings
    "schsvr": dict(mmp="oss.FCL.sf.os.ossrv/genericservices/taskscheduler/group/SCHSVR.MMP"),   # <- profileeng
    "contentlistingframework": dict(mmp="oss.FCL.sf.mw.mds/clfwrapper/group/contentlistingframework.mmp"),   # <- filelist
    "mdeclient": dict(mmp="oss.FCL.sf.mw.mds/metadataengine/client/group/mdeclient.mmp"),   # <- contentlistingframework
    "mdccommon": dict(mmp="oss.FCL.sf.mw.mds/metadataengine/common/group/mdccommon.mmp"),   # <- mdeclient
    "harvesterclient": dict(mmp="oss.FCL.sf.mw.mds/harvester/client/group/harvesterclient.mmp"),   # <- contentlistingframework
    "mediaclientvideo": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClientVideo.mmp"),   # <- filelist
    "mediaclientutility": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClientUtility.mmp"),   # <- mediaclientvideo
    "mmfcontrollerframework": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/ControllerFramework/MmfControllerFramework.mmp"),   # <- mediaclientutility
    "mmcommonutils": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmutilitylib/mmpfiles/MMCommonUtils.mmp"),   # <- mmfcontrollerframework
    # CFbsBitmaps; ECOM 0x1020707F, ROM-only resolver) + the S60 test app that shows its viewfinder. x86 first; nothing below ECam exists in the release.
    "ecam": dict(mmp="oss.FCL.sf.os.mm/imagingandcamerafws/camerafw/mmpfiles/ECam.mmp"),
    # ECam's extension client libraries (Qt Mobility's camera engine links them; never built, its calls were link stubs)
    "ecamadvsettings": dict(mmp="oss.FCL.sf.os.mm/imagingandcamerafws/camerafw/mmpfiles/ECamAdvSettings.mmp"),
    "ecamsnapshot": dict(mmp="oss.FCL.sf.os.mm/imagingandcamerafws/camerafw/mmpfiles/ECamSnapshot.mmp"),
    "ecamhistogram": dict(mmp="oss.FCL.sf.os.mm/imagingandcamerafws/camerafw/mmpfiles/ECamHistogram.mmp"),
    # the landmarks search libraries (Qt Mobility's landmarks plug-in links them) + the local search provider they load
    "eposlmsearchlib": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/searchclientlib/group/EPos_LandmarksSearchClientLibrary.mmp"),
    "eposlmmultidbsearch": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/multidbsearch/group/EPos_LandmarksMultiDbSearch.mmp"),
    "eposlmlocalsearchprovider": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/localsearchprov/group/EPos_LmLocalSearchProvider.mmp"),
    # the rest of the landmarks service (server, local database access, its ECom providers): never built before
    "eposlmintservices": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/internalservices/group/EPos_LmInternalServices.mmp"),
    "eposlmlocalaccess": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/localaccess/group/EPos_LandmarksLocalAccess.mmp"),
    "eposlmlocalaccessprovider": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/localaccessprov/group/EPos_LmLocalAccessProvider.mmp"),
    "eposlmdbmanprov": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/dbmanprov/group/EPos_LmDbManProvider.mmp"),
    "eposlmlocaldbmanprovider": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/localdbmanprov/group/EPos_LmLocalDbManProv.mmp"),
    "eposlmdbreg": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/dbreg/group/EPos_LmDbReg.mmp"),
    "eposlmservlib": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/serverclientlib/group/EPos_LmServerClientLibrary.mmp"),
    "eposlmserver": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/server/group/EPos_LandmarksServer.mmp"),
    "eposlmconverter": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/converter/group/EPos_LmContentFormatConverter.mmp"),
    "eposlmrecognizer": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/recognizer/group/EPos_LmRecognizer.mmp"),
    # camera plug-ins from ROM or from an installed package (a trusted SIS on C:), the highest version wins
    # (src/phorepoc/ecam: PheEcamSelectL instead of KRomOnlyResolverUid)
    "ecampluginsupport": dict(mmp="oss.FCL.sf.os.mm/imagingandcamerafws/camerafw/mmpfiles/ECamPluginSupport.mmp",
                              drop=["EcamPluginSupport.cpp", "ECamInfo.cpp"],
                              extra=["src/phorepoc/ecam/EcamPluginSupport.cpp", "src/phorepoc/ecam/ECamInfo.cpp"]),
    "ecamtestplugin": dict(mmp="oss.FCL.sf.os.mm/mmplugins/cameraplugins/mmpfiles/TestCamera.mmp"),
    # DevVideo (CMMFDevVideoPlay + the hw-device base classes + ECOM plugin glue): VDU V4 -- phevdec is a decoder hw device
    "devvideo": dict(mmp="oss.FCL.sf.os.mm/mmhais/videohai/devvideo/mmpfiles/DevVideo/DevVideo.mmp"),
    "puresolverutils": dict(mmp="oss.FCL.sf.os.mm/mmdevicefw/mdf/mmpfiles/puresolverutils.mmp"),   # <- devvideo (FindDecodersL asks the codec-API resolver for PUs first)
    "codecapiresolver": dict(mmp="oss.FCL.sf.os.mm/mmdevicefw/mdf/mmpfiles/codecapiresolver.mmp"),   # the ECOM resolver those queries use
    "mmfdrmpluginserverproxy": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/SecureDRM/MMPFiles/Client/MmfDrmPluginServerProxy.mmp"),   # <- mmfcontrollerframework
    "mmfstandardcustomcommands": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/ControllerFramework/MmfStandardCustomCommands.mmp"),   # <- mediaclientutility
    "mmcommon": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmutilitylib/mmpfiles/MMCommon.mmp"),   # <- mediaclientutility
    "mediaclient": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClient.mmp"),   # <- mediaclientvideo
    "drmcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DRMCommon.mmp"),   # <- filelist
    "drmdcf": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmDcf.mmp"),   # <- drmcommon
    # CMLA: the build's own CryptoPrep.flm copies stub/CmlaCryptoStub.cpp to build/cmlacrypto.cpp when
    "drmcrypto": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmCrypto.mmp", drop=["cmlacrypto.cpp", "omacrypto.cpp"],
                      extra=["baseline/symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/drmcrypto/stub/CmlaCryptoStub.cpp",
                             "baseline/symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/drmcrypto/src/OmaCrypto.cpp"]),
    "drmkeystorage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmKeyStorage.mmp"),   # <- drmcrypto
    "bnf": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/wapbase/mmpfiles/bnf.mmp"),   # <- drmdcf
    "wnode": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/wapbase/mmpfiles/wnode.mmp"),   # <- bnf
    "wutil": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/wapbase/mmpfiles/wutil.mmp"),   # <- bnf
    "drmrights": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmRights.mmp"),   # <- drmcommon
    "drmserverinterfaces": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmServerInterfaces.mmp"),   # <- drmcommon
    "drmutility": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DRMUtility.mmp"),   # <- filelist
    "drmaudioplayutility": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/drmaudioplayer/DRMPlayUtility/group/DRMPlayUtility.mmp"),   # <- filelist
    "mmfdevsound": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfdevsound.mmp"),   # <- drmaudioplayutility;
    "mmfdevsoundproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfdevsoundproxy.mmp"),   # <- mmfdevsound (A3F)
    # mdasoundadapter (RMdaDevSound -> RSoundSc -> the AC'97 PDD). The set of stemkit's syborg.tmp1.oby.
    "mmfaudioserverstart": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/devsound/a3fsrvstart/mmpfiles/mmfaudioserverstart.mmp"),
    "mmfaudioserver": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfaudioserver.mmp"),
    "mmfaudioserverfactory": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfaudioserverfactory.mmp"),
    "mmfaudioserverproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfaudioserverproxy.mmp"),
    "mmfdevsoundserver": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/mmfdevsoundserver.mmp",
                              drop=["mmfdevsoundsession.cpp"], extra=["toolchain/shims/devsound_session/mmfdevsoundsession.cpp"]),
    "mmfdevsoundadaptor": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/devsoundadaptation.mmp"),
    "a3ffourcclookup": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/a3ffourcclookup.mmp"),
    "a3ffourccconvertorplugin": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3fdevsound/mmpfiles/a3fFourCCConvertorPlugin.mmp"),
    "a3f_trace_heap": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3ftrace/mmpfiles/a3f_trace_heap.mmp"),
    "tonedata": dict(mmp="oss.FCL.sf.os.mmaudio/devsound/a3facf/mmpfiles/tonedata.mmp"),
    "mmfserverbaseclasses": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/server/mmfserverbaseclasses.mmp"),
    "audioutils": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/utils/audioutils.mmp"),
    "mmfcodeccommon": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/codecs/MmpFiles/MMFCodecCommon.mmp"),
    "devsoundadaptationinfo": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3fdevsoundcustomisation/mmpfiles/devsoundadaptationinfo.mmp"),
    "devsoundadaptationinfoconsts": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3fdevsoundcustomisation/mmpfiles/devsoundadaptationinfoconsts.mmp"),
    "audiocontextfactory": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/audiocontextfactory.mmp"),
    "audiocomponentframework": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/audiocomponentframework.mmp",
                                    **_a0("SYMBIAN_MULTIMEDIA_ENABLE_LOGGING")),
    "logicalaudiocodec": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalaudiocodec.mmp"),
    "logicalaudiodevicesink": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalaudiodevicesink.mmp"),
    "logicalaudiodevicesource": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalaudiodevicesource.mmp"),
    "logicalaudiogaincontrol": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalaudiogaincontrol.mmp"),
    "logicalaudiostream": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalaudiostream.mmp"),
    "logicalbuffersink": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalbuffersink.mmp"),
    "logicalbuffersource": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/a3facl/mmpfiles/logicalbuffersource.mmp"),
    "mmrcclient": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmresourcemgmt/mmresctrl/mmpfiles/mmrcclient.mmp"),
    "mmrcserver": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmresourcemgmt/mmresctrl/mmpfiles/mmrcserver.mmp",
                       **_MMRC_MIX, **_a0("SYMBIAN_MULTIMEDIA_ENABLE_LOGGING")),
    "audiocodec": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/audiocodec.mmp",
                       # halved every gain, so DevSound's maximum reached the sound driver as -6.5 dB
                       drop=["audiocodec.cpp"], extra=["toolchain/shims/audiocodec_gainfix/audiocodec.cpp"]),
    "audiodevicesink": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/audiodevicesink.mmp"),
    "audiodevicesource": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/audiodevicesource.mmp"),
    "audiogaincontrol": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/audiogaincontrol.mmp"),
    "audiostream": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/audiostream.mmp"),
    "buffersink": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/buffersink.mmp"),
    "buffersource": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/buffersource.mmp"),
    "tonehwdevice": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmhais/refacladapt/mmpfiles/tonehwdevice.mmp",
                         drop=["tonehwdevice.cpp"], extra=["toolchain/shims/tonehwdevice_board/tonehwdevice.cpp",
                                                           "toolchain/shims/tonehwdevice_board/nokiatoneseq.cpp",
                                                           # U5: .rng ringing tones -- the release's Smart Messaging parser
                                                           "toolchain/shims/tonehwdevice_board/ringbcconverter.cpp"],
                         flags=["-I", os.path.join(_resolve_src(_RINGBC), "inc"), "-I", os.path.join(_resolve_src(_RINGBC), "src")]),
    # Q0 (see _MIXQ0 above): the userland mixer behind the adapter's RSoundSc; exports (mdasoundadapter.def) unchanged
    "mdasoundadapter": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/mmdevicefw/mdf/mmpfiles/audio/mdasoundadapter.mmp",
                            **_MDASND_MIX, **_a0("SYMBIAN_SOUNDADAPTER_DEBUG", "PHMIX_TRACE")),
    "mmfswcodecwrapper": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/devsound/devsoundrefplugin/mmpfiles/swcodecwrapper/mmfswcodecwrapper.mmp",
                              **_a0("_SCW_DEBUG")),
    "mmfswaudiodevice": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/devsound/devsoundrefplugin/mmpfiles/swcodecwrapper/mmfswaudiodevice.mmp"),
    "mmfaudiohwdevices": dict(mmp="oss.FCL.sf.adapt.NokiaMMAudioReference/devsound/devsoundrefplugin/mmpfiles/plugin/mmfAudioHwDevices.mmp"),
    # ships) + its custom-interface/routing deps; the release's own stubs where the real part stayed closed
    "mmfaudiocontroller": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/wavplaycontrollerplugin/group/MmfAudioController.mmp"),
    # (board delta: the file source stays primed after the tone data is read -- CMMFFile::SourceStopL deleted a
    # by-name source's file and Prime's DRM check then left KErrNotReady)
    "mmfaudiotonecontroller": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiotonecontrollerplugin/group/mmfaudiotonecontroller.mmp",
                                   drop=["mmfaudiotonecontroller.cpp"],
                                   extra=["toolchain/shims/tonecontroller_board/mmfaudiotonecontroller.cpp"],
                                   flags=["-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiotonecontrollerplugin/src")]),
    "recrt": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiotonecontrollerplugin/ringtonerecognizer/group/recrt.mmp"),
    "custominterfacebuilder": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmextfw/custominterfaceutility/CustomInterfaceBuilder/Group/CustomInterfaceBuilder.mmp"),
    "messagehandlerfactory": dict(mmp="oss.FCL.sf.adapt.stubs/audiostubs/devsoundextensions_stubs/audioenhancementfactorystubs/MessageHandlerFactory_stub/group/MessageHandlerFactory_stub.mmp"),
    "configurationcomponentsfactory": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/configurationcomponentsfactory/group/ConfigurationComponentsFactory.mmp"),
    "audiooutputcontrolutility": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/audiooutputcontrolutility/AudioOutputControlUtilityBase/group/AudioOutputControlUtility.mmp"),
    "audiooutputcontrolutilityproxy": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/audiooutputcontrolutility/AudioOutputControlUtilityProxy/Group/AudioOutputControlUtilityProxy.mmp"),
    # the MMF's standard plug-ins every controller is handed: the file/descriptor source+sink, the DevSound audio
    # output/input, the format plug-ins ("All format support comes from Format Plugins"), the linear codecs
    "mmfformatbaseclasses": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/plugin_common/MMFFormatBaseClasses.mmp"),
    "mmfstdsourceandsinkplugin": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/plugin_common/MmfStdSourceAndSinkPlugin.mmp"),
    "mmfaudiooutput": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/plugin_common/mmfaudiooutput.mmp"),
    "mmfaudioinput": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/plugin_common/mmfaudioinput.mmp"),
    "mmfwavformat": dict(mmp="oss.FCL.sf.os.mmaudio/mmplugins/mmfwplugins/MMPFiles/Plugin/MmfWAVFormat.mmp"),
    "audiocodecs": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/plugin_common/MMFLinearAudioCodecs.mmp"),
    "playtest": dict(mmp=os.path.join(OS_ROOT, "src/playtest/playtest.mmp")),   # OURS (U4): plays a file, audio test
    # OURS (audio A0/Q0): two concurrent clients -- CMdaAudioOutputStream 440 Hz + CMdaAudioPlayerUtility 880 Hz WAV
    # OURS (Applications grid, first open): brings the already-started launcher forward once at boot so WSERV rasterises its icons
    "phemenuwarm": dict(mmp=os.path.join(OS_ROOT, "src/phemenuwarm/phemenuwarm.mmp")),
    # SoP64: installs the image's 32-bit payload (z:\sop64) to C: at boot, until a 32-bit SIS install exists
    "phesop64inst": dict(mmp=os.path.join(OS_ROOT, "src/phesop64inst/phesop64inst.mmp")),
    "phebtboot": dict(mmp=os.path.join(OS_ROOT, "src/phebtboot/phebtboot.mmp"), arm_only=True),   # Bluetooth power at boot from the stored setting (noncriticalcmdlist_hw.rss)
    "pheshellsel": dict(mmp=os.path.join(OS_ROOT, "src/pheshellsel/pheshellsel.mmp")),   # UI shell selector at boot (S^3 / S^4, dev menu key 1/6)
    # zsh 5.9.2 on the P.I.P.S. libc (os/src/phezsh/README.md): zsh.exe; no fork, externals via posix_spawn
    "phezsh": dict(mmp=os.path.join(OS_ROOT, "src/phezsh/phezsh.mmp"), rom="zsh.exe", defs=["__SOFTFP="], cdriver=True),
    # sh.exe for scripts and programs that ask for it: starts zsh in its sh emulation
    "phezsh_sh": dict(mmp=os.path.join(OS_ROOT, "src/phezsh/sh.mmp"), rom="sh.exe", defs=["__SOFTFP="], cdriver=True),
    # OURS: ps + kill (src/pheproc): processes by kernel id; zsh's kill builtin shares phekill.cpp
    "pheproc_ps": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/ps.mmp"), rom="ps.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_kill": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/kill.mmp"), rom="kill.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_uname": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/uname.mmp"), rom="uname.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_hostname": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/hostname.mmp"), rom="hostname.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_clear": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/clear.mmp"), rom="clear.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_printenv": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/printenv.mmp"), rom="printenv.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_df": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/df.mmp"), rom="df.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_free": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/free.mmp"), rom="free.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_uptime": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/uptime.mmp"), rom="uptime.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_settime": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/settime.mmp"), rom="settime.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_phedevkey": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/phedevkey.mmp"), rom="phedevkey.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_reboot": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/reboot.mmp"), rom="reboot.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_base64": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/base64.mmp"), rom="base64.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_hexdump": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/hexdump.mmp"), rom="hexdump.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_stat": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/stat.mmp"), rom="stat.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_more": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/more.mmp"), rom="more.exe", defs=["__SOFTFP="], cdriver=True),
    # termios for ported programs on a phetty terminal (raw mode through phestdio) + its key tester
    "phetermios": dict(mmp=os.path.join(OS_ROOT, "src/phetermios/phetermios.mmp"), defs=["__SOFTFP="], cdriver=True),
    "phetermios_keytest": dict(mmp=os.path.join(OS_ROOT, "src/phetermios/keytest.mmp"), rom="keytest.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_gzip": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/gzip.mmp"), rom="gzip.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_gunzip": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/gunzip.mmp"), rom="gunzip.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_zcat": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/zcat.mmp"), rom="zcat.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_unzip": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/unzip.mmp"), rom="unzip.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_nc": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/nc.mmp"), rom="nc.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_pgrep": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/pgrep.mmp"), rom="pgrep.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_pkill": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/pkill.mmp"), rom="pkill.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_killall": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/killall.mmp"), rom="killall.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_diff": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/diff.mmp"), rom="diff.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_less": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/less.mmp"), rom="less.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_file": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/file.mmp"), rom="file.exe", defs=["__SOFTFP="], cdriver=True),
    "pheawk": dict(mmp=os.path.join(OS_ROOT, "src/pheawk/pheawk.mmp"), rom="awk.exe", defs=["__SOFTFP="], cdriver=True),
    "phevim": dict(mmp=os.path.join(OS_ROOT, "src/phevim/phevim.mmp"), rom="vim.exe", defs=["__SOFTFP="], cdriver=True,
                   rom_data=["resource" + chr(92) + "vim" + chr(92) + "defaults.vim=" + os.path.join(OS_ROOT, "src/phevim/vim/runtime/defaults.vim")]),
    "phevim_vi": dict(mmp=os.path.join(OS_ROOT, "src/phevim/vi.mmp"), rom="vi.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_top": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/top.mmp"), rom="top.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_mount": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/mount.mmp"), rom="mount.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_telnet": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/telnet.mmp"), rom="telnet.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_ping": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/ping.mmp"), rom="ping.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_ifconfig": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/ifconfig.mmp"), rom="ifconfig.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_dmesg": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/dmesg.mmp"), rom="dmesg.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_nproc": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/nproc.mmp"), rom="nproc.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_wget": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/wget.mmp"), rom="wget.exe", defs=["__SOFTFP="], cdriver=True),
    "pheproc_nslookup": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/nslookup.mmp"), rom="nslookup.exe", defs=["__SOFTFP="], cdriver=True),
    # ssh = the dropbear client (MIT, unmodified; os/src/phedropbear/README.md) with its bundled libtomcrypt/libtommath
    "phedbtm": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/phedbtm.mmp"), defs=["__SOFTFP="], cdriver=True,
                    flags=["-U__linux__", "-include", os.path.join(OS_ROOT, "src/phedropbear/port/phe_dropbear.h")]),
    "phedbtc": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/phedbtc.mmp"), defs=["__SOFTFP="], cdriver=True,
                    flags=["-U__linux__", "-include", os.path.join(OS_ROOT, "src/phedropbear/port/phe_dropbear.h")]),
    "phedbpq": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/phedbpq.mmp"), defs=["__SOFTFP="], cdriver=True,
                    flags=["-U__linux__", "-U__x86_64__", "-include",
                           os.path.join(OS_ROOT, "src/phedropbear/port/phe_dropbear.h")]),
    "phedropbear": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/ssh.mmp"), rom="ssh.exe", defs=["__SOFTFP="], cdriver=True,
                        flags=["-U__linux__", "-include",
                               os.path.join(OS_ROOT, "src/phedropbear/port/phe_dropbear.h")]),
    "phedropbear_scp": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/scp.mmp"), rom="scp.exe", defs=["__SOFTFP="], cdriver=True,
                            flags=["-U__linux__", "-include",
                                   os.path.join(OS_ROOT, "src/phedropbear/port/phe_scp.h")]),
    # the server side: one process per connection, key logins only; off until something starts it (phesvc on an image without a screen)
    "phedropbear_sshd": dict(mmp=os.path.join(OS_ROOT, "src/phedropbear/sshd.mmp"), rom="sshd.exe", defs=["__SOFTFP="], cdriver=True, package_only=True,
                             flags=["-U__linux__", "-include",
                                    os.path.join(OS_ROOT, "src/phedropbear/port/phe_sshd.h")]),
    # the SFTP server the SSH server starts (OpenSSH, ISC/BSD, unmodified; os/src/phesftp/README.md), on the command line tools' layer
    "phesftp": dict(mmp=os.path.join(OS_ROOT, "src/phesftp/sftp-server.mmp"), rom="sftp-server.exe", defs=["__SOFTFP="], cdriver=True, package_only=True,
                    flags=["-U__linux__", "-include", os.path.join(OS_ROOT, "src/phesftp/port/phe_sftp.h")]),
    "pheproc_ssmreset": dict(mmp=os.path.join(OS_ROOT, "src/pheproc/phessmreset.mmp"), rom="phessmreset.exe"),   # reboot's starter call (not on golden: no SSM)
    # sbase (suckless, MIT) for zsh: ls, cat, grep ... one exe per tool (os/src/phesbase/README.md); the shared code +
    # the POSIX 2008 shim (port/phe_sbase.h, force-included: sbase/ stays upstream) = phesbase.lib
    "phesbase": dict(mmp=os.path.join(OS_ROOT, "src/phesbase/phesbase.mmp"), defs=["__SOFTFP="], cdriver=True,
                     flags=["-include", os.path.join(OS_ROOT, "src/phesbase/port/phe_sbase.h")]),
    **{"phesb_" + _t: dict(mmp=os.path.join(OS_ROOT, f"src/phesbase/tools/{_t}.mmp"), rom=f"{_t}.exe",
                           defs=["__SOFTFP="], cdriver=True,
                           flags=["-include", os.path.join(OS_ROOT, "src/phesbase/port/phe_sbase.h")])
       for _t in SBASE_TOOLS},
    "mixtest": dict(mmp=os.path.join(OS_ROOT, "src/mixtest/mixtest.mmp"), test=True),
    # OURS (audio V0): volume keys -> master volume (P&S KPhAudioMasterVolume, applied by the mixer on the real channel)
    "phvolume": dict(mmp=os.path.join(OS_ROOT, "src/phvolume/phvolume.mmp")),
    # the C++ runtime (cxx17test) and the browser engine (jsc, phwebtest, phebrctl): the cxxrt and wpewebkit-symbian repositories (layers)
    # --- MP3 (audio.md "Codec policy"): the S60 MP3 controller (advanced audio controller family) -> DevSound " MP3"
    # -> OUR MP3 HW device -> the release's Aricent MP3 plug-in -> OUR decoder library (minimp3, CC0)
    "mp3audioplaycontrollerplugin": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/mp3audioplaycontroller/Group/MP3AudioPlayControllerPlugin.mmp",
                                         drop=["mp3audioplaycontrollerswdecoder.cpp"],   # mp3play_fix: the end of a file is played
                                         extra=["toolchain/shims/mp3play_fix/MP3AudioPlayControllerSwDecoder.cpp"]),
    "mp3audioplaycontrollerrecognizer": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/mp3audioplaycontroller/Group/MP3AudioPlayControllerRecognizer.mmp"),
    "advancedaudiocontroller": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/AdvancedAudioController/Group/AdvancedAudioController.mmp",
                                    x32_flags=["-Dabs(x)=__builtin_abs(x)"]),   # RVCT inlined abs()
    "mp3audiocontrollerutility": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/AdvancedAudioControllerUtility/Group/MP3AudioControllerUtility.mmp"),
    "devsoundaudiooutput": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/DevSoundAudioOutput/Group/DevSoundAudioOutput.mmp"),
    "fileaudiooutput": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/FileAudioOutput/Group/FileAudioOutput.mmp"),
    "datasourceadapter": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/DataSourceAdapter/Group/DataSourceAdapter.mmp"),
    "mmdatasourcefactory": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/MultimediaDataSource/DataSourceFactory/group/MultimediaDataSourceFactory.mmp"),
    "streamcontrolcustomcommands": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/StreamControlCustomCommands/group/StreamControlCustomCommands.mmp"),
    # RealAudio metadata needs Helix (not in the release): the mmp's own "RA off" variant (MetaDataParserRADummy)
    "metadatautility": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/metadatautility/Group/MetaDataUtility.mmp",
                            defs=["__METADATA_UTILITY_DISABLE_RA_SUPPORT"], drop=["MetaDataParserRA.cpp"],
                            extra=["baseline/symbian-2010/oss.FCL.sf.mw.mmmw/mmserv/metadatautility/Src/MetaDataParserRADummy.cpp"]),
    "3gpmp4lib": dict(mmp="oss.FCL.sf.os.mm/mmplugins/lib3gp/impl/group/3gpmp4lib.mmp"),
    "cachesource": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/CacheSource/group/CacheSource.mmp"),
    "datasourceconfigintfc": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/DataSourceConfigIntfc/group/DataSourceConfigIntfc.mmp"),
    "databuffersource": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/DataBufferSource/group/DataBufferSource.mmp"),
    "descriptordatasource": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/DescriptorSource/group/DescriptorDataSource.mmp"),
    "filesource": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/enhancedmediaclient/Plugins/FileSource/group/FileSource.mmp"),
    # the release ships FrameTable (seek tables) as a stub, installed under the real name
    # the frame table = OURS (seeking + position events for the advanced audio controller): src/frametable, built
    # under the release stub's mmp (its target, UIDs and .def)
    "frametable": dict(mmp="oss.FCL.sf.os.mmaudio/frametable_stub/group/frametable_stub.mmp", rom="frametable.dll",
                       drop=["frametable_stub.cpp"], extra=["src/frametable/frametable.cpp"]),
    # the release mmp's MACRO LOGLEVEL_LOW prints two lines per decoded buffer; each print takes the kernel's debug-output
    # path, and an app waiting on its MP3 controller thread missed a view switch (ViewSrv 14): built without logging.
    # src/phorepoc/mp3codec = the release codec + the controller's software-codec frame-table protocol (the release one
    # ignored its configuration, so no seek forward ever completed: the app's SetPosition call never returned)
    "arimp3decmmfcodec": dict(mmp="oss.FCL.sf.adapt.codecs.aricent/mp3_dec/arimp3decmmfcodec/group/arimp3decmmfcodec.mmp",
                              drop=["arimp3decmmfcodec.cpp"], extra=["src/phorepoc/mp3codec/arimp3decmmfcodec.cpp"],
                              libs=["frametable.lib"], flags=["-ULOGLEVEL_LOW", "-DLOGLEVEL_NONE"]),
    "arimp3decwrapper": dict(mmp=os.path.join(OS_ROOT, "src/codecs/arimp3decwrapper/group/arimp3decwrapper.mmp")),   # OURS (minimp3)
    "mp3hwdevice": dict(mmp=os.path.join(OS_ROOT, "src/codecs/mp3hwdevice/group/mp3hwdevice.mmp")),   # OURS
    # --- AMR (audio.md "Codec policy"): Voice Recorder writes .amr, .amr files play. The S60 AMR controllers with their software
    # codec classes (as the MP3 one: DevSound carries PCM) -> the release's Aricent AMR plug-ins -> OUR libraries (opencore-amr,
    # Apache 2.0). amrrecord_fix: the bit rate and the silence detection flag reach the encoder
    "amraudiocontrollerutility": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/AdvancedAudioControllerUtility/Group/AMRAudioControllerUtility.mmp"),
    "devsoundaudioinput": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/DevSoundAudioInput/Group/DevSoundAudioInput.mmp"),
    "amraudiorecordcontrollerplugin": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/amraudiorecordcontroller/Group/AMRAudioRecordControllerPlugin.mmp",
                                           drop=["amraudiorecordcontrollerswencoder.cpp"],
                                           extra=["toolchain/shims/amrrecord_fix/AMRAudioRecordControllerSwEncoder.cpp"]),
    "amraudioplaycontrollerplugin": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/amraudioplaycontroller/Group/AMRAudioPlayControllerPlugin.mmp",
                                         drop=["amraudioplaycontrollerswdecoder.cpp"],   # amrplay_fix: the end of a clip is played
                                         extra=["toolchain/shims/amrplay_fix/AMRAudioPlayControllerSwDecoder.cpp"]),
    "ariamrnbencmmfcodec": dict(mmp="oss.FCL.sf.adapt.codecs.aricent/amrnb_enc/ariamrnbencmmfcodec/group/ariamrnbencmmfcodec.mmp", flags=["-ULOGLEVEL_LOW", "-DLOGLEVEL_NONE"]),
    "ariamrnbdecmmfcodec": dict(mmp="oss.FCL.sf.adapt.codecs.aricent/amrnb_dec/ariamrnbdecmmfcodec/group/ariamrnbdecmmfcodec.mmp", flags=["-ULOGLEVEL_LOW", "-DLOGLEVEL_NONE"]),
    "ariamrnbencwrapper": dict(mmp=os.path.join(OS_ROOT, "src/codecs/ariamrnbencwrapper/group/ariamrnbencwrapper.mmp"), flags=["-Dshr=amr_shr"]),   # OURS (opencore-amr); shr: an operator of the x86 assembler
    "ariamrnbdecwrapper": dict(mmp=os.path.join(OS_ROOT, "src/codecs/ariamrnbdecwrapper/group/ariamrnbdecwrapper.mmp"), flags=["-Dshr=amr_shr"]),   # OURS (opencore-amr); shr: an operator of the x86 assembler
    "starterclient": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatereferenceplugins/clayer/group/starterclient.mmp"),   # <- clkdatetimeview
    # ssmuiproviderdll.dll) -- the implib mmp registered here before built an image with NO exports (0/31 real):
    # every CSsmUiSpecific call (SysAp's starter client, SSM, the policies) was an unimpl stub
    "ssmuiproviderdll": dict(mmp="oss.FCL.sf.os.devicesrv/sysstatemgmt/sysuiprovider/group/sysuiprovider.mmp", rom="ssmuiproviderdll.dll",
                             **{"def": "oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatereferenceplugins/custcmd/eabi/ssmuiproviderdllu.def"}),   # <- starterclient;
    "featdiscovery": dict(mmp="oss.FCL.sf.os.persistentdata/featuremgmt/featuremgr/group/featdiscovery.mmp"),   # <- clkdatetimeview
    "clockecomlistener": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockengines/utilities/clockecomlistener/group/clockecomlistener.mmp"),   # <- clkdatetimeview;
    "mediafilelist": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/MediaFileList/group/MediaFileList.mmp",   # <- clkdatetimeview
                          # without the entry "Download tones", which led to a shop that has closed
                          drop=["mediafiledialogstate.cpp"], extra=["toolchain/shims/mediafilelist_fix/mediafiledialogstate.cpp"]),
    "peninputclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/peninputarc/src/peninputclient/peninputclient.mmp"),   # <- mediafilelist;
    # OURS: the media fetch plug-in for sounds (the list of the profile settings); the published source has the one for pictures and films
    "phemusicfetch": dict(mmp=os.path.join(OS_ROOT, "src/phemusicfetch/phemusicfetch.mmp")),
    "mgfetch": dict(mmp="oss.FCL.sf.mw.metadatasrv/mediamanagementutilities/mediafetch/group/mediafetch.mmp"),   # <- clockapp
    "psmclient": dict(mmp="oss.FCL.sf.os.devicesrv/psmservices/psmserver/group/psmclient.mmp"),
    "psmserver": dict(mmp="oss.FCL.sf.os.devicesrv/psmservices/psmserver/group/psmserver.mmp"),   # <- clockapp
    # the real IAD client, not the 2010 stub: the stub's CIAUpdate::NewL leaves and its CheckUpdates never calls the observer back,
    # so an app that checks for updates and waits (PyS60's script shell) waits forever; the real one completes CheckUpdatesComplete
    # with the error when the IAD app is not there
    "iaupdateapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/iaupdate/IAD/api/group/iaupdateapi.mmp"),   # <- clockapp
    "iaupdatetools": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/iaupdate/IAD/tools/group/iaupdatetools.mmp"),   # <- iaupdateapi
    "thumbnailmanager": dict(mmp="oss.FCL.sf.mw.imghandling/imagehandlingutilities/thumbnailmanager/thumbnailclient/group/thumbnailmanager.mmp", flags=OST_OFF),   # <- clockapp
    # the pages of a message show a photo upright
    "ihl": dict(mmp="oss.FCL.sf.mw.imghandling/imagehandlinglib/Group/IHL.mmp",   # <- thumbnailserver
                drop=["CIHLFileImage.cpp"], extra=["toolchain/shims/ihl_fix/CIHLFileImage.cpp", "toolchain/shims/picture_turn/pictureturn.cpp"],
                incs_first=["toolchain/shims/ihl_fix", "toolchain/shims/picture_turn"], arm_incs_first=True),
    "iclextjpegapi": dict(mmp="oss.FCL.sf.os.mmimaging/imagingextensions/imageadaptationextensions/iclextjpegapi/group/IclExtJpegApi.mmp"),   # <- ihl
    "jpegimageframeplugin": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/JPEGImageFramePlugin.mmp"),   # <- iclextjpegapi
    "jpegexifplugin": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/group/JPEGExifPlugin.mmp"),   # <- jpegimageframeplugin
    "imagetransform": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/ImageTransform/MmpFiles/ImageTransform.mmp"),   # <- jpegexifplugin
    "etel3rdparty": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyutils/etel3rdpartyapi/Group/Etel3rdParty.mmp"),   # <- thumbnailserver
    # the thumbnail server (CThumbnailManagerImpl connects at construction: Clock exited -1)
    "thumbnailserver": dict(mmp="oss.FCL.sf.mw.imghandling/imagehandlingutilities/thumbnailmanager/thumbnailserver/group/thumbnailserver.mmp", flags=OST_OFF,
                         stack=0x20000,		# phevidthumb decodes a video picture in this thread: as much as the player's thread has
                         drop=["thumbnailserver.cpp"], extra=["toolchain/shims/thumbnailserver_board/thumbnailserver.cpp"]),
    # the server resolves an ECOM provider per MIME type; without one every request leaves KErrNotSupported (Photos: placeholder icons)
    "thumbnailimageprovider": dict(mmp="oss.FCL.sf.mw.imghandling/imagehandlingutilities/thumbnailmanager/plugins/image/group/thumbnailimageprovider.mmp", flags=OST_OFF,
                                   # pictures are turned as their camera noted it (the header, with more members, is a copy as well)
                                   drop=["thumbnailimagedecoder.cpp"], extra=["toolchain/shims/thumbnailserver_board/thumbnailimagedecoder.cpp",
                                                                              "toolchain/shims/picture_turn/pictureturn.cpp"],
                                   incs_first=["toolchain/shims/thumbnailserver_board", "toolchain/shims/picture_turn"], arm_incs_first=True),
    # OURS: the same for videos (H.264 and MPEG-4 in MP4 and 3GP, through any DevVideo decoder: on a PC the codec pack's)
    "phevidthumb": dict(mmp=os.path.join(OS_ROOT, "src/phevidthumb/phevidthumb.mmp"),
                        extra=["toolchain/shims/picture_turn/pictureturn.cpp"],
                        flags=["-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.mw.imghandling/imagehandlingutilities/thumbnailmanager/inc"),
                               "-I", os.path.join(OS_ROOT, "toolchain/shims/picture_turn")]),
    "filemanagerview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/FileManagerView.mmp"),   # <- filemanager
    "filemanagerengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/FileManagerEngine.mmp"),   # <- filemanagerview
    "gflm": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/GFLM.mmp"),   # <- filemanagerengine
    "directorylocalizer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uiutils/Localizer/group/DirectoryLocalizer.mmp"),   # <- gflm;
    "irobex": dict(mmp="oss.FCL.sf.mw.remoteconn/obex/obexprotocol/obex/group/irobex.mmp"),   # <- filemanagerengine;
    "irda": dict(mmp="oss.FCL.sf.os.bt/irda/irdastack/group/IRDA.MMP"),   # <- irobex
    "filemanagerbkupengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filemanager/group/filemanagerbkupengine.mmp"),   # <- filemanagerengine
    "sbeclient": dict(mmp="oss.FCL.sf.mw.remoteconn/backupandrestore/backupengine/group/sbeclient.mmp"),   # <- filemanagerbkupengine
    # the secure backup engine (server "!ABServer" + "!SBEServer"): abclient.dll's Connect starts "sbengine" when its server
    # is missing; without it every active-backup client (nsmlsosserver's CNSmlSOSBackup -> RSyncMLSession::OpenL) fails
    # with KErrNotFound (OTA trigger b5150). The no-Java build (no Java registry here), shipped under abclient's name.
    "sbencrypt": dict(mmp="oss.FCL.sf.mw.remoteconn/backupandrestore/backupengine/group/sbencrypt.mmp"),
    # (sbengine.mmp + SBENGINE_EXCLUDE_JAVA = sbenginenojava.mmp, whose sblog.cpp is not in the release)
    "sbengine": dict(mmp="oss.FCL.sf.mw.remoteconn/backupandrestore/backupengine/group/sbengine.mmp",
                     defs=["SBENGINE_EXCLUDE_JAVA"]),
    "rsfwmountman": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/mountmanager/group/rsfwmountman.mmp"),   # <- filemanagerengine
    "rsfwmountstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/mountstore/group/rsfwmountstore.mmp"),   # <- rsfwmountman
    "rsfwmountutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/mountmanager/group/rsfwmountutils.mmp"),   # <- rsfwmountman
    "rsfwcontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/remotefileengine/group/rsfwcontrol.mmp"),   # <- rsfwmountman
    # --- RSFW, the Remote Storage Framework (EPL): a remote share as a drive letter. eremotefs.fsy (the file-system plug-in)
    # -> rsfwsession -> remotefe.exe (the remote file engine: cache, state machines) -> an access-protocol ECOM plug-in
    # (rsfwdavaccess = WebDAV over the HTTP framework; a later SMB plug-in goes beside it). rsfwbootmounter.exe adds the fsy and
    # mounts the drives configured in CenRep 101F9775. rsfwgsplugin is the remote-drive settings view File Manager loads (ECOM 101f9777).
    # Not built: rsfwmountconfbc (a BIO message control for the remote-drive configuration message: needs the Messaging BIO stack).
    "rsfwsession": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/remotefileengine/group/rsfwsession.mmp"),
    "rsfwconfig": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/mountstore/group/rsfwconfig.mmp"),
    "rsfwcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/remotefileengine/group/rsfwcommon.mmp"),
    "rsfwnotplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/rsfwnotifierplugins/group/rsfwnotplugin.mmp"),
    "remotefe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/remotefileengine/group/remotefe.mmp"),
    "eremotefs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/remotefilesystemplugin/group/eremotefs.mmp", rom="eremotefs.fsy"),
    "rsfwdavaccess": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/webdavaccessplugin/group/rsfwdavaccess.mmp"),
    "rsfwgsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotestorage/remotestoragefw/gsplugin/group/rsfwgsplugin.mmp"),   # the remote-drive settings view File Manager loads (ECOM 101f9777)
    "memstatepopup": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filesystemuis/memstatepopup/group/MemStatePopup.mmp"),   # <- filemanagerview
    "memscanserv": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filesystemuis/memscaneng/group/memscanserv.mmp", rom="memscanserv.exe"),   # File Manager > Details of a drive: how much each kind of file takes (memscanclient starts it by name)
    "memscanclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/filesystemuis/memscaneng/group/memscanclient.mmp"),   # <- memstatepopup
    "drmuihandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DRMUiHandling.mmp"),   # <- filemanagerview
    "commondialogs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/commonuis/CommonDialogs/group/CommonDialogs.mmp",
                          rsc_incs=["toolchain/shims/texts_fix"]),   # "C:: Device memory"; <- filemanager;
    "aknmemorycardui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/memorycardui/group/AknMemoryCardUi.mmp"),   # <- commondialogs;
    "phonebook2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Phonebook2.mmp"),   # the root
    "logs": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/logsui/group/Logs.mmp", rsc_incs=["toolchain/shims/texts_fix"]),   # the root
    "vpbkeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkEng.mmp"),   # Phonebook2.mmp
    "vpbkengutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkEngUtils.mmp"),   # vpbkeng
    "pbk2uicontrols": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2UIControls.mmp",
                           flags=UNRELEASED_INC + ["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.app.commonemail/email_plat/email_client_api/inc")]),   # mailbox check: the Email client API (inline ECOM factory; no mail plug-in here)   # Phonebook2.mmp
    # OURS: null VoIP profile registry -- toolchain/shims/rcse_null. (The real engine is RCL_3 sf.app.iptelephony/richcallsettingsengine/rcse2: it
    # builds 56/56, but needs sipprofilecli, its two CenRep files in the ROM and the settings DB: docs/stub-audit.md, reason R10)
    "rcse": dict(mmp=os.path.join(OS_ROOT, "toolchain/shims/rcse_null/rcse_null.mmp"),
                 **{"def": os.path.join(OS_ROOT, "toolchain/shims/rcse_null/rcseu.def")}),   # pbk2uicontrols
    "aknjapanesereading": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uiutils/AknJapaneseReading/group/AknJapaneseReading.mmp"),   # pbk2uicontrols
    "drmparsers": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DrmParsers.mmp"),   # pbk2uicontrols
    "dcfrep": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/DcfRep.mmp"),   # drmparsers
    "pbk2presentation": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2Presentation.mmp",
                            # the photo of a contact is turned as its camera noted it
                            flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/picture_turn")], drop=["CPbk2ImageReader.cpp"],
                            extra=["toolchain/shims/pbk2presentation_fix/CPbk2ImageReader.cpp", "toolchain/shims/picture_turn/pictureturn.cpp"]),   # pbk2uicontrols
    "psserverclientapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/PcsServerClientAPI/group/PsServerClientAPI.mmp"),   # pbk2presentation
    "pcsutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/PcsUtils/group/PcsUtils.mmp"),   # psserverclientapi
    "bsclient": dict(mmp="oss.FCL.sf.mw.imsrv/brandingserver/group/bsclient.mmp"),   # pbk2presentation
    "bsserver": dict(mmp="oss.FCL.sf.mw.imsrv/brandingserver/group/bsserver.mmp"),   # started by bsclient (CBSFactory::NewL <- contact presence)
    "pbk2uiext": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2UIExtensionManager.mmp"),   # pbk2uicontrols
    "pbk2commonui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2CommonUI.mmp", flags=UNRELEASED_INC),   # pbk2uiext
    "pbk2commands": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2Commands.mmp"),   # Phonebook2.mmp
    # Phonebook2 run-time set: the store plug-in, UI policy + extensions, the predictive-search server
    # Phonebook 2 KERN-EXEC 3 at every switch-off)
    "vpbkcntmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkCntModel.mmp",
                         drop=["cfilteredcontactview.cpp", "cfilteredgroupview.cpp"],
                         extra=["toolchain/shims/vpbkcntmodel_board/CFilteredContactView.cpp",
                                "toolchain/shims/vpbkcntmodel_board/CFilteredGroupView.cpp"]),
    # contacts on the SIM card: the store (a plug-in of the engine), the server that holds them, their commands in Contacts, and the reader of the card
    "vpbkprofile": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkProfile.mmp"),
    "vpbksimstorecommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkSimStoreCommon.mmp"),
    "vpbksimstoreimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkSimStoreImpl.mmp"),
    "vpbksimstoreservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkSimStoreService.mmp"),
    "vpbksimserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkSimServer.mmp"),
    "vpbksimstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkSimStore.mmp"),
    "pbk2usimui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2USimExtension.mmp"),
    "pbk2usimthinui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2USimThinExtension.mmp"),
    "phbksyncsvr": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/pimprotocols/phonebooksync/group/phbksyncsvr.mmp"),
    "phbksyncsvrexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/pimprotocols/phonebooksync/group/phbksyncsvrexe.mmp"),
    "phbksyncplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/pimprotocols/phonebooksync/group/phbksyncplugin.mmp"),
    "vpbkvcardeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/VirtualPhonebook/group/VPbkVCardEng.mmp"),
    "pbk2uipolicy": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2UIPolicy.mmp"),
    "pbk2exnameslistplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2NamesListExtension.mmp"),
    "pbk2cmdext": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2CommandsExtension.mmp"),
    "pbk2commonutility": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2CommonUtility.mmp"),
    "pbk2uiservices": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2UIServices.mmp"),
    "pbk2groupui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2GroupExtension.mmp"),
    "pbk2mmcui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2MMCExtension.mmp"),
    "pbk2migrationsupport": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2MigrationSupport.mmp"),
    "xspviewservices": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/xSPViewServices.mmp"),
    "pbk2serverapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/Pbk2ServerApp.mmp"),
    "pcsserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/PcsServer/group/PcsServer.mmp"),
    "pcsalgorithm1": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/PcsAlgorithm/Algorithm1/group/PcsAlgorithm1.mmp"),
    "pcsalgorithm2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/PcsAlgorithm/Algorithm2/group/PcsAlgorithm2.mmp"),
    # what the search server searches: the contacts (without it the search field of Contacts finds nothing)
    "pscontactdatastore": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/predictivesearch/adapters/contacts/group/pscontactdatastore.mmp"),
    # Contacts' order by the rules of the language, and the matching of name parts
    "cntsortplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/CntSortPlugin/group/CntSortPlugin.mmp"),
    "cntfindplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/CntFindPlugin/group/CntFindPlugin.mmp"),
    # business cards (vCard): reading them into Contacts and writing them
    "cntvcard": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookengines/contactsmodel/cntvcard/CNTVCARD.MMP"),
    "ccappcommlauncherplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccacommlauncherplugin/group/ccappcommlauncherplugin.mmp"),
    "ccappdetailsviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccadetailsviewplugin/group/ccappdetailsviewplugin.mmp"),   # the root
    "ccacontactorservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccacontactorservice/group/ccacontactorservice.mmp"),   # the root
    "ccappmycardplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccamycardplugin/group/ccappmycardplugin.mmp"),   # the root
    "ccaapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccapp/group/ccaapp.mmp"),   # the root
    "cmsserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/ccservices/cmsservices/cmsengine/Server/group/cmsserver.mmp", flags=UNRELEASED_INC),   # the root
    "speeddial": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Speeddial/group/SpeedDial.mmp"),   # the root
    "speeddialgsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Speeddial/speeddialgsplugin/group/speeddialgsplugin.mmp"),   # the root
    "cmsclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/ccservices/cmsservices/cmsengine/Client/group/cmsclient.mmp"),   # <- ccaapp.mmp
    "ccapputil": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/ccapplication/ccapp/ccapputil/group/ccapputil.mmp",
                      # the photo on the contact card is turned as its camera noted it
                      flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/picture_turn")], drop=["ccappimagedecoding.cpp"], libs=["efsrv.lib"],
                      extra=["toolchain/shims/ccapputil_fix/ccappimagedecoding.cpp", "toolchain/shims/picture_turn/pictureturn.cpp"]),   # <- ccaapp.mmp
    "vcard": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/pimappsupport/vcardandvcal/group/VCard.MMP"),   # <- vpbkvcardeng; ALSO: oss.FCL.sf.app.organizer/pimappsupport/vcardandvcal/group/VCard.MMP
    "sortutil": dict(mmp="oss.FCL.sf.os.textandloc/textandlocutils/sortutil/group/SortUtil.mmp"),   # <- pbk2uipolicy
    # certificate bundles (.p12 / .pfx): the recogniser of the file type, so that a tap opens the certificate installer, and the
    # release's own parser. The installer asks for crpkcs12.dll, which the tls layer builds over OpenSSL (today's ciphers); that one
    # hands the bundles with RC2 to this one
    "crber": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/PKCS12/CrBer/group/crber.mmp"),
    "crpkcs12_2010": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/PKCS12/CrPkcs12/group/crpkcs12.mmp", rom="crpkcs12_2010.dll"),
    "pkcs12recognizer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/PKCS12/PKCS12Recognizer/group/PKCS12Recognizer.mmp",
                             extra=["toolchain/shims/pkcs12_header.cpp"]),
    "sortutilimpl": dict(mmp="oss.FCL.sf.os.textandloc/textandlocutils/sortutil/group/SortUtilImpl.mmp"),   # sortutil.dll loads it by name; cntsortplugin fails without it
    "pbk2rclsetting": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/remotecontactlookup/settingplugin/group/pbk2rclsetting.mmp"),   # its .rsg <- pbk2rclengine
    "pbk2rclengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/remotecontactlookup/engine/group/pbk2rclengine.mmp", flags=UNRELEASED_INC),   # <- pbk2exnameslistplugin
    "pbkview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook/group/PbkView.mmp", flags=UNRELEASED_INC),   # <- pbk2rclengine
    # aknlayout: NO mmp in the checked-out packages (needed by pbkview)
    "pbkext": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook/group/PbkExt.mmp"),   # <- pbkview
    "bcardeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook/group/BCardEng.mmp"),   # <- pbk2rclengine
    "pbk2spbcontentprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/group/pbk2spbcontentprovider.mmp"),   # <- pbk2exnameslistplugin
    "presencecacheclient2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/presencecache/presencecacheclient2/group/presencecacheclient2.mmp"),   # <- pbk2spbcontentprovider; ALSO: oss.FCL.sf.app.contacts/presencecache/presencecachesymbian/presencecacheclient2/group/presencecacheclient2.mmp
    "presencecacheutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/presencecache/presencecacheutils/group/presencecacheutils.mmp"),   # <- presencecacheclient2; ALSO: oss.FCL.sf.app.contacts/presencecache/presencecachesymbian/presencecacheutils/group/presencecacheutils.mmp
    "presencecacheserver2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/presencecache/presencecacheserver2/group/presencecacheserver2.mmp"),   # <- presencecacheclient2 (its server: without it the contact card leaves KErrNotFound)
    "contactpresence": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/ccservices/cmsservices/contactpresence/group/contactpresence.mmp"),   # <- pbk2exnameslistplugin
    "presencetrafficlights": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/ccservices/cmsservices/presencetrafficlights/group/presencetrafficlights.mmp"),   # <- contactpresence
    "bpas": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/ccservices/cmsservices/bpas/group/bpas.mmp"),   # <- presencetrafficlights
    # browserlauncher: NO mmp in the checked-out packages (needed by pbk2cmdext)
    # GCC delta (toolchain/shims/speeddial_x32): CreateIndexIconsL falls off the end of a TInt function;
    "spdctrl": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Speeddial/group/SpdCtrl.mmp",
                    flags=["-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Speeddial/VPbkControlSrc"),
                           # ControlInc/SpdiaIndexData.h quotes its .inl from ControlSrc (RVCT searched the source's dir)
                           "-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Speeddial/ControlSrc")],
                    drop=["speeddialprivate.cpp"], extra=["toolchain/shims/speeddial_x32/speeddialprivate.cpp"]),   # <- pbk2cmdext
    "vmbx": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/engines/vmbxengine/group/vmbxengine.mmp",
                 flags=["-idirafter", os.path.join(OS_ROOT, "toolchain/shims/phonecnt_inc")]),   # <- spdctrl; the RCL_3 PhoneCntFinder API (forwarders)
    "phonecntfinder": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/PhoneCntFinder/Group/phonecntfinder.mmp",
                           # its SYSTEMINCLUDEs name the package's in-tree export dirs (never populated here)
                           flags=["-idirafter", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/phonemodel/inc"),
                                  "-idirafter", os.path.join(OS_ROOT, "toolchain/shims/phonecnt_inc")]),   # <- vmbx (new RCL_3 worktree app.phone)
    "rfs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/Rfs/group/rfs.mmp"),   # <- phonecntfinder
    "logseng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/logsui/group/LogsEng.mmp"),   # Logs.mmp
    "aocctview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/logsui/group/AocCtView.mmp"),   # Logs.mmp
    "secui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/SecUi/group/SecUi.mmp"),   # aocctview; ALSO: oss.FCL.sf.mw.securitysrv/securitydialogs/S
    # the PIN / PUK / lock-code prompt: a notifier in the application server; SSM's security event observer and SecUi ask for it by UID.
    # The ECOM wrapper registers it, the DLL shows SecUi's code query. Without them a PIN-locked SIM card was never asked for its code.
    "securitynotifier": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/Securitynotifier/Group/Securitynotifier.mmp"),
    "securitynotifierwrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/securitydialogs/Securitynotifier/Group/Securitynotifierwrapper.mmp"),
    "rlocksettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/remotelock/RemotelockSettings/Group/RemoteLockSettings.mmp"),   # secui; ALSO: oss.FCL.sf.mw.securitysrv/remotelock/Remotelock
    "scpclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/terminalsecurity/SCP/SCPClient/group/SCPClient.mmp"),   # secui
    # (its scptimestamppluginlang.rsg comes from the SCP timestamp plug-in's resources)
    "scptimestampplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/terminalsecurity/SCP/SCPTimestampPlugin/group/SCPTimestampPlugin.mmp"),
    "gsecomplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSFramework/GSEcomPlugin.mmp"),   # Logs.mmp
    # securesocket) + its token provider/cache. The 2010 TLS is TLS 1.0-era; Goal U's modern-TLS ssl.dll
    "securesocket": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tls/group/SecureSocket.mmp"),
    "ssl": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tls/group/SSL.MMP"),   # the 2010 TLS; the tls layer swaps in ours (EXTEND)
    # libssl.dll (OpenSSL 0.9.8 API) with modern TLS, ssl_ph / libssl_ph (ARM) and their tests: the tls repository (a layer)
    # tlsprovider.h includes tlsprovider_log.h, which lives beside the sources (abld put the source dir on the include
    "tlsprovider": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/group/tlsprovider.mmp",
                        flags=["-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/source/tlsprovider")]),
    "tlscacheclient": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/group/tlscacheclient.mmp"),
    "tlscacheserver": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/group/tlscacheserver.mmp"),
    "tlsproviderconfig": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/group/tlsproviderconfig.mmp", rsc_only=True),   # the TLS provider's resources (.rsg inputs)
    "swtlstokentypeplugin": dict(mmp="oss.FCL.sf.os.networkingsrv/networksecurity/tlsprovider/group/swtlstokentypeplugin.mmp"),   # the software TLS token (ECOM)
    "sysap": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/SysAp/Group/SysAp.mmp", defs=UNRELEASED_FEATURES, libs=["aknskinsrv.lib"],
                  # GCC delta (a case body declaring a variable without a scope): toolchain/shims/sysap_gcc
                  drop=["sysapdefaultkeyhandler.cpp", "SysApLightsController.cpp", "SysApAppUi.cpp", "SysApShutdownImage.cpp"],
                  extra=["toolchain/shims/sysap_gcc/sysapdefaultkeyhandler.cpp", "toolchain/shims/sysap_gcc/SysApLightsController.cpp", "toolchain/shims/sysap_gcc/SysApAppUi.cpp",
                         "toolchain/shims/sysap_gcc/sysapshutdownimage_ph.cpp"],   # + the lights controller with TRACES on (backlight hunt)
                  flags=["-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/SysAp/Src")]),   # the root
    "accclient": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccClient.mmp"),   # <- SysAp.mmp
    "accpolicy": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccPolicy.mmp"),   # <- accclient
    # accmonitor.dll (UID3 0x0B1773D3): the accessory monitoring API (CAccMonitor); QuasarMX imports NewLC. The real component over accclient/accpolicy
    "accmonitor": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessorymonitor/group/accessorymonitoringapi.mmp", rtti=True),
    "accpolcom": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccPolCom.mmp", flags=["-include", os.path.join(EPOC32_ROOT, "include/publicruntimeids.hrh")]),   # <- accclient
    "accpolicydb": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryserver/group/AccPolicyDB.mmp"),   # <- accpolcom
    "usbman": dict(mmp="oss.FCL.sf.os.usb/usbmgmt/usbmgr/usbman/client/group/Usbman.mmp"),   # <- SysAp.mmp
    # + btui.iby of the RCL_3 tree
    "btengdevman": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btengdevman.mmp"),   # <- SysAp.mmp
    "btmanclient": dict(mmp="oss.FCL.sf.os.bt/bluetoothmgmt/btmgr/BTManClient/BTManClient.mmp"),   # <- btengdevman
    "btengsettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btengsettings.mmp"),   # <- SysAp.mmp
    "btengconnman": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btengconnman.mmp"),   # <- SysAp.mmp
    "btengdiscovery": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btengdiscovery.mmp"),
    "btfeatures": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/btfeatures/btfeatures.mmp"),
    "btengsrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/bteng.mmp"),
    "bttoggle": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/bttoggle.mmp"),
    "btbearer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btbearer.mmp"),
    "btrfsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btrfsplugin.mmp"),
    "btpsmplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/bteng/group/btpsmplugin.mmp"),
    "dutmode": dict(mmp="oss.FCL.sf.os.bt/bthci/bthci2/dutmode/group/dutmode.mmp"),   # <- btengsrv
    "btnotif": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/btnotif/group/BTNotif.mmp"),
    # resources only: btnotif's enterprise-IT notifier includes dcmo.rsg (the Device Control MO server's strings)
    "dcmoserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/dcmofw/dcmoserver/group/dcmoserver.mmp", rsc_only=True),
    "btnotifwrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/btnotif/ecom/BtnotifWrapper.mmp"),
    "btdevmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/btui/devmodel/group/btdevmodel.mmp"),
    "btuiplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/btui/Ecom/group/BtuiPlugin.mmp"),   # the Settings > Connectivity > Bluetooth view
    "btui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothengine/btui/group/BTUI.mmp"),
    "activitymanager": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/activitymanager/group/activitymanager.mmp"),   # <- SysAp.mmp
    "sanimctrl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/startupanimation/sanimctrl/group/sanimctrl.mmp",
                      drop=["sanimctrl.cpp"], extra=["toolchain/shims/splashscreen/sanimctrl_ph.cpp"]),   # <- SysAp.mmp
    "sanimengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/startupanimation/sanimengine/group/sanimengine.mmp"),   # <- sanimctrl
    "hwrmfmtxclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourceinterfaces/fmtransmittercontrol/group/HWRMFmTxClient.mmp"),   # <- SysAp.mmp
    "telephonyaudiorouting": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/telephonyaudiorouting/TelephonyAudioRoutingBase/group/TelephonyAudioRouting.mmp"),   # <- SysAp.mmp
    "telephonyaudioroutingsession": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/telephonyaudiorouting/Session/Group/TelephonyAudioRoutingSession.mmp"),   # <- telephonyaudiorouting
    # telephony T1: the audio routing SERVER (+ its manager session / manager): the Phone engine's audio data needs it to
    # construct; phetelaudio (OURS) hosts it with an accept-all policy until the real route (T7)
    "telephonyaudioroutingserver": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/telephonyaudiorouting/Server/Group/TelephonyAudioRoutingServer.mmp"),
    "telephonyaudioroutingmanagersession": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/telephonyaudiorouting/Session/Group/TelephonyAudioRoutingManagerSession.mmp"),
    "telephonyaudioroutingmanager": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/telephonyaudiorouting/TelephonyAudioRoutingManager/group/TelephonyAudioRoutingManager.mmp"),
    "phetelaudio": dict(mmp=os.path.join(OS_ROOT, "src/phetelaudio/phetelaudio.mmp")),
    "bsutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/powersaveutilities/group/BSUtil.mmp"),   # <- SysAp.mmp
    "batterypopupcontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/powersaveutilities/group/batterypopupcontrol.mmp"),   # <- SysAp.mmp
    # .rsg input of the homescreen closure: the widget installer UI (widgetmanager) -- resources only for now
    "widgetinstallerui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/widgets/widgetinstaller/group/WidgetInstallerUI.mmp", **_WRTXML),
    # Settings > Connectivity > Network: who chooses the network, the search, the network mode. Its .rsg is also an input of the native UI controller
    "gsnetworkplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSNetworkPlugin/GSNetworkPlugin.mmp"),
    # the homescreen's LIW service providers (HSPS configuration API -- CHomescreenSettings needs it; action
    # handler, back-stepping)
    "actionhandlerplugins": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_actionhandler/actionhandlerplugins/group/ahplugins.mmp"),   # the root
    "actionhandlerservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_actionhandler/actionhandlerservice/group/actionhandlerservice.mmp"),   # the root
    "bsservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_backstepping/group/bsservice.mmp"),   # the root
    "hspsprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_homescreenplugin/group/hspsprovider.mmp"),   # the root
    "hspsservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_homescreenplugin/hspsservice/group/hspsservice.mmp"),   # the root
    # WebKit's WTF Platform.h tests __unix__ / linux BEFORE Symbian: the container GCC predefines them (x86_64
    # Linux target), so every WebKit TU took PLATFORM(UNIX) (collector.cpp: sys/mman.h). Undefine them for the
    # (RCL_3 mw.web: WebCore, JavaScriptCore, the browser control) + download manager, connection manager ...
    # rsc_incs: BrowserNG.rss includes <iaupdate.loc>, which no bld.inf in the release exports (a localisation
    # pack did): read it from the appinstall package
    # needs="s60web": the S60 WebKit engine and what only runs on it (BrowserNG, the WRT widget runtime). No board lists an
    # s60web layer, so no image carries them -- no browser engine goes into an image; engines are Catalogue packages
    "browserng": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/browserui/browser/Group/BrowserNG.mmp", rsc_incs=["src/browserng-loc", "baseline/symbian-2010/oss.FCL.sf.mw.appinstall/iaupdate/IAD/loc"]),   # the root
    "browserlauncher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.webuis/browserui/browser/Launcher2/group/BrowserLauncher.mmp"),   # the root
    # the Scheme Handler (CSchemeHandler, schemehandler.h): how FindItem (Messaging, Notes ...) opens a link -- an ECom plug-in per
    # scheme. HttpHandler.cpp is ours (toolchain/shims/schemedisp): http(s) go to the default browser, the one Control Panel ->
    # Application settings -> Default applications -> "Browse web" stores in apparc (the 2010 DefaultAppServer), not the hard-coded S60 browser
    "schemedispatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/schemehandler/SchemeDispatcher/group/SchemeDispatcher.mmp",
                             drop=["HttpHandler.cpp", "SchemeProxy.cpp"],
                             extra=["toolchain/shims/schemedisp/HttpHandler.cpp", "toolchain/shims/schemedisp/SchemeProxy.cpp",
                                    "toolchain/shims/schemedisp/SmsHandler.cpp"],
                             # + sms: (OURS: SmsHandler.cpp -> the SMS editor via SendUi; the release had no sms: handler,
                             # so a Qt app's Qt.openUrlExternally("sms:...") failed with KErrNotFound)
                             rss_delta={"101f8531.rss": "toolchain/shims/schemedisp/101f8531.rss"},
                             libs=["sendui.lib", "charconv.lib", "etext.lib", "eikcore.lib"]),
    "browsertelservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/browsertelservice/group/BrowserTelService.mmp"),   # <- schemedispatcher (tel:, wtai:)
    # resolved by the S60 MCPR + MPM; plain Symbian ESOCK picked IAP 0 -> TierManagerUtils 4
    "mpmclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/mpm/group/mpmclient.mmp"),   # the Mobility Policy Manager client
    "mpmserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/mpm/group/mpmserver.mmp",
                      # corrected copy (mpm_wired): a request that allows WLAN, 3G and LAN no longer rules out the wired access points
                      drop=["mpmserversession.cpp"], extra=["toolchain/shims/mpm_wired/mpmserversession.cpp"]),   # MPM: picks the IAP for a TExtendedConnPref/SNAP
    "mpmdefaultconnectionclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/mpm/group/mpmdefaultconnectionclient.mmp"),   # MPM default-connection client
    "s60mcpr": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/S60MCPR/group/s60mcpr.mmp"),   # the S60 network-tier MCPR (ECom): hands selection to MPM
    "extendedconnpref": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/extendedconnpref/group/extendedconnpref.mmp"),   # <- connectionmanager (TExtendedConnPref)
    "extendedconnprefecom": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/bearermanagement/extendedconnpref/group/extendedconnprefecom.mmp"),   # its ECom factory: ESOCK decodes the pref by it
    "connectionmanager": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/connectionmanager/Group/ConnectionManager.mmp",   # <- BrowserNG.mmp
                              **(dict(drop=["ConnManActiveConnector.cpp"], extra=["toolchain/shims/connman_diag/ConnManActiveConnector.cpp"])
                                 if os.environ.get("CONNMAN_DIAG") == "1" else {})),
    "recenturlstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/recenturlstore/group/RecentUrlStore.mmp"),   # <- BrowserNG.mmp
    "cookiemanager": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/cookie/Group/CookieManager.mmp",
        drop=["CookieArray.cpp", "CookieClientData.cpp"],   # sliced ?: fix
        extra=["toolchain/shims/cookiemanager_board/CookieArray.cpp", "toolchain/shims/cookiemanager_board/CookieClientData.cpp"]),   # the HTTP cookie filter's manager (regsuggest had picked the httpexamples one: same TARGET)   # <- BrowserNG.mmp
    "browserdialogsprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/browserdialogsprovider/Group/browserdialogsprovider.mmp"),   # <- BrowserNG.mmp
    "feedsserverapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/feedsengine/FeedsServer/Api/group/FeedsServerApi.mmp"),   # <- BrowserNG.mmp
    "browserengine": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/browserengine/browserengine.mmp", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/npapi_gcc/npapi_force.h")], x32_flags=WEBKIT_NOT_UNIX),   # <- BrowserNG.mmp
    # the S60 WebKit browserengine, shipped NEXT TO phebrctl under another name: WidgetUi needs its CreateWidgetExtensionL (the WRT
    "browserengine_s60": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/browserengine/browserengine.mmp", rom="browserengine_s60.dll", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/npapi_gcc/npapi_force.h")], x32_flags=WEBKIT_NOT_UNIX),
    "webkitutils": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/webkitutils/group/WebKitUtils.mmp", cdriver=True,   # SqliteSymbian/*.c are C   # <- browserengine
                        # the sliced ?: in HistoryEntry.h (toolchain/shims/webkitutils_gcc: the header + its two users)
                        flags=["-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.web/webengine/webkitutils/HistoryProvider")],
                        drop=["HistoryController.cpp", "HistoryView.cpp"],
                        extra=["toolchain/shims/webkitutils_gcc/HistoryController.cpp", "toolchain/shims/webkitutils_gcc/HistoryView.cpp"]),
    "pagescaler": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/pagescaler/group/minimap.mmp"),   # <- browserengine
    "javascriptcore": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/JavaScriptCore/JavaScriptCore.mmp", x32_flags=WEBKIT_NOT_UNIX,
                           # GCC delta: static definitions after non-static declarations (toolchain/shims/jsc_gcc)
                           drop=["snprintf.c"], extra=["toolchain/shims/jsc_gcc/snprintf.c"]),   # <- browserengine
    # by name, so the closure never found them; without them RHTTPSession::OpenL -> KEComErrNoInterfaceIdentified
    "httpmessage": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/httptransportfw/group/httpmessage.mmp"),   # <- httpclient (HTTP message parser/composer)
    "httpclient": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerpluginsandutils/httpprotocolplugins/group/httpclient.mmp"),   # the HTTP/1.1 protocol handler (ECom)
    "httpclientcodec": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerpluginsandutils/httpprotocolplugins/group/httpclientcodec.mmp"),   # its header codec (ECom)
    "corefilters": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerpluginsandutils/httpprotocolplugins/group/corefilters.mmp"),   # redirect/auth/validation filters (ECom)
    "httptransporthandler": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerpluginsandutils/httptransportplugins/group/httptransporthandler.mmp"),   # the socket transport (ECom)
    "httpsecuresocket": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerpluginsandutils/httptransportplugins/group/httpsecuresocket.mmp"),   # TLS transport (ECom)
    "cookiefilter": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/cookie/Group/CookieFilter.mmp"),   # browser HTTP filter (ECom)
    "cookieserver": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/cookie/Group/CookieServer.mmp"),   # the cookie store server
    "deflatefilter": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/deflatefilter/group/DeflateFilter.mmp"),   # browser HTTP filter (ECom)
    "httpfilteracceptheader": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfilteracceptheader/group/HttpFilterAcceptHeader.mmp"),   # browser HTTP filter (ECom)
    "httpfilterauthentication": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfilterauthentication/group/HttpFilterAuthentication.mmp"),   # browser HTTP filter (ECom)
    "httpfilterconnhandler": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfilterconnhandler/group/httpfilterConnHandler.mmp"),   # starts the browser connection (ECom)
    "httpfilteriop": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfilteriop/group/httpfilterIop.mmp"),   # browser HTTP filter (ECom)
    "httpfilterproxy": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfilterproxy/group/httpfilterproxy.mmp"),   # browser HTTP filter (ECom)
    "uaproffilter": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/uaproffilter/group/uaproffilter.mmp"),   # browser HTTP filter (ECom)
    "httpfiltercommon": dict(mmp="oss.FCL.sf.mw.netprotocols/httpfilters/httpfiltercommon/group/HttpFilterCommon.mmp"),   # <- browserengine
    "webutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/webutils/group/webutils.mmp"),   # <- browserengine
    "multipartparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/multipartparser/group/MultipartParser.mmp"),   # <- browserengine
    "downloadmgr": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/downloadmgr/DownloadMgrClntSrv/group/DownloadMgrClntSrv.mmp"),   # <- browserengine
    "downloadmgrserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/downloadmgr/DownloadMgrClntSrv/group/DownloadMgrServer.mmp"),   # <- downloadmgr (RHttpDownloadMgr starts it)
    # (no __SYNCML_DM_FOTA: with it a download served as application/vnd.nokia.swupd.dp2 streams into fotaserver's
    # package store from this server's process, which fotaserver's client allow-list refuses (-21, b5163). An OTA
    # package -- a GitHub release asset, served as octet-stream -- lands in fotaserver's own destination file
    # c:\system\fota\fotadownload.dd, where the update agent takes it.)
    "httpdmserveng": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/downloadmgr/DownloadMgrServEng/Group/HttpDMServEng.mmp"),   # <- downloadmgr
    "fotaengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/FotaEngine/group/fotaengine.mmp"),   # <- httpdmserveng
    # OTA = the 2010 FOTA stack (decided 2026-11-03): fotaserver downloads, writes update.req and restarts into the update
    # agent; it links the SyncML client APIs (DM profiles, server alerts) -- built real; without a DM server their calls fail
    # -include: DevEncProgressObserver.h with "const TInt KProgressComplete" (implicit int: RVCT took it, GCC does not; same
    # guard, so the original is skipped); shim/apps-inc:
    # NSmlDMSync.rsg (the Avkon DM UI ids no 2010 package carries)
    "fotaserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/FotaServer/group/fotaserver.mmp", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/fotaserver/DevEncProgressObserver.h"), "-I", os.path.join(OS_ROOT, "shim/apps-inc")]),   # <- OTA (the board's update agent)
    # fotadiskstorage.dll (ECOM 0x102072C6): where fotaserver stores the downloaded package (C:\private\102072c4);
    # without it CFotaServer::LoadStoragePluginL fails ("storage plugin not found") and no download can finish
    "fotadiskstorage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/FotaStorage/group/fotadiskstorage.mmp"),   # <- fotaserver
    # syncmlnotifier.dll + its ECOM wrapper (0x101F876A, KSyncMLFwUpdNotifierUid among others): the "install the update
    # now?" query fotaserver raises after the download (CFotaUpdate::LaunchNotifierL); without it the query fails (-1)
    # and the update never starts
    "syncservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/syncservice/group/SyncService.mmp"),   # <- syncmlnotifier (CSyncService: a server-alerted data sync)
    # -I: CPreSyncPlugin.h (the roaming pre-sync plug-in interface; not in the release -- a stand-in, see the header)
    "syncmlnotifier": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/syncmlnotifier/group/SyncMLNotifier.mmp", flags=["-I", os.path.join(OS_ROOT, "toolchain/shims/syncmlnotifier")]),   # <- syncmlnotifierwrapper
    "syncmlnotifierwrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/syncmlnotifier/ecom/SyncMLNotifierWrapper.mmp"),   # <- fotaserver (notifier)
    # fotacustcmds.dll: the startup custom commands the SSM lists already name (boots logged "LDR: load fotacustcmds.dll
    # -> -1"): on the firmware-update restart they start fotaserver (it reads update.resp: the result), on every start
    # they resume an interrupted download / update through FMS. __SYNCML_DM_FOTA as httpdmserveng (+ its #ifdef libs).
    "fotacustcmds": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/fotacustcmds/group/fotacustcmds.mmp", defs=["__SYNCML_DM_FOTA"], libs=["fotaengine.lib", "fmsclient.lib"]),   # <- SSM (startup)
    # pheupdcheck.exe (OURS, OTA): "pheupdcheck <url> [version]" -- a DM profile with no server, then fotaserver's
    # DownloadAndUpdate(url); its SID is the Software Checker's (fotaserver serves only its allow-list)
    "pheupdcheck": dict(mmp=os.path.join(OS_ROOT, "src/pheupdcheck/pheupdcheck.mmp")),
    # fmsclient.dll + fmsserver.exe: the FOTA monitoring service (resumes an interrupted download when the network, battery
    # or a call allows it); fotaserver links the client (RFMSClient)
    "fmsclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/fmsclient/group/fmsclient.mmp"),   # <- fotaserver
    "fmsserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/fotaapplication/fotaserver/fmserver/group/fmsserver.mmp"),   # <- fmsclient (its server)
    "nsmlsosserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/sosserver/bld/nsmlsosserver.mmp",
                          # the SyncML settings databases are secure DBMS ones: no policy file = KErrNotFound (pheupdcheck exit -1, b5148)
                          rom_data=["private\\100012a5\\policy\\101F99FB.spd=baseline/symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/inc/policy/101F99FB.SPD", "private\\100012a5\\policy\\101F99FD.spd=baseline/symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/inc/policy/101F99FD.SPD", "private\\100012a5\\policy\\101F99FE.spd=baseline/symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/inc/policy/101F99FE.SPD"]),   # <- fotaserver (RSyncMLSession: its download reads the DM profile's access point)
    "nsmlagentcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/syncagent/bld/NSmlAgentCommon.mmp"),   # <- nsmlsosserver
    "nsmlagentlog": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/agentlog/bld/nsmlagentlog.mmp"),   # <- nsmlsosserver
    "nsmlalertqueue": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/alertqueue/bld/NSmlAlertQueue.mmp"),   # <- nsmlsosserver
    "nsmldbcaps": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/dsutils/dbcaps/bld/nsmldbcaps.mmp"),   # <- nsmlsosserver
    "nsmldmsettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/dm/settings/bld/nsmldmsettings.mmp"),   # <- nsmlsosserver (the DM profiles)
    "nsmldshostclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/hostserver/dshostclient/bld/nsmldshostclient.mmp"),   # <- nsmlsosserver
    "nsmldssettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/settings/bld/nsmldssettings.mmp"),   # <- nsmlsosserver
    "nsmlfilter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/dsutils/filterutils/bld/nsmlfilter.mmp"),   # <- nsmlsosserver
    "nsmlhistorylog": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/historylog/bld/nsmlhistorylog.mmp"),   # <- nsmlsosserver
    "nsmltransport": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/transport/bld/nsmltransport.mmp"),   # <- nsmlsosserver
    "nsmlwbxml": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/wbxml/bld/nsmlwbxml.mmp"),   # <- nsmlsosserver
    "nsmlxml": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/xml/bld/nsmlxml.mmp"),   # <- nsmlsosserver
    "smldataprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/adapters/dataproviderbase/bld/nsmldataproviderbase.mmp"),   # <- nsmlsosserver
    "smlstoreformat": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/dsutils/storeformat/bld/nsmlDSstoreformat.mmp"),   # <- nsmlsosserver
    "syncmlclientapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/sosserver_clientapi/bld/NSmlClientAPI.mmp"),   # <- fotaserver
    "nsmldmtreedbclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/dm/treedbclient/bld/nsmldmtreedbclient.mmp"),   # <- fotaserver
    "nsmldebug": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/debug/bld/nsmldebug.mmp"),   # <- syncmlclientapi
    "nsmldmclientserverutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/dm/dmutils/bld/nsmldmclientserverutils.mmp"),   # <- nsmldmtreedbclient
    "nsmltransporthandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/common/sosserver_transporthandler/bld/NSmlTransportHandler.mmp"),   # <- syncmlclientapi
    "syncmldatafilter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/dsutils/filter/bld/SyncMLDataFilter.mmp"),   # <- syncmlclientapi
    # the data-sync host servers: every nsmlsosserver session connects to both (CNSmlDSHostClient::ConstructL) -- without them
    # RSyncMLSession::OpenL fails with KErrNotFound (OTA trigger, b5152 trace)
    # GCC delta (member-function pointers without &Class::): toolchain/shims/nsmldshostserver_gcc
    "nsmldshostserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/hostserver/dshostserverbase/bld/nsmldshostserver.mmp",
                             flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/hostserver/dshostserverbase/src")],
                             drop=["Nsmldshostsession.cpp"],
                             extra=["toolchain/shims/nsmldshostserver_gcc/Nsmldshostsession.cpp"]),
    "nsmldshostserver1": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/hostserver/dshostservers/bld/nsmldshostserver1.mmp"),
    "nsmldshostserver2": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/hostserver/dshostservers/bld/nsmldshostserver2.mmp"),
    "nsmlchangefinder": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/dsutils/changefinder/bld/nsmlchangefinder.mmp"),   # <- nsmldshostserver
    "nsmladapterlog": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/syncmlfw/ds/adapterlog/bld/NSmlAdapterLog.mmp"),   # <- nsmldshostserver
    "coddownload": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/codhandler/coddownload/group/CodDownload.mmp"),   # <- downloadmgr
    "codui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/codhandler/codui/group/CodUi.mmp"),   # <- coddownload
    "codeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/codhandler/codeng/group/CodEng.mmp"),   # <- codui
    "roaphandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmengine/group/ROAPHandler.mmp"),   # <- codeng
    "drmroapwbxmlparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmroapwbxmlparser/group/drmroapwbxmlparser.mmp"),   # <- roaphandler
    "downloadmgruilib": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/downloadmgr/DownloadMgrUiLib/Group/DownloadMgrUiLib.mmp"),   # <- browserengine
    # GCC deltas (`::##x` token paste, member-fn pointers without &Class::): toolchain/shims/stmgesturefw_gcc
    "stmgesturefw": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/webkitutils/stmgesturefw/group/stmgesturefw.mmp",
                         flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.web/webengine/webkitutils/stmgesturefw/src")],
                         drop=["stateengine.cpp", "statemachine.cpp"],
                         extra=["toolchain/shims/stmgesturefw_gcc/stateengine.cpp",
                                "toolchain/shims/stmgesturefw_gcc/statemachine.cpp"]),   # <- browserengine (RCL_3 replaced rt_gesturehelper)
    "browsercache": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/cache/group/BrowserCache.mmp"),   # <- browserengine
    "webkit": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webkit/webkit.mmp", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/npapi_gcc/npapi_force.h")], x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorederivedsources": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/DerivedSources/DerivedSources.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorebindings": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/bindings/bindings.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorecss": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/webcorecss/webcorecss.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcoredom": dict(needs="s60web", defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/dom/dom.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcoreediting": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/editing/editing.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorehistory": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/history/history.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorehtml": dict(needs="s60web", defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/html/html.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcoreloader": dict(needs="s60web", defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/loader/loader.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorepage": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/page/page.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorerendering": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/rendering/rendering.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorexml": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/xml/xml.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcorebridge": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/bridge/bridge.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcoreplatform": dict(needs="s60web", defs=["__declspec(x)="], arm_flags=UNRELEASED_INC,   # WebKitIcons_gcce.mbg (OURS)
                            mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/webcore/platform/platform.mmp", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/npapi_gcc/npapi_force.h"), "-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebCore/platform/symbian"), "-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebCore/platform/network/symbian")],
                            # deltas (toolchain/shims/webcore_gcc): a member-fn pointer without &Class::, a backslash include,
                            # HttpConnUtils: the sliced ?: (toolchain/shims/aifw_board)
                            drop=["FormFillController.cpp", "StaticObjectsContainer.cpp", "HttpConnUtils.cpp"],
                            extra=["toolchain/shims/webcore_gcc/FormFillController.cpp", "toolchain/shims/webcore_gcc/StaticObjectsContainer.cpp", "toolchain/shims/webcore_gcc/HttpConnUtils.cpp"], x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "webcore_xmlparser": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/libxml2/libxml2.mmp", x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    "plugins": dict(needs="s60web", mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/WebKit/s60/group/plugins/plugins.mmp", flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/npapi_gcc/npapi_force.h")], x32_flags=WEBKIT_NOT_UNIX),   # <- browserengine
    # content control, widget manager (RCL_3 app.homescreen + mw.homescreensrv)
    "aicontainer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/exths/group/aicontainer.mmp"),   # the root
    "hscontentcontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/hscontentcontrol/group/hscontentcontrol.mmp"),   # the root
    "ai3natiui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/nativeuicontroller/group/ainatiui.mmp"),   # the root
    "cpswrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/sapiwrapper/cpswrapper/group/cpswrapper.mmp"),   # the root
    "hspswrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/sapiwrapper/hspswrapper/group/hspswrapper.mmp"),   # the root
    "widgetmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/widgetmanager/group/widgetmanager.mmp"),   # the root
    "ai3xmluimain": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluicontroller/group/aixmluimain.mmp"),   # the root
    "xn3domdocument": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/dom/group/xndomdocument.mmp"),   # the root
    "xn3domvisitor": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/ecomelement/xndomvisitor/group/xndomvisitor.mmp"),   # the root
    "xn3ecomelementproxy": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/ecomelement/xnecomelementproxy/group/xnecomelementproxy.mmp"),   # the root
    "xn3odt": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/odt/group/xnodt.mmp"),   # the root
    "extrenderingplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/extrenderingplugin/group/extrenderingplugin.mmp"),   # the root
    "xn3animationfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnanimationfactory/group/xnanimationfactory.mmp"),   # the root
    "xn3bitmapfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnbitmapfactory/group/xnbitmapfactory.mmp"),   # the root
    "xn3clockfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnclockfactory/group/xnclockfactory.mmp"),   # the root
    "xn3menufactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnmenufactory/group/xnmenufactory.mmp"),   # the root
    "xn3newstickerfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnnewstickerfactory/group/xnnewstickerfactory.mmp"),   # the root
    # (xn3nppluginfactory: the Netscape-plug-in host needs the browser engine's npapi.h -- with the browser)
    "xn3popupfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnpopupfactory/group/xnpopupfactory.mmp"),   # the root
    "xn3texteditorfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xntexteditorfactory/group/xntexteditorfactory.mmp"),   # the root
    "xn3textfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xntextfactory/group/xntextfactory.mmp"),   # the root
    "xn3viewfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnviewfactory/group/xnviewfactory.mmp"),   # the root
    "xn3volumecontrolfactory": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/renderingplugins/xnvolumecontrolfactory/group/xnvolumecontrolfactory.mmp"),   # the root
    "xn3layoutengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/uiengine/group/xnlayoutengine.mmp",   # the root
                            drop=["xnbackgroundmanager.cpp"], extra=["toolchain/shims/xnuiengine/xnbackgroundmanager_ph.cpp"]),
    "xn3resource": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/uiresource/group/xnresource.mmp"),   # the root
    "xn3utils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/utils/group/xnutils.mmp"),   # the root
    "aifw": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/group/aifw.mmp",   # the root
                 drop=["aieventhandler.cpp", "aipluginfactory.cpp"],
                 extra=["toolchain/shims/aifw_board/aieventhandler.cpp",     # sliced ?: fix
                        "toolchain/shims/aifw_board/aipluginfactory.cpp"]),  # "PH: aifw publisher" load results
    "aiidleint": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/group/aiidleint.mmp"),   # the root
    "aiutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/group/aiutils.mmp"),   # the root
    "homescreen": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/group/homescreen.mmp"),   # the root
    "ailaunch": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/hslaunch/group/hslaunch.mmp"),   # the root
    "aidevstaplg": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/devicestatus/group/aidevstaplg.mmp"),   # the root
    "mcsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/mcsplugin/group/mcsplugin.mmp",   # the root
                      drop=["mcsplugindata.cpp"], extra=["toolchain/shims/mcsplugin_fix/mcsplugindata.cpp"]),   # a stock-browser shortcut -> the image browser
    "mcspluginhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/mcsplugin/group/mcspluginhandler.mmp"),   # the root
    "mcspluginsettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/mcsplugin/group/mcspluginsettings.mmp"),   # the root
    "aiprofileplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/profileplugin/group/aiprofileplugin.mmp"),   # the root
    "sapidataplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/sapidataplugin/group/sapidataplugin.mmp"),   # the root
    "wrtdataplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/wrtdataplugin/group/wrtdataplugin.mmp"),   # the root
    "aiwsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/idlefw/plugins/wsplugin/group/aiwsplugin.mmp", flags=["-idirafter", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/easydialing/inc")]),   # the root
    "hspluginsettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/homescreen_settings_api/group/hspluginsettings.mmp"),   # the root
    "hspsdefinitionengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsdefinitionengine/hspsdefinitionengine/group/hspsdefinitionengine.mmp"),   # the root
    "hspsdefinitionengineinterface": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsdefinitionengine/hspsdefinitionengineinterface/group/hspsdefinitionengineinterface.mmp"),   # the root
    "hspsdomdocument": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsdom/group/hspsdomdocument.mmp"),   # the root
    "hspsclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsmanager/group/hspsclient.mmp"),   # the root
    "hspsclientsession": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsmanager/group/hspsclientsession.mmp"),   # the root
    "hspsrequestclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsmanager/group/hspsrequestclient.mmp"),   # the root
    "hspsthemeserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsmanager/group/hspsthemeserver.mmp"),   # the root
    "hspsodt": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsodt/group/hspsodt.mmp"),   # the root
    "hspsdefrep": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspspluginregistry/group/hspsdefinitionrepository.mmp"),   # the root
    "hspsresource": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsresource/group/hspsresource.mmp"),   # the root
    "hspsresult": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspsresult/group/hspsresult.mmp"),   # the root
    "hspstools": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreenpluginsrv/hspstools/group/hspstools.mmp"),   # the root
    "ccclientsession": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/ccclientsession/group/ccclientsession.mmp"),   # the root
    "ccserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/ccsrv/group/ccsrv.mmp"),   # the root
    "ccsrvapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/ccsrvapi/group/ccsrvapi.mmp"),   # the root
    "hsccapiclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/hsccclient/hsccapiclient/group/hsccapiclient.mmp"),   # the root
    "hsccproviderclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/hsccclient/hsccproviderclient/group/hsccproviderclient.mmp"),   # the root
    "hscontentinfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentcontrolsrv/hscontentinfo/group/hscontentinfo.mmp"),   # the root
    "swiutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/swiutils.mmp"),   # <- hscontentcontrol.mmp
    "networkhandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/networkhandling/networkhandlingengine/Group/networkhandling.mmp"),   # <- ainatiui.mmp
    "cbsmcnclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/cbs/CbsServer/Group/CbsMcnClient.mmp"),   # <- networkhandling
    "phonesettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/cellular/telephonysettings/group/phonesettings.mmp"),   # <- ainatiui.mmp
    "swinstcli": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstCli.mmp"),   # <- widgetmanager.mmp
    "gslauncher": dict(mmp="oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/gslauncher/group/GSLauncher.mmp"),   # <- mcsplugin.mmp
    "favouritesengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/favouritesengine/ClientServer/group/FavouritesEngine.mmp"),   # <- mcsplugin.mmp
    "favouritessrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/favouritesengine/ClientServer/group/FavouritesSrv.mmp"),   # <- favouritesengine (RFavouritesSession starts it)
    # its cards show the applications live where ALFRED draws the display (phorepoc/phegroupview.h), else the snapshots as before
    "taskswitcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/taskswitcherui/taskswitcherapp/group/tsapp.mmp",
                         drop=["tsfastswaparea.cpp", "tsfastswapgrid.cpp"],
                         extra=["toolchain/shims/taskswitcher_live/tsfastswaparea.cpp", "toolchain/shims/taskswitcher_live/tsfastswapgrid.cpp"],
                         incs_first=["toolchain/shims/taskswitcher_live"], arm_incs_first=True, flags=["-I", os.path.join(OS_ROOT, "inc")],
                         libs=["phegroupview.lib"]),   # the root
    "tsappecom": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/taskswitcherui/taskswitcherappecom/group/tsappecom.mmp"),   # the root
    "tsfswserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswserver/server/group/tsfswserver.mmp"),   # the root
    "tspreviewprovidercrp": dict(rom="20016bec.dll", mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswpreviewprovider/wsplugin/group/previewprovidercrp.mmp"),   # the root
    "tspreviewprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswpreviewprovider/group/previewprovider.mmp"),   # the root
    "akntouchgesturefw": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/akntouchgesturefw/group/akntouchgesturefw.mmp"),   # <- tsapp.mmp
    "tscontextservicesutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsctxutils/group/tscontextservicesutils.mmp"),   # <- tsapp.mmp
    "tsfswclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswserver/client/group/tsfswclient.mmp"),   # <- tsapp.mmp
    "tsfswutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswserver/utils/group/tsfswutils.mmp"),   # <- tsfswclient
    # (a snapshot of the Classic renderer shows the whole application)
    "tsfswengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.homescreen/taskswitcher/contextengine/tsfswserver/engine/group/tsfswengine.mmp",   # <- tsfswserver.mmp
                        drop=["tsfswengine.cpp"], extra=["toolchain/shims/taskswitcher_live/tsfswengine.cpp"], flags=["-I", os.path.join(OS_ROOT, "inc")],
                        libs=["phegroupview.lib"]),
    # switcher registers with it at start (a null interface otherwise); the widget homescreen's data path
    "cpclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/homescreensrv_plat/sapi_contentpublishing/group/cpclient.mmp"),   # the root
    "cpserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentpublishingserver/cpserver/group/cpserver.mmp"),   # the root
    "cpstorage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentpublishingserver/cpsqlitestorage/group/cpstorage.mmp"),   # the root
    "contentharvester": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentharvester/contentharvesterserver/group/contentharvesterserver.mmp"),   # the root
    "chfactorysettingsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentharvester/factorysettingsplugin/group/chfactorysettingsplugin.mmp"),   # the root
    "cputils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentpublishingutils/contentpublishingmap/group/cputils.mmp"),   # <- cpclient.mmp
    "pluginvalidator": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.homescreensrv/contentpublishingsrv/contentpublishingutils/pluginvalidator/group/pluginvalidator.mmp"),   # <- contentharvesterserver.mmp
    # `#ifdef linux` would take the mremap() path -- undefine it here (a global -U is its own tested step)
    "memman": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/webengine/osswebengine/MemoryManager/Group/MemMan.mmp",
                   x32_flags=["-Ulinux", "-U__linux", "-U__linux__", "-Ui386"]),   # (-Ui386: its AT&T bsr/bsf asm vs -masm=intel; the C path)   # <- cpserver
    # (WebKit.rsg, a compile input of memman, comes from webcoreplatform's resource -- the browser block below)
    "psln": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/Group/Psln.mmp",
                 rss_delta={"psln.rss": "toolchain/shims/psln_rss/Psln.rss"}),   # its name below the icon: Themes
    "pslngsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/PslnGSPlugin/group/PslnGSPlugin.mmp"),   # the root
    # Themes > Call image: the picture shown at every call
    "pslncallimageplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phonesettings/pslncallimageplugin/Group/PslnCallImagePlugin.mmp",
                                rsc_incs=["baseline/symbian-rcl3/oss.FCL.sf.app.phone/phonesettings/pslncallimageplugin/loc"]),   # its bld.inf exports the texts only with __CALL_IMAGETEXT
    "pslnprofilesettingsloader": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/PslnLibraryLoaders/group/pslnprofilesettingsloader.mmp"),   # the root
    "pslnwallpaperutilsloader": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/PslnLibraryLoaders/group/pslnwallpaperutilsloader.mmp"),   # the root
    "pslnslidesetdialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/pslnslidesetdialog/group/pslnslidesetdialog.mmp"),   # the root
    "pslnengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/pslnengine/group/PslnEngine.mmp"),   # <- Psln.mmp
    "pslnframework": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/psln/PslnFramework/PslnFramework.mmp"),   # <- Psln.mmp
    "profileengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/profilesservices/ProfileEngine/group/ProfileEngine.mmp"),   # <- pslnprofilesettingsloader.mmp
    "gsapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSApplication/GSApplication.mmp"),   # the root
    "gslistbox": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSListBox/GSListBox.mmp"),   # the root
    "gsframework": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSFramework/GSFramework.mmp"),   # the root
    # Settings > Call: its SoftReject.rss is also the Phone app's soft-reject SMS text (phoneuiview includes SoftReject.rsg)
    "gscallplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSCallPlugin/GSCallPlugin.mmp"),
    "gsgenplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSGenPlugin/GSGenPlugin.mmp"),   # the root
    "gsdisplayplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSDisplayPlugin/GSDisplayPlugin.mmp",   # the power-save (PSM) plug-in left out: its API was never released
                            drop=["PSMDisplayPlugin.cpp", "GSDisplayPluginImplementationTable.cpp"],
                            extra=["toolchain/shims/gsdisplayplugin_gcc/GSDisplayPluginImplementationTable.cpp"]),
    "gsprslnplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSPrslnPlugin/GSPrslnPlugin.mmp"),   # the root
    "gssecurityplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSSecurityPlugin/GSSecurityPlugin.mmp"),   # the root
    "gstelplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSTelPlugin/GSTelPlugin.mmp"),   # the root
    "gsconplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSConPlugin/GSConPlugin.mmp"),   # the root
    "gsappsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSAppsPlugin/GSAppsPlugin.mmp"),   # the root
    "gsdevicemanagementplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSDeviceManagementPlugin/GSDeviceManagementPlugin.mmp"),   # the root
    "backgroundimage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.gsprofilesrv/gssettingsuis/Gs/GSBackgroundImage/GSBackgroundImage.mmp"),   # the root
    "mediaclientimage": dict(mmp="oss.FCL.sf.os.mmimaging/imaging/imagingfws/MediaClientImage/MmpFiles/Client/MediaClientImage.mmp"),   # <- backgroundimage
    # About (Nokia's, RCL_3): our legal texts in place of the product's (about.rss) and, after Nokia's EPL-1.0 and OSS texts, the notice files
    # the build generates from every repository's NOTICE + LICENSES (pdk zdata_gen.py -> z:/resource/about/) and those packages drop (c:/resource/about/)
    "about": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.utils/extras/about/group/about.mmp",
                  drop=["AboutContainer.cpp"], extra=["src/phorepoc/about/AboutContainer.cpp"],
                  rss_delta={"about.rss": "src/phorepoc/about/about.rss"}),
    # its Control Panel entry: Device > Phone management (the device-management plug-in is its parent), opens About
    "aboutgsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.utils/extras/about/aboutgsplugin/group/aboutgsplugin.mmp"),
    # phecompat: a per-app product version (\resource\phecompat\product\<sid>.txt, any drive) answers for that one legacy app
    "sysversioninfo": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/PlatformEnv/sysversioninfo/group/sysversioninfo.mmp",
                           drop=["sysversioninfo.cpp"], extra=["src/phorepoc/sysversioninfo/sysversioninfo.cpp"]),
    # OURS: minimal S60 Avkon application (app/document/appui/view + .rss)
    "aknapp": dict(mmp=os.path.join(OS_ROOT, "src/aknapp/aknapp.mmp"), rtti=True,
                   rom_data=["resource\\apps\\aknapp_icon.mif=" + os.path.join(OS_ROOT, "src/aknapp/data/aknapp_icon.mif")]),
    # OURS: interim S60 launcher -- a real Avkon list of the AppList server's apps (src/aknmenu)
    "aknmenu": dict(mmp=os.path.join(OS_ROOT, "src/aknmenu/aknmenu.mmp"), rtti=True,
                    rom_data=["resource\\apps\\aknmenu_icon.mif=" + os.path.join(OS_ROOT, "src/aknmenu/data/aknmenu_icon.mif")]),
    # OURS: minimal CONE application (CCoeEnv/CCoeAppUi/CCoeControl)
    "coneapp": dict(mmp=os.path.join(OS_ROOT, "src/coneapp/coneapp.mmp")),
    "econs": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/ewsrv/econs.mmp"),
    "ewsrv": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/ewsrv/ewsrv.mmp"),
    # edisp.mmp's non-WINS arm is wd_generic.cpp alone; the x86 build of it compiled -D__X86__
    # and added epoc/vga/vgatext.cpp (CScreenDriver::New's HAL-mode-0 branch). Same here.
    "edisp": dict(mmp="oss.FCL.sf.os.kernelhwsrv/kernel/eka/drivers/edisp/edisp.mmp",
                  x32_flags=["-D__X86__"],
                  x32_extra=["baseline/symbian-2010/oss.FCL.sf.os.kernelhwsrv/kernel/eka/drivers/edisp/epoc/vga/vgatext.cpp"]),
    # the key map: Syborg's is indexed by EPOC standard key codes, which is what the PC keyboard
    # driver delivers too (it reuses the Syborg PC-set-1 table)
    "ekdata": dict(mmp="oss.FCL.sf.adapt.Qemu/baseport/syborg/keymap/keymap.mmp", rom="ekdata.dll",
                   **{"def": "oss.FCL.sf.os.kernelhwsrv/kernel/eka/eabi/ekdata.def"}),
    "eshell": dict(mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/etshell/eshell.mmp"),
    # OURS: eshell's apparc registration + caption/icon (data only: the real eshell has none)
    "eshellreg": dict(mmp=os.path.join(OS_ROOT, "src/eshellreg/eshellreg.mmp"), rsc_only=True,
                      rom_data=["resource\\apps\\eshell_icon.mif=" + os.path.join(OS_ROOT, "src/eshellreg/data/eshell_icon.mif")]),
    "elocal": dict(mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/sfat/elocal.mmp",
                   rom="elocal.fsy"),
    # sl_vfat.cpp: ours, the release file with the entry-set erase fixed for a data area that does not start on a cluster
    # boundary of the media (it erased directory entries in the following cluster's file data; see the file's header)
    "efat32": dict(mmp="oss.FCL.sf.os.kernelhwsrv/userlibandfileserver/fileserver/sfat32/efat32.mmp",
                   rom="efat32.fsy", drop=["sl_vfat.cpp", "sl_dir.cpp", "sl_mnt.cpp"],
                   # sl_dir.cpp, sl_mnt.cpp: names that a PC stored in small letters without a long name (ph_fatcase.h)
                   extra=["toolchain/shims/sfat32/sl_vfat.cpp", "toolchain/shims/sfat32/sl_dir.cpp", "toolchain/shims/sfat32/sl_mnt.cpp"]),
    # tcpip/ethernet ibys put in a ROM, server side. c32start reads the .cmi files, the root
    # server (c32exe) loads the CPMs (esocksvr, ...), ESOCK loads tcpip6.prt + the ethernet NIF.
    **{k: dict(mmp=f"{CFW}/{p}", **kw) for k, p, kw in [
        ("c32start", "commsprocess/commsrootserverconfig/configurator/group/c32start.mmp", {}),
        ("c32exe", "commsprocess/commsrootserverconfig/group/C32EXE.MMP", {}),
        ("c32root", "commsprocess/commsrootserverconfig/group/c32root.mmp", {}),
        ("procrootsrv", "commsfwsupport/commselements/rootserver/group/rootserver.mmp", {}),
        ("procroot", "commsfwsupport/commselements/rootserver/group/procroot.mmp", {}),
        ("commsfw", "commsfwsupport/commselements/commsfw/group/commsfw.mmp", {}),
        ("cflog", "commsfwsupport/commselements/commsfw/group/cflog.mmp", {}),
        ("factories", "commsfwsupport/commselements/factories/group/factories.mmp", {}),
        ("meshmachine", "commsfwsupport/commselements/meshmachine/group/meshmachine.mmp", {}),
        ("netmsg", "commsfwsupport/commselements/MsgParser/group/NETMSG.mmp", {}),
        ("netinterfaces", "commsfwsupport/commselements/NetInterfaces/group/NetInterfaces.mmp", {}),
        ("netmessages", "commsfwsupport/commselements/NetMessages/group/NetMessages.mmp", {}),
        ("netmeta", "commsfwsupport/commselements/NetMeta/group/NetMeta.mmp", {}),
        ("netsubscribe", "commsfwsupport/commselements/NetSubscribe/group/NetSubscribe.MMP", {}),
        ("nodemessages", "commsfwsupport/commselements/nodemessages/group/nodemessages.mmp", {}),
        ("responsemsg", "commsfwsupport/commselements/ResponseMsg/group/ResponseMsg.mmp", {}),
        ("serverden", "commsfwsupport/commselements/serverden/group/serverden.mmp", {}),
        ("netstsrv", "commsfwsupport/commselements/StartServer/group/NETStSrv.mmp", {}),
        ("netsm", "commsfwsupport/commselements/StateMachine/group/NETSM.mmp", {}),
        ("virtualconstructors", "commsfwsupport/commselements/virtualconstructors/group/virtualconstructors.mmp", {}),
        ("commsdat", "commsfwtools/preparedefaultcommsdatabase/group/CommsDat.MMP",   # delta: toolchain/shims/commsdat_gcc
         dict(drop=["CommsDatSessionImpl.cpp"], extra=["toolchain/shims/commsdat_gcc/CommsDatSessionImpl.cpp"],
              flags=["-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.commsfw/commsfwtools/preparedefaultcommsdatabase/src")])),
        ("ced", "commsfwtools/preparedefaultcommsdatabase/Tools/ced/group/ced.mmp", {}),
        ("ceddump", "commsfwtools/preparedefaultcommsdatabase/Tools/ceddump/group/ceddump.mmp", {}),
        ("commdb", "commsconfig/commsdatabaseshim/commdbshim/group/commdb.mmp", {}),
        ("commsbufs", "commsfwutils/commsbufs/group/commsbufs.mmp", {}),
        ("mbufmgr", "commsfwutils/commsbufs/group/mbufmgr.mmp", {}),
        ("mbufmgrimpl", "commsfwutils/commsbufs/group/mbufmgrimpl.mmp", {}),
        ("messageintercept", "commsfwtools/commstools/messageinterceptregister/group/messageintercept.mmp", {}),
        ("esocksvr", "datacommsserver/esockserver/group/ESockSvr.MMP", {}),
        ("esock_api_ext", "datacommsserver/esockserver/api_ext/group/api_ext.mmp", {}),
        ("commsdataobjects", "datacommsserver/esockserver/commsdataobjects/group/commsdataobjects.mmp", {}),
        ("commsdataobjectsecom", "datacommsserver/esockserver/commsdataobjects/group/commsdataobjectsecom.mmp", {}),
        ("connservparams", "datacommsserver/esockserver/connserv_params/group/connservparams.mmp", {}),
        ("subconparams", "datacommsserver/esockserver/subcon_params/group/subconparams.mmp", {}),
        ("esockmessages", "datacommsserver/esockserver/esock_messages/group/ESockMessages.mmp", {}),
        ("esockmessagesimpl", "datacommsserver/esockserver/esock_messages/group/ESockMessagesImpl.mmp", {}),
        ("esock_params", "datacommsserver/esockserver/esock_params/group/esock_params.mmp", {}),
        ("eintsock_transport", "datacommsserver/esockserver/eintsock_transport/group/eintsock_transport.mmp", {}),
        ("coreproviders", "datacommsserver/esockserver/CoreProviders/group/coreproviders.mmp", {}),
        ("coreprovidersecom", "datacommsserver/esockserver/CoreProviders/group/coreprovidersecom.mmp", {}),
        ("mobilitycoreproviders", "datacommsserver/esockserver/MobilityCoreProviders/group/mobilitycoreproviders.mmp", {}),
        ("simpleselectorbase", "datacommsserver/esockserver/simpleselectorbase/group/simpleselectorbase.mmp", {}),
        ("upscoreproviders", "datacommsserver/esockserver/UpsCoreProviders/group/upscoreproviders.mmp", {}),
        # the reference (ini-file) dialog server; an S60 ROM ships ipconnmgmt's AGENTDIALOG.DLL instead ("agentdialog")
        ("agentdialog_symbian", "datacommsserver/networkingdialogapi/default/agentdialog.mmp", {}),
    ]},
    **{k: dict(mmp=f"{NET}/{p}", **kw) for k, p, kw in [
        ("nifman", "linklayercontrol/networkinterfacemgr/group/NIFMAN.MMP", {}),
        ("agentpr", "linklayercontrol/networkinterfacemgr/group/agentpr.mmp", {}),
        ("agentprcore", "linklayercontrol/networkinterfacemgr/group/agentprcore.mmp", {}),
        ("netcfgext", "linklayercontrol/networkinterfacemgr/netcfgext/group/netcfgext.mmp", {}),
        # (NetCfgExtnBase.mmp is a dead leftover: its NetCfgExtnBase/src is gone, the code lives in netcfgext)
        ("genericscprparams", "linklayercontrol/genericscprparameters/group/genericscprparams.mmp", {}),
        ("nullagt", "linklayercontrol/nullagt/group/nullagt.mmp", dict(rom="nullagt.agt")),
        # Ethbase.cpp: the Ethernet header needs no network buffer of its own; an empty pool ended TCP connections
        ("ethint", "linklayerprotocols/ethernetnif/group/ethproto.mmp", dict(rom="ethint.nif", drop=["Ethbase.cpp"],
                                                                          extra=["toolchain/shims/ethint_fix/Ethbase.cpp"])),
        ("ether802", "linklayerprotocols/ethernetnif/group/ether802.mmp", {}),
        # CardDll.cpp: a received frame waits a moment for a network buffer instead of being dropped at once
        ("etherpkt", "linklayerprotocols/ethernetnif/group/EtherPkt.mmp", dict(rom="etherpkt.drv", drop=["CardDll.cpp", "CardIo.cpp"],
                                                                            extra=["toolchain/shims/etherpkt_fix/CardDll.cpp", "toolchain/shims/etherpkt_fix/CardIo.cpp"])),
        # iface.cpp: the GCCE 3.4 workaround hard-codes three class offsets under __GCCE__; GCC 14's layout differs and
        ("tcpip6", "networkprotocols/tcpipv4v6prt/group/tcpip6.mmp", dict(rom="tcpip6.prt", drop=["iface.cpp", "tcp_sap.cpp"],
                                                                        # tcp_sap.cpp: data a program has not read yet survives the end of the connection
                                                                        extra=["toolchain/shims/tcpip6_gcc/iface.cpp", "toolchain/shims/tcpip6_gcc/tcp_sap.cpp"])),
        ("inhook6", "networkprotocols/iphook/inhook6/group/inhook6.mmp", {}),
        ("ipeventtypes", "networkprotocols/ipeventnotifier/IPEventTypes/group/IPEventTypes.MMP", {}),
        # the DHCP unicast translator (ESOCK protocol "ipen", ip.ipeventnotifier.esk): its forward hook turns a DHCP
        # reply unicast to a not-yet-assigned address (dnsmasq routers) into a broadcast, else tcpip6 drops it (W4,
        ("ipeventfactory", "networkprotocols/ipeventnotifier/IPEventFactory/group/IPEventFactory.mmp", {}),
        ("ipeventnotifier", "networkprotocols/ipeventnotifier/group/ipeventnotifier.mmp", dict(rom="ipeventnotifier.prt")),
        ("ipproto", "networkcontrol/ipnetworklayer/group/ipproto.mmp", {}),
        ("addressinfo", "networkcontrol/ipnetworklayer/addressinfohook/group/addressinfohook.mmp", dict(rom="addressinfo.prt")),
        # (ipcpr/ipscpr = the legacy pre-iptransport providers: not in the real Syborg ROM,
        # stemkit/original/syborg.tmp1.oby, which is this board's ground truth for the comms file set)
        ("iptransport", "networkcontrol/iptransportlayer/group/iptransport.mmp", {}),
        # ipcpr_states.cpp: the send window of TCP by bearer, as the release has it for receiving (os/config/cenrep/101F6D4A.txt)
        ("iptransportimpl", "networkcontrol/iptransportlayer/group/iptransportimpl.mmp",
         dict(sf_layout=True, drop=["ipcpr_states.cpp"], extra=["toolchain/shims/iptransport_fix/ipcpr_states.cpp"])),
        ("iptransportmanagement", "networkcontrol/iptransportlayer/group/iptransportmanagement.mmp", {}),
        ("ipaddrinfoparams", "networkcontrol/iptransportlayer/ipaddrinfoparams/group/ipaddrinfoparams.mmp", {}),
        ("pfqoslib", "networkcontrol/pfqoslib/group/pfqoslib.mmp", {}),
        ("qoslib", "networkcontrol/qoslib/group/qoslib.mmp", {}),
        ("netups", "networkcontrol/commsuserpromptmgr/group/netups.mmp", {}),
        ("dnd", "tcpiputils/dnd/group/dndexe.mmp", {}),
        ("dhcpserv", "tcpiputils/dhcp/group/DHCPServ.mmp", {}),
        ("netcfgextndhcp", "tcpiputils/dhcp/group/NetCfgExtnDhcp.mmp", {}),
        ("dnsproxyclient", "networkprotocols/dnsproxy/dnsproxyclient/group/dnsproxyclient.mmp", {}),
        ("punycodeconverter", "tcpiputils/punycodeconv/group/punycodeconverter.mmp", {}),
    ]},
    # ... and the libraries it names from other packages
    "shimnotifiercli": dict(mmp=f"{CFW}/commsconfig/commsdatabaseshim/commdbshim/Notifier/group/ShimNotifierCli.mmp"),
    # error WITHOUT touching the status; ApEngine's CActiveApDbNotifier ignores the return, SetActive()s a status
    "shimnotifiersvr": dict(mmp=f"{CFW}/commsconfig/commsdatabaseshim/commdbshim/Notifier/group/ShimNotifierSvr.MMP"),
    "comsdbgutil": dict(mmp=f"{PDATA}/traceservices/commsdebugutility/group/commsdebugutility.mmp"),
    "logwrap": dict(mmp=f"{PDATA}/loggingservices/eventlogger/group/LOGWRAP.MMP",
                    # texts end at the length of their database column, whatever the heap rounds a buffer to
                    drop=["logevent.cpp"], extra=["toolchain/shims/eventlogger_board/logevent.cpp"]),
    "upsclient": dict(mmp="oss.FCL.sf.os.security/authorisation/userpromptservice/server/source/upsclient/upsclient.mmp"),
    "dial": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyutils/dial/group/DIAL.MMP"),
    "etelpckt": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserver/etelpacketdata/group/etelpckt.mmp"),
    "umtsif": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyprotocols/gprsumtsqosinterface/group/UmtsIf.mmp"),
    "qosextnapi": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyprotocols/qosextnapi/group/qosextnapi.mmp"),
    # TLS path the browser needs). SYMBIAN_CRYPTOSPI is on -> the weakcryptospi flavour, as the real
    # Syborg ROM ships it: cryptography.dll is weak_cryptography.dll (crypto.mmp, cryptography_eka2.def)
    # and it and cryptospi.dll import each other; softwarecrypto.dll is the SPI's software plug-in.
    **{k: dict(mmp=f"oss.FCL.sf.os.security/{p}", **kw) for k, p, kw in [
        ("cryptospi", "crypto/weakcryptospi/group/cryptospi.mmp", {}),
        # <= 56 bits, RSA <= 512: TCrypto::IsSymmetricWeakEnoughL leaves KErrKeyNotWeakEnough); real phones ship the
        # strong one. Weak broke WPA2 (eapol's AES key unwrap of the GTK: "Probably weak crypto library installed",
        ("cryptography", "crypto/weakcryptospi/group/crypto.mmp", dict(rom="cryptography.dll", defs=["CRYPTO_STRONG_BUILD"])),
        ("hash", "crypto/weakcryptospi/group/hash.mmp", {}),
        ("random", "crypto/weakcryptospi/group/random.mmp", {}),
        ("pbe", "crypto/weakcryptospi/group/pbe.mmp", {}),
        ("cryptospisetup", "crypto/weakcryptospi/group/cryptospisetup.mmp", {}),
        ("softwarecrypto", "cryptoplugins/cryptospiplugins/group/softwarecrypto.mmp", {}),
        ("asn1", "cryptoservices/certificateandkeymgmt/asn1/asn1.mmp", {}),
        ("crypto", "cryptoservices/certificateandkeymgmt/crypto/certman_crypto.mmp", {}),
        ("x500", "cryptoservices/certificateandkeymgmt/x500/X500.mmp", {}),
        # certificates with elliptic-curve keys (a third of the authorities of today) can be read and shown
        ("x509", "cryptoservices/certificateandkeymgmt/x509/X509.mmp",
         dict(drop=["x509cert.cpp"], extra=["toolchain/shims/x509_ec/x509cert.cpp"])),
        ("wtlscert", "cryptoservices/certificateandkeymgmt/wtlscert/wtlscert.mmp", {}),
        ("pkixcertbase", "cryptoservices/certificateandkeymgmt/pkixcertbase/pkixcertbase.mmp", {}),
        ("pkixcert", "cryptoservices/certificateandkeymgmt/pkixCert/PKIXCert.mmp", {}),
        ("certstore", "cryptoservices/certificateandkeymgmt/certstore/certstore.mmp", {}),
        ("asnpkcs", "cryptoservices/asnpkcs/group/asnpkcs.mmp", {}),
        ("ctframework", "cryptomgmtlibs/cryptotokenfw/group/CTFramework.mmp", {}),
        ("ctfinder", "cryptomgmtlibs/cryptotokenfw/group/CTFinder.mmp", {}),
        ("fstokencli", "cryptoservices/filebasedcertificateandkeystores/group/fstokencli.mmp", {}),
        ("fstokenshared", "cryptoservices/filebasedcertificateandkeystores/group/fstokenshared.mmp", {}),
        # + the image's certificate authorities in the store, the user's changes to them for TLS (romroots.cpp); RSA-PSS
        # signatures for client certificates (OpenedKeys.cpp)
        ("fstokenserver", "cryptoservices/filebasedcertificateandkeystores/group/fstokenserver.mmp",
         dict(drop=["filecertstore.cpp", "CCertStoreConduit.cpp", "CFSCertAppsServer.cpp", "OpenedKeys.cpp"], incs_first=["toolchain/shims/fstoken_trust"], arm_incs_first=True,
              extra=["toolchain/shims/fstoken_trust/" + f for f in ("filecertstore.cpp", "CCertStoreConduit.cpp", "CFSCertAppsServer.cpp", "OpenedKeys.cpp", "romroots.cpp")],
              libs=["x500.lib", "hash.lib"])),
        ("filecertstoreplugin", "cryptoservices/filebasedcertificateandkeystores/group/filecertstoreplugin.mmp", {}),
        ("filekeystoreplugin", "cryptoservices/filebasedcertificateandkeystores/group/filekeystoreplugin.mmp", {}),
        ("sectcbutil", "cryptomgmtlibs/securityutils/group/sectcbutil.mmp", {}),
        # the file token server's resources (fstokenserver.rsg + its .rsc): data only
        ("securityconfig", "securityanddataprivacytools/securityconfig/group/securityconfig.mmp", dict(rsc_only=True)),
    ]},
    # also the browser's transport later)
    "http": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/httptransportfw/group/http.mmp"),
    "etel": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserver/etelserverandcore/group/ETEL.MMP"),
    # bind to ESock_Main timed out (60 s) and held StartC32 -- so the UI server -- for a minute every boot
    "gsmu": dict(mmp="oss.FCL.sf.os.cellularsrv/smsprotocols/smsstack/gsmu/group/gsmu.mmp"),
    "smsu": dict(mmp="oss.FCL.sf.os.cellularsrv/smsprotocols/smsstack/smsu/group/smsu.mmp"),
    "smsprot": dict(mmp="oss.FCL.sf.os.cellularsrv/smsprotocols/smsstack/smsprot/Group/SMSPROT.mmp", rom="smsprot.prt"),   # T1 debugging: add incs_first=["toolchain/shims/ost_rdebug"] to print its OST traces to the serial log
    "wapprot": dict(mmp="oss.FCL.sf.os.cellularsrv/smsprotocols/smsstack/wapprot/Group/wapprot.mmp", rom="wapprot.prt"),
    # server, etel.cmi) + the S60 common TSY behind phonetsy.tsy (the module S60 loads by name) + the
    # licensee TSY STUB as licenseetsy.dll (a phone with no modem) + the SIM ATK stub as simatktsy.dll
    "phonetsy": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/common_tsy/phonetsy/group/phonetsy.mmp", rom="phonetsy.tsy", flags=API_REF_LAST),
    "commontsy": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/common_tsy/commontsy/group/commontsy.mmp", flags=API_REF_LAST),
    "licenseetsy": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/licensee_tsy_stub/group/licenseetsy.mmp", rom="licenseetsy.dll",
                        drop=["cmmmockmesshandler.cpp"], extra=["toolchain/shims/licenseetsy_board/cmmmockmesshandler.cpp"], libs=["bafl.lib", "cmmanager.lib", "hash.lib", "efsrv.lib"],   # bafl: CDesC; cmmanager: the packet-data APN (pheltsy_data.h); hash + efsrv: the lock code (pheltsy_lock.h)
                        # for registration/operator/signal; needs the MODEM=1 kernel; without it the fake modem is unchanged
                        defs=(["PHE_LTSY"] if os.environ.get("PHELTSY") == "1" else []),
                        flags=["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.API_REF.Public_API/epoc32/include/mw"),   # cmmanager.h (pheltsy_data.h)
                               "-iquote", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/licensee_tsy_stub/src"),
                               "-iquote", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/licensee_tsy_stub/traces")],
                        **{"def": "oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/licensee_tsy_stub/eabi/licenseetsyu.def"}),
    # kernelhwsrv/kernel/eka/compsupp mmps, built with GCC. The BUILTIN entries of the same names stay the link-time
    # providers (their .def = the frozen ordinals these DLLs export)
    "scppnwdl": dict(arm_only=True, arm32_only=True, mmp=KHS + "symcpp/scppnwdl.mmp",
                 own_newdel=True,
                 # the compilers' own pre-include (GCCE/RVCT preinclude symcpp.h: std::nothrow_t + the nothrow overloads)
                 flags=["-include", os.path.join(SYMBIAN, "symbian-2010", KHS, "symcpp/symcpp.h")], **{"def": KHS + "eabi/scppnwdlu.def"}),
    # drtaeabi: ARM's EHABI reference sources + the Symbian glue of the release, built with GCC (src/phorepoc/compsupp/
    # are libsupc++'s / libgcc's. eh_dll: the DLL itself uses C++ exceptions (try/catch in __cxa_end_catch)
    "drtaeabi": dict(arm_only=True, arm32_only=True, mmp=os.path.join(OS_ROOT, "src/phorepoc/compsupp/drtaeabi.mmp"), eh_dll=True, rtti=True, own_newdel=True,
                     own_rtti_rt=True, own_crt=True, gcc_exports=True, allow_wsd=True,
                     supcxx_drop=["new_*.o", "del_*.o"],
                     flags=["-include", os.path.join(OS_ROOT, "src/phorepoc/compsupp/symaehabi/compsupp_pre.h")],
                     **{"def": KHS + "eabi/drtaeabiu.def"}),
    # dfpaeabi: the release's mmp is no_extras.cpp + RVCT's f_t_p.l; the soft-float helpers here are libgcc's
    "dfpaeabi": dict(mmp=KHS + "rvct/dfpaeabi.mmp", gcc_exports=True, rtti=False, **{"def": KHS + "eabi/dfpaeabiu.def"}),
    # drtrvct2_2: the RVCT 2.2 runtime applications built with RVCT 2.2 import (src/phorepoc/compsupp/drtrvct2_2.cpp)
    "drtrvct2_2": dict(arm_only=True, arm32_only=True, mmp=os.path.join(OS_ROOT, "src/phorepoc/compsupp/drtrvct2_2.mmp"), own_newdel=True, rtti=False,
                       flags=["-include", os.path.join(SYMBIAN, "symbian-2010", KHS, "symcpp/symcpp.h")],
                       **{"def": KHS + "eabi/drtrvct2_2u.def"}),
    # dfprvct2_2: the RVCT 2.2 floating-point runtime (the release links ARM's proprietary fplib; ours is written from its
    # behaviour: src/phorepoc/compsupp/dfprvct2_2.cpp). The 40 ordinals of the release's dfprvct2_2u.def
    "dfprvct2_2": dict(arm_only=True, arm32_only=True, mmp=os.path.join(OS_ROOT, "src/phorepoc/compsupp/dfprvct2_2.mmp"), rom="dfprvct2_2.dll", rtti=False,
                       **{"def": KHS + "eabi/dfprvct2_2u.def"}),
    "simatktsy": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/simatk_tsy_stub/group/simatktsy.mmp", rom="simatktsy.dll",
                      **{"def": "oss.FCL.sf.os.cellularsrv/telephonyserverplugins/licenseetsystub/simatk_tsy_stub/eabi/SIMATKTSYu.def"}),
    # sysutil's setup process: publishes the device-type attributes (+ version texts) as P&S the first
    # time a client asks (CDeviceTypeInformation launches it) -- CTSY's GetPhoneId reads them first
    "sysutilsetup": dict(mmp="oss.FCL.sf.os.devicesrv/commonservices/sysutil/group/sysutilsetup.mmp"),
    "hwrmpowerclient": dict(mmp="oss.FCL.sf.os.devicesrv/resourcemgmt/hwresourcesmgr/power/group/HWRMPowerClient.mmp"),
    # the common TSY's system-state plug-in (ECOM 0x102859CD): CTSY creates it at phone construction
    "ctsysystemstateplugin": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserverplugins/common_tsy/systemstateplugin/group/ctsysystemstateplugin.mmp", flags=API_REF_LAST),
    "etelmm": dict(mmp="oss.FCL.sf.os.cellularsrv/telephonyserver/etelmultimode/group/etelmm.mmp"),
    "logcli": dict(mmp=f"{PDATA}/loggingservices/eventlogger/group/LOGCLI.MMP",
                   drop=["logtype.cpp"], extra=["toolchain/shims/eventlogger_board/logtype.cpp"]),   # an event type's description ends at its column
    # the log engine server (CLogClient connects at construction: Logs exited -1 without it) +
    # its contacts-matching plug-in
    "logserv": dict(mmp=f"{PDATA}/loggingservices/eventlogger/group/logserv.mmp",
                    drop=["logadd.cpp"], extra=["toolchain/shims/eventlogger_board/logadd.cpp"]),   # the same for a name from the contacts
    "logcntmodel": dict(mmp=f"{PDATA}/loggingservices/eventlogger/group/logcntmodel.mmp"),
    "comsdbgsvr": dict(mmp=f"{PDATA}/traceservices/commsdebugutility/group/comsdbgsvrdll.mmp"),
    "ipcstream": dict(mmp="oss.FCL.sf.os.security/cryptomgmtlibs/securitycommonutils/group/ipcstream.mmp"),
    "scsclient": dict(mmp="oss.FCL.sf.os.security/cryptomgmtlibs/securitycommonutils/group/scsclient.mmp"),
    "calendar": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/application/group/Calendar.mmp"),   # the root
    "calencontroller": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/controller/group/calencontroller.mmp"),   # <- Calendar.mmp; ALSO: oss.FCL.sf.app.organizer/calendarui/controller/group/calencontroller.mmp
    "calencustomisationmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/customisationmanager/group/calencustomisationmanager.mmp"),   # <- calencontroller; ALSO: oss.FCL.sf.app.organizer/calendarui/customisationmanager/group/calencustomisationmanager.mmp
    "calenglobaldata": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/globaldata/group/CalenGlobalData.mmp"),   # <- calencustomisationmanager; ALSO: oss.FCL.sf.app.organizer/calendarui/globaldata/group/CalenGlobalData.mmp
    "caleninterimutils2": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarengines/caleninterimutils/group/CalenInterimUtils2.mmp",
        drop=["CalenInterimUtils2Impl.cpp"], extra=["src/phorepoc/calendar/CalenInterimUtils2Impl.cpp"], libs=["hash.lib"]),   # MD5 of an entry's UID from hash.dll, not from OpenSSL 0.9.8; <- calenglobaldata; ALSO: oss.FCL.sf.app.organizer/calendarengines/caleninterimutils/group/CalenInterimUtils2.mmp
    "calinterimapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/pimappservices/calendar/group/calinterimapi.mmp"),   # <- caleninterimutils2; ALSO: oss.FCL.sf.app.organizer/pimappservices/calendar/group/calinterimapi.mmp
    "agnmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/pimappservices/calendar/group/agnmodel.mmp"),   # <- calinterimapi; ALSO: oss.FCL.sf.app.organizer/pimappservices/calendar/group/agnmodel.mmp
    "libcrypto": dict(mmp="oss.FCL.sf.os.ossrv/ssl/libcrypto/group/libcrypto.mmp", cdriver=True, defs=["__SOFTFP="]),   # <- caleninterimutils2
    "libdl": dict(mmp="oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/libdl/group/libdl.mmp"),   # <- libcrypto
    "calenimp": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarengines/calenimp/group/CalenImp.mmp"),   # <- calenglobaldata; ALSO: oss.FCL.sf.app.organizer/calendarengines/calenimp/group/CalenImp.mmp
    "calencommonutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/commonutils/group/commonutils.mmp"),   # <- calenglobaldata; ALSO: oss.FCL.sf.app.organizer/calendarui/commonutils/group/commonutils.mmp
    "mnclientlib": dict(mmp="oss.FCL.sf.mw.locationsrv/locationmapnavfw/library/group/mnclientlib.mmp"),   # <- calencommonutils
    "eposlandmarks": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/clientlib/group/EPos_LandmarksClientLibrary.mmp"),   # <- mnclientlib
    "sisregistryclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisregistryclient.mmp", **_SWISEC),   # <- mnclientlib
    "siscontroller": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/siscontroller.mmp"),   # <- sisregistryclient
    "securitymanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/securitymanager.mmp"),   # <- siscontroller
    "ocsp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/ocsp/group/ocsp.mmp"),   # <- securitymanager; ALSO: oss.FCL.sf.mw.securitysrv/pkiutilities/ocsp/group/ocsp.mmp
    "ocspcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/ocsp/group/ocspcommon.mmp"),   # <- ocsp; ALSO: oss.FCL.sf.mw.securitysrv/pkiutilities/ocsp/group/ocspcommon.mmp
    "secsettingsclient": dict(mmp="oss.FCL.sf.os.security/cryptomgmtlibs/securityutils/group/secsettingsclient.mmp"),   # <- ocspcommon
    "ocspsupportclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/ocspsupportclient.mmp"),   # <- securitymanager
    "swicertstore": dict(mmp="oss.FCL.sf.os.security/cryptoservices/certificateandkeymgmt/swicertstore/swicertstore.mmp"),   # <- securitymanager
    "uissclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/uissclient.mmp"),   # <- securitymanager
    "devinfosupportclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/devinfosupportclient.mmp"),   # <- securitymanager
    "devinfosupportcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/devinfosupportcommon.mmp"),   # <- devinfosupportclient
    "plan": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/plan.mmp", **_SWISEC),   # <- sisregistryclient
    "integrityservices": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/integrityservices.mmp"),   # <- sisregistryclient
    "swidataprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/swidataprovider.mmp"),   # <- sisregistryclient
    # Without the SIS registry server, RSisRegistrySession::Connect fails (-1) -> Calendar's Day view (map-provider
    # check in its container build, mnclientlib) left and the populator ran on a NULL container (KERN-EXEC 3).
    "sisregistryserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisregistryserver_legacy.mmp",   # bld.inf's non-USIF server
                              drop=["sisregistrycache.cpp"], extra=["src/phorepoc/swi/oss.FCL.sf.mw.appinstall-group/sisregistrycache.cpp"]),   # mkswi.py: a firmware update drops ROM entries without a stub
    "sisregistryhelperserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisregistryhelperserver.mmp"),
    "installserver": dict(mmp=os.path.join(OS_ROOT, "src/phorepoc/swi/oss.FCL.sf.mw.appinstall-group/installserver.mmp")),
    "sislauncherserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sislauncherserver.mmp",
                              drop=["sislauncherserver.cpp", "sislaunchersession.cpp"],   # mkswi.py: a program that starts at the same moment ends no installation
                              extra=["src/phorepoc/swi/oss.FCL.sf.mw.appinstall-group/sislauncherserver.cpp", "src/phorepoc/swi/oss.FCL.sf.mw.appinstall-group/sislaunchersession.cpp"]),
    "sislauncherclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sislauncherclient.mmp"),
    "sishelper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sishelper.mmp"),
    "uiss": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/uiss.mmp"),
    "sisxfile": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisfile.mmp"),
    "sisresult": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisresult.mmp"),
    "cafdataprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/cafdataprovider.mmp"),
    "ocspsupport": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/ocspsupport.mmp"),
    "ocsptransport": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/ocsp/transport/ocsptransport.mmp"),
    "secutil": dict(mmp="oss.FCL.sf.os.security/cryptomgmtlibs/securityutils/group/secutil.mmp"),
    "httputils": dict(mmp="oss.FCL.sf.mw.netprotocols/applayerprotocols/httptransportfw/group/httputils.mmp"),
    "devinfosupport": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/devinfosupport.mmp"),
    "backuprestore": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/backuprestore.mmp"),
    "pkgremover": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/pkgremover.mmp"),
    # KSisxRecognizerConst at the value a phone ROM patches in (certain of .sisx too; src/phorepoc/swi/sisxrecognizer)
    "recsisx": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/sisxrecognizer.mmp",
                    drop=["patchdata.cpp"], extra=["src/phorepoc/swi/sisxrecognizer/patchdata.cpp"]),
    "swisidchecker": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/group/swisidchecker.mmp"),
    "swiobserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/source/swiobserver/group/swiobserver.mmp"),
    "swiobserverclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/source/swiobserver/group/swiobserverclient.mmp"),
    "swiobservedinfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/source/swiobserver/group/swiobservedinfo.mmp"),
    "swiobserverplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/source/swiobserver/group/swiobserverplugin.mmp"),
    "upsobserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/installationservices/swi/source/upsswiobsplugin/group/upsobserver.mmp"),
    # authorise every send (service 0x2000BB6C); without it CSmsOutboxSend::StartL leaves and a message from the editor is never sent.
    "upsserver": dict(mmp="oss.FCL.sf.os.security/authorisation/userpromptservice/server/source/upsserver/upsserver.mmp",
                      # OURS: the SMS service's policy (the product's is licensee data): silent accept -- config/ups/
                      rom_data=[r"private\10283558\policies\ups_1000484b_2000bb6c.rsc=config/ups/ups_1000484b_2000bb6c.rsc"]),
    "upsdb": dict(mmp="oss.FCL.sf.os.security/authorisation/userpromptservice/database/group/upsdb.mmp"),
    "upspolicies": dict(mmp="oss.FCL.sf.os.security/authorisation/userpromptservice/policies/group/upspolicies.mmp"),
    "upsmanagement": dict(mmp="oss.FCL.sf.os.security/authorisation/userpromptservice/server/source/upsclient/upsmanagement.mmp"),
    "scsserver": dict(mmp="oss.FCL.sf.os.security/cryptomgmtlibs/securitycommonutils/group/scsserver.mmp"),
    "swidaemon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/daemon.mmp"),
    "swinstsvrui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstSvrUI.mmp"),
    "swinstcommonui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstCommonUI.mmp"),
    "swinsttaskmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstTaskManager.mmp"),
    "swinstfiletask": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstFileTask.mmp"),
    "swinstlogtask": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstLogTask.mmp"),
    "swinststartuptask": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SWInstStartupTask.mmp"),
    "sisxui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppinstUi/group/SisxUI.mmp"),
    "x509certnameparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/x509certnameparser/group/X509CertNameParser.mmp"),
    # failure" query the TLS drop-in raises for a certificate that fails verification -- and the device token
    # server behind their trusted-sites store ("accept permanently")
    "certmanuiplugin": dict(drop=["CertmanuiCertificateHelper.cpp", "CertmanuicontainerTrust.cpp", "CertmanuiviewTrust.cpp"],
                            extra=["toolchain/shims/certmanui_ec/CertmanuiCertificateHelper.cpp",
                                   "toolchain/shims/certmanui_ec/CertmanuicontainerTrust.cpp", "toolchain/shims/certmanui_ec/CertmanuiviewTrust.cpp"],
                            rsc_incs=["toolchain/shims/certmanui_ec/loc"],
                            incs_first=["toolchain/shims/x509_ec"], arm_incs_first=True, libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/CertmanUi/GROUP/CertmanuiPlugin.mmp"),   # certmanui.rsg <- ctsecdialogimpl
    # Control Panel entries the apps and services already in the image lack (RCL_3, S^3 Avkon): Security > Security
    # module, Device encryption; Date & time; Profiles/Tones; the Messaging, Calendar and Logs settings
    "secmodui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/SecModUI/group/SecModUIPlugin.mmp"),
    "devencgsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.files/deviceencryption/DevEncGsPlugin/group/devencgsplugin.mmp"),
    "clkdatetimeviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/clock2/clockui/plugins/datetimeviewplugin/group/clkdatetimeviewplugin.mmp"),
    "gsprofilesplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.profile/profilesapplication/Profiles/GSProfilesPlugin/group/GSProfilesPlugin.mmp"),
    # Control Panel > Personal > Tones (the tones of the active profile): the only entry of that folder, which was an empty page without it
    "profilesgstonesplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.profile/profilesapplication/Profiles/ProfilesGSTonesPlugin/group/ProfilesGSTonesPlugin.mmp",
                          # stale mmp lines: the class moved to profilesettingsview.dll, which exports it; the no-DRM variant beside the DRM one
                          drop=["CProfileNaviPaneContainer.cpp", "CProfilesGSTonesPluginSettingsHandlerDrmEmpty.cpp"]),
    "mcesettingsgsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/mcesettings/mcesettingsgsplugin/group/MceSettingsGSPlugin.mmp"),
    "calengsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/settings/GsPlugin/group/calengsplugin.mmp"),
    "logsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/logsui/group/LogsPlugin.mmp"),
    # Not tzlocalizationrscfactory (tzservices' sample city list): it writes the same files as clockapp, resource/timezonelocalization/
    # timezones.rsc and timezonegroups.rsc, with other zone ids than Clock's tzdb.dbz (zone 2800: London there, Antananarivo here)
    "ctsecdialogimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/CTSecurityDialogs/Group/CTSecDialogImpl.mmp",
                            allow_wsd=True),   # 12 B: a block-scope _LIT GCC puts in .data (the DLL lives in eiksrv only)
    "ctsecdlgnotifier": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/CTSecurityDialogs/Group/CTSecDlgNotifier.mmp"),
    "ctsecdlgs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/CTSecurityDialogs/Group/CTSecDlgs.mmp"),
    "devtokenshared": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenShared.mmp"),
    "devtokenclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenClient.mmp"),
    "devtokenserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenServer.mmp"),
    "devtokenkeystoreplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenKeyStorePlugin.mmp"),
    "devtokendevcertstoreplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenDevCertStorePlugin.mmp"),
    "devtokentrusrvcertstoreplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/DeviceToken/Group/DevTokenTruSrvCertStorePlugin.mmp"),
    "drmlicensemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/omadrm/drmlicensemanager/group/DRMLicenseManager.mmp"),
    # the Application manager (Settings > Installations) + its runtime plug-ins
    "appmngr2": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/group/appmngr2.mmp",
                     drop=["appmngr2scanner.cpp"], extra=["toolchain/shims/appmngr2_fix/appmngr2scanner.cpp"]),
    "appmngr2pluginapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstall_plat/appmngr2runtimeapi/group/appmngr2pluginapi.mmp"),
    "appmngr2gsinstalledplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/group/appmngr2gsinstalledplugin.mmp"),
    "appmngr2gsinstfilesplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/group/appmngr2gsinstfilesplugin.mmp"),
    "appmngr2gssettingsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/group/appmngr2gssettingsplugin.mmp"),
    "swinstadapter": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/group/swinstadapter.mmp"),
    "appmngr2sisxplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/Sisx/group/appmngr2sisxruntime.mmp"),
    "appmngr2widgetplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appinstall/appinstaller/AppMngr2/Widget/group/appmngr2widgetruntime.mmp"),
    "missedalarmstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/alarmengines/missedalarmstore/group/missedalarmstore.mmp"),   # <- calenglobaldata; ALSO: oss.FCL.sf.app.organizer/alarmengines/missedalarmstore/group/missedalarmstore.mmp
    "calensettingsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/settings/settingsui/group/calensettingsui.mmp"),   # <- calencustomisationmanager; ALSO: oss.FCL.sf.app.organizer/calendarui/settings/settingsui/group/calensettingsui.mmp
    "calenviews": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/views/group/calenviews.mmp"),   # <- calencontroller; ALSO: oss.FCL.sf.app.organizer/calendarui/views/group/calenviews.mmp
    "multicaluidialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/multicaluidialog/group/multicaluidialog.mmp"),   # <- calenviews; ALSO: oss.FCL.sf.app.organizer/calendarui/multicaluidialog/group/multicaluidialog.mmp
    # GCC deltas (member-function pointers without &Class::): toolchain/shims/gesturehelper_gcc
    "gesturehelper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/gesturehelper/group/gesturehelper.mmp",
                          flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/gesturehelper/src")],
                          drop=["gesturehelperimpl.cpp", "gesturerecogniser.cpp"],
                          extra=["toolchain/shims/gesturehelper_gcc/gesturehelperimpl.cpp",
                                 "toolchain/shims/gesturehelper_gcc/gesturerecogniser.cpp"]),   # <- calenviews
    "cfclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfclient.mmp"),   # <- calencontroller; ALSO: oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfclient.mmp
    "cfservices": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfservices.mmp"),
    # Event.Orientation from the orientation channel; orientationactionplugin sends akncapserver the hardware-state key
    "cfserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfserver.mmp"),
    "cfscriptengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfscriptengine.mmp"),
    "cfcontextsourcemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfcontextsourcemanager.mmp"),
    "cfcontextsourcesettingsmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfcontextsourcesettingsmanager.mmp"),
    "cfactivatorengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfactivatorengine.mmp"),
    "cfoperationpluginservices": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfoperationpluginservices.mmp"),
    "basicoperationsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfw/group/basicoperationsplugin.mmp"),
    "appstatesourceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/ApplicationStateSourcePlugIn/group/ApplicationStateSourcePlugIn.mmp"),
    "psstatesourceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/PSStateSourcePlugIn/group/psstatesourceplugin.mmp"),
    "cenrepsourceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/cenrepsourceplugin/group/cenrepsourceplugin.mmp"),
    "displaysourceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/displaysourceplugin/group/displaysourceplugin.mmp"),
    "sensorsourceplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/sensorsourceplugin/group/sensorsourceplugin.mmp"),
    "orientationactionplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.appsupport/contextframework/cfwplugins/orientationactionplugin/group/orientationactionplugin.mmp"),   # <- cfclient; ALSO: oss.FCL.sf.mw.appsupport/contextframework/cfw/group/cfservices.mmp
    # its SYSTEMINCLUDE ../../../inc is a package-local export dir (clientlib's bld.inf copies EPos_LandmarksErrors.h
    # there); read it from clientlib/inc instead
    "eposlmdbmanlib": dict(mmp="oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/dbmanclientlib/group/EPos_LmDbManClientLibrary.mmp",
                           flags=["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.mw.locationsrv/landmarks/locationlandmarks/clientlib/inc")],
                           # GCC delta (_FOFF with a run-time array index): toolchain/shims/eposlmdbman_gcc
                           drop=["epos_hposlmdatabaseinfo.cpp"],
                           extra=["toolchain/shims/eposlmdbman_gcc/EPos_HPosLmDatabaseInfo.cpp"]),   # <- calencontroller
    # Calendar's run-time set: the agenda server (calinterimapi connects to it), the default editors (ECOM),
    # the calendar server (alarms / missed alarms); their .rsg headers are also compile inputs of the closure
    "agsvexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/pimappservices/calendar/group/agsvexe.mmp"),
    "calendefaulteditors": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/editors/group/CalenDefaultEditors.mmp",
                                rsc_incs=["toolchain/shims/texts_fix"]),   # the entry form's texts
    "calensvr": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/server/CalenSvr/group/CalenSvr.mmp"),
    "calensvrclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.organizer/calendarui/server/CalenSvrClient/group/CalenSvrClient.mmp"),
    # the root. PushMtmCommands.hrh: included, unused (unreleased_inc). mceui.cpp uses KMtmUiFunctionMessageInfo
    # / ...DeliveryStatus with no released header on its include path defining them: they are the platform
    # API's MtmExtendedCapabilities.hrh (messaging_center_ui_utilities_api), force-included
    # -fno-devirtualize: `new CAknNoteDialog(..)->ExecuteLD(r)` is a VIRTUAL call (RVCT: through the vtable);
    # GCC sees the exact type and calls CEikDialog::ExecuteLD directly -- in eikdlg.dll, which mce.mmp never
    # lists, so it became a link stub
    "mce": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/mce/group/mce.mmp",
                # corrected copy (mce_count): Sent, Drafts and Outbox count their mails, too
                drop=["mcebitmapresolver.cpp"], extra=["toolchain/shims/mce_count/MceBitmapResolver.cpp"],
                flags=UNRELEASED_INC + ["-include", os.path.join(EPOC32_ROOT, "include/platform/app/mtmextendedcapabilities.hrh")],
                x32_flags=["-fno-devirtualize"]),
    # MTM, the e-mail MTM UI (imum.rsg), MCE's extra main-view items (a resource-only lib)
    "smss": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smsmtm/servermtm/group/smss.mmp"),
    "imum": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imum/Mtms/Group/imum.mmp",
                 # corrected copy (email_login): an empty login of the outgoing server takes over the one of the incoming server
                 drop=["smtpmtmui.cpp"], extra=["toolchain/shims/email_login/SmtpMtmUi.cpp"]),
    "mceextraitems": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/mceextraitems/group/mceextraitems.mmp", rsc_only=True),
    # deltas in toolchain/shims/msgs_gcc: nested structs declared public, defined private (GCC rejects it;
    # force-included so its guard wins wherever the header is #included from), and an undeclared
    # `cacheEntry` in the removable-media GetEntryL (for aEntry)
    "msgs": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgsrvnstore/server/group/MSGS.mmp",
                 flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/msgs_gcc/msvmessagedbadapter.h")],
                 # MSVIPC.CPP: entries, filters and queries between a program and the server, without pointers of the sender
                 drop=["msvdbadapter.cpp", "MSVIPC.CPP"], extra=["toolchain/shims/msgs_gcc/msvdbadapter.cpp", "toolchain/shims/msgs_ipc/MSVIPC.CPP"]),
    # the library of 32-bit programs on a 64-bit system: the layout of the 64-bit message server
    "msgs_sop64": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgsrvnstore/server/group/MSGS.mmp", arm_only=True, arm32_only=True,
                       defs=["__SOP64_LP64_SHARED__"], flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/msgs_gcc/msvmessagedbadapter.h")],
                       drop=["msvdbadapter.cpp", "MSVIPC.CPP"], extra=["toolchain/shims/msgs_gcc/msvdbadapter.cpp", "toolchain/shims/msgs_ipc/MSVIPC.CPP"]),
    "mtur": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgsrvnstore/mtmbase/group/MTUR.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/msgsrvnstore/mtmbase/group/MTUR.mmp
    "muiu": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgavkon/muiu_domain/group/muiu_domain.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.app.messaging/messagingappbase/msgavkon/muiu_domain/group/muiu_domain.mmp
    "muiu_internal": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgavkon/muiu_internal/group/muiu_internal.mmp"),   # <- muiu; ALSO: oss.FCL.sf.app.messaging/messagingappbase/msgavkon/muiu_internal/group/muiu_internal.mmp
    "imcm": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/clientmtms/group/IMCM.mmp"),   # <- muiu_internal; ALSO: oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/clientmtms/group/IMCM.mmp
    "msgcommonutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgcommonutils/group/msgcommonutils.mmp"),   # <- muiu_internal; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/msgcommonutils/group/msgcommonutils.mmp
    "mcelogeng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/mce/group/MceLogEng.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.app.messaging/messagingappbase/mce/group/MceLogEng.mmp
    "mmscodecclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmscodecclient/bld/mmscodecclient.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.app.messaging/mmsengine/mmscodecclient/bld/mmscodecclient.mmp
    "mmscodec": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmscodec/bld/mmscodec.mmp"),   # <- mmscodecclient; ALSO: oss.FCL.sf.app.messaging/mmsengine/mmscodec/bld/mmscodec.mmp
    "mmsmessage": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmsmessage/bld/mmsmessage.mmp"),   # <- mmscodec; ALSO: oss.FCL.sf.app.messaging/mmsengine/mmsmessage/bld/mmsmessage.mmp
    "mmsgenutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/genutils/bld/mmsgenutils.mmp"),   # <- mmsmessage; ALSO: oss.FCL.sf.app.messaging/mmsengine/genutils/bld/mmsgenutils.mmp
    "mmsserversettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmsserversettings/bld/mmsserversettings.mmp"),   # <- mmsmessage; ALSO: oss.FCL.sf.app.messaging/mmsengine/mmsserversettings/bld/mmsserversettings.mmp
    # sending server MTM (smss for SMS). Without it a message sent from the editor sits in the Outbox forever.
    "schsendexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/scheduledsendmtm/schedulesendexe/group/SchSendExe.mmp"),
    "schsend": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/scheduledsendmtm/schedulesendmtm/group/schsend.mmp"),   # <- mmsserversettings; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/scheduledsendmtm/schedulesendmtm/group/schsend.mmp
    "mmsconninit": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmsconninit/bld/mmsconninit.mmp"),   # <- mmsserversettings; ALSO: oss.FCL.sf.app.messaging/mmsengine/mmsconninit/bld/mmsconninit.mmp
    "smcm": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smsmtm/clientmtm/group/smcm.mmp",
                 # SMUTHDR pops the header fields before CommitL (ownership passed to the store)
                 drop=["SMSCLNT.CPP", "SMUTHDR.CPP"],
                 extra=["toolchain/shims/smcm_fix/SMSCLNT.CPP", "toolchain/shims/smcm_fix/SMUTHDR.CPP"]),   # <- mce.mmp; ALSO: oss.FCL.sf.app.messaging/mobilemessaging/smsmtm/clientmtm/group/smcm.mmp
    "biodb": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BDB/group/BIODB.MMP"),   # <- smcm; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BDB/group/BIODB.MMP
    # the parser the BIF files of business cards and calendar entries name (gfp.dll): without it a received one cannot be opened; biut = its base classes
    "biut": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BIUT/group/BIUT.MMP"),
    "gfp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/gfp/group/gfp.mmp", no_rsc=["rtp.rss"]),   # (rtp.rss names ringtonebio.dll, which has no source)
    "bifu": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BIFU/group/BIFU.MMP"),   # <- biodb; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BIFU/group/BIFU.MMP
    # watcher / SMS MTM look up (TSmsUtilities::ServiceIdL). NOT enough yet for the Inbox: BioWatchers/{BioWatcher,NbsWatcher}.mmp (the SMS
    # receive watcher plug-ins) build but are not registered
    "mailinit": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgavkon/Initialise/group/mailinit.mmp"),
    # its base. smsgetdetdescdefault = the ECom plug-in the watcher asks for a message's details / description text.
    "biowatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BioWatchers/BioWatcher.mmp"),
    "nbswatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BioWatchers/NbsWatcher.mmp"),
    "wapwatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BioWatchers/WapWatcher.mmp"),
    "class0sms": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/biomsgfw/BioWatchers/class0sms.mmp"),
    "smsgetdetdescdefault": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smsmtm/smsgetdetdescdefault/group/smsgetdetdescdefault.mmp"),
    "mcesettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/mcesettings/group/MceSettings.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.app.messaging/messagingappbase/mcesettings/group/MceSettings.mmp
    # multimedia messages: the server part, loaded by name from mmsdatatypes / the MTM's resource by the message server, its transport over HTTP,
    # and the plug-ins of the message watcher and of the WAP push handler that fetch an announced message
    "mmstransport": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmshttptransport/bld/mmstransport.mmp"),
    # (mmssrv_gcc: a function that returned a reference to a temporary; force-included, its guard wins over the exported header)
    "mmssrv": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmsserver/bld/mmsserver.mmp",
                   flags=["-include", os.path.join(OS_ROOT, "toolchain/shims/mmssrv_gcc/mmssettings.h")]),
    "mmswatcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmswatcher/bld/mmswatcher.mmp"),
    "mmspushhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/mmspushhandler/bld/mmspushhandler.mmp"),
    # e-mail: the server parts, loaded by name from imap4.rsc, pop3.rsc and smtp.rsc by the message server; autosend sends the waiting mail
    "imaputils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imaputils/group/imaputils.mmp"),
    "imapsettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapsettings/group/imapsettings.mmp"),
    "imapmailstore": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapmailstore/group/imapmailstore.mmp"),
    "transporthandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imaptransporthandler/group/transporthandler.mmp"),
    "imapsession": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapsession/group/imapsession.mmp",
                        # corrected copy (email_login): servers that ask for "User Name"
                        drop=["cimapauthhelpers.cpp"], extra=["toolchain/shims/email_login/cimapauthhelpers.cpp"]),
    "imapsyncmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapsyncmanager/group/imapsyncmanager.mmp"),
    "imapofflinecontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapofflinecontrol/group/imapofflinecontrol.mmp"),
    "impapprotocolcontroller": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapprotocolcontroller/group/imapprotocolcontroller.mmp"),
    "imps": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imap4mtm/imapservermtm/group/imps.mmp"),
    "pops": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/popservermtm/group/POPS.mmp"),
    "smts": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/smtpservermtm/group/SMTS.mmp",
                 # corrected copy (email_login): servers that ask for "User Name"
                 drop=["smtpauthhelpers.cpp"], extra=["toolchain/shims/email_login/smtpauthhelpers.cpp"]),
    "autosend": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/pop3andsmtpmtm/autosend/group/autosend.mmp"),
    # corrected copies (email_touch): the first page of the mailbox wizard keeps its "Start" key (IMSSettingsUi.cpp); the lists of
    # the wizard, of the mailbox settings and of the folder subscriptions, and below those of the mail options and attachments,
    # react to a single tap like the other screens of Messages (they knew the double tap only)
    "imumutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/imum/Utils/Group/ImumUtils.mmp",
                      rsc_incs=["toolchain/shims/texts_fix"],   # the name of the APOP setting
                      drop=["imssettingsui.cpp", "imswradiobuttonpage.cpp", "imsfoldersubscription.cpp",
                            "imssettingsdialog.cpp", "muiudynamicsettingsdialog.cpp"],
                      extra=["toolchain/shims/email_touch/IMSSettingsUi.cpp", "toolchain/shims/email_touch/IMSWRadiobuttonPage.cpp",
                             "toolchain/shims/email_touch/IMSFolderSubscription.cpp", "toolchain/shims/email_touch/IMSSettingsDialog.cpp",
                             "toolchain/shims/email_touch/MuiuDynamicSettingsDialog.cpp"]),   # <- mcesettings; ALSO: oss.FCL.sf.app.messaging/email/imum/Utils/Group/ImumUtils.mmp
    # the S60 mail editor and viewer (POP/IMAP mailboxes of Messaging) and their shared library: msgmaileditor_aif.mif ships
    "msgmailutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/mail/group/MsgMailUtils.mmp"),
    "msgmaileditor": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/mail/group/MsgMailEditor.mmp",
                           drop=["msgmailoptionsdlg.cpp"], extra=["toolchain/shims/email_touch/MsgMailOptionsDlg.cpp"]),
    "msgmailviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/mail/group/MsgMailViewer.mmp",
                           drop=["msgmailviewerattachmentsdlg.cpp"], extra=["toolchain/shims/email_touch/MsgMailViewerAttachmentsDlg.cpp"]),
    # the viewer's plain-text view, an ECom plugin: without it a message stays at "Opening..." (the HTML view needs a browser engine)
    "mailplainview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/email/mail/PluginSrc/MailPlainView/MailPlainView.mmp"),
    "cmmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/Framework/Group/cmmanager.mmp"),   # <- imumutils; ALSO: oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/cmmapi/group/cmmapi.mmp
    "cmpluginlan": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/Plugins/cmpluginlan/group/cmpluginlan.mmp"),   # LAN/Ethernet bearer: makes our IAPs visible to cmmanager + MPM
    "cmpluginpacketdata": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/Plugins/cmpluginpacketdata/group/cmpluginpacketdata.mmp"),   # packet-data bearer
    "cmpluginembdestination": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/Plugins/cmpluginembdestination/group/cmpluginembdestination.mmp"),   # embedded destinations (SNAP in SNAP)
    "cmmanagerdatabase": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/database/group/cmmanagerdatabase.mmp"),   # <- cmmanager; ALSO: oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/database/group/cmmanagerdatabase.mmp
    "connectionuiutilities": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/ConnectionUiUtilities.mmp"),   # <- cmmanager; ALSO: oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/ConnectionUiUtilities.mmp
    "apsettingshandlerui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/apengine/apsettingshandlerui/group/Apsettingshandlerui.mmp"),   # <- imumutils
    "apengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/apengine/apeng/group/APEngine.MMP"),   # <- apsettingshandlerui
    "vpnapi": dict(mmp="oss.FCL.sf.mw.vpnclient/vpnapiimpl/group/vpnapi.mmp"),   # <- apengine
    # the WLAN security settings UIs (RCL_3 mw.accesssec): the real WEP/WPA ones; WAPI's UI was never released (only
    # its stub, which reports the mode unsupported -- no WAPI in our WLAN drivers either)
    "wepsecuritysettingsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/wlansecuritysettings/wepsecuritysettingsui/group/WEPSecuritySettingsUI.mmp"),   # <- apengine
    "wpasecuritysettingsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/wlansecuritysettings/wpasecuritysettingsui/group/WPASecuritySettingsUI.mmp"),   # <- apengine
    "wapisecuritysettingsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/wlansecuritysettings/wapisecuritysettingsui/stub/group/wapisecuritysettingsstub.mmp"),
    # Wi-Fi Protected Setup: the REAL client + notifier plug-in (WiFiProt.iby's __PROTOCOL_WLAN branch; was the stubs)
    "wifiprotclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/wlansecuritysettings/wifiprotectedsetup/group/wifiprotclient.mmp"),
    "wifiprotplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.accesssec/wlansecuritysettings/wifiprotectedsetup/group/wifiprotplugin.mmp"),
    "cmpluginwlan": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/cmmgr/Plugins/cmpluginwlan/group/cmpluginwlan.mmp"),
    "wsfwlaninfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/wlaninfo/group/wlaninfo.mmp"),
    # the blacklist DB is SECURE[2000cf30]: without its DBMS policy RDbNamedDatabase::Create leaves KErrArgument and
    "wsfwlaninfosorting": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/wlaninfosorting/group/wlaninfosorting.mmp",
                               rom_data=["private\\100012a5\\policy\\2000cf30.spd=baseline/symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/wlaninfosorting/data/2000cf30.spd"]),
    "wsfclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/engine/client/group/client.mmp"),
    "wsfapwizard": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/apwizard/group/apwizard.mmp"),
    "wsfmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/model/group/model.mmp"),
    "wsfserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/engine/server/group/server.mmp"),
    "wsfaihelper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/aihelper/group/aihelper.mmp"),
    "wsfaiplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/aiplugin/group/aiplugin.mmp"),
    "wlansniffer": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansniffer/mainapplication/group/mainapplication.mmp"),
    "wlansettingsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlansettingsui/group/wlansettingsui.mmp"),
    "wlanplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlanplugin/group/wlanplugin.mmp"),
    "wlanindicatorplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.wirelessacc/wlanutilities/wlanindicatorplugin/group/wlanindicatorplugin.mmp"),
    "gsconnsettingsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/cmmanager/gsconnsettingsplugin/group/gsconnsettingsplugin.mmp"),
    "senduidatautils": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/senduiservices/datautils/group/SenduiDataUtils.mmp"),   # <- sendui
    "akninputlanguage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.inputmethods/textinput/AknInputLanguage/group/akninputlanguage.mmp"),   # <- apsettingshandlerui; ALSO: oss.FCL.sf.mw.inputmethods/textinput/AknInputLanguage/group/akninputlanguage.mmp
    "alwaysonlinemanagerclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/alwaysonline/AlwaysOnlineManager/group/AlwaysOnlineManagerClient.mmp"),   # <- imumutils; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/alwaysonline/AlwaysOnlineManager/group/AlwaysOnlineManagerClient.mmp
    "alwaysonlinemanagerserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/alwaysonline/AlwaysOnlineManager/group/AlwaysOnlineManagerServer.mmp"),   # <- alwaysonlinemanagerclient; ALSO: oss.FCL.sf.mw.messagingmw/messagingfw/alwaysonline/AlwaysOnlineManager/group/AlwaysOnlineManagerServer.mmp
    "connmonexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connmon/connectionmonitor/group/ConnMonExe.mmp"),   # the Connection Monitor server (MPM connects to it)
    "connmonext": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connmonext/group/ConnMonExt.mmp"),   # its extension API
    # the reference one) asks the notifier server; the ECom wrapper maps the notifier UIDs to the plug-in DLLs
    "agentdialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/CConnDlgClient.mmp"),
    "cconndlgplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/CConnDlgPlugin.mmp",   # board delta: LAN APs as on the emulator (toolchain/shims/conndlg_board)
        drop=["ActiveSelectConnectionPlugin.cpp"], extra=["toolchain/shims/conndlg_board/ActiveSelectConnectionPlugin.cpp"]),
    "connectiondialogswrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/connectiondialogswrapper.mmp"),
    "disconnectdlg": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/DisconnectDlg.mmp",   # board delta: LAN APs as on the emulator (toolchain/shims/conndlg_board)
        drop=["ActiveDisconnectDlgPlugin.cpp"], extra=["toolchain/shims/conndlg_board/ActiveDisconnectDlgPlugin.cpp"]),
    "disconnectdlgclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/DisconnectDlgClient.mmp"),
    "connuiutilsnotif": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionutilities/ConnectionDialogs/group/ConnUiUtilsNotif.mmp",
                             drop=["ConfirmationQuery.cpp"], extra=["toolchain/shims/connuiutils_prio/ConfirmationQuery.cpp"]),   # the roaming query above ordinary notes (patched copy, see its header)
    "connmon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connmon/connectionmonitor/group/ConnMon.mmp",
                    # board delta: LAN IAPs available as on the emulator (toolchain/shims/connmon_board)
                    drop=["ConnMonBearerLAN.cpp"], extra=["toolchain/shims/connmon_board/ConnMonBearerLAN.cpp"]),   # <- alwaysonlinemanagerserver; ALSO: oss.FCL.sf.mw.ipconnmgmt/connectionmonitoring/connmon/connectionmonitor/group/ConnMon.mmp
    "policyengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/policymanagement/policyengine/group/PolicyEngineClient.mmp"),   # <- imumutils; ALSO: oss.FCL.sf.mw.remotemgmt/policymanagement/policyengine/group/PolicyEngineClient.mmp
    "dmutil": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.remotemgmt/policymanagement/dmutilserver/group/DMUtilClient.mmp"),   # <- policyengine; ALSO: oss.FCL.sf.mw.remotemgmt/policymanagement/dmutilserver/group/DMUtilClient.mmp
    "aknhlist": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/aknhlist/group/aknhlist.mmp"),   # <- mce.mmp; ALSO: oss.FCL.sf.mw.classicui/uifw/AvKon/aknhlist/group/aknhlist.mmp
    # Messaging's run-time set: the message server EXE (msgs.dll's server side runs in it) and the SMS UI
    # MTM (smum; also carries sms.rsc, the SMS MTM registration the server reads from resource\messaging\mtm)
    "msexe": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgsrvnstore/serverexe/group/MSEX.MMP"),
    "smum": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smum/group/SMUM.MMP"),
    "gmsmodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/gmsmodel/group/gmsModel.mmp"),   # <- smum
    # the message-editor base (every editor/viewer). The S60 new-file service (camera/recorder capture) was
    # never released: OUR headers in toolchain/shims/newfileservice_inc, its newservice.dll imports are stubs
    "msgeditorview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgeditor/view/MsgEditorView.mmp",
                          flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # <- gmsmodel
    "msgeditormodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgeditor/model/MsgEditorModel.mmp",
                           flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # <- msgeditorview
    # .rsg inputs of msgeditorview: the editor app-UI base, and the MMS viewer (an app of its own)
    "msgeditorappui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgeditor/appui/MsgEditorAppUi.mmp",
                           flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),
    "mmsviewer": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/mmsui/viewer/MmsViewer.mmp",
                      flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),
    "xhtmlparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smilengine/xhtml/group/xhtml.mmp"),   # <- msgeditorview
    "unieditor": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/application/bld/UniEditor.mmp", flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # the root
    "mmsui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/mmsui/mtm/MmsUi.mmp", flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # the MMS UI MTM (MmsUi.rsg <- unimtms)
    "unimtms": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/mtm/bld/UniMtms.mmp"),   # the root
    "unismsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/smsplugin/bld/UniSmsPlugin.mmp", flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # the root
    "unimmsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/mmsplugin/bld/UniMmsPlugin.mmp"),   # the root
    "smsviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smsui/viewer/SmsViewer.mmp"),   # the root
    "smilplayer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smilui/player/SmilPlayer.mmp"),   # <- UniEditor.mmp
    "smileng": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smilengine/engine/group/smil.mmp"),   # <- smilplayer
    "smiltran": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smilengine/transition/group/transition.mmp"),   # <- smilplayer
    "smilmediarenderer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/smilui/media/mediarenderer.mmp", flags=UNRELEASED_INC,
                              # the SVG-T UI control (svgtuicontrol) was never released: no SVG slide renderer;
                              # the factory delta sends SVG to the default renderer (toolchain/shims/smilui_gcc)
                              drop=["SmilSVGRenderer.cpp", "SmilPlayerMediaFactory.cpp"],
                              extra=["toolchain/shims/smilui_gcc/SmilPlayerMediaFactory.cpp"]),   # <- smilplayer
    "msgmedia": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/msgmedia/group/MsgMedia.mmp", flags=["-idirafter", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.mw.helix/helix_ren/helix_stub/ThumbnailAPI/inc")],
                     # GCC delta: member-function pointers without &Class:: -> toolchain/shims/msgmedia_gcc
                     drop=["MmsConformance.cpp"], extra=["toolchain/shims/msgmedia_gcc/MmsConformance.cpp"]),   # <- smilmediarenderer
    "hxmetadatautil": dict(mmp="oss.FCL.sf.mw.helix/helix_ren/helix_stub/ThumbnailAPI/group/hxmetadatautil.mmp"),   # <- msgmedia
    "remconinterfacebase": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/client/intermediate/group/remconinterfacebase.mmp"),   # <- smilplayer
    "remconclient": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/client/inner/group/remconclient.mmp"),   # <- remconinterfacebase
    "remcontypes": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/types/group/remcontypes.mmp"),   # <- remconclient
    "remconcoreapi": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/client/coreapi/group/remconcoreapi.mmp", rtti=True),   # <- smilplayer
    "unipluginapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/pluginapi/bld/UniPluginApi.mmp"),   # <- UniEditor.mmp
    "unidatamodel": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/model/bld/UniDataModel.mmp", flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc")]),   # <- UniEditor.mmp
    "uniutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/utils/bld/UniUtils.mmp", flags=["-I" + os.path.join(OS_ROOT, "toolchain/shims/newfileservice_inc"),
                                                                                                                                                  "-I" + os.path.join(OS_ROOT, "toolchain/shims/picture_turn")],
                     # a photo that is made smaller for a message is turned as its camera noted it
                     drop=["UniImageProcessor.cpp"], extra=["toolchain/shims/uniutils_fix/UniImageProcessor.cpp",
                                                            "toolchain/shims/picture_turn/pictureturn.cpp"]),   # <- UniEditor.mmp
    "msgeditormediacontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/msgeditor/mediacontrol/MsgEditorMediaControl.mmp"),   # <- uniutils
    "videoconversionapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/unieditor/videoconversionapi/bld/VideoConversionApi.mmp"),   # <- UniEditor.mmp
    "mmssettings": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/mmsui/settings/MmsSettings.mmp"),   # <- UniMmsPlugin.mmp
    "msgeditorutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/msgeditorutils/group/MsgEditorUtils.mmp"),   # <- SmsViewer.mmp
    "richbio": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/richbio/group/RichBio.mmp"),   # <- msgeditorutils
    # the Open C zlib with gzio (gzopen/gzgets: gzipped message files) over libzcore
    "libz": dict(mmp=f"{OSSRV}/compressionlibs/ziplib/group/libz/libz.mmp"),
    # P.I.P.S. E32Main -> __crt0 -> main(): the STATICLIBRARY every Open C EXE links
    "libcrt0": dict(mmp=_OENV + "backend/group/mcrt0.mmp"),
    # its `device` twin (Leave = C++ throw; the plain one calls TTrap::Trap, which the device euser does not export): device
    "libcrt0_dev": dict(mmp=_OENV + "backend/group/mcrt0.mmp", device=True),
    # publishes (bootui used to fake it). regsuggest closure of phoneui.mmp; the os.mmaudio entries are LINK
    # dependencies (effect / DevSound-extension proxies) -- audio itself stays the last rung
    "phoneui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneui/group/phoneui.mmp",
                    # its .loc files and the bubble manager's touch-pane .rh (no bld.inf exports them)
                    rsc_incs=["baseline/symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneui/loc",
                              "baseline/symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/BubbleManager/Inc",
                              "baseline/symbian-rcl3/oss.FCL.sf.app.phone/phone_plat/phone_application_commands_api/inc"],
                    # the video-sharing button text: no .loc in the release defines it (OURS English)
                    rdefs=['qtn_incal_button_share_video="Share video"']),   # the root
    "phoneuiview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuiview/group/phoneuiview.mmp", flags=API_REF_LAST),   # musmanager.h -> sipstrconsts.h   # <- phoneui.mmp
    # the Phone app's protocol state machine: phoneuicontrol RLibrary::Loads it by name (KGSMProtocol), so no
    # import closure reaches it -- without it CPhoneStateHandle panics "Common phone" 41 (FactoryLibraryNotFound)
    # *#0000# shows the version note when the image has no Device Manager app (toolchain/shims/phone_version)
    "phoneuistates": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuistates/group/phoneuistates.mmp",
                          drop=["cphonegeneralgsmmessageshandler.cpp"],
                          extra=["toolchain/shims/phone_version/cphonegeneralgsmmessageshandler.cpp"]),
    # loads PhoneUIVoIPExtension.dll (KVoIPExtension, UID2 KUidAppVoIPExtensionStates) instead
    "phoneuivoipextension": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuivoipextension/group/phoneuivoipextension.mmp"),
    # the Phone app's wserv anim DLL (CPhoneClearBlacklist: RAnimDll::Load by name) -- clears the ETel autoredial blacklist
    "phoneanimdll": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/Blacklist/group/phoneanimdll.mmp"),
    "phoneserver": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/phoneserver/Group/PhoneServer.mmp"),
    "vccuipropertyhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.iptelephony/callcontinuity/vccpropertyhandler/group/vccuipropertyhandler.mmp"),   # <- phoneuivoipextension
    "phoneengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/phonemodel/group/phonemodel.mmp",
                        drop=["cpeparsermanufacturerhandler.cpp"], extra=["toolchain/shims/phone_devmenu/cpeparsermanufacturerhandler.cpp"]),
    "audiohandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/audiohandling/group/audiohandling.mmp"),   # <- phoneengine; ALSO: oss.FCL.sf.app.phone/phoneengine/audiohandling/group/audiohandling.mmp
    "callhandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/callhandling/group/callhandling.mmp"),   # <- phoneengine; ALSO: oss.FCL.sf.app.phone/phoneengine/callhandling/group/callhandling.mmp
    "contacthandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/contacthandling/group/contacthandling.mmp"),   # <- phoneengine; ALSO: oss.FCL.sf.app.phone/phoneengine/contacthandling2/group/contacthandling.mmp
    "loghandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/loghandling/group/loghandling.mmp"),   # <- phoneengine; ALSO: oss.FCL.sf.app.phone/phoneengine/loghandling/group/loghandling.mmp
    "phoneparser": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/telutils/phoneparser/group/phoneparser.mmp",
                        drop=["PhoneGsmParser.cpp"], extra=["toolchain/shims/phone_devmenu/PhoneGsmParser.cpp"]),
    "psui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/cellular/PsetNotesUi/Group/Psui.mmp"),   # <- phoneengine
    "servicerequest": dict(libs=["eikdlg.lib"], mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/cellular/ServiceRequest/group/ServiceRequest.mmp"),   # <- psui
    "peservicehandling": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/servicehandling/group/peservicehandling.mmp"),   # <- phoneengine; ALSO: oss.FCL.sf.app.phone/phoneengine/servicehandling/group/peservicehandling.mmp
    "phoneuiutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuiutils/group/phoneuiutils.mmp",
                         # cphonerecoverysystem.cpp: AddIdToContainer throws KErrNoSpace when full and its caller's
                         # catch(TInt) only asserts in debug. We build -fno-exceptions: the throw becomes a plain
                         # return, the handler dead code -- the same release behaviour
                         defs=["try=if(1)", "catch(x)=if(0)", "throw="]),   # <- phoneuiview; ALSO: oss.FCL.sf.app.phone/phoneapp/phoneuiutils/group/phoneuiutils.mmp
    "cauiengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/CallUI/Group/CaUiEngine.mmp"),   # <- phoneuiutils
    # the provider of the application interworking service "call" (KAiwCmdCall): "Voice call" in Contacts, the log and tel: links do nothing without it
    "cauiplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phoneclientserver/CallUI/Group/CaUiPlugin.mmp"),
    # more providers: a sound as ringing tone; a picture as call image
    "profileaiwprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.profile/profilesapplication/Profiles/ProfileAiwProvider/group/ProfileAiwProvider.mmp"),
    "aiwcallimageplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phonesettings/aiwcallimageplugin/group/aiwcallimageplugin.mmp"),
    "mmscli": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mmsengine/clientmtm/bld/mmsclient.mmp"),   # <- cauiengine; ALSO: oss.FCL.sf.app.messaging/mmsengine/clientmtm/bld/mmsclient.mmp
    # the Converged Connection Handler client (iptelephony, RCL_3 only: master is empty) -- serviceselector's
    "cch": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.iptelephony/convergedconnectionhandler/cchclientapi/group/cch.mmp"),
    "cchclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.iptelephony/convergedconnectionhandler/cchclient/group/cchclient.mmp"),
    "serviceselector": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/convergedcallengine/serviceselector/group/serviceselector.mmp"),   # <- cauiengine
    "bubblemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/BubbleManager/Group/Bubblemanager.mmp"),   # <- phoneuiview
    "bmcustomization": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/BubbleManager/bmcustomization/group/bmcustomization.mmp"),   # <- bubblemanager
    "audiooutputrouting": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Output/AudioOutputBase/group/AudioOutput.mmp"),   # <- phoneuiview
    "custominterfaceutility": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmextfw/custominterfaceutility/CustomInterfaceUtility/Group/CustomInterfaceUtility.mmp"),   # <- audiooutputrouting
    "customcommandutility": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmextfw/customcommandutility/Group/CustomCommandUtility.mmp"),   # <- custominterfaceutility
    "midiclient": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MIDI/MMPFiles/Midi/MidiClient.mmp"),   # <- customcommandutility
    "midistandardcustomcommands": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MIDI/MMPFiles/Midi/MidiStandardCustomCommands.mmp"),   # <- midiclient
    "custominterfaceproxyfactory": dict(mmp="oss.FCL.sf.adapt.stubs/audiostubs/devsoundextensions_stubs/audioenhancementfactorystubs/CustomInterfaceProxyFactory_stub/group/CustomInterfaceProxyFactory_stub.mmp"),   # <- custominterfaceutility
    "audioequalizerproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/AudioEqualizer/AudioEqualizerProxy/Group/AudioEqualizerProxy.mmp"),   # <- custominterfaceproxyfactory
    "effectbase": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/EffectBase/Group/EffectBase.mmp"),   # <- audioequalizerproxy
    "audioequalizereffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/AudioEqualizer/AudioEqualizerEffect/Group/AudioEqualizerEffect.mmp"),   # <- audioequalizerproxy
    "mediaclientaudioinputstream": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClientAudioInputStream.mmp"),   # <- audioequalizereffect
    "mediaclientaudiostream": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/MediaClientAudioStream.mmp"),   # <- audioequalizereffect
    "environmentalreverbproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/EnvReverb/EnvironmentalReverbProxy/Group/EnvironmentalReverbProxy.mmp"),   # <- custominterfaceproxyfactory
    "environmentalreverbeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/EnvReverb/EnvironmentalReverbEffect/Group/EnvironmentalReverbEffect.mmp"),   # <- environmentalreverbproxy
    "stereowideningproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/StereoWidening/StereoWideningProxy/Group/StereoWideningProxy.mmp"),   # <- custominterfaceproxyfactory
    "stereowideningeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/StereoWidening/StereoWideningEffect/Group/StereoWideningEffect.mmp"),   # <- stereowideningproxy
    "bassboostproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/BassBoost/BassBoostProxy/Group/BassBoostProxy.mmp"),   # <- custominterfaceproxyfactory
    "bassboosteffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/BassBoost/BassBoostEffect/Group/BassBoostEffect.mmp"),   # <- bassboostproxy
    # the audio effect and custom-interface message handlers (mmaudio devsoundextensions): the DLLs MessageHandlerFactory
    # links; each hands a custom-interface message to the effect class it names (their .lib imports were unresolved link stubs)
    "audioequalizermessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/AudioEqualizer/AudioEqualizerMessageHandler/Group/AudioEqualizerMessageHandler.mmp"),   # <- messagehandlerfactory
    "environmentalreverbmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/EnvReverb/EnvironmentalReverbMessageHandler/Group/EnvironmentalReverbMessageHandler.mmp"),   # <- messagehandlerfactory
    "stereowideningmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/StereoWidening/StereoWideningMessageHandler/Group/StereoWideningMessageHandler.mmp"),   # <- messagehandlerfactory
    "bassboostmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/BassBoost/BassBoostMessageHandler/Group/BassBoostMessageHandler.mmp"),   # <- messagehandlerfactory
    "listenerdopplermessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListDoppler/ListenerDopplerMessageHandler/Group/ListenerDopplerMessageHandler.mmp"),   # <- messagehandlerfactory
    "listenerlocationmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListLocation/ListenerLocationMessageHandler/Group/ListenerLocationMessageHandler.mmp"),   # <- messagehandlerfactory
    "listenerorientationmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListOrient/ListenerOrientationMessageHandler/Group/ListenerOrientationMessageHandler.mmp"),   # <- messagehandlerfactory
    "sourcedopplermessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcDoppler/SourceDopplerMessageHandler/Group/SourceDopplerMessageHandler.mmp"),   # <- messagehandlerfactory
    "sourcelocationmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcLocation/SourceLocationMessageHandler/Group/SourceLocationMessageHandler.mmp"),   # <- messagehandlerfactory
    "sourceorientationmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcOrientation/SourceOrientationMessageHandler/Group/SourceOrientationMessageHandler.mmp"),   # <- messagehandlerfactory
    "distanceattenuationmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/DistAtten/DistanceAttenuationMessageHandler/Group/DistanceAttenuationMessageHandler.mmp"),   # <- messagehandlerfactory
    "loudnessmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/Loudness/LoudnessMessageHandler/Group/LoudnessMessageHandler.mmp"),   # <- messagehandlerfactory
    "roomlevelmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/RoomLevel/RoomLevelMessageHandler/Group/RoomLevelMessageHandler.mmp"),   # <- messagehandlerfactory
    "restrictedaudiooutputmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/restrictedaudiooutput/RestrictedAudioOutputMessageHandler/Group/RestrictedAudioOutputMessageHandler.mmp"),   # <- messagehandlerfactory
    "audioinputmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Input/AudioInputMessageHandler/Group/AudioInputMessageHandler.mmp"),   # <- messagehandlerfactory
    "audiooutputmessagehandler": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Output/AudioOutputMessageHandler/Group/AudioOutputMessageHandler.mmp"),   # <- messagehandlerfactory
    "speechencoderconfigmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/SpeechEncoderConfig/SpeechEncoderConfigMsgHdlr/Group/SpeechEncoderConfigMsgHdlr.mmp"),   # <- messagehandlerfactory
    "errorconcealmentintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/ErrConcealmentIntfc/ErrorConcealmentIntfcMsgHdlr/Group/ErrorConcealmentIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "g711decoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G711DecoderIntfc/G711DecoderIntfcMsgHdlr/Group/G711DecoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "g729decoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G729DecoderIntfc/G729DecoderIntfcMsgHdlr/Group/G729DecoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "ilbcdecoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/IlbcDecoderIntfc/IlbcDecoderIntfcMsgHdlr/Group/IlbcDecoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "g711encoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G711EncoderIntfc/G711EncoderIntfcMsgHdlr/Group/G711EncoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "g729encoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G729EncoderIntfc/G729EncoderIntfcMsgHdlr/Group/G729EncoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "ilbcencoderintfcmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/IlbcEncoderIntfc/IlbcEncoderIntfcMsgHdlr/Group/IlbcEncoderIntfcMsgHdlr.mmp"),   # <- messagehandlerfactory
    "addeddevsoundcontrolmsghdlr": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/addeddevsoundcontrol/AddedDevSoundControlMsgHdlr/Group/AddedDevSoundControlMsgHdlr.mmp"),   # <- messagehandlerfactory
    "listenerdopplerproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListDoppler/ListenerDopplerProxy/Group/ListenerDopplerProxy.mmp"),   # <- custominterfaceproxyfactory
    "dopplerbase": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/DopplerBase/Group/DopplerBase.mmp"),   # <- listenerdopplerproxy
    "listenerdopplereffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListDoppler/ListenerDopplerEffect/Group/ListenerDopplerEffect.mmp"),   # <- listenerdopplerproxy
    "listenerlocationproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListLocation/ListenerLocationProxy/Group/ListenerLocationProxy.mmp"),   # <- custominterfaceproxyfactory
    "locationbase": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/LocationBase/Group/LocationBase.mmp"),   # <- listenerlocationproxy
    "listenerlocationeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListLocation/ListenerLocationEffect/Group/ListenerLocationEffect.mmp"),   # <- listenerlocationproxy
    "listenerorientationproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListOrient/ListenerOrientationProxy/Group/ListenerOrientationProxy.mmp"),   # <- custominterfaceproxyfactory
    "orientationbase": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/OrientationBase/Group/OrientationBase.mmp"),   # <- listenerorientationproxy
    "listenerorientationeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/ListOrient/ListenerOrientationEffect/Group/ListenerOrientationEffect.mmp"),   # <- listenerorientationproxy
    "sourcedopplerproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcDoppler/SourceDopplerProxy/Group/SourceDopplerProxy.mmp"),   # <- custominterfaceproxyfactory
    "sourcedopplereffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcDoppler/SourceDopplerEffect/Group/SourceDopplerEffect.mmp"),   # <- sourcedopplerproxy
    "sourcelocationproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcLocation/SourceLocationProxy/Group/SourceLocationProxy.mmp"),   # <- custominterfaceproxyfactory
    "sourcelocationeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcLocation/SourceLocationEffect/Group/SourceLocationEffect.mmp"),   # <- sourcelocationproxy
    "sourceorientationproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcOrientation/SourceOrientationProxy/Group/SourceOrientationProxy.mmp"),   # <- custominterfaceproxyfactory
    "sourceorientationeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/SrcOrientation/SourceOrientationEffect/Group/SourceOrientationEffect.mmp"),   # <- sourceorientationproxy
    "distanceattenuationproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/DistAtten/DistanceAttenuationProxy/Group/DistanceAttenuationProxy.mmp"),   # <- custominterfaceproxyfactory
    "distanceattenuationeffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/DistAtten/DistanceAttenuationEffect/Group/DistanceAttenuationEffect.mmp"),   # <- distanceattenuationproxy
    "loudnessproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/Loudness/LoudnessProxy/Group/LoudnessProxy.mmp"),   # <- custominterfaceproxyfactory
    "loudnesseffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/Loudness/LoudnessEffect/Group/LoudnessEffect.mmp"),   # <- loudnessproxy
    "roomlevelproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/RoomLevel/RoomLevelProxy/Group/RoomLevelProxy.mmp"),   # <- custominterfaceproxyfactory
    "roomleveleffect": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effects/RoomLevel/RoomLevelEffect/Group/RoomLevelEffect.mmp"),   # <- roomlevelproxy
    "addeddevsoundcontrolproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/addeddevsoundcontrol/AddedDevSoundControlProxy/Group/AddedDevSoundControlProxy.mmp"),   # <- custominterfaceproxyfactory
    "restrictedaudiooutputproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/restrictedaudiooutput/RestrictedAudioOutputProxy/Group/RestrictedAudioOutputProxy.mmp"),   # <- custominterfaceproxyfactory
    "restrictedaudiooutput": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/restrictedaudiooutput/RestrictedAudioOutputBase/group/RestrictedAudioOutput.mmp"),   # <- restrictedaudiooutputproxy
    "audioinputproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Input/AudioInputProxy/Group/AudioInputProxy.mmp"),   # <- custominterfaceproxyfactory
    "audiooutputproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Output/AudioOutputProxy/Group/AudioOutputProxy.mmp"),   # <- custominterfaceproxyfactory
    "g711decoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G711DecoderIntfc/G711DecoderIntfcProxy/Group/G711DecoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "g729decoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G729DecoderIntfc/G729DecoderIntfcProxy/Group/G729DecoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "ilbcdecoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/IlbcDecoderIntfc/IlbcDecoderIntfcProxy/Group/IlbcDecoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "g711encoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G711EncoderIntfc/G711EncoderIntfcProxy/Group/G711EncoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "g729encoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/G729EncoderIntfc/G729EncoderIntfcProxy/Group/G729EncoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "ilbcencoderintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/IlbcEncoderIntfc/IlbcEncoderIntfcProxy/Group/IlbcEncoderIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "speechencoderconfigproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/SpeechEncoderConfig/SpeechEncoderConfigProxy/Group/SpeechEncoderConfigProxy.mmp"),   # <- custominterfaceproxyfactory
    "errorconcealmentintfcproxy": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/mmfcustominterfaces/ErrConcealmentIntfc/ErrorConcealmentIntfcProxy/Group/ErrorConcealmentIntfcProxy.mmp"),   # <- custominterfaceproxyfactory
    "dialer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/dialer/group/dialer.mmp"),   # <- phoneuiview
    "phonemediatorcenter": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phonemediatorcenter/group/phonemediatorcenter.mmp"),   # <- phoneuiview; ALSO: oss.FCL.sf.app.phone/phoneapp/phonemediatorcenter/group/phonemediatorcenter.mmp
    "phoneuicontrol": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuicontrol/group/phoneuicontrol.mmp",
                           drop=["cphonestatestartup.cpp", "cphonestate.cpp"],
                           extra=["toolchain/shims/phoneuicontrol_board/cphonestatestartup.cpp", "toolchain/shims/phone_devmenu/cphonestate.cpp"],
                           flags=["-iquote", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.phone/phoneapp/phoneuicontrol/src")]),   # <- phonemediatorcenter; ALSO: oss.FCL.sf.app.phone/phoneapp/phoneuicontrol/group/phoneuicontrol.mmp
    "engineinfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneengine/engineinfo/group/engineinfo.mmp"),   # <- phoneuicontrol; ALSO: oss.FCL.sf.app.phone/phoneengine/engineinfo/group/engineinfo.mmp
    "cce": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/convergedcallengine/cce/group/cce.mmp"),   # <- engineinfo; ALSO: oss.FCL.sf.mw.phonesrv/convergedcallengine/cce/group/cce.mmp
    "callprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/convergedcallengine/callprovider/group/callprovider.mmp"),   # <- cce; ALSO: oss.FCL.sf.mw.phonesrv/convergedcallengine/callprovider/group/callprovider.mmp
    "csplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/convergedcallengine/csplugin/group/csplugin.mmp",
                     drop=["cspdevsound.cpp", "cspaudiostreams.cpp"],
                     extra=["toolchain/shims/csplugin_board/cspdevsound.cpp", "toolchain/shims/csplugin_board/cspaudiostreams.cpp"]),   # the CS call provider (CCE -> ETel): telephony T1 -- without it the Phone engine has no call provider
    "phonecmdhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/phonecmdhandler/phonecmdhnlr/group/PhoneCmdHandler.mmp"),   # <- phoneuicontrol; ALSO: oss.FCL.sf.mw.phonesrv/phonecmdhandler/phonecmdhnlr/group/phonecmdhandler.mmp
    "remconextensionapi": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryremotecontrol/group/RemConExtensionApi.mmp"),   # <- phonecmdhandler
    "telephonyservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/telutils/telephonyservice/group/telephonyservice.mmp"),   # <- phonecmdhandler; ALSO: oss.FCL.sf.mw.phonesrv/telutils/telephonyservice/group/telephonyservice.mmp
    "musmanagerclient": dict(mmp="oss.FCL.sf.app.mmsharinguis/mmsharing/mmshmanagercli/group/musmanagerclient.mmp",
                             flags=API_REF_LAST),   # musmanager.h -> sipstrconsts.h (the SIP stack is not in the release)   # <- phoneuiview
}

if os.environ.get("PH_DBG_MSG"):
    for _k, _fs in (("mce", ["mceui.cpp"]), ("smum", ["SMSU.CPP"]), ("muiu", ["MuiuMsgEditorService.cpp"]),
                    ("msgeditormodel", ["MsgEditorDocument.cpp"]), ("smsviewer", ["MsgSmsViewerAppUi.cpp"]),
                    ("unieditor", ["UniEditorAppUi.cpp", "UniEditorOperation.cpp", "UniEditorSendOperation.cpp"]),
                    ("unismsplugin", ["UniSmsPlugin.cpp"]), ("msgs", ["CMsvCachedStore.cpp"])):
        COMPONENTS[_k].update(drop=COMPONENTS[_k].get("drop", []) + _fs,
                              extra=COMPONENTS[_k].get("extra", []) + ["toolchain/shims/dbg_phmsg/" + _f for _f in _fs])
    # smcm already swaps SMUTHDR.CPP for the OURS fix (smcm_fix): trace that copy instead
    COMPONENTS["smcm"]["extra"] = [("toolchain/shims/dbg_phmsg/SMUTHDR.CPP" if e.endswith("smcm_fix/SMUTHDR.CPP") else e) for e in COMPONENTS["smcm"]["extra"]]


def rom_name(key: str, targettype: str = "dll") -> str:
    c = COMPONENTS[key]
    if "rom" in c:
        return c["rom"]
    return key + (".exe" if targettype in ("exe", "exexp", "stdexe") else ".dll")


def _check_duplicate_keys(path: str = __file__) -> None:
    """A repeated key in the COMPONENTS literal silently replaces the earlier entry (the Clock
    app registered as "clock" displaced classicui's clock.dll, and only a ROM link noticed). Refuse it.
    (Also run over components_s4.py: its "stsserver" once hid a second one.)"""
    import ast
    tree = ast.parse(open(os.path.abspath(path), encoding="utf-8").read())
    for node in ast.walk(tree):
        if isinstance(node, ast.Dict):
            keys = [k.value for k in node.keys if isinstance(k, ast.Constant)]
            dup = sorted({k for k in keys if keys.count(k) > 1})
            if dup:
                raise SystemExit(f"{os.path.basename(path)}: duplicate registry key(s) {dup}")


_check_duplicate_keys()

# PHOREPOC_S4=1: the Symbian^4 registry (Qt 4.7 / Orbit / the Qt homescreen) on top of this one
if os.environ.get("PHOREPOC_S4") == "1":
    import components_s4 as _S4  # noqa: E402
    _check_duplicate_keys(_S4.__file__)
    COMPONENTS.update(_S4.COMPONENTS)

# (PHOREPOC_QT48=1 only: the mmps are generated by tools/phorepoc-qt48/)
if os.environ.get("PHOREPOC_QT48") == "1":
    import components_qt48 as _QT48  # noqa: E402
    _check_duplicate_keys(_QT48.__file__)
    COMPONENTS.update(_QT48.COMPONENTS)

# the optional codec pack (AAC, FFmpeg) is its own repository, built in as a layer (codecpack: PHOREPOC_ADAPTATIONS)

import components_apps as _APPS  # noqa: E402
_check_duplicate_keys(_APPS.__file__)
for _k in _APPS.COMPONENTS:
    assert _k not in COMPONENTS, "components_apps: key already in components.py: " + _k
COMPONENTS.update(_APPS.COMPONENTS)

# MdS (and Photos' MdS data source) read the TMdC* records in place from a serialization buffer that keeps only 2-byte
# alignment (mdcserializationbuffer.cpp pads to even sizes), so a TInt64 / TReal64 member lands on a 2-aligned address.
# armv5te g++ loads such a member with LDRD, which faults on it (alignment fault, fsr 1: the harvester in
# CMdEProperty::NewLC); armv5t has no LDRD/STRD, so the 64-bit members become two LDR/STR, which the board allows
# unaligned (SCTLR.A off)
for _k, _c in COMPONENTS.items():
    if "oss.FCL.sf.mw.mds/" in _c.get("mmp", "") or _k == "glxdatasourcemde":
        _c["arm_flags"] = list(_c.get("arm_flags", [])) + ["-march=armv5t"]

import components_phetty as _PHETTY  # noqa: E402
for _k in _PHETTY.COMPONENTS:
    assert _k not in COMPONENTS, "components_phetty: key already in components.py: " + _k
COMPONENTS.update(_PHETTY.COMPONENTS)

import components_imageapps as _IMGAPPS  # noqa: E402
for _k in _IMGAPPS.COMPONENTS:
    assert _k not in COMPONENTS, "components_imageapps: key already in components.py: " + _k
COMPONENTS.update(_IMGAPPS.COMPONENTS)

import components_devmenu as _DEVMENU  # noqa: E402
for _k in _DEVMENU.COMPONENTS:
    assert _k not in COMPONENTS, "components_devmenu: key already in components.py: " + _k
COMPONENTS.update(_DEVMENU.COMPONENTS)

# The adaptations built with core (PHOREPOC_ADAPTATIONS; their registry/ dirs are on sys.path, paths.py): each one's
# registry/components_<name>.py adds the board's own components. A key may not be defined twice.
# Its optional EXTEND table adds the board's hardware to a core component without redefining it:
# {key: dict(drop=[source basenames], extra=[OS paths], ...)} -- list values are appended, others set
# (phgl: a SoC swaps the null GPU channel for its own).
import importlib as _il  # noqa: E402
import paths as _P  # noqa: E402
_EXTEND = []
for _reg in _P.ADAPTATION_REGISTRIES:
    for _f in sorted(os.listdir(_reg)):
        if _f.startswith("components_") and _f.endswith(".py"):
            _m = _il.import_module(_f[:-3])
            for _k in _m.COMPONENTS:
                assert _k not in COMPONENTS, f"{_reg}/{_f}: key already registered: {_k}"
            COMPONENTS.update(_m.COMPONENTS)
            _EXTEND += [(f"{_reg}/{_f}", _k, _v) for _k, _v in getattr(_m, "EXTEND", {}).items()]
for _src, _k, _v in _EXTEND:
    assert _k in COMPONENTS, f"{_src}: EXTEND of an unknown component: {_k}"
    _c = COMPONENTS[_k] = dict(COMPONENTS[_k])
    for _field, _val in _v.items():
        _c[_field] = list(_c.get(_field) or []) + list(_val) if isinstance(_val, list) else _val

# Canvas render buffer cache budget (perf 2026-10-26): the release keeps 0 KB of unused render buffers, so a hidden window
# is redrawn in full into a new buffer when shown again; huicanvastexturecache_ph.cpp keeps up to 8 MB of them.
COMPONENTS["hitchcock"]["drop"] = list(COMPONENTS["hitchcock"].get("drop") or []) + ["huicanvastexturecache.cpp"]
COMPONENTS["hitchcock"]["extra"] = list(COMPONENTS["hitchcock"].get("extra") or []) + [_AG + "huicanvastexturecache_ph.cpp"]
# huicanvaswshwgc_ph.cpp: window-server text keeps its sRGB pen colour. The original maps it to linear for the OpenVG of its
# hardware; with ours a mid-tone text colour came out too dark (menu labels 67 of 255 where BitGDI draws 140).
COMPONENTS["hitchcock"]["drop"] = COMPONENTS["hitchcock"]["drop"] + ["huicanvaswshwgc.cpp"]
COMPONENTS["hitchcock"]["extra"] = COMPONENTS["hitchcock"]["extra"] + [_AG + "huicanvaswshwgc_ph.cpp"]
# HuiFxVisualLayer_ph.cpp: effects (a dimmed window) of a window that does not begin at the display's corner
COMPONENTS["hitchcock"]["drop"] = COMPONENTS["hitchcock"]["drop"] + ["HuiFxVisualLayer.cpp"]
COMPONENTS["hitchcock"]["extra"] = COMPONENTS["hitchcock"]["extra"] + [_AG + "HuiFxVisualLayer_ph.cpp"]
if os.environ.get("ALF_TIMING") == "1":   # huicanvaswspainter_ph.cpp: the time per canvas command (off: ~5% of the compositor)
    COMPONENTS["hitchcock"]["defs"] = list(COMPONENTS["hitchcock"].get("defs") or []) + ["PH_ALF_TIMING"]

# Staged as sflibopenvgrefimpl.dll at ALF>=s2 in place of the default one.
if _ALFTRACE:
    _riw = dict(COMPONENTS["sflibopenvgrefimpl"])
    _riw["drop"] = list(_riw["drop"]) + ["riminiegl.cpp", "riapi.cpp"]
    _riw["extra"] = [e for e in _riw["extra"] if not e.endswith("sfopenvg_board/riImage.cpp")] + [
        "toolchain/shims/alf_fix/gen/riImage_ph.cpp", "toolchain/shims/alf_fix/gen/riMiniEGL_ph.cpp", "toolchain/shims/alf_fix/ri_assert.cpp",
        "toolchain/shims/alf_fix/gen/riApi_ph.cpp", "toolchain/shims/alf_fix/ri_fastblit.cpp"]
    _riw["defs"] = list(_riw["defs"]) + ["PH_ALF_FASTCLEAR"]   # riImage.cpp Surface::clear row fast path (the alf window mask clear took minutes)
    if os.environ.get("ALF_TIMING") == "1":   # time every vgDrawImage/vgDrawPath/vgClear ("RI time inside the calls"; off: ~5% of the compositor)
        _riw["defs"] = list(_riw["defs"]) + ["PH_RI_TIMING"]
    _riw["libs"] = list(_riw.get("libs", [])) + ["hal.lib"]   # ri_fastblit.cpp: HAL::Get(EFastCounterFrequency)
    if _ALFQUIET:   # its RI counters / slow-call lines too
        _riw["flags"] = list(_riw.get("flags") or []) + _ALFT_FLAGS
    _riw.update(alf=2, rom="sflibopenvgrefimpl_alf.dll", rom_as="sflibopenvgrefimpl.dll")
    COMPONENTS["sflibopenvgrefimpl_alf"] = _riw
