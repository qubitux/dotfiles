#ifndef WAYBAR_LUNAR_H
#define WAYBAR_LUNAR_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef enum {
    DATE_KIND_LUNAR = 0,
    DATE_KIND_TERM = 1,
    DATE_KIND_HOLIDAY = 2,
} DateKind;

typedef struct {
    int year;
    int month;
    int day;
    bool is_leap;
} LunarDate;

typedef struct {
    LunarDate lunar;
    DateKind kind;
    char sub_label[32];
    char lunar_full[64];
    char subtitle[160];
} DateDesc;

/* Standard 1900-2100 compressed Chinese lunar calendar table (201 years, 804 bytes).
 * Bits 0..3:  leap month (1..12, 0 if none)
 * Bit  16:    leap month length (1 = 30 days, 0 = 29 days)
 * Bits 15..4: regular month m (1..12) length via (0x8000 >> (m - 1))
 */
static const uint32_t LUNAR_INFO[201] = {
    0x04bd8, 0x04ae0, 0x0a570, 0x054d5, 0x0d260, 0x0d950, 0x16554, 0x056a0, 0x09ad0, 0x055d2, /* 1900-1909 */
    0x04ae0, 0x0a5b6, 0x0a4d0, 0x0d250, 0x1d255, 0x0b540, 0x0d6a0, 0x0ada2, 0x095b0, 0x14977, /* 1910-1919 */
    0x04970, 0x0a4b0, 0x0b4b5, 0x06a50, 0x06d40, 0x1ab54, 0x02b60, 0x09570, 0x052f2, 0x04970, /* 1920-1929 */
    0x06566, 0x0d4a0, 0x0ea50, 0x06e95, 0x05ad0, 0x02b60, 0x186e3, 0x092e0, 0x1c8d7, 0x0c950, /* 1930-1939 */
    0x0d4a0, 0x1d8a6, 0x0b550, 0x056a0, 0x1a5b4, 0x025d0, 0x092d0, 0x0d2b2, 0x0a950, 0x0b557, /* 1940-1949 */
    0x06ca0, 0x0b550, 0x15355, 0x04da0, 0x0a5b0, 0x14573, 0x052b0, 0x0a9a8, 0x0e950, 0x06aa0, /* 1950-1959 */
    0x0aea6, 0x0ab50, 0x04b60, 0x0aae4, 0x0a570, 0x05260, 0x0f263, 0x0d950, 0x05b57, 0x056a0, /* 1960-1969 */
    0x096d0, 0x04dd5, 0x04ad0, 0x0a4d0, 0x0d4d4, 0x0d250, 0x0d558, 0x0b540, 0x0b6a0, 0x195a6, /* 1970-1979 */
    0x095b0, 0x049b0, 0x0a974, 0x0a4b0, 0x0b27a, 0x06a50, 0x06d40, 0x0af46, 0x0ab60, 0x09570, /* 1980-1989 */
    0x04af5, 0x04970, 0x064b0, 0x074a3, 0x0ea50, 0x06b58, 0x055c0, 0x0ab60, 0x096d5, 0x092e0, /* 1990-1999 */
    0x0c960, 0x0d954, 0x0d4a0, 0x0da50, 0x07552, 0x056a0, 0x0abb7, 0x025d0, 0x092d0, 0x0cab5, /* 2000-2009 */
    0x0a950, 0x0b4a0, 0x0baa4, 0x0ad50, 0x055d9, 0x04ba0, 0x0a5b0, 0x15176, 0x052b0, 0x0a930, /* 2010-2019 */
    0x07954, 0x06aa0, 0x0ad50, 0x05b52, 0x04b60, 0x0a6e6, 0x0a4e0, 0x0d260, 0x0ea65, 0x0d530, /* 2020-2029 */
    0x05aa0, 0x076a3, 0x096d0, 0x04afb, 0x04ad0, 0x0a4d0, 0x1d0b6, 0x0d250, 0x0d520, 0x0dd45, /* 2030-2039 */
    0x0b5a0, 0x056d0, 0x055b2, 0x049b0, 0x0a577, 0x0a4b0, 0x0aa50, 0x1b255, 0x06d20, 0x0ada0, /* 2040-2049 */
    0x14b63, 0x09370, 0x049f8, 0x04970, 0x064b0, 0x168a6, 0x0ea50, 0x06b20, 0x1a6c4, 0x0aae0, /* 2050-2059 */
    0x0a2e0, 0x0d2e3, 0x0c960, 0x0d557, 0x0d4a0, 0x0da50, 0x05d55, 0x056a0, 0x0a6d0, 0x055d4, /* 2060-2069 */
    0x052d0, 0x0a9b8, 0x0a950, 0x0b4a0, 0x0b6a6, 0x0ad50, 0x055a0, 0x0aba4, 0x0a5b0, 0x052b0, /* 2070-2079 */
    0x0b273, 0x06930, 0x07337, 0x06aa0, 0x0ad50, 0x14b55, 0x04b60, 0x0a570, 0x054e4, 0x0d160, /* 2080-2089 */
    0x0e968, 0x0d520, 0x0daa0, 0x16aa6, 0x056d0, 0x04ae0, 0x0a9d4, 0x0a2d0, 0x0d150, 0x0f252, /* 2090-2099 */
    0x0d520                                                                                  /* 2100 */
};

