// core::ble link policy: the Ctrl outbox, the cover ask, the watch search.
#include "check.hpp"
#include "core/ble/link.hpp"
#include <cstring>
#include <string>

using namespace core::ble;

namespace {
bool push(Outbox& o, Prio p, const char* s) { return o.push(p, s, std::strlen(s)); }
std::string front(const Outbox& o) {
    size_t n = 0;
    const char* l = o.front(n);
    return l ? std::string(l, n) : std::string();
}

struct Ask {
    CoverAsk a;
    char buf[16];
    // The line this pass sent, "" for none.
    std::string at(uint32_t album, uint32_t held, uint32_t t) {
        size_t n = 0;
        return a.update(album, held, t, buf, sizeof buf, n) ? std::string(buf, n) : std::string();
    }
};
}  // namespace

int main() {
    CASE("connection: what is asked of the phone");
    {
        CHECK(kItvlMin == 24 && kItvlMax == 40);           // 30-50 ms
        CHECK(kLatency == 0);
        // The supervision timeout must cover several intervals.
        CHECK(kSupervision * 10u > 6u * kItvlMax * 125u / 100u);
        CHECK(kDataLenOctets == 251);
    }

    CASE("cover ask: waiting from the album change until held, or the asks run out");
    {
        Ask k;
        CHECK(!k.a.waiting(0));                        // nothing yet
        k.at(0x11, 0, 1000);                           // first pass of a link
        CHECK(k.a.waiting(1000));                      // settling: no ask yet, but waiting
        CHECK(k.at(0x11, 0, 1000 + kCoverSettleMs) == "A 00000011");
        CHECK(k.a.waiting(1000 + kCoverSettleMs + 100));
        k.at(0x11, 0x11, 2000);                        // it came
        CHECK(!k.a.waiting(2000));
        k.at(0x22, 0, 3000);                           // another album, never sent
        uint32_t t = 3000 + kCoverSettleMs;
        CHECK(k.at(0x22, 0, t) == "A 00000022");
        t += kCoverRetryMs;
        CHECK(k.at(0x22, 0, t) == "A 00000022");       // the last try
        CHECK(k.a.waiting(t + kCoverRetryMs - 1));
        k.at(0x22, 0, t + kCoverRetryMs);
        CHECK(!k.a.waiting(t + kCoverRetryMs));        // gave up: no bar forever
        k.at(0, 0, t + kCoverRetryMs + 10);            // no album
        CHECK(!k.a.waiting(t + kCoverRetryMs + 10));
    }

    CASE("outbox: urgent first, then state, then bulk; in order within each");
    {
        Outbox o;
        CHECK(push(o, Prio::Bulk, "R 1.0"));
        CHECK(push(o, Prio::State, "F 1"));
        CHECK(push(o, Prio::Urgent, "C 2"));
        CHECK(push(o, Prio::Urgent, "C 0"));
        CHECK(front(o) == "C 2"); o.pop();
        CHECK(front(o) == "C 0"); o.pop();
        CHECK(front(o) == "F 1"); o.pop();
        CHECK(front(o) == "R 1.0"); o.pop();
        CHECK(front(o).empty());
        CHECK(o.size() == 0);
    }

    CASE("outbox: a failed send stays queued until popped");
    {
        Outbox o;
        push(o, Prio::State, "F 1");
        CHECK(front(o) == "F 1");                 // the notify failed: no pop
        CHECK(front(o) == "F 1");
        o.pop();
        CHECK(o.size() == 0);
    }

    CASE("outbox: state and bulk lines of a tag merge, newest wins; presses never");
    {
        Outbox o;
        push(o, Prio::State, "F 1");
        push(o, Prio::State, "F 0");
        CHECK(o.size() == 1);
        CHECK(front(o) == "F 0");
        push(o, Prio::Bulk, "R 1.0 2");
        push(o, Prio::Bulk, "R 1.5 3");
        CHECK(o.size() == 2);
        push(o, Prio::Urgent, "C 2");
        push(o, Prio::Urgent, "C 2");
        CHECK(o.size() == 4);                     // two presses are two presses
        o.pop(); o.pop(); o.pop();
        CHECK(front(o) == "R 1.5 3");
    }

    CASE("outbox: full, the oldest lowest goes; urgent is never pushed out by less");
    {
        Outbox o;
        char l[8];
        for (int i = 0; i < 8; ++i) {
            std::snprintf(l, sizeof l, "C %d", i);
            CHECK(o.push(Prio::Urgent, l, std::strlen(l)));
        }
        CHECK(!push(o, Prio::Bulk, "R 9"));
        CHECK(o.dropped() == 1);
        CHECK(push(o, Prio::Urgent, "X 1"));        // drops the oldest urgent
        CHECK(o.dropped() == 2);
        CHECK(front(o) == "C 1");
        Outbox p;
        for (int i = 0; i < 7; ++i) {
            std::snprintf(l, sizeof l, "%c 1", 'a' + i);
            p.push(Prio::Bulk, l, std::strlen(l));
        }
        push(p, Prio::State, "F 1");
        CHECK(push(p, Prio::Urgent, "C 1"));        // a bulk line made room
        CHECK(front(p) == "C 1");
        CHECK(p.size() == Outbox::kCap);
    }

    CASE("outbox: refuses empty and over-long; clear empties");
    {
        Outbox o;
        CHECK(!o.push(Prio::Urgent, "", 0));
        std::string big(Outbox::kLineMax, 'x');
        CHECK(!o.push(Prio::Urgent, big.c_str(), big.size()));
        push(o, Prio::Urgent, "C 1");
        o.clear();
        CHECK(o.size() == 0);
    }

    CASE("version line");
    {
        char b[8];
        const size_t n = version_line(b, sizeof b);
        CHECK(n == 3 && std::strncmp(b, "V 2", 3) == 0);
        CHECK(version_line(b, 2) == 0);
        CHECK(version_line(b, sizeof b, kProtocolJpeg) == 3 && std::strncmp(b, "V 3", 3) == 0);
    }

    CASE("cover ask: nothing on the album change's own pass or before it settles, then once");
    {
        Ask k;
        CHECK(k.at(0xABC, 0, 0).empty());          // the link's first pass
        constexpr uint32_t S = kCoverSettleMs;
        if (S > 0) CHECK(k.at(0xABC, 0, S - 1).empty());
        CHECK(k.at(0xABC, 0, S) == "A 00000abc");
        CHECK(k.at(0xABC, 0, S + 100).empty());      // not again
        // It came: nothing more is said.
        CHECK(k.at(0xABC, 0xABC, S + 200).empty());
        CHECK(k.at(0xABC, 0xABC, 9000).empty());
    }

    CASE("cover ask: skipping asks for nothing; a pending ask is cancelled at once");
    {
        Ask k;
        k.at(1, 0, 0);
        CHECK(k.at(1, 0, 1000) == "A 00000001");
        CHECK(k.at(2, 0, 1100) == "A 00000000");    // skipped: cancel now
        CHECK(k.at(3, 0, 1300).empty());              // still skipping
        CHECK(k.at(4, 0, 1500).empty());
        if (kCoverSettleMs > 0) CHECK(k.at(4, 0, 1500 + kCoverSettleMs - 1).empty());   // not settled yet
        CHECK(k.at(4, 0, 1500 + kCoverSettleMs) == "A 00000004");
    }

    CASE("cover ask: an album the dash holds is never asked for");
    {
        Ask k;
        k.at(5, 5, 0);
        CHECK(k.at(5, 5, 5000).empty());
        CHECK(k.at(0, 5, 6000).empty());              // no album
        CHECK(k.at(0, 5, 9000).empty());
    }

    CASE("cover ask: retried once if it never comes, then left");
    {
        Ask k;
        k.at(7, 0, 0);
        CHECK(k.at(7, 0, kCoverSettleMs) == "A 00000007");
        CHECK(k.at(7, 0, kCoverSettleMs + kCoverRetryMs - 100).empty());
        CHECK(k.at(7, 0, kCoverSettleMs + kCoverRetryMs) == "A 00000007");
        CHECK(k.at(7, 0, 9000).empty());
        CHECK(k.at(7, 0, 60000).empty());
    }

    CASE("cover ask: a new link starts afresh");
    {
        Ask k;
        k.at(8, 0, 0);
        CHECK(k.at(8, 0, kCoverSettleMs) == "A 00000008");
        k.a.reset();
        CHECK(k.at(8, 0, 800).empty());
        CHECK(k.at(8, 0, 800 + kCoverSettleMs) == "A 00000008");
    }

    CASE("watch search: two at once, then backing off to a minute");
    {
        CHECK(watch_scan_gap_ms(0) == 0);
        CHECK(watch_scan_gap_ms(1) == 0);
        CHECK(watch_scan_gap_ms(2) == 2000);
        CHECK(watch_scan_gap_ms(6) == 30000);
        CHECK(watch_scan_gap_ms(7) == 60000);
        CHECK(watch_scan_gap_ms(1000) == 60000);
        uint32_t prev = 0;
        bool rising = true;
        for (uint32_t i = 0; i < 12; ++i) {
            rising = rising && watch_scan_gap_ms(i) >= prev;
            prev = watch_scan_gap_ms(i);
        }
        CHECK(rising);
    }

    return check::report("link");
}
