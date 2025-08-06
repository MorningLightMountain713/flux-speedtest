// Comprehensive Unit Tests for Retry Policy
#include "../../include/error-handling/retry-policy.h"
#include "../../include/test-framework.h"
#include <stdexcept>
#include <atomic>
#include <chrono>

using namespace speedtest::resilience;
using namespace speedtest::test;

class RetryPolicyTest : public TestFixture {
public:
    void SetUp() override {
        // Create retry policy with test-friendly settings
        RetryConfig config;
        config.max_attempts = 3;
        config.initial_delay = std::chrono::milliseconds(10);
        config.max_delay = std::chrono::milliseconds(100);
        config.backoff_multiplier = 2.0;
        config.jitter_factor = 0.1;
        config.exponential_backoff = true;
        config.use_jitter = false;  // Disable jitter for predictable tests
        
        policy = std::make_shared<RetryPolicy>(config);
    }
    
    void TearDown() override {
        policy.reset();
    }
    
protected:
    std::shared_ptr<RetryPolicy> policy;
};

// Test successful execution on first attempt
TEST_F(RetryPolicyTest, SuccessOnFirstAttempt) {
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        return 42;
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.value, 42);
    ASSERT_EQ(result.attempts_made, 1);
    ASSERT_EQ(counter, 1);
    ASSERT_TRUE(result.all_errors.empty());
}

// Test retry on failure then success
TEST_F(RetryPolicyTest, RetryOnFailureThenSuccess) {
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        if (counter < 3) {
            throw std::runtime_error("Connection timeout");
        }
        return 100;
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(result.value, 100);
    ASSERT_EQ(result.attempts_made, 3);
    ASSERT_EQ(counter, 3);
    ASSERT_EQ(result.all_errors.size(), 2);  // 2 failures before success
}

// Test exhausted retries
TEST_F(RetryPolicyTest, ExhaustedRetries) {
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        throw std::runtime_error("Connection refused");
        return 0;
    });
    
    ASSERT_FALSE(result.success);
    ASSERT_EQ(result.attempts_made, 3);  // max_attempts = 3
    ASSERT_EQ(counter, 3);
    ASSERT_EQ(result.all_errors.size(), 3);
    ASSERT_EQ(result.last_error.code, ErrorCode::CONNECTION_REFUSED);
}

// Test non-retriable error
TEST_F(RetryPolicyTest, NonRetriableError) {
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        throw std::runtime_error("Invalid message format");
        return 0;
    });
    
    ASSERT_FALSE(result.success);
    ASSERT_EQ(result.attempts_made, 1);  // Should not retry protocol errors
    ASSERT_EQ(counter, 1);
    ASSERT_EQ(result.all_errors.size(), 1);
}

// Test void function execution
TEST_F(RetryPolicyTest, VoidFunctionExecution) {
    int counter = 0;
    std::string error_message;
    
    bool success = policy->executeVoid([&counter]() {
        counter++;
        if (counter < 2) {
            throw std::runtime_error("Temporary error");
        }
    }, error_message);
    
    ASSERT_TRUE(success);
    ASSERT_EQ(counter, 2);
    ASSERT_TRUE(error_message.empty());
}

// Test custom retry logic
TEST_F(RetryPolicyTest, CustomRetryLogic) {
    int counter = 0;
    
    auto result = policy->execute(
        [&counter]() {
            counter++;
            if (counter == 1) {
                throw std::runtime_error("Retry this");
            } else {
                throw std::runtime_error("Don't retry this");
            }
            return 0;
        },
        [](const std::exception& e) {
            std::string msg = e.what();
            return msg.find("Retry this") != std::string::npos;
        }
    );
    
    ASSERT_FALSE(result.success);
    ASSERT_EQ(result.attempts_made, 2);  // First attempt + 1 retry
    ASSERT_EQ(counter, 2);
}

// Test exponential backoff timing
TEST_F(RetryPolicyTest, ExponentialBackoffTiming) {
    auto start = std::chrono::steady_clock::now();
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        if (counter < 3) {
            throw std::runtime_error("Network error");
        }
        return 0;
    });
    
    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(counter, 3);
    
    // Expected delays: 10ms (first retry) + 20ms (second retry) = 30ms minimum
    ASSERT_GE(duration.count(), 30);
    ASSERT_LT(duration.count(), 100);  // Should be well under max delay
}

// Test linear backoff
TEST_F(RetryPolicyTest, LinearBackoff) {
    RetryConfig config;
    config.max_attempts = 3;
    config.initial_delay = std::chrono::milliseconds(10);
    config.exponential_backoff = false;  // Use linear backoff
    config.use_jitter = false;
    
    auto linear_policy = std::make_shared<RetryPolicy>(config);
    
    auto start = std::chrono::steady_clock::now();
    int counter = 0;
    
    auto result = linear_policy->execute([&counter]() {
        counter++;
        if (counter < 3) {
            throw std::runtime_error("Network error");
        }
        return 0;
    });
    
    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(counter, 3);
    
    // Expected delays: 10ms + 20ms = 30ms minimum (linear increase)
    ASSERT_GE(duration.count(), 30);
}

// Test retry statistics
TEST_F(RetryPolicyTest, RetryStatistics) {
    // Reset stats
    policy->resetStats();
    
    // Execute some operations
    for (int i = 0; i < 5; i++) {
        int attempt_num = i;
        policy->execute([attempt_num]() {
            if (attempt_num % 2 == 0) {
                return 1;  // Success on even numbers
            } else {
                throw std::runtime_error("Error");
            }
        });
    }
    
    auto stats = policy->getStats();
    
    ASSERT_EQ(stats.total_attempts, 9);  // 3 successes + 6 failed attempts (2*3)
    ASSERT_EQ(stats.successful_attempts, 3);
    ASSERT_EQ(stats.failed_attempts, 2);
    ASSERT_EQ(stats.exhausted_retries, 2);
    ASSERT_NEAR(stats.success_rate, 0.333, 0.01);
}

