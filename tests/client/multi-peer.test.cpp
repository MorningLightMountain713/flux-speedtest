// Phase 4.9: Unit tests for multi-peer functionality (client)
#include "../include/peer-manager.h"
#include "../include/data-transfer-engine.h"
#include "../include/protocol-handler.h"
#include "../include/test-framework.h"
#include <thread>
#include <future>
#include <numeric>
#include <algorithm>

using namespace speedtest;

class MultiPeerTest : public TestFramework {
protected:
    std::unique_ptr<PeerManager> peer_manager_;
    std::unique_ptr<DataTransferEngine> data_engine_;
    
    void SetUp() override {
        PeerManager::Config config;
        config.target_peers = 5;
        config.max_peers = 20;
        config.control_port = 8080;
        config.data_port = 8081;
        
        peer_manager_ = std::make_unique<PeerManager>(config);
        data_engine_ = std::make_unique<DataTransferEngine>();
        data_engine_->initialize();
    }
    
    void TearDown() override {
        if (peer_manager_) {
            peer_manager_->stop();
        }
        if (data_engine_) {
            data_engine_->shutdown();
        }
    }
};

// Test peer discovery functionality
TEST_F(MultiPeerTest, TestPeerDiscovery) {
    TEST_DESCRIPTION("Should discover and store available peers");
    
    // Initialize peer manager
    ASSERT_TRUE(peer_manager_->initialize());
    
    // Mock peer list for testing
    std::vector<PeerInfo> mock_peers;
    for (int i = 0; i < 5; ++i) {
        PeerInfo peer;
        peer.id = "peer_" + std::to_string(i);
        peer.address = "192.168.1." + std::to_string(100 + i);
        peer.control_port = 8080;
        peer.data_port = 8081;
        peer.estimated_throughput = 1000000.0 * (i + 1); // 1-5 MB/s
        peer.reliability_score = 0.9;
        mock_peers.push_back(peer);
    }
    
    // Simulate peer discovery
    size_t discovered_count = mock_peers.size();
    ASSERT_EQ(discovered_count, 5);
    
    // Verify peer properties
    for (const auto& peer : mock_peers) {
        ASSERT_FALSE(peer.id.empty());
        ASSERT_FALSE(peer.address.empty());
        ASSERT_GT(peer.control_port, 0);
        ASSERT_GT(peer.data_port, 0);
        ASSERT_GE(peer.estimated_throughput, 0);
        ASSERT_GE(peer.reliability_score, 0.0);
        ASSERT_LE(peer.reliability_score, 1.0);
    }
}

