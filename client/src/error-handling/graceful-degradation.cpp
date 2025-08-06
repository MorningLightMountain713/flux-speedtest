// Graceful Degradation Strategies Implementation
#include "../../include/error-handling/graceful-degradation.h"
#include <algorithm>
#include <sstream>
#include <iomanip>

namespace speedtest {
namespace resilience {

// Static member definitions
std::map<std::string, std::shared_ptr<DegradationManager>> DegradationManagerFactory::managers_;
std::mutex DegradationManagerFactory::mutex_;

// DegradationManager implementation
DegradationManager::DegradationManager(const DegradationConfig& config)
    : config_(config)
    , current_level_(DegradationLevel::NONE) {
    
    last_decision_.level = DegradationLevel::NONE;
    last_decision_.should_continue_test = true;
    last_decision_.decision_time = std::chrono::system_clock::now();
}

void DegradationManager::setHealthProvider(HealthProvider provider) {
    std::lock_guard<std::mutex> lock(mutex_);
    health_provider_ = provider;
}

void DegradationManager::registerHandler(DegradationLevel level, DegradationHandler handler) {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers_[level].push_back(handler);
}

DegradationDecision DegradationManager::evaluate() {
    std::lock_guard<std::mutex> lock(mutex_);
    
    DegradationDecision decision;
    decision.decision_time = std::chrono::system_clock::now();
    
    // Get current health metrics
    HealthMetrics health;
    if (health_provider_) {
        health = health_provider_();
    } else {
        // Default healthy state if no provider
        health.total_peers = 3;
        health.available_peers = 3;
        health.failed_peers = 0;
        health.average_latency_ms = 10.0;
        health.total_bandwidth_mbps = 1000.0;
        health.error_rate = 0.0;
        health.successful_operations = 10;
        health.failed_operations = 0;
        health.last_update = std::chrono::system_clock::now();
    }
    
    // Calculate degradation level
    decision.level = calculateDegradationLevel(health);
    decision.rationale = generateRationale(decision.level, health);
    
    // Populate feature states and adjustments
    populateFeatureStates(decision);
    
    // Determine if test should continue
    decision.should_continue_test = (decision.level != DegradationLevel::CRITICAL) &&
                                   (health.available_peers >= config_.absolute_minimum_peers);
    
    // Update current state
    current_level_ = decision.level;
    last_decision_ = decision;
    
    // Notify handlers
    notifyHandlers(decision);
    
    return decision;
}

void DegradationManager::forceDegradation(DegradationLevel level, const std::string& reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    DegradationDecision decision;
    decision.level = level;
    decision.rationale = reason.empty() ? "Forced degradation" : reason;
    decision.decision_time = std::chrono::system_clock::now();
    decision.should_continue_test = (level != DegradationLevel::CRITICAL);
    
    populateFeatureStates(decision);
    
    current_level_ = level;
    last_decision_ = decision;
    
    notifyHandlers(decision);
}

void DegradationManager::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    
    current_level_ = DegradationLevel::NONE;
    last_decision_.level = DegradationLevel::NONE;
    last_decision_.rationale = "System reset to normal operation";
    last_decision_.decision_time = std::chrono::system_clock::now();
    last_decision_.should_continue_test = true;
    
    populateFeatureStates(last_decision_);
}

DegradationLevel DegradationManager::getCurrentLevel() const {
    return current_level_.load();
}

DegradationDecision DegradationManager::getLastDecision() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_decision_;
}

void DegradationManager::updateConfig(const DegradationConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = config;
}

DegradationConfig DegradationManager::getConfig() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

bool DegradationManager::shouldReducePeerCount(size_t requested, size_t available) const {
    double ratio = static_cast<double>(available) / requested;
    return ratio < config_.minimum_peer_ratio || available < config_.absolute_minimum_peers;
}

size_t DegradationManager::getAdjustedPeerCount(size_t requested, size_t available) const {
    size_t adjusted = std::max(config_.absolute_minimum_peers, 
                               static_cast<size_t>(requested * config_.minimum_peer_ratio));
    return std::min(adjusted, available);
}

