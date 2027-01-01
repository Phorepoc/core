// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// tcpsendwin.h -- the send window of TCP by bearer, between the connection provider (ipcpr_states.cpp) and TCP (tcp_sap.cpp): the
// counterpart of KSoTcpRecvWinAuto. A window that the program set itself stays.

#ifndef TCPSENDWIN_H
#define TCPSENDWIN_H

#include <e32def.h>

const TUint KSoTcpSendWinAuto = 0x318;			// option of KSolInetTcp, the number after KSoTcpRecvWinAuto
const TUint KTcpSendWinFastBearer = 131072;		// bytes, WLAN and ethernet
const TUint KTcpSendWinWlanBearer = 0x3C;		// the bearer number of the WLAN agent, as in netmcpr.cpp

#endif
