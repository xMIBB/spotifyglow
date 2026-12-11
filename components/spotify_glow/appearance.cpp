#include "appearance.h"

#include "esphome/components/smart_display/glass_kind.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace esphome::spotify_glow {
namespace ui = tessera::ui;

namespace {
constexpr theme::Role FALLBACKS[][2] = {
    {theme::ENERGY_BATTERY_OUT, theme::CHART_1}, {theme::ENERGY_SOLAR, theme::ENERGY_RETURN},
    {theme::MARK_PURPLE, theme::CHART_1}, {theme::MARK_BLUE, theme::ENERGY_RETURN},
    {theme::MARK_GREEN, theme::ENERGY_BATTERY_OUT}, {theme::ENERGY_BATTERY_IN, theme::ENERGY_RETURN},
};

bool same(Palette a, Palette b) {
  return lv_color_eq(a.center, b.center) && lv_color_eq(a.outer, b.outer);
}

lv_obj_t *picture_widget(lv_obj_t *place) {
  if (!place) return nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(place); ++i) {
    auto *child = lv_obj_get_child(place, i);
    if (lv_obj_check_type(child, &lv_image_class) && !lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) return child;
  }
  return nullptr;
}

void tween(void *target, lv_anim_exec_xcb_t draw, int start, int end, unsigned duration) {
  lv_anim_delete(target, draw);
  lv_anim_t animation;
  lv_anim_init(&animation);
  lv_anim_set_var(&animation, target);
  lv_anim_set_exec_cb(&animation, draw);
  lv_anim_set_values(&animation, start, end);
  lv_anim_set_duration(&animation, duration);
  lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
  lv_anim_start(&animation);
}

struct Swatch {
  unsigned red = 0, green = 0, blue = 0, weight = 0;

  void add(int r, int g, int b, unsigned sample_weight) {
    red += r * sample_weight;
    green += g * sample_weight;
    blue += b * sample_weight;
    weight += sample_weight;
  }

  lv_color_t color() const {
    // Lift dark dominant tones enough to read as colored light over the player's dark surface.
    const unsigned maximum = std::max({red, green, blue}) / weight;
    const unsigned scale = maximum < 124 ? 124u * 256 / std::max(1u, maximum) : 256u;
    return lv_color_make(red * scale / (weight * 256), green * scale / (weight * 256),
                         blue * scale / (weight * 256));
  }
};
}  // namespace

Palette fallback_palette(const char *track) {
  uint32_t hash = 2166136261u;
  for (; *track; ++track) hash = (hash ^ static_cast<uint8_t>(*track)) * 16777619u;
  const auto &roles = FALLBACKS[hash % std::size(FALLBACKS)];
  return {ui::color(roles[0]), ui::color(roles[1])};
}

bool cover_palette(lv_obj_t *place, Palette &palette) {
  auto *image = picture_widget(place);
  if (!image) return false;
  lv_obj_update_layout(image);
  const void *source = lv_image_get_src(image);
  if (!source || lv_image_src_get_type(source) != LV_IMAGE_SRC_VARIABLE) return false;
  const auto *pixels = static_cast<const lv_image_dsc_t *>(source);
  if (!pixels->data || pixels->header.cf != LV_COLOR_FORMAT_RGB565) return false;
  const int left = -lv_image_get_offset_x(image), top = -lv_image_get_offset_y(image);
  const int width = lv_obj_get_width(image), height = lv_obj_get_height(image);
  const unsigned stride = pixels->header.stride;
  if (left < 0 || top < 0 || width < 8 || height < 8 || left + width > static_cast<int>(pixels->header.w) ||
      top + height > static_cast<int>(pixels->header.h) || stride < pixels->header.w * 2 ||
      pixels->data_size < stride * pixels->header.h) return false;

  // Sample the artwork's piece of Tessera's RGB565 atlas. Skip the rounded corners and group tones by hue.
  std::array<Swatch, 13> swatches{};
  for (int sy = 1; sy <= 18; ++sy) {
    for (int sx = 1; sx <= 18; ++sx) {
      const auto *p = pixels->data + (top + sy * height / 19) * stride + (left + sx * width / 19) * 2;
      unsigned v = p[0] | (p[1] << 8);
      int r = ((v >> 11) & 31) * 255 / 31, g = ((v >> 5) & 63) * 255 / 63, b = (v & 31) * 255 / 31;
      const int high = std::max({r, g, b}), low = std::min({r, g, b}), chroma = high - low;
      if (high < 18) continue;
      if (chroma < 20) {
        swatches.back().add(r, g, b, 1);
        continue;
      }
      int hue = high == r ? 60 * (g - b) / chroma : high == g ? 120 + 60 * (b - r) / chroma
                                                            : 240 + 60 * (r - g) / chroma;
      hue = (hue + 375) % 360;
      swatches[hue / 30].add(r, g, b, 1 + chroma / 40);
    }
  }
  unsigned first = 0, second = 0;
  for (unsigned i = 1; i < swatches.size(); ++i)
    if (swatches[i].weight > swatches[first].weight) first = i;
  if (!swatches[first].weight) return false;
  for (unsigned i = 0; i < swatches.size(); ++i)
    if (i != first && (second == first || swatches[i].weight > swatches[second].weight)) second = i;
  palette.center = swatches[first].color();
  palette.outer = second != first && swatches[second].weight * 7 >= swatches[first].weight
                    ? swatches[second].color() : palette.center;
  return true;
}

