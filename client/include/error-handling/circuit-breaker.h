// Circuit Breaker Pattern Implementation for Production Resilience
// Prevents cascading failures by monitoring error rates and temporarily blocking calls

#ifndef CIRCUIT_BREAKER_H
#define CIRCUIT_BREAKER_H

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace speedtest {
namespace resilience {

// Circuit breaker states following the standard pattern
enum class CircuitState {
    CLOSED,     // Normal operation, requests pass through
    OPEN,       // Circuit tripped, requests fail immediately
    HALF_OPEN   // Testing if service has recovered
};

// Configuration for circuit breaker behavior
struct CircuitBreakerConfig {
    // Failure threshold to trip the circuit
    size_t failure_threshold = 5;
    
    // Time window for counting failures
    std::chrono::milliseconds failure_window = std::chrono::milliseconds(30000);
    
    // Success threshold in half-open state to close circuit
    size_t success_threshold = 3;
    
    // Timeout before transitioning from open to half-open
    std::chrono::milliseconds recovery_timeout = std::chrono::milliseconds(60000);
    
    // Name for logging and identification
    std::string name = "default";
};

// Statistics for monitoring circuit breaker health
struct CircuitBreakerStats {
    size_t total_calls = 0;
    size_t successful_calls = 0;
    size_t failed_calls = 0;
    size_t rejected_calls = 0;
    CircuitState current_state = CircuitState::CLOSED;
    std::chrono::steady_clock::time_point last_state_change;
    double failure_rate = 0.0;
};

// Main Circuit Breaker implementation
class CircuitBreaker {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    using Duration = Clock::duration;
    
    explicit CircuitBreaker(const CircuitBreakerConfig& config);
    ~CircuitBreaker() = default;
    
    // Execute a function through the circuit breaker
    template<typename Func>
    bool execute(Func&& func, std::string& error_message);
    
    // Manually trip the circuit (for testing or emergency)
    void trip();
    
    // Manually reset the circuit (for testing or recovery)
    void reset();
    
    // Get current state
    CircuitState getState() const;
    
    // Get statistics
    CircuitBreakerStats getStats() const;
    
    // Check if circuit allows requests
    bool canExecute() const;
    
private:
    // State management
    void recordSuccess();
    void recordFailure();
    void transitionToOpen();
    void transitionToHalfOpen();
    void transitionToClosed();
    bool shouldTransitionToOpen() const;
    bool shouldTransitionToClosed() const;
    void checkStateTransition();
    void cleanupOldFailures();
    
    // Configuration
    CircuitBreakerConfig config_;
    
    // State tracking
    mutable std::mutex mutex_;
    std::atomic<CircuitState> state_;
    
    // Failure tracking
    std::vector<TimePoint> failure_timestamps_;
    size_t consecutive_successes_;
    TimePoint last_failure_time_;
    TimePoint circuit_open_time_;
    
    // Statistics
    std::atomic<size_t> total_calls_;
    std::atomic<size_t> successful_calls_;
    std::atomic<size_t> failed_calls_;
    std::atomic<size_t> rejected_calls_;
};

// Template implementation
template<typename Func>
bool CircuitBreaker::execute(Func&& func, std::string& error_message) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    total_calls_++;
    checkStateTransition();
    
    // Check if we can execute
    if (state_ == CircuitState::OPEN) {
        rejected_calls_++;
        error_message = "Circuit breaker is OPEN - service is unavailable";
        return false;
    }
    
    try {
        // Execute the function
        func();
        recordSuccess();
        return true;
    } catch (const std::exception& e) {
        recordFailure();
        error_message = std::string("Execution failed: ") + e.what();
        return false;
    } catch (...) {
        recordFailure();
        error_message = "Execution failed: Unknown error";
        return false;
    }
}

// Factory for creating circuit breakers
class CircuitBreakerFactory {
public:
    static std::shared_ptr<CircuitBreaker> create(const std::string& name,
                                                   size_t failure_threshold = 5,
                                                   std::chrono::milliseconds failure_window = std::chrono::milliseconds(30000),
                                                   std::chrono::milliseconds recovery_timeout = std::chrono::milliseconds(60000));
    
    static std::shared_ptr<CircuitBreaker> getOrCreate(const std::string& name,
                                                        const CircuitBreakerConfig& config);
    
private:
    static std::mutex mutex_;
    static std::map<std::string, std::shared_ptr<CircuitBreaker>> breakers_;
};

} // namespace resilience
} // namespace speedtest

#endif // CIRCUIT_BREAKER_H