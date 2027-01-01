# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""components_apps -- the user-facing applications beyond the S^3 core: the MPX framework,
the Music Player, then the Video Player and the rest. Merged into components.COMPONENTS unconditionally (a key only
ships when an image has been built for it, so the default ROMs are unchanged until `./ph build` / `./ph arm` makes one).
Paths are relative to baseline/symbian-2010 like components.py ("../symbian-rcl3/..." = the S^3 / BRANCH_RCL_3 worktrees).
"""
import os

from paths import OS_ROOT, SYMBIAN, BUILD, EPOC32_ROOT  # noqa: E402
from paths import resolve as _resolve_src  # noqa: E402  ("baseline/..." -> the Symbian source)


# Video Player headers that no bld.inf export puts on our include path: the Helix stub APIs (MMF scaling / ROP custom commands) and the
# videoplayer_plat APIs (file details dialog, startup message)
_VP = "baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayer_plat/"
_HX = "baseline/symbian-2010/oss.FCL.sf.mw.helix/helix_ren/helix_stub/"
_VP_INC = ["-I", _resolve_src(_HX + "MMFScalingCustomCommands/inc"), "-I", _resolve_src(_HX + "rop_custom_commands_api/inc"),
           "-I", _resolve_src(_VP + "video_player_file_details_dialog_api/inc"), "-I", _resolve_src(_VP + "videoplayer_startup_api/inc")]

_VRP = "baseline/symbian-rcl3/oss.FCL.sf.app.voicerec/"
_VR_INC = ["-I", os.path.join(OS_ROOT, "shim/apps-inc"), "-DRD_MULTIPLE_DRIVE"]
for _d in ("voicerec_plat/voicerecorder_public_constants_api/inc", "voicerec_plat/new_file_service_api/inc", "voicerecorder/help/inc"):
    _VR_INC += ["-I", _resolve_src(_VRP + _d)]
_VR_INC += ["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.camera/camera_plat/camcorder_ui_constants_api/inc")]
# no AAC encoder on this platform: "High" quality is a .wav recording (toolchain/shims/voicerec_noaac/voicerec_noaac.h)
_VR_INC += ["-include", os.path.join(OS_ROOT, "toolchain/shims/voicerec_noaac/voicerec_noaac.h")]
_VR_RSC = [_VRP + "voicerec_plat/voicerecorder_public_constants_api/inc", _VRP + "voicerecorder/loc",
           "baseline/symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/waitnotedialog/loc"]

_RADIO_INC = ["-I", os.path.join(OS_ROOT, "shim/apps-inc"), "-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.radio/fmradio/fmradio/inc")]

COMPONENTS = {
    "mpxcollectionhelper": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/collectionhelper/group/mpxcollectionhelper.mmp"),
    "mpxcollectionmediator": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/harvester/collectionmediator/group/mpxcollectionmediator.mmp"),
    "mpxfilehandler": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/harvester/filehandler/group/mpxfilehandler.mmp"),
    "mpxmetadataextractor": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/harvester/metadataextractor/group/mpxmetadataextractor.mmp"),
    "mpxharvesterserver": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/harvester/server/group/mpxharvester.mmp"),
    "mpxharvesterutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/harvester/utility/group/mpxharvesterutility.mmp"),
    "mpxalbumartutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/mmappcommonui/albumartutility/group/albumartutility.mmp"),
    "mpxbacksteppingutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/mmappcommonui/backsteppingutility/group/backsteppingutility.mmp"),
    "playbackhelper": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/playbackhelper/group/playbackhelper.mmp"),
    "mpxplaylistengine": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/playlistengine/group/mpxplaylistengine.mmp"),
    "mpxplaylistrecognizer": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/playlistengine/group/mpxplaylistrecognizer.mmp"),
    "videoplaylistutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/videoplaylistutility/group/videoplaylistutility.mmp"),
    "asxparser": dict(mmp="oss.FCL.sf.mw.mmappfw/mmappcomponents/asxparser/group/asxparser.mmp"),
    "mpxcollectionengine": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/collectionframework/collectionengine/group/mpxcollectionengine.mmp"),
    "mpxcollectionserver": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/collectionframework/collectionserver/group/mpxcollectionserver.mmp"),
    "mpxcollectionutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/collectionframework/collectionutility/group/mpxcollectionutility.mmp"),
    "mpxcommon": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/commonframework/common/group/mpxcommon.mmp"),
    "mpxplaybackengine": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/playbackframework/playbackengine/group/mpxplaybackengine.mmp"),
    "mpxplaybackserver": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/playbackframework/playbackserver/group/mpxplaybackserver.mmp"),
    "mpxplaybackutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/playbackframework/playbackutility/group/mpxplaybackutility.mmp"),
    "mpxviewplugin": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/viewframework/baseviewplugins/group/mpxviewplugin.mmp"),
    "mpxviewutility": dict(mmp="oss.FCL.sf.mw.mmappfw/mpx/viewframework/viewutility/group/mpxviewutility.mmp"),
    "drmutilitycommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/drmutilitycommon.mmp"),
    "drmautomatedusage": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DRMAutomatedUsage.mmp",
                              flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/src")]),
    "drmautomatedusageimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DRMAutomatedUsageImpl.mmp",
                                  flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/src")]),   # DrmQueue.h includes src/DrmQueue.inl
    # --- music player (app.musicplayer RCL_3)
    "mpx": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxmusicplayer/app/group/mpx.mmp"),
    "mpxcommonui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxmusicplayer/commonui/group/mpxcommonui.mmp",
                        # mpxwaitnote_fix: see mpxwaitnotedialog
                        drop=["mpxcommonuihelper.cpp"], extra=["toolchain/shims/mpxwaitnote_fix/mpxcommonuihelper.cpp"]),
    "mpxmediakeyhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxmusicplayer/mediakeyhandler/group/mpxmediakeyhandler.mmp"),
    "mpxmetadatahandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxmusicplayer/metadatahandler/group/mpxmetadatahandler.mmp"),
    "mpxmainview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/mainview/group/mpxmainview.mmp",
                        # mpxmainview_fix: the "Opening" note closes also when the first answer comes while the view is still there
                        drop=["mpxmainviewimp.cpp"], extra=["toolchain/shims/mpxmainview_fix/mpxmainviewimp.cpp"]),
    "mpxcollectionview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/collectionview/group/mpxcollectionview.mmp"),
    "mpxplaybackview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/playbackview/group/mpxplaybackview.mmp",
                          flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")]),
    # the view the player shows for a file another application hands it (File manager, Messaging): CMPXAppUi::OpenFileL loads it first and
    # fails with -1 without it, so the file does not open and nothing is said
    "mpxembeddedplaybackview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/embeddedplaybackview/group/mpxembeddedplaybackview.mmp",
                                  flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")]),
    "mpxembeddedplaybackviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/embeddedplaybackviewplugin/group/mpxembeddedplaybackviewplugin.mmp",
                                        flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")]),
    # the views behind "Song details" and "Audio settings" in the player's menus (the equalizer view needs an equalizer in the audio driver)
    "mpxmetadataeditordialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/metadataeditordialog/group/mpxmetadataeditordialog.mmp"),
    "mpxmetadataeditordialogplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/metadataeditordialogplugin/group/mpxmetadataeditordialogplugin.mmp"),
    "mpxaudioeffectsview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/audioeffectsview/group/mpxaudioeffectsview.mmp"),
    "mpxaudioeffectsviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/audioeffectsviewplugin/group/mpxaudioeffectsviewplugin.mmp"),
    "mpxwaitnotedialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/waitnotedialog/group/mpxwaitnotedialog.mmp",
                              # mpxwaitnote_fix: a wait dialog that outlives its owner no longer writes into the owner's freed memory
                              drop=["mpxwaitnotedialog.cpp"], extra=["toolchain/shims/mpxwaitnote_fix/mpxwaitnotedialog.cpp"]),
    "mpxaddtracksdialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/addtracksdialog/group/mpxaddtracksdialog.mmp"),
    "mpxalbumarteditordialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/albumarteditordialog/group/mpxalbumarteditordialog.mmp"),
    "mpxmainviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/mainviewplugin/group/mpxmainviewplugin.mmp"),
    "mpxcollectionviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/collectionviewplugin/group/mpxcollectionviewplugin.mmp"),
    "mpxplaybackviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/playbackviewplugin/group/mpxplaybackviewplugin.mmp",
                                flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")]),
    "mpxwaitnotedialogplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/waitnotedialogplugin/group/mpxwaitnoteplugin.mmp", libs=["eikdlg.lib"]),   # CEikDialog::PrepareLC lives in eikdlg (the mmp lists avkon only)
    "mpxaddtracksdialogplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/addtracksdialogplugin/group/mpxaddtracksdialogplugin.mmp"),
    "mpxalbumarteditordialogplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/plugins/albumarteditordialogplugin/group/mpxalbumarteditordialogplugin.mmp"),
    "mpxcommoncontainer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/commoncontainer/group/mpxcommoncontainer.mmp"),
    "mpxcommonplaybackview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/viewplugins/views/commonplaybackview/group/mpxcommonplaybackview.mmp",
                                flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")],
                                # Options without "Equalizer", which no audio driver here has
                                rss_delta={n + ".rss": "toolchain/shims/mpxplayback_rss/" + n + "_noeq.rss"
                                           for n in ("mpxcommonplaybackview", "mpxunifiedcommonplaybackview")}),
    "mpxsqlitedbcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitedbcommon/group/mpxsqlitedbcommon.mmp"),
    "mpxsqlitedbplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitedbplugin/group/mpxsqlitedbplugin.mmp",
                              drop=["mpxdbplugin.cpp"], extra=["toolchain/shims/mpxdb/mpxdbplugin_ph.cpp"]),
    "mpxinmemoryplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxinmemoryplugin/group/mpxinmemoryplugin.mmp"),
    "mpxlocalaudioplayback": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/playbackplugins/localaudio/group/mpxlocalaudioplayback.mmp"),
    "mpxm3uplaylistparsers": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/playlistplugins/m3uplaylistplugin/group/mpxm3uplaylistparsers.mmp"),
    "mpxm3uplaylistplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/playlistplugins/m3uplaylistplugin/group/mpxm3uplaylistplugin.mmp"),
    # DRM Rights Manager app (also gives mpxmetadataeditordialog its drmrightsmanager.rsg)
    "drmrightsmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmrightsmanagerui/group/DRMRightsManager.mmp"),
    # the DRM UI helper the Music Player (via drmuihandling) calls first: was a stub (EUSRNIMP at mpx start)
    "drmuihandlingimpl": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/DRMUiHandlingImpl.mmp"),
    # libraries the Music Player's closure found as stubs (EUSRNIMP at run time)
    "tspclientmapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.os.devicesrv/accessoryservices/tspclientmapper/group/tspclientmapper.mmp"),
    "tvoutconfig": dict(mmp="oss.FCL.sf.adapt.stubs/systemswstubs/TVOutConfig/group/tvoutconfig.mmp",
                        flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.os.devicesrv/devicesrv_plat/tv_out_config_api/inc")]),
    "audioequalizerutility": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/effectspresets/AudioEqualizerUtility/group/AudioEqualizerUtility.mmp"),
    "mpxaudioeffectengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/playbackplugins/audioeffects/group/mpxaudioeffectengine.mmp"),
    "ganes": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/ganes/group/ganes.mmp"),
    "drmutilitywmdrmwrapper": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.drm/commondrm/drmutility/group/drmutilitywmdrmwrapper.mmp"),
    # AVRCP player-info APIs (the metadata handler publishes the playing track to remote controls) and the UPnP command lib
    "remconplayerinformation": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothappprofiles/avrcp/playerinformation/group/remconplayerinformation.mmp"),
    "remconmediainformationapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothappprofiles/avrcp/mediainformationapi/group/remconmediainformationapi.mmp"),
    "remcongroupnavigationapi": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothappprofiles/avrcp/groupnavigationapi/group/remcongroupnavigationapi.mmp"),
    "upnpcommand": dict(mmp="oss.FCL.sf.mw.dlnasrv/upnpframework/upnpcommand/group/upnpcommand.mmp"),
    "avrcpipc": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.btservices/bluetoothappprofiles/avrcp/avrcpipc/group/avrcpipc.mmp"),
    # the Remote Control Framework server: the Music Player's media-key handler opens a RemCon session and leaves (-1) without it
    "remconserver": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/server/group/remconserver.mmp"),
    "remcontargetselectorplugin": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/targetselectorplugin/group/remcontargetselectorplugin.mmp"),
    "remconconverterplugin": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/converterplugin/group/remconconverterplugin.mmp"),
    "remcontspcontroller": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryremotecontrol/group/RemConTspController.mmp",
                               flags=["-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.os.devicesrv/accessoryservices/remotecontrolfw/targetselectorplugin/public")]),
    "remconkeyeventconverter": dict(mmp="oss.FCL.sf.os.devicesrv/accessoryservices/accessoryremotecontrol/group/RemConKeyEventConverter.mmp"),
    # the Podcast collection plug-in: the harvester asks BOTH collections (music + podcast) for track counts; without it the podcast
    # collection id is 0 and the scan fails with -5 (the "Searching for music" note never ends)
    "mpxsqlitepodcastdbplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitepodcastdbplugin/group/mpxsqlitepodcastdbplugin.mmp",
                                     drop=["mpxpodcastdbplugin.cpp"], extra=["toolchain/shims/mpxdb/mpxpodcastdbplugin_ph.cpp"]),
    # --- Video Player (app.videoplayer, master == the S^3 Avkon app: no Qt), playback plug-in over MMF (-> phevidctl)
    "mpxvideoplayer": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayerapp/mpxvideoplayer/group/mpxvideoplayer.mmp", flags=_VP_INC, rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayerapp/mpxvideoplayer/loc"]),
    "lwplayer": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayerapp/lwplayer/group/lwplayer.mmp", flags=_VP_INC, rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayerapp/lwplayer/loc"]),
    # SYMBIAN_BUILD_GCE: films on a graphics surface behind the player's window, the only way the release's view can show one
    "mpxvideohelixplayback": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayback/videohelix/group/mpxvideohelixplayback.mmp", flags=_VP_INC + ["-DSYMBIAN_BUILD_GCE"]),
    "mpxvideoplaybackviews": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayback/videoplaybackviews/group/mpxvideoplaybackviews.mmp", flags=_VP_INC,
                                  drop=["mpxvideoplaybackcontainer.cpp"], extra=["toolchain/shims/mpxvideoviews_board/mpxvideoplaybackcontainer.cpp"],   # black beside the film
                                  rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayback/videoplaybackviews/loc"],
                                  # the text for a film that cannot be played names the codec pack
                                  rss_delta={"mpxvideoplaybackviews.rss": "toolchain/shims/mpxvideoviews_rss/mpxvideoplaybackviews.rss"}),
    "mpxvideoplaybackcontrols": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayback/videoplaybackcontrols/group/mpxvideoplaybackcontrols.mmp", flags=_VP_INC, rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayback/videoplaybackcontrols/loc"]),
    "mpxvideoplaybackviewplugin": dict(mmp="oss.FCL.sf.app.videoplayer/videoplayback/videoplaybackviewplugin/group/mpxvideoplaybackviewplugin.mmp", flags=_VP_INC),
    "mpfiledetailsdialog": dict(mmp="oss.FCL.sf.app.videoplayer/filedetails/filedetailsdialog/group/MPFileDlg.mmp", flags=_VP_INC, rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/filedetails/filedetailsdialog/loc"]),
    # the Metadata Engine server: My Videos' collection plug-in (mdeclient) opens an MDS session at start
    "mdsserver": dict(mmp="oss.FCL.sf.mw.mds/metadataengine/server/group/mdsserver.mmp", rom="!mdsserver.exe",
                      # entries of files that were deleted while the harvester did not run were never removed
                      drop=["mdsmanipulationengine.cpp"], extra=["toolchain/shims/mdsserver_board/mdsmanipulationengine.cpp"],   # KMdSServerName = "!MdSServer"
                      rom_data=[r"private\200009F3\schema.mde=baseline/symbian-2010/oss.FCL.sf.mw.mds/metadataengine/data/schema.mde",
                                r"private\200009F3\defaultimportfile.mde=baseline/symbian-2010/oss.FCL.sf.mw.mds/metadataengine/data/defaultimportfile.mde",
                                r"private\10202be9\200009f3.txt=baseline/symbian-2010/oss.FCL.sf.mw.mds/metadataengine/data/200009F3.txt"]),
    # the MdS harvester (mds.iby): finds new media files and writes their metadata into MdS. Photos' data source connects to
    # it at start (RHarvesterClient: -1 without the server) and shows only what it harvested. Not taken: the location
    # trail/server (the harvester links only the location manager client), the message/audio/playlist/DRM/RTP/WMV
    # harvester plug-ins (Photos needs images and videos)
    "harvesterdata": dict(mmp="oss.FCL.sf.mw.mds/harvester/common/group/harvesterdata.mmp"),
    "harvestercommon": dict(mmp="oss.FCL.sf.mw.mds/harvester/common/group/harvestercommon.mmp"),
    "harvesterplugininterface": dict(mmp="oss.FCL.sf.mw.mds/harvester/common/group/harvesterplugininterface.mmp"),
    "blacklistclient": dict(mmp="oss.FCL.sf.mw.mds/harvester/blacklistclient/group/blacklistclient.mmp"),
    "blacklistserver": dict(mmp="oss.FCL.sf.mw.mds/harvester/blacklistserver/group/blacklistserver.mmp", rom="!blacklistserver.exe"),
    "monitorplugininterface": dict(mmp="oss.FCL.sf.mw.mds/harvester/monitorplugins/monitorplugininterface/group/monitorplugininterface.mmp"),
    "composerplugininterface": dict(mmp="oss.FCL.sf.mw.mds/harvester/composerplugins/composerplugininterface/group/composerplugininterface.mmp"),
    "contextplugininterface": dict(mmp="oss.FCL.sf.mw.mds/contextengine/plugins/contextplugininterface/group/contextplugininterface.mmp"),
    "contextengine": dict(mmp="oss.FCL.sf.mw.mds/contextengine/group/contextengine.mmp"),
    "locationmanager": dict(mmp="oss.FCL.sf.mw.mds/locationmanager/client/group/locationmanagerclient.mmp"),
    "harvesterserver": dict(mmp="oss.FCL.sf.mw.mds/harvester/server/group/harvesterserver.mmp",
                            # its start scan removed the entries of all pictures in the phone memory
                            drop=["harvesterao.cpp"], extra=["toolchain/shims/harvester_board/harvesterao.cpp"],
                            # which application a file comes from (UID -> origin); files of the harvester itself are left out by it
                            # the original list plus the system's own camera (0xE7016C60): Photos shows its pictures under "Captured"
                            rom_data=[r"private\200009F5\mappings.db=config/mds/mappings.db"]),
    # which program made a file: the original reader takes the ID of the system's own camera (0xE7016C60) for a damaged list
    "filemonitorplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/monitorplugins/fileplugin/group/filemonitorplugin.mmp",
                              drop=["processoriginmapper.cpp"], extra=["toolchain/shims/harvester_board/processoriginmapper.cpp"]),
    "mmcmonitorplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/monitorplugins/mmcplugin/group/mmcmonitorplugin.mmp",
                             # looks through C: as well when the harvester starts: here it does not run from the start of the phone
                             drop=["mmcmonitorplugin.cpp"], extra=["toolchain/shims/mmcmonitor_board/mmcmonitorplugin.cpp"],
                             # the drive scanner reads its start delay from here and is not made without it: files stored while the
                             # harvester did not run were never found
                             rom_data=[r"private\10202be9\20007183.txt=baseline/symbian-2010/oss.FCL.sf.mw.mds/harvester/monitorplugins/mmcplugin/data/20007183.txt"]),
    "mdsfileserverplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/monitorplugins/mdsfileserverplugin/group/mdsfileserverplugin.mmp",
                                rom="mdsfileserverplugin.pxt"),   # RFs::AddPlugin("mdsfileserverplugin") = the .pxt
    "mdsoomplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/monitorplugins/mdsoomplugin/group/mdsoomplugin.mmp"),
    "composerimageplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/composerplugins/imagecomposer/group/composerimageplugin.mmp"),
    "harvesteraudioplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/harvesterplugins/AudioPlugin/group/harvesteraudioplugin.mmp"),   # sounds: the lists of the profile settings
    "harvesterimageplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/harvesterplugins/ImagePlugin/group/harvesterimageplugin.mmp"),
    "harvestervideoplugin": dict(mmp="oss.FCL.sf.mw.mds/harvester/harvesterplugins/VideoPlugin/group/harvestervideoplugin.mmp",
                                 # MP4 / 3GPP through the published 3gpmp4lib, not the unpublished Helix reader
                                 drop=["harvestervideoplugin.cpp"], extra=["toolchain/shims/harvestervideo_board/harvestervideoplugin.cpp"]),
    # My Videos: the collection plug-in (MDS-backed) + the Hg list main view + its view plug-in (mpxvideoplayer opens it at start)
    "vcxmyvideoscollectionplugin": dict(mmp="oss.FCL.sf.app.videoplayer/videocollection/mpxmyvideoscollection/group/vcxmyvideoscollectionplugin.mmp", flags=_VP_INC,
                                        # starts the media harvester: nothing else did unless Photos or Music was opened first
                                        drop=["vcxmyvideoscollectionpluginproxy.cpp"], extra=["toolchain/shims/vcxmyvideos_board/vcxmyvideoscollectionpluginproxy.cpp"]),
    "vcxhgmyvideos": dict(mmp="oss.FCL.sf.app.videoplayer/videocollection/hgmyvideos/group/vcxhgmyvideos.mmp",
                          flags=_VP_INC + ["-I", _resolve_src(_VP + "videocollection_api/inc"), "-I", os.path.join(OS_ROOT, "shim/apps-inc"),
                                       "-I", os.path.join(SYMBIAN, "symbian-2010/oss.FCL.sf.app.videoplayer/videofeeds/vccommon/help/inc")],
                          rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videofeeds/vccommon/loc"]),
    "vcxhgmyvideosplugin": dict(mmp="oss.FCL.sf.app.videoplayer/videocollection/hgmyvideosplugin/group/vcxhgmyvideosplugin.mmp", flags=_VP_INC),
    # the My Videos overlay-indicator ECOM plugin (interface 0x20029FC4): CMyVideosIndicator::NewL leaves -17004 without it,
    # and the leave through the half-built model handler crashed the Videos thread (KERN-EXEC 3, eip 0x269)
    "myvideosindicatorplugin": dict(mmp="oss.FCL.sf.app.videoplayer/videocollection/myvideosindicatorplugin/group/myvideosindicatorplugin.mmp",
                                     flags=_VP_INC + ["-I", _resolve_src(_VP + "videocollection_api/inc")],
                                     rsc_incs=["baseline/symbian-2010/oss.FCL.sf.app.videoplayer/videoplayer_plat/videocollection_api/inc"]),
    # --- Voice Recorder (app.voicerec RCL_3): the app + 3 own libs, over AudioInputRouting (mmaudio devsound extensions)
    "audioinputrouting": dict(mmp="oss.FCL.sf.os.mmaudio/devsoundextensions/audiorouting/Input/AudioInputBase/group/AudioInput.mmp"),
    "newservice": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.voicerec/voicerecorder/group/NewService.mmp", flags=_VR_INC),
    "voicerecorderutils": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.voicerec/voicerecorder/group/Utils.mmp", flags=_VR_INC,
                               drop=["vrutils.cpp"], extra=["toolchain/shims/voicerec_noaac/VRUtils.cpp"]),
    "voicerecorderrecview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.voicerec/voicerecorder/group/RecView.mmp", flags=_VR_INC),
    "voicerecorder": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.voicerec/voicerecorder/group/VoiceRecorderApp.mmp", flags=_VR_INC,
                          rsc_incs=_VR_RSC, rss_delta={"voicerecorder.rss": "toolchain/shims/voicerec_noaac/voicerecorder.rss"}),
    # its Control Panel entry (Applications > Voice recorder: quality and memory in use)
    "gsvoicerecorderplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.voicerec/voicerecorder/gsplugin/group/GSVoiceRecorderPlugin.mmp", flags=_VR_INC,
                                  rsc_incs=_VR_RSC),
    # --- Podcatcher (app.podcatcher RCL_3): the engine (HTTP + OPML/RSS parsing, SQLite, MPX collection helper) and the app;
    # the SQLite template and the default feed list are what the engine copies to its private directory on first run
    "podcastengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.podcatcher/engine/group/engine.mmp"),
    "podcast": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.podcatcher/application/group/Podcast.mmp",
                    rom_data=["private\\A0009D00\\podcatcher.sqlite.template=baseline/symbian-rcl3/oss.FCL.sf.app.podcatcher/engine/config/podcatcher.sqlite",
                              "private\\A0009D00\\defaultfeeds.xml=baseline/symbian-rcl3/oss.FCL.sf.app.podcatcher/engine/config/defaultfeeds.xml"]),
    # --- the phone applications (app.phone, mw.phonesrv RCL_3): USSD, voice mailbox, SIM toolkit menu (they need a modem / SIM)
    "ussd": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/Ussd/group/ussd.mmp"),
    "vm": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.phone/phoneuis/vmbx/group/vm.mmp"),
    "satinternalclient": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satengine/SatServer/SatInternalClient/group/satinternalclient.mmp"),
    "satui": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.phonesrv/satui/satapp/Group/SatUI.mmp"),
    # --- Messaging extras (app.messaging RCL_3): audio message editor, postcard editor, MMS notification viewer (+ its MTM UI)
    "audiomessage": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/audiomsg/group/audiomessage.mmp"),
    "postcard": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/postcard/postcard/Postcard.mmp"),
    "notui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/mmsui/notmtm/NotUi.mmp"),
    "notviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/mobilemessaging/mmsui/notviewer/NotViewer.mmp"),
    # --- small viewers and handlers: vCard/vCalendar/smart-message viewer, mailto:/sms: URL handler, "save to contacts" launcher, URL scheme handler
    "bva": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/bva/group/BVA.mmp"),
    "msgurlhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.messagingmw/messagingfw/msgurlhandler/urlhandler/group/MsgUrlHandler.mmp"),
    "newcontactlauncher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.contacts/phonebookui/Phonebook2/NewContactLauncher/group/NewContactLauncher.mmp"),
    "schemeapp": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.web/browserutilities/schemehandler/SchemeApp/group/SchemeApp.mmp"),
    # the BIO controls BVA hosts for the types it registers (it has no UI of its own: with no control for the type it exits at once):
    # vCard and vCalendar (iCalendar: icalbc does not build against RCL_3 msgbiocontrol: abstract CICalendarBioControl); each ships its BIF (the type -> control table) with the DLL
    "vcardbc": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/vcardbc/group/VCardBC.mmp"),
    "vcalbc": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.messaging/messagingappbase/smartmessaging/vcalbc/group/VCalBC.mmp"),
    # .mp4 .m4a .3gp .3gpp .3ga .3g2: tells films from sounds; without it File manager could not open a film
    "3gpaudioplaycontrollerrecognizer": dict(mmp="oss.FCL.sf.mw.mmmw/mmfenh/advancedaudiocontroller/audiocontrollerpluginsvariant/3gpaudioplaycontroller/Group/3GPAudioPlayControllerRecognizer.mmp"),
    # OURS: the apparc recogniser that gives .vcf/.vcs/.cer/.crt/.der/.pem/.p12/.pfx files the MIME types BVA and CertSaver register for
    "pherecfiles": dict(mmp=os.path.join(OS_ROOT, "src/pherecfiles/group/pherecfiles.mmp")),
    # --- Certificate saver (mw.securitysrv RCL_3: opens a .cer/.crt from a file or a message) and the touch-screen calibration app
    # (certparser.cpp: a corrected copy, reads the text form of a certificate too)
    "certsaver": dict(drop=["certparser.cpp"], extra=["toolchain/shims/certsaver_pem/certparser.cpp"], mmp="../symbian-rcl3/oss.FCL.sf.mw.securitysrv/pkiutilities/CertSaver/group/CertSaver.mmp"),
    "touchscreencalib": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.settingsuis/systemswuis/touchscreencalib/group/TouchScreenCalib.mmp"),
    # --- FM Radio (app.radio RCL_3 + mmmw radioutility). The application is only in images of a board with a tuner (layer fmtuner; none so
    # far): without one it closes at once and says nothing
    # the radio server + the adaptation stub (adapt.stubs: no tuner hardware; the stub lets CRadioUtility open its session so the UI starts)
    "fmradiotunercontrol": dict(mmp="oss.FCL.sf.adapt.stubs/audiostubs/fmradiotunercontrolstub/Group/FMRadioTunerControlStub.mmp"),
    "radioserver": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/radioutility/radioserver/Server/Group/RadioServer.mmp"),
    "radiosession": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/radioutility/radioserver/Session/Group/RadioSession.mmp"),
    "radio_utility": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/radioutility/radio_utility/group/Radio_Utility.mmp"),
    "presetutility": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/radioutility/presetutility/group/presetutility.mmp"),
    "fmpresetutility": dict(mmp="oss.FCL.sf.mw.mmmw/mmserv/radioutility/presetutility/group/fmpresetutility.mmp"),
    "fmradioengine": dict(needs="fmtuner", mmp="../symbian-rcl3/oss.FCL.sf.app.radio/fmradio/fmradioengine/group/fmradioengine.mmp", flags=_RADIO_INC, rsc_incs=["baseline/symbian-rcl3/oss.FCL.sf.app.radio/fmradio/loc"]),
    "fmradio": dict(needs="fmtuner", mmp="../symbian-rcl3/oss.FCL.sf.app.radio/fmradio/fmradio/group/fmradio.mmp", flags=_RADIO_INC, rsc_incs=["baseline/symbian-rcl3/oss.FCL.sf.app.radio/fmradio/loc"]),
    "glx": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/gallery/group/glx.mmp",
                mif_dirs=["../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/icons"]),   # glx_aif.mif (the app-grid icon) + glxicons.mif
    "glxcloudview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/cloudview/group/glxcloudview.mmp"),
    "glxcollectionmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/controllers/collectionmanager/group/glxcollectionmanager.mmp"),
    "glxcollectionpluginalbums": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/plugins/glxcollectionpluginalbums/group/glxcollectionpluginalbums.mmp"),
    "glxcollectionpluginall": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/plugins/glxcollectionpluginall/group/glxcollectionpluginall.mmp"),
    # (no glxcollectionplugindownloads: RCL_3 dropped it -- no bld.inf or iby builds it, its .hrh is gone)
    "glxcollectionpluginimageviewer": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/plugins/glxcollectionpluginimageviewer/group/glxcollectionpluginimageviewer.mmp"),
    # (no glxcollectionpluginmonths: RCL_3 dropped it too -- no bld.inf or iby, and its registration still names
    # EGlxCollectionPluginMonths, gone from glxcollectionpluginpriority.hrh: the MPX opaque-data parser fails on the
    # literal text with KErrGeneral and the whole MPX collection server exits -2 at start)
    "glxcollectionplugintags": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/plugins/tagcollectionplugin/group/glxcollectionplugintags.mmp"),
    "glxcommandhandlerbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commandhandlerbase/group/glxcommandhandlerbase.mmp"),
    "glxcommandhandlerdrm": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commandhandlerdrm/group/glxcommandhandlerdrm.mmp"),
    "glxcommandhandlermarking": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commandhandlermarking/group/glxcommandhandlermarking.mmp"),
    "glxcommandhandlermoreinfo": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commandhandlermoreinfo/group/glxcommandhandlermoreinfo.mmp"),
    "glxcommon": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/common/group/glxcommon.mmp"),
    "glxcommoncommandhandlers": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commoncommandhandlers/group/glxcommoncommandhandlers.mmp",
                                     flags=["-idirafter", os.path.join(OS_ROOT, "toolchain/shims/unreleased_inc")]),   # SvgCodecImageConstants.hrh (OURS, empty)
    "glxcommonui": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/commonui/group/glxcommonui.mmp"),
    "glxdataprovider": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/dataprovider/group/dataprovider.mmp",
                            drop=["glxbinding.cpp"], extra=["toolchain/shims/glx_gcc/glxbinding.cpp"]),   # delta: auto_ptr<derived> -> auto_ptr<MulVariantType>
    "glxdatasourcemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/datasource/manager/group/glxdatasourcemanager.mmp"),
    "glxdatasourcemde": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/datasource/plugins/glxdatasourcemde2.5/group/glxdatasourcemde.mmp",
                             drop=["glxdatasourcetaskmds.cpp", "glxdatasourcetaskmdsattribute.cpp"],
                             extra=["toolchain/shims/glx_captured/glxdatasourcetaskmds.cpp", "toolchain/shims/glx_captured/glxdatasourcetaskmdsattribute.cpp"]),   # delta: "My Captured" shows what the camera made. The MdS 2.5 variant:
                                                                       # plugins/group/bld.inf builds glxdatasourcemde/ only under RD_MDS_2_0
    "glxdrmutility": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/drmutility/group/glxdrmutility.mmp"),
    "glxfetcher": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/controllers/fetcher/group/glxfetcher.mmp",
         drop=["glxfetcherdialog.cpp"], extra=["toolchain/shims/glx_plain/glxfetcherdialog.cpp"]),   # a touch without ALFRED's environment
    "glxfullscreenview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/fullscreenview/group/glxfullscreenview.mmp",
                              # the plain picture view for the Classic renderer (no ALFRED server); same factory functions
                              drop=["glxfullscreenview.cpp", "glxfullscreenviewimp.cpp"],
                              # glxfullscreenviewimp.cpp: the picture stays loaded in the background (the list of open applications shows it)
                              extra=["toolchain/shims/glx_plain/glxplainfullscreenview.cpp", "toolchain/shims/glx_plain/glxplainpicture.cpp", "toolchain/shims/glx_plain/glxfullscreenviewimp.cpp"]),
    "glxfullscreenviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/fullscreenviewplugin/group/glxfullscreenviewplugin.mmp"),
    "glxfullscreenviewpluginbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/fullscreenviewpluginbase/group/glxfullscreenviewpluginbase.mmp"),
    "glxgridview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/gridview/group/glxgridview.mmp",
                        # a file without a picture does not keep the others from being drawn
                        drop=["glxgridviewmlobserver.cpp", "glxgridviewcontainer.cpp"],
                        extra=["toolchain/shims/glx_gridfix/glxgridviewmlobserver.cpp", "toolchain/shims/glx_gridfix/glxgridviewcontainer.cpp"]),
    "glxgridviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/gridviewplugin/group/glxgridviewplugin.mmp"),
    "glxgridviewpluginbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/gridviewpluginbase/group/glxgridviewpluginbase.mmp"),
    "glximageviewermanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/controllers/imageviewer/group/glximageviewermanager.mmp"),
    "glxivwr": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/imgvwr/group/glxivwr.mmp"),
    "glxlayouts": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/layouts/group/glxlayouts.mmp"),
    "glxlistview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/listview/group/glxlistview.mmp"),
    "glxlistviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/listviewplugin/group/glxlistviewplugin.mmp"),
    "glxlistviewpluginbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/listviewpluginbase/group/glxlistviewpluginbase.mmp"),
    "glxlogging": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/logging/client/group/glxlogging.mmp"),
    "glxmedialists": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/medialists/group/glxmedialists.mmp"),
    "glxmemoryplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/memoryplugin/group/glxmemoryplugin.mmp"),
    "glxmetadatadialog": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/metadatadialog/group/glxmetadatadialog.mmp"),
    "glxtagsbrowserviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/plugins/tagsbrowserviewplugin/group/glxtagsbrowserviewplugin.mmp",
         # without ALFRED the tags are a list
         drop=["glxtagsbrowserviewplugin.cpp", "glxtagsbrowserviewpluginproxy.cpp"],
         extra=["toolchain/shims/glx_plain/glxtagsbrowserviewplugin.cpp", "toolchain/shims/glx_plain/glxtagsbrowserviewpluginproxy.cpp"],
         libs=["glxlistview.lib", "glxuiutilities.lib", "cone.lib"],
         flags=["-I", os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/listview/inc")]),
    "glxtexturemanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/texturemanager/group/glxtexturemanager.mmp"),
    # not here: glxthumbnailcomposerplugin. The original build leaves it out as well (thumbnailcreator/group/bld.inf: the thumbnail manager does its work).
    # It opens the picture collection from inside the harvester while the display is off, and the collection server connects back: both wait forever
    "glxthumbnailcreator": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/collectionframework/thumbnailcreator/group/glxthumbnailcreator.mmp"),
    "glxtvout": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/tvout/group/glxtvout.mmp"),
    "glxuiutilities": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/uiutilities/group/glxuiutilities.mmp",
         drop=["glxuiutility.cpp"], extra=["toolchain/shims/glx_plain/glxuiutility.cpp"]),   # show / hide ALFRED's display: nothing without one
    "glxupnpcommandhandler": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/commandhandlers/commandhandlerupnp/group/glxupnpcommandhandlers.mmp"),
    "glxviewbase": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/viewbase/group/glxviewbase.mmp"),
    "glxvisuallistmanager": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/visuallistmanager/group/glxvisuallistmanager.mmp"),
    "glxzoomview": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/viewframework/views/zoomview/group/glxzoomview.mmp"),
    "shwsettingsplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/slideshow/settingsdialog/group/shwsettingsdialog.mmp"),
    "shwslideshowengine": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/slideshow/engine/group/shwslideshowengine.mmp"),
    "shwslideshowviewplugin": dict(mmp="../symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/slideshow/view/group/shwslideshowviewplugin.mmp",
         # the plain slide show for the Classic renderer (no ALFRED server)
         drop=["shwslideshowviewplugin.cpp"],
         extra=["toolchain/shims/glx_plain/shwslideshowviewplugin.cpp", "toolchain/shims/glx_plain/shwplainslideshowview.cpp",
                "toolchain/shims/glx_plain/glxplainpicture.cpp"], libs=["ws32.lib", "gdi.lib", "mpxplaybackutility.lib"]),
    "osncore": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/osncore/osncore/group/osncore.mmp",   # <- glxmedialists
                    extra=["toolchain/shims/osn_glib/osn_glib.cpp"]),   # its 11 GLib calls (OURS): no libglib (LGPL) in the image
    # (no libglib / glibbackend: LGPL, and osncore was their only user -- toolchain/shims/osn_glib)
    "exiflib": dict(mmp="oss.FCL.sf.os.imagingext/imagingmodules/exiflib/group/ExifLib.mmp"),   # <- glxtexturemanager
    "alfwidgetmodel": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/widgetmodel/alfwidgetmodel/group/alfwidgetmodel.mmp"),   # <- glxuiutilities
    "alfwidgetutils": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/alfwidgetutils/group/alfwidgetutils.mmp"),   # <- alfwidgetmodel
    "alfresourcepool": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/resourcepool/group/alfresourcepool.mmp"),   # <- alfwidgetmodel
    "mulmodelutility": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/muldatamodel/group/mulmodelutility.mmp"),   # <- glxuiutilities
    "mullogging": dict(mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/mullogging/group/mullogging.mmp"),   # <- mulmodelutility
    # the Alf widget plug-ins the widget factory loads by name (Photos' full-screen view: alfviewwidget + mulcoverflowwidget;
    # without them createViewWidget throws and the view leaves KErrGeneral)
    "alfwidgetfactory": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/widgetmodel/alfwidgetfactory/group/alfwidgetfactory.mmp"),
    "mulutility": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/common/group/mulxmlutility.mmp"),
    "muldatamodel": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/muldatamodel/group/muldatamodel.mmp"),
    "muldatamodelplugin": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/muldatamodel/group/muldatamodelplugin.mmp"),
    "alfcontainerwidgetstatic": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/alfcontainerwidget/group/alfcontainerwidgetstatic.mmp"),
    "alfcontainerwidget": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/alfcontainerwidget/group/alfcontainerwidget.mmp"),
    "alfviewwidget": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/alfviewwidget/group/alfviewwidget.mmp"),
    "alfscrollbarwidget": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/alfscrollbarwidget/group/alfscrollbarwidget.mmp"),
    "mulsliderwidget": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/mulsliderwidget/group/mulsliderwidget.mmp"),
    "mulcoverflowwidget": dict(defs=["__declspec(x)="], mmp="../symbian-rcl3/oss.FCL.sf.mw.mmuifw/mulwidgets/mulcoverflowwidget/group/mulcoverflowwidget.mmp",
                               libs=["libm.lib"]),   # fabs: RVCT had it built in
    "mediaclientvideodisplay": dict(mmp="oss.FCL.sf.os.mmaudio/mmlibs/mmfw/MMPFiles/client/mediaclientvideodisplay.mmp"),   # <- mpxvideoplaybackviews
}

# The mmps' MACRO lines are -D for the C++ compile (build_mmp does that) but NOT for rcomp: a resource that #ifdefs on one
# compiles to a different array than the code indexes (mpxsqlitedbplugin: __ENABLE_PODCAST_IN_MUSIC_MENU puts EBrowsePodcasts in the
# TMCBrowseType enum, the .rss without it has one item less -> MdcaPoint(EBrowseAlbumSong) panicked E32USER-CBase 21 opening an
# album). So every resource-bearing key here passes its mmp MACROs to rcomp as well, as the real abld does.
_RDEFS = {
    "mpx": ["__S60_MPX_AIW_ASSIGN_AS", "__ENABLE_MSK", "__ENABLE_PODCAST_IN_MUSIC_MENU", "CAMESE_IN_DRM_UTILITY", "SINGLE_CLICK_INCLUDED"],
    "mpxcommonui": ["__ENABLE_MSK", "CAMESE_IN_DRM_UTILITY"],
    "mpxmediakeyhandler": ["UPNP_INCLUDED", "__S60_NOTIFIER_EXTRA_ICONS", "__S60_AVKON_LAYOUTS"],
    "mpxmainview": ["__ENABLE_MSK", "__ENABLE_PODCAST_IN_MUSIC_MENU", "SINGLE_CLICK_INCLUDED"],
    "mpxcollectionview": ["UPNP_INCLUDED", "__ENABLE_MSK", "__ENABLE_PODCAST_IN_MUSIC_MENU", "__HG_COLLECTIONVIEW", "BACKSTEPPING_INCLUDED"],
    "mpxaddtracksdialog": ["SINGLE_CLICK_INCLUDED"],
    "mpxaudioeffectsview": ["__S60_MPX_UI_SPEC_COMPLIANCE", "__ENABLE_MSK", "SINGLE_CLICK_INCLUDED"],
    "mpxmetadataeditordialog": ["__ENABLE_MSK"],
    "mpxalbumarteditordialog": ["__S60_MPX_UI_SPEC_COMPLIANCE", "__S60_MPX_ALBUM_ART_EDITOR_MSK", "RD_MPX_TNM_INTEGRATION"],
    "mpxmainviewplugin": ["__ENABLE_PODCAST_IN_MUSIC_MENU"],
    "mpxcollectionviewplugin": ["__ENABLE_PODCAST_IN_MUSIC_MENU"],
    "mpxcommoncontainer": ["__ENABLE_MSK", "__ENABLE_PODCAST_IN_MUSIC_MENU", "__HG_COLLECTIONVIEW", "HG_MP_LOC_AVAILABLE"],
    "mpxcommonplaybackview": ["UPNP_INCLUDED", "__ENABLE_MSK", "CAMESE_IN_DRM_UTILITY", "BACKSTEPPING_INCLUDED"],
    "mpxsqlitedbplugin": ["__ENABLE_PODCAST_IN_MUSIC_MENU", "__RAMDISK_PERF_ENABLE"],
    "mpxsqlitepodcastdbplugin": ["__ENABLE_PODCAST_IN_MUSIC_MENU"],
    "voicerecorder": ["SINGLE_CLICK_INCLUDED", "RD_MULTIPLE_DRIVE"],
    "podcast": ["LANGUAGE_01"],   # languages.rss picks PodcastClient_english.rls by it (without: the STRING_r_* names show as text)
}
for _k, _d in _RDEFS.items():
    COMPONENTS[_k]["rdefs"] = _d

# Photos: the photos_plat/*_api/inc platform headers (their bld.inf exports are not applied by epoc32_export) for every photos key
_PH_PLAT = os.path.join(SYMBIAN, "symbian-rcl3/oss.FCL.sf.app.photos/photos_plat")
_PH_INC = []
if os.path.isdir(_PH_PLAT):
    for _d in sorted(os.listdir(_PH_PLAT)):
        if os.path.isdir(os.path.join(_PH_PLAT, _d, "inc")):
            _PH_INC += ["-I", os.path.join(_PH_PLAT, _d, "inc")]
for _k, _c in COMPONENTS.items():
    if "oss.FCL.sf.app.photos/" in _c.get("mmp", ""):
        _c["flags"] = list(_c.get("flags", [])) + _PH_INC
        _c["rsc_incs"] = list(_c.get("rsc_incs", [])) + ["baseline/symbian-rcl3/oss.FCL.sf.app.photos/photosgallery/gallery/loc"]

# Photos is an Alf app with its Alf widget stack (mmuifw). It runs with the null Alf client as well (the images without
# ALFRED, all PCs): the views that draw with Alf have plain versions (toolchain/shims/glx_plain).
# Nothing outside Photos imports these (checked against a shipping phone's sys\bin).
for _k, _c in COMPONENTS.items():
    if ("oss.FCL.sf.app.photos/" in _c.get("mmp", "") or "oss.FCL.sf.mw.mmuifw/" in _c.get("mmp", "")):
        # (stdapis' time.h/wchar.h define __SOFTFP themselves only for WINSCW; with the STLport pre-include they come
        # before e32def.h, which defines it for ARM -- as libstdcpp)
        # -fno-devirtualize: g++ turns a virtual call on an object it just built into a direct call -- through a
        # this-adjusting thunk the RVCT-frozen .defs never export (muldatamodelplugin -> MulModelImpl's makeInterface
        # thunk: unimpl stub, EUSRNIMP opening a picture). A vtable call needs no export.
        _c["arm_flags"] = list(_c.get("arm_flags", [])) + ["-D__SOFTFP=", "-fno-devirtualize"]
        _c["x32_flags"] = list(_c.get("x32_flags", [])) + ["-fno-devirtualize"]
        # typeinfo_bases: the widget stack dynamic_casts across DLLs (CAlfControl* -> CAlfWidgetControl*); typeinfo the
        # image lacks is rebuilt with its real bases from our provider builds (pdk build_mmp), not as a base-less root
        _c["typeinfo_bases"] = True
# ... and these throw and catch C++ exceptions themselves (RVCT built them with exceptions on): build_mmp.py `cxx_eh`
for _k in ("osncore", "alfresourcepool", "alfwidgetmodel", "alfwidgetutils", "mulmodelutility", "glxdataprovider",
           "glxfullscreenview", "alfwidgetfactory", "mulutility", "muldatamodel", "muldatamodelplugin", "alfcontainerwidgetstatic",
           "alfcontainerwidget", "alfviewwidget", "alfscrollbarwidget", "mulsliderwidget", "mulcoverflowwidget"):
    COMPONENTS[_k]["cxx_eh"] = True
    # (with exceptions on, e32cmn.h's placement new must say throw () as <new> does: GCCE's __NO_THROW, as libstdcpp)
    COMPONENTS[_k]["arm_flags"] = list(COMPONENTS[_k].get("arm_flags", [])) + [
        "-include", os.path.join(OS_ROOT, "toolchain/shims/stdcpp_board/gcce_nothrow.h")]
# x86 (x32): C++ exceptions across DLLs need ONE unwinder per process (pheeh.dll). `eh` compiles the module with exceptions,
# keeps its .eh_frame (x32_dll_eh.ld) and registers it with pheeh when it attaches. ARM ignores the option (its own EHABI runtime).
for _k in ("osncore", "alfresourcepool", "glxfullscreenview", "alfwidgetmodel", "alfwidgetutils", "mulmodelutility", "glxdataprovider",
           "alfwidgetfactory", "mulutility", "muldatamodel", "muldatamodelplugin", "alfcontainerwidgetstatic",
           "alfcontainerwidget", "alfviewwidget", "alfscrollbarwidget", "mulsliderwidget", "mulcoverflowwidget"):
    COMPONENTS[_k]["eh"] = True
COMPONENTS["pheeh"] = dict(mmp=os.path.join(OS_ROOT, "src/pheeh/pheeh.mmp"), allow_wsd=True, static_ctors=True, eh=True,
                           def_gaps=True,      # empty on ARM, whose exceptions are EHABI
                           x32_sys_archives=["libgcc_eh.a", "libsupc++.a"],
                           **{"def": os.path.join(OS_ROOT, "src/pheeh/pheeh.def")})

# Camera (OURS, P1 photo): a native Avkon app over ECam only, so it runs on any device with an ECam plug-in and says
# "No camera" without one; stills go to C:\Data\Images
COMPONENTS["phecamera"] = dict(mmp=os.path.join(OS_ROOT, "src/phecamera/phecamera.mmp"),
                               rom_data=["resource\\apps\\phecamera_icon.mif=" + os.path.join(OS_ROOT, "src/phecamera/data/phecamera_icon.mif")])

# the Pebble companion (src/phepebble): the app (pair / status / test) and its background service (LE link, Pebble session,
# SMS + missed-call bridge). The service links a stand-in LE transport until the LE host provides PebbleCreateLeTransportL()
COMPONENTS["phepebble"] = dict(mmp=os.path.join(OS_ROOT, "src/phepebble/phepebble.mmp"),
                               rom_data=["resource\\apps\\phepebble_icon.mif=" + os.path.join(OS_ROOT, "src/phepebble/data/phepebble_icon.mif")])
COMPONENTS["phepebblesrv"] = dict(mmp=os.path.join(OS_ROOT, "src/phepebble/phepebblesrv.mmp"))
