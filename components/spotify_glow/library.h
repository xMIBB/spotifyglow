#pragma once

#include "appearance.h"

#include <array>

namespace esphome::spotify_glow {

class SpotifyGlow;

class LibraryCard : public tessera::Card {
 public:
  explicit LibraryCard(SpotifyGlow *plugin) : plugin_(plugin) {}
  ~LibraryCard() override;
  void open(const tessera::CardContext &context) override;
  void on_tap() override;
  void on_theme() override;
  void on_tick(uint32_t epoch) override;
  bool on_back() override;
  void on_reply(JsonObjectConst message);

 private:
  struct Button {
    lv_obj_t *surface = nullptr;
    lv_obj_t *label = nullptr;
    int x = 0, y = 0, width = 0, height = 0;
    bool at(tessera::Point point) const;
  };
  struct Item {
    tessera::Text title, type, id;
    bool expandable = false, playable = false;
  };
  struct Row { Button label, play; };

  void request();
  void paint();
  void play(const Item &item);
  Button button(int x, int y, int width, int height, const char *text, bool icon = false);
  void paint_button(const Button &button) const;
  const char *category_title(const char *id, const char *fallback) const;

  SpotifyGlow *plugin_;
  tessera::Text entity_;
  int tile_ = -1;
  Glow glow_;
  lv_obj_t *background_ = nullptr, *heading_ = nullptr, *status_ = nullptr, *page_label_ = nullptr;
  std::array<Row, 6> rows_{};
  Button previous_, next_;
  tessera::List<Item> crumbs_, items_;
  size_t page_ = 0, per_page_ = 1;
  uint32_t reply_ = 0, requested_at_ = 0;
  bool failed_ = false;
};

}  // namespace esphome::spotify_glow
