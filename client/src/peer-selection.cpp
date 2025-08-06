#include "peer-selection.h"
#include <algorithm>
#include <numeric>
#include <random>
#include <cmath>

namespace speedtest {

PeerSelection::PeerSelection(const SelectionCriteria& criteria)
    : criteria_(criteria) {
}

PeerSelection::~PeerSelection() {
}

void PeerSelection::addPeer(const PeerInfo& peer) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (peers_.find(peer.id) != peers_.end()) {
        return; // Peer already exists
    }
    
    auto peer_data = std::make_unique<PeerData>();
    peer_data->info = peer;
    peer_data->score = 0.0;
    peer_data->is_active = false;
    peer_data->last_update = std::chrono::steady_clock::now();
    
    // Initialize with estimated metrics
    peer_data->current_metrics.throughput = peer.estimated_throughput;
    peer_data->current_metrics.success_rate = peer.reliability_score;
    peer_data->current_metrics.timestamp = peer_data->last_update;
    
    peers_[peer.id] = std::move(peer_data);
}

void PeerSelection::removePeer(const PeerId& peer_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    peers_.erase(peer_id);
    
    // Remove from active peers list
    auto it = std::find(active_peers_.begin(), active_peers_.end(), peer_id);
    if (it != active_peers_.end()) {
        active_peers_.erase(it);
    }
}

void PeerSelection::updatePeerMetrics(const PeerId& peer_id, const PerformanceMetrics& metrics) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = peers_.find(peer_id);
    if (it == peers_.end()) {
        return; // Peer not found
    }
    
    auto& peer_data = it->second;
    peer_data->current_metrics = metrics;
    peer_data->last_update = std::chrono::steady_clock::now();
    
    // Add to history
    peer_data->history.push_back(metrics);
    
    // Limit history size
    if (peer_data->history.size() > MAX_HISTORY_SIZE) {
        peer_data->history.erase(peer_data->history.begin());
    }
    
    // Recalculate score
    peer_data->score = calculateScore(*peer_data);
}

std::vector<PeerId> PeerSelection::selectBestPeers(size_t count) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<PeerScore> ranked_peers = rankPeers();
    
    std::vector<PeerId> selected;
    selected.reserve(std::min(count, ranked_peers.size()));
    
    for (size_t i = 0; i < std::min(count, ranked_peers.size()); ++i) {
        if (ranked_peers[i].score >= MIN_SCORE_THRESHOLD) {
            selected.push_back(ranked_peers[i].peer_id);
        }
    }
    
    return selected;
}

std::vector<PeerId> PeerSelection::selectOptimisticCandidates(size_t count) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<PeerId> candidates;
    
    // Find peers not currently active
    for (const auto& pair : peers_) {
        const auto& peer_data = pair.second;
        if (!peer_data->is_active && isPeerEligible(*peer_data)) {
            candidates.push_back(pair.first);
        }
    }
    
    // Randomly shuffle and select
    if (!candidates.empty()) {
        static std::random_device rd;
        static std::mt19937 gen(rd());
        std::shuffle(candidates.begin(), candidates.end(), gen);
        
        if (candidates.size() > count) {
            candidates.resize(count);
        }
    }
    
    return candidates;
}

PeerId PeerSelection::selectReplacementPeer(const PeerId& poor_performer) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Find the best non-active peer
    double best_score = 0.0;
    PeerId best_peer;
    
    for (const auto& pair : peers_) {
        const auto& peer_data = pair.second;
        if (!peer_data->is_active && 
            isPeerEligible(*peer_data) && 
            peer_data->score > best_score &&
            pair.first != poor_performer) {
            
            best_score = peer_data->score;
            best_peer = pair.first;
        }
    }
    
    return best_peer;
}

void PeerSelection::performOptimisticChoking(const std::vector<PeerId>& current_active) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Update active peer status
    for (auto& pair : peers_) {
        auto& peer_data = pair.second;
        peer_data->is_active = std::find(current_active.begin(), current_active.end(), pair.first) != current_active.end();
    }
    
    active_peers_ = current_active;
    
    // Identify underperformers for potential replacement
    auto underperformers = identifyUnderperformers(current_active);
    
    // For each underperformer, consider replacement
    for (const auto& underperformer : underperformers) {
        auto replacement = selectReplacementPeer(underperformer);
        if (!replacement.empty()) {
            // Signal for replacement (would be handled by PeerManager)
            // This is where we'd trigger actual peer replacement
        }
    }
}