static const int SOLAR_TERM_MINUTES[24] = {
    0,      21208,  42467,  63836,  85337,  107014,
    128867, 150921, 173149, 195551, 218072, 240693,
    263343, 285989, 308563, 331033, 353350, 375494,
    397447, 419210, 440795, 462224, 483532, 504758,
};

static const char *const SOLAR_TERM_NAMES[24] = {
    "小寒", "大寒", "立春", "雨水", "惊蛰", "春分",
    "清明", "谷雨", "立夏", "小满", "芒种", "夏至",
    "小暑", "大暑", "立秋", "处暑", "白露", "秋分",
    "寒露", "霜降", "立冬", "小雪", "大雪", "冬至",
};

static const char *const HEAVENLY_STEMS[10] = {
    "甲", "乙", "丙", "丁", "戊", "己", "庚", "辛", "壬", "癸"
};

static const char *const EARTHLY_BRANCHES[12] = {
    "子", "丑", "寅", "卯", "辰", "巳", "午", "未", "申", "酉", "戌", "亥"
};

static const char *const ZODIAC_ANIMALS[12] = {
    "鼠", "牛", "虎", "兔", "龙", "蛇", "马", "羊", "猴", "鸡", "狗", "猪"
};

static const char *const LUNAR_MONTH_NAMES[13] = {
    "", "正月", "二月", "三月", "四月", "五月", "六月",
    "七月", "八月", "九月", "十月", "冬月", "腊月"
};

static const char *const LUNAR_DAY_NAMES[31] = {
    "",
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"
};

static inline long gregorian_to_jdn(int y, int m, int d) {
    int a = (14 - m) / 12;
    int yy = y + 4800 - a;
    int mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365L * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}

static inline void jdn_to_gregorian(long jdn, int *y, int *m, int *d) {
    long a = jdn + 32044;
    long b = (4 * a + 3) / 146097;
    long c = a - (146097 * b) / 4;
    long dd = (4 * c + 3) / 1461;
    long e = c - (1461 * dd) / 4;
    long mm = (5 * e + 2) / 153;
    *d = (int)(e - (153 * mm + 2) / 5 + 1);
    *m = (int)(mm + 3 - 12 * (mm / 10));
    *y = (int)(100 * b + dd - 4800 + (mm / 10));
}

static inline int day_of_week_monday0(int y, int m, int d) {
    /* JDN 0 is Monday, so jdn % 7 == 0 => Monday .. 6 => Sunday */
    long j = gregorian_to_jdn(y, m, d);
    return (int)((j % 7 + 7) % 7);
}

static inline int days_in_gregorian_month(int y, int m) {
    static const int mdays[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) {
        return 29;
    }
    return mdays[m];
}

static inline int lunar_leap_month(int y) {
    return (int)(LUNAR_INFO[y - 1900] & 0xfU);
}

static inline int lunar_leap_days(int y) {
    if (lunar_leap_month(y)) {
        return (LUNAR_INFO[y - 1900] & 0x10000U) ? 30 : 29;
    }
    return 0;
}

static inline int lunar_month_days(int y, int m) {
    return (LUNAR_INFO[y - 1900] & (0x10000U >> m)) ? 30 : 29;
}

