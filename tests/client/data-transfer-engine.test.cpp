#include "test-framework.h"
#include "data-transfer-engine.h"
#include <memory>

using namespace speedtest::test;

namespace speedtest {

TEST(DataTransferEngine_BasicCreation) {
    auto engine = std::make_unique<DataTransferEngine>();
    ASSERT_TRUE(engine != nullptr);
}

TEST(DataTransferEngine_ChunkSizeValidation) {
    auto engine = std::make_unique<DataTransferEngine>();
    PeerId test_peer = "test_peer_456";
    
    size_t chunk_size = engine->getOptimalChunkSize(test_peer);
    
    // Chunk size should be within valid range
    ASSERT_GE(chunk_size, MIN_CHUNK_SIZE);
    ASSERT_LE(chunk_size, MAX_CHUNK_SIZE);
    
    // Should be a power of 2 or reasonable size
    ASSERT_GT(chunk_size, 0);
}

TEST(DataTransferEngine_ChunkSizeConsistency) {
    auto engine = std::make_unique<DataTransferEngine>();
    PeerId peer1 = "peer_1";
    PeerId peer2 = "peer_2";
    
    // Same peer should get consistent chunk size
    size_t size1a = engine->getOptimalChunkSize(peer1);
    size_t size1b = engine->getOptimalChunkSize(peer1);
    ASSERT_EQ(size1a, size1b);
    
    // Different peers might get different sizes
    size_t size2 = engine->getOptimalChunkSize(peer2);
    ASSERT_GE(size2, MIN_CHUNK_SIZE);
    ASSERT_LE(size2, MAX_CHUNK_SIZE);
}

TEST(DataTransferEngine_Constants) {
    // Verify constants are reasonable
    ASSERT_GT(MIN_CHUNK_SIZE, 0);
    ASSERT_GT(MAX_CHUNK_SIZE, MIN_CHUNK_SIZE);
    ASSERT_GT(DEFAULT_CHUNK_SIZE, MIN_CHUNK_SIZE);
    ASSERT_LE(DEFAULT_CHUNK_SIZE, MAX_CHUNK_SIZE);
    
    // Verify values match expected ranges
    ASSERT_EQ(MIN_CHUNK_SIZE, 4096);    // 4KB
    ASSERT_EQ(MAX_CHUNK_SIZE, 1048576); // 1MB
    ASSERT_EQ(DEFAULT_CHUNK_SIZE, 65536); // 64KB
}

TEST(DataTransferEngine_BufferPoolConfiguration) {
    auto engine = std::make_unique<DataTransferEngine>();
    
    // Test buffer pool size setting (should not crash)
    engine->setBufferPoolSize(16);
    engine->setBufferPoolSize(64);
    engine->setBufferPoolSize(256);
    
    // Should be able to create engine after configuration
    ASSERT_TRUE(engine != nullptr);
}

} // namespace speedtest

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"DataTransferEngine_BasicCreation", speedtest::test_DataTransferEngine_BasicCreation});
    speedtest::test::g_test_cases.push_back({"DataTransferEngine_ChunkSizeValidation", speedtest::test_DataTransferEngine_ChunkSizeValidation});
    speedtest::test::g_test_cases.push_back({"DataTransferEngine_ChunkSizeConsistency", speedtest::test_DataTransferEngine_ChunkSizeConsistency});
    speedtest::test::g_test_cases.push_back({"DataTransferEngine_Constants", speedtest::test_DataTransferEngine_Constants});
    speedtest::test::g_test_cases.push_back({"DataTransferEngine_BufferPoolConfiguration", speedtest::test_DataTransferEngine_BufferPoolConfiguration});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}