// Test different backoff strategies
TEST_F(RetryPolicyTest, DifferentBackoffStrategies) {
    // Test fixed delay
    auto fixed_delay = std::make_shared<FixedDelay>(std::chrono::milliseconds(15));
    policy->setBackoffStrategy(fixed_delay);
    
    auto start = std::chrono::steady_clock::now();
    int counter = 0;
    
    auto result = policy->execute([&counter]() {
        counter++;
        if (counter < 3) {
            throw std::runtime_error("Network error");
        }
        return 0;
    });
    
    auto end = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(counter, 3);
    
    // Expected delays: 15ms + 15ms = 30ms (fixed delay)
    ASSERT_GE(duration.count(), 30);
    ASSERT_LT(duration.count(), 50);
}

// Test factory methods
TEST_F(RetryPolicyTest, FactoryMethods) {
    auto default_policy = RetryPolicyFactory::createDefault();
    ASSERT_NE(default_policy, nullptr);
    ASSERT_EQ(default_policy->getConfig().max_attempts, 3);
    
    auto aggressive_policy = RetryPolicyFactory::createAggressive();
    ASSERT_NE(aggressive_policy, nullptr);
    ASSERT_EQ(aggressive_policy->getConfig().max_attempts, 5);
    
    auto conservative_policy = RetryPolicyFactory::createConservative();
    ASSERT_NE(conservative_policy, nullptr);
    ASSERT_EQ(conservative_policy->getConfig().max_attempts, 2);
    
    auto no_retry_policy = RetryPolicyFactory::createNoRetry();
    ASSERT_NE(no_retry_policy, nullptr);
    ASSERT_EQ(no_retry_policy->getConfig().max_attempts, 1);
}

// Test getOrCreate factory method
TEST_F(RetryPolicyTest, GetOrCreateFactory) {
    RetryConfig config;
    config.name = "test-policy";
    
    auto policy1 = RetryPolicyFactory::getOrCreate("test-policy", config);
    auto policy2 = RetryPolicyFactory::getOrCreate("test-policy", config);
    
    ASSERT_EQ(policy1, policy2);  // Should return same instance
}

// Test should retry logic
TEST_F(RetryPolicyTest, ShouldRetryLogic) {
    // Network errors should be retried
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::CONNECTION_REFUSED));
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::CONNECTION_TIMEOUT));
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::NETWORK_UNREACHABLE));
    
    // Protocol errors should not be retried
    ASSERT_FALSE(policy->shouldRetry(ErrorCode::INVALID_MESSAGE_FORMAT));
    ASSERT_FALSE(policy->shouldRetry(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION));
    
    // Some resource errors should be retried
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::TOO_MANY_CONNECTIONS));
    ASSERT_FALSE(policy->shouldRetry(ErrorCode::OUT_OF_MEMORY));
    
    // User abort should not be retried
    ASSERT_FALSE(policy->shouldRetry(ErrorCode::TEST_ABORTED_BY_USER));
}

// Test jitter
TEST_F(RetryPolicyTest, JitterTest) {
    RetryConfig config;
    config.max_attempts = 5;
    config.initial_delay = std::chrono::milliseconds(100);
    config.jitter_factor = 0.5;  // ±50% jitter
    config.use_jitter = true;
    
    auto jitter_policy = std::make_shared<RetryPolicy>(config);
    
    // Run multiple times to test jitter variation
    std::vector<int64_t> durations;
    
    for (int i = 0; i < 5; i++) {
        auto start = std::chrono::steady_clock::now();
        int counter = 0;
        
        jitter_policy->execute([&counter]() {
            counter++;
            if (counter < 2) {
                throw std::runtime_error("Network error");
            }
            return 0;
        });
        
        auto end = std::chrono::steady_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start);
        durations.push_back(duration.count());
    }
    
    // Check that durations vary due to jitter
    bool has_variation = false;
    for (size_t i = 1; i < durations.size(); i++) {
        if (durations[i] != durations[0]) {
            has_variation = true;
            break;
        }
    }
    
    ASSERT_TRUE(has_variation);  // Jitter should cause timing variations
}

// Test concurrent execution
TEST_F(RetryPolicyTest, ConcurrentExecution) {
    std::atomic<int> total_executions(0);
    std::atomic<int> successful_executions(0);
    
    std::vector<std::thread> threads;
    
    for (int i = 0; i < 10; i++) {
        threads.emplace_back([this, &total_executions, &successful_executions, i]() {
            auto result = policy->execute([&total_executions, i]() {
                total_executions++;
                if (i % 3 == 0) {
                    throw std::runtime_error("Simulated error");
                }
                return i;
            });
            
            if (result.success) {
                successful_executions++;
            }
        });
    }
    
    for (auto& thread : threads) {
        thread.join();
    }
    
    // Verify executions
    ASSERT_GT(total_executions, 10);  // Some threads will retry
    ASSERT_GT(successful_executions, 0);
    ASSERT_LT(successful_executions, 10);  // Some should fail (i % 3 == 0)
}

// Run all tests
int main(int argc, char** argv) {
    TestRunner runner;
    runner.addTest(new RetryPolicyTest());
    return runner.run() ? 0 : 1;
}