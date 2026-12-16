# pheproc -- ps and kill

`ps [word]` lists the running processes (PID = the kernel's process id, what P.I.P.S. `getpid()` returns; threads,
priority, full name). `kill [-SIGNAL | -s SIGNAL] pid|name...` ends processes by id or by a part of the name
(`kill sysap`); the signal number becomes the exit reason, `kill -0` only checks a process exists.
zsh's `kill` builtin runs kill.exe for processes that are not P.I.P.S. children (zsh itself cannot hold
PowerMgmt: every DLL it loads would need it too). Killing needs PowerMgmt, which only kill.exe carries.
