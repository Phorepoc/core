# The start-up animation

`splashscreen.exe`, in place of the release's program of that name, which shows one still picture. While the system starts, the word PHOREPOC glows slowly up and down; when the system is up, drops fall beside it, their rings cross, and the word lights up. A tap ends it.

The animation is that of [Etesian](https://github.com/Etesian-design/android_vendor_etesian) (founded by Kyriakos Bompotis), with another word; Etesian modelled its motion on the start of the Nokia N9. Etesian stores 160 pictures for one screen size. Here every frame is drawn while it is shown: `bootframe.h` knows the glow, the rings, the drops and the vignette as curves over the distance from their centres, so any screen size and any word work, and the data takes 0.4 MB.

## Settings

Control Panel > Device > Start-up screen (`os/src/phedevmenu/gsphstartup.cpp`): the standard animation, the animation with an own word of up to 16 letters, or none. It counts from the next start on.

It is stored in the central repository `E7015840`: key 1 = animation (0: the word stands still, and there is no end), key 2 = the word (empty: PHOREPOC).

A UI shell from a package can bring its own animation: the lines `bootanim=` (the folder with its `bootanim.dat`) and `bootend=` (a program that goes with the end) in its description file, see `os/src/phedevmenu/pheshells.h`. It is shown while that shell is in use.

## Files

| File | What it is |
|---|---|
| `phebootanim.cpp` | the program: window, timing, settings |
| `bootframe.h` | draws one frame; no system calls, also builds on a computer |
| `bootanim_app.h` | what `bootframe.h` needs of a C library, from the system's user library |
| `tests/preview.cpp` | draws the frames on a computer: `preview bootanim.dat WIDTH HEIGHT OUT.raw [FRAME...]` |
| `data/fit.py` | measures the curves from Etesian's published frames |
| `data/make.py` | writes `os/data/bootanim/bootanim.dat` from the curves and a typeface |
| `data/still.py` | writes the still picture for the shutdown, `os/data/icons/system/qgn_startup_screen.svg` |

Another word for the whole system, for example in a variant: `python3 data/make.py curves.npz FiraSans-Medium.ttf bootanim.dat WORD`, and the same with `still.py`.
