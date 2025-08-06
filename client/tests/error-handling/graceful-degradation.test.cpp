// Comprehensive Unit Tests for Graceful Degradation
#include "../../include/error-handling/graceful-degradation.h"
#include "../../include/test-framework.h"
#include <thread>

using namespace speedtest::resilience;
using namespace speedtest::test;

class GracefulDegradationTest : public TestFixture {
public:
    void SetUp() override {
        // Create degradation manager with test-friendly settings
        DegradationConfig config;
        config.minimum_peer_ratio = 0.5;  // 50% minimum peers
        config.absolute_minimum_peers = 1;
        config.maximum_error_rate = 0.3;  // 30% error rate threshold
        config.maximum_latency = std::chrono::milliseconds(1000);
        
        manager = std::make_shared<DegradationManager>(config);
        
        // Set up health provider
        test_health_ = createHealthyState();
        manager->setHealthProvider([this]() { return test_health_; });
    }
    
    void TearDown() override {
        manager.reset();
    }
    
protected:
    std::shared_ptr<DegradationManager> manager;
    HealthMetrics test_health_;
    
    HealthMetrics createHealthyState() {
        HealthMetrics health;
        health.total_peers = 4;
        health.available_peers = 4;
        health.failed_peers = 0;
        health.average_latency_ms = 50.0;
        health.total_bandwidth_mbps = 1000.0;
        health.error_rate = 0.05;  // 5% error rate
        health.successful_operations = 95;
        health.failed_operations = 5;
        health.last_update = std::chrono::system_clock::now();
        return health;
    }
    
    HealthMetrics createDegradedState() {
        HealthMetrics health;
        health.total_peers = 4;
        health.available_peers = 1;  // Only 1 out of 4 peers available
        health.failed_peers = 3;
        health.average_latency_ms = 2000.0;  // High latency
        health.total_bandwidth_mbps = 100.0;
        health.error_rate = 0.7;  // 70% error rate
        health.successful_operations = 30;
        health.failed_operations = 70;
        health.last_update = std::chrono::system_clock::now();
        return health;
    }
    
    HealthMetrics createCriticalState() {
        HealthMetrics health;
        health.total_peers = 4;
        health.available_peers = 0;  // No peers available
        health.failed_peers = 4;
        health.average_latency_ms = 5000.0;
        health.total_bandwidth_mbps = 0.0;
        health.error_rate = 0.95;  // 95% error rate
        health.successful_operations = 5;
        health.failed_operations = 95;
        health.last_update = std::chrono::system_clock::now();
        return health;
    }
};

// Test healthy state evaluation
TEST_F(GracefulDegradationTest, HealthyStateEvaluation) {
    auto decision = manager->evaluate();
    
    ASSERT_EQ(decision.level, DegradationLevel::NONE);
    ASSERT_TRUE(decision.should_continue_test);
    ASSERT_TRUE(decision.rationale.find("normally") != std::string::npos);
    ASSERT_TRUE(decision.enabled_features.size() > 0);
    ASSERT_TRUE(decision.disabled_features.empty());
}

// Test moderate degradation
TEST_F(GracefulDegradationTest, ModerateDegradation) {
    // Set moderately degraded health
    test_health_.available_peers = 1;  // 25% of peers available
    test_health_.error_rate = 0.4;     // 40% error rate
    
    auto decision = manager->evaluate();
    
    ASSERT_EQ(decision.level, DegradationLevel::MODERATE);
    ASSERT_TRUE(decision.should_continue_test);
    ASSERT_FALSE(decision.disabled_features.empty());
    ASSERT_TRUE(decision.rationale.find("Moderate degradation") != std::string::npos);
}

// Test severe degradation
TEST_F(GracefulDegradationTest, SevereDegradation) {
    test_health_ = createDegradedState();
    
    auto decision = manager->evaluate();
    
    ASSERT_EQ(decision.level, DegradationLevel::SEVERE);
    ASSERT_TRUE(decision.should_continue_test);  // Still has 1 peer
    ASSERT_TRUE(decision.rationale.find("Severe degradation") != std::string::npos);
}

// Test critical degradation
TEST_F(GracefulDegradationTest, CriticalDegradation) {
    test_health_ = createCriticalState();
    
    auto decision = manager->evaluate();
    
    ASSERT_EQ(decision.level, DegradationLevel::CRITICAL);
    ASSERT_FALSE(decision.should_continue_test);  // No peers available
    ASSERT_TRUE(decision.rationale.find("Critical") != std::string::npos);
}

// Test forced degradation
TEST_F(GracefulDegradationTest, ForcedDegradation) {
    manager->forceDegradation(DegradationLevel::SEVERE, "Emergency maintenance");
    
    ASSERT_EQ(manager->getCurrentLevel(), DegradationLevel::SEVERE);
    
    auto decision = manager->getLastDecision();
    ASSERT_EQ(decision.level, DegradationLevel::SEVERE);
    ASSERT_TRUE(decision.rationale.find("Emergency maintenance") != std::string::npos);
}

