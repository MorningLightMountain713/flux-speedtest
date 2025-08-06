// Graceful Degradation Strategies for Production Resilience
// Ensures system continues operating at reduced capacity when facing failures

#ifndef GRACEFUL_DEGRADATION_H
#define GRACEFUL_DEGRADATION_H

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "error-classifier.h"
#include "circuit-breaker.h"

namespace speedtest {
namespace resilience {

// Degradation levels for different failure scenarios
enum class DegradationLevel {
    NONE = 0,       // Full functionality
    MINIMAL = 1,    // Slight reduction in performance/features
    MODERATE = 2,   // Significant reduction but core functionality intact
    SEVERE = 3,     // Only essential functions available
    CRITICAL = 4    // Bare minimum to keep system running
};

// Degradation strategy configuration
struct DegradationConfig {
    // Peer thresholds
    double minimum_peer_ratio = 0.3;  // Minimum 30% of requested peers
    size_t absolute_minimum_peers = 1;
    
    // Performance thresholds
    double minimum_bandwidth_ratio = 0.1;  // 10% of expected bandwidth
    std::chrono::milliseconds maximum_latency = std::chrono::milliseconds(5000);
    
    // Time thresholds
    std::chrono::milliseconds connection_timeout = std::chrono::milliseconds(30000);
    std::chrono::milliseconds test_timeout = std::chrono::milliseconds(300000);
    
    // Quality thresholds
    double maximum_error_rate = 0.5;  // 50% error rate triggers degradation
    size_t minimum_successful_operations = 1;
    
    // Feature toggles
    bool enable_json_output = true;
    bool enable_detailed_metrics = true;
    bool enable_peer_ranking = true;
    bool enable_concurrent_testing = true;
    
    // Fallback options
    bool fallback_to_single_peer = true;
    bool fallback_to_reduced_duration = true;
    bool fallback_to_smaller_chunks = true;
    bool provide_partial_results = true;
    
    std::string name = "default";
};

// System health metrics
struct HealthMetrics {
    size_t total_peers = 0;
    size_t available_peers = 0;
    size_t failed_peers = 0;
    double average_latency_ms = 0.0;
    double total_bandwidth_mbps = 0.0;
    double error_rate = 0.0;
    size_t successful_operations = 0;
    size_t failed_operations = 0;
    std::chrono::system_clock::time_point last_update;
};

// Degradation decision with rationale
struct DegradationDecision {
    DegradationLevel level = DegradationLevel::NONE;
    std::string rationale;
    std::vector<std::string> enabled_features;
    std::vector<std::string> disabled_features;
    std::map<std::string, std::string> adjustments;  // Parameter adjustments
    bool should_continue_test = true;
    std::chrono::system_clock::time_point decision_time;
};

// Graceful degradation manager
class DegradationManager {
public:
    using HealthProvider = std::function<HealthMetrics()>;
    using DegradationHandler = std::function<void(const DegradationDecision&)>;
    
    explicit DegradationManager(const DegradationConfig& config = DegradationConfig());
    ~DegradationManager() = default;
    
    // Set health metrics provider
    void setHealthProvider(HealthProvider provider);
    
    // Register degradation handlers
    void registerHandler(DegradationLevel level, DegradationHandler handler);
    
    // Evaluate current system state and make degradation decision
    DegradationDecision evaluate();
    
    // Force specific degradation level (for testing/emergency)
    void forceDegradation(DegradationLevel level, const std::string& reason = "");
    
    // Reset to normal operation
    void reset();
    
    // Get current degradation state
    DegradationLevel getCurrentLevel() const;
    DegradationDecision getLastDecision() const;
    
    // Update configuration
    void updateConfig(const DegradationConfig& config);
    DegradationConfig getConfig() const;
    
    // Specific degradation checks
    bool shouldReducePeerCount(size_t requested, size_t available) const;
    size_t getAdjustedPeerCount(size_t requested, size_t available) const;
    std::chrono::seconds getAdjustedTestDuration(std::chrono::seconds requested, const HealthMetrics& health) const;
    size_t getAdjustedChunkSize(size_t requested, const HealthMetrics& health) const;
    
