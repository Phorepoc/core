/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */
/* cpu.h -- the AArch64 (ARMv8.0-A) CPU features the EKA2 headers ask about, force-included in the arm64 build. */
#ifndef __PHOREPOC_ARM64_CPU_H__
#define __PHOREPOC_ARM64_CPU_H__
#define __CPU_HAS_MMU
#define __CPU_HAS_CACHE
#define __CPU_CACHE_PHYSICAL_TAG
#define __CPU_MEMORY_TYPE_REMAPPING                 /* MAIR_EL1 */
#define __CPU_SUPPORTS_PAGE_TABLE_WALK_TO_L1_CACHE  /* a PTE write needs only a DSB, no cache clean */
#define __CPU_PAGE_TABLES_FULLY_CACHED /* page tables + directories mapped Normal WB like the walks (TCR_EL1) */
#define __BROADCAST_CACHE_MAINTENANCE__             /* DC/IC/TLBI ...IS reach every core in the Inner Shareable domain */
#endif
