// ui_graph.cpp - the graph page. See ui.h.
//
// One graph shows one channel, so there is never a second scale to misread. The bright
// line is the average, the darker band behind it runs from the lowest to the highest
// value. Missing points are gaps. Touching the graph shows the values at that moment.
#include <algorithm>

#include "display_text.h"
#include "ui.h"

namespace camper {

namespace {
constexpr int LINE_H = 48;  // buttons above and below the graph
constexpr int SPACE = 8;

/// Name of a channel for a title: without the probe name if that says the same.
std::string full_name(const char *probe, const char *channel) {
  const std::string p = probe, c = channel;
  return p == c ? c : p + ": " + c;
}

/// Time of a point as the axis shows it. precise: for the line below the graph.
std::string time_text(int64_t epoch, Range range, int zone, bool precise) {
  // Daily production is stored under local days already.
  const DateTime t = range == Range::DAILY_YIELD ? civil_from_epoch(epoch) : local_time(epoch, zone);
  static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  char text[64];
  if (range == Range::HOUR || range == Range::DAY) {
    snprintf(text, sizeof(text), "%02d:%02d", t.hour, t.minute);
  } else if (range == Range::DAILY_YIELD || !precise) {
    snprintf(text, sizeof(text), "%s %02d/%02d", DAYS[t.weekday], t.day, t.month);
  } else {
    snprintf(text, sizeof(text), "%s %02d/%02d %02d:%02d", DAYS[t.weekday], t.day, t.month, t.hour, t.minute);
  }
  return text;
}
}  // namespace

void Ui::step_graph_channel_(int direction) {
  std::vector<HistoryKey> keys;
  for (const auto &c : channels_())
    if (c.channel->history) keys.push_back(c.key());
  if (keys.empty()) return;
  const auto it = std::find(keys.begin(), keys.end(), graph_key_);
  const size_t at = it == keys.end() ? 0 : it - keys.begin();
  show_graph(keys[(at + keys.size() + direction) % keys.size()], graph_range_);
}

void Ui::build_graph_() {
  auto all = channels_();
  std::erase_if(all, [](const auto &c) { return !c.channel->history; });
  if (all.empty()) return message_("No probe with a graph is switched on.");
  auto it = std::find_if(all.begin(), all.end(), [this](const auto &c) { return c.key() == graph_key_; });
  if (it == all.end()) {
    // First visit, or the probe was switched off: start with the leisure battery.
    it = std::find_if(all.begin(), all.end(), [](const auto &c) { return c.channel->role == Role::LEISURE_VOLTAGE; });
    if (it == all.end()) it = all.begin();
    graph_key_ = it->key();
  }
  const ChannelRef channel = *it;
  const bool has_daily = channel.channel->role == Role::SOLAR_YIELD_TODAY;
  if (graph_range_ == Range::DAILY_YIELD && !has_daily) graph_range_ = Range::DAY;

  const Rect &area = content_;
  constexpr int ARROW_W = 80;
  button_({area.x, area.y, ARROW_W, LINE_H}, "<", [this] { step_graph_channel_(-1); });
  const Rect title{area.x + ARROW_W + SPACE, area.y, area.w - 2 * (ARROW_W + SPACE), LINE_H};
  scene_.region(title, theme::PAGE);
  scene_.text({title.x, title.y + 8, title.w, 32}, full_name(channel.probe->info().name, channel.channel->name),
              Font::NORMAL, theme::TEXT, Align::CENTER);
  button_({area.x + area.w - ARROW_W, area.y, ARROW_W, LINE_H}, ">", [this] { step_graph_channel_(1); });

  draw_chart_({area.x, area.y + LINE_H + SPACE, area.w, area.h - 2 * (LINE_H + SPACE)}, channel);

  const int count = RANGE_COUNT - (has_daily ? 0 : 1);
  const int w = (area.w - (count - 1) * SPACE) / count;
  for (int i = 0; i < count; i++) {
    const auto range = static_cast<Range>(i);
    button_({area.x + i * (w + SPACE), area.y + area.h - LINE_H, w, LINE_H}, RANGES[i].name,
            [this, range] { show_graph(graph_key_, range); }, range == graph_range_, Font::SMALL);
  }
}

void Ui::draw_chart_(Rect card, const ChannelRef &c) {
  scene_.region(card, theme::CARD);
  auto message = [&](const char *text) {
    scene_.text({card.x + 20, card.y + card.h / 2 - 16, card.w - 40, 32}, text, Font::NORMAL, theme::DIM, Align::CENTER);
  };
  const int64_t epoch = panel_.state.epoch;
  if (!time_valid(epoch)) return message("Set the clock first");

  const Quantity q = c.channel->quantity;
  const float scale = history_scale(q);
  const Range range = graph_range_;
  const bool bars = range == Range::DAILY_YIELD;
  const int64_t now = bars ? epoch + utc_offset(epoch, zone_()) : epoch;  // daily slots are local days
  const std::vector<Point> points = panel_.history.read(c.key(), range, now);
  const int count = static_cast<int>(points.size());

  int low = INT16_MAX, high = INT16_MIN;
  double total = 0;
  for (const Point &p : points) {
    if (p.avg == GAP) continue;
    low = std::min<int>(low, p.min);
    high = std::max<int>(high, p.max);
    total += p.avg * scale;
  }
  if (low > high) return message("Nothing recorded yet");

  Axis axis;
  if (q == Quantity::LEVEL) {
    axis = {0, 100, 25, 0};
  } else if (q == Quantity::CONTACT) {
    axis = {0, 1, 1, 0};
  } else {
    axis = graph_axis(points, scale, q == Quantity::POWER || q == Quantity::ENERGY);
  }

  constexpr int LEFT = 78;  // room for the numbers
  const Rect plot{card.x + LEFT, card.y + 16, card.w - LEFT - 14, card.h - 16 - 72};
  auto y_of = [&](double steps) {
    const double part = (steps * scale - axis.min) / (axis.max - axis.min);
    return plot.y + plot.h - 1 - static_cast<int>(std::lround(std::clamp(part, 0.0, 1.0) * (plot.h - 1)));
  };
  // Every point has its own column, so that touching it is unambiguous.
  auto left_of = [&](int i) { return plot.x + i * plot.w / count; };
  auto middle_of = [&](int i) { return (left_of(i) + left_of(i + 1) - 1) / 2; };

  const std::string unit = unit_of(q);
  for (int i = 0; i <= axis.steps(); i++) {
    const double v = axis.min + i * axis.step;
    std::string text = q == Quantity::CONTACT ? (i ? "Yes" : "No") : number_text(v, axis.decimals);
    if (i == axis.steps() && unit.size() == 1) text += " " + unit;  // the unit once, at the top
    const int y = y_of(v / scale);
    scene_.block({plot.x, y, plot.w, 1}, theme::LINE);
    scene_.text({card.x + 2, std::max(y - 12, card.y), LEFT - 8, 24}, text, Font::SMALL, theme::DIM, Align::RIGHT);
  }

  if (bars) {
    for (int i = 0; i < count; i++) {
      if (points[i].avg == GAP || points[i].avg <= 0) continue;
      const int y = y_of(points[i].avg);
      scene_.block({left_of(i) + 2, y, left_of(i + 1) - left_of(i) - 4, plot.y + plot.h - y}, theme::SERIES);
    }
  } else {
    // Equal neighbours become one block or line, which saves a lot of traffic.
    // In the hour range each point is one measurement, so there is no spread to show.
    for (int i = 0; i < count && range != Range::HOUR;) {
      int end = i + 1;
      while (end < count && points[end].min == points[i].min && points[end].max == points[i].max) end++;
      if (points[i].avg != GAP && points[i].min != points[i].max) {
        const int top = y_of(points[i].max);
        scene_.block({left_of(i), top, left_of(end) - left_of(i), y_of(points[i].min) - top + 1}, theme::SERIES_DIM);
      }
      i = end;
    }
    for (int i = 0; i < count; i++) {
      if (points[i].avg == GAP) continue;
      const int y = std::min(y_of(points[i].avg), plot.y + plot.h - 2);
      int end = i;
      while (end + 1 < count && points[end + 1].avg == points[i].avg) end++;
      // At least as wide as its own column, so that a lonely point is visible too.
      scene_.block({left_of(i), y, left_of(end + 1) - left_of(i), 2}, theme::SERIES);
      if (end + 1 < count && points[end + 1].avg != GAP) {
        const int next = std::min(y_of(points[end + 1].avg), plot.y + plot.h - 2);
        // The step to the next point. Two pixels wide, like the rest of the line.
        if (std::abs(next - y) > 2)
          scene_.block({left_of(end + 1) - 1, std::min(y, next), 2, std::abs(next - y) + 2}, theme::SERIES);
      }
      i = end;
    }
  }

  const auto step_s = static_cast<int64_t>(RANGES[static_cast<uint8_t>(range)].step_s);
  auto time_of = [&](int i) { return now - (count - 1 - i) * step_s; };
  constexpr int LABELS = 4, LABEL_W = 120;
  for (int i = 0; i < LABELS; i++) {
    const int point = (count - 1) * i / (LABELS - 1);
    // Centred on its point, but always inside the card.
    const int x = std::clamp(middle_of(point) - LABEL_W / 2, card.x + 4, card.x + card.w - LABEL_W - 4);
    const Align align = i == LABELS - 1 ? Align::RIGHT : Align::CENTER;
    scene_.text({x, plot.y + plot.h + 12, LABEL_W, 24}, time_text(time_of(point), range, zone_(), false), Font::SMALL,
                theme::DIM, align);
  }

  // Below the graph: the touched moment, or else the newest value and the extremes.
  const int decimals = decimals_of(q);
  std::string note;
  if (graph_touch_x_ >= 0) {
    const int i = std::clamp((graph_touch_x_ - plot.x) * count / plot.w, 0, count - 1);
    const Point &p = points[i];
    note = time_text(time_of(i), range, zone_(), true) + ":   ";
    if (p.avg == GAP) {
      note += "no data";
    } else {
      note += number_text(p.avg * scale, decimals) + " " + unit;
      if (p.min != p.max)
        note += "   (" + number_text(p.min * scale, decimals) + " to " + number_text(p.max * scale, decimals) + ")";
    }
  } else if (bars) {
    note = "Total " + number_text(total, 1) + " " + unit + " in 31 days";
  } else {
    note = "Now " + value_text(reading_(c), q);
    if (q != Quantity::CONTACT) {
      note += "    Lowest " + number_text(low * scale, decimals) + "    Highest " + number_text(high * scale, decimals);
    }
  }
  scene_.text({card.x + 14, card.y + card.h - 32, card.w - 28, 24}, note, Font::SMALL, theme::TEXT);
  scene_.touch(card, [this](int x) { graph_touch_x_ = x; });
}

}  // namespace camper
