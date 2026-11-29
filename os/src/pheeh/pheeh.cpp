// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheeh.cpp -- the parts of the exception runtime that GCC's archives expect from the C library and the dynamic linker.
// pheeh.dll depends on euser only: the unwinder's libc needs (memcpy, malloc, getenv, abort) are met here, and the
// per-thread exception state (__cxa_get_globals) lives in Dll::Tls instead of a TLS segment an E32 image does not have.
#include <e32std.h>
#include <e32svr.h>

typedef __SIZE_TYPE__ size_t_;	// (2026-11-27) the compiler's: unsigned int on x32, unsigned long on the LP64 boards

extern "C" {

void* memcpy(void* d, const void* s, size_t_ n)
	{
	unsigned char* dp = (unsigned char*)d; const unsigned char* sp = (const unsigned char*)s;
	while (n--) *dp++ = *sp++;
	return d;
	}

void* memmove(void* d, const void* s, size_t_ n)
	{
	unsigned char* dp = (unsigned char*)d; const unsigned char* sp = (const unsigned char*)s;
	if (dp < sp) { while (n--) *dp++ = *sp++; }
	else { dp += n; sp += n; while (n--) *--dp = *--sp; }
	return d;
	}

void* memset(void* d, int c, size_t_ n)
	{
	unsigned char* dp = (unsigned char*)d;
	while (n--) *dp++ = (unsigned char)c;
	return d;
	}

int memcmp(const void* a, const void* b, size_t_ n)
	{
	const unsigned char* x = (const unsigned char*)a; const unsigned char* y = (const unsigned char*)b;
	for (; n; --n, ++x, ++y) if (*x != *y) return *x < *y ? -1 : 1;
	return 0;
	}

size_t_ strlen(const char* s)
	{
	const char* p = s; while (*p) ++p;
	return (size_t_)(p - s);
	}

// (strcmp: the rtti runtime, rtti_rt.cpp, defines it for every module)

int strncmp(const char* a, const char* b, size_t_ n)
	{
	for (; n; --n, ++a, ++b) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) break; }
	return 0;
	}

void* malloc(size_t_ n) { return User::Alloc((TInt)n); }
void free(void* p) { User::Free(p); }
void* calloc(size_t_ a, size_t_ b) { void* p = User::Alloc((TInt)(a * b)); if (p) memset(p, 0, a * b); return p; }
char* getenv(const char*) { return 0; }
void abort() { User::Panic(_L("pheeh"), 1); for (;;) {} }

char* secure_getenv(const char*) { return 0; }
unsigned long __isoc23_strtoul(const char*, char**, int) { return 0; }
void __stack_chk_fail() { abort(); }
char* strchr(const char* s, int c)
	{
	for (;; ++s) { if (*s == (char)c) return (char*)s; if (!*s) return 0; }
	}

// libgcc / libsupc++ built with gthreads guard the frame registry and the emergency pool with pthread mutexes, and treat
// the presence of __pthread_key_create as "threads are on". The E32 image has no libpthread: these are the minimum they use.
// A mutex is a zero-initialised word (PTHREAD_MUTEX_INITIALIZER), taken with a short spin: the critical sections are a
// list walk. A condition wait may return spuriously, which its callers re-check.
#if defined(__i386__) || defined(__x86_64__)
static inline void SpinPause() { __builtin_ia32_pause(); }
#elif defined(__aarch64__)
static inline void SpinPause() { __asm__ __volatile__("yield" ::: "memory"); }
#else
static inline void SpinPause() { __asm__ __volatile__("" ::: "memory"); }   // the image is x86's; ARM builds it unused
#endif
int __pthread_key_create(unsigned*, void (*)(void*)) { return 0; }
int pthread_mutex_lock(volatile int* m) { while (__sync_lock_test_and_set(m, 1)) SpinPause(); return 0; }
int pthread_mutex_unlock(volatile int* m) { __sync_lock_release(m); return 0; }
int pthread_once(volatile int* c, void (*fn)(void))
	{
	if (__sync_bool_compare_and_swap(c, 0, 1)) { fn(); __sync_synchronize(); *c = 2; }
	else while (*c != 2) SpinPause();
	return 0;
	}
int pthread_cond_wait(void*, void*) { return 0; }
int pthread_cond_broadcast(void*) { return 0; }

