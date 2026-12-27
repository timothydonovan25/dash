#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
#include "scene.h"
#include "test.h"
using namespace dash;

TEST(damage_merges_only_when_cheaper) {
    Damage d;
    d.add(box(0, 0, 10, 10));
    d.add(box(400, 300, 10, 10));
    CHECK(d.size() == 2);
    d.add(box(10, 0, 10, 10));                      // next to the first
    CHECK(d.size() == 2 && d[0].r == box(0, 0, 20, 10));
    d.add(box(2, 2, 3, 3), TAG_RPM);                // inside it: the tag must survive
    CHECK(d.size() == 2 && d[0].tags == TAG_RPM);
    d.add(box(-50, -50, 20, 20));                   // off screen
    CHECK(d.size() == 2);
    d.add(SCREEN);
    CHECK(d.size() == 1 && d[0].r == SCREEN);
}
TEST(damage_never_loses_a_rectangle) {
    srand(1);
    for (int round = 0; round < 50; round++) {
        Damage d;
        std::vector<Rect> in;
        for (int i = 0; i < 60; i++) {              // far more than it can hold apart
            in.push_back(box(rand() % 470, rand() % 310, 1 + rand() % 20, 1 + rand() % 20));
            d.add(in.back());
        }
        std::vector<char> hit(SCREEN_W * SCREEN_H);
        for (Dirty x; d.pop(x);)
            for (int y = x.r.y0; y < x.r.y1; y++) for (int c = x.r.x0; c < x.r.x1; c++) hit[y * SCREEN_W + c] = 1;
        bool all = true;
        for (const Rect& i : in) {
            const Rect r = intersect(i, SCREEN);
            for (int y = r.y0; y < r.y1; y++) for (int c = r.x0; c < r.x1; c++) all &= hit[y * SCREEN_W + c];
        }
        CHECK(all);
    }
}
TEST(changed_digit_damages_only_its_cell) {
    auto a = std::make_unique<Scene>(), b = std::make_unique<Scene>();
    a->text(FONT_HUGE, 344, 78, Align::Right, 0xffff, "47", TAG_SPEED);
    b->text(FONT_HUGE, 344, 78, Align::Right, 0xffff, "48", TAG_SPEED);
    Damage d;
    Scene::diff(*a, *b, d);
    CHECK(d.size() == 1 && d[0].tags == TAG_SPEED);
    CHECK(d[0].r.w() == FONT_HUGE.find('0')->advance + 2 * FONT_OVERHANG && d[0].r.x1 == 344 + FONT_OVERHANG);
}
TEST(longer_bar_damages_only_the_difference) {
    auto a = std::make_unique<Scene>(), b = std::make_unique<Scene>();
    a->fill(box(3, 35, 100, 28), 1), b->fill(box(3, 35, 120, 28), 1);
    Damage d;
    Scene::diff(*a, *b, d);
    CHECK(d.size() == 1 && d[0].r == box(103, 35, 20, 28));
    Damage e;
    Scene::diff(*a, *a, e);
    CHECK(e.empty());
}
TEST(sweep_damages_new_columns_and_wraps) {
    auto a = std::make_unique<Scene>(), b = std::make_unique<Scene>();
    static Sweep g;
    for (int i = 0; i < Sweep::N - 2; i++) g.push(5);
    a->sweep(g, 10, 100, 50, 1);
    for (int i = 0; i < 4; i++) g.push(9);
    b->sweep(g, 10, 100, 50, 1);
    Damage d;
    Scene::diff(*a, *b, d);
    CHECK(d.size() == 2);
    CHECK(d[0].r == box(10 + Sweep::N - 2, 100, 2, 50) && d[1].r == box(10, 100, 2 + Sweep::GAP, 50));
}
TEST(damage_rpm_goes_first) {
    Damage d;
    d.add({0, 278, 480, 320});                            // a popup
    d.add({3, 78, 200, 200}, TAG_SPEED);
    d.add({300, 35, 310, 63}, TAG_RPM);
    Dirty x;
    CHECK(d.pop(x) && x.tags == TAG_RPM);
    CHECK(d.pop(x) && x.tags == TAG_SPEED);
    CHECK(d.pop(x) && x.r.y0 == 278 && !d.pop(x));
}
