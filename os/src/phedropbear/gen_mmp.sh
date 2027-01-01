#!/bin/sh
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
# gen_mmp.sh -- writes ssh.mmp: the dropbear client (dbclient) + its bundled libtomcrypt/libtommath, one exe.
# Object lists = dropbear Makefile.in _COMMONOBJS + _CLIOBJS + _CLISVROBJS (2026.95). Run from this folder.
set -e
COMMON="dbutil buffer dbhelpers dss bignum signkey rsa dbrandom queue atomicio compat fake-rfc2553 ltc_prng ecc ecdsa
sk-ecdsa crypto_desc curve25519 ed25519 sk-ed25519 dbmalloc dbctype gensignkey gendss genrsa gened25519"
CLI="cli-main cli-auth cli-authpasswd cli-kex cli-session cli-runopts cli-chansession cli-authpubkey cli-tcpfwd
cli-channel cli-authinteract cli-agentfwd cli-readconf"
CLISVR="common-session packet common-algo common-kex common-channel common-chansession termcodes loginrec tcp-accept
listener process-packet dh_groups common-runopts circbuffer list netio chachapoly gcm kex-x25519 kex-dh kex-ecdh
kex-pqhybrid mlkem768"
# dropbear Makefile.in _SVROBJS; svr-chansession.c comes through port/phe_chansession.c, the terminals of sshpty.c are port/phe_sshpty.cpp
SVR="svr-kex svr-auth svr-authpasswd svr-authpubkey svr-authpubkeyoptions svr-session svr-service svr-runopts svr-agentfwd svr-main
svr-x11fwd svr-tcpfwd svr-streamfwd svr-forward svr-authpam"
T="			"
# default_options_guard.h = default_options.h with each #define wrapped in #ifndef (dropbear's ifndef_wrapper.sh)
{ echo "/* written by gen_mmp.sh from dropbear's default_options.h (MIT, copyright Matt Johnston: dropbear/LICENSE) */"; sed 's/^\( *#define \([^ ][^ ]*\) .*\)/#ifndef \2\
\1\
#endif/' dropbear/src/default_options.h; } > port/default_options_guard.h
# tables that another .c #includes (aes_tab.c ...) are not built on their own
INCLUDED=$(grep -rhoE '#include "[a-z0-9_]+\.c"' dropbear/libtomcrypt | sed 's/.*"\(.*\)"/\1/' | sort -u)
hdr() { echo "// Copyright The Phorepoc Authors"; echo "// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later"; echo ""; echo "// $1"; }
INC="USERINCLUDE${T}port dropbear/src dropbear/libtomcrypt/src/headers dropbear/libtommath"
SYS="OS_LAYER_SYSTEMINCLUDE_SYMBIAN
OS_LAYER_LIBC_SYSTEMINCLUDE"
# LibTomMath (dropbear builds it on its own, without LTC_SOURCE)
{
  hdr "phedbtm.mmp -- written by gen_mmp.sh: LibTomMath as dropbear bundles it (Unlicense, unmodified)."
  echo "TARGET${T}phedbtm.lib"; echo "TARGETTYPE${T}lib"; echo ""; echo "$SYS"; echo "$INC"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS"
  echo "SOURCEPATH${T}dropbear/libtommath"
  (cd dropbear/libtommath && ls *.c) | sed "s/^/SOURCE${T}/"
} > phedbtm.mmp
# LibTomCrypt (LTC_SOURCE: its private headers)
{
  hdr "phedbtc.mmp -- written by gen_mmp.sh: LibTomCrypt as dropbear bundles it (public domain / WTFPL, unmodified)."
  echo "TARGET${T}phedbtc.lib"; echo "TARGETTYPE${T}lib"; echo ""; echo "$SYS"; echo "$INC"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS LTC_SOURCE LTC_NO_ASM"
  for d in $(cd dropbear/libtomcrypt/src && find . -name "*.c" -exec dirname {} \; | sort -u); do
    echo "SOURCEPATH${T}dropbear/libtomcrypt/src/${d#./}"
    (cd "dropbear/libtomcrypt/src/$d" && ls *.c) | grep -vxF "$INCLUDED" | sed "s/^/SOURCE${T}/"
  done
} > phedbtc.mmp
# sntrup761.c alone: its x86-64 inline asm is AT&T syntax, the x32 toolchain assembles Intel syntax -> the C path
# (registry flags -U__x86_64__ for this lib only)
{
  hdr "phedbpq.mmp -- written by gen_mmp.sh: dropbear's sntrup761.c (public domain) on its portable C path."
  echo "TARGET${T}phedbpq.lib"; echo "TARGETTYPE${T}lib"; echo ""; echo "$SYS"; echo "$INC"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS DROPBEAR_CLIENT=1 DROPBEAR_SERVER=0"
  echo "SOURCEPATH${T}dropbear/src"
  echo "SOURCE${T}sntrup761.c"
} > phedbpq.mmp
# the client
{
  hdr "ssh.mmp -- written by gen_mmp.sh: the dropbear client (MIT, ./dropbear, unmodified) as ssh.exe."
  echo "TARGET${T}ssh.exe"
  echo "TARGETTYPE${T}exe"
  echo "UID${T}0x1000007a 0xE701711D"
  echo "CAPABILITY${T}NetworkServices LocalServices ReadUserData WriteUserData UserEnvironment"
  echo "VENDORID${T}0"
  echo "EPOCHEAPSIZE${T}0x10000 0x1000000"
  echo "EPOCSTACKSIZE${T}0x14000"
  echo ""; echo "$SYS"; echo "$INC ../phetermios"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS DROPBEAR_CLIENT=1 DROPBEAR_SERVER=0 main=phe_tool_main"
  echo ""
  echo "SOURCEPATH${T}port"
  echo "SOURCE${T}phe_dropbear.c"
  echo "SOURCEPATH${T}dropbear/src"
  for f in $COMMON $CLI $CLISVR; do echo "SOURCE${T}$f.c"; done
  echo ""
  echo "STATICLIBRARY${T}phedbpq.lib phedbtc.lib phedbtm.lib phetermios.lib libcrt0.lib"
  echo "LIBRARY${T}libc.lib euser.lib"
  echo ""
  echo "SMPSAFE"
} > ssh.mmp
# scp (Makefile.in _SCPOBJS; port/phe_scp.c includes scpmisc.c)
{
  hdr "scp.mmp -- written by gen_mmp.sh: dropbear's scp (from OpenSSH, BSD, unmodified) as scp.exe; it starts ssh.exe."
  echo "TARGET${T}scp.exe"
  echo "TARGETTYPE${T}exe"
  echo "UID${T}0x1000007a 0xE7017124"
  echo "CAPABILITY${T}NetworkServices LocalServices ReadUserData WriteUserData UserEnvironment"
  echo "VENDORID${T}0"
  echo "EPOCHEAPSIZE${T}0x10000 0x1000000"
  echo "EPOCSTACKSIZE${T}0x14000"
  echo ""; echo "$SYS"; echo "$INC ../phetermios"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS DROPBEAR_CLIENT=1 DROPBEAR_SERVER=0 PROGRESS_METER main=phe_tool_main"
  echo ""
  echo "SOURCEPATH${T}port"
  echo "SOURCE${T}phe_dropbear.c phe_scp.c"
  echo "SOURCEPATH${T}dropbear/src"
  for f in scp progressmeter atomicio compat dbctype; do echo "SOURCE${T}$f.c"; done
  echo "SOURCEPATH${T}../phezsh/port"
  echo "SOURCE${T}phe_spawn.c phe_script.c phe_paths.c phe_tty.cpp phe_debug.cpp"
  echo "SOURCEPATH${T}../phesbase/port"
  echo "SOURCE${T}phe_fnmatch.c"
  echo "SOURCEPATH${T}../phetty"
  echo "SOURCE${T}pheclient.cpp"
  echo ""
  echo "STATICLIBRARY${T}phetermios.lib libcrt0.lib"
  echo "LIBRARY${T}libc.lib euser.lib"
  echo ""
  echo "SMPSAFE"
} > scp.mmp
# the server
{
  hdr "sshd.mmp -- written by gen_mmp.sh: the dropbear server (MIT, ./dropbear, unmodified) as sshd.exe."
  echo "TARGET${T}sshd.exe"
  echo "TARGETTYPE${T}exe"
  echo "UID${T}0x1000007a 0xE7017131"
  echo "CAPABILITY${T}NetworkServices LocalServices ReadUserData WriteUserData UserEnvironment PowerMgmt SwEvent"
  echo "VENDORID${T}0"
  echo "EPOCHEAPSIZE${T}0x10000 0x1000000"
  echo "EPOCSTACKSIZE${T}0x14000"
  echo ""; echo "$SYS"; echo "$INC ../phetermios"
  echo "MACRO${T}LOCALOPTIONS_H_EXISTS DROPBEAR_CLIENT=0 DROPBEAR_SERVER=1 PHE_SSHD main=phe_session_main"
  echo ""
  echo "SOURCEPATH${T}port"
  echo "SOURCE${T}phe_dropbear.c phe_sshd.c phe_sshpty.cpp phe_chansession.c"
  echo "SOURCEPATH${T}dropbear/src"
  for f in $COMMON $SVR $CLISVR; do echo "SOURCE${T}$f.c"; done
  echo "SOURCEPATH${T}../phezsh/port"
  echo "SOURCE${T}phe_spawn.c phe_script.c phe_paths.c phe_tty.cpp phe_debug.cpp"
  echo "SOURCEPATH${T}../phetty"
  echo "SOURCE${T}pheclient.cpp"
  echo ""
  echo "STATICLIBRARY${T}phedbpq.lib phedbtc.lib phedbtm.lib phetermios.lib libcrt0.lib"
  echo "LIBRARY${T}libc.lib euser.lib"
  echo ""
  echo "SMPSAFE"
} > sshd.mmp
