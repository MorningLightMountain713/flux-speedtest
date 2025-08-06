#include "data-transfer-engine.h"
#include "throughput-aggregator.h"
#include <sys/socket.h>
#include <algorithm>
#include <random>
#include <sstream>
#include <cstring>

namespace speedtest {

DataTransferEngine::DataTransferEngine() {
    throughput_aggregator_ = std::make_unique<ThroughputAggregator>();
    buffer_pool_ = std::make_unique<BufferPool>();
    buffer_pool_->buffer_size = DEFAULT_CHUNK_SIZE;
    
    // Pre-allocate some buffers
    preAllocateBuffers(10, DEFAULT_CHUNK_SIZE);
}

DataTransferEngine::~DataTransferEngine() {
    // Stop all active sessions
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    for (auto& pair : sessions_) {
        pair.second->active = false;
    }
}

std::string DataTransferEngine::startDownloadSession(const PeerId& peer_id, int socket_fd, size_t chunk_size, size_t chunk_count) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto session = std::make_unique<TransferSession>();
    session->session_id = DataTransferEngine::generateSessionId();
    session->peer_id = peer_id;
    session->socket_fd = socket_fd;
    session->chunk_size = chunk_size;
    session->total_chunks = chunk_count;
    session->chunks_completed = 0;
    session->bytes_transferred = 0;
    session->is_upload = false;
    session->start_time = std::chrono::steady_clock::now();
    session->active = true;
    
    std::string session_id = session->session_id;
    sessions_[session_id] = std::move(session);
    
    return session_id;
}

std::string DataTransferEngine::startUploadSession(const PeerId& peer_id, int socket_fd, size_t chunk_size, size_t chunk_count) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto session = std::make_unique<TransferSession>();
    session->session_id = DataTransferEngine::generateSessionId();
    session->peer_id = peer_id;
    session->socket_fd = socket_fd;
    session->chunk_size = chunk_size;
    session->total_chunks = chunk_count;
    session->chunks_completed = 0;
    session->bytes_transferred = 0;
    session->is_upload = true;
    session->start_time = std::chrono::steady_clock::now();
    session->active = true;
    
    std::string session_id = session->session_id;
    sessions_[session_id] = std::move(session);
    
    return session_id;
}

bool DataTransferEngine::stopSession(const std::string& session_id) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    if (it != sessions_.end()) {
        it->second->active = false;
        
        // Calculate final metrics
        PerformanceMetrics final_metrics = getSessionMetrics(session_id);
        notifyCompletion(it->second->peer_id, final_metrics);
        
        sessions_.erase(it);
        return true;
    }
    
    return false;
}

bool DataTransferEngine::isSessionActive(const std::string& session_id) const {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    return it != sessions_.end() && it->second->active.load();
}

bool DataTransferEngine::sendChunk(const std::string& session_id, const DataChunk& chunk) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    if (it == sessions_.end() || !it->second->active.load()) {
        return false;
    }
    
    auto& session = it->second;
    
    if (!validateChunk(chunk)) {
        return false;
    }
    
    // Serialize chunk
    auto serialized = serializeChunk(chunk);
    
    // Send over socket
    ssize_t bytes_sent = send(session->socket_fd, serialized.data(), serialized.size(), 0);
    if (bytes_sent != static_cast<ssize_t>(serialized.size())) {
        return false;
    }
    
    // Update session progress
    updateSessionProgress(session.get(), chunk.data.size());
    
    return true;
}

