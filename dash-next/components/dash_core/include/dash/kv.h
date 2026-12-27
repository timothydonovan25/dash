// Small values that survive power loss. Logic takes a KvStore&, so that host tests can make it fail.
#pragma once
#include <cstdint>

namespace dash {
enum class KvResult : uint8_t { Ok, NotFound, Error };
struct KvStore {
    virtual KvResult get(const char* key, uint64_t& v) = 0;
    virtual bool set(const char* key, uint64_t v) = 0;   // true = it is in flash
protected:
    ~KvStore() = default;
};
}  // namespace dash
