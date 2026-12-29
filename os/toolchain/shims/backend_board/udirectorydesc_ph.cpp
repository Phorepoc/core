// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL udirectorydesc.cpp, whose fstat() said that a folder can only be read: a program that copies a folder with its mode (scp -r) made
// one that nothing could be written into. The same mode as stat() now (CFileDesc::MapStat).
#include <sys/stat.h>
#undef S_IRUSR
#define S_IRUSR S_IRWXU
#include <symbian-2010/oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/backend/src/corebackend/udirectorydesc.cpp>