bool DataTransferEngine::receiveChunk(const std::string& session_id, DataChunk& chunk) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    if (it == sessions_.end() || !it->second->active.load()) {
        return false;
    }
    
    auto& session = it->second;
    
    // Receive chunk header first
    uint8_t header_buffer[CHUNK_HEADER_SIZE];
    ssize_t bytes_received = recv(session->socket_fd, header_buffer, CHUNK_HEADER_SIZE, MSG_WAITALL);
    
    if (bytes_received != CHUNK_HEADER_SIZE) {
        return false;
    }
    
    // Parse header to get data size
    uint32_t data_size;
    memcpy(&data_size, &header_buffer[6], 4); // Size field at offset 6
    data_size = ntohl(data_size);
    
    if (data_size > MAX_CHUNK_SIZE) {
        return false; // Invalid size
    }
    
    // Receive data
    std::vector<uint8_t> full_chunk(CHUNK_HEADER_SIZE + data_size);
    memcpy(full_chunk.data(), header_buffer, CHUNK_HEADER_SIZE);
    
    if (data_size > 0) {
        bytes_received = recv(session->socket_fd, full_chunk.data() + CHUNK_HEADER_SIZE, data_size, MSG_WAITALL);
        if (bytes_received != static_cast<ssize_t>(data_size)) {
            return false;
        }
    }
    
    // Deserialize chunk
    if (!deserializeChunk(full_chunk.data(), full_chunk.size(), chunk)) {
        return false;
    }
    
    // Validate chunk
    if (!validateChunk(chunk)) {
        return false;
    }
    
    // Update session progress
    updateSessionProgress(session.get(), chunk.data.size());
    
    // Notify chunk received
    if (chunk_callback_) {
        chunk_callback_(session->peer_id, chunk);
    }
    
    return true;
}

bool DataTransferEngine::requestChunks(const std::string& session_id, size_t count) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    if (it == sessions_.end() || !it->second->active.load()) {
        return false;
    }
    
    auto& session = it->second;
    
    // Generate and send chunks for upload session
    if (session->is_upload) {
        for (size_t i = 0; i < count && session->chunks_completed < session->total_chunks; ++i) {
            DataChunk chunk;
            chunk.chunk_id = session->chunks_completed;
            chunk.session_id = session_id;
            chunk.data = generateTestData(session->chunk_size);
            chunk.size = chunk.data.size();
            chunk.checksum = calculateChecksum(chunk.data.data(), chunk.data.size());
            
            if (!sendChunk(session_id, chunk)) {
                return false;
            }
        }
    }
    
    return true;
}

PerformanceMetrics DataTransferEngine::getSessionMetrics(const std::string& session_id) const {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = sessions_.find(session_id);
    if (it == sessions_.end()) {
        return PerformanceMetrics{};
    }
    
    const auto& session = it->second;
    auto now = std::chrono::steady_clock::now();
    
    PerformanceMetrics metrics;
    metrics.bytes_transferred = session->bytes_transferred;
    metrics.chunks_transferred = session->chunks_completed;
    
    // Calculate throughput
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - session->start_time);
    if (elapsed.count() > 0) {
        metrics.throughput = static_cast<double>(session->bytes_transferred) / (elapsed.count() / 1000.0);
    }
    
    // Calculate success rate
    if (session->total_chunks > 0) {
        metrics.success_rate = static_cast<double>(session->chunks_completed) / session->total_chunks;
    } else {
        metrics.success_rate = 1.0;
    }
    
    metrics.packet_loss_rate = 1.0 - metrics.success_rate;
    metrics.latency = 0.0; // Would need RTT measurement
    metrics.timestamp = now;
    
    return metrics;
}

double DataTransferEngine::getCurrentThroughput(const PeerId& peer_id) const {
    // Find active sessions for this peer and sum their throughput
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    double total_throughput = 0.0;
    for (const auto& pair : sessions_) {
        if (pair.second->peer_id == peer_id && pair.second->active.load()) {
            PerformanceMetrics metrics = getSessionMetrics(pair.first);
            total_throughput += metrics.throughput;
        }
    }
    
    return total_throughput;
}

void DataTransferEngine::optimizeChunkSize(const PeerId& peer_id, const PerformanceMetrics& metrics) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = optimizers_.find(peer_id);
    if (it == optimizers_.end()) {
        optimizers_[peer_id] = std::make_unique<ChunkSizeOptimizer>();
        it = optimizers_.find(peer_id);
    }
    
    it->second->updateMetrics(metrics);
}

size_t DataTransferEngine::getOptimalChunkSize(const PeerId& peer_id) const {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    
    auto it = optimizers_.find(peer_id);
    if (it != optimizers_.end()) {
        return it->second->current_size;
    }
    
    return DEFAULT_CHUNK_SIZE;
}

