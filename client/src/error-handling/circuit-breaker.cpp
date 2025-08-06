// Circuit Breaker Pattern Implementation
#include "../../include/error-handling/circuit-breaker.h"
#include <algorithm>
#include <iostream>

namespace speedtest {
namespace resilience {

// Static member definitions
std::mutex CircuitBreakerFactory::mutex_;
std::map<std::string, std::shared_ptr<CircuitBreaker>> CircuitBreakerFactory::breakers_;

CircuitBreaker::CircuitBreaker(const CircuitBreakerConfig& config)
    : config_(config)
    , state_(CircuitState::CLOSED)
    , consecutive_successes_(0)
    , total_calls_(0)
    , successful_calls_(0)
    , failed_calls_(0)
    , rejected_calls_(0) {
    // Initialize timestamps
    last_failure_time_ = Clock::now();
    circuit_open_time_ = Clock::now();
}

void CircuitBreaker::recordSuccess() {
    successful_calls_++;
    consecutive_successes_++;
    
    // Check if we should close the circuit from half-open state
    if (state_ == CircuitState::HALF_OPEN && shouldTransitionToClosed()) {
        transitionToClosed();
    }
}

void CircuitBreaker::recordFailure() {
    failed_calls_++;
    consecutive_successes_ = 0;
    last_failure_time_ = Clock::now();
    failure_timestamps_.push_back(Clock::now());
    
    // Clean up old failure timestamps
    cleanupOldFailures();
    
    // Check if we should open the circuit
    if (state_ == CircuitState::CLOSED && shouldTransitionToOpen()) {
        transitionToOpen();
    } else if (state_ == CircuitState::HALF_OPEN) {
        // Any failure in half-open state reopens the circuit
        transitionToOpen();
    }
}

void CircuitBreaker::transitionToOpen() {
    state_ = CircuitState::OPEN;
    circuit_open_time_ = Clock::now();
    consecutive_successes_ = 0;
    
    std::cerr << "[CircuitBreaker:" << config_.name << "] Circuit OPENED due to excessive failures" << std::endl;
}

void CircuitBreaker::transitionToHalfOpen() {
    state_ = CircuitState::HALF_OPEN;
    consecutive_successes_ = 0;
    failure_timestamps_.clear();
    
    std::cerr << "[CircuitBreaker:" << config_.name << "] Circuit transitioned to HALF-OPEN for testing" << std::endl;
}

void CircuitBreaker::transitionToClosed() {
    state_ = CircuitState::CLOSED;
    consecutive_successes_ = 0;
    failure_timestamps_.clear();
    
    std::cerr << "[CircuitBreaker:" << config_.name << "] Circuit CLOSED - service recovered" << std::endl;
}

bool CircuitBreaker::shouldTransitionToOpen() const {
    // Count recent failures within the time window
    return failure_timestamps_.size() >= config_.failure_threshold;
}

bool CircuitBreaker::shouldTransitionToClosed() const {
    // Check if we have enough consecutive successes in half-open state
    return consecutive_successes_ >= config_.success_threshold;
}

void CircuitBreaker::checkStateTransition() {
    if (state_ == CircuitState::OPEN) {
        // Check if enough time has passed to try half-open
        auto now = Clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - circuit_open_time_);
        
        if (elapsed >= config_.recovery_timeout) {
            transitionToHalfOpen();
        }
    }
}

void CircuitBreaker::cleanupOldFailures() {
    auto now = Clock::now();
    auto cutoff_time = now - config_.failure_window;
    
    // Remove failures older than the time window
    failure_timestamps_.erase(
        std::remove_if(failure_timestamps_.begin(), failure_timestamps_.end(),
            [cutoff_time](const TimePoint& timestamp) {
                return timestamp < cutoff_time;
            }),
        failure_timestamps_.end()
    );
}

void CircuitBreaker::trip() {
    std::lock_guard<std::mutex> lock(mutex_);
    transitionToOpen();
}

void CircuitBreaker::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    transitionToClosed();
}

CircuitState CircuitBreaker::getState() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_.load();
}

CircuitBreakerStats CircuitBreaker::getStats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    CircuitBreakerStats stats;
    stats.total_calls = total_calls_;
    stats.successful_calls = successful_calls_;
    stats.failed_calls = failed_calls_;
    stats.rejected_calls = rejected_calls_;
    stats.current_state = state_;
    stats.last_state_change = circuit_open_time_;
    
    if (stats.total_calls > 0) {
        stats.failure_rate = static_cast<double>(stats.failed_calls + stats.rejected_calls) / stats.total_calls;
    }
    
    return stats;
}

bool CircuitBreaker::canExecute() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const_cast<CircuitBreaker*>(this)->checkStateTransition();
    return state_ != CircuitState::OPEN;
}

// CircuitBreakerFactory implementation
std::shared_ptr<CircuitBreaker> CircuitBreakerFactory::create(
    const std::string& name,
    size_t failure_threshold,
    std::chrono::milliseconds failure_window,
    std::chrono::milliseconds recovery_timeout) {
    
    CircuitBreakerConfig config;
    config.name = name;
    config.failure_threshold = failure_threshold;
    config.failure_window = failure_window;
    config.recovery_timeout = recovery_timeout;
    
    return std::make_shared<CircuitBreaker>(config);
}

std::shared_ptr<CircuitBreaker> CircuitBreakerFactory::getOrCreate(
    const std::string& name,
    const CircuitBreakerConfig& config) {
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = breakers_.find(name);
    if (it != breakers_.end()) {
        return it->second;
    }
    
    auto breaker = std::make_shared<CircuitBreaker>(config);
    breakers_[name] = breaker;
    return breaker;
}

} // namespace resilience
} // namespace speedtest