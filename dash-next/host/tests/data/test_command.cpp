#include <cstring>
#include <initializer_list>
#include "command.h"
#include "test.h"
using namespace dash;

static Words words(const char* s) {
    static char b[128];
    strcpy(b, s);
    return split_words(b);
}
TEST(command_words) {
    Words w = words("  sim\t9000  x \r\n");
    CHECK(w.n == 3 && !strcmp(w.v[1], "9000") && !strcmp(w.v[2], "x"));
    CHECK(words("").n == 0 && words("a b c d e f g h i j").n == Words::MAX);
}
TEST(command_sim_lap) {
    int32_t mph;
    TestSignal s;
    CHECK(parse_sim_lap(words("sim lap 90"), mph) && mph == 90 && parse_sim_lap(words("sim lap 0"), mph) && mph == 0);
    CHECK(!parse_sim_lap(words("sim lap"), mph) && !parse_sim_lap(words("sim lap -1"), mph) && !parse_sim_lap(words("sim lap 201"), mph));
    CHECK(!parse_sim_lap(words("sim 90 30"), mph) && !parse_sim(words("sim lap 90"), s));
}
TEST(command_sim) {
    TestSignal s;
    CHECK(parse_sim(words("sim 9000 second 30 31"), s) && s.rpm == 9000 && s.second_edge && s.front_mph == 30 && s.rear_mph == 31);
    CHECK(parse_sim(words("sim 5000 20"), s) && !s.second_edge && s.front_mph == 20 && s.rear_mph == 0);
    CHECK(parse_sim(words("sim off"), s) && s.rpm == 0);
    CHECK(parse_sim(words("sim sweep 5500 9500 second 30 31"), s) && s.rpm == 5500 && s.to_rpm == 9500 && s.second_edge && s.rear_mph == 31);
    CHECK(parse_sim(words("sim 5000"), s) && s.to_rpm == 0);
    for (const char* bad : {"sim sweep", "sim sweep 5000", "sim sweep 100 5000", "sim sweep 5000 0", "sim sweep 5000 second", "sim", "sim x", "sim -1", "sim 99999", "sim 100 second 1 2 3", "sim 100 abc", "sim 100 999"})
        CHECK(!parse_sim(words(bad), s));
}
TEST(command_btn_and_set) {
    Button b;
    uint32_t ms;
    CHECK(parse_btn(words("btn c 700"), b, ms) && b == Button::C && ms == 700);
    CHECK(parse_btn(words("btn A"), b, ms) && b == Button::A && ms == 60);
    CHECK(!parse_btn(words("btn F"), b, ms) && !parse_btn(words("btn AB"), b, ms) && !parse_btn(words("btn A 0"), b, ms));
    SetId id;
    int32_t v;
    CHECK(parse_set(words("set log_hz 50"), id, v) && id == SetId::log_hz && v == 50);
    CHECK(!parse_set(words("set nope 5"), id, v) && !parse_set(words("set log_hz 5x"), id, v));
    CHECK(!parse_set(words("set log_hz 99999999999"), id, v));
}