void DataTransferEngine::setChunkCallback(ChunkCallback callback) {
    chunk_callback_ = callback;
}

void DataTransferEngine::setProgressCallback(ProgressCallback callback) {
    progress_callback_ = callback;
}

void DataTransferEngine::setCompletionCallback(CompletionCallback callback) {
    completion_callback_ = callback;
}

void DataTransferEngine::setBufferPoolSize(size_t pool_size) {
    (void)pool_size; // Suppress unused parameter warning - reserved for future implementation
    // Implementation would resize buffer pool
}

void DataTransferEngine::preAllocateBuffers(size_t buffer_count, size_t buffer_size) {
    std::lock_guard<std::mutex> lock(buffer_pool_->mutex);
    
    for (size_t i = 0; i < buffer_count; ++i) {
        auto buffer = std::make_unique<uint8_t[]>(buffer_size);
        buffer_pool_->available_buffers.push(std::move(buffer));
    }
    
    buffer_pool_->buffer_size = buffer_size;
}

bool DataTransferEngine::validateChunk(const DataChunk& chunk) const {
    // Validate chunk size
    if (chunk.size != chunk.data.size() || chunk.size > MAX_CHUNK_SIZE) {
        return false;
    }
    
    // Validate checksum
    uint32_t calculated_checksum = calculateChecksum(chunk.data.data(), chunk.data.size());
    if (calculated_checksum != chunk.checksum) {
        return false;
    }
    
    // Validate session ID
    if (chunk.session_id.empty()) {
        return false;
    }
    
    return true;
}

uint32_t DataTransferEngine::calculateChecksum(const uint8_t* data, size_t size) const {
    // Simple CRC-32 implementation
    uint32_t crc = 0xFFFFFFFF;
    
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0x82F63B78 & (-(crc & 1)));
        }
    }
    
    return ~crc;
}

std::vector<uint8_t> DataTransferEngine::serializeChunk(const DataChunk& chunk) const {
    std::vector<uint8_t> buffer;
    buffer.reserve(CHUNK_HEADER_SIZE + chunk.data.size());
    
    // Magic bytes
    uint16_t magic = htons(CHUNK_MAGIC);
    buffer.insert(buffer.end(), reinterpret_cast<const uint8_t*>(&magic), reinterpret_cast<const uint8_t*>(&magic) + 2);
    
    // Chunk ID
    uint32_t id = htonl(chunk.chunk_id);
    buffer.insert(buffer.end(), reinterpret_cast<const uint8_t*>(&id), reinterpret_cast<const uint8_t*>(&id) + 4);
    
    // Size
    uint32_t size = htonl(chunk.size);
    buffer.insert(buffer.end(), reinterpret_cast<const uint8_t*>(&size), reinterpret_cast<const uint8_t*>(&size) + 4);
    
    // Checksum
    uint32_t checksum = htonl(chunk.checksum);
    buffer.insert(buffer.end(), reinterpret_cast<const uint8_t*>(&checksum), reinterpret_cast<const uint8_t*>(&checksum) + 4);
    
    // Session ID (first 16 bytes, padded if necessary)
    std::string session_id = chunk.session_id;
    session_id.resize(16, '\0');
    buffer.insert(buffer.end(), session_id.begin(), session_id.begin() + 16);
    
    // Data
    buffer.insert(buffer.end(), chunk.data.begin(), chunk.data.end());
    
    return buffer;
}

bool DataTransferEngine::deserializeChunk(const uint8_t* data, size_t size, DataChunk& chunk) const {
    if (size < CHUNK_HEADER_SIZE) {
        return false;
    }
    
    // Magic bytes
    uint16_t magic;
    memcpy(&magic, data, 2);
    magic = ntohs(magic);
    if (magic != CHUNK_MAGIC) {
        return false;
    }
    
    // Chunk ID
    memcpy(&chunk.chunk_id, data + 2, 4);
    chunk.chunk_id = ntohl(chunk.chunk_id);
    
    // Size
    memcpy(&chunk.size, data + 6, 4);
    chunk.size = ntohl(chunk.size);
    
    // Checksum
    memcpy(&chunk.checksum, data + 10, 4);
    chunk.checksum = ntohl(chunk.checksum);
    
    // Session ID
    chunk.session_id.assign(reinterpret_cast<const char*>(data + 14), 16);
    
    // Remove null padding from session ID
    size_t null_pos = chunk.session_id.find('\0');
    if (null_pos != std::string::npos) {
        chunk.session_id.resize(null_pos);
    }
    
    // Data
    if (size > CHUNK_HEADER_SIZE) {
        size_t data_size = size - CHUNK_HEADER_SIZE;
        if (data_size != chunk.size) {
            return false; // Size mismatch
        }
        
        chunk.data.assign(data + CHUNK_HEADER_SIZE, data + size);
    }
    
    return true;
}

