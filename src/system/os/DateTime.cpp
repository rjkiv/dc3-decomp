#include "os/DateTime.h"
#include "os/Debug.h"
#include "os/System.h"
#include "utl/Locale.h"
#include "utl/LocaleOrdinal.h"
#include "xdk/XAPILIB.h"

void GetDateAndTime(DateTime &out) {
    SYSTEMTIME time;
    GetLocalTime(&time);
    out.mYear = time.wYear - 108;
    out.mMonth = time.wMonth - 1;
    out.mDay = time.wDay;
    out.mHour = time.wHour;
    out.mMin = time.wMinute;
    out.mSec = time.wSecond;
}

void GetSystemDateAndTime(DateTime &out) {
    SYSTEMTIME time;
    GetSystemTime(&time);
    out.mYear = time.wYear - 108;
    out.mMonth = time.wMonth - 1;
    out.mDay = time.wDay;
    out.mHour = time.wHour;
    out.mMin = time.wMinute;
    out.mSec = time.wSecond;
}

void GetTimeZoneBias(long &bias) {
    TIME_ZONE_INFORMATION info;
    bias = 0;
    if (GetTimeZoneInformation(&info) != -1) {
        bias = info.Bias;
    }
}

int DateTimeCmp(const DateTime &a, const DateTime &b) {
    unsigned int ymdA = (a.mYear * 256 + a.mMonth) * 256 + a.mDay;
    unsigned int hmsA = (a.mHour * 256 + a.mMin) * 256 + a.mSec;
    unsigned int ymdB = (b.mYear * 256 + b.mMonth) * 256 + b.mDay;
    unsigned int hmsB = (b.mHour * 256 + b.mMin) * 256 + b.mSec;

    if (ymdA < ymdB) {
        return -1;
    } else if (ymdA == ymdB) {
        if (hmsA < hmsB) {
            return -1;
        } else if (hmsA == hmsB) {
            return 0;
        }
    }
    return 1;
}

#define SECS_PER_MIN 60
#define SECS_PER_HOUR 3600
#define SECS_PER_DAY 86400
// approximate, secs in 32 days
#define SECS_PER_MONTH 2764800
// approximate, secs in 384 days
#define SECS_PER_YEAR 33177600

DateTime::DateTime(unsigned int code) {
    unsigned int u1 = code / SECS_PER_YEAR;
    unsigned int u2 = code - u1 * SECS_PER_YEAR;
    mMonth = u2 / SECS_PER_MONTH;
    mYear = u1 + 100;
    u2 = u2 - mMonth * SECS_PER_MONTH;
    mDay = u2 / SECS_PER_DAY;
    u2 = u2 - mDay * SECS_PER_DAY;
    mHour = u2 / SECS_PER_HOUR;
    u2 = u2 - mHour * SECS_PER_HOUR;
    mMin = u2 / SECS_PER_MIN;
    u2 = u2 - mMin * SECS_PER_MIN;
    mSec = u2;
}

DateTime::DateTime(
    unsigned short year,
    unsigned char month,
    unsigned char day,
    unsigned char hour,
    unsigned char minute,
    unsigned char second
) {
    mYear = year - 1900;
    mMonth = month - 1;
    mDay = day;
    mHour = hour;
    mMin = minute;
    mSec = second;
}

unsigned int DateTime::ToCode() const {
    return (mDay * SECS_PER_DAY) + (mMonth * SECS_PER_MONTH)
        + (mYear - 100) * SECS_PER_YEAR + (mHour * SECS_PER_HOUR) + (mMin * SECS_PER_MIN)
        + mSec;
}

int DateTime::Year() const { return mYear + 1900; }
int DateTime::Month() const { return mMonth + 1; }

bool DateTime::IsLeapYear() const {
    int year = Year();
    return (!(year & 3) && year % 100) || !(year % 400);
}

int DateTime::DayOfYear() const {
    static unsigned short dayOffsetByMonth[] = { 0,   31,  59,  90,  120, 151,
                                                 181, 212, 243, 273, 304, 334 };
    int add = mMonth > 1 && IsLeapYear();
    return dayOffsetByMonth[mMonth] + mDay + add;
}

int DateTime::DayOfWeek() const {
    int year = Year() - 1;
    int day = DayOfYear();
    return (day + (year * 365 - year / 100 + (year / 4) + year / 400) % 7) % 7;
}

