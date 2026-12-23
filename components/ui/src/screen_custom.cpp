// Custom screens: what the rider drew on the hotspot page, from the deck.
#include "ui/screens.hpp"
#include "core/config/config.hpp"
#include "core/route/navigator.hpp"
#include "ui/icons.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui {

namespace lay = core::layout;

namespace {
// A gauge's sweep: 240 degrees, from south-west round to south-east,
// clockwise from north as Canvas::fill_arc counts.
constexpr float kGaugeStart = 240.0f;
constexpr float kGaugeSweep = 240.0f;
constexpr uint32_t kTraceStepMs = 100;

const icon::Bitmap* builtin_icon(uint8_t i) {
    switch (i) {
        case 0: return &icon::kSong;
        case 1: return &icon::kAlbum;
        case 2: return &icon::kArtist;
        case 3: return &icon::kLyric;
        default: return nullptr;
    }
}

// Clip `s` in place to what fits `w` pixels at `scale`.
void fit(char* s, int16_t w, uint8_t scale) {
    const int per = 6 * scale;
    const int max = per > 0 ? (w + scale) / per : 0;
    if (max >= 0 && static_cast<int>(std::strlen(s)) > max) s[max] = '\0';
}

float fraction(const lay::Readout& r, double v) {
    const float f = static_cast<float>((v - r.lo) / (r.hi - r.lo));
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

// Segments: taller than wide is a column, filling upwards. Each segment is
// about half as long as the bar is thick, 3 to 32 of them.
bool segments_vertical(const lay::Readout& r) { return r.h > r.w; }
int segment_count(const lay::Readout& r) {
    const int along = segments_vertical(r) ? r.h : r.w;
    const int across = segments_vertical(r) ? r.w : r.h;
    const int pitch = across / 2 + 2 > 6 ? across / 2 + 2 : 6;
    const int n = along / pitch;
    return n < 3 ? 3 : n > 32 ? 32 : n;
}

// What a value past the readout's limits is drawn in: alarm, then warn,
// else `ink`. The same rule as the readout's own ink, for any value on its
// scale (a segment, a stretch of a dial).
Color zone_color(const lay::Readout& r, double v, Color ink) {
    const bool below = r.flags & lay::Readout::kBelow;
    auto past = [&](float t) { return below ? v <= t : v >= t; };
    if ((r.flags & lay::Readout::kAlarm) && past(r.alarm)) return color::kAlarm;
    if ((r.flags & lay::Readout::kWarn) && past(r.warn)) return color::kWarn;
    return ink;
}

// The steps a style's level is counted in (see ReadoutWidget::level_).
int16_t level_span(const lay::Readout& r) {
    switch (r.style) {
        case lay::Style::Bar:
        case lay::Style::Center:   return r.w;
        case lay::Style::VBar:     return r.h;
        case lay::Style::Gauge:
        case lay::Style::Dial:     return 240;
        case lay::Style::Segments: return static_cast<int16_t>(segment_count(r));
        default:                   return 0;
    }
}

// Degrees clockwise from north to a point `rad` out from (cx, cy).
int16_t polar_x(int16_t cx, float deg, float rad) {
    return static_cast<int16_t>(std::lround(cx + rad * std::sin(deg * 3.14159265f / 180.0f)));
}
int16_t polar_y(int16_t cy, float deg, float rad) {
    return static_cast<int16_t>(std::lround(cy - rad * std::cos(deg * 3.14159265f / 180.0f)));
}

// A needle from just behind the hub to `len` out, `half` pixels either side
// at the hub: one kite-shaped quad, so it has a body and not a 1-pixel line,
// and no seam across it when smoothed.
void needle(Canvas& c, int16_t cx, int16_t cy, float deg, float len, float tail, float half, Color ink) {
    const int16_t tx = polar_x(cx, deg, len), ty = polar_y(cy, deg, len);
    const int16_t bx = polar_x(cx, deg + 180.0f, tail), by = polar_y(cy, deg + 180.0f, tail);
    const int16_t lx = polar_x(cx, deg - 90.0f, half), ly = polar_y(cy, deg - 90.0f, half);
    const int16_t rx = polar_x(cx, deg + 90.0f, half), ry = polar_y(cy, deg + 90.0f, half);
    c.fill_quad(tx, ty, rx, ry, bx, by, lx, ly, ink);
}

// Field ids (permanent, layout_fields.gen.cpp): motion.best_mph, fused.speed_mph.
constexpr uint16_t kSpeedField = 23, kFusedSpeedField = 370;

const char* const kPoints[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
}  // namespace

// --- ReadoutWidget ------------------------------------------------------------

void ReadoutWidget::configure(const lay::Readout* r, uint8_t* trace) {
    r_ = r;
    f_ = r ? lay::find_field(r->field) : nullptr;
    trace_ = trace;
    speed_shown_ = -1;
    trace_n_ = 0;
    trace_head_ = 0;
    trace_next_ms_ = 0;
    if (r) set_bounds(Rect{r->x, r->y, r->w, r->h});
    touch();
}

void ReadoutWidget::update(const core::state::Frame& fr, const lay::ShowCtx& c) {
    if (!r_) return;
    if (r_->style == lay::Style::Turn) {   // the whole cue, not one field
        const core::state::Nav& n = fr.nav;
        const auto ph = static_cast<core::route::Phase>(n.phase);
        const bool live = n.following && ph != core::route::Phase::Routing && ph != core::route::Phase::NoSlowRoute;
        char num[12] = "--";
        const char* unit = "";
        if (live) nav_distance(num, sizeof num, &unit, n.to_cue_ft, c.units);
        bool changed = text_.set(num);
        // The time to the turn on a line of its own, as big as the distance.
        char t[12] = "", road[24] = "";
        if (live) nav_time(t, sizeof t, n.to_cue_ft, fr.motion.best_mph);
        if (live) std::snprintf(road, sizeof road, "%.19s", n.cue_road);
        changed |= time_.set(t);
        changed |= road_.set(road);
        changed |= assign_t(unit_, unit);
        changed |= assign_t(valid_, live);
        changed |= assign_t(ink_, r_->ink);
        const int16_t lv = live ? static_cast<int16_t>(n.cue_kind * 1000 + (n.cue_turn_deg / 5) * 5 + 500) : -1;
        changed |= assign_t(level_, lv);
        if (changed) touch();
        return;
    }
    if (r_->style == lay::Style::Limit) {   // as SPEED's block: the limit, or by how much over
        const core::state::Nav& n = fr.nav;
        const bool lim = n.limit_mph != 0;
        const int over = lim ? static_cast<int>(n.limit_delta_mph) : 0;   // whole mph over
        const char* unit = "mph";
        char num[8] = "";
        if (over > 0) {
            const float by = core::units::speed_for_display(static_cast<float>(over), c.units, &unit);
            std::snprintf(num, sizeof num, "+%d", by > 99.0f ? 99 : static_cast<int>(by + 0.5f));
        } else if (lim) {
            const float at = core::units::speed_for_display(static_cast<float>(n.limit_mph), c.units, &unit);
            std::snprintf(num, sizeof num, "%d", static_cast<int>(at + 0.5f));
        }
        bool changed = text_.set(num);
        changed |= assign_t(valid_, lim);
        changed |= assign_t(lit_, over > 0);
        changed |= assign_t(ink_, r_->ink);
        if (changed) touch();
        return;
    }
    if (!f_) {   // a field this firmware does not have
        if (text_.set("?")) touch();
        return;
    }
    lay::Shown s = lay::show(*f_, fr, c, r_->decimals);
    // The live speed as a whole number, held as the built-in screens hold it.
    if (f_->id == kSpeedField || f_->id == kFusedSpeedField) {
        if (!s.valid) {
            speed_shown_ = -1;
        } else if (!std::strchr(s.text, '.')) {
            const float x = core::units::speed_for_display(static_cast<float>(s.number), c.units, nullptr);
            speed_shown_ = static_cast<int16_t>(std::lround(core::units::steady_speed(speed_shown_, x)));
            core::units::fmt_value(s.text, sizeof s.text, speed_shown_, 0, true);
        }
    }
    bool changed = text_.set(s.text);
    changed |= assign_t(unit_, s.unit);
    changed |= assign_t(valid_, s.valid);

    // Thresholds in the native unit, like the range.
    const bool below = r_->flags & lay::Readout::kBelow;
    auto past = [&](float t) { return below ? s.number <= t : s.number >= t; };
    Color ink = r_->ink;
    if ((r_->flags & lay::Readout::kAlarm) && s.valid && past(r_->alarm)) ink = color::kAlarm;
    else if ((r_->flags & lay::Readout::kWarn) && s.valid && past(r_->warn)) ink = color::kWarn;
    changed |= assign_t(ink_, ink);

    const bool lit = s.valid && ((r_->flags & (lay::Readout::kWarn | lay::Readout::kAlarm))
                                     ? ink != r_->ink : s.number != 0.0);
    changed |= assign_t(lit_, lit);

    if (const int16_t span = level_span(*r_)) {
        const float f = fraction(*r_, s.number);
        // Segments light when the value reaches their middle; the rest are
        // pixels or degrees, so the nearest step.
        const int16_t lv = !s.valid ? -1
                         : static_cast<int16_t>(r_->style == lay::Style::Segments ? f * span + 0.5f
                                                                                  : f * span);
        changed |= assign_t(level_, lv);
    } else if (r_->style == lay::Style::Play) {
        changed |= assign_t(level_, static_cast<int16_t>(s.valid ? std::lround(s.number) : -1));
    } else if (r_->style == lay::Style::Compass) {
        int deg = static_cast<int>(std::lround(s.number)) % 360;
        if (deg < 0) deg += 360;
        changed |= assign_t(level_, static_cast<int16_t>(s.valid ? deg : -1));
    }
    if (r_->style == lay::Style::Spark && trace_ && fr.t_ms >= trace_next_ms_) {
        trace_next_ms_ = fr.t_ms + kTraceStepMs;
        trace_[trace_head_] = s.valid ? static_cast<uint8_t>(fraction(*r_, s.number) * 254.0f + 0.5f)
                                      : kNoSample;
        trace_head_ = static_cast<uint8_t>((trace_head_ + 1) % kTraceLen);
        if (trace_n_ < kTraceLen) ++trace_n_;
        changed = true;
    }
    if (changed) touch();
}

void ReadoutWidget::render(Canvas& c) {
    c.fill_rect(bounds, r_ ? r_->ground : color::kBg);
    if (!r_) return;
    const lay::Readout& r = *r_;
    const char* cap = r.caption[0] ? r.caption : f_ ? f_->caption : "?";
    const bool cap_on = r.flags & lay::Readout::kCaption;
    const bool unit_on = (r.flags & lay::Readout::kUnit) && unit_ && unit_[0];
    const Color ink = valid_ ? ink_ : color::kDim;
    const Align al = r.align == 1 ? Align::Center : r.align == 2 ? Align::Right : Align::Left;
    const int16_t ax = al == Align::Center ? bounds.cx() : al == Align::Right ? bounds.right() : bounds.x;
    char t[32];
    std::snprintf(t, sizeof t, "%s", text_.s);

    switch (r.style) {
        case lay::Style::Value: {
            int16_t y = bounds.y;
            if (cap_on) {
                char cp[lay::kCaptionLen];
                std::snprintf(cp, sizeof cp, "%s", cap);
                fit(cp, bounds.w, 1);
                c.draw_text(ax, y, cp, color::kDim, 1, al);
                y = static_cast<int16_t>(y + c.text_height(1) + 4);
            }
            const int16_t uw = unit_on ? static_cast<int16_t>(c.text_width(unit_, 1) + 6) : 0;
            fit(t, static_cast<int16_t>(bounds.w - uw), r.scale);
            int16_t vx = ax;
            const int16_t tw = c.text_width(t, r.scale);
            // The value and its unit are one line, aligned as a whole.
            if (al == Align::Center) vx = static_cast<int16_t>(bounds.cx() - (tw + uw) / 2);
            else if (al == Align::Right) vx = static_cast<int16_t>(bounds.right() - tw - uw);
            c.draw_text(vx, y, t, ink, r.scale, Align::Left);
            if (unit_on) {
                c.draw_text(static_cast<int16_t>(vx + tw + 6),
                            static_cast<int16_t>(y + c.text_height(r.scale) - c.text_height(1)),
                            unit_, color::kDim, 1, Align::Left);
            }
            return;
        }
        case lay::Style::Big: {
            fit(t, bounds.w, r.scale);
            const int16_t th = c.text_height(r.scale);
            const bool under = unit_on && bounds.h >= th + 6 + c.text_height(2);
            const int16_t block = static_cast<int16_t>(th + (under ? 6 + c.text_height(2) : 0));
            const int16_t y = static_cast<int16_t>(bounds.cy() - block / 2);
            c.draw_text(bounds.cx(), y, t, ink, r.scale, Align::Center);
            if (under) c.draw_text(bounds.cx(), static_cast<int16_t>(y + th + 6), unit_, color::kDim, 2, Align::Center);
            return;
        }
        case lay::Style::Text: {
            fit(t, bounds.w, r.scale);
            const int16_t y = static_cast<int16_t>(bounds.cy() - c.text_height(r.scale) / 2);
            c.draw_text(ax, y, t, ink, r.scale, al);
            return;
        }
        case lay::Style::Bar: {
            c.fill_rect(bounds, color::kPanel);
            c.draw_rect(bounds, color::kGrid);
            if (level_ < 0) {
                c.draw_text(bounds.cx(), static_cast<int16_t>(bounds.cy() - 3), "--", color::kDim, 1, Align::Center);
                return;
            }
            const Rect in = bounds.inset(2);
            const int16_t w = static_cast<int16_t>(static_cast<int32_t>(in.w) * level_ / (bounds.w ? bounds.w : 1));
            if (w > 0) c.fill_rect(Rect{in.x, in.y, w, in.h}, ink_);
            return;
        }
        case lay::Style::Gauge: {
            // A circle of radius r spans 2r + 1 pixels: (side - 1) / 2 keeps
            // it inside the box, which is all a repaint clears.
            const int16_t rad = static_cast<int16_t>(((bounds.w < bounds.h ? bounds.w : bounds.h) - 1) / 2);
            const int16_t th = static_cast<int16_t>(rad / 5 > 2 ? rad / 5 : 2);
            const int16_t cx = bounds.cx(), cy = bounds.cy();
            c.fill_arc(cx, cy, rad, static_cast<int16_t>(rad - th), kGaugeStart,
                       kGaugeStart + kGaugeSweep, color::kGrid);
            if (level_ > 0) {
                c.fill_arc(cx, cy, rad, static_cast<int16_t>(rad - th), kGaugeStart,
                           kGaugeStart + kGaugeSweep * level_ / 240.0f, ink_);
            }
            fit(t, static_cast<int16_t>(2 * (rad - th) - 4), r.scale);
            const int16_t h = c.text_height(r.scale);
            c.draw_text(cx, static_cast<int16_t>(cy - h / 2), t, ink, r.scale, Align::Center);
            if (cap_on) {
                char cp[lay::kCaptionLen];
                std::snprintf(cp, sizeof cp, "%s", cap);
                fit(cp, static_cast<int16_t>(2 * (rad - th)), 1);
                c.draw_text(cx, static_cast<int16_t>(cy + h / 2 + 4), cp, color::kDim, 1, Align::Center);
            }
            if (unit_on) c.draw_text(cx, static_cast<int16_t>(cy - h / 2 - c.text_height(1) - 4), unit_,
                                     color::kDim, 1, Align::Center);
            return;
        }
        case lay::Style::Lamp: {
            const int16_t d = bounds.h < bounds.w ? bounds.h : bounds.w;
            const int16_t rad = static_cast<int16_t>((d - 1) / 2);   // 2r + 1 pixels: inside the box
            const int16_t cx = static_cast<int16_t>(bounds.x + rad);
            const int16_t cy = bounds.cy();
            c.fill_circle(cx, cy, rad, lit_ ? ink_ : color::kPanel);
            c.draw_circle(cx, cy, rad, color::kGrid);
            if (cap_on && bounds.w > d + 8) {
                char cp[lay::kCaptionLen];
                std::snprintf(cp, sizeof cp, "%s", cap);
                fit(cp, static_cast<int16_t>(bounds.w - d - 6), 1);
                c.draw_text(static_cast<int16_t>(bounds.x + d + 6),
                            static_cast<int16_t>(cy - c.text_height(1) / 2), cp,
                            lit_ ? color::kText : color::kDim, 1, Align::Left);
            }
            return;
        }
        case lay::Style::Spark: {
            c.fill_rect(bounds, color::kPanel);
            if (!trace_ || trace_n_ < 2) return;
            const int n = trace_n_ < bounds.w ? trace_n_ : bounds.w;
            const int16_t top = static_cast<int16_t>(bounds.y + 1);
            const int16_t hgt = static_cast<int16_t>(bounds.h - 3);
            int16_t px = -1, py = -1;
            for (int i = 0; i < n; ++i) {
                // Newest at the right edge.
                const int k = (trace_head_ - n + i + kTraceLen) % kTraceLen;
                const uint8_t sample = trace_[k];
                const int16_t x = static_cast<int16_t>(bounds.right() - 1 - (n - 1 - i) * (bounds.w - 1) / (n - 1));
                if (sample == kNoSample) { px = -1; continue; }
                const int16_t y = static_cast<int16_t>(top + hgt - sample * hgt / 254);
                if (px >= 0) c.draw_line(px, py, x, y, ink_);
                px = x;
                py = y;
            }
            return;
        }
        case lay::Style::VBar: {
            c.fill_rect(bounds, color::kPanel);
            c.draw_rect(bounds, color::kGrid);
            if (level_ < 0) {
                c.draw_text(bounds.cx(), static_cast<int16_t>(bounds.cy() - 3), "--", color::kDim, 1, Align::Center);
                return;
            }
            const Rect in = bounds.inset(2);
            const int16_t h = static_cast<int16_t>(static_cast<int32_t>(in.h) * level_ / (bounds.h ? bounds.h : 1));
            if (h > 0) c.fill_rect(Rect{in.x, static_cast<int16_t>(in.bottom() - h), in.w, h}, ink_);
            return;
        }
        case lay::Style::Segments: {
            const int n = segment_count(r);
            const bool vert = segments_vertical(r);
            const int along = vert ? bounds.h : bounds.w;
            const int gap = along / n >= 8 ? 2 : 1;
            for (int i = 0; i < n; ++i) {
                // Segment i covers [a0, a1) along the bar, from lo's end.
                const int a0 = along * i / n, a1 = along * (i + 1) / n - gap;
                const double v = r.lo + (r.hi - r.lo) * (i + 0.5) / n;
                const Color on = zone_color(r, v, r.ink);
                const Color fill = level_ > i ? on : color::kPanel;
                const Rect seg = vert ? Rect{bounds.x, static_cast<int16_t>(bounds.bottom() - a1), bounds.w,
                                             static_cast<int16_t>(a1 - a0)}
                                      : Rect{static_cast<int16_t>(bounds.x + a0), bounds.y,
                                             static_cast<int16_t>(a1 - a0), bounds.h};
                c.fill_rect(seg, fill);
            }
            return;
        }
        case lay::Style::Dial: {
            const int16_t rad = static_cast<int16_t>((bounds.w < bounds.h ? bounds.w : bounds.h) / 2 - 1);
            if (rad < 8) return;
            const int16_t cx = bounds.cx(), cy = bounds.cy();
            const float span = r.hi - r.lo;
            auto deg_of = [&](double v) {
                float f = static_cast<float>((v - r.lo) / span);
                f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
                return kGaugeStart + kGaugeSweep * f;
            };
            // The scale, then its warn and alarm stretches over it.
            const int16_t band = static_cast<int16_t>(rad / 14 > 2 ? rad / 14 : 2);
            c.fill_arc(cx, cy, rad, static_cast<int16_t>(rad - 1), kGaugeStart, kGaugeStart + kGaugeSweep, color::kGrid);
            const bool below = r.flags & lay::Readout::kBelow;
            auto zone = [&](float from, float to, Color col) {
                const float a = deg_of(below ? r.lo : from), b = deg_of(below ? from : to);
                if (b > a) c.fill_arc(cx, cy, rad, static_cast<int16_t>(rad - band), a, b, col);
            };
            if (r.flags & lay::Readout::kWarn)
                zone(r.warn, (r.flags & lay::Readout::kAlarm) ? r.alarm : r.hi, color::kWarn);
            if (r.flags & lay::Readout::kAlarm) zone(r.alarm, r.hi, color::kAlarm);
            // Six intervals, a minor tick between majors.
            const int16_t major = static_cast<int16_t>(rad / 6 > 4 ? rad / 6 : 4);
            for (int k = 0; k <= 12; ++k) {
                const float a = kGaugeStart + kGaugeSweep * k / 12.0f;
                const float in = static_cast<float>(rad - (k % 2 ? major / 2 : major));
                c.draw_line(polar_x(cx, a, rad - 1.0f), polar_y(cy, a, rad - 1.0f), polar_x(cx, a, in),
                            polar_y(cy, a, in), k % 2 ? color::kGrid : color::kDim);
            }
            const int16_t th = c.text_height(r.scale);
            const int16_t vy = static_cast<int16_t>(cy + rad / 3);
            fit(t, static_cast<int16_t>(rad + rad / 2), r.scale);
            c.draw_text(cx, vy, t, ink, r.scale, Align::Center);
            if (unit_on) c.draw_text(cx, static_cast<int16_t>(vy + th + 3), unit_, color::kDim, 1, Align::Center);
            if (cap_on) {
                char cp[lay::kCaptionLen];
                std::snprintf(cp, sizeof cp, "%s", cap);
                fit(cp, rad, 1);
                c.draw_text(cx, static_cast<int16_t>(cy - rad / 2), cp, color::kDim, 1, Align::Center);
            }
            if (level_ >= 0) {
                const float a = kGaugeStart + kGaugeSweep * level_ / 240.0f;
                needle(c, cx, cy, a, static_cast<float>(rad - major - 2), rad / 7.0f,
                       rad / 28.0f > 1.5f ? rad / 28.0f : 1.5f, ink_);
            }
            c.fill_circle(cx, cy, static_cast<int16_t>(rad / 12 > 2 ? rad / 12 : 2), color::kGrid);
            return;
        }
        case lay::Style::Center: {
            c.fill_rect(bounds, color::kPanel);
            c.draw_rect(bounds, color::kGrid);
            const Rect in = bounds.inset(2);
            // Zero if lo..hi spans it, else lo.
            const float zf = fraction(r, 0.0);
            const int16_t zx = static_cast<int16_t>(in.x + static_cast<int32_t>(in.w) * zf);
            if (level_ >= 0) {
                const int16_t vx = static_cast<int16_t>(in.x + static_cast<int32_t>(in.w) * level_ / (bounds.w ? bounds.w : 1));
                const int16_t x0 = vx < zx ? vx : zx, x1 = vx < zx ? zx : vx;
                if (x1 > x0) c.fill_rect(Rect{x0, in.y, static_cast<int16_t>(x1 - x0), in.h}, ink_);
            } else {
                c.draw_text(bounds.cx(), static_cast<int16_t>(bounds.cy() - 3), "--", color::kDim, 1, Align::Center);
            }
            c.fill_rect(Rect{zx, bounds.y, 1, bounds.h}, color::kText);
            return;
        }
        case lay::Style::Badge: {
            const int16_t rad = static_cast<int16_t>(bounds.h / 2 < 12 ? bounds.h / 2 : 12);
            c.fill_round_rect(bounds, rad, valid_ ? ink_ : color::kPanel);
            // The text in the readout's ground, so a pill on a dark screen reads
            // dark-on-bright; if those are the same colour, the screen's black.
            const Color fg = !valid_ ? color::kDim : r.ground != ink_ ? r.ground : color::kBg;
            fit(t, static_cast<int16_t>(bounds.w - 2 * rad), r.scale);
            c.draw_text(bounds.cx(), static_cast<int16_t>(bounds.cy() - c.text_height(r.scale) / 2), t, fg, r.scale,
                        Align::Center);
            return;
        }
        case lay::Style::Turn: {
            // Wide: the arrow in a square on the left, the distance and road
            // beside it. Otherwise the arrow on top, the words under it.
            const int16_t th = c.text_height(r.scale), gap = 4;
            const bool timed = time_.s[0] != '\0';
            const int16_t time_h = timed ? static_cast<int16_t>(th + gap) : 0;
            const int16_t words = static_cast<int16_t>(th + gap + time_h + c.text_height(1));
            const bool beside = bounds.w >= bounds.h + 40;
            const bool under = !beside && bounds.h - words - gap >= 20;
            Rect ar = bounds;
            if (beside) ar.w = bounds.h;
            else if (under) ar.h = static_cast<int16_t>(bounds.h - words - gap);
            // A square a little inside: the arrowhead reaches past the
            // middle-to-top distance of a box as tall as it is wide.
            const int16_t sq = static_cast<int16_t>((ar.w < ar.h ? ar.w : ar.h) * 7 / 8);
            const Rect in{static_cast<int16_t>(ar.cx() - sq / 2), static_cast<int16_t>(ar.cy() - sq / 2), sq, sq};
            if (valid_) draw_turn(c, in, static_cast<uint8_t>(level_ / 1000),
                                  static_cast<int16_t>(level_ % 1000 - 500), ink_, r.ground);
            if (!beside && !under) return;
            const int16_t tx = beside ? static_cast<int16_t>(ar.right() + gap) : bounds.x;
            const int16_t tw = static_cast<int16_t>(bounds.right() - tx);
            const int16_t ty = beside ? static_cast<int16_t>(bounds.cy() - words / 2) : static_cast<int16_t>(ar.bottom() + gap);
            const int16_t ux = unit_on ? static_cast<int16_t>(c.text_width(unit_, 1) + 6) : 0;
            fit(t, static_cast<int16_t>(tw - ux), r.scale);
            const int16_t nw = c.text_width(t, r.scale);
            const int16_t nx = beside ? tx : static_cast<int16_t>(bounds.cx() - (nw + ux) / 2);
            c.draw_text(nx, ty, t, ink, r.scale, Align::Left);
            if (unit_on) c.draw_text(static_cast<int16_t>(nx + nw + 6), static_cast<int16_t>(ty + th - c.text_height(1)),
                                     unit_, color::kDim, 1, Align::Left);
            if (timed) {
                char tt[12];
                std::snprintf(tt, sizeof tt, "%s", time_.s);
                fit(tt, tw, r.scale);
                c.draw_text(beside ? tx : bounds.cx(), static_cast<int16_t>(ty + th + gap), tt, ink, r.scale,
                            beside ? Align::Left : Align::Center);
            }
            char road[24];
            std::snprintf(road, sizeof road, "%s", road_.s);
            fit(road, tw, 1);
            c.draw_text(beside ? tx : bounds.cx(), static_cast<int16_t>(ty + th + gap + time_h), road, color::kText, 1,
                        beside ? Align::Left : Align::Center);
            return;
        }
        case lay::Style::Play: {
            // media.state: 1 playing, 2 paused, else stopped.
            const int16_t sq = static_cast<int16_t>((bounds.w < bounds.h ? bounds.w : bounds.h) * 3 / 4);
            const int16_t x0 = static_cast<int16_t>(bounds.cx() - sq / 2), y0 = static_cast<int16_t>(bounds.cy() - sq / 2);
            if (level_ == 1) {
                c.fill_triangle(x0, y0, x0, static_cast<int16_t>(y0 + sq), static_cast<int16_t>(x0 + sq),
                                static_cast<int16_t>(y0 + sq / 2), ink_);
            } else if (level_ == 2) {
                const int16_t bw = static_cast<int16_t>(sq / 3);
                c.fill_rect(Rect{x0, y0, bw, sq}, ink_);
                c.fill_rect(Rect{static_cast<int16_t>(x0 + sq - bw), y0, bw, sq}, ink_);
            } else {
                const int16_t s2 = static_cast<int16_t>(sq * 3 / 4);
                c.fill_rect(Rect{static_cast<int16_t>(bounds.cx() - s2 / 2), static_cast<int16_t>(bounds.cy() - s2 / 2), s2, s2},
                            color::kDim);
            }
            return;
        }
        case lay::Style::Limit: {
            // Blank with no limit. Over: the whole box amber, its words dark.
            if (!valid_) return;
            if (lit_) c.fill_rect(bounds, color::kWarn);
            const Color fg = lit_ ? color::kBg : ink_;
            const int16_t th = c.text_height(r.scale), ch = c.text_height(1), gap = 4;
            const bool words = bounds.h >= th + gap + ch;
            fit(t, bounds.w, r.scale);
            const int16_t ty = static_cast<int16_t>(bounds.cy() - (words ? th + gap + ch : th) / 2);
            c.draw_text(bounds.cx(), ty, t, fg, r.scale, Align::Center);
            if (words) c.draw_text(bounds.cx(), static_cast<int16_t>(ty + th + gap), lit_ ? "OVER" : "LIMIT",
                                   lit_ ? color::kBg : color::kDim, 1, Align::Center);
            return;
        }
        case lay::Style::Compass: {
            const int16_t rad = static_cast<int16_t>((bounds.w < bounds.h ? bounds.w : bounds.h) / 2 - 1);
            if (rad < 10) return;
            const int16_t cx = bounds.cx(), cy = bounds.cy();
            c.draw_circle(cx, cy, rad, color::kGrid);
            const float hd = level_ >= 0 ? level_ : 0.0f;
            // Heading-up: the rose turns, the lubber mark stays at the top.
            for (int k = 0; k < 12; ++k) {
                const float a = k * 30.0f - hd;
                const float in = static_cast<float>(rad - (k % 3 ? rad / 10 : rad / 6));
                c.draw_line(polar_x(cx, a, rad - 1.0f), polar_y(cy, a, rad - 1.0f), polar_x(cx, a, in),
                            polar_y(cy, a, in), k % 3 ? color::kGrid : color::kDim);
            }
            const uint8_t ls = rad >= 56 ? 2 : 1;
            const int16_t lh = c.text_height(ls);
            const float lr = static_cast<float>(rad - rad / 6 - 2 - lh);
            for (int k = 0; k < 4; ++k) {
                const float a = k * 90.0f - hd;
                c.draw_text(polar_x(cx, a, lr), static_cast<int16_t>(polar_y(cy, a, lr) - lh / 2), kPoints[k * 2],
                            k == 0 ? color::kAlarm : (level_ >= 0 ? color::kText : color::kDim), ls, Align::Center);
            }
            const int16_t m = static_cast<int16_t>(rad / 8 > 4 ? rad / 8 : 4);
            c.fill_triangle(cx, static_cast<int16_t>(cy - rad + 1), static_cast<int16_t>(cx - m),
                            static_cast<int16_t>(cy - rad - 1 + m + m / 2), static_cast<int16_t>(cx + m),
                            static_cast<int16_t>(cy - rad - 1 + m + m / 2), ink_);
            // In the middle: the point of the compass, the degrees under it.
            char pt[12];
            if (level_ >= 0) std::snprintf(pt, sizeof pt, "%s", kPoints[((level_ + 22) % 360) / 45]);
            else std::snprintf(pt, sizeof pt, "--");
            const int16_t th = c.text_height(r.scale);
            c.draw_text(cx, static_cast<int16_t>(cy - th / 2 - (unit_on || cap_on ? 5 : 0)), pt, ink, r.scale,
                        Align::Center);
            if (level_ >= 0 && (unit_on || cap_on)) {
                char dg[8];
                std::snprintf(dg, sizeof dg, "%d", level_);
                c.draw_text(cx, static_cast<int16_t>(cy + th / 2), dg, color::kDim, 1, Align::Center);
            }
            return;
        }
        case lay::Style::kCount:
            return;
    }
}

// --- CustomScreen ----------------------------------------------------------------

void CustomScreen::set_deck(const lay::Deck* d, uint8_t index) {
    deck_ = d;
    index_ = index;
    screen_ = d && index < d->screen_count ? &d->screens[index] : nullptr;
}

const char* CustomScreen::name() const { return screen_ ? screen_->name : "CUSTOM"; }

bool CustomScreen::wants_title() const {
    return !screen_ || (screen_->flags & lay::Screen::kTitle);
}

void CustomScreen::enter(Canvas&) {
    n_ = 0;
    armed_ = false;
    if (!screen_) return;
    int spark = 0;
    for (int i = 0; i < screen_->readout_n && n_ < lay::kMaxReadoutsPerScreen; ++i) {
        const lay::Readout* r = &deck_->readouts[screen_->readout_first + i];
        uint8_t* trace = nullptr;
        if (r->style == lay::Style::Spark && spark < lay::kMaxSparksPerScreen) trace = traces_[spark++];
        ro_[n_].configure(r, trace);
        list_[n_] = &ro_[n_];
        ++n_;
    }
}

void CustomScreen::update(const core::state::Frame& f) {
    lay::ShowCtx c;
    c.units = units();
    if (has_ctx() && ctx().settings) {
        c.tz_offset_h = ctx().settings->tz_offset_h;
        c.clock_12h = ctx().settings->clock_12h;
    }
    for (uint8_t i = 0; i < n_; ++i) ro_[i].update(f, c);
}

void CustomScreen::draw_background(Canvas& c) {
    if (!screen_) {
        c.draw_text(kScreenW / 2, 150, "NO SUCH SCREEN", color::kDim, 2, Align::Center);
        return;
    }
    const int16_t top = wants_title() ? lay::kTitleH : 0;
    c.fill_rect(Rect{0, top, kScreenW, static_cast<int16_t>(kScreenH - top)}, screen_->background);
    for (int i = 0; i < screen_->chrome_n; ++i) {
        const lay::Chrome& e = deck_->chrome[screen_->chrome_first + i];
        const Rect box{e.x, e.y, e.w, e.h};
        const int16_t rad = static_cast<int16_t>((e.w < e.h ? e.w : e.h) / 2);
        switch (e.shape) {
            case lay::Shape::Line:
                c.draw_line(e.x, e.y, static_cast<int16_t>(e.x + e.w), static_cast<int16_t>(e.y + e.h), e.color);
                break;
            case lay::Shape::Rect:          c.draw_rect(box, e.color); break;
            case lay::Shape::FillRect:      c.fill_rect(box, e.color); break;
            case lay::Shape::RoundRect:     c.draw_round_rect(box, e.radius, e.color); break;
            case lay::Shape::FillRoundRect: c.fill_round_rect(box, e.radius, e.color); break;
            case lay::Shape::Circle:        c.draw_circle(box.cx(), box.cy(), rad, e.color); break;
            case lay::Shape::Disc:          c.fill_circle(box.cx(), box.cy(), rad, e.color); break;
            case lay::Shape::Arc: {
                float a0 = e.a0, a1 = e.a1;
                while (a0 < 0.0f) { a0 += 360.0f; a1 += 360.0f; }
                const int16_t inner = static_cast<int16_t>(rad - (e.radius ? e.radius : 1));
                c.fill_arc(box.cx(), box.cy(), rad, inner > 0 ? inner : 0, a0, a1, e.color);
                break;
            }
            case lay::Shape::Triangle:
                c.fill_triangle(e.x, e.y, static_cast<int16_t>(e.x + e.w), static_cast<int16_t>(e.y + e.h),
                                e.x3, e.y3, e.color);
                break;
            case lay::Shape::Text: {
                const Align al = e.align == 1 ? Align::Center : e.align == 2 ? Align::Right : Align::Left;
                c.draw_text(e.x, e.y, e.text, e.color, e.scale, al);
                break;
            }
            case lay::Shape::Icon:
                if (e.icon >= lay::kUserImage) {
                    const lay::Image& im = deck_->images[e.icon - lay::kUserImage];
                    c.draw_bitmap(e.x, e.y, deck_->image_bits + im.offset, im.w, im.h, e.color);
                } else if (const icon::Bitmap* b = builtin_icon(e.icon)) {
                    c.draw_bitmap(e.x, e.y, b->bits, b->w, b->h, e.color);
                }
                break;
            case lay::Shape::kCount:
                break;
        }
    }
}

bool CustomScreen::handle(const core::nav::InputEvent& e) {
    using core::nav::Button;
    using core::nav::Press;
    const bool short_e = e.button == Button::E && e.press == Press::Short;
    if (!short_e) {
        armed_ = false;   // any other button cancels a half-confirmed action
        return false;
    }
    const core::config::ConfigItem* it =
        screen_ && screen_->e_action ? core::config::find(screen_->e_action) : nullptr;
    if (!it || it->kind != core::config::Kind::Action) return false;
    if (it->confirm && !armed_) {
        armed_ = true;
        std::snprintf(prompt_, sizeof prompt_, "E AGAIN: %s", it->label);
        for (char* p = prompt_; *p; ++p) {
            if (*p >= 'a' && *p <= 'z') *p = static_cast<char>(*p - 'a' + 'A');
        }
        return true;
    }
    armed_ = false;
    post(core::state::Command(it->action));
    return true;
}

WidgetList CustomScreen::widgets() { return {list_, n_}; }

const char* CustomScreen::widget_name(size_t i) const {
    if (i >= n_ || !ro_[i].bounds.w) return nullptr;
    const lay::Readout& r = deck_->readouts[screen_->readout_first + i];
    const lay::FieldDef* f = lay::find_field(r.field);
    return f ? f->path : nullptr;
}

}  // namespace ui
