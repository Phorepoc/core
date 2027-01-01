// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// anon.h -- mmap.cpp asks anon.cpp for memory that belongs to no file (LP64 programs)
#ifndef PHE_ANON_H
#define PHE_ANON_H
extern "C" {
int phe_anon_has(const void* aAt);
void* phe_anon_mmap(void* aAt, __SIZE_TYPE__ aLen, int aProt, int aFlags);
int phe_anon_munmap(void* aAt, __SIZE_TYPE__ aLen);
int phe_anon_mprotect(const void* aAt, __SIZE_TYPE__ aLen, int aProt);
int phe_anon_madvise(void* aAt, __SIZE_TYPE__ aLen, int aAdvice);
}
#endif
