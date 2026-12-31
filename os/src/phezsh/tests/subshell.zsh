# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
#
# subshell.zsh -- what a subshell knows of its shell, and what of its changes stays with it. The output is the same in a zsh
# with fork() (run.sh compares).
n=1
s() { builtin print -r -- "$((n++)). $*" }

x=plain; y='two words "quoted" $x `y` \z'; z=$'line\nline\ttab \x01 \xff end'
s "$(echo $x)" "$(print -r -- "$y")" "$(print -r -- $z | od -An -tx1 | tr -d ' \n')"
(print -r -- "in brackets: $x $y")
print -r -- "$x" | while read -r l; do print -r -- "loop: $l $x"; done
{ print -r -- "group: $x" } | cat
print -r -- a b c | { read -r p q; print -r -- "$q $x"; } | cat
print -r -- "background: $x" & wait

f() { print -r -- "f of $x with $# arguments: $*" }
g() { local x=local; print -r -- "$(f "$@") [$x]"; (f in g) ; print -r -- z | while read a; do f loop; done }
s "$(f 1 '2 3')"; g a 'b c'; f a | cat
function h { [[ $1 == *.(c|h)# ]] && print -r -- "pattern ${1%.*}"; case $1 in (a*|b?) print case;; esac; for i in {1..3}; do print -rn -- $i; done; print }
s "$(h abc.c)" "$(h bx)"
rec() { (( $1 )) && print -r -- "$1 $(rec $(( $1 - 1 )))" || print 0 }
s "$(rec 5)"

a=(one 'two three' '' four); typeset -A m; m=(k1 v1 'k 2' 'v 2' '' empty)
s "$(print -r -- $#a "${(@qq)a}")" "$(print -r -- ${(okqq)m} ${(oqq)m} "$m[k 2]")"
(a+=(five); a[1]=changed; m[new]=1; print -r -- $#a $a[1] $#m); s $#a $a[1] $#m
typeset -i i=5; typeset -i 16 hex=255; typeset -F 2 fl=3.14159; typeset -E 3 ef=12345.678; typeset -r ro=fixed
typeset -Z 5 zero=42; typeset -L 3 left=abcdef; typeset -R 6 right=abc; typeset -u up=abc; typeset -l low=ABC; typeset -U uniq; uniq=(a b a c b)
s "$(print -r -- $((i+1)) $hex $fl $ef $ro $zero "[$left]" "[$right]" $up $low $uniq)"
s "$(i=i+2; zero=7; up=xyz; uniq+=(a d); print -r -- $i $zero $up $uniq; typeset -p i hex fl ef zero left right up low uniq a m)"
(ro=no) 2>&1; s "status $?"
typeset -T TIED tied :; tied=(p q r); typeset -xT XT xt ';'; xt=(1 2)
s "$(print -r -- $TIED $#tied $XT; TIED=v:w; print -r -- $tied; typeset -p TIED XT)"
export e=exported; typeset -xi ei=7; un=set; unset un; typeset empty
s "$(print -r -- $e $ei ${+un} ${+empty} "[$empty]"; ei+=1; print $ei; env | grep '^e[i]*=' | sort)"

alias greet='print -r -- hello'; alias -g G='| tr a-z A-Z'; alias -s txt='print -r -- file'
s "$(eval 'greet you G'; eval 'x.txt')" "$(alias | sort)"
alias echo='echo aliased'; eval 'echo once | cat'; unalias echo

set -- p1 'p 2' p3
s "$(print -r -- $# "$2" "$@")" "$(shift; print -r -- $1)" "$#"
false; s "$(print -r -- $?)"; (exit 7); s "$?"; v=$(exit 3); s "$?"
s $(( $$ == $(print $$) )) "$ZSH_SUBSHELL $(print $ZSH_SUBSHELL $(print $ZSH_SUBSHELL))" $(( $(sh -c 'echo $PPID') != $$ ))
sleep 0 & b=$!; s $(( b == $(print $!) )); wait

setopt extendedglob nullglob; unsetopt nomatch
s "$([[ aab == a#b ]] && print extended; print -r -- /nothing/*; setopt | grep -v monitor | grep -v zle | tr '\n' ' ')"
unsetopt extendedglob nullglob; setopt shwordsplit ksharrays; w='1 2 3'
s "$(print -rl -- $w | wc -l | tr -d ' ')" "$(print -r -- ${a[1]})"; unsetopt shwordsplit ksharrays
IFS=:; s "$(p=a:b:c; print -r -- ${=p})"; IFS=$' \t\n\0'
(set -e; false; print never); s "$?"
set -e; r=$(false; print never) || s "errexit $?"; set +e
set -u; (print -r -- $nosuch) 2>/dev/null; s "$?"; set +u
setopt pipefail; false | true; s "$?"; (false | true); s "$?"; unsetopt pipefail
s "$(emulate sh; print -r -- $(emulate))" "$(emulate)"

while getopts ab:c opt -a -b val -c rest; do [[ $opt == b ]] && s "$(print -r -- $opt $OPTARG $OPTIND)"; done
cd /; s "$(pwd)" "$(cd /tmp; pwd; print -r -- $OLDPWD)" "$PWD"; pushd /tmp > /dev/null; s "$(dirs)" "$(popd > /dev/null; pwd)" "$PWD"; popd > /dev/null
umask 027; s "$(umask)"; umask 022
hash -d here=/usr/lib; s "$(print -r -- ~here)"
hash mycat==cat; s "$(mycat <<< hashed)"; disable true; s "$(whence -w true)"; enable true

TRAPUSR1() { print -r -- "caught in $ZSH_SUBSHELL" }
s "$(functions TRAPUSR1 | wc -l | tr -d ' ')"
trap 'print bye' EXIT; (print inner); s "$(print sub)"; trap - EXIT
fn() { print -r -- "$0 $(print -r -- $0)" ; return 4 }; fn; s "$?"; (return 5); s "$?"
long=${(l:200000::x:)}; s "$(print -r -- $#long)" "$(print -r -- ${#${:-$(print -r -- $long)}})"
eval "s \"\$(print -r -- ${(l:60000::y:)} | wc -c | tr -d ' ')\""
{ print err >&2; print out } 2>&1 | sort; print -r -- $(< /dev/null) "[$(true)]"
cat <<E | tr a-z A-Z
here $x $(print -r -- $x) ${(j:,:)a}
E
(cat <<'E'; print -r -- $x) | cat
quoted here $x
E
time_it() { for k in 1 2 3; do (print -rn -- "$k$x "); done; print }; time_it
s "$( (print nested; (print -r -- "deeper $x $(print -r -- $y)")) )"
print -r -- one two three | read -r first rest; s "$first $rest"
until (( ${c:=0} >= 3 )); do (( c++ )); (( $(print $c) == c )) && print -rn -- "$c "; done; print
exec 7>&1; (print -u7 seven); exec 7>&-
s "done $x $i $zero $up $#uniq $TIED $# $PWD"
(print -r -- "level $ZSH_SUBSHELL"; (print -r -- "level $ZSH_SUBSHELL")); print -r -- "level $ZSH_SUBSHELL $(print $ZSH_SUBSHELL; (print $ZSH_SUBSHELL))" | cat
(print -rn -- 'no newline'); (exit 9) | true; print -r -- ' ' $pipestatus

print 21. pipelines, scripts, several files
print x 2>/dev/null | nosuchprog 2>/dev/null; print $? $pipestatus[2]
d=${TMPDIR:-/tmp}/subshell.$$; mkdir -p $d
print -r -- $'#!/bin/sh\nx=1\nfor i in 1 2; do x="$x $i"; done; echo "$x"; exit 4' > $d/s2
print -r -- $'#!/usr/bin/env sh\necho "$# arguments: $*"' > $d/s3
chmod +x $d/s?
sh $d/s2; print $?
$d/s2 | tr 1 9
$d/s3 a 'b c' d
print two files > $d/a > $d/b; cat $d/a $d/b
{ print pipe and file; } > $d/a | tr a-z A-Z; cat $d/a
cat < $d/a < $d/b
cat =(print equals)
read -r line < <(print from a process); print $line
functions -M half 1 1; half() { (( $1 / 2 )) }; print $(( half(8) )) $(print $(( half(10) )))
rm -rf $d

print 22. a value that cannot be set for one command
readonly RO=1
{ RO=2 cat /dev/null; print "goes on $? $RO"; } 2>/dev/null
{ RO=2 cat /dev/null | cat; print $pipestatus; print x | RO=2 cat; print $? $pipestatus; } 2>/dev/null
{ nosuchprog; print $?; } 2>/dev/null
