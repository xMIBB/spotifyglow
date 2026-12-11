#include "library.h"
#include "spotify_glow.h"

#include "esphome/core/hal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace esphome::spotify_glow {
namespace ui = tessera::ui;
using tessera::Font;

namespace {
void visible(lv_obj_t *object, bool show) {
  if (show) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

struct Category { const char *id; const char *text; };

constexpr Category CATEGORIES[] = {
    {"current_user_recently_played", "recently_played"},
    {"current_user_playlists", "playlists"},
    {"current_user_followed_artists", "artists"},
    {"current_user_saved_albums", "albums"},
    {"current_user_saved_tracks", "liked_songs"},
    {"current_user_saved_shows", "podcasts"},
    {"current_user_top_artists", "top_artists"},
    {"current_user_top_tracks", "top_tracks"},
};
}  // namespace

LibraryCard::~LibraryCard() { plugin_->clear_library(this); }

bool LibraryCard::Button::at(tessera::Point point) const {
  return point.x >= x && point.x < x + width && point.y >= y && point.y < y + height;
}

LibraryCard::Button LibraryCard::button(int x, int y, int width, int height, const char *text, bool icon) {
  auto *surface = ui::block(background_, theme::INSTRUMENT_LINE);
  lv_obj_set_pos(surface, x, y);
  lv_obj_set_size(surface, width, height);
  if (icon) lv_obj_set_style_radius(surface, LV_RADIUS_CIRCLE, 0);
  ui::takes_taps(surface);
  const auto font = icon ? Font::ICON_SMALL : Font::BODY;
  auto *caption = ui::label(surface, font, theme::INSTRUMENT_INK);
  const int margin = icon ? 0 : ui::px(5);
  lv_obj_set_pos(caption, margin, (height - ui::line_height(font)) / 2);
  lv_obj_set_width(caption, width - margin * 2);
  lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
  ui::set_text(caption, text);
  return {surface, caption, x, y, width, height};
}

void LibraryCard::open(const tessera::CardContext &c) {
  plugin_->set_library(this);
  entity_ = c.entity;
  tile_ = c.tile;
  crumbs_.push_back({plugin_->text("library"), "", "", true, false});
  background_ = ui::block(c.parent, theme::INSTRUMENT);
  lv_obj_set_size(background_, c.width, c.height);
  glow_.open(background_, c.width, c.height);

  const int pad = ui::px(9), gap = ui::px(4);
  const bool compact = c.height < ui::px(215);
  const int key = ui::mm(compact ? 6 : 8), width = c.width - pad * 2;
  heading_ = ui::label(background_, Font::TITLE, theme::INSTRUMENT_INK);
  lv_obj_set_pos(heading_, pad, pad);
  lv_obj_set_width(heading_, width);
  ui::marquee(heading_);
  const int first = pad + ui::line_height(Font::TITLE) + gap;
  const int footer = c.height - pad - key;
  per_page_ = std::clamp((footer - first + gap) / (key + gap), 1, static_cast<int>(rows_.size()));
  for (size_t i = 0; i < per_page_; ++i) {
    const int row_y = first + i * (key + gap);
    rows_[i].label = button(pad, row_y, width - key - gap, key, "");
    rows_[i].play = button(c.width - pad - key, row_y, key, key, ui::icon(0xF040A).c_str(), true);
  }
  status_ = ui::text(background_, Font::BODY, theme::INSTRUMENT_GLOW);
  lv_obj_set_pos(status_, pad, first + gap);
  lv_obj_set_size(status_, width, ui::line_height(Font::BODY) * 2);
  const int nav = key;
  previous_ = button(pad, footer, nav, key, ui::icon(0xF0141).c_str(), true);
  next_ = button(c.width - pad - nav, footer, nav, key, ui::icon(0xF0142).c_str(), true);
  page_label_ = ui::label(background_, Font::BODY, theme::INSTRUMENT_MUTED);
  lv_obj_set_pos(page_label_, pad + nav, footer + (key - ui::line_height(Font::BODY)) / 2);
  lv_obj_set_width(page_label_, width - nav * 2);
  lv_obj_set_style_text_align(page_label_, LV_TEXT_ALIGN_CENTER, 0);
  on_theme();
  request();
}

const char *LibraryCard::category_title(const char *id, const char *fallback) const {
  for (const auto &category : CATEGORIES)
    if (!std::strcmp(id, category.id)) return plugin_->text(category.text);
  return fallback;
}

void LibraryCard::request() {
  items_.clear();
  page_ = 0;
  JsonDocument request;
  request["ask"] = "call_service:media_player.browse_media";
  auto data = request["data"].to<JsonObject>();
  data["entity_id"] = entity_.c_str();
  const auto &where = crumbs_.back();
  if (!where.id.empty()) {
    data["media_content_id"] = where.id.c_str();
    data["media_content_type"] = where.type.c_str();
  }
  reply_ = entity_.empty() ? 0 : tessera::send(plugin_, request.as<JsonObjectConst>());
  requested_at_ = esphome::millis();
  failed_ = reply_ == 0;
  paint();
}

void LibraryCard::on_tick(uint32_t) {
  if (reply_ && esphome::millis() - requested_at_ >= 15000u) {
    reply_ = 0;
    failed_ = true;
    paint();
  }
}

void LibraryCard::on_reply(JsonObjectConst message) {
  if (!reply_ || (message["re"] | 0u) != reply_) return;
  reply_ = 0;
  failed_ = !(message["ok"] | false);
  if (!failed_) {
    const auto result = message["result"].as<JsonObjectConst>();
    auto children = result["children"].as<JsonArrayConst>();
    if (children.isNull()) {
      // Home Assistant normally wraps a browse response in the player entity ID.
      // Tessera can shorten that key, so take the only response with a child list.
      for (JsonPairConst pair : result) {
        children = pair.value()["children"].as<JsonArrayConst>();
        if (!children.isNull()) break;
      }
    }
    failed_ = children.isNull();
    for (JsonObjectConst row : children) {
      const char *id = row["media_content_id"] | "", *type = row["media_content_type"] | "";
      const auto *title = category_title(id, row["title"] | "");
      const bool expand = row["can_expand"] | false, play = row["can_play"] | false;
      if (*id && *type && *title && (expand || play)) items_.push_back({title, type, id, expand, play});
    }
  }
  paint();
}

void LibraryCard::paint() {
  transition_text(heading_, crumbs_.back().title.c_str());
  const size_t start = page_ * per_page_;
  for (size_t i = 0; i < per_page_; ++i) {
    auto &row = rows_[i];
    const bool present = start + i < items_.size();
    visible(row.label.surface, present);
    visible(row.play.surface, present && items_[start + i].expandable && items_[start + i].playable);
    if (present) transition_text(row.label.label, items_[start + i].title.c_str());
  }
  const int pages = std::max(1, static_cast<int>((items_.size() + per_page_ - 1) / per_page_));
  char label[24];
  std::snprintf(label, sizeof(label), "%u / %d", static_cast<unsigned>(page_ + 1), pages);
  ui::set_text(page_label_, pages > 1 ? label : "");
  visible(previous_.surface, page_ > 0);
  visible(next_.surface, start + per_page_ < items_.size());
  const char *message = reply_ ? "library_loading" : failed_ ? "library_failed" : items_.empty() ? "library_empty" : nullptr;
  transition_text(status_, message ? plugin_->text(message) : "");
}

void LibraryCard::paint_button(const Button &button) const {
  ui::set_fill(button.surface, tessera::Tone::NORMAL, theme::INSTRUMENT_LINE);
  ui::set_color(button.label, theme::INSTRUMENT_INK);
}

void LibraryCard::on_theme() {
  glow_.set(fallback_palette("spotify library"), false);
  ui::set_color(heading_, theme::INSTRUMENT_INK);
  ui::set_color(status_, theme::INSTRUMENT_GLOW);
  ui::set_color(page_label_, theme::INSTRUMENT_MUTED);
  paint_button(previous_);
  paint_button(next_);
  for (size_t i = 0; i < per_page_; ++i) {
    paint_button(rows_[i].label);
    paint_button(rows_[i].play);
  }
}

void LibraryCard::play(const Item &item) {
  JsonDocument fields;
  fields["media_content_id"] = item.id.c_str();
  fields["media_content_type"] = item.type.c_str();
  if (tessera::action("media_player.play_media", entity_.c_str(), fields.as<JsonObjectConst>()))
    tessera::open_card(plugin_->plugin_id(), "now_playing", entity_.c_str(), tile_, plugin_->text("player_title"));
}

void LibraryCard::on_tap() {
  const auto point = tessera::tap_point();
  const size_t start = page_ * per_page_;
  if (previous_.at(point) && page_) {
    --page_;
    paint();
    return;
  }
  if (next_.at(point) && start + per_page_ < items_.size()) {
    ++page_;
    paint();
    return;
  }
  for (size_t i = 0; i < per_page_ && start + i < items_.size(); ++i) {
    const auto &item = items_[start + i];
    const auto &row = rows_[i];
    if (row.play.at(point) && item.expandable && item.playable) {
      play(item);
      return;
    }
    if (!row.label.at(point)) continue;
    if (item.expandable) {
      crumbs_.push_back(item);
      request();
    } else if (item.playable) {
      play(item);
    }
    return;
  }
}

bool LibraryCard::on_back() {
  if (crumbs_.size() <= 1)
    return tessera::open_card(plugin_->plugin_id(), "now_playing", entity_.c_str(), tile_, plugin_->text("player_title"));
  crumbs_.pop_back();
  request();
  return true;
}

}  // namespace esphome::spotify_glow
