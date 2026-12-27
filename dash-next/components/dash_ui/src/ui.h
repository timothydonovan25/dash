// The whole display logic without a panel: events and topics in, damaged rectangles and strips out.
// The UI task and the host tools run this same code. One task only.
#pragma once
#include "alerts.h"
#include "model.h"
#include "nav.h"
#include "popups.h"

namespace dash {
class Ui {
public:
    void button(const ButtonEvent& e);      // acts on the screen; update() then shows it
    void update(int64_t now_us);            // reads the topics and adds what changed to damage
    void render(Canvas& c) const { scene_[front_].render(c); }
    Damage damage;

    // When the newest damaged values were made, for the probes: valid for rectangles with that tag.
    int64_t rpm_us = 0, speed_us = 0, button_us = 0;

    Model model;
    Nav nav;
    Alerts alerts;
    Popups popups;
    const Scene& scene() const { return scene_[front_]; }
private:
    void check_alerts();
    void intro();
    void calibration_button(NavResult::Kind k, GearCalState::Phase p);
    Scene scene_[2];
    int front_ = 0;
    bool all_ = true, forced_ = true;       // redraw everything; rebuild a slow screen now
    bool was_recording_ = false;
    enum class Intro : uint8_t { Waiting /* for the settings */, Splash, Sweep, Done } intro_ = Intro::Waiting;
    int64_t intro_us_ = 0;                  // start of the present part
    bool rpm_faked_ = false;                // the last picture had a rev bar that is not the engine's
    int64_t next_slow_us_ = 0, pressed_us_ = 0;
};
void build_screen(Scene& s, const Model& m, const Nav& n, const Alerts& a);   // screens.cpp
}  // namespace dash
