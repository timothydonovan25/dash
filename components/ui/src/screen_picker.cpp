// GO TO: every place the dash can show, in one list (ui::App, long B).
#include "ui/screens.hpp"
#include "ui/theme.hpp"

namespace ui {

namespace {
constexpr Rect kPickTable{14, 36, 452, 246};
}  // namespace

void PickerScreen::enter(Canvas&) {
    table_.set_bounds(kPickTable);
    table_.configure(kVisible, 2);
    list_[0] = &table_;
    fill();
}

void PickerScreen::set_cursor(uint8_t i) {
    const uint8_t n = src_ ? src_->picker_rows() : 0;
    cursor_ = n ? static_cast<uint8_t>(i % n) : 0;
    // The window follows the cursor, a row of context kept above and below
    // it where there is one: Table holds twelve rows, the list up to 99.
    if (cursor_ < first_ + 1) first_ = cursor_ > 0 ? static_cast<uint8_t>(cursor_ - 1) : 0;
    if (cursor_ + 2 > first_ + kVisible) first_ = static_cast<uint8_t>(cursor_ + 2 - kVisible);
    if (n <= kVisible) first_ = 0;
    else if (first_ + kVisible > n) first_ = static_cast<uint8_t>(n - kVisible);
    fill();
}

void PickerScreen::fill() {
    const uint8_t n = src_ ? src_->picker_rows() : 0;
    const uint8_t shown = static_cast<uint8_t>(n - first_ < kVisible ? n - first_ : kVisible);
    for (uint8_t r = 0; r < shown; ++r) {
        char left[20], right[24];
        left[0] = right[0] = '\0';
        src_->picker_row(static_cast<uint8_t>(first_ + r), left, sizeof left, right, sizeof right);
        table_.set_row(r, left, right);
    }
    table_.set_row_count(shown);
    table_.set_focus(cursor_ - first_);
}

void PickerScreen::update(const core::state::Frame&) {
    fill();   // the shortcuts' states (Wi-Fi on or off); Table sends only what changed
}

void PickerScreen::draw_background(Canvas& c) {
    c.draw_text(14, 292, "C/D move   E go   B back   < is where you were",
                theme::secondary, 1, Align::Left);
}

WidgetList PickerScreen::widgets() { return WidgetList{list_, 1}; }

}  // namespace ui
