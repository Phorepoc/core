# opencore-amr (vendored)

- Upstream: https://sourceforge.net/projects/opencore-amr/ (git `https://git.code.sf.net/p/opencore-amr/code`), release v0.1.6, commit 7dba8c3, licence Apache 2.0 (`LICENSE`).
- Only the narrow-band half (`amrnb/Makefile.am`'s source list, decoder and encoder) and the headers it includes; every file is upstream's, unchanged (`SHA256SUMS`).
- Used by `src/codecs/ariamrnbencwrapper` and `src/codecs/ariamrnbdecwrapper`, the libraries behind the 2010 release's Aricent AMR plug-ins: Voice Recorder writes `.amr` with them, and `.amr` files play.
