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
* The Phorepoc Authors - empty datagrams are sent; descriptors that cannot be passed are an error; one piece is not copied.
*
* Description:  sendmsg().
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
sendmsg(int fd, const struct msghdr *message, int flags)
	{
	const struct iovec *v = message->msg_iov;
	const int n = message->msg_iovlen;
	size_t size = 0;
	char *all, *to;
	ssize_t ret;
	int i;

	/* A socket here carries no descriptors. Other control data (the address or the hop limit to send with) is a wish. */
	if (message->msg_control && message->msg_controllen >= sizeof(struct cmsghdr))
		{
		struct cmsghdr *c;
		for (c = CMSG_FIRSTHDR(message); c; c = CMSG_NXTHDR(message, c))
			{
			if (c->cmsg_len < sizeof(struct cmsghdr))
				break;
			if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
				{
				errno = EOPNOTSUPP;
				return -1;
				}
			}
		}
	for (i = 0; i < n; i++)
		size += v[i].iov_len;
	if (n == 1 || size == 0)
		return sendto(fd, size ? v[0].iov_base : (void *)"", size, flags, message->msg_name, message->msg_namelen);

	all = (char *)malloc(size);
	if (!all)
		{
		errno = ENOMEM;
		return -1;
		}
	for (i = 0, to = all; i < n; to += v[i].iov_len, i++)
		memcpy(to, v[i].iov_base, v[i].iov_len);
	ret = sendto(fd, all, size, flags, message->msg_name, message->msg_namelen);
	i = errno;
	free(all);
	errno = i;
	return ret;
	}
