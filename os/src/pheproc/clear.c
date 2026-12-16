// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// clear.c -- clear the terminal (phettyd is a VT100/xterm-style terminal): cursor home, erase the screen and the
// scrollback.
#include <stdio.h>

int main(void)
	{
	fputs("\033[H\033[2J\033[3J", stdout);
	fflush(stdout);
	return 0;
	}
