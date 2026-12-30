// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// What a program gets from the one that started it, besides its files and its environment (ftable.cpp keeps it).
#ifndef PHE_PARENT_H
#define PHE_PARENT_H

int PheParentPid();			// 1 when nobody of the C library started this program, or when the parent has ended
int PheSetUmask(int aMask);	// returns the mask before

#endif