// An E32 image has no program headers: the registered frames (__register_frame_info) are the only source.
int dl_iterate_phdr(int (*)(void*, unsigned, void*), void*) { return 0; }
#if defined(__LP64__)
// (2026-11-27) the LP64 boards: libgcc_eh asks this for every frame's pc (unwind-dw2-fde-dip.c, after the registry).
// Each P64Image carries an exception descriptor {.eh_frame_hdr, its end, code start, code end} (p64image.py; the
// header's iExceptionDescriptor) and the kernel returns the one of the code segment holding pc -- the lookup ARM's
// __gnu_Unwind_Find_exidx does for .ARM.exidx -- so a throw unwinds through every image, none registers anything.
// The layout is glibc's struct dl_find_object on aarch64 / x86-64 (no dlfo_eh_dbase).
struct dl_find_object_ { unsigned long long iFlags; void* iMapStart; void* iMapEnd; void* iLinkMap; void* iEhFrame; };
int _dl_find_object(void* aPc, dl_find_object_* aResult)
	{
	const TLinAddr* d = (const TLinAddr*)(UserSvr::ExceptionDescriptor((TLinAddr)aPc) & ~(TLinAddr)1);
	if (!d)
		return -1;
	aResult->iFlags = 0; aResult->iMapStart = (void*)d[2]; aResult->iMapEnd = (void*)d[3]; aResult->iLinkMap = 0;
	aResult->iEhFrame = (void*)d[0];
	return 0;
	}
// The board GCC's archives are built with outline atomics (Debian aarch64): libgcc's helpers ask the kernel's hwcaps once.
// 0 = no LSE, the LL/SC path -- ARMv8.0 cores such as the Cortex-A53. (The libsupc++ formatter, unused by the ABI half, needs
// std::__throw_out_of_range_fmt from libstdc++.)
unsigned long __getauxval(unsigned long) { return 0; }
#if defined(__aarch64__)
// The unwinder (aarch64-unwind.h) turns SME's ZA storage off before it unwinds; no SME on the A53 (nor any hwcap
// that would say so), so this is the whole of libgcc's __arm_za_disable.S here.
void __libgcc_arm_za_disable(void) {}
// ... and the three helpers the archives call, defined here as LL/SC only: libgcc's own (lse.o) also carry the LSE
// forms (casal/ldaddal/swpal), never taken at 0 hwcaps but rejected by the ARMv8.0 image gate (check_armv80.sh).
unsigned long __aarch64_cas8_acq_rel(unsigned long aExp, unsigned long aNew, unsigned long* aPtr)
	{
	unsigned long old; unsigned int fail;
	asm volatile("1: ldaxr %0, [%2]; cmp %0, %3; b.ne 2f; stlxr %w1, %4, [%2]; cbnz %w1, 1b; 2:"
		: "=&r"(old), "=&r"(fail) : "r"(aPtr), "r"(aExp), "r"(aNew) : "cc", "memory");
	return old;
	}
unsigned int __aarch64_ldadd4_acq_rel(unsigned int aVal, unsigned int* aPtr)
	{
	unsigned int old, sum, fail;
	asm volatile("1: ldaxr %w0, [%3]; add %w1, %w0, %w4; stlxr %w2, %w1, [%3]; cbnz %w2, 1b"
		: "=&r"(old), "=&r"(sum), "=&r"(fail) : "r"(aPtr), "r"(aVal) : "memory");
	return old;
	}
unsigned long __aarch64_swp8_acq_rel(unsigned long aVal, unsigned long* aPtr)
	{
	unsigned long old; unsigned int fail;
	asm volatile("1: ldaxr %0, [%2]; stlxr %w1, %3, [%2]; cbnz %w1, 1b"
		: "=&r"(old), "=&r"(fail) : "r"(aPtr), "r"(aVal) : "memory");
	return old;
	}
#endif
} // extern "C"
namespace std { void __throw_out_of_range_fmt(const char*, ...) { abort(); } }
extern "C" {
#else
// libgcc_eh (glibc >= 2.35 build) asks this first; -1 = not found, fall through to the registry.
int _dl_find_object(void*, void*) { return -1; }
#endif

// libsupc++'s per-thread state (caught / uncaught exceptions), one block per thread in Dll::Tls.
struct __cxa_eh_globals { void* caughtExceptions; unsigned int uncaughtExceptions; };

__cxa_eh_globals* __cxa_get_globals_fast()
	{
	return (__cxa_eh_globals*)Dll::Tls();
	}

__cxa_eh_globals* __cxa_get_globals()
	{
	__cxa_eh_globals* g = (__cxa_eh_globals*)Dll::Tls();
	if (!g)
		{
		g = (__cxa_eh_globals*)calloc(1, sizeof(__cxa_eh_globals));
		if (!g) abort();
		Dll::SetTls(g);
		}
	return g;
	}

} // extern "C"

// The default terminate handler of libsupc++ is the verbose one, which prints through stdio.
namespace __gnu_cxx { void __verbose_terminate_handler() { abort(); } }
