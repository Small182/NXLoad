#include "platform/wall_clock.h"

#include <switch.h>

bool wall_clock(time_t when, WallTime *out) {
    if (when <= 0) return false;
    TimeCalendarTime calendar;
    if (R_FAILED(timeToCalendarTimeWithMyRule((u64)when, &calendar, NULL))) return false;
    *out = (WallTime){calendar.year, calendar.month, calendar.day, calendar.hour, calendar.minute};
    return true;
}

bool wall_same_day(const WallTime *a, const WallTime *b) {
    return a->year == b->year && a->month == b->month && a->day == b->day;
}
