// SD card protocol in SPI mode over an abstract bus, so that the host tests can put a simulated card behind it.
// The bus is shared with the IMU. One hold (select .. release) is at most a command plus one 512-byte block,
// and never lasts through card busy or read access time.
#pragma once
#include <cstdint>

namespace dash {
struct SdBus {
    virtual void select() = 0;                            // waits for the bus, then chip select low
    virtual void release() = 0;                           // chip select high, 8 clocks, bus free
    virtual bool xfer(const uint8_t* tx, uint8_t* rx, uint32_t n) = 0;   // null tx sends 0xFF
    virtual void wake_clocks() = 0;                       // 80 clocks at 400 kHz with chip select high
    virtual void set_fast(bool fast) = 0;                 // 20 MHz, or 400 kHz for the start
    virtual void sleep_ms(uint32_t ms) = 0;
    virtual int64_t time_us() = 0;
    virtual void wait_supply() = 0;                       // returns when card work may start
    virtual void busy_was(int64_t us) = 0;                // probe
protected:
    ~SdBus() = default;
};

enum class SdError : uint8_t { None, NoReply, Timeout, Crc, Rejected, Unsupported };

class SdCard {
public:
    explicit SdCard(SdBus& b) : bus_(b) {}
    SdError init();
    SdError read(uint32_t sector, uint8_t* dst, uint32_t n);
    SdError write(uint32_t sector, const uint8_t* src, uint32_t n);
    SdError check();                                      // is the card still there and content?
    uint32_t sectors() const { return sectors_; }
    bool other_card() const { return other_; }            // the last init() found another card than the one before
    bool multi_ok() const { return multi_ok_; }
    bool held_reads() const { return held_reads_; }
private:
    uint8_t send(uint8_t cmd, uint32_t arg);              // inside a hold: returns R1, 0xFF = no reply
    uint8_t next();                                       // next received byte, inside a hold
    uint8_t command(uint8_t cmd, uint32_t arg, uint8_t* ext = nullptr, int ext_n = 0);   // one whole hold
    SdError read_data(uint8_t cmd, uint32_t arg, uint8_t* dst, uint32_t n, bool held);
    SdError read_retry(uint8_t cmd, uint32_t arg, uint8_t* dst, uint32_t n);
    void pack(uint8_t token, const uint8_t* data);        // block -> frame_
    SdError send_block();                                 // frame_, inside a hold
    SdError write_multi(uint32_t sector, const uint8_t* src, uint32_t n);
    SdError write_single(uint32_t sector, const uint8_t* src, uint32_t n);
    SdError wait_ready();
    void flush();
    void abort_write();
    uint32_t addr(uint32_t sector) const { return high_capacity_ ? sector : sector * 512; }

    SdBus& bus_;
    uint8_t buf_[16];                                     // bytes clocked in ahead of the parser
    uint8_t frame_[515];                                  // token, block, checksum
    uint32_t have_ = 0, pos_ = 0;
    uint32_t sectors_ = 0;
    uint8_t id_[16]{};                                    // CID register, with the serial number
    bool other_ = false;
    bool high_capacity_ = false, multi_ok_ = true, held_reads_ = false;
};

uint8_t sd_crc7(const uint8_t* p, uint32_t n);            // with the end bit
uint16_t sd_crc16(const uint8_t* p, uint32_t n);
}  // namespace dash
