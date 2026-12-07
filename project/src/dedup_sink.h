#ifndef NANO_EDR_DEDUP_SINK_H
#define NANO_EDR_DEDUP_SINK_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>

#include "alert_sink.h"
#include "detection.h"

namespace nano_edr {

struct DedupKey {
    std::string rule{};
    std::string pid{};
    bool operator==(const DedupKey& other) const = default;
};

}

template <>
struct std::hash<nano_edr::DedupKey> {
    std::size_t operator()(const nano_edr::DedupKey& key) const noexcept {
        const std::size_t h1 = std::hash<std::string>{}(key.rule);
        const std::size_t h2 = std::hash<std::string>{}(key.pid);
        return h1 ^ (h2 << 1);
    }
};

namespace nano_edr{

class DedupSink {
 public:
    DedupSink(AlertSink inner, uint64_t window_ms, std::size_t* suppressed);

    void operator()(const Detection& detection);

  private:
    struct Record {
        std::string rule_id;
        std::string pid;
        uint64_t t0 = 0;
    };

    AlertSink next_;
    uint64_t window_ = 0;
    std::size_t* dropped_ = nullptr;
    std::vector<Record> seen_;
};

}

#endif