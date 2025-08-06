// Retry Policy with Exponential Backoff Implementation
#include "../../include/error-handling/retry-policy.h"
#include <thread>
#include <cmath>
#include <algorithm>

namespace speedtest {
namespace resilience {

// Static member definitions
std::map<std::string, std::shared_ptr<RetryPolicy>> RetryPolicyFactory::policies_;
std::mutex RetryPolicyFactory::mutex_;

// ExponentialBackoff implementation
ExponentialBackoff::ExponentialBackoff(const RetryConfig& config)
    : config_(config)
    , rng_(std::random_device{}())
    , jitter_dist_(-config.jitter_factor, config.jitter_factor) {
}

std::chrono::milliseconds ExponentialBackoff::calculateDelay(size_t attempt) {
    // Base delay calculation with exponential backoff
    double base_delay = config_.initial_delay.count() * std::pow(config_.backoff_multiplier, attempt);
    
    // Apply jitter if enabled
    if (config_.use_jitter) {
        double jitter = base_delay * jitter_dist_(rng_);
        base_delay += jitter;
    }
    
    // Ensure delay is positive and within bounds
    int64_t delay_ms = static_cast<int64_t>(base_delay);
    delay_ms = std::max(int64_t(0), delay_ms);
    delay_ms = std::min(delay_ms, static_cast<int64_t>(config_.max_delay.count()));
    
    return std::chrono::milliseconds(delay_ms);
}

void ExponentialBackoff::reset() {
    // Reset random number generator for consistent jitter
    rng_.seed(std::random_device{}());
}

// LinearBackoff implementation
LinearBackoff::LinearBackoff(const RetryConfig& config)
    : config_(config)
    , rng_(std::random_device{}())
    , jitter_dist_(-config.jitter_factor, config.jitter_factor) {
}

std::chrono::milliseconds LinearBackoff::calculateDelay(size_t attempt) {
    // Linear increase in delay
    double base_delay = config_.initial_delay.count() * (attempt + 1);
    
    // Apply jitter if enabled
    if (config_.use_jitter) {
        double jitter = base_delay * jitter_dist_(rng_);
        base_delay += jitter;
    }
    
    // Ensure delay is positive and within bounds
    int64_t delay_ms = static_cast<int64_t>(base_delay);
    delay_ms = std::max(int64_t(0), delay_ms);
    delay_ms = std::min(delay_ms, static_cast<int64_t>(config_.max_delay.count()));
    
    return std::chrono::milliseconds(delay_ms);
}

void LinearBackoff::reset() {
    rng_.seed(std::random_device{}());
}

// FixedDelay implementation
FixedDelay::FixedDelay(std::chrono::milliseconds delay)
    : delay_(delay) {
}

std::chrono::milliseconds FixedDelay::calculateDelay(size_t attempt) {
    return delay_;
}

void FixedDelay::reset() {
    // No state to reset for fixed delay
}

// RetryPolicy implementation
RetryPolicy::RetryPolicy(const RetryConfig& config)
    : config_(config)
    , error_classifier_(ErrorClassifierFactory::getInstance())
    , total_attempts_(0)
    , successful_attempts_(0)
    , failed_attempts_(0)
    , exhausted_retries_(0)
    , total_retry_time_ms_(0) {
    
    // Initialize appropriate backoff strategy
    if (config.exponential_backoff) {
        backoff_strategy_ = std::make_shared<ExponentialBackoff>(config);
    } else {
        backoff_strategy_ = std::make_shared<LinearBackoff>(config);
    }
}

bool RetryPolicy::shouldRetry(const ClassifiedError& error) const {
    // Check recovery action
    if (error.recovery_action == RecoveryAction::ABORT_OPERATION ||
        error.recovery_action == RecoveryAction::ESCALATE_TO_ADMIN ||
        error.recovery_action == RecoveryAction::RESTART_SERVICE) {
        return false;
    }
    
    // Check specific error categories
    switch (error.category) {
        case ErrorCategory::NETWORK:
            return config_.retry_on_network_error;
        
        case ErrorCategory::PROTOCOL:
            // Protocol errors usually shouldn't be retried
            return false;
        
        case ErrorCategory::RESOURCE:
            // Resource errors might be temporary
            return error.code == ErrorCode::TOO_MANY_CONNECTIONS ||
                   error.code == ErrorCode::THREAD_POOL_EXHAUSTED;
        
        case ErrorCategory::APPLICATION:
            // Application errors based on specific codes
            return error.code == ErrorCode::PEER_NOT_AVAILABLE ||
                   error.code == ErrorCode::PEER_CAPACITY_EXCEEDED;
        
        default:
            // Unknown errors - retry with backoff
            return true;
    }
}

bool RetryPolicy::shouldRetry(ErrorCode code) const {
    auto error = error_classifier_->classify(code);
    return shouldRetry(error);
}

RetryStats RetryPolicy::getStats() const {
    RetryStats stats;
    stats.total_attempts = total_attempts_;
    stats.successful_attempts = successful_attempts_;
    stats.failed_attempts = failed_attempts_;
    stats.exhausted_retries = exhausted_retries_;
    stats.total_retry_time = std::chrono::milliseconds(total_retry_time_ms_);
    
    if (stats.total_attempts > 0) {
        stats.success_rate = static_cast<double>(stats.successful_attempts) / stats.total_attempts;
    }
    
    return stats;
}

void RetryPolicy::resetStats() {
    total_attempts_ = 0;
    successful_attempts_ = 0;
    failed_attempts_ = 0;
    exhausted_retries_ = 0;
    total_retry_time_ms_ = 0;
}

void RetryPolicy::setBackoffStrategy(std::shared_ptr<BackoffStrategy> strategy) {
    backoff_strategy_ = strategy;
}

void RetryPolicy::setConfig(const RetryConfig& config) {
    config_ = config;
    
    // Update backoff strategy if needed
    if (config.exponential_backoff) {
        backoff_strategy_ = std::make_shared<ExponentialBackoff>(config);
    } else {
        backoff_strategy_ = std::make_shared<LinearBackoff>(config);
    }
}

RetryConfig RetryPolicy::getConfig() const {
    return config_;
}

void RetryPolicy::wait(std::chrono::milliseconds delay) {
    std::this_thread::sleep_for(delay);
}

bool RetryPolicy::isRetriableError(const std::exception& e) const {
    auto error = error_classifier_->classify(e);
    return shouldRetry(error);
}

void RetryPolicy::updateStats(bool success, size_t attempts, std::chrono::milliseconds duration) {
    total_retry_time_ms_ += duration.count();
}

// RetryPolicyFactory implementation
std::shared_ptr<RetryPolicy> RetryPolicyFactory::createDefault() {
    RetryConfig config;
    config.name = "default";
    config.max_attempts = 3;
    config.initial_delay = std::chrono::milliseconds(100);
    config.max_delay = std::chrono::milliseconds(30000);
    config.backoff_multiplier = 2.0;
    config.jitter_factor = 0.25;
    config.exponential_backoff = true;
    config.use_jitter = true;
    
    return std::make_shared<RetryPolicy>(config);
}

std::shared_ptr<RetryPolicy> RetryPolicyFactory::createAggressive() {
    RetryConfig config;
    config.name = "aggressive";
    config.max_attempts = 5;
    config.initial_delay = std::chrono::milliseconds(50);
    config.max_delay = std::chrono::milliseconds(60000);
    config.backoff_multiplier = 3.0;
    config.jitter_factor = 0.3;
    config.exponential_backoff = true;
    config.use_jitter = true;
    config.retry_on_network_error = true;
    config.retry_on_server_error = true;
    
    return std::make_shared<RetryPolicy>(config);
}

std::shared_ptr<RetryPolicy> RetryPolicyFactory::createConservative() {
    RetryConfig config;
    config.name = "conservative";
    config.max_attempts = 2;
    config.initial_delay = std::chrono::milliseconds(200);
    config.max_delay = std::chrono::milliseconds(5000);
    config.backoff_multiplier = 1.5;
    config.jitter_factor = 0.1;
    config.exponential_backoff = true;
    config.use_jitter = true;
    config.retry_on_network_error = true;
    config.retry_on_server_error = false;
    
    return std::make_shared<RetryPolicy>(config);
}

std::shared_ptr<RetryPolicy> RetryPolicyFactory::createNoRetry() {
    RetryConfig config;
    config.name = "no-retry";
    config.max_attempts = 1;
    config.initial_delay = std::chrono::milliseconds(0);
    config.exponential_backoff = false;
    config.use_jitter = false;
    config.retry_on_network_error = false;
    config.retry_on_server_error = false;
    
    return std::make_shared<RetryPolicy>(config);
}

std::shared_ptr<RetryPolicy> RetryPolicyFactory::create(const RetryConfig& config) {
    return std::make_shared<RetryPolicy>(config);
}

std::shared_ptr<RetryPolicy> RetryPolicyFactory::getOrCreate(
    const std::string& name,
    const RetryConfig& config) {
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = policies_.find(name);
    if (it != policies_.end()) {
        return it->second;
    }
    
    auto policy = std::make_shared<RetryPolicy>(config);
    policies_[name] = policy;
    return policy;
}

} // namespace resilience
} // namespace speedtest