#include "test-framework.h"
#include "peer-manager.h"
#include <memory>

using namespace speedtest::test;

namespace speedtest {

TEST(PeerManager_BasicCreation) {
    PeerManager::Config config;
    config.max_peers = 5;
    config.target_peers = 3;
    
    auto manager = std::make_unique<PeerManager>(config);
    ASSERT_TRUE(manager != nullptr);
}

TEST(PeerManager_Configuration) {
    PeerManager::Config config;
    config.max_peers = 10;
    config.target_peers = 5;
    config.connection_timeout_ms = 5000;
    config.optimistic_choking_interval_ms = 30000;
    
    // Test that config values are reasonable
    ASSERT_GT(config.max_peers, 0);
    ASSERT_GT(config.target_peers, 0);
    ASSERT_LE(config.target_peers, config.max_peers);
    ASSERT_GT(config.connection_timeout_ms, 0);
    ASSERT_GT(config.optimistic_choking_interval_ms, 0);
}

TEST(PeerManager_InitializationAndStop) {
    PeerManager::Config config;
    config.max_peers = 3;
    config.target_peers = 2;
    
    auto manager = std::make_unique<PeerManager>(config);
    ASSERT_TRUE(manager != nullptr);
    
    // Test initialization
    bool init_result = manager->initialize();
    ASSERT_TRUE(init_result);
    
    // Test stop (should not crash)
    manager->stop();
}

} // namespace speedtest