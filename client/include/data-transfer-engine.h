#ifndef SPEEDTEST_CLIENT_DATA_TRANSFER_ENGINE_H
#define SPEEDTEST_CLIENT_DATA_TRANSFER_ENGINE_H

#include "common.h"
#include <vector>
#include <queue>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>
#include <map>

namespace speedtest {

// Forward declarations
class ThroughputAggregator;

class DataTransferEngine {
public:
    // Chunk data structure
    struct DataChunk {
        uint32_t chunk_id;
        uint32_t size;
        uint32_t checksum;
        std::string session_id;
        std::vector<uint8_t> data;
    };

    // Transfer session information
    struct TransferSession {
        std::string session_id;
        PeerId peer_id;
        int socket_fd;
        size_t chunk_size;
        size_t total_chunks;
        size_t chunks_completed;
        size_t bytes_transferred;
        bool is_upload;
        Timestamp start_time;
        std::atomic<bool> active;
    };

    // Callbacks
    using ChunkCallback = std::function<void(const PeerId&, const DataChunk&)>;
    using ProgressCallback = std::function<void(const PeerId&, size_t bytes_transferred, double throughput)>;
    using CompletionCallback = std::function<void(const PeerId&, const PerformanceMetrics&)>;

    DataTransferEngine();
    ~DataTransferEngine();

    // Session management
    std::string startDownloadSession(const PeerId& peer_id, int socket_fd, size_t chunk_size, size_t chunk_count);
    std::string startUploadSession(const PeerId& peer_id, int socket_fd, size_t chunk_size, size_t chunk_count);
    bool stopSession(const std::string& session_id);
    bool isSessionActive(const std::string& session_id) const;

    // Data transfer operations
    bool sendChunk(const std::string& session_id, const DataChunk& chunk);
    bool receiveChunk(const std::string& session_id, DataChunk& chunk);
    bool requestChunks(const std::string& session_id, size_t count);

    // Performance monitoring
    PerformanceMetrics getSessionMetrics(const std::string& session_id) const;
    double getCurrentThroughput(const PeerId& peer_id) const;
    
    // Chunk size optimization
    void optimizeChunkSize(const PeerId& peer_id, const PerformanceMetrics& metrics);
    size_t getOptimalChunkSize(const PeerId& peer_id) const;

    // Callbacks
    void setChunkCallback(ChunkCallback callback);
    void setProgressCallback(ProgressCallback callback);
    void setCompletionCallback(CompletionCallback callback);

    // Buffer management
    void setBufferPoolSize(size_t pool_size);
    void preAllocateBuffers(size_t buffer_count, size_t buffer_size);

private:
    // Chunk size optimizer
    struct ChunkSizeOptimizer {
        size_t current_size = DEFAULT_CHUNK_SIZE;
        double success_rate = 1.0;
        double avg_throughput = 0.0;
        Timestamp last_adjustment;
        int adjustment_count = 0;
        
        size_t getOptimalSize(const PerformanceMetrics& metrics);
        void updateMetrics(const PerformanceMetrics& metrics);
    };

    // Buffer pool
    struct BufferPool {
        std::queue<std::unique_ptr<uint8_t[]>> available_buffers;
        std::mutex mutex;
        size_t buffer_size;
        
        std::unique_ptr<uint8_t[]> acquire();
        void release(std::unique_ptr<uint8_t[]> buffer);
    };

    // Session management
    mutable std::mutex sessions_mutex_;
    std::map<std::string, std::unique_ptr<TransferSession>> sessions_;
    std::map<PeerId, std::unique_ptr<ChunkSizeOptimizer>> optimizers_;

    // Buffer management
    std::unique_ptr<BufferPool> buffer_pool_;

    // Callbacks
    ChunkCallback chunk_callback_;
    ProgressCallback progress_callback_;
    CompletionCallback completion_callback_;

    // Components
    std::unique_ptr<ThroughputAggregator> throughput_aggregator_;

    // Internal methods
    bool validateChunk(const DataChunk& chunk) const;
    uint32_t calculateChecksum(const uint8_t* data, size_t size) const;
    
    std::vector<uint8_t> serializeChunk(const DataChunk& chunk) const;
    bool deserializeChunk(const uint8_t* data, size_t size, DataChunk& chunk) const;
    
    void updateSessionProgress(TransferSession* session, size_t bytes_transferred);
    void notifyProgress(const PeerId& peer_id, size_t bytes_transferred, double throughput);
    void notifyCompletion(const PeerId& peer_id, const PerformanceMetrics& metrics);

    // Data generation for testing
    std::vector<uint8_t> generateTestData(size_t size) const;
    
    // Utility methods
    static std::string generateSessionId();
    
    static constexpr uint16_t CHUNK_MAGIC = 0x5350; // "SP"
    static constexpr size_t CHUNK_HEADER_SIZE = 20;  // Magic(2) + ID(4) + Size(4) + Checksum(4) + SessionID(16)
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_DATA_TRANSFER_ENGINE_H