std::chrono::seconds DegradationManager::getAdjustedTestDuration(
    std::chrono::seconds requested, 
    const HealthMetrics& health) const {
    
    DegradationLevel level = getCurrentLevel();
    
    switch (level) {
        case DegradationLevel::NONE:
        case DegradationLevel::MINIMAL:
            return requested;
        
        case DegradationLevel::MODERATE:
            return std::chrono::seconds(requested.count() * 3 / 4);
        
        case DegradationLevel::SEVERE:
            return std::chrono::seconds(requested.count() / 2);
        
        case DegradationLevel::CRITICAL:
            return std::chrono::seconds(requested.count() / 4);
    }
    
    return requested;
}

size_t DegradationManager::getAdjustedChunkSize(size_t requested, const HealthMetrics& health) const {
    DegradationLevel level = getCurrentLevel();
    
    switch (level) {
        case DegradationLevel::NONE:
        case DegradationLevel::MINIMAL:
            return requested;
        
        case DegradationLevel::MODERATE:
            return requested / 2;
        
        case DegradationLevel::SEVERE:
        case DegradationLevel::CRITICAL:
            return std::max(size_t(4), requested / 4);  // Minimum 4KB chunks
    }
    
    return requested;
}

bool DegradationManager::isJsonOutputEnabled() const {
    DegradationLevel level = getCurrentLevel();
    return config_.enable_json_output && level < DegradationLevel::SEVERE;
}

bool DegradationManager::isDetailedMetricsEnabled() const {
    DegradationLevel level = getCurrentLevel();
    return config_.enable_detailed_metrics && level < DegradationLevel::MODERATE;
}

bool DegradationManager::isPeerRankingEnabled() const {
    DegradationLevel level = getCurrentLevel();
    return config_.enable_peer_ranking && level < DegradationLevel::MODERATE;
}

bool DegradationManager::isConcurrentTestingEnabled() const {
    DegradationLevel level = getCurrentLevel();
    return config_.enable_concurrent_testing && level < DegradationLevel::SEVERE;
}

DegradationLevel DegradationManager::calculateDegradationLevel(const HealthMetrics& health) {
    // Critical: System cannot function
    if (health.available_peers < config_.absolute_minimum_peers ||
        health.error_rate >= 0.9) {
        return DegradationLevel::CRITICAL;
    }
    
    // Severe: Major functionality compromised
    double peer_ratio = static_cast<double>(health.available_peers) / 
                       std::max(size_t(1), health.total_peers);
    if (peer_ratio < 0.2 ||
        health.error_rate >= 0.7 ||
        health.average_latency_ms > config_.maximum_latency.count() * 2) {
        return DegradationLevel::SEVERE;
    }
    
    // Moderate: Noticeable degradation
    if (peer_ratio < config_.minimum_peer_ratio ||
        health.error_rate >= config_.maximum_error_rate ||
        health.average_latency_ms > config_.maximum_latency.count()) {
        return DegradationLevel::MODERATE;
    }
    
    // Minimal: Slight issues
    if (peer_ratio < 0.8 ||
        health.error_rate >= 0.1 ||
        health.average_latency_ms > config_.maximum_latency.count() / 2) {
        return DegradationLevel::MINIMAL;
    }
    
    return DegradationLevel::NONE;
}

std::string DegradationManager::generateRationale(DegradationLevel level, const HealthMetrics& health) {
    std::stringstream ss;
    
    switch (level) {
        case DegradationLevel::NONE:
            ss << "System operating normally";
            break;
        
        case DegradationLevel::MINIMAL:
            ss << "Minor performance degradation detected";
            break;
        
        case DegradationLevel::MODERATE:
            ss << "Moderate degradation - ";
            if (health.available_peers < health.total_peers * config_.minimum_peer_ratio) {
                ss << "insufficient peers (" << health.available_peers << "/" << health.total_peers << ")";
            } else if (health.error_rate >= config_.maximum_error_rate) {
                ss << "high error rate (" << std::fixed << std::setprecision(1) << health.error_rate * 100 << "%)";
            } else {
                ss << "high latency (" << health.average_latency_ms << "ms)";
            }
            break;
        
        case DegradationLevel::SEVERE:
            ss << "Severe degradation - ";
            if (health.available_peers < health.total_peers * 0.2) {
                ss << "critical peer shortage";
            } else {
                ss << "system instability detected";
            }
            break;
        
        case DegradationLevel::CRITICAL:
            ss << "Critical system state - ";
            if (health.available_peers < config_.absolute_minimum_peers) {
                ss << "no functional peers";
            } else {
                ss << "system failure imminent";
            }
            break;
    }
    
    return ss.str();
}

