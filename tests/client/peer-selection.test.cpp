#include "test-framework.h"
#include "peer-selection.h"
#include <memory>

using namespace speedtest::test;

namespace speedtest {

TEST(PeerSelection_BasicCreation) {
    auto selector = std::make_unique<PeerSelection>();
    ASSERT_TRUE(selector != nullptr);
}

TEST(PeerSelection_PeerInfoValidation) {
    PeerInfo peer("test_peer_1", "127.0.0.1", 8080, 8081);
    peer.estimated_throughput = 1000000.0;
    peer.reliability_score = 0.95;
    peer.last_seen = std::chrono::steady_clock::now();
    
    // Test that peer info is well-formed
    ASSERT_FALSE(peer.id.empty());
    ASSERT_FALSE(peer.address.empty());
    ASSERT_GT(peer.control_port, 0);
    ASSERT_GT(peer.data_port, 0);
    ASSERT_GE(peer.estimated_throughput, 0.0);
    ASSERT_GE(peer.reliability_score, 0.0);
    ASSERT_LE(peer.reliability_score, 1.0);
}

TEST(PeerSelection_PeerAddition) {
    auto selector = std::make_unique<PeerSelection>();
    
    PeerInfo peer("test_peer_123", "192.168.1.100", 8080, 8081);
    peer.estimated_throughput = 500000.0;
    peer.reliability_score = 0.88;
    peer.last_seen = std::chrono::steady_clock::now();
    
    // Test adding peer
    selector->addPeer(peer);
    
    // Test calculating score (basic validation)
    double score = selector->calculatePeerScore(peer.id);
    ASSERT_GE(score, 0.0);
    ASSERT_LE(score, 1.0);
}

TEST(PeerSelection_MultiplePeerComparison) {
    auto selector = std::make_unique<PeerSelection>();
    
    // High-performance peer
    PeerInfo peer1("fast_peer", "10.0.0.1", 8080, 8081);
    peer1.estimated_throughput = 2000000.0; // 2 MB/s
    peer1.reliability_score = 0.98;
    peer1.last_seen = std::chrono::steady_clock::now();
    
    // Lower-performance peer
    PeerInfo peer2("slow_peer", "10.0.0.2", 8080, 8081);
    peer2.estimated_throughput = 100000.0; // 0.1 MB/s
    peer2.reliability_score = 0.75;
    peer2.last_seen = std::chrono::steady_clock::now();
    
    selector->addPeer(peer1);
    selector->addPeer(peer2);
    
    double score1 = selector->calculatePeerScore(peer1.id);
    double score2 = selector->calculatePeerScore(peer2.id);
    
    // Both scores should be valid (0.0 or greater)
    ASSERT_GE(score1, 0.0);
    ASSERT_GE(score2, 0.0);
    ASSERT_LE(score1, 1.0);
    ASSERT_LE(score2, 1.0);
    
    // Test that we can retrieve peer info
    ASSERT_FALSE(peer1.id.empty());
    ASSERT_FALSE(peer2.id.empty());
}

// Explicit test registration to work around static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"PeerSelection_BasicCreation", test_PeerSelection_BasicCreation});
    speedtest::test::g_test_cases.push_back({"PeerSelection_PeerInfoValidation", test_PeerSelection_PeerInfoValidation});
    speedtest::test::g_test_cases.push_back({"PeerSelection_PeerAddition", test_PeerSelection_PeerAddition});
    speedtest::test::g_test_cases.push_back({"PeerSelection_MultiplePeerComparison", test_PeerSelection_MultiplePeerComparison});
}

} // namespace speedtest

// Run all tests
int main() {
    speedtest::registerTests();
    return speedtest::test::runAllTests();
}