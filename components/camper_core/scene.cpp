// scene.cpp - see scene.h. Command syntax: https://nextion.tech/instruction-set/
#include "scene.h"

#include <algorithm>

namespace camper {

namespace {
/// Convert UTF-8 to the ISO 8859-1 character set of the display's fonts and mark the
/// characters that would end the text. Characters it does not have become "?".
std::string display_text(const std::string &utf8) {
  std::string out;
  for (size_t i = 0; i < utf8.size(); i++) {
    const auto c = static_cast<uint8_t>(utf8[i]);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += static_cast<char>(c);
    } else if (c < 0x20) {
      out += ' ';
    } else if (c < 0x80) {
      out += static_cast<char>(c);
    } else if ((c == 0xC2 || c == 0xC3) && i + 1 < utf8.size()) {
      const int code = (c & 0x03) << 6 | (static_cast<uint8_t>(utf8[++i]) & 0x3F);
      // 0xFF is the end mark of a command and must never be part of a text.
      out += code >= 0xA0 && code < 0xFF ? static_cast<char>(code) : '?';
    } else if (c >= 0xC0) {
      out += '?';  // other languages; the bytes that follow are skipped below
    }
  }
  return out;
}

std::string join(const char *name, std::initializer_list<int> numbers) {
  std::string s = name;
  char separator = ' ';
  for (const int n : numbers) {
    s += separator;
    s += std::to_string(n);
    separator = ',';
  }
  return s;
}

std::string fill(const Rect &r, uint16_t color) { return join("fill", {r.x, r.y, r.w, r.h, color}); }
}  // namespace

int text_width(const std::string &text, Font font) {
  // Widths of Arial from space to ~, in 1/1000 of the letter size.
  static constexpr uint16_t WIDTHS[] = {
      278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278,   // space to /
      556, 556, 556, 556, 556, 556, 556, 556, 556, 556, 278, 278, 584, 584, 584, 556,   // 0 to ?
      1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,  // @ to O
      667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556,   // P to _
      333, 556, 556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556,   // ` to o
      556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584};       // p to ~
  int sum = 0;
  for (const char raw : text) {
    const auto c = static_cast<uint8_t>(raw);
    if (c >= 0x80 && c < 0xC0) continue;  // second byte of a letter with an accent
    sum += c >= 0x20 && c < 0x7F ? WIDTHS[c - 0x20] : 600;
  }
  // Letter size: a font "32 high" has letters of about 28.6. 30.4 leaves a margin.
  return (sum * font_height(font) * 95 + 99999) / 100000;
}

std::string cut_text(const std::string &text, Font font, int width) {
  if (text_width(text, font) <= width) return text;
  std::string s = text;
  while (!s.empty() && text_width(s + "...", font) > width) {
    // Remove a whole letter, which may be more than one byte.
    while (s.size() > 1 && (s.back() & 0xC0) == 0x80) s.pop_back();
    s.pop_back();
  }
  return s + "...";
}

std::vector<std::string> wrap_text(const std::string &text, Font font, int width) {
  std::vector<std::string> lines(1);
  size_t at = 0;
  while (at < text.size()) {
    if (text[at] == '\n') {
      lines.emplace_back();
      at++;
      continue;
    }
    if (text[at] == ' ') {
      at++;
      continue;
    }
    const size_t end = std::min(text.find_first_of(" \n", at), text.size());
    const std::string word = text.substr(at, end - at);
    std::string &line = lines.back();
    if (line.empty()) {
      line = word;
    } else if (text_width(line + " " + word, font) <= width) {
      line += " " + word;
    } else {
      lines.push_back(word);
    }
    at = end;
  }
  return lines;
}

std::string draw_command(const Item &i) {
  const Rect &r = i.rect;
  switch (i.kind) {
    case Item::Kind::BLOCK: return fill(r, i.color);
    case Item::Kind::LINE: return join("line", {r.x, r.y, r.w, r.h, i.color});
    default:
      // ..., vertically centred (1), solid background (1). The background clears the
      // old text, so a changed value does not flicker.
      return join("xstr", {r.x, r.y, r.w, r.h, static_cast<int>(i.font), i.color, i.background,
                           static_cast<int>(i.align), 1, 1}) +
             ",\"" + display_text(i.text) + "\"";
  }
}

std::vector<std::string> draw_commands(const Scene *before, const Scene &after, uint16_t page_color) {
  std::vector<std::string> out;
  bool same_layout = before != nullptr && before->regions.size() == after.regions.size();
  for (size_t r = 0; same_layout && r < after.regions.size(); r++)
    same_layout = before->regions[r].rect == after.regions[r].rect;
  if (!same_layout) out.push_back(fill({0, 0, SCREEN_W, SCREEN_H}, page_color));

  for (size_t r = 0; r < after.regions.size(); r++) {
    const Region &now = after.regions[r];
    const Region *old = same_layout ? &before->regions[r] : nullptr;
    // Single texts can be replaced if they keep their place. Anything else needs the
    // whole region, starting with its background.
    bool texts_only = old != nullptr && old->color == now.color && old->items.size() == now.items.size();
    for (size_t i = 0; texts_only && i < now.items.size(); i++) {
      const Item &a = old->items[i], &b = now.items[i];
      if (a == b) continue;
      texts_only = a.kind == Item::Kind::TEXT && b.kind == Item::Kind::TEXT && a.rect == b.rect;
    }
    if (!texts_only) out.push_back(fill(now.rect, now.color));
    for (size_t i = 0; i < now.items.size(); i++) {
      if (texts_only && old->items[i] == now.items[i]) continue;
      out.push_back(draw_command(now.items[i]));
    }
  }
  return out;
}

}  // namespace camper
