/* See clock.h */
#include "clock.h"

#include "cal_data.h"
#include "cal_net.h"
#include "settings.h"

bool clock_local(local_t* t)
{
    time_t utc;
    if (!cal_time_now(&utc)) {
        return false;
    }
    const long local = (long)utc + g_set.tz_off;
    t->day           = local >= 0 ? local / 86400 : (local - 86399) / 86400;
    const long sec   = local - t->day * 86400;
    t->hh            = (int)(sec / 3600);
    t->mi            = (int)(sec / 60 % 60);
    t->ss            = (int)(sec % 60);
    cal_from_day_number(t->day, &t->y, &t->m, &t->d);
    t->wd = cal_weekday(t->y, t->m, t->d);
    return true;
}
