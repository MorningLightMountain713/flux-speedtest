#include "test-framework.h"
#include "throughput-aggregator.h"
#include <memory>

using namespace speedtest::test;

namespace speedtest {

TEST(ThroughputAggregator_BasicCreation) {
    auto aggregator = std::make_unique<ThroughputAggregator>();
    ASSERT_TRUE(aggregator != nullptr);
}

TEST(ThroughputAggregator_InitialState) {
    auto aggregator = std::make_unique<ThroughputAggregator>();
    ASSERT_TRUE(aggregator != nullptr);
    
    // Initial state should be zero/empty
    ASSERT_EQ(aggregator->getActivePeerCount(), 0);
    ASSERT_EQ(aggregator->getTotalThroughput(), 0.0);
}

TEST(ThroughputAggregator_PeerManagement) {
    auto aggregator = std::make_unique<ThroughputAggregator>();
    PeerId test_peer = "test_peer_123";
    
    // Add a peer
    aggregator->addPeer(test_peer);
    
    // Create test metrics
    PerformanceMetrics metrics;
    metrics.throughput = 1000000.0; // 1 MB/s
    metrics.latency = 25.0;         // 25ms
    metrics.packet_loss_rate = 0.01; // 1%
    metrics.success_rate = 0.95;     // 95%
    metrics.bytes_transferred = 1048576; // 1MB
    metrics.chunks_transferred = 16;
    metrics.timestamp = std::chrono::steady_clock::now();
    
    // Update metrics
    aggregator->updatePeerMetrics(test_peer, metrics);
    
    // Verify the peer is active and contributing to throughput
    ASSERT_GT(aggregator->getActivePeerCount(), 0);
    ASSERT_GT(aggregator->getTotalThroughput(), 0.0);
}

TEST(ThroughputAggregator_MetricsValidation) {
    auto aggregator = std::make_unique<ThroughputAggregator>();
    
    // Test with multiple peers
    PeerId peer1 = "peer_1";
    PeerId peer2 = "peer_2";
    
    aggregator->addPeer(peer1);
    aggregator->addPeer(peer2);
    
    PerformanceMetrics metrics1;
    metrics1.throughput = 500000.0; // 0.5 MB/s
    metrics1.success_rate = 0.9;
    metrics1.timestamp = std::chrono::steady_clock::now();
    
    PerformanceMetrics metrics2;
    metrics2.throughput = 300000.0; // 0.3 MB/s
    metrics2.success_rate = 0.85;
    metrics2.timestamp = std::chrono::steady_clock::now();
    
    aggregator->updatePeerMetrics(peer1, metrics1);
    aggregator->updatePeerMetrics(peer2, metrics2);
    
    // Total throughput should be sum of individual throughputs
    double total_throughput = aggregator->getTotalThroughput();
    ASSERT_GT(total_throughput, 0.0);
    ASSERT_LE(total_throughput, 1000000.0); // Should be reasonable
}

} // namespace speedtest

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"ThroughputAggregator_BasicCreation", speedtest::test_ThroughputAggregator_BasicCreation});
    speedtest::test::g_test_cases.push_back({"ThroughputAggregator_InitialState", speedtest::test_ThroughputAggregator_InitialState});
    speedtest::test::g_test_cases.push_back({"ThroughputAggregator_PeerManagement", speedtest::test_ThroughputAggregator_PeerManagement});
    speedtest::test::g_test_cases.push_back({"ThroughputAggregator_MetricsValidation", speedtest::test_ThroughputAggregator_MetricsValidation});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}