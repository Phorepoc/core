/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */
// uncaught.h -- OURS: force-included by components that use TAutoClose (e32base.inl calls std::uncaught_exception
// under __LEAVE_EQUALS_THROW__). The LP64 view has no <exception>; the C++ runtime (libsupc++) exports the function.
#ifndef PHE_UNCAUGHT_H
#define PHE_UNCAUGHT_H
#ifdef __cplusplus
namespace std { bool uncaught_exception() throw(); }
#endif
#endif
