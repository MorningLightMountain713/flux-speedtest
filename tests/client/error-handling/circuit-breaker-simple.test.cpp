// Simple Circuit Breaker Tests
#include "error-handling/circuit-breaker.h"
#include <iostream>
#include <cassert>
#include <stdexcept>

using namespace speedtest::resilience;

int main() {
    int tests_passed = 0;
    int tests_failed = 0;
    
    std::cout << "Running Circuit Breaker Tests...\n" << std::endl;
    
    try {
        // Test 1: Initial state is CLOSED
        std::cout << "[ RUN      ] InitialStateIsClosed" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        config.failure_threshold = 3;
        config.recovery_timeout = std::chrono::milliseconds(500);
        config.success_threshold = 2;
        
        CircuitBreaker breaker(config);
        assert(breaker.getState() == CircuitState::CLOSED);
        assert(breaker.canExecute() == true);
        std::cout << "[       OK ] InitialStateIsClosed" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] InitialStateIsClosed: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 2: Successful execution
        std::cout << "[ RUN      ] SuccessfulExecution" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        config.failure_threshold = 3;
        
        CircuitBreaker breaker(config);
        std::string error;
        int counter = 0;
        
        bool result = breaker.execute([&counter]() {
            counter++;
        }, error);
        
        assert(result == true);
        assert(counter == 1);
        assert(error.empty());
        assert(breaker.getState() == CircuitState::CLOSED);
        std::cout << "[       OK ] SuccessfulExecution" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] SuccessfulExecution: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 3: Circuit opens after failures
        std::cout << "[ RUN      ] CircuitOpensAfterFailures" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        config.failure_threshold = 3;
        
        CircuitBreaker breaker(config);
        std::string error;
        
        // Cause 3 failures to trip the circuit
        for (int i = 0; i < 3; i++) {
            breaker.execute([]() {
                throw std::runtime_error("Test failure");
            }, error);
        }
        
        assert(breaker.getState() == CircuitState::OPEN);
        assert(breaker.canExecute() == false);
        std::cout << "[       OK ] CircuitOpensAfterFailures" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] CircuitOpensAfterFailures: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 4: Rejected requests when open
        std::cout << "[ RUN      ] RequestsRejectedWhenOpen" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        
        CircuitBreaker breaker(config);
        breaker.trip(); // Manually trip circuit
        
        std::string error;
        int counter = 0;
        
        bool result = breaker.execute([&counter]() {
            counter++;
        }, error);
        
        assert(result == false);
        assert(counter == 0);
        assert(!error.empty());
        std::cout << "[       OK ] RequestsRejectedWhenOpen" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] RequestsRejectedWhenOpen: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 5: Manual reset
        std::cout << "[ RUN      ] ManualReset" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        
        CircuitBreaker breaker(config);
        breaker.trip(); // Trip circuit
        assert(breaker.getState() == CircuitState::OPEN);
        
        breaker.reset(); // Reset circuit
        assert(breaker.getState() == CircuitState::CLOSED);
        assert(breaker.canExecute() == true);
        std::cout << "[       OK ] ManualReset" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] ManualReset: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 6: Statistics tracking
        std::cout << "[ RUN      ] StatisticsTracking" << std::endl;
        CircuitBreakerConfig config;
        config.name = "test-breaker";
        config.failure_threshold = 3;
        
        CircuitBreaker breaker(config);
        std::string error;
        
        // 2 successful calls
        for (int i = 0; i < 2; i++) {
            breaker.execute([]() {}, error);
        }
        
        // 3 failed calls (will trip circuit)
        for (int i = 0; i < 3; i++) {
            breaker.execute([]() {
                throw std::runtime_error("Test failure");
            }, error);
        }
        
        // 1 rejected call (circuit is open)
        breaker.execute([]() {}, error);
        
        auto stats = breaker.getStats();
        assert(stats.total_calls == 6);
        assert(stats.successful_calls == 2);
        assert(stats.failed_calls == 3);
        assert(stats.rejected_calls == 1);
        assert(stats.current_state == CircuitState::OPEN);
        std::cout << "[       OK ] StatisticsTracking" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] StatisticsTracking: " << e.what() << std::endl;
        tests_failed++;
    }
    
    try {
        // Test 7: Factory creation
        std::cout << "[ RUN      ] FactoryCreation" << std::endl;
        auto breaker1 = CircuitBreakerFactory::create("test1", 5, 
            std::chrono::milliseconds(30000), std::chrono::milliseconds(60000));
        
        assert(breaker1 != nullptr);
        assert(breaker1->getState() == CircuitState::CLOSED);
        
        // Test getOrCreate  
        CircuitBreakerConfig config;
        config.name = "test2";
        auto breaker2 = CircuitBreakerFactory::getOrCreate("test2", config);
        auto breaker3 = CircuitBreakerFactory::getOrCreate("test2", config);
        
        assert(breaker2 == breaker3);  // Should return same instance
        std::cout << "[       OK ] FactoryCreation" << std::endl;
        tests_passed++;
        
    } catch (const std::exception& e) {
        std::cout << "[  FAILED  ] FactoryCreation: " << e.what() << std::endl;
        tests_failed++;
    }
    
    std::cout << std::endl;
    std::cout << "===========================================================" << std::endl;
    std::cout << "Circuit Breaker Test Results:" << std::endl;
    std::cout << "  Total:  " << (tests_passed + tests_failed) << std::endl;
    std::cout << "  Passed: " << tests_passed << std::endl;
    std::cout << "  Failed: " << tests_failed << std::endl;
    std::cout << "===========================================================" << std::endl;
    
    return tests_failed == 0 ? 0 : 1;
}