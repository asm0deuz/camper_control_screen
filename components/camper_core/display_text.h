// display_text.h - turns values into the texts and graph axes the pages show.
//
// Used by: the pages. Kept out of the page code so that it can be unit tested.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>

#include "history.h"
#include "local_time.h"
#include "probe.h"
#include "settings.h"

namespace camper {

/// Text for the state code of a Victron device, or from 1000 up of a battery (roypow.h). An unknown code is shown as a number.
inline std::string state_text(int code) {
  switch (code) {
    case 0: return "Off";
    case 1: return "Low power";
    case 2: return "Fault";
    case 3: return "Bulk";
    case 4: return "Absorption";
    case 5: return "Float";
    case 6: return "Storage";
    case 7: return "Equalize";
    case 9: return "Inverting";
    case 11: return "Power supply";
    case 245: return "Starting";
    case 246: return "Absorption";
    case 247: return "Equalize";
    case 252: return "External";
    case 1000: return "Resting";
    case 1001: return "Charging";
    case 1002: return "In use";
    case 1003: return "Output off";
    case 1004: return "Warning";
    default: return "State " + std::to_string(code);
  }
}

/// A number with fixed decimals and without a "-0".
inline std::string number_text(double value, int decimals) {
  const double scale = std::pow(10.0, decimals);
  value = std::round(value * scale) / scale + 0.0;
  char text[32];
  snprintf(text, sizeof(text), "%.*f", decimals, value);
  return text;
}

/// Value of a reading, for example "12.84 V". A value that cannot be trusted is never
/// shown: "--" stands for no or old data, "Fault" for a broken probe.
inline std::string value_text(const Reading &r, Quantity q) {
  if (r.status == Status::FAULT) return "Fault";
  if (r.status != Status::OK) return "--";
  if (q == Quantity::CONTACT) return r.value >= 0.5 ? "Yes" : "No";
  if (q == Quantity::STATE) return state_text(static_cast<int>(r.value));
  const std::string unit = unit_of(q);
  return number_text(r.value, decimals_of(q)) + (unit.empty() || q == Quantity::LATITUDE || q == Quantity::LONGITUDE ? "" : " ") + unit;
}

/// Age such as "5 s", "12 min" or "3 h".
inline std::string age_text(uint32_t age_ms) {
  if (age_ms == UINT32_MAX) return "never";
  const uint32_t s = age_ms / 1000;
  if (s < 90) return std::to_string(s) + " s";
  if (s < 90 * 60) return std::to_string(s / 60) + " min";
  return std::to_string(s / 3600) + " h";
}

/// Why a value is missing, or its age if there is one.
inline std::string status_text(const Reading &r) {
  switch (r.status) {
    case Status::OK: return age_text(r.age_ms) + " ago";
    case Status::NO_DATA: return "No data";
    case Status::STALE: return "Lost " + age_text(r.age_ms) + " ago";
    case Status::FAULT: return "Check wiring";
    default: return "Off";
  }
}

/// "14:05", or "--:--" while the time is unknown.
inline std::string clock_text(int64_t epoch, int zone) {
  if (!time_valid(epoch)) return "--:--";
  const DateTime t = local_time(epoch, zone);
  char text[16];
  snprintf(text, sizeof(text), "%02d:%02d", t.hour, t.minute);
  return text;
}

/// "Sun 27/12/2026", or empty while the time is unknown.
inline std::string date_text(int64_t epoch, int zone) {
  if (!time_valid(epoch)) return "";
  static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const DateTime t = local_time(epoch, zone);
  char text[48];
  snprintf(text, sizeof(text), "%s %02d/%02d/%04d", DAYS[t.weekday], t.day, t.month, t.year);
  return text;
}

/// Value of a setting as the menu shows it.
inline std::string setting_text(SettingId id, int32_t value) {
  const SettingInfo &info = setting_info(id);
  char text[32];
  switch (info.format) {
    case SettingFormat::ON_OFF: return value ? "On" : "Off";
    case SettingFormat::CLOCK_TIME:
      snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(value / 60), static_cast<int>(value % 60));
      return text;
    case SettingFormat::MILLIVOLT: return number_text(value / 1000.0, 1) + " V";
    case SettingFormat::TIME_ZONE:
      return value >= 0 && value < TIME_ZONE_COUNT ? TIME_ZONES[value].name : "?";
    default:
      return std::to_string(value) + (info.unit[0] ? std::string(" ") + info.unit : "");
  }
}

/// Vertical axis of a graph: from min to max in equal steps of a round number.
struct Axis {
  double min = 0, max = 1, step = 1;
  int decimals = 0;                 // needed to write the step
  int steps() const { return static_cast<int>(std::lround((max - min) / step)); }
};

/// Choose an axis with 2 to 5 steps that holds all points. from_zero: for amounts,
/// where a cut-off axis would exaggerate differences. scale: see history_scale().
inline Axis graph_axis(std::span<const Point> points, float scale, bool from_zero) {
  double low = INFINITY, high = -INFINITY;
  for (const Point &p : points) {
    if (p.avg == GAP) continue;
    low = std::min(low, static_cast<double>(p.min) * scale);
    high = std::max(high, static_cast<double>(p.max) * scale);
  }
  if (low > high) return {};  // only gaps
  if (from_zero) {
    low = std::min(low, 0.0);
    high = std::max(high, 0.0);
  }
  // A flat line still needs some height. Ten storage steps keep noise looking small.
  const double least = 10.0 * scale;
  if (high - low < least) {
    if (from_zero) {
      high = low + least;
    } else {
      const double middle = (low + high) / 2;
      low = middle - least / 2;
      high = middle + least / 2;
    }
  }
  const double rough = (high - low) / 4;
  const double power = std::pow(10.0, std::floor(std::log10(rough)));
  double step = 10 * power;
  for (const double nice : {1.0, 2.0, 5.0}) {
    if (nice * power >= rough * 0.999) {
      step = nice * power;
      break;
    }
  }
  Axis axis;
  axis.step = step;
  axis.min = std::floor(low / step + 1e-6) * step;
  axis.max = std::ceil(high / step - 1e-6) * step;
  axis.decimals = std::max(0, static_cast<int>(-std::floor(std::log10(step) + 1e-9)));
  return axis;
}

}  // namespace camper
