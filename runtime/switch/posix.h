/* The POSIX pcrecomp's Windows layer uses that newlib on the Switch lacks; force-included on Switch builds. */
#pragma once
#include <time.h>
#include <sys/stat.h>

#ifndef UTIME_OMIT
#define UTIME_OMIT ((1l << 30) - 2l)
#endif
/* The Switch's newlib keeps time in UTC: the offset from UTC is 0, as is tm_isdst. */
#define tm_gmtoff tm_isdst
time_t timegm(struct tm *tm);
