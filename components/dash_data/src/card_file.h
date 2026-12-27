// What a CardJob does to the files, apart from FatFs so that a test can cut the power anywhere.
// A write goes to "<path>.new" and replaces the old file only when it is complete: at any moment one of the two is good,
// or there was none before. The content needs a checksum: a first write that was cut leaves a torn ".new".
#pragma once
#include <cstdio>
#include "dash/parts.h"

namespace dash {
enum class Found : uint8_t { Yes, No, Error };
// Fs: Found find(path); bool read(path, buf, uint32_t& bytes); bool write(path, buf, bytes) with a sync;
//     bool remove(path), true if there is none; bool rename(from, to). False = the card failed.
template <class Fs>
CardJob::State run_card_job(CardJob& j, Fs& fs) {
    char fresh[sizeof j.path + 4];
    snprintf(fresh, sizeof fresh, "%s.new", j.path);
    const auto ok = [](bool b) { return b ? CardJob::Ok : CardJob::Failed; };
    if (j.op == CardJob::Remove) return ok(fs.remove(fresh) && fs.remove(j.path));    // in this order: the old one must not come back
    const Found old = fs.find(j.path);
    const Found half = old == Found::No ? fs.find(fresh) : Found::No;       // cut between remove and rename
    if (old == Found::Error || half == Found::Error) return CardJob::Failed;
    if (j.op == CardJob::Read) {
        if (old == Found::No && half == Found::No) return CardJob::NotFound;
        return ok(fs.read(old == Found::Yes ? j.path : fresh, j.buf, j.bytes));
    }
    if (half == Found::Yes && !fs.rename(fresh, j.path)) return CardJob::Failed;      // else the write below destroys the only copy
    return ok(fs.write(fresh, j.buf, j.bytes) && fs.remove(j.path) && fs.rename(fresh, j.path));
}
}  // namespace dash