void DataTransferEngine::updateSessionProgress(TransferSession* session, size_t bytes_transferred) {
    session->bytes_transferred += bytes_transferred;
    session->chunks_completed++;
    
    // Calculate current throughput
    auto now = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - session->start_time);
    
    double throughput = 0.0;
    if (elapsed.count() > 0) {
        throughput = static_cast<double>(session->bytes_transferred) / (elapsed.count() / 1000.0);
    }
    
    notifyProgress(session->peer_id, session->bytes_transferred, throughput);
}

void DataTransferEngine::notifyProgress(const PeerId& peer_id, size_t bytes_transferred, double throughput) {
    if (progress_callback_) {
        progress_callback_(peer_id, bytes_transferred, throughput);
    }
}

void DataTransferEngine::notifyCompletion(const PeerId& peer_id, const PerformanceMetrics& metrics) {
    if (completion_callback_) {
        completion_callback_(peer_id, metrics);
    }
}

std::vector<uint8_t> DataTransferEngine::generateTestData(size_t size) const {
    std::vector<uint8_t> data(size);
    
    // Generate pseudo-random data that doesn't compress well
    for (size_t i = 0; i < size; ++i) {
        data[i] = static_cast<uint8_t>((i * 0x1234567) ^ (i >> 3));
    }
    
    return data;
}

std::string DataTransferEngine::generateSessionId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);
    
    std::ostringstream ss;
    ss << "session_";
    
    for (int i = 0; i < 16; ++i) {
        ss << std::hex << dis(gen);
    }
    
    return ss.str();
}

// ChunkSizeOptimizer methods
size_t DataTransferEngine::ChunkSizeOptimizer::getOptimalSize(const PerformanceMetrics& metrics) {
    updateMetrics(metrics);
    return current_size;
}

void DataTransferEngine::ChunkSizeOptimizer::updateMetrics(const PerformanceMetrics& metrics) {
    auto now = std::chrono::steady_clock::now();
    
    // Update running averages
    success_rate = 0.8 * success_rate + 0.2 * metrics.success_rate;
    avg_throughput = 0.8 * avg_throughput + 0.2 * metrics.throughput;
    
    // Adjust chunk size every few updates
    if (adjustment_count++ >= 5) {
        adjustment_count = 0;
        
        // Increase size if performance is good
        if (success_rate > 0.95 && metrics.throughput > avg_throughput) {
            current_size = std::min(current_size * 3 / 2, MAX_CHUNK_SIZE);
        }
        // Decrease size if performance is poor
        else if (success_rate < 0.85 || metrics.packet_loss_rate > 0.01) {
            current_size = std::max(current_size * 3 / 4, MIN_CHUNK_SIZE);
        }
        
        last_adjustment = now;
    }
}

// BufferPool methods
std::unique_ptr<uint8_t[]> DataTransferEngine::BufferPool::acquire() {
    std::lock_guard<std::mutex> lock(mutex);
    
    if (!available_buffers.empty()) {
        auto buffer = std::move(available_buffers.front());
        available_buffers.pop();
        return buffer;
    }
    
    // Allocate new buffer if pool is empty
    return std::make_unique<uint8_t[]>(buffer_size);
}

void DataTransferEngine::BufferPool::release(std::unique_ptr<uint8_t[]> buffer) {
    std::lock_guard<std::mutex> lock(mutex);
    available_buffers.push(std::move(buffer));
}

} // namespace speedtest