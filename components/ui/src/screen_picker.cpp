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
    n_ = 1;
    // Under the Wi-Fi row, while the list ends there: the join line, its
    // status and the QR, laid as on UPDATE. The table stops at its last row
    // so its clear never reaches them.
    const uint8_t rows = src_ ? src_->picker_rows() : 0;
    const int wifi = src_ ? src_->picker_wifi_row() : -1;
    constexpr int16_t kLine = 7 * 2 + 6;   // Table's row at scale 2
    const int16_t y = static_cast<int16_t>(kPickTable.y + rows * kLine + 6);
    constexpr int16_t kBottom = 284;       // the hint line is at 292
    if (wifi >= 0 && wifi + 1 == rows && y + 40 <= kBottom) {
        table_.set_bounds(Rect{kPickTable.x, kPickTable.y, kPickTable.w,
                               static_cast<int16_t>(rows * kLine)});
        wifi_join_.set_bounds(Rect{14, y, 350, 16});
        wifi_join_.configure("", color::kText, 2, Align::Left);
        wifi_info_.set_bounds(Rect{14, static_cast<int16_t>(y + 22), 350, 10});
        wifi_info_.configure("", color::kDim, 1, Align::Left);
        // 3 px a module where it fits, 2 where it must; smaller no phone reads.
        int16_t side = static_cast<int16_t>(kBottom - y);
        if (side > 99) side = 99;
        if (side < 66) side = 0;
        wifi_qr_.set_bounds(Rect{367, y, 99, side});
        list_[n_++] = &wifi_join_;
        list_[n_++] = &wifi_info_;
        list_[n_++] = &wifi_qr_;
    }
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

void PickerScreen::update(const core::state::Frame& f) {
    fill();   // the shortcuts' states (Wi-Fi on or off); Table sends only what changed
    if (n_ == 1) return;
    char join_line[48];
    char info_line[64];
    char qr_text[core::qr::kMaxBytes + 1];
    wifi_lines(f.wifi, join_line, sizeof join_line, info_line, sizeof info_line, qr_text,
               sizeof qr_text);
    wifi_join_.set_text(join_line);
    wifi_info_.set_text(info_line);
    wifi_qr_.set_text(qr_text);
}

void PickerScreen::draw_background(Canvas& c) {
    c.draw_text(14, 292, "C/D move   E go   B back   < is where you were",
                theme::secondary, 1, Align::Left);
}

WidgetList PickerScreen::widgets() { return WidgetList{list_, n_}; }

}  // namespace ui
