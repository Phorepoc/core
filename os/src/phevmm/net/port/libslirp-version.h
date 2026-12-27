/* Copyright The Phorepoc Authors
   SPDX-License-Identifier: EPL-2.0 */
/* libslirp-version.h -- what libslirp's own build makes out of libslirp-version.h.in */
#ifndef LIBSLIRP_VERSION_H_
#define LIBSLIRP_VERSION_H_
#define SLIRP_MAJOR_VERSION 4
#define SLIRP_MINOR_VERSION 9
#define SLIRP_MICRO_VERSION 9
#define SLIRP_VERSION_STRING "4.9.9"
#define SLIRP_CHECK_VERSION(major, minor, micro) (SLIRP_MAJOR_VERSION * 10000 + SLIRP_MINOR_VERSION * 100 + SLIRP_MICRO_VERSION >= (major) * 10000 + (minor) * 100 + (micro))
#endif
