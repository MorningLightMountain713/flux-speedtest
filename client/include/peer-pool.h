#ifndef SPEEDTEST_CLIENT_PEER_POOL_H
#define SPEEDTEST_CLIENT_PEER_POOL_H

#include <string>
#include <vector>
#include <map>
#include <chrono>
#include <mutex>
#include <algorithm>
#include "common.h"

namespace speedtest {

// Peer performance metrics for intelligent selection
struct PeerMetrics {
    double upload_throughput;      // Mbps - last measured upload speed
    double download_throughput;    // Mbps - last measured download speed  
    double avg_latency;           // milliseconds - connection latency
    double reliability_score;     // 0.0-1.0 - success rate over time
    size_t total_tests;          // number of tests performed with this peer
    size_t successful_tests;     // number of successful tests
    Timestamp last_tested;       // when this peer was last used
    Timestamp last_updated;      // when metrics were last updated
    
    PeerMetrics() 
        : upload_throughput(0.0), download_throughput(0.0), avg_latency(0.0)
        , reliability_score(1.0), total_tests(0), successful_tests(0) {}
    
    // Calculate overall performance score for ranking
    double getPerformanceScore() const {
        if (total_tests == 0) return 0.5; // Neutral score for untested peers
        
        double throughput_score = std::max(upload_throughput, download_throughput) / 10000.0; // Normalize to ~1.0
        double reliability_factor = reliability_score;
        double latency_factor = std::max(0.1, 1.0 - (avg_latency / 100.0)); // Penalize high latency
        
        return throughput_score * reliability_factor * latency_factor;
    }
    
    void updateMetrics(double upload_mbps, double download_mbps, double latency_ms, bool test_success) {
        total_tests++;
        if (test_success) {
            successful_tests++;
            upload_throughput = upload_mbps;
            download_throughput = download_mbps;
            avg_latency = (avg_latency * 0.7) + (latency_ms * 0.3); // Exponential smoothing
        }
        
        reliability_score = static_cast<double>(successful_tests) / total_tests;
        last_tested = std::chrono::steady_clock::now();
        last_updated = std::chrono::steady_clock::now();
    }
};

// PeerInfo is now defined in common.h - we'll extend it with metrics

// BitTorrent-like peer selection strategies
enum class PeerSelectionStrategy {
    EQUAL_DISTRIBUTION,    // Equal load across all peers
    PERFORMANCE_BASED,     // Favor high-performing peers
    OPTIMISTIC_CHOKING,    // 80% to top performers, 20% to evaluation
    ROUND_ROBIN            // Simple rotation
};

class PeerPool {
private:
    std::vector<PeerInfo> peers_;
    std::map<PeerId, size_t> peer_index_map_;  // Fast lookup by peer ID
    mutable std::mutex pool_mutex_;
    PeerSelectionStrategy selection_strategy_;
    
    // BitTorrent algorithm parameters
    static constexpr double OPTIMISTIC_RATIO = 0.2;  // 20% traffic for evaluation
    static constexpr size_t MAX_EVALUATION_PEERS = 2; // Max peers being evaluated
    
public:
    PeerPool(PeerSelectionStrategy strategy = PeerSelectionStrategy::PERFORMANCE_BASED)
        : selection_strategy_(strategy) {}
    
    // Add a new peer to the pool
    bool addPeer(const std::string& address, uint16_t control_port, uint16_t data_port) {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        std::string peer_id = address + ":" + std::to_string(control_port);
        
        // Check if peer already exists
        if (peer_index_map_.find(peer_id) != peer_index_map_.end()) {
            return false; // Peer already exists
        }
        
        // Add new peer
        peers_.emplace_back(peer_id, address, control_port, data_port);
        peer_index_map_[peer_id] = peers_.size() - 1;
        
        return true;
    }
    
    // Add multiple peers at once (for external peer pool integration)
    size_t addPeers(const std::vector<std::tuple<std::string, uint16_t, uint16_t>>& peer_list) {
        size_t added_count = 0;
        for (const auto& peer_tuple : peer_list) {
            if (addPeer(std::get<0>(peer_tuple), std::get<1>(peer_tuple), std::get<2>(peer_tuple))) {
                added_count++;
            }
        }
        return added_count;
    }
    
    // Remove a peer from the pool
    bool removePeer(const PeerId& peer_id) {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        auto it = peer_index_map_.find(peer_id);
        if (it == peer_index_map_.end()) {
            return false; // Peer not found
        }
        
        size_t index = it->second;
        
        // Remove from vector (swap with last element for O(1) removal)
        if (index < peers_.size() - 1) {
            std::swap(peers_[index], peers_.back());
            peer_index_map_[peers_[index].id] = index; // Update moved peer's index
        }
        
        peers_.pop_back();
        peer_index_map_.erase(it);
        
        return true;
    }
    
    // Get all active peers
    std::vector<PeerInfo> getActivePeers() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        std::vector<PeerInfo> active_peers;
        for (const auto& peer : peers_) {
            if (peer.active) {
                active_peers.push_back(peer);
            }
        }
        
        return active_peers;
    }
    
    // Select peers for a speedtest based on strategy
    std::vector<PeerInfo> selectPeers(size_t max_peers) const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        std::vector<PeerInfo> active_peers = getActivePeersUnlocked();
        
