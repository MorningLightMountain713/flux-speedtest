#ifndef SPEEDTEST_CLIENT_THROUGHPUT_AGGREGATOR_H
#define SPEEDTEST_CLIENT_THROUGHPUT_AGGREGATOR_H

#include "common.h"
#include <vector>
#include <memory>
#include <mutex>
#include <map>

namespace speedtest {

class ThroughputAggregator {
public:
    ThroughputAggregator();
    ~ThroughputAggregator();

    // Peer management
    void addPeer(const PeerId& peer_id);
    void removePeer(const PeerId& peer_id);
    
    // Metrics collection
    void updatePeerMetrics(const PeerId& peer_id, const PerformanceMetrics& metrics);
    
    // Aggregated calculations
    PerformanceMetrics getAggregatedMetrics() const;
    PerformanceMetrics getPeerMetrics(const PeerId& peer_id) const;
    
    // Statistics
    double getTotalThroughput() const;
    size_t getActivePeerCount() const;
    std::vector<PeerId> getActivePeers() const;

private:
    struct PeerMetrics {
        PeerId peer_id;
        PerformanceMetrics current_metrics;
        std::vector<PerformanceMetrics> history;
        Timestamp last_update;
    };

    mutable std::mutex mutex_;
    std::map<PeerId, std::unique_ptr<PeerMetrics>> peer_metrics_;
    
    static constexpr size_t MAX_HISTORY_SIZE = 100;
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_THROUGHPUT_AGGREGATOR_H