// Test reset functionality
TEST_F(GracefulDegradationTest, ResetFunctionality) {
    // Force degradation first
    manager->forceDegradation(DegradationLevel::SEVERE);
    ASSERT_EQ(manager->getCurrentLevel(), DegradationLevel::SEVERE);
    
    // Reset to normal
    manager->reset();
    ASSERT_EQ(manager->getCurrentLevel(), DegradationLevel::NONE);
    
    auto decision = manager->getLastDecision();
    ASSERT_TRUE(decision.rationale.find("normal operation") != std::string::npos);
}

// Test peer count adjustments
TEST_F(GracefulDegradationTest, PeerCountAdjustments) {
    ASSERT_FALSE(manager->shouldReducePeerCount(4, 4));  // All peers available
    ASSERT_TRUE(manager->shouldReducePeerCount(4, 1));   // Only 25% available
    
    size_t adjusted = manager->getAdjustedPeerCount(4, 1);
    ASSERT_EQ(adjusted, 1);  // Should use what's available
}

// Test feature availability based on degradation level
TEST_F(GracefulDegradationTest, FeatureAvailability) {
    // Start healthy - all features enabled
    ASSERT_TRUE(manager->isJsonOutputEnabled());
    ASSERT_TRUE(manager->isDetailedMetricsEnabled());
    ASSERT_TRUE(manager->isPeerRankingEnabled());
    ASSERT_TRUE(manager->isConcurrentTestingEnabled());
    
    // Force severe degradation
    manager->forceDegradation(DegradationLevel::SEVERE);
    
    ASSERT_FALSE(manager->isJsonOutputEnabled());
    ASSERT_FALSE(manager->isDetailedMetricsEnabled());
    ASSERT_FALSE(manager->isPeerRankingEnabled());
    ASSERT_FALSE(manager->isConcurrentTestingEnabled());
}

// Test degradation handlers
TEST_F(GracefulDegradationTest, DegradationHandlers) {
    bool handler_called = false;
    DegradationDecision received_decision;
    
    manager->registerHandler(DegradationLevel::MODERATE, [&](const DegradationDecision& decision) {
        handler_called = true;
        received_decision = decision;
    });
    
    // Trigger moderate degradation
    test_health_.error_rate = 0.5;  // 50% error rate
    manager->evaluate();
    
    ASSERT_TRUE(handler_called);
    ASSERT_EQ(received_decision.level, DegradationLevel::MODERATE);
}

// Test TestConfigAdjuster
TEST_F(GracefulDegradationTest, TestConfigAdjuster) {
    auto adjuster = std::make_unique<TestConfigAdjuster>(manager);
    
    TestConfigAdjuster::TestParams original;
    original.peer_count = 4;
    original.test_duration = std::chrono::seconds(10);
    original.chunk_size_kb = 64;
    original.enable_json_output = true;
    
    // Test healthy state - no adjustments
    auto adjusted = adjuster->adjustParameters(original);
    ASSERT_EQ(adjusted.peer_count, original.peer_count);
    ASSERT_EQ(adjusted.test_duration, original.test_duration);
    ASSERT_TRUE(adjusted.enable_json_output);
    
    // Test severe degradation - significant adjustments
    manager->forceDegradation(DegradationLevel::SEVERE);
    adjusted = adjuster->adjustParameters(original);
    
    ASSERT_EQ(adjusted.peer_count, 1);
    ASSERT_LT(adjusted.test_duration, original.test_duration);
    ASSERT_LT(adjusted.chunk_size_kb, original.chunk_size_kb);
    ASSERT_FALSE(adjusted.enable_json_output);
}

// Test degradation messages
TEST_F(GracefulDegradationTest, DegradationMessages) {
    auto adjuster = std::make_unique<TestConfigAdjuster>(manager);
    
    // Healthy state - no message
    std::string message = adjuster->getDegradationMessage();
    ASSERT_TRUE(message.empty());
    
    // Moderate degradation
    manager->forceDegradation(DegradationLevel::MODERATE, "Test degradation");
    message = adjuster->getDegradationMessage();
    ASSERT_FALSE(message.empty());
    ASSERT_TRUE(message.find("degraded mode") != std::string::npos);
    
    // Check warnings
    auto warnings = adjuster->getDegradationWarnings();
    ASSERT_FALSE(warnings.empty());
}

// Test PeerHealthTracker
class PeerHealthTrackerTest : public TestFixture {
public:
    void SetUp() override {
        tracker = std::make_unique<PeerHealthTracker>();
    }
    
    void TearDown() override {
        tracker.reset();
    }
    
protected:
    std::unique_ptr<PeerHealthTracker> tracker;
};

