#include "common.h"
#include <memory>

namespace speedtest {

PeerInfo::PeerInfo()
    : id("")
    , address("")
    , control_port(0)
    , data_port(0)
    , estimated_throughput(0.0)
    , reliability_score(0.0)
    , last_seen(std::chrono::steady_clock::now())
    , added_at(std::chrono::steady_clock::now())
    , active(false)
    , metrics(std::make_unique<PeerMetrics>()) {
}

PeerInfo::PeerInfo(const std::string& peer_id, const std::string& addr, 
                   uint16_t ctrl_port, uint16_t data_port)
    : id(peer_id)
    , address(addr)
    , control_port(ctrl_port)
    , data_port(data_port)
    , estimated_throughput(0.0)
    , reliability_score(0.0)
    , last_seen(std::chrono::steady_clock::now())
    , added_at(std::chrono::steady_clock::now())
    , active(false)
    , metrics(std::make_unique<PeerMetrics>()) {
}

PeerInfo::PeerInfo(const PeerInfo& other)
    : id(other.id)
    , address(other.address)
    , control_port(other.control_port)
    , data_port(other.data_port)
    , estimated_throughput(other.estimated_throughput)
    , reliability_score(other.reliability_score)
    , last_seen(other.last_seen)
    , added_at(other.added_at)
    , active(other.active)
    , metrics(other.metrics ? std::make_unique<PeerMetrics>(*other.metrics) : nullptr) {
}

PeerInfo& PeerInfo::operator=(const PeerInfo& other) {
    if (this != &other) {
        id = other.id;
        address = other.address;
        control_port = other.control_port;
        data_port = other.data_port;
        estimated_throughput = other.estimated_throughput;
        reliability_score = other.reliability_score;
        last_seen = other.last_seen;
        added_at = other.added_at;
        active = other.active;
        metrics = other.metrics ? std::make_unique<PeerMetrics>(*other.metrics) : nullptr;
    }
    return *this;
}

PeerInfo::~PeerInfo() {
    // unique_ptr destructor handles cleanup automatically
}

} // namespace speedtest