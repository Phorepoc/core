/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_strftime.c -- strftime in the POSIX locale. The P.I.P.S. one takes month and day names from the Symbian
 * locale and printed garbage for ls -l and date; a shell tool wants the C locale's names anyway.
 * The POSIX conversions plus the common GNU/BSD ones (%e %k %l %s %P %F %T %R %D %C %G %g %V %u %h %n %t %z %Z).
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *const wday_name[7] = {
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
};
static const char *const mon_name[12] = {
	"January", "February", "March", "April", "May", "June",
	"July", "August", "September", "October", "November", "December"
};

static int is_leap(long y)
{
	return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

/* ISO 8601 week number and week-based year */
static int iso_week(const struct tm *tm, long *year)
{
	long y = tm->tm_year + 1900L;
	int wday = (tm->tm_wday + 6) % 7;		/* Monday = 0 */
	int week = (tm->tm_yday - wday + 10) / 7;

	if (week < 1) {
		long py = y - 1;
		int pdays = is_leap(py) ? 366 : 365;
		week = (tm->tm_yday + pdays - wday + 10) / 7;
		y = py;
	} else if (week == 53) {
		int days = is_leap(y) ? 366 : 365;
		if (tm->tm_yday - wday + 3 >= days) {	/* the Thursday of this week is in the next year */
			week = 1;
			y++;
		}
	}
	*year = y;
	return week;
}

/* days since 1970-01-01, for %s */
static long long epoch_seconds(const struct tm *tm)
{
	long y = tm->tm_year + 1900L, m = tm->tm_mon + 1, era, yoe, doy, doe;

	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = y - era * 400;
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + tm->tm_mday - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return ((long long)(era * 146097 + doe - 719468)) * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec;
}

size_t phe_strftime(char *s, size_t max, const char *fmt, const struct tm *tm)
{
	size_t n = 0;
	char buf[64];

	if (!max)
		return 0;
	for (; *fmt; fmt++) {
		const char *add = buf;
		long iy;
		int h12;

		if (*fmt != '%') {
			buf[0] = *fmt;
			buf[1] = 0;
		} else {
			fmt++;
			while (*fmt == 'E' || *fmt == 'O')	/* alternative-representation modifiers: the C locale has none */
				fmt++;
			h12 = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12;
			switch (*fmt) {
			case 'a': snprintf(buf, sizeof buf, "%.3s", wday_name[(tm->tm_wday % 7 + 7) % 7]); break;
			case 'A': add = wday_name[(tm->tm_wday % 7 + 7) % 7]; break;
			case 'b': case 'h': snprintf(buf, sizeof buf, "%.3s", mon_name[(tm->tm_mon % 12 + 12) % 12]); break;
			case 'B': add = mon_name[(tm->tm_mon % 12 + 12) % 12]; break;
			case 'c': phe_strftime(buf, sizeof buf, "%a %b %e %H:%M:%S %Y", tm); break;
			case 'C': snprintf(buf, sizeof buf, "%02ld", (tm->tm_year + 1900L) / 100); break;
			case 'd': snprintf(buf, sizeof buf, "%02d", tm->tm_mday); break;
			case 'D': phe_strftime(buf, sizeof buf, "%m/%d/%y", tm); break;
			case 'e': snprintf(buf, sizeof buf, "%2d", tm->tm_mday); break;
			case 'F': phe_strftime(buf, sizeof buf, "%Y-%m-%d", tm); break;
			case 'g': iso_week(tm, &iy); snprintf(buf, sizeof buf, "%02ld", iy % 100); break;
			case 'G': iso_week(tm, &iy); snprintf(buf, sizeof buf, "%ld", iy); break;
			case 'H': snprintf(buf, sizeof buf, "%02d", tm->tm_hour); break;
			case 'I': snprintf(buf, sizeof buf, "%02d", h12); break;
			case 'j': snprintf(buf, sizeof buf, "%03d", tm->tm_yday + 1); break;
			case 'k': snprintf(buf, sizeof buf, "%2d", tm->tm_hour); break;
			case 'l': snprintf(buf, sizeof buf, "%2d", h12); break;
			case 'm': snprintf(buf, sizeof buf, "%02d", tm->tm_mon + 1); break;
			case 'M': snprintf(buf, sizeof buf, "%02d", tm->tm_min); break;
			case 'n': add = "\n"; break;
			case 'p': add = tm->tm_hour < 12 ? "AM" : "PM"; break;
			case 'P': add = tm->tm_hour < 12 ? "am" : "pm"; break;
			case 'r': phe_strftime(buf, sizeof buf, "%I:%M:%S %p", tm); break;
			case 'R': phe_strftime(buf, sizeof buf, "%H:%M", tm); break;
			case 's': snprintf(buf, sizeof buf, "%lld", epoch_seconds(tm)); break;
			case 'S': snprintf(buf, sizeof buf, "%02d", tm->tm_sec); break;
			case 't': add = "\t"; break;
			case 'T': phe_strftime(buf, sizeof buf, "%H:%M:%S", tm); break;
			case 'u': snprintf(buf, sizeof buf, "%d", tm->tm_wday ? tm->tm_wday : 7); break;
			case 'U': snprintf(buf, sizeof buf, "%02d", (tm->tm_yday + 7 - tm->tm_wday) / 7); break;
			case 'V': snprintf(buf, sizeof buf, "%02d", iso_week(tm, &iy)); break;
			case 'w': snprintf(buf, sizeof buf, "%d", tm->tm_wday); break;
			case 'W': snprintf(buf, sizeof buf, "%02d", (tm->tm_yday + 7 - (tm->tm_wday + 6) % 7) / 7); break;
			case 'x': phe_strftime(buf, sizeof buf, "%m/%d/%y", tm); break;
			case 'X': phe_strftime(buf, sizeof buf, "%H:%M:%S", tm); break;
			case 'y': snprintf(buf, sizeof buf, "%02ld", (tm->tm_year + 1900L) % 100); break;
			case 'Y': snprintf(buf, sizeof buf, "%ld", tm->tm_year + 1900L); break;
			case 'z': {
				long off = tm->tm_gmtoff;
				char sign = off < 0 ? '-' : '+';
				if (off < 0)
					off = -off;
				snprintf(buf, sizeof buf, "%c%02ld%02ld", sign, off / 3600, off / 60 % 60);
				break;
			}
			case 'Z': add = tm->tm_gmtoff ? "" : "UTC"; break;
			case '%': add = "%"; break;
			case 0: fmt--; add = "%"; break;	/* a lone % at the end */
			default: buf[0] = '%'; buf[1] = *fmt; buf[2] = 0; break;
			}
		}
		while (*add) {
			if (n + 1 >= max)
				return 0;			/* POSIX: 0 when the result does not fit */
			s[n++] = *add++;
		}
	}
	s[n] = 0;
	return n;
}
