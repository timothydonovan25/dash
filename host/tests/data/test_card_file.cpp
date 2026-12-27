#include "synth/card.h"
#include "test.h"
using namespace dash;
using synth::Card;

namespace {
CardJob::State run(Card& c, CardJob::Op op, std::string& data) {
    CardJob j{};
    j.op = op;
    strcpy(j.path, "dn/track03.bin");
    char buf[64];
    memcpy(buf, data.data(), data.size());
    j.buf = buf, j.bytes = op == CardJob::Read ? sizeof buf : uint32_t(data.size());
    const auto r = run_card_job(j, c);
    if (op == CardJob::Read && r == CardJob::Ok) data.assign(buf, j.bytes);
    return r;
}
}  // namespace

TEST(card_file_write_read_remove) {
    Card c;
    std::string a = "first", b = "second one", got;
    CHECK(run(c, CardJob::Read, got) == CardJob::NotFound);
    CHECK(run(c, CardJob::Write, a) == CardJob::Ok && run(c, CardJob::Read, got) == CardJob::Ok && got == a);
    CHECK(run(c, CardJob::Write, b) == CardJob::Ok && run(c, CardJob::Read, got) == CardJob::Ok && got == b);
    CHECK(c.file.size() == 1);
    c.file["dn/track03.bin.new"] = {1, 2};
    CHECK(run(c, CardJob::Remove, a) == CardJob::Ok && c.file.empty() && run(c, CardJob::Remove, a) == CardJob::Ok);
}
TEST(card_file_power_cut_at_every_step) {
    std::string old = "the old content", fresh = "the new content, longer", got;
    for (int first = 0; first < 12; first++) for (int second = 0; second < 12; second++) {
        Card c;                                           // cut in one write, then in the next: never without a good copy
        CHECK(run(c, CardJob::Write, old) == CardJob::Ok);
        for (const int cut : {first, second}) {
            c.steps_left = cut;
            const auto r = run(c, CardJob::Write, fresh);
            c.steps_left = 1 << 30;
            CHECK(run(c, CardJob::Read, got) == CardJob::Ok);
            CHECK(got == fresh || (r != CardJob::Ok && got == old));
        }
    }
    for (int cut = 0; cut < 3; cut++) {
        Card c;
        run(c, CardJob::Write, old);
        c.file["dn/track03.bin.new"] = {1, 2};
        c.steps_left = cut;
        run(c, CardJob::Remove, old);
        c.steps_left = 1 << 30;
        const auto r = run(c, CardJob::Read, got);
        CHECK(r == CardJob::NotFound || got == old);
    }
}
TEST(card_file_pulled_out) {
    Card c;
    c.steps_left = 0;
    std::string s = "x";
    CHECK(run(c, CardJob::Read, s) == CardJob::Failed && run(c, CardJob::Write, s) == CardJob::Failed && run(c, CardJob::Remove, s) == CardJob::Failed);
}
