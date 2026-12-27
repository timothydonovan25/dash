#include <cstring>
#include <map>
#include <vector>
#include "sd_proto.h"
#include "sector_cache.h"
#include "test.h"
using namespace dash;

// A card at byte level, on a bus with a clock that runs with the traffic.
struct SimCard final : SdBus {
    // Behaviour under test
    bool present = true, sdhc = true, v1 = false;
    int64_t busy_us = 50, read_us = 300;
    bool cs_ends_multi = false, cs_ends_read = false;   // cards that insist on the letter of the standard
    int bad_write_crc = 0, bad_read_crc = 0;            // this many blocks get damaged on the wire
    int64_t vanish_at = -1;                             // pulled out after this many data bytes
    int64_t long_busy_block = -1, long_busy_us = 0;

    std::map<uint32_t, std::vector<uint8_t>> disk;
    int64_t t_ns = 0, hold_start = 0, max_hold_ns = 0, max_busy = 0;
    int64_t data_bytes = 0;
    int multi_cmds = 0, single_cmds = 0, holds = 0, overlong = 0;

    // Card state
    bool cs = false, fast = false, crc_on = false, app = false, idle = true;
    int init_left = 5;
    uint8_t serial = 1;
    std::vector<uint8_t> cmd, reply, block;
    size_t reply_pos = 0;
    int64_t busy_until = 0, data_at = -1;
    enum { None, WaitToken, InBlock } wr = None;
    bool wr_multi = false;
    uint32_t wr_sector = 0;
    std::vector<uint8_t> pending;                        // data packet of a read
    int blocks = 0;