unsigned int DateTime::DiffSeconds(DateTime &dt) { return ToSeconds() - dt.ToSeconds(); }

void DateTime::FromFileTime(const FILETIME &ft) {
    SYSTEMTIME st;
    FileTimeToSystemTime(&ft, &st);
    mYear = st.wYear - 108;
    mMonth = st.wMonth - 1;
    mDay = st.wDay;
    mHour = st.wHour;
    mMin = st.wMinute;
    mSec = st.wSecond;
}

namespace {
    Symbol MonthToken(int month) {
        MILO_ASSERT_RANGE_EQ(month, 0, 11, 0x1A1);
        static Symbol month_symbols[12] = {
            "month_january",   "month_february", "month_march",    "month_april",
            "month_may",       "month_june",     "month_july",     "month_august",
            "month_september", "month_october",  "month_november", "month_december"
        };
        return month_symbols[month];
    }
}

void DateTime::Format(class String &str) const {
    char buf[256];

    if (SearchReplace(str.c_str(), "%d", MakeString("%02d", mDay), buf)) {
        str = buf;
    }
    static Symbol fre("fre");
    static Symbol ita("ita");
    static Symbol esl("esl");
    Symbol lang = SystemLanguage();
    if (lang == fre || lang == ita || lang == esl) {
        if (SearchReplace(str.c_str(), "%e", MakeString("%d", mDay), buf)) {
            str = buf;
        }
    } else {
        if (SearchReplace(
                str.c_str(),
                "%e",
                LocalizeOrdinal(
                    mDay, LocaleGenderMasculine, LocaleSingular, false, gNullStr, TheLocale
                ),
                buf
            )) {
            str = buf;
        }
    }

    if (SearchReplace(str.c_str(), "%m", MakeString("%02d", mMonth + 1), buf)) {
        str = buf;
    }
    if (strstr(str.c_str(), "%M")) {
        if (SearchReplace(
                str.c_str(), "%M", Localize(MonthToken(mMonth), nullptr, TheLocale), buf
            )) {
            str = buf;
        }
    }

    if (SearchReplace(str.c_str(), "%Y", MakeString("%04d", mYear + 1900), buf)) {
        str = buf;
    }
    if (SearchReplace(str.c_str(), "%H", MakeString("%02d", mHour), buf)) {
        str = buf;
    }
    if (SearchReplace(str.c_str(), "%i", MakeString("%02d", mMin), buf)) {
        str = buf;
    }
    if (SearchReplace(str.c_str(), "%s", MakeString("%02d", mSec), buf)) {
        str = buf;
    }
}

DateFormat DateTime::GetDateFormatting() {
    static Symbol aus("aus");
    static Symbol aut("aut");
    static Symbol bel("bel");
    static Symbol bra("bra");
    static Symbol can("can");
    static Symbol chi("chi");
    static Symbol chn("chn");
    static Symbol col("col");
    static Symbol cze("cze");
    static Symbol den("den");
    static Symbol esp("esp");
    static Symbol fin("fin");
    static Symbol fra("fra");
    static Symbol gbr("gbr");
    static Symbol ger("ger");
    static Symbol gre("gre");
    static Symbol hkg("hkg");
    static Symbol hun("hun");
    static Symbol ind("ind");
    static Symbol irl("irl");
    static Symbol ita("ita");
    static Symbol jpn("jpn");
    static Symbol kor("kor");
    static Symbol mex("mex");
    static Symbol ned("ned");
    static Symbol nor("nor");
    static Symbol nzl("nzl");
    static Symbol pol("pol");
    static Symbol por("por");
    static Symbol rsa("rsa");
    static Symbol rus("rus");
    static Symbol sin("sin");
    static Symbol svk("svk");
    static Symbol swe("swe");
    static Symbol sui("sui");
    static Symbol tpe("tpe");
    static Symbol usa("usa");
    Symbol locale = SystemLocale();
    Symbol lang = SystemLanguage();
    if (locale == usa || locale == can)
        return kMDY;
    else if (locale == swe)
        return kYMD;
    else if (locale == chn || locale == hkg || locale == jpn || locale == kor
             || locale == sin || locale == tpe)
        return kISO;
    else
        return kDMY;
}

BinStream &operator<<(BinStream &bs, const DateTime &dt) {
    bs << dt.mSec << dt.mMin << dt.mHour << dt.mDay << dt.mMonth << dt.mYear;
    return bs;
}

