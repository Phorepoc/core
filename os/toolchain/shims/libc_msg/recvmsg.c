/*
* Copyright (c) 2005-2009 Nokia Corporation and/or its subsidiary(-ies).
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of the Eclipse Public License v2.0, available at
* https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
* section 7 of the Eclipse Public License v1.0).
* This Source Code may also be made available under the following Secondary
* Licenses when the conditions for such availability set forth in the Eclipse
* Public License, v. 2.0 are satisfied: GNU General Public License, version 2
* or later.
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors - the message says that no control data came, and has no flags; one piece is not copied.
*
* Description:  recvmsg().
*
*/

#include <sys/cdefs.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

EXPORT_C ssize_t
recvmsg(int fd, struct msghdr *message, int flags)
	{
	const struct iovec *v = message->msg_iov;
	const int n = message->msg_iovlen;
	socklen_t *length = message->msg_name ? &message->msg_namelen : NULL;
	size_t size = 0;
	char *all, *from;
	ssize_t ret, left;
	int i;

	for (i = 0; i < n; i++)
		size += v[i].iov_len;
	if (size == 0)
		ret = 0;
	else if (n == 1)
		ret = recvfrom(fd, v[0].iov_base, size, flags, message->msg_name, length);
	else
		{
		all = (char *)malloc(size);
		if (!all)
			{
			errno = ENOMEM;
			return -1;
			}
		ret = recvfrom(fd, all, size, flags, message->msg_name, length);
		for (i = 0, from = all, left = ret; left > 0 && i < n; i++)
			{
			const size_t part = (size_t)left < v[i].iov_len ? (size_t)left : v[i].iov_len;
			memcpy(v[i].iov_base, from, part);
			from += part;
			left -= part;
			}
		i = errno;
		free(all);
		errno = i;
		}
	if (ret >= 0)
		{
		message->msg_controllen = 0;	/* no socket here has control data */
		message->msg_flags = 0;
		}
	return ret;
	}
