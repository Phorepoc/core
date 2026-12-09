# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""components_qt48 -- Qt 4.8.7 for the S^3 firmware, merged into components.COMPONENTS.

Keys are qt48_*; ROM names are the real Qt names (QtCore.dll ...). The mmps are the ones qmake GENERATES
(tools/phorepoc-qt48/qt_configure_symbian.sh + qt_mocables.sh), copied into the source module directory they were
written for by tools/phorepoc-qt48/qt_stage_mmps.sh. Export ordinals follow 4.8.7's frozen src/s60installs/eabi/*.def.
ARM: `ARM_VFP=1 python3 tools/emitter/build_mmp.py qt48_core` ... No C++ exceptions (QT_NO_EXCEPTIONS,
qt-patches/0001): the ROM's leave model is setjmp TRAP.
"""
import os

from paths import OS_ROOT, SYMBIAN, BUILD, EPOC32_ROOT  # noqa: E402
QB = os.path.join(BUILD, "qt48")
QT = os.path.join(QB, "qt-src")
QTINC = os.path.join(QB, "qt-symbian", "include")

# the generated mmps name /epoc32/mkspecs/... (where a Qt INSTALL put the mkspecs): the source tree's are the same
_MKSPECS = ["-I" + os.path.join(QT, "mkspecs", "common", "symbian", "stl-off"),
            "-I" + os.path.join(QT, "mkspecs", "common", "symbian", "header-wrappers"),
            "-I" + os.path.join(QT, "mkspecs", "common", "symbian"),
            "-I" + os.path.join(QB, "qt-symbian", "src", "corelib", "global")]    # configure's qconfig.h/.cpp

# x32 only (container paths): gcc's freestanding C++ headers (<exception>, <typeinfo>, <new>) AFTER everything of ours -- the 4.7 set's recipe
_X32CXX = ["-idirafter", "/usr/include/c++/13", "-idirafter", "/usr/include/x86_64-linux-gnu/c++/13/x32",
           "-idirafter", os.path.join(OS_ROOT, "toolchain", "shims", "qt_cxxstd")]
_QTDEFS = ["SYMBIAN_E32_ATOMIC_API", "QT_NO_EXCEPTIONS", "__declspec(x)=", "__SOFTFP="]


def _qt(module: str, mmp: str, flags=(), **kw) -> dict:
    specs = [f for f in _MKSPECS if "stl-off" not in f] if "stl-off" in kw.get("noinc", []) else _MKSPECS
    d = dict(mmp=os.path.join(QT, "src", module, mmp), flags=specs + list(flags), defs=_QTDEFS, vfp=True)
    d["x32_flags"] = _X32CXX
    d.update(kw)
    return d


def _dll(module, mmp, rom, deffile, **kw):
    return _qt(module, mmp, rom=rom, allow_wsd=True, cdriver=True, rtti=True, sis=True,
               **{"def": os.path.join(QT, "src/s60installs/eabi", deffile)}, **kw)


COMPONENTS = {
    "qt48_core": _dll("corelib", "QtCore_dll.mmp", "QtCore.dll", "QtCoreu.def", drop=["qatomic_generic_armv6.cpp"]),
    # import_typeinfo: QS60MainAppUi derives CAknAppUi -- its real typeinfo from avkon, so an app's
    # dynamic_cast<CAknAppUi*>(CEikonEnv::Static()->AppUi()) finds it (else NULL: King Oddball never asked for landscape)
    "qt48_gui": _dll("gui", "QtGui_dll.mmp", "QtGui.dll", "QtGuiu.def", import_typeinfo=True),
    "qt48_network": _dll("network", "QtNetwork_dll.mmp", "QtNetwork.dll", "QtNetworku.def"),
    "qt48_svg": _dll("svg", "QtSvg_dll.mmp", "QtSvg.dll", "QtSvgu.def"),
    # -fpie: qsqlrecord.cpp takes &QVectorData::shared_null - 8 as an absolute 32-bit immediate (R_X86_64_32, out of range at link); PIE code uses the rip-relative form the prelinker aims
    "qt48_sql": _dll("sql", "QtSql_dll.mmp", "QtSql.dll", "QtSqlu.def", x32_flags=_X32CXX + ["-fpie"]),
    "qt48_xml": _dll("xml", "QtXml_dll.mmp", "QtXml.dll", "QtXmlu.def"),
    # (4.8 folded the per-platform qts60plugin_* helpers into QtCore/QtGui: qt_resolveS60PluginFunc is an ABSENT slot)
    # Qt's E32Main -> main() glue (a static library every Qt program links)
    "qt48_main": _qt("s60main", "qtmain_lib.mmp"),
    # OURS: logs each Qt start-up step (find where a Qt app stops)
    "qt48_test": dict(mmp=os.path.join(OS_ROOT, "src", "qt48", "qttest", "qttest.mmp"), rom="qttest.exe", defs=_QTDEFS, rtti=True,
                      cdriver=True, vfp=True,
                      rom_data=["resource\\apps\\qttest_icon.mif=" + os.path.join(OS_ROOT, "src/qt48/qttest/data/qttest_icon.mif")],
                      flags=_MKSPECS + ["-I" + QTINC] + ["-I" + os.path.join(QTINC, m) for m in ("QtCore", "QtGui")]),
    # OURS: a minimal Qt hello (QApplication + QLabel + QPushButton)
    "qt48_hello": dict(mmp=os.path.join(OS_ROOT, "src", "qt48", "qthello", "qthello.mmp"), rom="qthello.exe", defs=_QTDEFS, rtti=True,
                       cdriver=True, vfp=True,
                       flags=_MKSPECS + ["-I" + QTINC] + ["-I" + os.path.join(QTINC, m) for m in ("QtCore", "QtGui")]),
}

# Q2: QtScript (JavaScriptCore) + QtDeclarative (Qt Quick 1) -- the mmps qmake generated (qconfig.h edited to drop
# QT_NO_SCRIPT/QT_NO_DECLARATIVE/QT_NO_XMLPATTERNS, see qt48-build.md Q2)
COMPONENTS.update({
    "qt48_script": _dll("script", "QtScript_dll.mmp", "QtScript.dll", "QtScriptu.def", noinc=["stl-off"],
                        flags=["-I" + os.path.join(OS_ROOT, "tools", "phorepoc-qt48", "shims"),
                               "-I" + os.path.join(SYMBIAN, "kernelhwsrv", "kernel", "eka", "compsupp", "symcpp"),
                               "-DENABLE_JIT=0", "-DENABLE_YARR_JIT=0", "-DENABLE_ASSEMBLER=0"]),
    "qt48_declarative": _dll("declarative", "QtDeclarative_dll.mmp", "QtDeclarative.dll", "QtDeclarativeu.def"),
})

_MOB = os.path.join(SYMBIAN, "symbian-2010", "oss.FCL.sf.mw.qtmobility", "src")
COMPONENTS["qt48_multimediakit"] = dict(
    mmp=os.path.join(OS_ROOT, "src", "qt48", "qtmultimediakit", "QtMultimediaKit.mmp"), rom="QtMultimediaKit.dll",
    flags=_MKSPECS + ["-I" + os.path.join(QT, "include")] + ["-I" + os.path.join(QT, "include", m) for m in ("QtCore", "QtGui", "QtNetwork")]
          + ["-I" + os.path.join(_MOB, "global"), "-I" + os.path.join(QB, "mobility", "multimedia")] + ["-I" + os.path.join(_MOB, "multimedia", s) for s in ("", "audio", "video", "effects")]
          + ["-I" + os.path.join(EPOC32_ROOT, "", "include", "mmf", "common"), "-I" + os.path.join(EPOC32_ROOT, "", "include", "mmf", "server")],
    defs=_QTDEFS + ["QT_BUILD_MULTIMEDIA_LIB", "QT_MAKEDLL"], vfp=True, allow_wsd=True, cdriver=True, rtti=True,
    **{"def": os.path.join(_MOB, "s60installs", "eabi", "QtMultimediaKitu.def")})


# OURS: a minimal Qt Quick 1 test (QDeclarativeView + an inline QML string)
COMPONENTS["qt48_qmlhello"] = dict(mmp=os.path.join(OS_ROOT, "src", "qt48", "qmlhello", "qmlhello.mmp"), rom="qmlhello.exe", defs=_QTDEFS, rtti=True,
                                   cdriver=True, vfp=True,
                                   flags=_MKSPECS + ["-I" + QTINC] + ["-I" + os.path.join(QTINC, m) for m in ("QtCore", "QtGui", "QtDeclarative", "QtScript", "QtNetwork")])


# ---- Qt Mobility 1.2.0 (upstream tag v1.2.0, LGPL; tools/phorepoc-qt48/build_qtmobility_sis.sh) --------------------------------
# The mmps are the ones qmake generated from features/config.pri.symbian3 (one per DLL the real firmware carries: the module DLLs
# and the plug-ins). Keys are the lower-cased lib stems so an mmp's `LIBRARY QtSensors.lib` resolves to the component of that name;
# (the S4 line no longer registers 1.0.3 copies of serviceframework/publishsubscribe/systeminfo: Orbit uses these.)
QTM = os.path.join(QB, "qtm12-src")
_QTMINC = ["-I" + os.path.join(QTM, "src", "global"), "-I" + os.path.join(QTM, "include")] + \
          ["-I" + os.path.join(QTM, "include", "Qt" + m) for m in (
              "Bearer", "Contacts", "Feedback", "Gallery", "Location", "Messaging", "Organizer", "PublishSubscribe", "Sensors",
              "ServiceFramework", "SystemInfo", "Versit", "VersitOrganizer", "Mobility")]
_QTQINC = ["-I" + os.path.join(QT, "include")] + ["-I" + os.path.join(QT, "include", m) for m in (
    "QtCore", "QtGui", "QtNetwork", "QtXml", "QtSql", "QtSvg", "QtDeclarative", "QtScript")]


def _qtm(rel, deffile=None, **kw):
    d = dict(mmp=os.path.join(QTM, rel), flags=_MKSPECS + _QTQINC + _QTMINC, defs=_QTDEFS, vfp=True, allow_wsd=True,
             cdriver=True, rtti=True, x32_flags=_X32CXX)
    if deffile:
        d["def"] = os.path.join(QTM, "src", "s60installs", "eabi", deffile)
    d.update(kw)
    return d


_QTM12 = {   # key: (mmp, .def or None for a plug-in, ROM/installed file name)
    "qtbearer": ("src/bearer/QtBearer_dll.mmp", "QtBeareru.def", "QtBearer.dll"),
    "qtsensors": ("src/sensors/QtSensors_dll.mmp", "QtSensorsu.def", "QtSensors.dll"),
    "qtlocation": ("src/location/QtLocation_dll.mmp", "QtLocationu.def", "QtLocation.dll"),
    "qtversit": ("src/versit/QtVersit_dll.mmp", "QtVersitu.def", "QtVersit.dll"),
    "qtcontacts": ("src/contacts/QtContacts_dll.mmp", "QtContactsu.def", "QtContacts.dll"),
    "qtorganizer": ("src/organizer/QtOrganizer_dll.mmp", "QtOrganizeru.def", "QtOrganizer.dll"),
    "qtversitorganizer": ("src/versitorganizer/QtVersitOrganizer_dll.mmp", "QtVersitOrganizeru.def", "QtVersitOrganizer.dll"),
    "qtfeedback": ("src/feedback/QtFeedback_dll.mmp", "QtFeedbacku.def", "QtFeedback.dll"),
    "qtgallery": ("src/gallery/QtGallery_dll.mmp", "QtGalleryu.def", "QtGallery.dll"),
    "qtmessaging": ("src/messaging/QtMessaging_dll.mmp", "QtMessagingu.def", "QtMessaging.dll"),
    # plug-ins (no .def: nothing links against them)
    "qtsensors_generic": ("plugins/sensors/generic/qtsensors_generic_dll.mmp", None, "qtsensors_generic.dll"),
    "qtsensors_sym": ("plugins/sensors/symbian/qtsensors_sym_dll.mmp", None, "qtsensors_sym.dll"),
    "qtfeedback_symbian": ("plugins/feedback/symbian/qtfeedback_symbian_dll.mmp", None, "qtfeedback_symbian.dll"),
    "qtfeedback_mmk": ("plugins/feedback/mmk/qtfeedback_mmk_dll.mmp", None, "qtfeedback_mmk.dll"),
    "qtcontacts_symbian": ("plugins/contacts/symbian/plugin/qtcontacts_symbian_dll.mmp", None, "qtcontacts_symbian.dll"),
    "qtcontacts_serviceactionmanager": ("plugins/contacts/serviceactionmanager/qtcontacts_serviceactionmanager_dll.mmp", None,
                                        "qtcontacts_serviceactionmanager.dll"),
    "qtorganizer_symbian": ("plugins/organizer/symbian/qtorganizer_symbian_dll.mmp", None, "qtorganizer_symbian.dll"),
    "qtlandmarks_symbian": ("plugins/landmarks/symbian_landmarks/qtlandmarks_symbian_dll.mmp", None, "qtlandmarks_symbian.dll"),
    "qtgeoservices_nokia": ("plugins/geoservices/nokia/qtgeoservices_nokia_dll.mmp", None, "qtgeoservices_nokia.dll"),
    "qtversit_backuphandler": ("plugins/versit/backuphandler/qtversit_backuphandler_dll.mmp", None, "qtversit_backuphandler.dll"),
    "qtversit_vcardpreserver": ("plugins/versit/vcardpreserver/qtversit_vcardpreserver_dll.mmp", None, "qtversit_vcardpreserver.dll"),
}
_QTM12_S4 = {   # the modules + servers Orbit/Hb/hs use (the S4 line used 1.0.3 copies of these until 2026-11-09)
    "qtserviceframework": ("src/serviceframework/QtServiceFramework_dll.mmp", "QtServiceFrameworku.def", "QtServiceFramework.dll"),
    "qtpublishsubscribe": ("src/publishsubscribe/QtPublishSubscribe_dll.mmp", "QtPublishSubscribeu.def", "QtPublishSubscribe.dll"),
    "qtsysteminfo": ("src/systeminfo/QtSystemInfo_dll.mmp", "QtSystemInfou.def", "QtSystemInfo.dll"),
    # the two servers of the stock package (the service framework's database manager, the publish&subscribe path mapper)
    "qsfwdatabasemanagerserver": ("src/serviceframework/databasemanagerserver_symbian/qsfwdatabasemanagerserver_exe.mmp", None,
                                  "qsfwdatabasemanagerserver.exe"),
    "qpspathmapperserver": ("src/publishsubscribe/psmapperserver_symbian/qpspathmapperserver_exe.mmp", None, "qpspathmapperserver.exe"),
}
_QTM12.update(_QTM12_S4)     # also on the S^4 line: Orbit/Hb/hs link the stock 1.2.x
# QtMessaging's Symbian engines use the commonemail client API (EPL: oss.FCL.sf.app.commonemail/email_plat)
_EMAILINC = ["-I" + os.path.join(SYMBIAN, "symbian-2010", "oss.FCL.sf.app.commonemail", "email_plat", d, "inc")
             for d in ("email_client_api", "email_services_api")]
for _k, (_m, _d, _r) in _QTM12.items():
    COMPONENTS[_k] = _qtm(_m, _d, rom=_r, sis=True,
                          **(dict(flags=_MKSPECS + _QTQINC + _QTMINC + _EMAILINC) if _k == "qtmessaging" else {}))

# the QML import plug-ins (plugins/declarative; the firmware's declarative_*.dll). messaging/multimedia ride on qtmessaging / the 1.2 QtMultimediaKit.
for _n in ("contacts", "feedback", "gallery", "location", "messaging", "organizer", "publishsubscribe", "sensors", "serviceframework", "systeminfo"):
    COMPONENTS["declarative_" + _n] = _qtm("plugins/declarative/%s/declarative_%s_dll.mmp" % (_n, _n), None,
                                           rom="declarative_%s.dll" % _n, sis=True,
                                           flags=_MKSPECS + _QTQINC + _QTMINC + ["-I" + os.path.join(QT, "include", "QtDeclarative")])

# QtMultimediaKit 1.2 (qmake's mmp, VERSION 1.513 = 1.2.1) REPLACES the 1.0 build above under the same key (qtmultimediakit
# -> qt48_multimediakit): the 1.2 .def keeps/extends the ordinals. The 1.0 build stays as qt48_multimediakit_10.
COMPONENTS["qt48_multimediakit_10"] = COMPONENTS["qt48_multimediakit"]
_MMINC = ["-I" + os.path.join(QTM, "src", "multimedia", s) for s in ("", "audio", "video", "effects")] +          ["-I" + os.path.join(EPOC32_ROOT, "include", "mmf", "common"), "-I" + os.path.join(EPOC32_ROOT, "include", "mmf", "server")]
COMPONENTS["qt48_multimediakit"] = _qtm("src/multimedia/QtMultimediaKit_dll.mmp", "QtMultimediaKitu.def", rom="QtMultimediaKit.dll", sis=True,
                                        flags=_MKSPECS + _QTQINC + _QTMINC + _MMINC + ["-I" + os.path.join(QTM, "include", "QtMultimediaKit")])
for _k, _m in {"qtmultimediakit_ecamengine": "plugins/multimedia/symbian/ecam/qtmultimediakit_ecamengine_dll.mmp",
               "qtmultimediakit_mmfengine": "plugins/multimedia/symbian/mmf/qtmultimediakit_mmfengine_dll.mmp",
               "qtmultimediakit_m3u": "plugins/multimedia/m3u/qtmultimediakit_m3u_dll.mmp",
               "declarative_multimedia": "plugins/declarative/multimedia/declarative_multimedia_dll.mmp"}.items():
    COMPONENTS[_k] = _qtm(_m, None, rom=_k + ".dll", sis=True,
                          flags=_MKSPECS + _QTQINC + _QTMINC + _MMINC + ["-I" + os.path.join(QT, "include", "QtDeclarative")])


# ---- Qt Quick Components for Symbian 1.1.3 (package 0x200346DE; tools/phorepoc-qt48/build_qtcomponents_sis.sh) -------------------------
# BSD sources (Nokia's qt-components, src/symbian). The mmps are the ones qmake generated (symbian3 + mobility + symbian_internal).
# QML import plug-ins: nothing links against them, so no .def.
QTC = os.path.join(QB, "qtcomp-src")
_QTCINC = ["-I" + os.path.join(QTC, "src", "symbian"), "-I" + os.path.join(QTC, "src", "symbian", "indicators"),
           "-I" + os.path.join(QTC, "src", "components")]
for _k, (_m, _r) in {
        "symbianplugin_1_1_3": ("src/symbian/symbianplugin_1_1_3_dll.mmp", "symbianplugin_1_1_3.dll"),
        "symbianextrasplugin_1_1_3": ("src/symbian/extras/symbianextrasplugin_1_1_3_dll.mmp", "symbianextrasplugin_1_1_3.dll"),
        "qtcomponentsplugin": ("src/components/qtcomponentsplugin_dll.mmp", "qtcomponentsplugin.dll")}.items():
    COMPONENTS[_k] = dict(mmp=os.path.join(QTC, _m), flags=_MKSPECS + _QTQINC + _QTMINC + _QTCINC + ["-I" + os.path.join(QTC, os.path.dirname(_m))],
                          defs=_QTDEFS, vfp=True, allow_wsd=True, cdriver=True, rtti=True, x32_flags=_X32CXX, rom=_r, sis=True)
# symbian_internal (the ROM build of a real phone): the status bar's battery/signal/indicators from Avkon's shared status pane data;
# toolchain/shims/qtcomp_internal stands in for the product header and the few Avkon states of later releases
_QTCSHIM = os.path.join(OS_ROOT, "toolchain/shims/qtcomp_internal")
COMPONENTS["symbianplugin_1_1_3"]["flags"] = COMPONENTS["symbianplugin_1_1_3"]["flags"] + [
    "-I" + _QTCSHIM, "-include", os.path.join(_QTCSHIM, "qtcomp_compat.h")]

# The Components 1.0 plug-ins (`import com.nokia.symbian 1.0`, the version Anna-era apps import): the real 1.1 package ships them beside
# the 1.1 ones (qtcomponents_1_1.pkg "DEPLOYMENT 1.0 ..."). Same sources one release back (qt-components, parent of ff4b5c76
# "switching to version 1.1"), same configure.
QTC10 = os.path.join(QB, "qtcomp10-src")
_QTCINC10 = ["-I" + os.path.join(QTC10, "src", "symbian"), "-I" + os.path.join(QTC10, "src", "symbian", "indicators"),
             "-I" + os.path.join(QTC10, "src", "components")]
for _k, (_m, _r) in {
        "symbianplugin_1_0": ("src/symbian/symbianplugin_1_0_dll.mmp", "symbianplugin_1_0.dll"),
        "symbianextrasplugin_1_0": ("src/symbian/extras/symbianextrasplugin_1_0_dll.mmp", "symbianextrasplugin_1_0.dll"),
        "qtcomponentsplugin_1_0": ("src/components/qtcomponentsplugin_1_0_dll.mmp", "qtcomponentsplugin_1_0.dll")}.items():
    COMPONENTS[_k] = dict(mmp=os.path.join(QTC10, _m), flags=_MKSPECS + _QTQINC + _QTMINC + _QTCINC10 + ["-I" + os.path.join(QTC10, os.path.dirname(_m))],
                          defs=_QTDEFS, vfp=True, allow_wsd=True, cdriver=True, rtti=True, x32_flags=_X32CXX, rom=_r, sis=True)
# configured with symbian_internal as 1.1 (build_qtcomponents_sis.sh): the same stand-in header for the later Avkon states
COMPONENTS["symbianplugin_1_0"]["flags"] = COMPONENTS["symbianplugin_1_0"]["flags"] + [
    "-I" + _QTCSHIM, "-include", os.path.join(_QTCSHIM, "qtcomp_compat.h")]


# ---- QtWebKit (src/3rdparty/webkit; package 0x200267C2 "QtWebKit"; tools/phorepoc-qt48/build_qtwebkit_sis.sh) -------------------------
# jscore.lib + webcore.lib are the static libraries QtWebKit.dll links (keys = the lib stems so STATICLIBRARY resolves). First step:
# JavaScriptCore as an interpreter (JIT, YARR JIT and assembler off). wk_math.h gives the global isnan/isinf/signbit/isfinite that
# Symbian's math.h had; the shims/cmath keeps libstdc++/newlib <cmath> out.
_WK = os.path.join(QT, "src", "3rdparty", "webkit", "Source")
_WKSHIMS = os.path.join(OS_ROOT, "tools", "phorepoc-qt48", "shims", "webkit")
_WKFLAGS = (["-I" + _WKSHIMS, "-I" + os.path.dirname(_WKSHIMS), "-DENABLE_JIT=0", "-DENABLE_YARR_JIT=0", "-DENABLE_ASSEMBLER=0", "-include", os.path.join(_WKSHIMS, "wk_math.h"),
             "-I" + os.path.join(SYMBIAN, "kernelhwsrv", "kernel", "eka", "compsupp", "symcpp")]
            + ["-I" + os.path.join(QT, "include")] + ["-I" + os.path.join(QT, "include", m) for m in ("QtCore", "QtGui", "QtNetwork")])
COMPONENTS["jscore"] = _qt("3rdparty/webkit/Source/JavaScriptCore", "jscore_lib.mmp", noinc=["stl-off"], flags=_WKFLAGS)
COMPONENTS["webcore"] = _qt("3rdparty/webkit/Source/WebCore", "webcore_lib.mmp", noinc=["stl-off"], flags=_WKFLAGS)
COMPONENTS["qt48_webkit"] = dict(
    _dll("3rdparty/webkit/Source/WebKit/qt", "QtWebKit_dll.mmp", "QtWebKit.dll", os.path.join(_WK, "WebKit", "qt", "symbian", "eabi", "QtWebKitu.def"),
         noinc=["stl-off"], flags=_WKFLAGS), sis=True)

# the QtWebKit QML import (`import QtWebKit 1.0`: WebView) and the Symbian platform plug-in (select popups etc.), shipped with QtWebKit.dll
for _k, (_m, _f, _r) in {
        "qmlwebkitplugin": ("3rdparty/webkit/Source/WebKit/qt/declarative", "qmlwebkitplugin_dll.mmp", "qmlwebkitplugin.dll"),
        "webkitplatformplugin": ("3rdparty/webkit/Source/WebKit/qt/symbian/platformplugin", "platformplugin_dll.mmp", "platformplugin.dll")}.items():
    COMPONENTS["qt48_" + _k] = _qt(_m, _f, rom=_r, allow_wsd=True, cdriver=True, rtti=True, sis=True, noinc=["stl-off"],
                                   flags=_WKFLAGS + ["-I" + os.path.join(_WK, "WebKit", "qt", "Api"), "-I" + os.path.join(QT, "include", "QtWebKit"),
                                                     "-I" + os.path.join(QT, "include", "QtDeclarative")])

# ---- IAP client stand-in (package 0x200345C8 "IAP" 3.23.7; tools/phorepoc-qt48/build_iap_sis.sh) ---------------------------------------
# OURS (os/src/phorepoc/iapclient): iapclientapi.dll, UID3 0x2FF345C1, VERSION 0.518; the build script copies the sources to
# <build>/qt48/iap-src and runs the host moc there (moc_iapclient.cpp), so the mmp points at the copy. .def ordinals 5/13/16 are
# fixed by the one consumer we know; the rest are ours.
_IAP = os.path.join(QB, "iap-src")
COMPONENTS["iapclientapi"] = dict(
    mmp=os.path.join(_IAP, "iapclientapi.mmp"), flags=_MKSPECS + ["-I" + QTINC, "-I" + os.path.join(QTINC, "QtCore")],
    defs=_QTDEFS, vfp=True, x32_flags=_X32CXX, allow_wsd=True, cdriver=True, rtti=True, sis=True, rom="iapclientapi.dll",
    **{"def": os.path.join(_IAP, "eabi", "iapclientapiu.def")})


# ---- the rest of the Qt package: phonon (+ its MMF backend), XmlPatterns, Multimedia, OpenGL, OpenVG and the Qt plug-ins -------------------
# Same layout as Nokia's Qt package for the Symbian^3 phones (src/s60installs/qt.iby). The mmps are the ones qmake generated with
# `-phonon -multimedia -xmlpatterns -openssl -openvg -opengl es2` (build_qt_sis.sh `configure-full`); QtNetwork's is the same
# module rebuilt WITH SSL (qsslsocket*, QSslError ...: Qt resolves libssl/libcrypto by ordinal at run time, symbian branch of
# qsslsocket_openssl_symbols.cpp). phonon is Qt's bundled src/3rdparty/phonon (LGPL 2.1), the MMF backend src/3rdparty/phonon/mmf.
_QINCS = ["-I" + os.path.join(QT, "include")] + ["-I" + os.path.join(QT, "include", m) for m in (
    "QtCore", "QtGui", "QtNetwork", "QtXml", "QtScript", "QtDeclarative", "QtXmlPatterns", "QtMultimedia", "QtOpenGL", "QtOpenVG", "QtSvg", "QtTest")]
_PHINC = ["-I" + os.path.join(QT, "src", "3rdparty", "phonon", "phonon"), "-I" + os.path.join(QT, "src", "3rdparty", "phonon"),
          "-I" + os.path.join(QT, "src", "3rdparty", "phonon", "mmf"), "-I" + os.path.join(QT, "include", "phonon")]
# Qt's own design (phonon.pro adds stlportv5 for numeric_limits only): the stl-off <new> (a no-op over euser's) comes before
# STLport's -- the generated mmps list it first; our registry flags would put it after the mmp's include dirs. symcpp.h: what gcce.h
# pre-includes (std::nothrow_t) for a module without STDCPP.
_STLOFF_FIRST = dict(arm_incs_first=True, incs_first=[os.path.join(QT, "mkspecs", "common", "symbian", "stl-off"), "toolchain/shims/stlport_board"],
                     arm_flags=["-include", "symcpp.h"])
COMPONENTS.update({
    "qt48_network": _dll("network", "QtNetwork_dll.mmp", "QtNetwork.dll", "QtNetworku.def"),   # (now with SSL)
    "qt48_xmlpatterns": _dll("xmlpatterns", "QtXmlPatterns_dll.mmp", "QtXmlPatterns.dll", "QtXmlPatternsu.def", flags=_QINCS, noinc=["stl-off"],
                              cxx_eh=True, defs=[d for d in _QTDEFS if d != "QT_NO_EXCEPTIONS"] + ["__SYMBIAN_STDCPP_SUPPORT__"],
                              # Qt's stl.prf recipe for a module that needs std::bad_alloc (QT_CATCH in qdebug.h once exceptions are on): STLport's <new>
                              # (the real stdnew header) instead of stl-off's, __SYMBIAN_STDCPP_SUPPORT__, and stdnew.dll for its ordinals
                              arm_incs_first=True, incs_first=[os.path.join(BUILD, "epoc32", "include", "stdapis", "stlportv5"), "toolchain/shims/stlport_board"],
                              libs=["stdnew.lib"]),   # Patternist reports errors by C++ exceptions
    "qt48_phonon": _dll("phonon", "phonon_dll.mmp", "phonon.dll", "phononu.def", flags=_QINCS + _PHINC, **_STLOFF_FIRST),
    "qt48_multimedia": _dll("multimedia", "QtMultimedia_dll.mmp", "QtMultimedia.dll", "QtMultimediau.def", flags=_QINCS),
    "qt48_opengl": _dll("opengl", "QtOpenGL_dll.mmp", "QtOpenGL.dll", "QtOpenGLu.def", flags=_QINCS),
    # __OPENVGHEADERS_USE_VG_1_1: what an S^3 SDK sets in its system-wide .hrh (vg/openvg.h otherwise redirects to the 1.0 API; Qt wants
    # vgDrawGlyphs). libOpenVG is the 1.1 interface (libopenvg11u.def).
    "qt48_openvg": _dll("openvg", "QtOpenVG_dll.mmp", "QtOpenVG.dll", "QtOpenVGu.def", flags=_QINCS, defs=_QTDEFS + ["__OPENVGHEADERS_USE_VG_1_1"]),
    "qt48_testlib": _dll("testlib", "QtTest_dll.mmp", "QtTest.dll", "QtTestu.def", flags=_QINCS),
})
# plug-ins (nothing links against them: no .def). key: (module dir under src/, mmp, installed name)
_QPLUG = {
    "phonon_mmf": ("plugins/phonon/mmf", "phonon_mmf_dll.mmp", "phonon_mmf.dll"),
    "qsymbianbearer": ("plugins/bearer/symbian/symbian_3", "qsymbianbearer_dll.mmp", "qsymbianbearer.dll"),
    "qgif": ("plugins/imageformats/gif", "qgif_dll.mmp", "qgif.dll"),
    "qico": ("plugins/imageformats/ico", "qico_dll.mmp", "qico.dll"),
    "qjpeg": ("plugins/imageformats/jpeg", "qjpeg_dll.mmp", "qjpeg.dll"),
    "qmng": ("plugins/imageformats/mng", "qmng_dll.mmp", "qmng.dll"),
    "qsvg": ("plugins/imageformats/svg", "qsvg_dll.mmp", "qsvg.dll"),
    "qvggraphicssystem": ("plugins/graphicssystems/openvg", "qvggraphicssystem_dll.mmp", "qvggraphicssystem.dll"),
    "qglgraphicssystem": ("plugins/graphicssystems/opengl", "qglgraphicssystem_dll.mmp", "qglgraphicssystem.dll"),
    "qtiff": ("plugins/imageformats/tiff", "qtiff_dll.mmp", "qtiff.dll"),
    "qcncodecs": ("plugins/codecs/cn", "qcncodecs_dll.mmp", "qcncodecs.dll"),
    "qjpcodecs": ("plugins/codecs/jp", "qjpcodecs_dll.mmp", "qjpcodecs.dll"),
    "qkrcodecs": ("plugins/codecs/kr", "qkrcodecs_dll.mmp", "qkrcodecs.dll"),
    "qtwcodecs": ("plugins/codecs/tw", "qtwcodecs_dll.mmp", "qtwcodecs.dll"),
    "qsvgicon": ("plugins/iconengines/svgiconengine", "qsvgicon_dll.mmp", "qsvgicon.dll"),
    "qmlfolderlistmodelplugin": ("imports/folderlistmodel", "qmlfolderlistmodelplugin_dll.mmp", "qmlfolderlistmodelplugin.dll"),
    "qmlgesturesplugin": ("imports/gestures", "qmlgesturesplugin_dll.mmp", "qmlgesturesplugin.dll"),
    "qmlparticlesplugin": ("imports/particles", "qmlparticlesplugin_dll.mmp", "qmlparticlesplugin.dll"),
    "qmlshadersplugin": ("imports/shaders", "qmlshadersplugin_dll.mmp", "qmlshadersplugin.dll"),
}
for _k, (_m, _f, _r) in _QPLUG.items():
    COMPONENTS["qt48_plug_" + _k] = _qt(_m, _f, rom=_r, allow_wsd=True, cdriver=True, rtti=True, sis=True,
                                        flags=_QINCS + (_PHINC if _k == "phonon_mmf" else []),
                                        **(_STLOFF_FIRST if _k == "phonon_mmf" else {}))

# The Qt package (qt-symbian: qt48_* modules and plug-ins) installs through the Catalogue, so these images are RAM-loaded: `sis`
# (build_mmp_x32.py: exports inside the code, pcrel relocations, the mmp's capabilities -- what the installer's loader check wants)
for _k in "qt48_core qt48_gui qt48_network qt48_svg qt48_xml qt48_sql qt48_script qt48_declarative qt48_multimedia qt48_opengl qt48_openvg qt48_xmlpatterns qt48_phonon qt48_testlib qt48_plug_qgif qt48_plug_qtiff qt48_plug_qico qt48_plug_qjpeg qt48_plug_qmng qt48_plug_qsvg qt48_plug_qcncodecs qt48_plug_qjpcodecs qt48_plug_qkrcodecs qt48_plug_qtwcodecs qt48_plug_qsvgicon qt48_plug_qsymbianbearer qt48_plug_phonon_mmf qt48_plug_qvggraphicssystem qt48_plug_qglgraphicssystem qt48_plug_qmlfolderlistmodelplugin qt48_plug_qmlgesturesplugin qt48_plug_qmlparticlesplugin qt48_plug_qmlshadersplugin".split():
    if _k in COMPONENTS:
        COMPONENTS[_k]["sis"] = True
