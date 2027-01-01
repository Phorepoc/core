// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// localoptions.h -- the client (dbclient = ssh) and the server (sshd): no X11 / agent forwarding, no proxy command and no
// jump hosts (both fork a process), no compression (no zlib). Read by dropbear sysoptions.h before default_options.h.
#ifndef PHE_DROPBEAR_LOCALOPTIONS_H
#define PHE_DROPBEAR_LOCALOPTIONS_H
#define DROPBEAR_X11FWD 0
#define DROPBEAR_CLI_AGENTFWD 0
#define DROPBEAR_SVR_AGENTFWD 0
#define DROPBEAR_CLI_PROXYCMD 0
#define DROPBEAR_CLI_NETCAT 1
#define DROPBEAR_CLI_LOCALTCPFWD 1
#define DROPBEAR_CLI_REMOTETCPFWD 1
#define DROPBEAR_SVR_LOCALTCPFWD 0
#define DROPBEAR_SVR_REMOTETCPFWD 0
#define DROPBEAR_SVR_MULTIUSER 0
#define DROPBEAR_SVR_PASSWORD_AUTH 0
#define DROPBEAR_CLI_ASKPASS_HELPER 0
/* what scp starts */
#define DROPBEAR_PATH_SSH_PROGRAM "ssh"
#define DROPBEAR_USE_PASSWORD_ENV 1
#ifdef PHE_SSHD
/* the server: logins by key, no forwarding of ports, no message of the day; its files are in its private folder */
#define DROPBEAR_SVR_PAM_AUTH 0
#define DROPBEAR_SVR_PUBKEY_AUTH 1
#define DROPBEAR_SVR_DROP_PRIVS 0
#define DROPBEAR_SFTPSERVER 1
#define SFTPSERVER_PATH "/bin/sftp-server"	/* ../../phesftp */
#define DROPBEAR_DSS 0
#define NON_INETD_MODE 0
#define INETD_MODE 1
#define DO_MOTD 0
#define DEFAULT_PATH "/bin"
#define DEFAULT_ROOT_PATH "/bin"
#define RSA_PRIV_FILENAME "/private/e7017131/rsa_host_key"
#define ECDSA_PRIV_FILENAME "/private/e7017131/ecdsa_host_key"
#define ED25519_PRIV_FILENAME "/private/e7017131/ed25519_host_key"
#else
#define DSS_PRIV_FILENAME "/data/.ssh/dropbear_dss_host_key"
#define RSA_PRIV_FILENAME "/data/.ssh/dropbear_rsa_host_key"
#define ECDSA_PRIV_FILENAME "/data/.ssh/dropbear_ecdsa_host_key"
#define ED25519_PRIV_FILENAME "/data/.ssh/dropbear_ed25519_host_key"
#endif
#endif
