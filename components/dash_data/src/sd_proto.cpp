#include "sd_proto.h"
#include <array>
#include <cstring>

namespace dash {
static constexpr int64_t READ_TIMEOUT_US = 200'000, BUSY_TIMEOUT_US = 600'000, START_TIMEOUT_US = 1'000'000;
static constexpr uint8_t TOKEN_SINGLE = 0xFE, TOKEN_MULTI = 0xFC, TOKEN_STOP = 0xFD;
static constexpr uint8_t R1_IDLE = 1, R1_ILLEGAL = 4;

static constexpr std::array<uint16_t, 256> CRC16 = [] {
    std::array<uint16_t, 256> t{};
    for (int i = 0; i < 256; i++) {
        uint16_t c = uint16_t(i << 8);
        for (int k = 0; k < 8; k++) c = uint16_t(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
        t[size_t(i)] = c;
    }
    return t;
}();
uint16_t sd_crc16(const uint8_t* p, uint32_t n) {
    uint16_t c = 0;
    while (n--) c = uint16_t(c << 8 ^ CRC16[size_t(c >> 8 ^ *p++)]);
    return c;
}
uint8_t sd_crc7(const uint8_t* p, uint32_t n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) c = uint8_t(c & 0x80 ? (c << 1) ^ 0x12 : c << 1);
    }
    return c | 1;
}

uint8_t SdCard::next() {
    if (pos_ == have_) {
        pos_ = 0;
        have_ = 4;
        if (!bus_.xfer(nullptr, buf_, have_)) memset(buf_, 0xFF, sizeof buf_);
    }
    return buf_[pos_++];
}
uint8_t SdCard::send(uint8_t cmd, uint32_t arg) {
    uint8_t f[7] = {0xFF, uint8_t(0x40 | cmd), uint8_t(arg >> 24), uint8_t(arg >> 16), uint8_t(arg >> 8), uint8_t(arg), 0};
    f[6] = sd_crc7(f + 1, 5);
    pos_ = have_ = 0;
    if (!bus_.xfer(f, nullptr, sizeof f)) return 0xFF;
    if (cmd == 12) next();                                // a stuff byte, not an answer
    for (int i = 0; i < 9; i++)
        if (const uint8_t r = next(); !(r & 0x80)) return r;
    return 0xFF;
}
uint8_t SdCard::command(uint8_t cmd, uint32_t arg, uint8_t* ext, int ext_n) {
    bus_.wait_supply();
    bus_.select();
    const uint8_t r = send(cmd, arg);
    if (r != 0xFF)
        while (ext_n--) *ext++ = next();
    bus_.release();
    return r;
}

SdError SdCard::init() {
    multi_ok_ = true;
    held_reads_ = false;
    sectors_ = 0;
    bus_.set_fast(false);
    bus_.wake_clocks();
    uint8_t r = 0xFF;
    // A card that was interrupted in a block swallows commands as data until the block is full
    for (int i = 0; i < 10 && r != R1_IDLE; i++) {
        if (i) bus_.sleep_ms(5);
        r = command(0, 0);
        if (i == 2 && r != R1_IDLE) flush(), abort_write();
    }
    if (r != R1_IDLE) return SdError::NoReply;
    uint8_t e[4]{};
    r = command(8, 0x1AA, e, 4);
    const bool v2 = !(r & R1_ILLEGAL);
    if (v2 && (r != R1_IDLE || e[2] != 0x01 || e[3] != 0xAA)) return SdError::Unsupported;
    r = command(59, 1);                                   // checksums on
    if (r & ~R1_IDLE) return SdError::Unsupported;
    for (const int64_t t0 = bus_.time_us();;) {
        command(55, 0);
        r = command(41, v2 ? 0x40000000 : 0);
        if (r == 0) break;
        if (r != R1_IDLE) return r == 0xFF ? SdError::NoReply : SdError::Unsupported;
        if (bus_.time_us() - t0 > START_TIMEOUT_US) return SdError::Timeout;
        bus_.sleep_ms(5);
    }
    if (command(58, 0, e, 4) != 0) return SdError::Unsupported;
    high_capacity_ = v2 && (e[0] & 0x40);
    if (!high_capacity_ && command(16, 512) != 0) return SdError::Unsupported;
    bus_.set_fast(true);
    uint8_t c[16];
    if (const SdError x = read_retry(9, 0, c, 16); x != SdError::None) return x;
    if (c[0] >> 6 == 1) {
        sectors_ = ((uint32_t(c[7] & 0x3F) << 16 | uint32_t(c[8]) << 8 | c[9]) + 1) * 1024;
    } else if (c[0] >> 6 == 0) {
        const uint32_t size = uint32_t(c[6] & 3) << 10 | uint32_t(c[7]) << 2 | c[8] >> 6;
        const uint32_t mult = uint32_t(c[9] & 3) << 1 | c[10] >> 7;
        sectors_ = (size + 1) << (mult + 2 + (c[5] & 15) - 9);
    } else {
        return SdError::Unsupported;
    }
    if (const SdError x = read_retry(10, 0, c, 16); x != SdError::None) return x;
    other_ = memcmp(id_, c, sizeof id_) != 0;
    memcpy(id_, c, sizeof id_);
    return SdError::None;
}

