// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: a file server session for a member variable whose class closes it too early. The two music database plug-ins close iFs in
// their destructor and delete the database handler after it; the handler removes a leftover file of an unfinished
// update through that session (CMPXDbManager::RemoveDummyFile) and the collection server died with KERN-EXEC 0 when the
// Music player was closed while it refreshed its library. This session ignores Close() and closes when the members
// of the object are destroyed, after the destructor's body.
#ifndef PH_FS_AT_END_H
#define PH_FS_AT_END_H
#include <f32file.h>
class RPhFsAtEnd : public RFs
	{
public:
	~RPhFsAtEnd() { RFs::Close(); }
	void Close() {}
	};
#endif