    // Feature availability checks
    bool isJsonOutputEnabled() const;
    bool isDetailedMetricsEnabled() const;
    bool isPeerRankingEnabled() const;
    bool isConcurrentTestingEnabled() const;
    
private:
    DegradationConfig config_;
    std::atomic<DegradationLevel> current_level_;
    DegradationDecision last_decision_;
    HealthProvider health_provider_;
    std::map<DegradationLevel, std::vector<DegradationHandler>> handlers_;
    mutable std::mutex mutex_;
    
    // Decision logic
    DegradationLevel calculateDegradationLevel(const HealthMetrics& health);
    std::string generateRationale(DegradationLevel level, const HealthMetrics& health);
    void populateFeatureStates(DegradationDecision& decision);
    void notifyHandlers(const DegradationDecision& decision);
};

// Test configuration adjuster based on degradation state
class TestConfigAdjuster {
public:
    struct TestParams {
        size_t peer_count = 3;
        std::chrono::seconds test_duration = std::chrono::seconds(10);
        size_t chunk_size_kb = 64;
        bool enable_upload = true;
        bool enable_download = true;
        bool enable_json_output = true;
        bool enable_verbose_output = true;
    };
    
    TestConfigAdjuster(std::shared_ptr<DegradationManager> manager);
    
    // Adjust test parameters based on current degradation state
    TestParams adjustParameters(const TestParams& requested);
    
    // Get degradation-appropriate error messages
    std::string getDegradationMessage();
    std::vector<std::string> getDegradationWarnings();
    
private:
    std::shared_ptr<DegradationManager> degradation_manager_;
};

// Peer health tracker for degradation decisions
class PeerHealthTracker {
public:
    struct PeerHealth {
        std::string peer_id;
        bool is_available = true;
        std::chrono::milliseconds latency = std::chrono::milliseconds(0);
        double bandwidth_mbps = 0.0;
        size_t successful_operations = 0;
        size_t failed_operations = 0;
        std::chrono::system_clock::time_point last_success;
        std::chrono::system_clock::time_point last_failure;
        std::shared_ptr<CircuitBreaker> circuit_breaker;
    };
    
    PeerHealthTracker();
    
    // Track peer operations
    void recordSuccess(const std::string& peer_id, std::chrono::milliseconds latency, double bandwidth_mbps);
    void recordFailure(const std::string& peer_id, const ClassifiedError& error);
    
    // Get peer health information
    PeerHealth getPeerHealth(const std::string& peer_id) const;
    std::vector<std::string> getHealthyPeers() const;
    std::vector<std::string> getUnhealthyPeers() const;
    
    // Get aggregate health metrics
    HealthMetrics getAggregateHealth() const;
    
    // Clean up old peer data
    void cleanup(std::chrono::minutes max_age = std::chrono::minutes(60));
    
private:
    std::map<std::string, PeerHealth> peer_health_;
    mutable std::mutex mutex_;
    
    void updatePeerCircuitBreaker(const std::string& peer_id);
};

// Factory for creating degradation managers
class DegradationManagerFactory {
public:
    // Create managers with preset configurations
    static std::shared_ptr<DegradationManager> createDefault();
    static std::shared_ptr<DegradationManager> createLenient();  // More tolerant of failures
    static std::shared_ptr<DegradationManager> createStrict();   // Quick to degrade
    static std::shared_ptr<DegradationManager> createTesting();  // Suitable for testing
    
    // Create with custom config
    static std::shared_ptr<DegradationManager> create(const DegradationConfig& config);
    
    // Get or create named instance
    static std::shared_ptr<DegradationManager> getOrCreate(const std::string& name, const DegradationConfig& config);
    
private:
    static std::map<std::string, std::shared_ptr<DegradationManager>> managers_;
    static std::mutex mutex_;
};

} // namespace resilience
} // namespace speedtest

#endif // GRACEFUL_DEGRADATION_H