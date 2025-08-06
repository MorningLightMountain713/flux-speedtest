// Retry Policy with Exponential Backoff Implementation
// Provides intelligent retry strategies with jitter to prevent thundering herd

#ifndef RETRY_POLICY_H
#define RETRY_POLICY_H

#include <chrono>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <atomic>
#include <optional>
#include "error-classifier.h"

namespace speedtest {
namespace resilience {

// Retry policy configuration
struct RetryConfig {
    // Basic retry parameters
    size_t max_attempts = 3;
    std::chrono::milliseconds initial_delay = std::chrono::milliseconds(100);
    std::chrono::milliseconds max_delay = std::chrono::milliseconds(30000);
    double backoff_multiplier = 2.0;
    double jitter_factor = 0.25;  // ±25% randomization
    
    // Advanced options
    bool exponential_backoff = true;
    bool use_jitter = true;
    
    // Retry conditions
    bool retry_on_timeout = true;
    bool retry_on_network_error = true;
    bool retry_on_server_error = false;
    
    // Circuit breaker integration
    bool honor_circuit_breaker = true;
    
    // Policy name for logging
    std::string name = "default";
};

// Retry statistics
struct RetryStats {
    size_t total_attempts = 0;
    size_t successful_attempts = 0;
    size_t failed_attempts = 0;
    size_t exhausted_retries = 0;
    std::chrono::milliseconds total_retry_time = std::chrono::milliseconds(0);
    double success_rate = 0.0;
};

// Retry result
template<typename T>
struct RetryResult {
    bool success = false;
    T value;  // Result value if successful
    size_t attempts_made = 0;
    std::chrono::milliseconds total_time = std::chrono::milliseconds(0);
    ClassifiedError last_error;
    std::vector<ClassifiedError> all_errors;
};

// Backoff strategy interface
class BackoffStrategy {
public:
    virtual ~BackoffStrategy() = default;
    virtual std::chrono::milliseconds calculateDelay(size_t attempt) = 0;
    virtual void reset() = 0;
};

// Exponential backoff strategy
class ExponentialBackoff : public BackoffStrategy {
public:
    ExponentialBackoff(const RetryConfig& config);
    
    std::chrono::milliseconds calculateDelay(size_t attempt) override;
    void reset() override;
    
private:
    RetryConfig config_;
    std::mt19937 rng_;
    std::uniform_real_distribution<double> jitter_dist_;
};

// Linear backoff strategy
class LinearBackoff : public BackoffStrategy {
public:
    LinearBackoff(const RetryConfig& config);
    
    std::chrono::milliseconds calculateDelay(size_t attempt) override;
    void reset() override;
    
private:
    RetryConfig config_;
    std::mt19937 rng_;
    std::uniform_real_distribution<double> jitter_dist_;
};

// Fixed delay strategy
class FixedDelay : public BackoffStrategy {
public:
    FixedDelay(std::chrono::milliseconds delay);
    
    std::chrono::milliseconds calculateDelay(size_t attempt) override;
    void reset() override;
    
private:
    std::chrono::milliseconds delay_;
};

// Main Retry Policy class
class RetryPolicy {
public:
    using Clock = std::chrono::steady_clock;
    using TimePoint = Clock::time_point;
    
    explicit RetryPolicy(const RetryConfig& config = RetryConfig());
    ~RetryPolicy() = default;
    
    // Execute with retry - synchronous version
    template<typename Func>
    RetryResult<typename std::result_of<Func()>::type> execute(Func&& func);
    
    // Execute with retry and custom error classifier
    template<typename Func>
    RetryResult<typename std::result_of<Func()>::type> execute(
        Func&& func,
        std::function<bool(const std::exception&)> should_retry);
    
    // Execute void function with retry
    template<typename Func>
    typename std::enable_if<std::is_void<typename std::result_of<Func()>::type>::value, bool>::type
    executeVoid(Func&& func, std::string& error_message);
    
    // Check if error should be retried
    bool shouldRetry(const ClassifiedError& error) const;
    bool shouldRetry(ErrorCode code) const;
    
    // Get retry statistics
    RetryStats getStats() const;
    void resetStats();
    
    // Set custom backoff strategy
    void setBackoffStrategy(std::shared_ptr<BackoffStrategy> strategy);
    
    // Configuration
    void setConfig(const RetryConfig& config);
    RetryConfig getConfig() const;
    
private:
    RetryConfig config_;
    std::shared_ptr<BackoffStrategy> backoff_strategy_;
    std::shared_ptr<ErrorClassifier> error_classifier_;
    
    // Statistics
    std::atomic<size_t> total_attempts_;
    std::atomic<size_t> successful_attempts_;
    std::atomic<size_t> failed_attempts_;
    std::atomic<size_t> exhausted_retries_;
    std::atomic<int64_t> total_retry_time_ms_;
    