void fade_cover(lv_obj_t *place) {
  if (glass_kind::still()) return;
  if (auto *image = picture_widget(place)) {
    tween(image, [](void *object, int32_t value) {
      lv_obj_set_style_image_opa(static_cast<lv_obj_t *>(object), value, 0);
    }, LV_OPA_30, LV_OPA_COVER, 310);
  }
}

void transition_text(lv_obj_t *label, const char *text, bool verse) {
  if (!label || std::strcmp(lv_label_get_text(label), text) == 0) return;
  ui::set_text(label, text);
  if (!*text || glass_kind::still()) return;
  tween(label, verse ? +[](void *object, int32_t value) {
    auto *label = static_cast<lv_obj_t *>(object);
    lv_obj_set_style_text_opa(label, value, 0);
    lv_obj_set_style_translate_y(label, (LV_OPA_COVER - value) * ui::px(4) / 170, 0);
  } : +[](void *object, int32_t value) {
    lv_obj_set_style_text_opa(static_cast<lv_obj_t *>(object), value, 0);
  }, LV_OPA_40, LV_OPA_COVER, verse ? 260 : 200);
}

void animate_progress(lv_obj_t *fill, int width, bool slide) {
  const int previous = lv_obj_get_width(fill);
  if (!slide || !previous || glass_kind::still()) {
    lv_obj_set_width(fill, width);
    return;
  }
  tween(fill, [](void *object, int32_t value) {
    lv_obj_set_width(static_cast<lv_obj_t *>(object), value);
  }, previous, width, 230);
}

struct Glow::Surface {
  lv_image_dsc_t descriptor{};
  int count = 0;
  struct PixelWeights { uint8_t center, outer; };
  PixelWeights *weights = nullptr;
  lv_color_t *pixels = nullptr;
};

Glow::~Glow() {
  lv_anim_delete(this, nullptr);
}

void Glow::open(lv_obj_t *background, int width, int height) {
  background_ = background;
  if (glass_kind::still()) return;
  const int columns = ui::pictures() ? 56 : 28;
  const int rows = ui::pictures() ? 36 : 20;
  const size_t count = columns * rows;
  const size_t bytes = sizeof(Surface) + count * (sizeof(Surface::PixelWeights) + sizeof(lv_color_t));
  void *memory = roomy::allocate(bytes);
  if (!memory) return;
  surface_ = new (memory) Surface();
  surface_->count = count;
  surface_->pixels = reinterpret_cast<lv_color_t *>(surface_ + 1);
  surface_->weights = reinterpret_cast<Surface::PixelWeights *>(surface_->pixels + count);
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < columns; ++x) {
      const float dx = 2.f * x / (columns - 1) - 1.f;
      const float dy = 2.f * y / (rows - 1) - 1.f;
      // The center color follows the rectangular surface, including its corners.
      // A diagonal wash adds the second cover color without forming a ring.
      const float horizontal = dx * dx;
      const float vertical = dy * dy;
      const float fade = (1.f - horizontal) * (1.f - vertical);
      const float spread = fade * fade * (3.f - 2.f * fade);
      const float wash = (2.f + dx + 0.6f * dy) / 3.6f;
      surface_->weights[y * columns + x] = {static_cast<uint8_t>(21.f + spread * 112.f),
                                            static_cast<uint8_t>(19.f + wash * 49.f)};
    }
  }
  auto &d = surface_->descriptor;
  d.header.magic = LV_IMAGE_HEADER_MAGIC;
  d.header.cf = LV_COLOR_FORMAT_RGB888;
  d.header.w = columns;
  d.header.h = rows;
  d.header.stride = columns * sizeof(lv_color_t);
  d.data_size = count * sizeof(lv_color_t);
  d.data = reinterpret_cast<const uint8_t *>(surface_->pixels);

  image_ = lv_image_create(background);
  lv_obj_remove_flag(image_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(image_, width, height);
  lv_image_set_inner_align(image_, LV_IMAGE_ALIGN_STRETCH);
  lv_image_set_antialias(image_, true);
  lv_obj_set_style_clip_corner(background, true, 0);
  // This storage outlives the plugin object until the core deletes the image.
  lv_obj_add_event_cb(image_, [](lv_event_t *event) {
    roomy::release(lv_event_get_user_data(event));
  }, LV_EVENT_DELETE, surface_);
}

void Glow::set(Palette palette, bool animate) {
  if (painted_ && same(palette, target_) && animate) return;
  lv_anim_delete(this, nullptr);
  from_ = painted_ ? shown_ : palette;
  target_ = palette;
  if (animate && painted_ && surface_ && ui::pictures() && !same(from_, target_)) {
    tween(this, [](void *object, int32_t value) { static_cast<Glow *>(object)->render(value); }, 0, 255, 560);
  } else {
    render(255);
  }
}

void Glow::render(int32_t amount) {
  shown_ = {lv_color_mix(target_.center, from_.center, amount), lv_color_mix(target_.outer, from_.outer, amount)};
  const auto base = ui::color(theme::INSTRUMENT);
  if (!surface_) {
    lv_obj_set_style_bg_color(background_, base, 0);
  } else {
    const auto *weights = surface_->weights;
    for (int i = 0; i < surface_->count; ++i) {
      const auto edge = lv_color_mix(shown_.outer, base, weights[i].outer);
      surface_->pixels[i] = lv_color_mix(shown_.center, edge, weights[i].center);
    }
    if (!painted_) lv_image_set_src(image_, &surface_->descriptor);
    else lv_obj_invalidate(image_);
  }
  painted_ = true;
}

}  // namespace esphome::spotify_glow