std::vector<PeerId> PeerSelection::identifyUnderperformers(const std::vector<PeerId>& active_peers, double threshold) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (active_peers.empty()) {
        return {};
    }
    
    // Calculate average performance of active peers
    double total_score = 0.0;
    size_t valid_peers = 0;
    
    for (const auto& peer_id : active_peers) {
        auto it = peers_.find(peer_id);
        if (it != peers_.end()) {
            total_score += it->second->score;
            valid_peers++;
        }
    }
    
    if (valid_peers == 0) {
        return {};
    }
    
    double average_score = total_score / valid_peers;
    double underperformer_threshold = average_score * (1.0 - threshold);
    
    std::vector<PeerId> underperformers;
    for (const auto& peer_id : active_peers) {
        auto it = peers_.find(peer_id);
        if (it != peers_.end() && it->second->score < underperformer_threshold) {
            underperformers.push_back(peer_id);
        }
    }
    
    return underperformers;
}

std::vector<PeerSelection::PeerScore> PeerSelection::rankPeers() const {
    std::vector<PeerScore> scores;
    
    for (const auto& pair : peers_) {
        const auto& peer_data = pair.second;
        
        PeerScore score;
        score.peer_id = pair.first;
        score.score = peer_data->score;
        score.metrics = peer_data->current_metrics;
        score.last_evaluated = peer_data->last_update;
        
        scores.push_back(score);
    }
    
    // Sort by score (descending)
    std::sort(scores.begin(), scores.end(), [](const PeerScore& a, const PeerScore& b) {
        return a.score > b.score;
    });
    
    return scores;
}

double PeerSelection::calculatePeerScore(const PeerId& peer_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = peers_.find(peer_id);
    if (it != peers_.end()) {
        return it->second->score;
    }
    
    return 0.0;
}

void PeerSelection::setSelectionCriteria(const SelectionCriteria& criteria) {
    std::lock_guard<std::mutex> lock(mutex_);
    criteria_ = criteria;
    
    // Recalculate all peer scores
    for (auto& pair : peers_) {
        pair.second->score = calculateScore(*pair.second);
    }
}

void PeerSelection::setActivePeers(const std::vector<PeerId>& active_peers) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Update active status
    for (auto& pair : peers_) {
        auto& peer_data = pair.second;
        peer_data->is_active = std::find(active_peers.begin(), active_peers.end(), pair.first) != active_peers.end();
    }
    
    active_peers_ = active_peers;
}

double PeerSelection::calculateScore(const PeerData& peer) const {
    const auto& metrics = peer.current_metrics;
    
    // Normalize metrics (simplified scoring)
    double throughput_score = std::min(metrics.throughput / 10000000.0, 1.0); // Normalize to 10 MBps (80 Mbps) max
    double latency_score = std::max(0.0, 1.0 - (metrics.latency / 1000.0)); // Normalize to 1s max latency
    double reliability_score = metrics.success_rate;
    
    // Calculate trend from history
    double trend_score = calculateTrend(peer.history);
    double efficiency_score = (throughput_score + reliability_score) / 2.0;
    
    // Weighted combination
    double total_score = 
        throughput_score * criteria_.throughput_weight +
        latency_score * criteria_.latency_weight +
        reliability_score * criteria_.reliability_weight +
        (efficiency_score + trend_score) / 2.0 * criteria_.efficiency_weight;
    
    return std::max(0.0, std::min(total_score, 1.0));
}

double PeerSelection::calculateTrend(const std::vector<PerformanceMetrics>& history) const {
    if (history.size() < 2) {
        return 0.5; // Neutral trend
    }
    
    // Simple linear trend calculation
    size_t n = history.size();
    size_t recent_count = std::min(n, size_t(10)); // Last 10 samples
    
    if (recent_count < 2) {
        return 0.5;
    }
    
    double sum_throughput = 0.0;
    for (size_t i = n - recent_count; i < n; ++i) {
        sum_throughput += history[i].throughput;
    }
    
    double avg_recent = sum_throughput / recent_count;
    double avg_earlier = 0.0;
    
    if (n > recent_count) {
        size_t earlier_count = std::min(recent_count, n - recent_count);
        for (size_t i = n - recent_count - earlier_count; i < n - recent_count; ++i) {
            avg_earlier += history[i].throughput;
        }
        avg_earlier /= earlier_count;
        
        // Trend: positive if recent > earlier
        double trend = (avg_recent - avg_earlier) / (avg_earlier + 1.0);
        return std::max(0.0, std::min(0.5 + trend, 1.0));
    }
    
    return 0.5; // Neutral if insufficient data
}

bool PeerSelection::isPeerEligible(const PeerData& peer) const {
    // Check if peer has been updated recently (within last 60 seconds)
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - peer.last_update);
    
    if (elapsed.count() > 60) {
        return false; // Stale data
    }
    
    // Check minimum performance thresholds
    return peer.current_metrics.success_rate >= 0.5 && // At least 50% success rate
           peer.current_metrics.throughput > 0;         // Some throughput
}

} // namespace speedtest