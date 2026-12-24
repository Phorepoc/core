# The two built-in alarm tones

`clock.wav` is the default tone of an alarm clock, `alarm.wav` the default tone of a calendar entry. Both are the tones of the 2010 release (`oss.FCL.sf.app.organizer/alarmui/DataSrc/clock.aac` and `alarm.aac`, EPL-1.0), decoded to 16-bit PCM once:

    ffmpeg -i clock.aac -c:a pcm_s16le -map_metadata -1 -fflags +bitexact -flags:a +bitexact clock.wav

The image carries no AAC decoder. With the AAC files in it, the alarm player fell back to one short beep.

The ROM keeps the release's names (`z:\data\sounds\digital\clock.aac`, `alarm.aac`), because code and settings refer to them; the multimedia framework chooses the player by the content of a file, not by its extension. The pdk's `tools/zdata_gen.py` places them.