    void put(std::initializer_list<int> b) { for (int x : b) reply.push_back(uint8_t(x)); }
    void data_reply(std::vector<uint8_t> d) {
        const uint16_t c = sd_crc16(d.data(), uint32_t(d.size()));
        d.push_back(uint8_t(c >> 8));
        d.push_back(uint8_t(c));
        if (bad_read_crc > 0) bad_read_crc--, d[3] ^= 4;
        d.insert(d.begin(), 0xFE);
        pending = d;
        data_at = t_ns + read_us * 1000;
    }
    uint32_t sector(uint32_t a) { return sdhc ? a : a / 512; }
    void run() {
        const uint8_t c = cmd[0] & 0x3F;
        const uint32_t a = uint32_t(cmd[1]) << 24 | uint32_t(cmd[2]) << 16 | uint32_t(cmd[3]) << 8 | cmd[4];
        const bool crc_bad = sd_crc7(cmd.data(), 5) != cmd[5];
        const bool was_app = app;
        app = false;
        reply.clear(), reply_pos = 0;
        put({0xFF});                                     // one byte of thinking
        if (c == 12) put({0x7F});                        // stuff byte that looks like an answer
        if (crc_bad && (crc_on || c == 0 || c == 8)) return put({idle ? 9 : 8});
        const int r = idle ? 1 : 0;
        switch (c) {
            case 0: idle = true, crc_on = false, wr = None, pending.clear(); return put({1});
            case 8: return v1 ? put({5}) : put({1, 0, 0, 1, 0xAA});
            case 59: crc_on = a & 1; return put({r});
            case 55: app = true; return put({r});
            case 41: if (!was_app) return put({r | 4}); if (--init_left <= 0) idle = false; return put({idle ? 1 : 0});
            case 58: return put({r, sdhc ? 0xC0 : 0x80, 0xFF, 0x80, 0});
            case 16: return put({r});
            case 13: return put({r, 0});
            case 12: wr = None; return put({r});
            case 9: {
                put({0});
                std::vector<uint8_t> d(16);
                if (sdhc) d[0] = 0x40, d[8] = 0x3B, d[9] = 0x37;            // 15159 -> 7.4 GB
                else d[5] = 9, d[6] = 3, d[7] = 0xFF, d[8] = 0xC0, d[9] = 3, d[10] = 0x80;   // 4096 << 9
                return data_reply(d);
            }
            case 10: put({0}); return data_reply(std::vector<uint8_t>(16, serial));
            case 17: {
                if (sector(a) >= 40'000'000) return put({0x40});
                put({0});
                auto i = disk.find(sector(a));
                return data_reply(i == disk.end() ? std::vector<uint8_t>(512) : i->second);
            }
            case 24: case 25:
                (c == 24 ? single_cmds : multi_cmds)++;
                wr = WaitToken, wr_multi = c == 25, wr_sector = sector(a);
                return put({0});
            default: return put({r | 4});
        }
    }
    uint8_t byte(uint8_t in) {
        t_ns += fast ? 400 : 20'000;
        if (!present || !cs) return 0xFF;
        if (reply_pos < reply.size()) return reply[reply_pos++];
        if (wr != None && t_ns >= busy_until) {
            if (wr == WaitToken) {
                if (in == 0xFE || in == 0xFC) { wr = InBlock, block.clear(); return 0xFF; }
                if (in == 0xFD && wr_multi) { wr = None, busy_until = t_ns + busy_us * 1000; return 0xFF; }
            } else {
                block.push_back(in);
                if (++data_bytes == vanish_at) present = false;
                if (block.size() < 514) return 0xFF;
                uint16_t c = uint16_t(block[512] << 8 | block[513]);
                block.resize(512);
                if (bad_write_crc > 0) bad_write_crc--, c ^= 1;
                const bool ok = c == sd_crc16(block.data(), 512);
                reply = {uint8_t(ok ? 0xE5 : 0xEB)}, reply_pos = 0;
                if (ok) {
                    disk[wr_sector++] = block;
                    busy_until = t_ns + (blocks++ == long_busy_block ? long_busy_us : busy_us) * 1000;
                }
                wr = wr_multi ? WaitToken : None;
                return 0xFF;
            }
        }
        if (t_ns < busy_until) return 0;
        if (!pending.empty() && t_ns >= data_at) {
            const uint8_t b = pending[0];
            pending.erase(pending.begin());
            return b;
        }
        if (!cmd.empty() || (in & 0xC0) == 0x40) {
            cmd.push_back(in);
            if (cmd.size() == 6) run(), cmd.clear();
        }
        return 0xFF;
    }
    void select() override {
        CHECK(!cs);
        cs = true, hold_start = t_ns;
    }
    void release() override {
        CHECK(cs);
        holds++;
        const int64_t h = t_ns - hold_start;
        if (h > max_hold_ns && fast) max_hold_ns = h;
        cs = false;
        byte(0xFF);
        cmd.clear();
        if (cs_ends_read) pending.clear();
        if (cs_ends_multi && wr_multi && blocks) wr = None, wr_multi = false;
    }
    bool xfer(const uint8_t* tx, uint8_t* rx, uint32_t n) override {
        CHECK(cs && n <= 516);
        t_ns += 2000;                                    // driver overhead per call
        for (uint32_t i = 0; i < n; i++) {
            const uint8_t r = byte(tx ? tx[i] : 0xFF);
            if (rx) rx[i] = r;
        }
        return true;
    }
    void wake_clocks() override { for (int i = 0; i < 10; i++) byte(0xFF); }
    void set_fast(bool f) override { fast = f; }
    void sleep_ms(uint32_t ms) override { CHECK(!cs); t_ns += ms * 1'000'000LL; }
    int64_t time_us() override { return t_ns / 1000; }
    void wait_supply() override { CHECK(!cs); }
    void busy_was(int64_t us) override { if (us > max_busy) max_busy = us; }
};
static std::vector<uint8_t> pattern(uint32_t sectors, int seed) {
    std::vector<uint8_t> d(sectors * 512);
    uint32_t x = uint32_t(seed) * 2654435761u + 1;
    for (auto& b : d) x = x * 1664525 + 1013904223, b = uint8_t(x >> 24);
    return d;
}
static bool round_trip(SdCard& c, uint32_t at, uint32_t n, int seed) {
    const auto w = pattern(n, seed);
    std::vector<uint8_t> r(w.size());
    return c.write(at, w.data(), n) == SdError::None && c.read(at, r.data(), n) == SdError::None && r == w;
}