void DegradationManager::populateFeatureStates(DegradationDecision& decision) {
    // Clear previous states
    decision.enabled_features.clear();
    decision.disabled_features.clear();
    decision.adjustments.clear();
    
    // Based on degradation level, populate feature states
    switch (decision.level) {
        case DegradationLevel::NONE:
            decision.enabled_features = {"all_features", "full_performance", "detailed_metrics"};
            break;
        
        case DegradationLevel::MINIMAL:
            decision.enabled_features = {"core_functionality", "reduced_metrics"};
            decision.adjustments["performance"] = "95%";
            break;
        
        case DegradationLevel::MODERATE:
            decision.enabled_features = {"basic_testing", "essential_metrics"};
            decision.disabled_features = {"peer_ranking", "detailed_analysis"};
            decision.adjustments["peer_count"] = "reduced";
            decision.adjustments["performance"] = "75%";
            break;
        
        case DegradationLevel::SEVERE:
            decision.enabled_features = {"minimal_testing"};
            decision.disabled_features = {"concurrent_testing", "json_output", "advanced_features"};
            decision.adjustments["peer_count"] = "minimal";
            decision.adjustments["test_duration"] = "reduced";
            decision.adjustments["performance"] = "50%";
            break;
        
        case DegradationLevel::CRITICAL:
            decision.enabled_features = {"error_reporting"};
            decision.disabled_features = {"all_testing", "metrics", "analysis"};
            decision.adjustments["operation"] = "emergency_mode";
            break;
    }
}

void DegradationManager::notifyHandlers(const DegradationDecision& decision) {
    auto it = handlers_.find(decision.level);
    if (it != handlers_.end()) {
        for (const auto& handler : it->second) {
            handler(decision);
        }
    }
}

// TestConfigAdjuster implementation
TestConfigAdjuster::TestConfigAdjuster(std::shared_ptr<DegradationManager> manager)
    : degradation_manager_(manager) {
}

TestConfigAdjuster::TestParams TestConfigAdjuster::adjustParameters(const TestParams& requested) {
    TestParams adjusted = requested;
    
    if (!degradation_manager_) {
        return adjusted;
    }
    
    // Get current degradation state
    auto decision = degradation_manager_->getLastDecision();
    
    switch (decision.level) {
        case DegradationLevel::NONE:
            // No adjustments needed
            break;
        
        case DegradationLevel::MINIMAL:
            // Minor adjustments
            adjusted.enable_verbose_output = false;
            break;
        
        case DegradationLevel::MODERATE:
            // Significant adjustments
            adjusted.peer_count = std::max(size_t(1), adjusted.peer_count / 2);
            adjusted.test_duration = std::chrono::seconds(adjusted.test_duration.count() * 3 / 4);
            adjusted.chunk_size_kb = std::max(size_t(4), adjusted.chunk_size_kb / 2);
            adjusted.enable_verbose_output = false;
            break;
        
        case DegradationLevel::SEVERE:
            // Major adjustments
            adjusted.peer_count = 1;
            adjusted.test_duration = std::chrono::seconds(adjusted.test_duration.count() / 2);
            adjusted.chunk_size_kb = std::max(size_t(4), adjusted.chunk_size_kb / 4);
            adjusted.enable_json_output = false;
            adjusted.enable_verbose_output = false;
            break;
        
        case DegradationLevel::CRITICAL:
            // Emergency mode - minimal testing
            adjusted.peer_count = 1;
            adjusted.test_duration = std::chrono::seconds(5);  // Very short test
            adjusted.chunk_size_kb = 4;  // Minimum chunk size
            adjusted.enable_upload = false;  // Download only
            adjusted.enable_json_output = false;
            adjusted.enable_verbose_output = false;
            break;
    }
    
    return adjusted;
}

