// scene.h - a page as a list of things to draw, and the difference between two pages.
//
// Used by: ui.h. A page is described completely every time. Only what differs from the
// picture already on the display is sent, because the serial cable is slow.
//
// A page is made of regions: a filled rectangle with texts, blocks and lines on it.
// Regions must not overlap, and their contents must stay inside. That is what makes it
// safe to redraw one region without touching the others.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace camper {

inline constexpr int SCREEN_W = 800;
inline constexpr int SCREEN_H = 480;

/// Convert 0xRRGGBB to the 16 bit colours of the display.
constexpr uint16_t rgb(uint32_t c) {
  return static_cast<uint16_t>((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
}

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool operator==(const Rect &) const = default;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

/// Numbers of the fonts in the display's file. See nextion/README.md.
enum class Font : uint8_t { SMALL = 0, NORMAL = 1, LARGE = 2 };
inline constexpr int font_height(Font f) { return f == Font::SMALL ? 24 : f == Font::NORMAL ? 32 : 40; }

/// Width of a text in pixels, a little more than Arial really needs. The display does
/// not say what it does with a text that is too wide, so that must never happen.
int text_width(const std::string &text, Font font);
/// The text, or its beginning and "..." if it is wider than width.
std::string cut_text(const std::string &text, Font font, int width);
/// Split a text into lines of at most width pixels, between words and at "\n".
std::vector<std::string> wrap_text(const std::string &text, Font font, int width);

enum class Align : uint8_t { LEFT = 0, CENTER = 1, RIGHT = 2 };

/// One thing to draw. For a line, rect holds the start point (x, y) and end point (w, h).
struct Item {
  enum class Kind : uint8_t { TEXT, BLOCK, LINE } kind;
  Rect rect;
  uint16_t color = 0;
  uint16_t background = 0;  // only for text
  Font font = Font::NORMAL;
  Align align = Align::LEFT;
  std::string text;  // UTF-8
  bool operator==(const Item &) const = default;
};

struct Region {
  Rect rect;
  uint16_t color = 0;
  std::vector<Item> items;
  bool operator==(const Region &) const = default;
};

/// Something that can be touched. action gets the x position of the finger.
struct Hit {
  Rect rect;
  std::function<void(int x)> action;
  bool repeat = false;  // run at once, and again while it is held
};

class Scene {
 public:
  std::vector<Region> regions;
  std::vector<Hit> hits;

  /// Start a region. Everything drawn next belongs to it.
  void region(Rect rect, uint16_t color) { regions.push_back({rect, color, {}}); }
  void text(Rect rect, const std::string &text, Font font, uint16_t color, Align align = Align::LEFT) {
    text_on(rect, text, font, color, regions.back().color, align);
  }
  /// Text on a block of another colour than the region.
  void text_on(Rect rect, const std::string &text, Font font, uint16_t color, uint16_t background, Align align) {
    regions.back().items.push_back({Item::Kind::TEXT, rect, color, background, font, align, cut_text(text, font, rect.w)});
  }
  void block(Rect rect, uint16_t color) { regions.back().items.push_back({Item::Kind::BLOCK, rect, color, 0, {}, {}, {}}); }
  void line(int x1, int y1, int x2, int y2, uint16_t color) {
    regions.back().items.push_back({Item::Kind::LINE, {x1, y1, x2, y2}, color, 0, {}, {}, {}});
  }
  void touch(Rect rect, std::function<void(int x)> action, bool repeat = false) {
    hits.push_back({rect, std::move(action), repeat});
  }
};

/// The display command that draws one thing.
std::string draw_command(const Item &item);

/// The display commands that turn picture `before` into `after`. before = nullptr: the
/// display shows something unknown, draw everything. page_color: colour between regions.
std::vector<std::string> draw_commands(const Scene *before, const Scene &after, uint16_t page_color);

}  // namespace camper