static inline int lunar_year_days(int y) {
    int sum = 348;
    for (uint32_t mask = 0x8000U; mask > 0x8U; mask >>= 1) {
        if (LUNAR_INFO[y - 1900] & mask) {
            sum += 1;
        }
    }
    return sum + lunar_leap_days(y);
}

static LunarDate solar_to_lunar(int y, int m, int d) {
    LunarDate res = {y, 1, 1, false};
    if (y < 1900 || y > 2100) {
        return res;
    }
    long offset = gregorian_to_jdn(y, m, d) - gregorian_to_jdn(1900, 1, 31);
    if (offset < 0) {
        return res;
    }

    int ly = 1900;
    for (; ly <= 2100 && offset > 0; ly++) {
        int ydays = lunar_year_days(ly);
        if (offset < ydays) {
            break;
        }
        offset -= ydays;
    }

    int leap = lunar_leap_month(ly);
    bool is_leap = false;
    bool passed_leap = false;
    int lm = 1;
    while (lm <= 12) {
        if (leap > 0 && lm == (leap + 1) && !passed_leap) {
            int ldays = lunar_leap_days(ly);
            passed_leap = true;
            if (offset < ldays) {
                lm = leap;
                is_leap = true;
                break;
            }
            offset -= ldays;
            continue;
        }
        int mdays = lunar_month_days(ly, lm);
        if (offset < mdays) {
            break;
        }
        offset -= mdays;
        lm++;
    }

    res.year = ly;
    res.month = lm;
    res.day = (int)offset + 1;
    res.is_leap = is_leap;
    return res;
}

/* Compute solar term index (0..23) day-of-month in CST (UTC+8).
 * Term 2*k falls in month (k+1), term 2*k+1 also falls in month (k+1).
 */
static int solar_term_day(int year, int term_idx) {
    /* 1900-01-06 02:05:00 UTC in seconds since 1970-01-01 00:00:00 UTC is -2208549300.0 */
    double secs_utc = -2208549300.0
        + 31556925.9747 * (double)(year - 1900)
        + (double)SOLAR_TERM_MINUTES[term_idx] * 60.0;
    /* Convert to CST (UTC+8) day number */
    double secs_cst = secs_utc + 8.0 * 3600.0;
    long days_since_1970 = (long)floor(secs_cst / 86400.0);
    long jdn = gregorian_to_jdn(1970, 1, 1) + days_since_1970;
    int ty, tm, td;
    jdn_to_gregorian(jdn, &ty, &tm, &td);
    return td;
}

static const char *lookup_solar_term(int y, int m, int d) {
    if (y < 1900 || y > 2100 || m < 1 || m > 12) {
        return NULL;
    }
    int idx1 = (m - 1) * 2;
    int idx2 = idx1 + 1;
    if (d == solar_term_day(y, idx1)) {
        return SOLAR_TERM_NAMES[idx1];
    }
    if (d == solar_term_day(y, idx2)) {
        return SOLAR_TERM_NAMES[idx2];
    }
    return NULL;
}

