#ifndef SPEEDTEST_CLIENT_PEER_SELECTION_H
#define SPEEDTEST_CLIENT_PEER_SELECTION_H

#include "common.h"
#include <vector>
#include <map>
#include <memory>
#include <mutex>

namespace speedtest {

class PeerSelection {
public:
    // Selection criteria weights
    struct SelectionCriteria {
        double throughput_weight;
        double latency_weight;
        double reliability_weight;
        double efficiency_weight;
        
        SelectionCriteria() 
            : throughput_weight(0.4)
            , latency_weight(0.3)
            , reliability_weight(0.2)
            , efficiency_weight(0.1) {}
    };

    // Peer scoring information
    struct PeerScore {
        PeerId peer_id;
        double score;
        PerformanceMetrics metrics;
        Timestamp last_evaluated;
    };

    PeerSelection(const SelectionCriteria& criteria = SelectionCriteria());
    ~PeerSelection();

    // Peer management
    void addPeer(const PeerInfo& peer);
    void removePeer(const PeerId& peer_id);
    void updatePeerMetrics(const PeerId& peer_id, const PerformanceMetrics& metrics);

    // Selection algorithms
    std::vector<PeerId> selectBestPeers(size_t count);
    std::vector<PeerId> selectOptimisticCandidates(size_t count);
    PeerId selectReplacementPeer(const PeerId& poor_performer);

    // Optimistic choking
    void performOptimisticChoking(const std::vector<PeerId>& current_active);
    std::vector<PeerId> identifyUnderperformers(const std::vector<PeerId>& active_peers, double threshold = 0.2);

    // Analysis
    std::vector<PeerScore> rankPeers() const;
    double calculatePeerScore(const PeerId& peer_id) const;
    
    // Configuration
    void setSelectionCriteria(const SelectionCriteria& criteria);
    void setActivePeers(const std::vector<PeerId>& active_peers);

private:
    struct PeerData {
        PeerInfo info;
        PerformanceMetrics current_metrics;
        std::vector<PerformanceMetrics> history;
        double score;
        bool is_active;
        Timestamp last_update;
        
        explicit PeerData(const PeerInfo& peer_info)
            : info(peer_info), score(0.0), is_active(false), last_update(std::chrono::steady_clock::now()) {
        }
    };

    SelectionCriteria criteria_;
    mutable std::mutex mutex_;
    std::map<PeerId, std::unique_ptr<PeerData>> peers_;
    std::vector<PeerId> active_peers_;
    
    // Internal methods
    double calculateScore(const PeerData& peer) const;
    double calculateTrend(const std::vector<PerformanceMetrics>& history) const;
    bool isPeerEligible(const PeerData& peer) const;
    
    static constexpr size_t MAX_HISTORY_SIZE = 50;
    static constexpr double MIN_SCORE_THRESHOLD = 0.1;
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_PEER_SELECTION_H