BinStream &operator>>(BinStream &bs, DateTime &dt) {
    bs >> dt.mSec >> dt.mMin >> dt.mHour >> dt.mDay >> dt.mMonth >> dt.mYear;
    return bs;
}

void DateTime::ToDateString(String &str) const {
    switch (GetDateFormatting()) {
    case kMDY:
        str += MakeString("%02d/%02d/%02d", Month(), mDay, Year() % 100);
        break;
    case kDMY:
        str += MakeString("%02d/%02d/%02d", mDay, Month(), Year() % 100);
        break;
    case kYMD:
        str += MakeString("%02d/%02d/%02d", Year() % 100, Month(), mDay);
        break;
    case kISO:
        str += MakeString("%04d/%02d/%02d", Year(), Month(), mDay);
        break;
    default:
        break;
    }
}

void DateTime::ToString(String &str) const {
    ToDateString(str);
    str += MakeString(" %02d:%02d:%02d", mHour, mMin, mSec);
}

void DateTimeInit() {}

unsigned int DateTime::ToSeconds() {
    int month = (mMonth + 10) % 12;
    int year = mYear - month / 10;
    int day = (month * 306 + 5) / 10 + mDay;
    day += year / 400;
    day += year * 365;
    day -= year / 100;
    day += year / 4;
    return ((day * 24 + mHour - 24) * 60 + mMin) * 60 + mSec;
}

int DateTime::ToDayNumber() {
    int month = (mMonth + 10) % 12;
    int year = mYear - month / 10;
    int day = (month * 306 + 5) / 10 + mDay;
    day += year / 400;
    day += year * 365;
    day -= year / 100;
    day += year / 4;
    return day - 1;
}

void DateTime::FromDayNumber(int day) {
    int y = (day * 10000 + 14780) / 3652425;
    int i1 = day - (365 * y + y / 4 - y / 100 + y / 400);
    if (i1 < 0) {
        --y;
        i1 = day - (365 * y + y / 4 - y / 100 + y / 400);
    }
    int i2 = (i1 * 100 + 52) / 3060;
    int i3 = i2 + 2;
    mMonth = i3 % 12;
    mYear = y + i3 / 12;
    mDay = i1 - (i2 * 306 + 5) / 10 + 1;
}

void DateTime::FromUtcToLocal() {
    long bias;
    GetTimeZoneBias(bias);
    int off = bias * 60;
    int &offRef = off;
    unsigned int secs = ToSeconds() - offRef;
    int days = secs / SECS_PER_DAY;
    unsigned int daySecs = secs - days * SECS_PER_DAY;
    mHour = daySecs / SECS_PER_HOUR;
    daySecs -= mHour * SECS_PER_HOUR;
    mMin = daySecs / SECS_PER_MIN;
    daySecs -= mMin * SECS_PER_MIN;
    mSec = daySecs;
    FromDayNumber(days);
}

void DateTime::ParseDate(const char *str) {
    char year_str[5];
    char month_str[3];
    char day_str[3];
    char hr_str[3];
    char min_str[3];
    char sec_str[3];
    mSec = 0;
    mMin = 0;
    mHour = 0;
    int len = strlen(str);
    strncpy(year_str, str, 4);
    year_str[4] = 0;
    mYear = atoi(year_str) - 108;
    strncpy(month_str, str + 5, 2);
    month_str[2] = 0;
    mMonth = atoi(month_str) - 1;
    if (mMonth > 11) {
        MILO_NOTIFY("month %i out of range in %s", mMonth, str);
        mMonth = 0;
    }
    strncpy(day_str, str + 8, 2);
    day_str[2] = 0;
    mDay = atoi(day_str);
    if (mDay < 1 || mDay > 31) {
        MILO_NOTIFY("day %i out of range in %s", mDay, str);
        mDay = 1;
    }
    if (len == 10) {
        MILO_NOTIFY("Old format YYYY-MM-DD.\n");
    } else {
        strncpy(hr_str, str + 11, 2);
        hr_str[2] = 0;
        mHour = atoi(hr_str);
        strncpy(min_str, str + 14, 2);
        min_str[2] = 0;
        mMin = atoi(min_str);
        strncpy(sec_str, str + 17, 2);
        sec_str[2] = 0;
        mSec = atoi(sec_str);
    }
}