static void describe_gregorian_date(int y, int m, int d, DateDesc *out) {
    memset(out, 0, sizeof(*out));
    out->lunar = solar_to_lunar(y, m, d);

    int ly = out->lunar.year;
    int lm = out->lunar.month;
    int ld = out->lunar.day;
    bool is_leap = out->lunar.is_leap;

    const char *stem = HEAVENLY_STEMS[((ly - 4) % 10 + 10) % 10];
    const char *branch = EARTHLY_BRANCHES[((ly - 4) % 12 + 12) % 12];
    const char *animal = ZODIAC_ANIMALS[((ly - 4) % 12 + 12) % 12];

    char month_str[24];
    snprintf(month_str, sizeof(month_str), "%s%s", is_leap ? "闰" : "", LUNAR_MONTH_NAMES[lm]);
    const char *day_str = (ld >= 1 && ld <= 30) ? LUNAR_DAY_NAMES[ld] : "";

    snprintf(out->lunar_full, sizeof(out->lunar_full), "%s%s年(%s) %s%s",
             stem, branch, animal, month_str, day_str);

    /* Check Chinese New Year's Eve (除夕): tomorrow is lunar 1/1 (non-leap) */
    int ny, nm, nd;
    jdn_to_gregorian(gregorian_to_jdn(y, m, d) + 1, &ny, &nm, &nd);
    LunarDate tom = solar_to_lunar(ny, nm, nd);
    bool is_chuxi = (!tom.is_leap && tom.month == 1 && tom.day == 1);

    const char *term = lookup_solar_term(y, m, d);
    const char *hol_short = NULL;
    const char *hol_full = NULL;

    if (is_chuxi) {
        hol_short = "除夕";
        hol_full = "除夕";
    } else if (!is_leap) {
        if (lm == 1 && ld == 1)       { hol_short = "春节";   hol_full = "春节"; }
        else if (lm == 1 && ld == 15) { hol_short = "元宵";   hol_full = "元宵节"; }
        else if (lm == 2 && ld == 2)  { hol_short = "龙抬头"; hol_full = "龙抬头"; }
        else if (lm == 5 && ld == 5)  { hol_short = "端午";   hol_full = "端午节"; }
        else if (lm == 7 && ld == 7)  { hol_short = "七夕";   hol_full = "七夕节"; }
        else if (lm == 7 && ld == 15) { hol_short = "中元";   hol_full = "中元节"; }
        else if (lm == 8 && ld == 15) { hol_short = "中秋";   hol_full = "中秋节"; }
        else if (lm == 9 && ld == 9)  { hol_short = "重阳";   hol_full = "重阳节"; }
        else if (lm == 12 && ld == 8) { hol_short = "腊八";   hol_full = "腊八节"; }
        else if (lm == 12 && ld == 23){ hol_short = "小年";   hol_full = "小年"; }
    }

    if (!hol_short && term && strcmp(term, "清明") == 0) {
        hol_short = "清明";
        hol_full = "清明节";
    }

    if (!hol_short) {
        if (m == 1 && d == 1)        { hol_short = "元旦"; hol_full = "元旦节"; }
        else if (m == 2 && d == 14)  { hol_short = "情人"; hol_full = "情人节"; }
        else if (m == 3 && d == 8)   { hol_short = "妇女"; hol_full = "国际妇女节"; }
        else if (m == 4 && d == 1)   { hol_short = "愚人"; hol_full = "愚人节"; }
        else if (m == 5 && d == 1)   { hol_short = "劳动"; hol_full = "国际劳动节"; }
        else if (m == 5 && d == 4)   { hol_short = "青年"; hol_full = "五四青年节"; }
        else if (m == 6 && d == 1)   { hol_short = "儿童"; hol_full = "国际儿童节"; }
        else if (m == 9 && d == 10)  { hol_short = "教师"; hol_full = "教师节"; }
        else if (m == 10 && d == 1)  { hol_short = "国庆"; hol_full = "国庆节"; }
        else if (m == 12 && d == 24) { hol_short = "平安"; hol_full = "平安夜"; }
        else if (m == 12 && d == 25) { hol_short = "圣诞"; hol_full = "圣诞节"; }
    }

    if (hol_short) {
        out->kind = DATE_KIND_HOLIDAY;
        snprintf(out->sub_label, sizeof(out->sub_label), "%s", hol_short);
    } else if (term) {
        out->kind = DATE_KIND_TERM;
        snprintf(out->sub_label, sizeof(out->sub_label), "%s", term);
    } else {
        out->kind = DATE_KIND_LUNAR;
        snprintf(out->sub_label, sizeof(out->sub_label), "%s", ld == 1 ? month_str : day_str);
    }

    if (hol_full && term && strcmp(term, hol_short) != 0) {
        snprintf(out->subtitle, sizeof(out->subtitle), "%d年%d月%d日 · %s · %s / %s",
                 y, m, d, out->lunar_full, hol_full, term);
    } else if (hol_full) {
        snprintf(out->subtitle, sizeof(out->subtitle), "%d年%d月%d日 · %s · %s",
                 y, m, d, out->lunar_full, hol_full);
    } else if (term) {
        snprintf(out->subtitle, sizeof(out->subtitle), "%d年%d月%d日 · %s · %s",
                 y, m, d, out->lunar_full, term);
    } else {
        snprintf(out->subtitle, sizeof(out->subtitle), "%d年%d月%d日 · %s",
                 y, m, d, out->lunar_full);
    }
}

#endif /* WAYBAR_LUNAR_H */