    // Helper methods
    void wait(std::chrono::milliseconds delay);
    bool isRetriableError(const std::exception& e) const;
    void updateStats(bool success, size_t attempts, std::chrono::milliseconds duration);
};

// Template implementations
template<typename Func>
RetryResult<typename std::result_of<Func()>::type> RetryPolicy::execute(Func&& func) {
    using ReturnType = typename std::result_of<Func()>::type;
    RetryResult<ReturnType> result;
    
    auto start_time = Clock::now();
    
    for (size_t attempt = 0; attempt < config_.max_attempts; ++attempt) {
        try {
            total_attempts_++;
            result.value = func();
            result.success = true;
            result.attempts_made = attempt + 1;
            
            auto end_time = Clock::now();
            result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
            
            successful_attempts_++;
            updateStats(true, result.attempts_made, result.total_time);
            
            return result;
        } catch (const std::exception& e) {
            auto error = error_classifier_->classify(e);
            result.all_errors.push_back(error);
            result.last_error = error;
            
            // Check if we should retry
            if (!shouldRetry(error) || attempt == config_.max_attempts - 1) {
                result.attempts_made = attempt + 1;
                auto end_time = Clock::now();
                result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
                
                if (attempt == config_.max_attempts - 1) {
                    exhausted_retries_++;
                }
                failed_attempts_++;
                updateStats(false, result.attempts_made, result.total_time);
                
                return result;
            }
            
            // Calculate and wait for backoff delay
            auto delay = backoff_strategy_->calculateDelay(attempt);
            wait(delay);
        }
    }
    
    result.attempts_made = config_.max_attempts;
    auto end_time = Clock::now();
    result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    
    exhausted_retries_++;
    failed_attempts_++;
    updateStats(false, result.attempts_made, result.total_time);
    
    return result;
}

template<typename Func>
RetryResult<typename std::result_of<Func()>::type> RetryPolicy::execute(
    Func&& func,
    std::function<bool(const std::exception&)> should_retry) {
    
    using ReturnType = typename std::result_of<Func()>::type;
    RetryResult<ReturnType> result;
    
    auto start_time = Clock::now();
    
    for (size_t attempt = 0; attempt < config_.max_attempts; ++attempt) {
        try {
            total_attempts_++;
            result.value = func();
            result.success = true;
            result.attempts_made = attempt + 1;
            
            auto end_time = Clock::now();
            result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
            
            successful_attempts_++;
            updateStats(true, result.attempts_made, result.total_time);
            
            return result;
        } catch (const std::exception& e) {
            auto error = error_classifier_->classify(e);
            result.all_errors.push_back(error);
            result.last_error = error;
            
            // Use custom retry logic
            if (!should_retry(e) || attempt == config_.max_attempts - 1) {
                result.attempts_made = attempt + 1;
                auto end_time = Clock::now();
                result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
                
                if (attempt == config_.max_attempts - 1) {
                    exhausted_retries_++;
                }
                failed_attempts_++;
                updateStats(false, result.attempts_made, result.total_time);
                
                return result;
            }
            
            // Calculate and wait for backoff delay
            auto delay = backoff_strategy_->calculateDelay(attempt);
            wait(delay);
        }
    }
    
    result.attempts_made = config_.max_attempts;
    auto end_time = Clock::now();
    result.total_time = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    
    exhausted_retries_++;
    failed_attempts_++;
    updateStats(false, result.attempts_made, result.total_time);
    
    return result;
}

template<typename Func>
typename std::enable_if<std::is_void<typename std::result_of<Func()>::type>::value, bool>::type
RetryPolicy::executeVoid(Func&& func, std::string& error_message) {
    auto result = execute([&func]() -> int {
        func();
        return 0;
    });
    
    if (!result.success) {
        error_message = result.last_error.message;
    }
    
    return result.success;
}

// Retry policy factory
class RetryPolicyFactory {
public:
    // Create policies with common configurations
    static std::shared_ptr<RetryPolicy> createDefault();
    static std::shared_ptr<RetryPolicy> createAggressive();  // More retries, longer delays
    static std::shared_ptr<RetryPolicy> createConservative();  // Fewer retries, shorter delays
    static std::shared_ptr<RetryPolicy> createNoRetry();  // Single attempt only
    
    // Create custom policy
    static std::shared_ptr<RetryPolicy> create(const RetryConfig& config);
    
    // Get or create named policy
    static std::shared_ptr<RetryPolicy> getOrCreate(const std::string& name, const RetryConfig& config);
    
private:
    static std::map<std::string, std::shared_ptr<RetryPolicy>> policies_;
    static std::mutex mutex_;
};

} // namespace resilience
} // namespace speedtest

#endif // RETRY_POLICY_H