std::string TestConfigAdjuster::getDegradationMessage() {
    if (!degradation_manager_) {
        return "";
    }
    
    auto decision = degradation_manager_->getLastDecision();
    
    switch (decision.level) {
        case DegradationLevel::NONE:
            return "";
        
        case DegradationLevel::MINIMAL:
            return "Running in reduced performance mode due to minor issues";
        
        case DegradationLevel::MODERATE:
            return "Operating in degraded mode: " + decision.rationale;
        
        case DegradationLevel::SEVERE:
            return "Severe degradation detected: " + decision.rationale;
        
        case DegradationLevel::CRITICAL:
            return "CRITICAL: System operating in emergency mode: " + decision.rationale;
    }
    
    return "";
}

std::vector<std::string> TestConfigAdjuster::getDegradationWarnings() {
    std::vector<std::string> warnings;
    
    if (!degradation_manager_) {
        return warnings;
    }
    
    auto decision = degradation_manager_->getLastDecision();
    
    if (decision.level >= DegradationLevel::MODERATE) {
        warnings.push_back("Test parameters have been automatically adjusted");
        warnings.push_back("Results may not reflect full system capacity");
    }
    
    if (!decision.disabled_features.empty()) {
        warnings.push_back("Some features have been disabled: " + 
                          decision.disabled_features[0] + 
                          (decision.disabled_features.size() > 1 ? " (and others)" : ""));
    }
    
    if (!decision.should_continue_test) {
        warnings.push_back("WARNING: System state may prevent reliable testing");
    }
    
    return warnings;
}

// PeerHealthTracker implementation
PeerHealthTracker::PeerHealthTracker() {
}

void PeerHealthTracker::recordSuccess(const std::string& peer_id, 
                                     std::chrono::milliseconds latency, 
                                     double bandwidth_mbps) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto& health = peer_health_[peer_id];
    health.peer_id = peer_id;
    health.is_available = true;
    health.latency = latency;
    health.bandwidth_mbps = bandwidth_mbps;
    health.successful_operations++;
    health.last_success = std::chrono::system_clock::now();
    
    updatePeerCircuitBreaker(peer_id);
}

void PeerHealthTracker::recordFailure(const std::string& peer_id, const ClassifiedError& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto& health = peer_health_[peer_id];
    health.peer_id = peer_id;
    health.failed_operations++;
    health.last_failure = std::chrono::system_clock::now();
    
    // Determine availability based on error severity
    if (error.severity >= ErrorSeverity::CRITICAL) {
        health.is_available = false;
    }
    
    updatePeerCircuitBreaker(peer_id);
}

PeerHealthTracker::PeerHealth PeerHealthTracker::getPeerHealth(const std::string& peer_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = peer_health_.find(peer_id);
    if (it != peer_health_.end()) {
        return it->second;
    }
    
    // Return default health for unknown peer
    PeerHealth health;
    health.peer_id = peer_id;
    return health;
}

std::vector<std::string> PeerHealthTracker::getHealthyPeers() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<std::string> healthy;
    for (const auto& [peer_id, health] : peer_health_) {
        if (health.is_available && 
            (!health.circuit_breaker || health.circuit_breaker->canExecute())) {
            healthy.push_back(peer_id);
        }
    }
    return healthy;
}

std::vector<std::string> PeerHealthTracker::getUnhealthyPeers() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<std::string> unhealthy;
    for (const auto& [peer_id, health] : peer_health_) {
        if (!health.is_available || 
            (health.circuit_breaker && !health.circuit_breaker->canExecute())) {
            unhealthy.push_back(peer_id);
        }
    }
    return unhealthy;
}

