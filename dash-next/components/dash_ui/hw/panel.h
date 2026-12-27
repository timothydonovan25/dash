// ILI9488 over the LCD peripheral's 8080 bus. UI task only: the interrupt lands on its core.
#pragma once
#include "canvas.h"

namespace dash {
// Finds the panel (ST7365 first, then ILI9488) and gets it ready for the first frame: ~45 ms, or
// ~125 ms for the second one; 115 ms more after a warm restart.
bool panel_start();
const char* panel_name();
int64_t panel_awake_us();           // from here on the picture is stable and the backlight may go on
void panel_show();                  // waits for the last strip, then switches the display on
int panel_start_row(const Rect& r); // where to begin writing r now (scan.h). Call it after panel_buffer()
Color* panel_buffer();              // the next free strip buffer, STRIP_PX pixels; waits for the bus. Take one per panel_send()
// Queues the buffer from panel_buffer(). A new window sets the panel area; later strips continue in it.
void panel_send(const Rect& strip, bool new_window, const Rect& window);
void panel_time_frame(bool start);  // FullScreen probe: call with true before the first strip, false before the last
}  // namespace dash