// The standard wants chip select low from command to data. Most cards accept a pause, and it frees the bus during
// the access time (up to 100 ms). `held` is for the others: it keeps the bus.
SdError SdCard::read_data(uint8_t cmd, uint32_t arg, uint8_t* dst, uint32_t n, bool held) {
    bus_.wait_supply();
    bus_.select();
    const uint8_t r = send(cmd, arg);
    if (r != 0) {
        bus_.release();
        return r == 0xFF ? SdError::NoReply : SdError::Rejected;
    }
    const int64_t t0 = bus_.time_us();
    uint8_t token = 0xFF;
    for (;;) {
        for (int i = 0; i < 16 && token == 0xFF; i++) token = next();
        if (token != 0xFF) break;
        while (pos_ < have_ && token == 0xFF) token = next();   // look at every byte before the pause
        if (token != 0xFF) break;
        if (bus_.time_us() - t0 > READ_TIMEOUT_US) {
            bus_.release();
            return SdError::Timeout;
        }
        if (held) continue;
        bus_.release();
        bus_.sleep_ms(1);
        bus_.select();
    }
    if (token != TOKEN_SINGLE) {
        bus_.release();
        return SdError::Rejected;
    }
    uint32_t got = have_ - pos_;
    if (got > n) got = n;
    memcpy(dst, buf_ + pos_, got);
    pos_ += got;
    const bool ok = got == n || bus_.xfer(nullptr, dst + got, n - got);
    uint16_t crc = uint16_t(next() << 8);
    crc |= next();
    bus_.release();
    return ok && crc == sd_crc16(dst, n) ? SdError::None : SdError::Crc;
}
// Clocks through three blocks: takes what the card still wants to send, and fills a block it still waits for.
// Small holds, because at 400 kHz 16 bytes already take 320 us.
void SdCard::flush() {
    for (int i = 0; i < 96; i++) {
        bus_.select();
        bus_.xfer(nullptr, buf_, sizeof buf_);
        bus_.release();
    }
    pos_ = have_ = 0;
}
SdError SdCard::read_retry(uint8_t cmd, uint32_t arg, uint8_t* dst, uint32_t n) {
    SdError e = SdError::None;
    for (int i = 0; i < 4; i++) {
        const bool held = held_reads_ || i >= 2;
        e = read_data(cmd, arg, dst, n, held);
        if (e == SdError::None) {
            held_reads_ = held;                           // failed twice with pauses, worked without
            return e;
        }
        if (e == SdError::NoReply && i) return e;
        flush();
    }
    return e;
}
// shortcut: one command per sector, ~0.5 MB/s; use CMD18 when maps need fast reads (phase 4)
SdError SdCard::read(uint32_t sector, uint8_t* dst, uint32_t n) {
    if (sector >= sectors_ || n > sectors_ - sector) return SdError::Rejected;
    for (; n; n--, sector++, dst += 512)
        if (const SdError e = read_retry(17, addr(sector), dst, 512); e != SdError::None) return e;
    return SdError::None;
}

