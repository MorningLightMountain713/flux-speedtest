// Comprehensive Unit Tests for Retry Policy - REWRITTEN FOR CURRENT API
#include "error-handling/retry-policy.h"
#include "test-framework.h"
#include <stdexcept>
#include <atomic>
#include <chrono>
#include <memory>

using namespace speedtest::resilience;
using namespace speedtest::test;

// Helper function to create test retry policy
std::shared_ptr<RetryPolicy> createTestPolicy() {
    RetryConfig config;
    config.max_attempts = 3;
    config.initial_delay = std::chrono::milliseconds(10);
    config.max_delay = std::chrono::milliseconds(100);
    config.backoff_multiplier = 2.0;
    config.jitter_factor = 0.1;
    config.exponential_backoff = true;
    config.use_jitter = false;  // Disable jitter for predictable tests
    
    return std::make_shared<RetryPolicy>(config);
}

// Test basic retry functionality
TEST(BasicRetryFunctionality) {
    auto policy = createTestPolicy();
    std::atomic<int> attempt_count(0);
    
    auto result = policy->execute([&attempt_count]() -> std::string {
        attempt_count++;
        if (attempt_count < 3) {
            throw std::runtime_error("Test failure");
        }
        return "success";
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(attempt_count.load(), 3);
    ASSERT_STREQ(result.value.c_str(), "success");
    ASSERT_EQ(result.attempts_made, 3);
}

// Test maximum attempts limit
TEST(MaximumAttemptsLimit) {
    auto policy = createTestPolicy();
    std::atomic<int> attempt_count(0);
    
    auto result = policy->execute([&attempt_count]() -> std::string {
        attempt_count++;
        throw std::runtime_error("Always fail");
    });
    
    ASSERT_FALSE(result.success);
    ASSERT_EQ(attempt_count.load(), 3);  // Should try 3 times (max_attempts)
    ASSERT_EQ(result.attempts_made, 3);
    ASSERT_FALSE(result.last_error.message.empty());
}

// Test exponential backoff timing
TEST(ExponentialBackoffTiming) {
    auto policy = createTestPolicy();
    std::vector<std::chrono::steady_clock::time_point> attempt_times;
    
    auto result = policy->execute([&attempt_times]() -> std::string {
        attempt_times.push_back(std::chrono::steady_clock::now());
        if (attempt_times.size() < 3) {
            throw std::runtime_error("Test failure");
        }
        return "success";
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(attempt_times.size(), 3);
    
    // Check delays between attempts (approximately exponential)
    if (attempt_times.size() >= 2) {
        auto delay1 = std::chrono::duration_cast<std::chrono::milliseconds>(
            attempt_times[1] - attempt_times[0]).count();
        ASSERT_GE(delay1, 8);  // Should be around 10ms (with some tolerance)
        ASSERT_LE(delay1, 20);
    }
    
    if (attempt_times.size() >= 3) {
        auto delay2 = std::chrono::duration_cast<std::chrono::milliseconds>(
            attempt_times[2] - attempt_times[1]).count();
        ASSERT_GE(delay2, 18); // Should be around 20ms (2x backoff)
        ASSERT_LE(delay2, 30);
    }
}

// Test configuration parameters
TEST(ConfigurationParameters) {
    RetryConfig config;
    config.max_attempts = 5;
    config.initial_delay = std::chrono::milliseconds(50);
    config.max_delay = std::chrono::milliseconds(500);
    config.backoff_multiplier = 3.0;
    config.use_jitter = false;
    
    auto policy = std::make_shared<RetryPolicy>(config);
    std::atomic<int> attempt_count(0);
    
    auto result = policy->execute([&attempt_count]() -> std::string {
        attempt_count++;
        if (attempt_count < 4) {
            throw std::runtime_error("Test failure");
        }
        return "success";
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(attempt_count.load(), 4);
    ASSERT_EQ(result.attempts_made, 4);
}

// Test immediate success (no retry needed)
TEST(ImmediateSuccess) {
    auto policy = createTestPolicy();
    std::atomic<int> attempt_count(0);
    
    auto result = policy->execute([&attempt_count]() -> std::string {
        attempt_count++;
        return "immediate_success";
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(attempt_count.load(), 1);
    ASSERT_EQ(result.attempts_made, 1);
    ASSERT_STREQ(result.value.c_str(), "immediate_success");
    ASSERT_TRUE(result.last_error.message.empty() || result.all_errors.empty());
}

// Test void return type (executeVoid)
TEST(VoidReturnType) {
    auto policy = createTestPolicy();
    std::atomic<int> attempt_count(0);
    std::atomic<bool> operation_completed(false);
    std::string error_message;
    
    bool result = policy->executeVoid([&attempt_count, &operation_completed]() {
        attempt_count++;
        if (attempt_count < 2) {
            throw std::runtime_error("Test failure");
        }
        operation_completed = true;
    }, error_message);
    
    ASSERT_TRUE(result);
    ASSERT_EQ(attempt_count.load(), 2);
    ASSERT_TRUE(operation_completed.load());
}

// Test retry statistics
TEST(RetryStatistics) {
    auto policy = createTestPolicy();
    
    // Execute some successful operations
    policy->execute([]() { return "success1"; });
    policy->execute([]() { return "success2"; });
    
    // Execute some failing operations
    policy->execute([]() -> std::string {
        throw std::runtime_error("Always fail");
    });
    
    auto stats = policy->getStats();
    ASSERT_GT(stats.total_attempts, 0);
    ASSERT_GT(stats.successful_attempts, 0);
    ASSERT_GT(stats.failed_attempts, 0);
}

// Test shouldRetry functionality
TEST(ShouldRetryFunctionality) {
    auto policy = createTestPolicy();
    
    // Test with different error codes
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::CONNECTION_TIMEOUT));
    ASSERT_TRUE(policy->shouldRetry(ErrorCode::NETWORK_UNREACHABLE));
    
    // Create a classified error
    ClassifiedError error;
    error.code = ErrorCode::CONNECTION_TIMEOUT;
    error.message = "Connection timed out";
    error.severity = ErrorSeverity::ERROR;
    
    ASSERT_TRUE(policy->shouldRetry(error));
}

// Test custom retry conditions
TEST(CustomRetryConditions) {
    auto policy = createTestPolicy();
    std::atomic<int> attempt_count(0);
    
    // Use custom should_retry function
    auto result = policy->execute(
        [&attempt_count]() -> std::string {
            attempt_count++;
            if (attempt_count == 1) {
                throw std::runtime_error("Network error");  // Should retry
            } else if (attempt_count == 2) {
                throw std::invalid_argument("Invalid input");  // Should not retry
            }
            return "success";
        },
        [](const std::exception& e) {
            std::string msg = e.what();
            return msg.find("Network") != std::string::npos;  // Only retry network errors
        }
    );
    
    ASSERT_FALSE(result.success);
    ASSERT_EQ(attempt_count.load(), 2);  // Should stop after invalid_argument
    ASSERT_EQ(result.attempts_made, 2);
}

// Test backoff strategy
TEST(BackoffStrategy) {
    auto policy = createTestPolicy();
    
    // Set custom fixed delay strategy
    auto fixed_strategy = std::make_shared<FixedDelay>(std::chrono::milliseconds(25));
    policy->setBackoffStrategy(fixed_strategy);
    
    std::vector<std::chrono::steady_clock::time_point> attempt_times;
    
    auto result = policy->execute([&attempt_times]() -> std::string {
        attempt_times.push_back(std::chrono::steady_clock::now());
        if (attempt_times.size() < 3) {
            throw std::runtime_error("Test failure");
        }
        return "success";
    });
    
    ASSERT_TRUE(result.success);
    ASSERT_EQ(attempt_times.size(), 3);
    
    // Check that fixed delay was used (approximately)
    if (attempt_times.size() >= 2) {
        auto delay1 = std::chrono::duration_cast<std::chrono::milliseconds>(
            attempt_times[1] - attempt_times[0]).count();
        ASSERT_GE(delay1, 20);  // Should be around 25ms
        ASSERT_LE(delay1, 35);
    }
}

// Test configuration updates
TEST(ConfigurationUpdates) {
    auto policy = createTestPolicy();
    
    RetryConfig new_config;
    new_config.max_attempts = 5;
    new_config.initial_delay = std::chrono::milliseconds(200);
    new_config.name = "updated_policy";
    
    policy->setConfig(new_config);
    auto retrieved_config = policy->getConfig();
    
    ASSERT_EQ(retrieved_config.max_attempts, 5);
    ASSERT_EQ(retrieved_config.initial_delay.count(), 200);
    ASSERT_STREQ(retrieved_config.name.c_str(), "updated_policy");
}

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"BasicRetryFunctionality", test_BasicRetryFunctionality});
    speedtest::test::g_test_cases.push_back({"MaximumAttemptsLimit", test_MaximumAttemptsLimit});
    speedtest::test::g_test_cases.push_back({"ExponentialBackoffTiming", test_ExponentialBackoffTiming});
    speedtest::test::g_test_cases.push_back({"ConfigurationParameters", test_ConfigurationParameters});
    speedtest::test::g_test_cases.push_back({"ImmediateSuccess", test_ImmediateSuccess});
    speedtest::test::g_test_cases.push_back({"VoidReturnType", test_VoidReturnType});
    speedtest::test::g_test_cases.push_back({"RetryStatistics", test_RetryStatistics});
    speedtest::test::g_test_cases.push_back({"ShouldRetryFunctionality", test_ShouldRetryFunctionality});
    speedtest::test::g_test_cases.push_back({"CustomRetryConditions", test_CustomRetryConditions});
    speedtest::test::g_test_cases.push_back({"BackoffStrategy", test_BackoffStrategy});
    speedtest::test::g_test_cases.push_back({"ConfigurationUpdates", test_ConfigurationUpdates});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}