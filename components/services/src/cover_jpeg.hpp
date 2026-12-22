// The P4's hardware JPEG decoder, for album covers sent as JPEG (protocol 3,
// docs/ble-protocol.md §5.1; core/media/cover.hpp).
//
// One engine and two DMA buffers, made once at start. The Cover Assembler
// gathers the file straight into the input buffer and calls decode() on the
// NimBLE host task when the file is whole: about 1 ms of hardware time for
// 120x120, then a crop and copy into the Store's back picture.
#pragma once
#include "core/media/cover.hpp"
#include "driver/jpeg_decode.h"
#include <cstddef>
#include <cstdint>

namespace services {

class CoverJpeg final : public core::media::cover::Decoder {
public:
    // Starts the engine and its buffers, then decodes a built-in 16x16 red
    // picture to learn the pixel order. Call once, on core 1: the engine's
    // interrupt goes to the core that starts it, and core 0 is ctrl's.
    // False: no JPEG covers (the dash then says protocol 2), and why() says
    // which step failed.
    bool start();
    const char* why() const { return why_; }

    // What the Assembler needs; all null unless start() succeeded.
    core::media::cover::Jpeg jpeg();

    bool decode(const uint8_t* jpg, size_t len, uint16_t* out, int side) override;

    // For the log: decode time of the last cover, and the order learnt.
    uint32_t last_us() const { return last_us_; }
    bool swap_bytes() const { return swap_bytes_; }
    bool bgr() const { return bgr_; }

private:
    // One hardware decode of a `side` x `side` picture into out_. Returns the
    // row stride in pixels of what landed there, 0 on failure.
    size_t run(const uint8_t* jpg, size_t len, uint32_t side);

    jpeg_decoder_handle_t eng_ = nullptr;
    // Why the last run() failed, for the log.
    const char* fail_ = "";
    uint32_t fail_w_ = 0, fail_h_ = 0, fail_err_ = 0, fail_got_ = 0;
    jpeg_decode_cfg_t cfg_{};
    uint8_t*  in_ = nullptr;
    size_t    in_cap_ = 0;
    uint16_t* out_ = nullptr;
    size_t    out_cap_ = 0;
    bool      ok_ = false;
    bool      swap_bytes_ = false;
    bool      bgr_ = false;
    uint32_t  last_us_ = 0;
    const char* why_ = "not started";
};

}  // namespace services
