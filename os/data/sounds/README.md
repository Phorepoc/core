# The built-in tones

## Alarms

`clock.wav` is the default tone of an alarm clock, `alarm.wav` the default tone of a calendar entry. Both are the tones of the 2010 release (`oss.FCL.sf.app.organizer/alarmui/DataSrc/clock.aac` and `alarm.aac`, EPL-1.0), decoded to 16-bit PCM once:

    ffmpeg -i clock.aac -c:a pcm_s16le -map_metadata -1 -fflags +bitexact -flags:a +bitexact clock.wav

The image carries no AAC decoder. With the AAC files in it, the alarm player fell back to one short beep.

The ROM keeps the release's names (`z:\data\sounds\digital\clock.aac`, `alarm.aac`), because code and settings refer to them; the multimedia framework chooses the player by the content of a file, not by its extension.

## Calls and messages

The release's profiles name ringing and alert tones that the release does not carry. Phorepoc has its own, computed by `make_tones.py`; to change one, change the script and run it.

| File | Use |
| --- | --- |
| `marimba.wav` | default ringing tone |
| `bell.wav` | a second ringing tone to choose |
| `message.wav`, `email.wav`, `chat.wav` | default alert tones |
| `beep.wav` | every tone of the Meeting profile, ringing and messages of the Pager profile |

The defaults are in `os/config/cenrep/101F8798.txt`, the settings file of the profile engine.

The pdk's `tools/zdata_gen.py` places all files of this folder in the ROM.
