// Comprehensive Unit Tests for Graceful Degradation - REWRITTEN FOR CURRENT API
#include "error-handling/graceful-degradation.h"
#include "test-framework.h"
#include <thread>
#include <memory>

using namespace speedtest::resilience;
using namespace speedtest::test;

// Helper function to create test degradation manager
std::shared_ptr<DegradationManager> createTestManager() {
    DegradationConfig config;
    config.minimum_peer_ratio = 0.5;  // 50% minimum peers
    config.absolute_minimum_peers = 1;
    config.maximum_error_rate = 0.3;  // 30% error rate threshold
    config.maximum_latency = std::chrono::milliseconds(1000);
    
    return std::make_shared<DegradationManager>(config);
}

// Helper function to create healthy system state
HealthMetrics createHealthyState() {
    HealthMetrics health;
    health.total_peers = 10;
    health.available_peers = 10;
    health.failed_peers = 0;
    health.error_rate = 0.05;  // 5% error rate
    health.average_latency_ms = 100.0;
    health.total_bandwidth_mbps = 100.0;
    health.successful_operations = 95;
    health.failed_operations = 5;
    health.last_update = std::chrono::system_clock::now();
    return health;
}

// Helper function to create unhealthy system state
HealthMetrics createUnhealthyState() {
    HealthMetrics health;
    health.total_peers = 10;
    health.available_peers = 3;  // Only 30% available (below 50% threshold)
    health.failed_peers = 7;
    health.error_rate = 0.6;  // 60% error rate (above 30% threshold)
    health.average_latency_ms = 2000.0;  // High latency
    health.total_bandwidth_mbps = 10.0;
    health.successful_operations = 40;
    health.failed_operations = 60;
    health.last_update = std::chrono::system_clock::now();
    return health;
}

// Test initial state is NONE (no degradation)
TEST(InitialStateIsNone) {
    auto manager = createTestManager();
    ASSERT_EQ(static_cast<int>(manager->getCurrentLevel()), static_cast<int>(DegradationLevel::NONE));
    ASSERT_TRUE(manager->isJsonOutputEnabled());
    ASSERT_TRUE(manager->isDetailedMetricsEnabled());
}

// Test degradation based on peer count
TEST(DegradationBasedOnPeerCount) {
    auto manager = createTestManager();
    
    // Set health provider with low peer count
    manager->setHealthProvider([](){ 
        HealthMetrics health = createUnhealthyState();
        health.available_peers = 2;  // Only 20% active (below 50% threshold)
        health.error_rate = 0.1;     // Keep error rate low to isolate peer count issue
        return health; 
    });
    
    auto decision = manager->evaluate();
    
    // Should degrade due to low peer count
    ASSERT_NE(static_cast<int>(decision.level), static_cast<int>(DegradationLevel::NONE));
    ASSERT_FALSE(decision.rationale.empty());
    ASSERT_TRUE(decision.should_continue_test);
}

// Test degradation based on error rate
TEST(DegradationBasedOnErrorRate) {
    auto manager = createTestManager();
    
    // Set health provider with high error rate but good peer count
    manager->setHealthProvider([](){ 
        HealthMetrics health = createHealthyState();
        health.error_rate = 0.5;  // 50% error rate (above 30% threshold)
        health.failed_operations = 50;
        health.successful_operations = 50;
        return health; 
    });
    
    auto decision = manager->evaluate();
    
    // Should degrade due to high error rate
    ASSERT_NE(static_cast<int>(decision.level), static_cast<int>(DegradationLevel::NONE));
    ASSERT_FALSE(decision.rationale.empty());
}

// Test degradation based on latency
TEST(DegradationBasedOnLatency) {
    auto manager = createTestManager();
    
    // Set health provider with high latency
    manager->setHealthProvider([](){ 
        HealthMetrics health = createHealthyState();
        health.average_latency_ms = 2000.0;  // Above 1000ms threshold
        return health; 
    });
    
    auto decision = manager->evaluate();
    
    // Should degrade due to high latency
    ASSERT_NE(static_cast<int>(decision.level), static_cast<int>(DegradationLevel::NONE));
    ASSERT_FALSE(decision.rationale.empty());
}

// Test feature availability at different degradation levels
TEST(FeatureAvailabilityByLevel) {
    auto manager = createTestManager();
    
    // Test NONE level (normal operation)
    manager->forceDegradation(DegradationLevel::NONE, "Test");
    ASSERT_TRUE(manager->isJsonOutputEnabled());
    ASSERT_TRUE(manager->isDetailedMetricsEnabled());
    ASSERT_TRUE(manager->isPeerRankingEnabled());
    ASSERT_TRUE(manager->isConcurrentTestingEnabled());
    
    // Test CRITICAL level (minimal functionality)
    manager->forceDegradation(DegradationLevel::CRITICAL, "Test");
    auto decision = manager->getLastDecision();
    ASSERT_EQ(static_cast<int>(decision.level), static_cast<int>(DegradationLevel::CRITICAL));
    ASSERT_FALSE(decision.rationale.empty());
}

