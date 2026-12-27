/* Copyright The Phorepoc Authors
   SPDX-License-Identifier: EPL-2.0 */
/* glib.h -- the few GLib names libslirp uses, on the C library (GLib itself is not needed for them). Allocation ends the
   program when there is no memory, as GLib's does. Programs behind guest addresses (g_spawn...) are not supported: the
   calls fail with an error. new code (Phorepoc), written from the calls in libslirp; not-read: GLib's source. */
#ifndef PHEVMNET_GLIB_H
#define PHEVMNET_GLIB_H
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef __cplusplus
extern "C" {
#endif
void phe_slirp_log(const char* level, const char* format, ...) __attribute__((format(printf, 2, 3)));
void phe_slirp_fatal(const char* what, const char* file, int line) __attribute__((noreturn));
uint32_t phe_slirp_random(void);
#ifdef __cplusplus
}
#endif

typedef int gint;
typedef int gboolean;
typedef char gchar;
typedef void* gpointer;
typedef unsigned int guint;
typedef int GPid;
typedef gchar** GStrv;
typedef struct { char* message; } GError;
typedef struct { const gchar* key; guint value; } GDebugKey;
typedef struct { char* str; size_t len, size; } GString;
typedef struct { int dummy; } GRand;
typedef int GSpawnFlags;
typedef void (*GSpawnChildSetupFunc)(gpointer);

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define G_SPAWN_SEARCH_PATH 4
#define G_OS_UNIX 1
#define G_LITTLE_ENDIAN 1234
#define G_BIG_ENDIAN 4321
#define G_BYTE_ORDER G_LITTLE_ENDIAN
#define GUINT16_FROM_BE(x) ((uint16_t)__builtin_bswap16((uint16_t)(x)))
#define GUINT32_FROM_BE(x) ((uint32_t)__builtin_bswap32((uint32_t)(x)))
#define GINT16_FROM_BE(x) ((int16_t)GUINT16_FROM_BE(x))
#define GINT32_FROM_BE(x) ((int32_t)GUINT32_FROM_BE(x))
#define GUINT16_TO_BE(x) GUINT16_FROM_BE(x)
#define GUINT32_TO_BE(x) GUINT32_FROM_BE(x)
#define GINT16_TO_BE(x) GINT16_FROM_BE(x)
#define GINT32_TO_BE(x) GINT32_FROM_BE(x)
#ifndef __cplusplus
#undef MIN
#undef MAX
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
#define G_N_ELEMENTS(a) (sizeof(a) / sizeof((a)[0]))
#define G_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define G_GNUC_PRINTF(f, a) __attribute__((format(printf, f, a)))
#define G_STATIC_ASSERT(x) _Static_assert(x, #x)
#define GLIB_CHECK_VERSION(a, b, c) 1

#define g_debug(...) phe_slirp_log("debug", __VA_ARGS__)
#define g_warning(...) phe_slirp_log("warning", __VA_ARGS__)
#define g_critical(...) phe_slirp_log("critical", __VA_ARGS__)
#define g_error(...) do { phe_slirp_log("error", __VA_ARGS__); phe_slirp_fatal("g_error", __FILE__, __LINE__); } while (0)
#define g_warning_once(...) do { static int once; if (!once) { once = 1; phe_slirp_log("warning", __VA_ARGS__); } } while (0)
#define g_assert(x) do { if (!(x)) phe_slirp_fatal(#x, __FILE__, __LINE__); } while (0)
#define g_assert_not_reached() phe_slirp_fatal("not reached", __FILE__, __LINE__)
#define g_warn_if_fail(x) do { if (!(x)) phe_slirp_log("warning", "%s:%d: %s", __FILE__, __LINE__, #x); } while (0)
#define g_warn_if_reached() phe_slirp_log("warning", "%s:%d reached", __FILE__, __LINE__)
#define g_return_if_fail(x) do { if (!(x)) { phe_slirp_log("critical", "%s: %s", __func__, #x); return; } } while (0)
#define g_return_val_if_fail(x, v) do { if (!(x)) { phe_slirp_log("critical", "%s: %s", __func__, #x); return (v); } } while (0)