SdError SdCard::wait_ready() {
    const int64_t t0 = bus_.time_us();
    for (int i = 0;; i++) {
        uint8_t b[2] = {0, 0};
        bus_.select();
        const bool ok = bus_.xfer(nullptr, b, 2);
        bus_.release();
        const int64_t dt = bus_.time_us() - t0;
        if (ok && b[1] == 0xFF) {
            bus_.busy_was(dt);
            return SdError::None;
        }
        if (dt > BUSY_TIMEOUT_US) return SdError::Timeout;
        if (i >= 3) bus_.sleep_ms(1);
    }
}
// Copies the block out of slow memory and adds token and checksum, before the bus is taken.
void SdCard::pack(uint8_t token, const uint8_t* data) {
    const uint16_t crc = sd_crc16(data, 512);
    frame_[0] = token;
    memcpy(frame_ + 1, data, 512);
    frame_[513] = uint8_t(crc >> 8);
    frame_[514] = uint8_t(crc);
}
SdError SdCard::send_block() {
    if (!bus_.xfer(frame_, nullptr, sizeof frame_)) return SdError::NoReply;
    pos_ = have_ = 0;
    uint8_t a = next();
    for (int i = 0; i < 8 && (a & 0x11) != 0x01; i++) a = next();
    if ((a & 0x11) != 0x01) return SdError::NoReply;
    a &= 0x1F;
    return a == 0x05 ? SdError::None : a == 0x0B ? SdError::Crc : SdError::Rejected;
}
// Ends an open multi-block write in any state.
void SdCard::abort_write() {
    static constexpr uint8_t stop[2] = {TOKEN_STOP, 0xFF};
    bus_.select();
    bus_.xfer(stop, nullptr, 2);
    bus_.release();
    wait_ready();
    command(12, 0);
    wait_ready();
}
SdError SdCard::check() {
    uint8_t r2 = 0;
    const uint8_t r = command(13, 0, &r2, 1);
    return r == 0xFF ? SdError::NoReply : r | r2 ? SdError::Rejected : SdError::None;
}
SdError SdCard::write_multi(uint32_t sector, const uint8_t* src, uint32_t n) {
    static constexpr uint8_t stop[2] = {TOKEN_STOP, 0xFF};
    for (uint32_t i = 0; i < n; i++, src += 512) {
        pack(TOKEN_MULTI, src);
        bus_.wait_supply();
        const int64_t t0 = bus_.time_us();
        bus_.select();
        if (i == 0) {
            if (const uint8_t r = send(25, addr(sector)); r != 0) {
                bus_.release();
                return r == 0xFF ? SdError::NoReply : SdError::Rejected;
            }
            const uint8_t gap = 0xFF;
            bus_.xfer(&gap, nullptr, 1);
        } else {
            // Usually ready at once: then test and block share one hold
            uint8_t b[2] = {0, 0};
            bus_.xfer(nullptr, b, 2);
            if (b[1] != 0xFF) {
                bus_.release();
                if (const SdError e = wait_ready(); e != SdError::None) return e;
                bus_.wait_supply();
                bus_.select();
            } else {
                bus_.busy_was(bus_.time_us() - t0);
            }
        }
        const SdError e = send_block();
        bus_.release();
        if (e != SdError::None) return e;
    }
    if (const SdError e = wait_ready(); e != SdError::None) return e;
    bus_.select();
    bus_.xfer(stop, nullptr, 2);
    bus_.release();
    if (const SdError e = wait_ready(); e != SdError::None) return e;
    return check();
}
SdError SdCard::write_single(uint32_t sector, const uint8_t* src, uint32_t n) {
    for (; n; n--, sector++, src += 512) {
        pack(TOKEN_SINGLE, src);
        bus_.wait_supply();
        bus_.select();
        const uint8_t r = send(24, addr(sector));
        SdError e = r == 0 ? SdError::None : r == 0xFF ? SdError::NoReply : SdError::Rejected;
        if (e == SdError::None) {
            const uint8_t gap = 0xFF;
            bus_.xfer(&gap, nullptr, 1);
            e = send_block();
        }
        bus_.release();
        if (e == SdError::None) e = wait_ready();
        if (e == SdError::None) e = check();
        if (e != SdError::None) return e;
    }
    return SdError::None;
}
// Writing a sector again with the same data is harmless, so a retry starts from the beginning.
SdError SdCard::write(uint32_t sector, const uint8_t* src, uint32_t n) {
    if (sector >= sectors_ || n > sectors_ - sector) return SdError::Rejected;
    SdError e = SdError::None;
    for (int i = 0; i < 4; i++) {
        const bool multi = n > 1 && multi_ok_ && i < 2;
        e = multi ? write_multi(sector, src, n) : write_single(sector, src, n);
        if (e == SdError::None) {
            if (n > 1 && !multi) multi_ok_ = false;       // this card does not accept the pauses
            return e;
        }
        abort_write();
        if (e == SdError::NoReply && check() == SdError::NoReply) return e;   // the card is gone
    }
    return e;
}
}  // namespace dash
