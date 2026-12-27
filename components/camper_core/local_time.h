// local_time.h - converts UTC to local date and time, with summer time.
//
// Used by: both nodes. Done here instead of with the C library so that the screen,
// the I/O node and the tests give the same result. All supported zones follow the
// EU rule, except Turkey, which has no summer time.
#pragma once

#include <cstdint>

namespace camper {

struct TimeZone {
  const char *name;
  int16_t offset_min;  // standard time minus UTC, in minutes
  bool eu_summer_time;
};

/// Index = value of SettingId::TIME_ZONE. Append only, the index is saved.
inline constexpr TimeZone TIME_ZONES[] = {
    {"UK, Ireland, Portugal", 0, true},
    {"Central Europe", 60, true},
    {"Eastern Europe", 120, true},
    {"Turkey", 180, false},
    {"UTC", 0, false},
};
inline constexpr int TIME_ZONE_COUNT = sizeof(TIME_ZONES) / sizeof(TIME_ZONES[0]);

struct DateTime {
  int year;     // for example 2026
  int month;    // 1-12
  int day;      // 1-31
  int hour;     // 0-23
  int minute;   // 0-59
  int second;   // 0-59
  int weekday;  // 0 = Sunday
};

/// Clocks that lost power start near 1970 or 2000. Anything before 2026 is not a
/// real time for this device, so history must not be recorded with it.
inline constexpr int64_t EARLIEST_VALID_TIME = 1767225600;  // 2026-01-01 00:00 UTC
inline bool time_valid(int64_t epoch) { return epoch >= EARLIEST_VALID_TIME && epoch < 4102444800; }

/// Days since 1970-01-01 of a calendar date (algorithm by Howard Hinnant).
constexpr int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

/// Split seconds since 1970 into date and time, without any time zone.
constexpr DateTime civil_from_epoch(int64_t epoch) {
  int64_t days = epoch / 86400;
  int64_t rest = epoch % 86400;
  if (rest < 0) {
    rest += 86400;
    days--;
  }
  const int64_t z = days + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const int64_t doe = z - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  const int month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  return {static_cast<int>(yoe + era * 400 + (month <= 2)), month, static_cast<int>(doy - (153 * mp + 2) / 5 + 1),
          static_cast<int>(rest / 3600), static_cast<int>(rest / 60 % 60), static_cast<int>(rest % 60),
          static_cast<int>(((days + 4) % 7 + 7) % 7)};  // 1970-01-01 was a Thursday (4)
}

/// UTC time at which EU clocks change: 01:00 UTC on the last Sunday of the month.
constexpr int64_t eu_clock_change(int year, int month) {
  const int64_t last_day = days_from_civil(year, month, 31);  // March and October have 31 days
  const int64_t weekday = (last_day + 4) % 7;
  return (last_day - weekday) * 86400 + 3600;
}

/// Seconds to add to UTC for local time. An unknown zone counts as UTC.
constexpr int32_t utc_offset(int64_t epoch, int zone) {
  if (zone < 0 || zone >= TIME_ZONE_COUNT) return 0;
  int32_t offset = TIME_ZONES[zone].offset_min * 60;
  if (TIME_ZONES[zone].eu_summer_time) {
    const int year = civil_from_epoch(epoch).year;
    if (epoch >= eu_clock_change(year, 3) && epoch < eu_clock_change(year, 10)) offset += 3600;
  }
  return offset;
}

/// Local date and time for a UTC time.
constexpr DateTime local_time(int64_t epoch, int zone) { return civil_from_epoch(epoch + utc_offset(epoch, zone)); }

/// UTC time for a local date and time typed by the user. In the hour that exists
/// twice in autumn, standard time is used.
constexpr int64_t epoch_from_local(const DateTime &t, int zone) {
  const int64_t as_utc =
      days_from_civil(t.year, t.month, t.day) * 86400 + t.hour * 3600 + t.minute * 60 + t.second;
  const int32_t standard = zone >= 0 && zone < TIME_ZONE_COUNT ? TIME_ZONES[zone].offset_min * 60 : 0;
  const int64_t guess = as_utc - standard;
  // Try summer time first; it is right only if that moment really is in summer time.
  const int64_t summer = guess - 3600;
  return utc_offset(summer, zone) == standard + 3600 && utc_offset(guess, zone) != standard ? summer : guess;
}

}  // namespace camper