HealthMetrics PeerHealthTracker::getAggregateHealth() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    HealthMetrics metrics;
    metrics.total_peers = peer_health_.size();
    metrics.last_update = std::chrono::system_clock::now();
    
    if (metrics.total_peers == 0) {
        return metrics;
    }
    
    double total_latency = 0.0;
    size_t latency_count = 0;
    
    for (const auto& [peer_id, health] : peer_health_) {
        if (health.is_available) {
            metrics.available_peers++;
            metrics.total_bandwidth_mbps += health.bandwidth_mbps;
            
            if (health.latency.count() > 0) {
                total_latency += health.latency.count();
                latency_count++;
            }
        } else {
            metrics.failed_peers++;
        }
        
        metrics.successful_operations += health.successful_operations;
        metrics.failed_operations += health.failed_operations;
    }
    
    // Calculate averages
    if (latency_count > 0) {
        metrics.average_latency_ms = total_latency / latency_count;
    }
    
    size_t total_operations = metrics.successful_operations + metrics.failed_operations;
    if (total_operations > 0) {
        metrics.error_rate = static_cast<double>(metrics.failed_operations) / total_operations;
    }
    
    return metrics;
}

void PeerHealthTracker::cleanup(std::chrono::minutes max_age) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto now = std::chrono::system_clock::now();
    auto cutoff_time = now - max_age;
    
    auto it = peer_health_.begin();
    while (it != peer_health_.end()) {
        const auto& health = it->second;
        
        // Remove peers that haven't been active recently
        if (health.last_success < cutoff_time && health.last_failure < cutoff_time) {
            it = peer_health_.erase(it);
        } else {
            ++it;
        }
    }
}

void PeerHealthTracker::updatePeerCircuitBreaker(const std::string& peer_id) {
    auto& health = peer_health_[peer_id];
    
    if (!health.circuit_breaker) {
        CircuitBreakerConfig cb_config;
        cb_config.name = "peer_" + peer_id;
        cb_config.failure_threshold = 3;
        cb_config.recovery_timeout = std::chrono::milliseconds(30000);
        
        health.circuit_breaker = std::make_shared<CircuitBreaker>(cb_config);
    }
}

// DegradationManagerFactory implementation
std::shared_ptr<DegradationManager> DegradationManagerFactory::createDefault() {
    DegradationConfig config;
    config.name = "default";
    return std::make_shared<DegradationManager>(config);
}

std::shared_ptr<DegradationManager> DegradationManagerFactory::createLenient() {
    DegradationConfig config;
    config.name = "lenient";
    config.minimum_peer_ratio = 0.2;  // Allow fewer peers
    config.maximum_error_rate = 0.7;  // Higher error tolerance
    config.fallback_to_single_peer = true;
    
    return std::make_shared<DegradationManager>(config);
}

std::shared_ptr<DegradationManager> DegradationManagerFactory::createStrict() {
    DegradationConfig config;
    config.name = "strict";
    config.minimum_peer_ratio = 0.8;  // Require most peers
    config.maximum_error_rate = 0.1;  // Low error tolerance
    config.maximum_latency = std::chrono::milliseconds(1000);  // Strict latency
    
    return std::make_shared<DegradationManager>(config);
}

std::shared_ptr<DegradationManager> DegradationManagerFactory::createTesting() {
    DegradationConfig config;
    config.name = "testing";
    config.minimum_peer_ratio = 0.1;
    config.absolute_minimum_peers = 1;
    config.maximum_error_rate = 0.9;
    config.provide_partial_results = true;
    
    return std::make_shared<DegradationManager>(config);
}

std::shared_ptr<DegradationManager> DegradationManagerFactory::create(const DegradationConfig& config) {
    return std::make_shared<DegradationManager>(config);
}

std::shared_ptr<DegradationManager> DegradationManagerFactory::getOrCreate(
    const std::string& name,
    const DegradationConfig& config) {
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = managers_.find(name);
    if (it != managers_.end()) {
        return it->second;
    }
    
    auto manager = std::make_shared<DegradationManager>(config);
    managers_[name] = manager;
    return manager;
}

} // namespace resilience
} // namespace speedtest