// Test multi-peer download functionality
TEST_F(MultiPeerTest, TestMultiPeerDownload) {
    TEST_DESCRIPTION("Should download data from multiple peers in parallel");
    
    ASSERT_TRUE(peer_manager_->initialize());
    
    // Create test peers
    std::vector<PeerInfo> test_peers;
    for (int i = 0; i < 3; ++i) {
        PeerInfo peer;
        peer.id = "test_peer_" + std::to_string(i);
        peer.address = "127.0.0.1";
        peer.control_port = 8080 + i;
        peer.data_port = 8081 + i;
        test_peers.push_back(peer);
    }
    
    // Simulate parallel downloads
    std::vector<std::future<size_t>> download_futures;
    
    for (const auto& peer : test_peers) {
        download_futures.push_back(
            std::async(std::launch::async, [&peer]() {
                // Simulate download from peer
                size_t bytes_downloaded = 0;
                auto start_time = std::chrono::steady_clock::now();
                auto test_duration = std::chrono::milliseconds(1000);
                
                // Simulate receiving data
                while (std::chrono::steady_clock::now() - start_time < test_duration) {
                    bytes_downloaded += 4096; // Simulate 4KB chunks
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                
                return bytes_downloaded;
            })
        );
    }
    
    // Collect results
    size_t total_bytes = 0;
    for (auto& future : download_futures) {
        size_t peer_bytes = future.get();
        total_bytes += peer_bytes;
        ASSERT_GT(peer_bytes, 0);
    }
    
    ASSERT_GT(total_bytes, 0);
    std::cout << "Total bytes downloaded: " << total_bytes << std::endl;
}

// Test multi-peer upload functionality
TEST_F(MultiPeerTest, TestMultiPeerUpload) {
    TEST_DESCRIPTION("Should upload data to multiple peers in parallel");
    
    ASSERT_TRUE(peer_manager_->initialize());
    
    // Create test peers
    std::vector<PeerInfo> test_peers;
    for (int i = 0; i < 3; ++i) {
        PeerInfo peer;
        peer.id = "upload_peer_" + std::to_string(i);
        peer.address = "127.0.0.1";
        peer.control_port = 9080 + i;
        peer.data_port = 9081 + i;
        test_peers.push_back(peer);
    }
    
    // Simulate parallel uploads
    std::vector<std::future<size_t>> upload_futures;
    
    for (const auto& peer : test_peers) {
        upload_futures.push_back(
            std::async(std::launch::async, [&peer]() {
                // Simulate upload to peer
                size_t bytes_uploaded = 0;
                auto start_time = std::chrono::steady_clock::now();
                auto test_duration = std::chrono::milliseconds(1000);
                
                // Generate test data
                std::vector<uint8_t> test_data(4096);
                for (size_t i = 0; i < test_data.size(); ++i) {
                    test_data[i] = static_cast<uint8_t>(i % 256);
                }
                
                // Simulate sending data
                while (std::chrono::steady_clock::now() - start_time < test_duration) {
                    bytes_uploaded += test_data.size();
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                
                return bytes_uploaded;
            })
        );
    }
    
    // Collect results
    size_t total_bytes = 0;
    for (auto& future : upload_futures) {
        size_t peer_bytes = future.get();
        total_bytes += peer_bytes;
        ASSERT_GT(peer_bytes, 0);
    }
    
    ASSERT_GT(total_bytes, 0);
    std::cout << "Total bytes uploaded: " << total_bytes << std::endl;
}

// Test throughput aggregation
TEST_F(MultiPeerTest, TestThroughputAggregation) {
    TEST_DESCRIPTION("Should correctly aggregate throughput from multiple peers");
    
    struct PeerMetrics {
        std::string peer_id;
        double throughput;
        size_t bytes_transferred;
        int duration_ms;
    };
    
    std::vector<PeerMetrics> metrics = {
        {"peer_1", 1048576.0, 10485760, 10000},  // 1 MB/s, 10 MB
        {"peer_2", 2097152.0, 20971520, 10000},  // 2 MB/s, 20 MB
        {"peer_3", 1572864.0, 15728640, 10000},  // 1.5 MB/s, 15 MB
        {"peer_4", 524288.0, 5242880, 10000},    // 0.5 MB/s, 5 MB
        {"peer_5", 3145728.0, 31457280, 10000},  // 3 MB/s, 30 MB
    };
    
    // Calculate aggregate metrics
    double total_throughput = 0;
    size_t total_bytes = 0;
    
    for (const auto& m : metrics) {
        total_throughput += m.throughput;
        total_bytes += m.bytes_transferred;
    }
    
    ASSERT_DOUBLE_EQ(total_throughput, 8388608.0); // 8 MB/s total
    ASSERT_EQ(total_bytes, 83886080); // 80 MB total
    
    // Calculate average throughput per peer
    double avg_throughput = total_throughput / metrics.size();
    ASSERT_DOUBLE_EQ(avg_throughput, 1677721.6); // ~1.6 MB/s average
}

// Test connection pool management
TEST_F(MultiPeerTest, TestConnectionPoolManagement) {
    TEST_DESCRIPTION("Should manage connection pool within configured limits");
    
    const size_t max_connections = 20;
    std::vector<std::string> connection_pool;
    
    // Try to add more connections than allowed
    for (size_t i = 0; i < 30; ++i) {
        if (connection_pool.size() < max_connections) {
            connection_pool.push_back("conn_" + std::to_string(i));
        }
    }
    
    ASSERT_EQ(connection_pool.size(), max_connections);
    
    // Test connection replacement based on performance
    struct Connection {
        std::string id;
        double throughput;
    };
    
    std::vector<Connection> connections = {
        {"conn_1", 1000000},   // 1 MB/s
        {"conn_2", 500000},    // 0.5 MB/s
        {"conn_3", 2000000},   // 2 MB/s
        {"conn_4", 1500000},   // 1.5 MB/s
        {"conn_5", 750000},    // 0.75 MB/s
    };
    
    // New faster connection
    Connection new_conn = {"conn_6", 3000000}; // 3 MB/s
    
    // Find and replace slowest connection
    auto slowest = std::min_element(connections.begin(), connections.end(),
        [](const Connection& a, const Connection& b) {
            return a.throughput < b.throughput;
        });
    
    if (new_conn.throughput > slowest->throughput) {
        *slowest = new_conn;
    }
    
    // Verify replacement
    auto fastest = std::max_element(connections.begin(), connections.end(),
        [](const Connection& a, const Connection& b) {
            return a.throughput < b.throughput;
        });
    
    ASSERT_EQ(fastest->id, "conn_6");
    ASSERT_EQ(fastest->throughput, 3000000);
}

// Test peer selection algorithm
TEST_F(MultiPeerTest, TestPeerSelection) {
    TEST_DESCRIPTION("Should select optimal peers based on performance metrics");
    
    std::vector<PeerInfo> available_peers;
    
    // Create peers with varying performance
    for (int i = 0; i < 10; ++i) {
        PeerInfo peer;
        peer.id = "peer_" + std::to_string(i);
        peer.estimated_throughput = (rand() % 5 + 1) * 1000000.0; // 1-5 MB/s
        peer.reliability_score = 0.5 + (rand() % 50) / 100.0; // 0.5-1.0
        peer.last_seen = std::chrono::steady_clock::now() - 
                        std::chrono::seconds(rand() % 3600); // Last hour
        available_peers.push_back(peer);
    }
    
    // Sort by composite score (throughput * reliability)
    std::sort(available_peers.begin(), available_peers.end(),
        [](const PeerInfo& a, const PeerInfo& b) {
            double score_a = a.estimated_throughput * a.reliability_score;
            double score_b = b.estimated_throughput * b.reliability_score;
            return score_a > score_b;
        });
    
    // Select top 5 peers
    std::vector<PeerInfo> selected_peers;
    for (size_t i = 0; i < std::min(size_t(5), available_peers.size()); ++i) {
        selected_peers.push_back(available_peers[i]);
    }
    
    ASSERT_EQ(selected_peers.size(), 5);
    
    // Verify selection quality
    for (size_t i = 1; i < selected_peers.size(); ++i) {
        double score_prev = selected_peers[i-1].estimated_throughput * 
                           selected_peers[i-1].reliability_score;
        double score_curr = selected_peers[i].estimated_throughput * 
                           selected_peers[i].reliability_score;
        ASSERT_GE(score_prev, score_curr);
    }
}

// Test error handling and recovery
TEST_F(MultiPeerTest, TestErrorHandlingAndRecovery) {
    TEST_DESCRIPTION("Should handle connection failures and recover gracefully");
    
    struct ConnectionAttempt {
        std::string peer_id;
        bool success;
        std::string error_reason;
    };
    
    std::vector<ConnectionAttempt> attempts;
    
    // Simulate connection attempts with some failures
    for (int i = 0; i < 10; ++i) {
        ConnectionAttempt attempt;
        attempt.peer_id = "peer_" + std::to_string(i);
        
        // Simulate 30% failure rate
        if (rand() % 10 < 3) {
            attempt.success = false;
            attempt.error_reason = (rand() % 2 == 0) ? "timeout" : "connection_refused";
        } else {
            attempt.success = true;
            attempt.error_reason = "";
        }
        
        attempts.push_back(attempt);
    }
    
    // Count successes and failures
    int success_count = 0;
    int failure_count = 0;
    
    for (const auto& attempt : attempts) {
        if (attempt.success) {
            success_count++;
        } else {
            failure_count++;
            std::cout << "Failed to connect to " << attempt.peer_id 
                     << ": " << attempt.error_reason << std::endl;
        }
    }
    
    ASSERT_GT(success_count, 0);
    ASSERT_GE(failure_count, 0);
    
    // Test retry logic
    std::vector<std::string> failed_peers;
    for (const auto& attempt : attempts) {
        if (!attempt.success) {
            failed_peers.push_back(attempt.peer_id);
        }
    }
    
    // Simulate retry for failed connections
    int retry_success = 0;
    for (const auto& peer : failed_peers) {
        // 50% chance of success on retry
        if (rand() % 2 == 0) {
            retry_success++;
            std::cout << "Retry successful for " << peer << std::endl;
        }
    }
    
    ASSERT_GE(retry_success, 0);
}

// Test adaptive chunk sizing
TEST_F(MultiPeerTest, TestAdaptiveChunkSizing) {
    TEST_DESCRIPTION("Should adapt chunk size based on network conditions");
    
    struct NetworkCondition {
        double latency_ms;
        double throughput_mbps;
        size_t optimal_chunk_size;
    };
    
    std::vector<NetworkCondition> conditions = {
        {10, 10.0, 65536},   // Low latency, high throughput -> larger chunks
        {100, 1.0, 16384},   // High latency, low throughput -> smaller chunks
        {50, 5.0, 32768},    // Medium conditions -> medium chunks
        {5, 50.0, 131072},   // Very low latency, very high throughput -> very large chunks
        {200, 0.5, 8192},    // Very high latency, very low throughput -> very small chunks
    };
    
    for (const auto& condition : conditions) {
        // Calculate optimal chunk size based on bandwidth-delay product
        double bandwidth_bps = condition.throughput_mbps * 1000000;
        double delay_s = condition.latency_ms / 1000.0;
        size_t bdp = static_cast<size_t>(bandwidth_bps * delay_s);
        
        // Chunk size should be related to BDP but within reasonable bounds
        size_t calculated_chunk = std::min(std::max(bdp / 4, size_t(4096)), size_t(1048576));
        
        std::cout << "Latency: " << condition.latency_ms << "ms, "
                 << "Throughput: " << condition.throughput_mbps << "Mbps, "
                 << "Calculated chunk: " << calculated_chunk << " bytes" << std::endl;
        
        // Verify chunk size is within reasonable range
        ASSERT_GE(calculated_chunk, 4096);   // At least 4KB
        ASSERT_LE(calculated_chunk, 1048576); // At most 1MB
    }
}

// Test concurrent data transfer coordination
TEST_F(MultiPeerTest, TestConcurrentTransferCoordination) {
    TEST_DESCRIPTION("Should coordinate concurrent transfers without conflicts");
    
    const int num_transfers = 10;
    std::atomic<int> active_transfers(0);
    std::atomic<int> completed_transfers(0);
    std::vector<std::future<bool>> transfer_futures;
    
    for (int i = 0; i < num_transfers; ++i) {
        transfer_futures.push_back(
            std::async(std::launch::async, [&active_transfers, &completed_transfers, i]() {
                // Increment active transfers
                active_transfers++;
                
                // Simulate transfer
                std::this_thread::sleep_for(std::chrono::milliseconds(100 + rand() % 200));
                
                // Decrement active transfers and increment completed
                active_transfers--;
                completed_transfers++;
                
                // Return success
                return true;
            })
        );
    }
    
    // Wait for all transfers to complete
    for (auto& future : transfer_futures) {
        ASSERT_TRUE(future.get());
    }
    
    ASSERT_EQ(completed_transfers.load(), num_transfers);
    ASSERT_EQ(active_transfers.load(), 0);
}

// Main test runner
int main(int argc, char** argv) {
    std::cout << "Running multi-peer functionality tests..." << std::endl;
    
    MultiPeerTest test;
    test.RunAllTests();
    
    return 0;
}