TEST_F(PeerHealthTrackerTest, RecordSuccessAndFailure) {
    std::string peer_id = "127.0.0.1:8080";
    
    // Record successful operation
    tracker->recordSuccess(peer_id, std::chrono::milliseconds(50), 1000.0);
    
    auto health = tracker->getPeerHealth(peer_id);
    ASSERT_TRUE(health.is_available);
    ASSERT_EQ(health.latency.count(), 50);
    ASSERT_EQ(health.bandwidth_mbps, 1000.0);
    ASSERT_EQ(health.successful_operations, 1);
    
    // Record failure
    auto error = ErrorClassifierFactory::getInstance()->classify(ErrorCode::CONNECTION_TIMEOUT);
    tracker->recordFailure(peer_id, error);
    
    health = tracker->getPeerHealth(peer_id);
    ASSERT_EQ(health.failed_operations, 1);
}

TEST_F(PeerHealthTrackerTest, HealthyAndUnhealthyPeers) {
    // Add healthy peer
    tracker->recordSuccess("peer1", std::chrono::milliseconds(10), 500.0);
    
    // Add unhealthy peer
    auto critical_error = ErrorClassifierFactory::getInstance()->classify(ErrorCode::OUT_OF_MEMORY);
    tracker->recordFailure("peer2", critical_error);
    
    auto healthy = tracker->getHealthyPeers();
    auto unhealthy = tracker->getUnhealthyPeers();
    
    ASSERT_EQ(healthy.size(), 1);
    ASSERT_TRUE(std::find(healthy.begin(), healthy.end(), "peer1") != healthy.end());
    
    ASSERT_EQ(unhealthy.size(), 1);
    ASSERT_TRUE(std::find(unhealthy.begin(), unhealthy.end(), "peer2") != unhealthy.end());
}

TEST_F(PeerHealthTrackerTest, AggregateHealth) {
    // Add multiple peers with different health states
    tracker->recordSuccess("peer1", std::chrono::milliseconds(50), 1000.0);
    tracker->recordSuccess("peer2", std::chrono::milliseconds(100), 800.0);
    
    auto error = ErrorClassifierFactory::getInstance()->classify(ErrorCode::CONNECTION_REFUSED);
    tracker->recordFailure("peer3", error);
    
    auto metrics = tracker->getAggregateHealth();
    
    ASSERT_EQ(metrics.total_peers, 3);
    ASSERT_EQ(metrics.available_peers, 2);
    ASSERT_EQ(metrics.failed_peers, 1);
    ASSERT_NEAR(metrics.average_latency_ms, 75.0, 1.0);  // (50 + 100) / 2
    ASSERT_NEAR(metrics.total_bandwidth_mbps, 1800.0, 1.0);  // 1000 + 800
}

// Test factory methods
TEST_F(GracefulDegradationTest, FactoryMethods) {
    auto default_manager = DegradationManagerFactory::createDefault();
    ASSERT_NE(default_manager, nullptr);
    
    auto lenient_manager = DegradationManagerFactory::createLenient();
    ASSERT_NE(lenient_manager, nullptr);
    ASSERT_EQ(lenient_manager->getConfig().minimum_peer_ratio, 0.2);
    
    auto strict_manager = DegradationManagerFactory::createStrict();
    ASSERT_NE(strict_manager, nullptr);
    ASSERT_EQ(strict_manager->getConfig().minimum_peer_ratio, 0.8);
    
    auto testing_manager = DegradationManagerFactory::createTesting();
    ASSERT_NE(testing_manager, nullptr);
    ASSERT_EQ(testing_manager->getConfig().absolute_minimum_peers, 1);
}

// Test concurrent access
TEST_F(GracefulDegradationTest, ConcurrentAccess) {
    std::atomic<int> evaluations(0);
    std::vector<std::thread> threads;
    
    // Launch multiple threads evaluating degradation state
    for (int i = 0; i < 10; i++) {
        threads.emplace_back([this, &evaluations]() {
            for (int j = 0; j < 100; j++) {
                manager->evaluate();
                evaluations++;
                
                // Occasionally force degradation
                if (j % 20 == 0) {
                    manager->forceDegradation(DegradationLevel::MINIMAL, "Test");
                }
            }
        });
    }
    
    // Wait for all threads
    for (auto& thread : threads) {
        thread.join();
    }
    
    ASSERT_EQ(evaluations.load(), 1000);
    
    // System should still be functional
    auto decision = manager->getLastDecision();
    ASSERT_NE(decision.level, DegradationLevel::CRITICAL);
}

// Run all tests
int main(int argc, char** argv) {
    TestRunner runner;
    runner.addTest(new GracefulDegradationTest());
    runner.addTest(new PeerHealthTrackerTest());
    return runner.run() ? 0 : 1;
}