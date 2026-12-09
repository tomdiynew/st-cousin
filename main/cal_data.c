/* See cal_data.h */
#include "cal_data.h"

#include <math.h>
#include <stddef.h>

#include "lunar_data.h"

/* ------------------------------------------------------------------ Gregorian ----------------------------- */

static bool leap_year(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int cal_days_in_month(int y, int m)
{
    static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && leap_year(y) ? 29 : n[m - 1];
}

long cal_day_number(int y, int m, int d)  // Howard Hinnant's days_from_civil
{
    y -= m <= 2;
    const long     era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}

void cal_from_day_number(long z, int* y, int* m, int* d)
{
    z += 719468;
    const long     era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp  = (5 * doy + 2) / 153;
    *d                 = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m                 = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y                 = (int)(yoe + era * 400 + (*m <= 2));
}

int cal_weekday(int y, int m, int d)
{
    const long n = cal_day_number(y, m, d);  // 1970-01-01 was a Thursday (3)
    return (int)(((n % 7) + 7 + 3) % 7);
}

int cal_iso_week(int y, int m, int d)
{
    const long n        = cal_day_number(y, m, d);
    const long thursday = n - cal_weekday(y, m, d) + 3;  // the week belongs to the year of its Thursday
    int        ty, tm, td;
    cal_from_day_number(thursday, &ty, &tm, &td);
    return (int)((thursday - cal_day_number(ty, 1, 1)) / 7 + 1);
}

/* ------------------------------------------------------------------ lunar --------------------------------- */

static int lunar_months(uint32_t w) { return (w >> 13 & 0xF) ? 13 : 12; }

bool lunar_from_solar(int y, int m, int d, lunar_t* out)
{
    const long n = cal_day_number(y, m, d);
    int        ly = y;
    for (int k = 0; k < 2; k++, ly--) {  // this lunar year, or the one that began last Gregorian year
        if (ly < LUNAR_FIRST || ly > LUNAR_LAST) {
            return false;
        }
        const uint32_t w     = lunar_years[ly - LUNAR_FIRST];
        long           day   = n - (cal_day_number(ly, 1, 1) + (long)(w >> 17 & 0x7F));
        if (day < 0) {
            continue;
        }
        const int leap = (int)(w >> 13 & 0xF);
        for (int i = 0; i < lunar_months(w); i++) {
            const int len = (w >> i & 1) ? 30 : 29;
            if (day < len) {
                out->year  = ly;
                out->day   = (int)day + 1;
                out->leap  = leap && i == leap;
                out->month = leap && i >= leap ? i : i + 1;
                return true;
            }
            day -= len;
        }
        return false;  // past this lunar year: cannot happen for k = 0 if the table is complete
    }
    return false;
}

const char* lunar_animal(int ly)
{
    static const char* const a[] = {"Rat", "Ox", "Tiger", "Rabbit", "Dragon", "Snake",
                                    "Horse", "Goat", "Monkey", "Rooster", "Dog", "Pig"};
    return a[((ly - 4) % 12 + 12) % 12];
}

/* ------------------------------------------------------------------ solar terms --------------------------- */

/* Apparent ecliptic longitude of the Sun in degrees (Meeus, ch. 25, low precision: ~0.01 degree) */
static double sun_longitude(double jd)
{
    const double T  = (jd - 2451545.0) / 36525.0;
    const double r  = M_PI / 180.0;
    const double L0 = 280.46646 + 36000.76983 * T + 0.0003032 * T * T;
    const double M  = (357.52911 + 35999.05029 * T - 0.0001537 * T * T) * r;
    const double C  = (1.914602 - 0.004817 * T - 0.000014 * T * T) * sin(M) + (0.019993 - 0.000101 * T) * sin(2 * M) +
                     0.000289 * sin(3 * M);
    const double om = (125.04 - 1934.136 * T) * r;
    double       l  = fmod(L0 + C - 0.00569 - 0.00478 * sin(om), 360.0);
    return l < 0 ? l + 360.0 : l;
}

/* Julian day at 00:00 China time (UTC+8) of a date */
static double jd_cst(long day_number) { return 2440587.5 + (double)day_number - 8.0 / 24.0; }

int solar_term(int y, int m, int d, int* days_ago)
{
    const long n = cal_day_number(y, m, d);
    for (int back = 0; back < 20; back++) {
        const int a = (int)(sun_longitude(jd_cst(n - back)) / 15.0);
        const int b = (int)(sun_longitude(jd_cst(n - back + 1)) / 15.0);
        if (a != b) {  // a term began during that day
            if (days_ago) {
                *days_ago = back;
            }
            return b % 24;
        }
    }
    if (days_ago) {
        *days_ago = -1;
    }
    return (int)(sun_longitude(jd_cst(n)) / 15.0) % 24;
}

const char* solar_term_name(int i)
{
    static const char* const t[24] = {
        "Spring Equinox", "Clear and Bright", "Grain Rain",   "Start of Summer", "Grain Buds",      "Grain in Ear",
        "Summer Solstice", "Minor Heat",      "Major Heat",   "Start of Autumn", "End of Heat",     "White Dew",
        "Autumn Equinox", "Cold Dew",         "Frost",        "Start of Winter", "Minor Snow",      "Major Snow",
        "Winter Solstice", "Minor Cold",      "Major Cold",   "Start of Spring", "Rain Water",      "Insects Awaken"};
    return t[((i % 24) + 24) % 24];
}

/* ------------------------------------------------------------------ holidays ------------------------------ */

static long easter(int y)  // anonymous Gregorian algorithm
{
    const int a = y % 19, b = y / 100, c = y % 100, d = b / 4, e = b % 4, f = (b + 8) / 25, g = (b - f + 1) / 3;
    const int h = (19 * a + b - d - g + 15) % 30, i = c / 4, k = c % 4, l = (32 + 2 * e + 2 * i - h - k) % 7;
    const int m = (a + 11 * h + 22 * l) / 451, month = (h + l - 7 * m + 114) / 31, day = (h + l - 7 * m + 114) % 31 + 1;
    return cal_day_number(y, month, day);
}

/* One rule: F = fixed m/d, E = Easter + d days, N = the n-th weekday wd (0 = Monday) of month m, n = -1 the last */
typedef struct {
    char          kind;
    signed char   m, d, wd;
    short         from;  // first year it applies (0 = always)
    const char*   name;
} hol_rule_t;

#define F(m, d, name)       {'F', m, d, 0, 0, name}
#define E(d, name)          {'E', 0, d, 0, 0, name}
#define N(m, n, wd, name)   {'N', m, n, wd, 0, name}
#define END                 {0, 0, 0, 0, 0, NULL}

static const hol_rule_t R_IT[] = {
    F(1, 1, "New Year's Day"), F(1, 6, "Epiphany"), E(0, "Easter"), E(1, "Easter Monday"),
    F(4, 25, "Liberation Day"), F(5, 1, "Labour Day"), F(6, 2, "Republic Day"), F(8, 15, "Ferragosto"),
    {'F', 10, 4, 0, 2026, "St Francis Day"}, F(11, 1, "All Saints' Day"), F(12, 8, "Immaculate Conception"),
    F(12, 25, "Christmas"), F(12, 26, "St Stephen's Day"), END};
static const hol_rule_t R_PT[] = {
    F(1, 1, "New Year's Day"), E(-47, "Carnival"), E(-2, "Good Friday"), E(0, "Easter"), F(4, 25, "Freedom Day"),
    F(5, 1, "Labour Day"), E(60, "Corpus Christi"), F(6, 10, "Portugal Day"), F(8, 15, "Assumption"),
    F(10, 5, "Republic Day"), F(11, 1, "All Saints' Day"), F(12, 1, "Independence Day"),
    F(12, 8, "Immaculate Conception"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_ES[] = {
    F(1, 1, "New Year's Day"), F(1, 6, "Epiphany"), E(-2, "Good Friday"), E(0, "Easter"), F(5, 1, "Labour Day"),
    F(8, 15, "Assumption"), F(10, 12, "National Day"), F(11, 1, "All Saints' Day"), F(12, 6, "Constitution Day"),
    F(12, 8, "Immaculate Conception"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_FR[] = {
    F(1, 1, "New Year's Day"), E(0, "Easter"), E(1, "Easter Monday"), F(5, 1, "Labour Day"), F(5, 8, "Victory Day"),
    E(39, "Ascension"), E(50, "Whit Monday"), F(7, 14, "Bastille Day"), F(8, 15, "Assumption"),
    F(11, 1, "All Saints' Day"), F(11, 11, "Armistice Day"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_DE[] = {
    F(1, 1, "New Year's Day"), E(-2, "Good Friday"), E(0, "Easter"), E(1, "Easter Monday"), F(5, 1, "Labour Day"),
    E(39, "Ascension"), E(50, "Whit Monday"), F(10, 3, "Unity Day"), F(12, 25, "Christmas"),
    F(12, 26, "Boxing Day"), END};
static const hol_rule_t R_UK[] = {
    F(1, 1, "New Year's Day"), E(-2, "Good Friday"), E(0, "Easter"), E(1, "Easter Monday"),
    N(5, 1, 0, "Early May holiday"), N(5, -1, 0, "Spring holiday"), N(8, -1, 0, "Summer holiday"),
    F(12, 25, "Christmas"), F(12, 26, "Boxing Day"), END};
static const hol_rule_t R_US[] = {
    F(1, 1, "New Year's Day"), N(1, 3, 0, "MLK Day"), N(2, 3, 0, "Presidents' Day"), E(0, "Easter"),
    N(5, -1, 0, "Memorial Day"), F(6, 19, "Juneteenth"), F(7, 4, "Independence Day"), N(9, 1, 0, "Labor Day"),
    N(10, 2, 0, "Columbus Day"), F(11, 11, "Veterans Day"), N(11, 4, 3, "Thanksgiving"), F(12, 25, "Christmas"), END};
static const hol_rule_t R_NONE[] = {F(12, 25, "Christmas"), END};

static const hol_rule_t* const RULES[CAL_HOL_COUNT] = {R_NONE, R_IT, R_PT, R_ES, R_FR, R_DE, R_UK, R_US};

const char* cal_country_name(int c)
{
    static const char* const n[CAL_HOL_COUNT] = {"None", "Italy", "Portugal", "Spain", "France", "Germany", "UK", "US"};
    return c >= 0 && c < CAL_HOL_COUNT ? n[c] : "?";
}

static bool rule_hits(const hol_rule_t* r, int y, int m, int d, long n)
{
    if (r->from && y < r->from) {
        return false;
    }
    switch (r->kind) {
    case 'F':
        return r->m == m && r->d == d;
    case 'E':
        return n == easter(y) + r->d;
    case 'N': {
        if (r->m != m || cal_weekday(y, m, d) != r->wd) {
            return false;
        }
        return r->d > 0 ? (d - 1) / 7 + 1 == r->d : d + 7 > cal_days_in_month(y, m);
    }
    }
    return false;
}

const char* cal_holiday(int y, int m, int d, int country, bool chinese, bool* is_public)
{
    if (is_public) {
        *is_public = false;
    }
    const long n = cal_day_number(y, m, d);
    for (const hol_rule_t* r = RULES[country >= 0 && country < CAL_HOL_COUNT ? country : 0]; r->name; r++) {
        if (rule_hits(r, y, m, d, n)) {
            if (is_public) {
                *is_public = country != CAL_HOL_NONE;  // with no country, Christmas is only shown
            }
            return r->name;
        }
    }
    if (chinese) {
        lunar_t l;
        if (lunar_from_solar(y, m, d, &l) && !l.leap) {
            if (l.month == 1 && l.day == 1) {
                return "Chinese New Year";
            }
            if (l.month == 1 && l.day == 15) {
                return "Lantern Festival";
            }
            if (l.month == 5 && l.day == 5) {
                return "Dragon Boat";
            }
            if (l.month == 8 && l.day == 15) {
                return "Mid-Autumn";
            }
        }
        int ago;
        if (solar_term(y, m, d, &ago) == 1 && ago == 0) {
            return "Qingming";
        }
    }
    return NULL;
}

const char* cal_next_holiday(int y, int m, int d, int country, bool chinese, int* days)
{
    const long n = cal_day_number(y, m, d);
    for (int k = 0; k < 400; k++) {
        int yy, mm, dd;
        cal_from_day_number(n + k, &yy, &mm, &dd);
        const char* h = cal_holiday(yy, mm, dd, country, chinese, NULL);
        if (h) {
            *days = k;
            return h;
        }
    }
    return NULL;
}