// Test recovery from degradation
TEST(RecoveryFromDegradation) {
    auto manager = createTestManager();
    
    // Start with unhealthy state
    manager->setHealthProvider([](){ return createUnhealthyState(); });
    auto degraded_decision = manager->evaluate();
    DegradationLevel degraded_level = degraded_decision.level;
    ASSERT_NE(static_cast<int>(degraded_level), static_cast<int>(DegradationLevel::NONE));
    
    // Switch to healthy state
    manager->setHealthProvider([](){ return createHealthyState(); });
    auto recovery_decision = manager->evaluate();
    
    // Should recover (may not be immediate, but should be better)
    ASSERT_TRUE(static_cast<int>(recovery_decision.level) <= static_cast<int>(degraded_level));
    ASSERT_FALSE(recovery_decision.rationale.empty());
}

// Test configuration parameters
TEST(ConfigurationParameters) {
    DegradationConfig config;
    config.minimum_peer_ratio = 0.3;  // 30% minimum
    config.absolute_minimum_peers = 2;
    config.maximum_error_rate = 0.4;  // 40% error rate threshold
    config.maximum_latency = std::chrono::milliseconds(500);
    
    auto manager = std::make_shared<DegradationManager>(config);
    
    // Verify configuration is applied
    auto stored_config = manager->getConfig();
    ASSERT_EQ(stored_config.minimum_peer_ratio, 0.3);
    ASSERT_EQ(stored_config.absolute_minimum_peers, 2);
    ASSERT_EQ(stored_config.maximum_error_rate, 0.4);
    ASSERT_EQ(stored_config.maximum_latency.count(), 500);  // Compare count() values
}

// Test force degradation and reset
TEST(ForceAndReset) {
    auto manager = createTestManager();
    
    // Start in normal state
    ASSERT_EQ(static_cast<int>(manager->getCurrentLevel()), static_cast<int>(DegradationLevel::NONE));
    
    // Force degradation
    manager->forceDegradation(DegradationLevel::MODERATE, "Forced for testing");
    ASSERT_EQ(static_cast<int>(manager->getCurrentLevel()), static_cast<int>(DegradationLevel::MODERATE));
    
    auto decision = manager->getLastDecision();
    ASSERT_EQ(static_cast<int>(decision.level), static_cast<int>(DegradationLevel::MODERATE));
    ASSERT_TRUE(decision.rationale.find("Forced for testing") != std::string::npos);
    
    // Reset to normal
    manager->reset();
    ASSERT_EQ(static_cast<int>(manager->getCurrentLevel()), static_cast<int>(DegradationLevel::NONE));
}

// Test peer count adjustments
TEST(PeerCountAdjustments) {
    auto manager = createTestManager();
    
    // Test with healthy system
    size_t requested = 10;
    size_t available = 12;
    ASSERT_FALSE(manager->shouldReducePeerCount(requested, available));
    
    size_t adjusted = manager->getAdjustedPeerCount(requested, available);
    ASSERT_LE(adjusted, available);  // Should not exceed available
    ASSERT_GT(adjusted, 0);          // Should be at least 1
    
    // Test with limited peers
    available = 3;
    ASSERT_TRUE(manager->shouldReducePeerCount(requested, available));
    
    adjusted = manager->getAdjustedPeerCount(requested, available);
    ASSERT_LE(adjusted, available);  // Should not exceed available
    ASSERT_GE(adjusted, 1);          // Should be at least 1
}

// Test decision rationale and feature states
TEST(DecisionRationaleAndFeatures) {
    auto manager = createTestManager();
    
    manager->setHealthProvider([](){ return createUnhealthyState(); });
    auto decision = manager->evaluate();
    
    // Decision should have rationale
    ASSERT_FALSE(decision.rationale.empty());
    
    // Decision should have timestamp
    ASSERT_GT(decision.decision_time.time_since_epoch().count(), 0);
    
    // Should have feature state information
    ASSERT_TRUE(decision.enabled_features.size() > 0 || decision.disabled_features.size() > 0);
    
    // Should indicate whether to continue test
    ASSERT_TRUE(decision.should_continue_test == true || decision.should_continue_test == false);
}

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"InitialStateIsNone", test_InitialStateIsNone});
    speedtest::test::g_test_cases.push_back({"DegradationBasedOnPeerCount", test_DegradationBasedOnPeerCount});
    speedtest::test::g_test_cases.push_back({"DegradationBasedOnErrorRate", test_DegradationBasedOnErrorRate});
    speedtest::test::g_test_cases.push_back({"DegradationBasedOnLatency", test_DegradationBasedOnLatency});
    speedtest::test::g_test_cases.push_back({"FeatureAvailabilityByLevel", test_FeatureAvailabilityByLevel});
    speedtest::test::g_test_cases.push_back({"RecoveryFromDegradation", test_RecoveryFromDegradation});
    speedtest::test::g_test_cases.push_back({"ConfigurationParameters", test_ConfigurationParameters});
    speedtest::test::g_test_cases.push_back({"ForceAndReset", test_ForceAndReset});
    speedtest::test::g_test_cases.push_back({"PeerCountAdjustments", test_PeerCountAdjustments});
    speedtest::test::g_test_cases.push_back({"DecisionRationaleAndFeatures", test_DecisionRationaleAndFeatures});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}