TEST(sd_crc_known_values) {
    const uint8_t cmd0[5] = {0x40, 0, 0, 0, 0}, cmd8[5] = {0x48, 0, 0, 1, 0xAA};
    CHECK(sd_crc7(cmd0, 5) == 0x95 && sd_crc7(cmd8, 5) == 0x87);
    const std::vector<uint8_t> ff(512, 0xFF);
    CHECK(sd_crc16(ff.data(), 512) == 0x7FA1);
}
TEST(sd_sdhc_start_and_holds) {
    SimCard s;
    SdCard c(s);
    CHECK(c.init() == SdError::None && s.crc_on);
    CHECK(c.sectors() == (0x3B37u + 1) * 1024);
    CHECK(round_trip(c, 1000, 32, 1) && round_trip(c, 7, 1, 2));
    CHECK(c.multi_ok() && !c.held_reads() && s.multi_cmds == 1 && s.single_cmds == 1);
    printf("  longest bus hold %.0f us (computed at 20 MHz, 2 us per call)\n", double(s.max_hold_ns) / 1000);
    CHECK(s.max_hold_ns < 250'000);
}
TEST(sd_sdsc_and_v1) {
    for (bool v1 : {false, true}) {
        SimCard s;
        s.sdhc = false, s.v1 = v1;
        SdCard c(s);
        CHECK(c.init() == SdError::None && c.sectors() == 4096u << 9);
        CHECK(round_trip(c, 123, 5, 3) && s.disk.count(123) && s.disk.count(127));
    }
}
TEST(sd_wire_errors_are_repaired) {
    SimCard s;
    SdCard c(s);
    c.init();
    s.bad_write_crc = 1;
    CHECK(round_trip(c, 50, 16, 4) && c.multi_ok());
    s.bad_read_crc = 1;
    CHECK(round_trip(c, 90, 4, 5) && !c.held_reads());
    s.bad_write_crc = 1000;                             // hopeless: an error, not a hang
    const auto w = pattern(4, 6);
    CHECK(c.write(0, w.data(), 4) == SdError::Crc);
}
TEST(sd_pulled_mid_write_and_back) {
    SimCard s;
    SdCard c(s);
    c.init();
    s.vanish_at = 5 * 512 + 100;
    const auto w = pattern(32, 7);
    const int64_t t0 = s.t_ns;
    CHECK(c.write(0, w.data(), 32) == SdError::NoReply);
    CHECK(s.t_ns - t0 < 1'500'000'000);
    CHECK(c.init() == SdError::NoReply);
    s.present = true, s.vanish_at = -1;
    CHECK(c.init() == SdError::None && round_trip(c, 0, 32, 7));
}
TEST(sd_other_card_is_noticed) {                         // its files with our names must not be cut and overwritten
    SimCard s;
    SdCard c(s);
    CHECK(c.init() == SdError::None && c.other_card());
    CHECK(c.init() == SdError::None && !c.other_card());
    s.present = false;
    CHECK(c.init() != SdError::None);
    s.present = true;
    CHECK(c.init() == SdError::None && !c.other_card());
    s.serial = 2;
    CHECK(c.init() == SdError::None && c.other_card());
}
TEST(sd_long_busy_frees_the_bus) {
    SimCard s;
    SdCard c(s);
    c.init();
    s.long_busy_block = 3, s.long_busy_us = 250'000, s.max_hold_ns = 0;
    CHECK(round_trip(c, 64, 16, 8) && c.multi_ok());
    CHECK(s.max_busy >= 249'000 && s.max_hold_ns < 250'000);
}
TEST(sd_strict_cards_fall_back) {
    SimCard s;
    s.cs_ends_multi = true;
    SdCard c(s);
    c.init();
    CHECK(round_trip(c, 10, 8, 9) && !c.multi_ok());
    const int m = s.multi_cmds;
    CHECK(round_trip(c, 30, 8, 10) && s.multi_cmds == m);
    CHECK(s.max_hold_ns < 250'000);
    SimCard r;
    r.cs_ends_read = true;
    SdCard d(r);
    CHECK(d.init() == SdError::None && d.held_reads() && round_trip(d, 10, 8, 11));
}
TEST(sd_limits) {
    SimCard s;
    SdCard c(s);
    c.init();
    uint8_t b[512]{};
    CHECK(c.write(c.sectors(), b, 1) == SdError::Rejected && c.read(c.sectors() - 1, b, 2) == SdError::Rejected);
}
TEST(sector_cache_never_returns_old_data) {
    static SectorCache c;
    uint8_t a[512], b[1024];
    memset(a, 1, sizeof a), memset(b, 2, sizeof b), memset(b + 512, 3, 512);
    CHECK(!c.find(0));                                               // empty, also for sector 0
    c.keep(100, a);
    CHECK(c.find(100) && c.find(100)[511] == 1 && !c.find(99) && !c.find(101));
    c.written(99, b, 2, true);                                       // covers it with its second block
    CHECK(c.find(100)[0] == 3 && !c.find(99));
    c.written(101, b, 2, true), c.written(98, b, 2, true);           // next to it
    CHECK(c.find(100)[0] == 3);
    c.written(100, a, 1, false);
    CHECK(!c.find(100));
    for (uint32_t i = 0; i < SectorCache::SECTORS + 1; i++) c.keep(i, a);
    CHECK(!c.find(0) && c.find(1) && c.find(SectorCache::SECTORS));  // the oldest goes first
    c.clear();
    CHECK(!c.find(1));
}
