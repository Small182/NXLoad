#ifndef NXLOAD_PLATFORM_WALL_CLOCK_H
#define NXLOAD_PLATFORM_WALL_CLOCK_H

#include <stdbool.h>
#include <time.h>

/* The console's local calendar time for a time() value (the time zone set
 * in System Settings). R6 Settings «сьогодні о 09:12» and R7's header clock
 * read it here. On the Mac the shim answers with localtime_r; the shots runs
 * pin time() (NXLOAD_TIME) and TZ=UTC, so the frames do not move. */
typedef struct {
    int year, month, day, hour, minute;
} WallTime;

bool wall_clock(time_t when, WallTime *out);
/* Same calendar day. */
bool wall_same_day(const WallTime *a, const WallTime *b);

#endif