static inline gpointer g_malloc(size_t n)
{
	gpointer p = malloc(n ? n : 1);
	if (!p) phe_slirp_fatal("no memory", __FILE__, __LINE__);
	return p;
}
static inline gpointer g_malloc0(size_t n) { return memset(g_malloc(n), 0, n); }
static inline gpointer g_malloc_n(size_t n, size_t size)
{
	if (size && n > (size_t)-1 / size) phe_slirp_fatal("no memory", __FILE__, __LINE__);
	return g_malloc(n * size);
}
static inline gpointer g_realloc(gpointer p, size_t n)
{
	p = realloc(p, n ? n : 1);
	if (!p) phe_slirp_fatal("no memory", __FILE__, __LINE__);
	return p;
}
#define g_free(p) free((void*)(p))
#define g_new(type, n) ((type*)g_malloc_n((n), sizeof(type)))
#define g_new0(type, n) ((type*)memset(g_malloc_n((n), sizeof(type)), 0, (n) * sizeof(type)))
static inline gchar* g_strdup(const gchar* s) { return s ? strcpy((gchar*)g_malloc(strlen(s) + 1), s) : NULL; }
#define g_strerror(e) strerror(e)
#define g_getenv(n) getenv(n)
#define g_snprintf snprintf
#define g_vsnprintf vsnprintf
#define g_ascii_strcasecmp strcasecmp
#define g_str_has_prefix(s, p) (!strncmp((s), (p), strlen(p)))
static inline size_t g_strlcpy(gchar* d, const gchar* s, size_t n)
{
	const size_t len = strlen(s);
	if (n) { const size_t k = len < n ? len : n - 1; memcpy(d, s, k); d[k] = 0; }
	return len;
}
static inline gchar* g_strstr_len(const gchar* s, ptrdiff_t n, const gchar* what)
{
	const size_t k = strlen(what), len = n < 0 ? strlen(s) : strnlen(s, (size_t)n);
	size_t i;
	for (i = 0; i + k <= len; ++i) if (!memcmp(s + i, what, k)) return (gchar*)s + i;
	return NULL;
}
static inline guint g_strv_length(gchar** v) { guint n = 0; while (v[n]) ++n; return n; }
static inline void g_strfreev(gchar** v) { guint i; if (v) { for (i = 0; v[i]; ++i) free(v[i]); free(v); } }

static inline guint g_parse_debug_string(const gchar* s, const GDebugKey* keys, guint n)
{
	guint v = 0, i;
	for (i = 0; i < n; ++i) if (!strcmp(s, "all") || strstr(s, keys[i].key)) v |= keys[i].value;
	return v;
}

static inline GRand* g_rand_new(void) { return g_new0(GRand, 1); }
static inline void g_rand_free(GRand* r) { free(r); }
static inline gint g_rand_int_range(GRand* r, gint from, gint to) { (void)r; return from + (gint)(phe_slirp_random() % (uint32_t)(to - from)); }

static inline GString* g_string_new(const gchar* s)
{
	GString* g = g_new0(GString, 1);
	g->size = 256;
	g->str = (char*)g_malloc0(g->size);
	if (s) { g->len = strlen(s); if (g->len >= g->size) g->str = (char*)g_realloc(g->str, g->size = g->len + 1); strcpy(g->str, s); }
	return g;
}
static inline void g_string_append_printf(GString* g, const gchar* f, ...) G_GNUC_PRINTF(2, 3);
static inline void g_string_append_printf(GString* g, const gchar* f, ...)
{
	va_list a;
	int n;
	va_start(a, f); n = vsnprintf(NULL, 0, f, a); va_end(a);
	if (n <= 0) return;
	if (g->len + (size_t)n >= g->size) g->str = (char*)g_realloc(g->str, g->size = 2 * (g->len + (size_t)n) + 1);
	va_start(a, f); vsnprintf(g->str + g->len, g->size - g->len, f, a); va_end(a);
	g->len += (size_t)n;
}
static inline gchar* g_string_free(GString* g, gboolean all)
{
	gchar* s = g->str;
	if (all) { free(s); s = NULL; }
	free(g);
	return s;
}

static inline void g_error_free(GError* e) { free(e); }
static inline gboolean phe_no_programs(GError** e)
{
	static char text[] = "programs behind guest addresses are not supported";
	if (e) { *e = g_new0(GError, 1); (*e)->message = text; }
	return FALSE;
}
#define g_shell_parse_argv(line, argc, argv, e) ((void)(line), (void)(argc), (void)(argv), phe_no_programs(e))
#define g_spawn_async_with_fds(d, a, v, f, c, u, p, i, o, x, e) ((void)(d), (void)(a), (void)(v), (void)(f), (void)(c), (void)(u), (void)(p), (void)(i), (void)(o), (void)(x), phe_no_programs(e))
#endif
