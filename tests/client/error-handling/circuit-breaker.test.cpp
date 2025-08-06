// Comprehensive Unit Tests for Circuit Breaker
#include "test-framework.h"
#include "error-handling/circuit-breaker.h"
#include <thread>
#include <stdexcept>
#include <memory>

using namespace speedtest::resilience;
using namespace speedtest::test;

// Helper function to create test circuit breaker
std::unique_ptr<CircuitBreaker> createTestBreaker() {
    CircuitBreakerConfig config;
    config.name = "test-breaker";
    config.failure_threshold = 3;  // Trip after 3 failures
    config.failure_window = std::chrono::milliseconds(1000);  // 1 second window
    config.success_threshold = 2;  // Need 2 successes to close from half-open
    config.recovery_timeout = std::chrono::milliseconds(500);  // 500ms recovery timeout
    
    return std::make_unique<CircuitBreaker>(config);
}

// Test initial state is CLOSED
TEST(InitialStateIsClosed) {
    auto breaker = createTestBreaker();
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::CLOSED));
    ASSERT_TRUE(breaker->canExecute());
}

// Test successful execution in CLOSED state
TEST(SuccessfulExecutionInClosedState) {
    auto breaker = createTestBreaker();
    std::string error;
    int counter = 0;
    
    bool result = breaker->execute([&counter]() {
        counter++;
    }, error);
    
    ASSERT_TRUE(result);
    ASSERT_EQ(counter, 1);
    ASSERT_TRUE(error.empty());
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::CLOSED));
}

// Test circuit opens after threshold failures
TEST(CircuitOpensAfterThresholdFailures) {
    auto breaker = createTestBreaker();
    std::string error;
    
    // Cause 3 failures to trip the circuit
    for (int i = 0; i < 3; i++) {
        breaker->execute([]() {
            throw std::runtime_error("Test failure");
        }, error);
    }
    
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::OPEN));
    ASSERT_FALSE(breaker->canExecute());
}

// Test requests are rejected when circuit is OPEN
TEST(RequestsRejectedWhenOpen) {
    auto breaker = createTestBreaker();
    
    // Trip the circuit
    breaker->trip();
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::OPEN));
    
    std::string error;
    int counter = 0;
    
    bool result = breaker->execute([&counter]() {
        counter++;
    }, error);
    
    ASSERT_FALSE(result);
    ASSERT_EQ(counter, 0);  // Function should not be executed
    ASSERT_FALSE(error.empty());
}

// Test manual reset
TEST(ManualReset) {
    auto breaker = createTestBreaker();
    
    // Trip the circuit
    breaker->trip();
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::OPEN));
    
    // Manual reset
    breaker->reset();
    ASSERT_EQ(static_cast<int>(breaker->getState()), static_cast<int>(CircuitState::CLOSED));
    ASSERT_TRUE(breaker->canExecute());
}

// Test statistics tracking
TEST(StatisticsTracking) {
    auto breaker = createTestBreaker();
    std::string error;
    
    // 2 successful calls
    for (int i = 0; i < 2; i++) {
        breaker->execute([]() {}, error);
    }
    
    // 3 failed calls (will trip circuit)
    for (int i = 0; i < 3; i++) {
        breaker->execute([]() {
            throw std::runtime_error("Test failure");
        }, error);
    }
    
    // 1 rejected call (circuit is open)
    breaker->execute([]() {}, error);
    
    auto stats = breaker->getStats();
    ASSERT_EQ(stats.total_calls, 6);
    ASSERT_EQ(stats.successful_calls, 2);
    ASSERT_EQ(stats.failed_calls, 3);
    ASSERT_EQ(stats.rejected_calls, 1);
    ASSERT_EQ(static_cast<int>(stats.current_state), static_cast<int>(CircuitState::OPEN));
}

// Test CircuitBreakerFactory
TEST(FactoryCreation) {
    auto breaker1 = CircuitBreakerFactory::create("test1", 5, 
        std::chrono::milliseconds(30000), std::chrono::milliseconds(60000));
    
    ASSERT_TRUE(breaker1 != nullptr);
    ASSERT_EQ(static_cast<int>(breaker1->getState()), static_cast<int>(CircuitState::CLOSED));
    
    // Test getOrCreate
    CircuitBreakerConfig config;
    config.name = "test2";
    auto breaker2 = CircuitBreakerFactory::getOrCreate("test2", config);
    auto breaker3 = CircuitBreakerFactory::getOrCreate("test2", config);
    
    ASSERT_EQ(breaker2, breaker3);  // Should return same instance
}

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"InitialStateIsClosed", test_InitialStateIsClosed});
    speedtest::test::g_test_cases.push_back({"SuccessfulExecutionInClosedState", test_SuccessfulExecutionInClosedState});
    speedtest::test::g_test_cases.push_back({"CircuitOpensAfterThresholdFailures", test_CircuitOpensAfterThresholdFailures});
    speedtest::test::g_test_cases.push_back({"RequestsRejectedWhenOpen", test_RequestsRejectedWhenOpen});
    speedtest::test::g_test_cases.push_back({"ManualReset", test_ManualReset});
    speedtest::test::g_test_cases.push_back({"StatisticsTracking", test_StatisticsTracking});
    speedtest::test::g_test_cases.push_back({"FactoryCreation", test_FactoryCreation});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}