// Comprehensive Unit Tests for Circuit Breaker
#include "../../include/error-handling/circuit-breaker.h"
#include "../../include/test-framework.h"
#include <thread>
#include <stdexcept>

using namespace speedtest::resilience;
using namespace speedtest::test;

class CircuitBreakerTest : public TestFixture {
public:
    void SetUp() override {
        // Create a circuit breaker with test-friendly settings
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        config.failure_threshold = 3;  // Trip after 3 failures
        config.failure_window = std::chrono::milliseconds(1000);  // 1 second window
        config.success_threshold = 2;  // Need 2 successes to close from half-open
        config.recovery_timeout = std::chrono::milliseconds(500);  // 500ms recovery timeout
        
        breaker = std::make_shared<CircuitBreaker>(config);
    }
    
    void TearDown() override {
        breaker.reset();
    }
    
protected:
    std::shared_ptr<CircuitBreaker> breaker;
};

// Test initial state is CLOSED
TEST_F(CircuitBreakerTest, InitialStateIsClosed) {
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
    ASSERT_TRUE(breaker->canExecute());
}

// Test successful execution in CLOSED state
TEST_F(CircuitBreakerTest, SuccessfulExecutionInClosedState) {
    std::string error;
    int counter = 0;
    
    bool result = breaker->execute([&counter]() {
        counter++;
    }, error);
    
    ASSERT_TRUE(result);
    ASSERT_EQ(counter, 1);
    ASSERT_TRUE(error.empty());
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
}

// Test circuit opens after threshold failures
TEST_F(CircuitBreakerTest, CircuitOpensAfterThresholdFailures) {
    std::string error;
    
    // Cause 3 failures to trip the circuit
    for (int i = 0; i < 3; i++) {
        breaker->execute([]() {
            throw std::runtime_error("Test failure");
        }, error);
    }
    
    ASSERT_EQ(breaker->getState(), CircuitState::OPEN);
    ASSERT_FALSE(breaker->canExecute());
}

// Test requests are rejected when circuit is OPEN
TEST_F(CircuitBreakerTest, RequestsRejectedWhenOpen) {
    // Trip the circuit
    breaker->trip();
    ASSERT_EQ(breaker->getState(), CircuitState::OPEN);
    
    std::string error;
    int counter = 0;
    
    bool result = breaker->execute([&counter]() {
        counter++;
    }, error);
    
    ASSERT_FALSE(result);
    ASSERT_EQ(counter, 0);  // Function should not be executed
    ASSERT_FALSE(error.empty());
    ASSERT_TRUE(error.find("Circuit breaker is OPEN") != std::string::npos);
}

// Test transition from OPEN to HALF_OPEN after timeout
TEST_F(CircuitBreakerTest, TransitionToHalfOpenAfterTimeout) {
    // Trip the circuit
    breaker->trip();
    ASSERT_EQ(breaker->getState(), CircuitState::OPEN);
    
    // Wait for recovery timeout (500ms in test config)
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    
    // Check state transition on next canExecute call
    bool canExecute = breaker->canExecute();
    ASSERT_TRUE(canExecute);
    ASSERT_EQ(breaker->getState(), CircuitState::HALF_OPEN);
}

// Test successful recovery from HALF_OPEN to CLOSED
TEST_F(CircuitBreakerTest, SuccessfulRecoveryFromHalfOpen) {
    // Trip the circuit
    breaker->trip();
    
    // Wait for recovery timeout
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    
    std::string error;
    
    // Execute 2 successful calls (success_threshold = 2)
    for (int i = 0; i < 2; i++) {
        bool result = breaker->execute([]() {
            // Success
        }, error);
        ASSERT_TRUE(result);
    }
    
    // Circuit should now be CLOSED
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
}

// Test failure in HALF_OPEN reopens circuit
TEST_F(CircuitBreakerTest, FailureInHalfOpenReopensCircuit) {
    // Trip the circuit
    breaker->trip();
    
    // Wait for recovery timeout
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    
    std::string error;
    
    // First call succeeds
    breaker->execute([]() {
        // Success
    }, error);
    
    // Second call fails
    breaker->execute([]() {
        throw std::runtime_error("Test failure");
    }, error);
    
    // Circuit should be OPEN again
    ASSERT_EQ(breaker->getState(), CircuitState::OPEN);
}

// Test manual reset
TEST_F(CircuitBreakerTest, ManualReset) {
    // Trip the circuit
    breaker->trip();
    ASSERT_EQ(breaker->getState(), CircuitState::OPEN);
    
    // Manual reset
    breaker->reset();
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
    ASSERT_TRUE(breaker->canExecute());
}

// Test statistics tracking
TEST_F(CircuitBreakerTest, StatisticsTracking) {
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
    ASSERT_EQ(stats.current_state, CircuitState::OPEN);
    ASSERT_NEAR(stats.failure_rate, 0.667, 0.01);  // (3+1)/6
}

// Test failure window expiry
TEST_F(CircuitBreakerTest, FailureWindowExpiry) {
    std::string error;
    
    // 2 failures
    for (int i = 0; i < 2; i++) {
        breaker->execute([]() {
            throw std::runtime_error("Test failure");
        }, error);
    }
    
    // Circuit should still be CLOSED (threshold is 3)
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
    
    // Wait for failure window to expire (1 second)
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    
    // 2 more failures (old ones should be expired)
    for (int i = 0; i < 2; i++) {
        breaker->execute([]() {
            throw std::runtime_error("Test failure");
        }, error);
    }
    
    // Circuit should still be CLOSED (only 2 failures in window)
    ASSERT_EQ(breaker->getState(), CircuitState::CLOSED);
}

// Test CircuitBreakerFactory
TEST_F(CircuitBreakerTest, FactoryCreation) {
    auto breaker1 = CircuitBreakerFactory::create("test1", 5, 
        std::chrono::milliseconds(30000), std::chrono::milliseconds(60000));
    
    ASSERT_NE(breaker1, nullptr);
    ASSERT_EQ(breaker1->getState(), CircuitState::CLOSED);
    
    // Test getOrCreate
    CircuitBreakerConfig config;
    config.name = "test2";
    auto breaker2 = CircuitBreakerFactory::getOrCreate("test2", config);
    auto breaker3 = CircuitBreakerFactory::getOrCreate("test2", config);
    
    ASSERT_EQ(breaker2, breaker3);  // Should return same instance
}

// Test concurrent access
TEST_F(CircuitBreakerTest, ConcurrentAccess) {
    std::atomic<int> success_count(0);
    std::atomic<int> failure_count(0);
    
    std::vector<std::thread> threads;
    
    // Launch multiple threads executing through the circuit breaker
    for (int i = 0; i < 10; i++) {
        threads.emplace_back([this, &success_count, &failure_count, i]() {
            std::string error;
            for (int j = 0; j < 10; j++) {
                bool result = breaker->execute([i, j]() {
                    // Fail on even thread numbers
                    if (i % 2 == 0 && j < 5) {
                        throw std::runtime_error("Test failure");
                    }
                }, error);
                
                if (result) {
                    success_count++;
                } else {
                    failure_count++;
                }
                
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        });
    }
    
    // Wait for all threads to complete
    for (auto& thread : threads) {
        thread.join();
    }
    
    // Verify results
    auto stats = breaker->getStats();
    ASSERT_EQ(stats.total_calls, success_count + failure_count);
    ASSERT_GT(stats.total_calls, 0);
}

// Run all tests
int main(int argc, char** argv) {
    TestRunner runner;
    runner.addTest(new CircuitBreakerTest());
    return runner.run() ? 0 : 1;
}