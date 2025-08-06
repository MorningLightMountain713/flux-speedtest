#include "throughput-aggregator.h"
#include <algorithm>
#include <numeric>

namespace speedtest {

ThroughputAggregator::ThroughputAggregator() {
}

ThroughputAggregator::~ThroughputAggregator() {
}

void ThroughputAggregator::addPeer(const PeerId& peer_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (peer_metrics_.find(peer_id) != peer_metrics_.end()) {
        return; // Peer already exists
    }
    
    auto metrics = std::make_unique<PeerMetrics>();
    metrics->peer_id = peer_id;
    metrics->last_update = std::chrono::steady_clock::now();
    
    peer_metrics_[peer_id] = std::move(metrics);
}

void ThroughputAggregator::removePeer(const PeerId& peer_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    peer_metrics_.erase(peer_id);
}

void ThroughputAggregator::updatePeerMetrics(const PeerId& peer_id, const PerformanceMetrics& metrics) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = peer_metrics_.find(peer_id);
    if (it == peer_metrics_.end()) {
        addPeer(peer_id);
        it = peer_metrics_.find(peer_id);
    }
    
    auto& peer_metrics = it->second;
    peer_metrics->current_metrics = metrics;
    peer_metrics->last_update = std::chrono::steady_clock::now();
    
    // Add to history
    peer_metrics->history.push_back(metrics);
    
    // Limit history size
    if (peer_metrics->history.size() > MAX_HISTORY_SIZE) {
        peer_metrics->history.erase(peer_metrics->history.begin());
    }
}

PerformanceMetrics ThroughputAggregator::getAggregatedMetrics() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    PerformanceMetrics aggregated = {};
    size_t active_peers = 0;
    
    for (const auto& pair : peer_metrics_) {
        const auto& peer_metrics = pair.second;
        
        // Consider peer active if updated within last 10 seconds
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::steady_clock::now() - peer_metrics->last_update);
        
        if (elapsed.count() <= 10) {
            aggregated.throughput += peer_metrics->current_metrics.throughput;
            aggregated.bytes_transferred += peer_metrics->current_metrics.bytes_transferred;
            aggregated.chunks_transferred += peer_metrics->current_metrics.chunks_transferred;
            
            // Average latency and packet loss
            if (active_peers == 0) {
                aggregated.latency = peer_metrics->current_metrics.latency;
                aggregated.packet_loss_rate = peer_metrics->current_metrics.packet_loss_rate;
                aggregated.success_rate = peer_metrics->current_metrics.success_rate;
            } else {
                aggregated.latency = (aggregated.latency * active_peers + peer_metrics->current_metrics.latency) / (active_peers + 1);
                aggregated.packet_loss_rate = (aggregated.packet_loss_rate * active_peers + peer_metrics->current_metrics.packet_loss_rate) / (active_peers + 1);
                aggregated.success_rate = (aggregated.success_rate * active_peers + peer_metrics->current_metrics.success_rate) / (active_peers + 1);
            }
            
            active_peers++;
        }
    }
    
    aggregated.timestamp = std::chrono::steady_clock::now();
    return aggregated;
}

PerformanceMetrics ThroughputAggregator::getPeerMetrics(const PeerId& peer_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = peer_metrics_.find(peer_id);
    if (it != peer_metrics_.end()) {
        return it->second->current_metrics;
    }
    
    return PerformanceMetrics{};
}

double ThroughputAggregator::getTotalThroughput() const {
    return getAggregatedMetrics().throughput;
}

size_t ThroughputAggregator::getActivePeerCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    size_t active_count = 0;
    auto now = std::chrono::steady_clock::now();
    
    for (const auto& pair : peer_metrics_) {
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            now - pair.second->last_update);
        
        if (elapsed.count() <= 10) {
            active_count++;
        }
    }
    
    return active_count;
}

std::vector<PeerId> ThroughputAggregator::getActivePeers() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<PeerId> active_peers;
    auto now = std::chrono::steady_clock::now();
    
    for (const auto& pair : peer_metrics_) {
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
            now - pair.second->last_update);
        
        if (elapsed.count() <= 10) {
            active_peers.push_back(pair.first);
        }
    }
    
    return active_peers;
}

} // namespace speedtest