        if (active_peers.empty()) {
            return {};
        }
        
        // Limit to available peers
        max_peers = std::min(max_peers, active_peers.size());
        
        switch (selection_strategy_) {
            case PeerSelectionStrategy::PERFORMANCE_BASED:
                return selectByPerformance(active_peers, max_peers);
                
            case PeerSelectionStrategy::OPTIMISTIC_CHOKING:
                return selectWithOptimisticChoking(active_peers, max_peers);
                
            case PeerSelectionStrategy::ROUND_ROBIN:
                return selectRoundRobin(active_peers, max_peers);
                
            case PeerSelectionStrategy::EQUAL_DISTRIBUTION:
            default:
                return selectEqual(active_peers, max_peers);
        }
    }
    
    // Update peer metrics after a test
    void updatePeerMetrics(const PeerId& peer_id, double upload_mbps, double download_mbps, 
                          double latency_ms, bool success) {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        auto it = peer_index_map_.find(peer_id);
        if (it != peer_index_map_.end()) {
            if (peers_[it->second].metrics) {
                peers_[it->second].metrics->updateMetrics(upload_mbps, download_mbps, latency_ms, success);
            }
        }
    }
    
    // Get peer by ID
    PeerInfo* getPeer(const PeerId& peer_id) {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        auto it = peer_index_map_.find(peer_id);
        if (it != peer_index_map_.end()) {
            return &peers_[it->second];
        }
        return nullptr;
    }
    
    // Get pool statistics
    struct PoolStats {
        size_t total_peers;
        size_t active_peers;
        double avg_performance_score;
        double best_upload_speed;
        double best_download_speed;
        PeerId best_performer_id;
    };
    
    PoolStats getStats() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        
        PoolStats stats = {};
        stats.total_peers = peers_.size();
        
        double total_score = 0.0;
        double best_upload = 0.0;
        double best_download = 0.0;
        std::string best_id;
        
        for (const auto& peer : peers_) {
            if (peer.active) {
                stats.active_peers++;
                double score = peer.metrics.getPerformanceScore();
                total_score += score;
                
                if (peer.metrics.upload_throughput > best_upload) {
                    best_upload = peer.metrics.upload_throughput;
                    best_id = peer.id;
                }
                if (peer.metrics.download_throughput > best_download) {
                    best_download = peer.metrics.download_throughput;
                }
            }
        }
        
        stats.avg_performance_score = stats.active_peers > 0 ? total_score / stats.active_peers : 0.0;
        stats.best_upload_speed = best_upload;
        stats.best_download_speed = best_download;
        stats.best_performer_id = best_id;
        
        return stats;
    }
    
    // Clear all peers
    void clear() {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        peers_.clear();
        peer_index_map_.clear();
    }
    
    size_t size() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        return peers_.size();
    }

private:
    // Helper methods for peer selection strategies
    std::vector<PeerInfo> getActivePeersUnlocked() const {
        std::vector<PeerInfo> active_peers;
        for (const auto& peer : peers_) {
            if (peer.active) {
                active_peers.push_back(peer);
            }
        }
        return active_peers;
    }
    
    std::vector<PeerInfo> selectEqual(const std::vector<PeerInfo>& peers, size_t max_peers) const {
        std::vector<PeerInfo> selected(peers.begin(), peers.begin() + max_peers);
        return selected;
    }
    
    std::vector<PeerInfo> selectRoundRobin(const std::vector<PeerInfo>& peers, size_t max_peers) const {
        // Simple round-robin selection
        std::vector<PeerInfo> selected;
        for (size_t i = 0; i < max_peers && i < peers.size(); ++i) {
            selected.push_back(peers[i]);
        }
        return selected;
    }
    
    std::vector<PeerInfo> selectByPerformance(std::vector<PeerInfo> peers, size_t max_peers) const {
        // Sort peers by performance score (descending)
        std::sort(peers.begin(), peers.end(), [](const PeerInfo& a, const PeerInfo& b) {
            return a.metrics.getPerformanceScore() > b.metrics.getPerformanceScore();
        });
        
        std::vector<PeerInfo> selected(peers.begin(), peers.begin() + max_peers);
        return selected;
    }
    
    std::vector<PeerInfo> selectWithOptimisticChoking(std::vector<PeerInfo> peers, size_t max_peers) const {
        if (peers.size() <= max_peers) {
            return peers; // Use all available peers
        }
        
        // Sort by performance
        std::sort(peers.begin(), peers.end(), [](const PeerInfo& a, const PeerInfo& b) {
            return a.metrics.getPerformanceScore() > b.metrics.getPerformanceScore();
        });
        
        std::vector<PeerInfo> selected;
        
        // Calculate split: 80% top performers, 20% for evaluation
        size_t top_performer_count = static_cast<size_t>(max_peers * (1.0 - OPTIMISTIC_RATIO));
        size_t evaluation_count = max_peers - top_performer_count;
        
        // Add top performers
        for (size_t i = 0; i < top_performer_count && i < peers.size(); ++i) {
            selected.push_back(peers[i]);
        }
        
        // Add peers for evaluation (from lower-performing peers)
        for (size_t i = top_performer_count; i < peers.size() && selected.size() < max_peers; ++i) {
            selected.push_back(peers[i]);
        }
        
        return selected;
    }
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_PEER_POOL_H