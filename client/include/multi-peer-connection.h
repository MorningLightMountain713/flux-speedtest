#ifndef SPEEDTEST_CLIENT_MULTI_PEER_CONNECTION_H
#define SPEEDTEST_CLIENT_MULTI_PEER_CONNECTION_H

#include <string>
#include <vector>
#include <map>
#include <thread>
#include <future>
#include <atomic>
#include <mutex>
#include <chrono>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include "common.h"
#include "peer-pool.h"

namespace speedtest {

// Connection state for a single peer
struct PeerConnection {
    PeerId peer_id;
    std::string address;
    uint16_t control_port;
    uint16_t data_port;
    
    int control_socket;
    int data_socket;
    ConnectionState state;
    
    // Connection timing
    Timestamp connection_start;
    Timestamp handshake_complete;
    double connection_latency_ms;
    
    // Test metrics
    size_t bytes_transferred;
    size_t chunks_transferred;
    Timestamp test_start;
    double measured_throughput; // Mbps
    
    // Thread safety
    mutable std::mutex connection_mutex;
    std::atomic<bool> active;
    
    PeerConnection(const PeerInfo& peer)
        : peer_id(peer.id), address(peer.address), control_port(peer.control_port), data_port(peer.data_port)
        , control_socket(-1), data_socket(-1), state(ConnectionState::CONNECTING)
        , connection_latency_ms(0.0), bytes_transferred(0), chunks_transferred(0), measured_throughput(0.0)
        , active(false) {}
    
    ~PeerConnection() {
        cleanup();
    }
    
    void cleanup() {
        if (control_socket >= 0) {
            close(control_socket);
            control_socket = -1;
        }
        if (data_socket >= 0) {
            close(data_socket);
            data_socket = -1;
        }
        active = false;
    }
    
    bool isConnected() const {
        return state == ConnectionState::ESTABLISHED || state == ConnectionState::ACTIVE;
    }
};

// Result aggregation for multi-peer tests
struct MultiPeerResult {
    size_t total_peers_attempted;
    size_t successful_connections;
    size_t failed_connections;
    
    // Aggregate metrics
    double aggregate_upload_mbps;
    double aggregate_download_mbps;
    size_t total_bytes_transferred;
    double test_duration_seconds;
    
    // Per-peer results
    std::map<PeerId, double> peer_upload_speeds;   // Mbps per peer
    std::map<PeerId, double> peer_download_speeds; // Mbps per peer
    std::map<PeerId, double> peer_latencies;       // ms per peer
    
    // Performance analysis
    PeerId best_upload_peer;
    PeerId best_download_peer;
    double best_upload_speed;
    double best_download_speed;
    
    MultiPeerResult() 
        : total_peers_attempted(0), successful_connections(0), failed_connections(0)
        , aggregate_upload_mbps(0.0), aggregate_download_mbps(0.0), total_bytes_transferred(0)
        , test_duration_seconds(0.0), best_upload_speed(0.0), best_download_speed(0.0) {}
    
    void calculateAggregates() {
        // Calculate aggregate speeds
        aggregate_upload_mbps = 0.0;
        aggregate_download_mbps = 0.0;
        
        for (const auto& [peer_id, speed] : peer_upload_speeds) {
            aggregate_upload_mbps += speed;
        }
        
        for (const auto& [peer_id, speed] : peer_download_speeds) {
            aggregate_download_mbps += speed;
        }
        
        // Find best performers
        best_upload_speed = 0.0;
        best_download_speed = 0.0;
        
        for (const auto& [peer_id, speed] : peer_upload_speeds) {
            if (speed > best_upload_speed) {
                best_upload_speed = speed;
                best_upload_peer = peer_id;
            }
        }
        
        for (const auto& [peer_id, speed] : peer_download_speeds) {
            if (speed > best_download_speed) {
                best_download_speed = speed;
                best_download_peer = peer_id;
            }
        }
    }
};

class MultiPeerConnection {
private:
    std::vector<std::unique_ptr<PeerConnection>> connections_;
    std::map<PeerId, size_t> connection_index_map_;
    mutable std::mutex connections_mutex_;
    
    // Test coordination
    std::atomic<bool> test_active_;
    std::atomic<size_t> active_connections_;
    
    // Configuration
    size_t max_concurrent_connections_;
    int connection_timeout_ms_;
    
public:
    MultiPeerConnection(size_t max_connections = 10, int timeout_ms = 10000)
        : test_active_(false), active_connections_(0)
        , max_concurrent_connections_(max_connections), connection_timeout_ms_(timeout_ms) {}
    
    ~MultiPeerConnection() {
        disconnectAll();
    }
    
    // Establish connections to multiple peers simultaneously
    std::vector<PeerId> connectToPeers(const std::vector<PeerInfo>& peers) {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        
        std::vector<PeerId> successful_connections;
        std::vector<std::future<bool>> connection_futures;
        
        // Clear existing connections
        connections_.clear();
        connection_index_map_.clear();
        
        // Create connection objects
        for (const auto& peer : peers) {
            if (connections_.size() >= max_concurrent_connections_) {
                break; // Respect connection limit
            }
            
            auto connection = std::make_unique<PeerConnection>(peer);
            connection_index_map_[peer.id] = connections_.size();
            connections_.push_back(std::move(connection));
        }
        
        // Start parallel connection attempts
        for (size_t i = 0; i < connections_.size(); ++i) {
            connection_futures.push_back(
                std::async(std::launch::async, &MultiPeerConnection::establishConnection, this, i)
            );
        }
        
        // Wait for all connection attempts to complete
        for (size_t i = 0; i < connection_futures.size(); ++i) {
            try {
                bool success = connection_futures[i].get();
                if (success) {
                    successful_connections.push_back(connections_[i]->peer_id);
                    active_connections_++;
                }
            } catch (const std::exception& e) {
                // Connection failed
                connections_[i]->state = ConnectionState::TERMINATED;
            }
        }
        
        return successful_connections;
    }
    
    // Perform multi-peer upload test
    MultiPeerResult performUploadTest(int duration_seconds, size_t chunk_size_kb = 64) {
        MultiPeerResult result;
        result.total_peers_attempted = connections_.size();
        
        test_active_ = true;
        auto test_start = std::chrono::steady_clock::now();
        
        std::vector<std::future<void>> upload_futures;
        
        // Start upload tests on all active connections
        for (size_t i = 0; i < connections_.size(); ++i) {
            if (connections_[i]->isConnected()) {
                upload_futures.push_back(
                    std::async(std::launch::async, &MultiPeerConnection::performSingleUploadTest, 
                              this, i, duration_seconds, chunk_size_kb * 1024)
                );
            }
        }
        
        // Wait for all upload tests to complete
        for (auto& future : upload_futures) {
            try {
                future.get();
            } catch (const std::exception& e) {
                // Handle individual connection failures
            }
        }
        
        test_active_ = false;
        auto test_end = std::chrono::steady_clock::now();
        result.test_duration_seconds = std::chrono::duration<double>(test_end - test_start).count();
        
        // Aggregate results
        aggregateUploadResults(result);
        return result;
    }
    
    // Perform multi-peer download test  
    MultiPeerResult performDownloadTest(int duration_seconds, size_t chunk_size_kb = 64) {
        MultiPeerResult result;
        result.total_peers_attempted = connections_.size();
        
        test_active_ = true;
        auto test_start = std::chrono::steady_clock::now();
        
        std::vector<std::future<void>> download_futures;
        
        // Start download tests on all active connections
        for (size_t i = 0; i < connections_.size(); ++i) {
            if (connections_[i]->isConnected()) {
                download_futures.push_back(
                    std::async(std::launch::async, &MultiPeerConnection::performSingleDownloadTest,
                              this, i, duration_seconds, chunk_size_kb * 1024)
                );
            }
        }
        
        // Wait for all download tests to complete
        for (auto& future : download_futures) {
            try {
                future.get();
            } catch (const std::exception& e) {
                // Handle individual connection failures
            }
        }
        
        test_active_ = false;
        auto test_end = std::chrono::steady_clock::now();
        result.test_duration_seconds = std::chrono::duration<double>(test_end - test_start).count();
        
        // Aggregate results
        aggregateDownloadResults(result);
        return result;
    }
    
    // Get connection status
    std::vector<std::pair<PeerId, ConnectionState>> getConnectionStatus() const {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        
        std::vector<std::pair<PeerId, ConnectionState>> status;
        for (const auto& conn : connections_) {
            status.emplace_back(conn->peer_id, conn->state);
        }
        return status;
    }
    
    // Disconnect from all peers
    void disconnectAll() {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        
        test_active_ = false;
        
        for (auto& connection : connections_) {
            if (connection->isConnected()) {
                sendGoodbyeMessage(*connection);
            }
            connection->cleanup();
        }
        
        connections_.clear();
        connection_index_map_.clear();
        active_connections_ = 0;
    }
    
    size_t getActiveConnectionCount() const {
        return active_connections_;
    }

private:
    // Establish connection to a single peer
    bool establishConnection(size_t connection_index) {
        auto& connection = connections_[connection_index];
        connection->connection_start = std::chrono::steady_clock::now();
        
        try {
            // Create sockets
            connection->control_socket = socket(AF_INET, SOCK_STREAM, 0);
            connection->data_socket = socket(AF_INET, SOCK_STREAM, 0);
            
            if (connection->control_socket < 0 || connection->data_socket < 0) {
                return false;
            }
            
            // Set socket options
            int flag = 1;
            setsockopt(connection->data_socket, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
            
            // Set socket buffers
            int bufsize = 4 * 1024 * 1024; // 4MB
            setsockopt(connection->data_socket, SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
            setsockopt(connection->data_socket, SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
            
            // Connect to control plane
            struct sockaddr_in control_addr = {};
            control_addr.sin_family = AF_INET;
            control_addr.sin_port = htons(connection->control_port);
            inet_pton(AF_INET, connection->address.c_str(), &control_addr.sin_addr);
            
            if (::connect(connection->control_socket, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
                return false;
            }
            
            // Connect to data plane
            struct sockaddr_in data_addr = {};
            data_addr.sin_family = AF_INET;
            data_addr.sin_port = htons(connection->data_port);
            inet_pton(AF_INET, connection->address.c_str(), &data_addr.sin_addr);
            
            if (::connect(connection->data_socket, (struct sockaddr*)&data_addr, sizeof(data_addr)) < 0) {
                return false;
            }
            
            // Perform handshake
            if (!performHandshake(*connection)) {
                return false;
            }
            
            connection->handshake_complete = std::chrono::steady_clock::now();
            connection->connection_latency_ms = std::chrono::duration<double, std::milli>(
                connection->handshake_complete - connection->connection_start).count();
            
            connection->state = ConnectionState::ESTABLISHED;
            connection->active = true;
            
            return true;
            
        } catch (const std::exception& e) {
            connection->cleanup();
            return false;
        }
    }
    
    // Perform HELLO handshake with a peer
    bool performHandshake(PeerConnection& connection) {
        // Send HELLO message
        std::string hello_payload = R"({
            "client_id": "multi_peer_speedtest_client",
            "version": "2.0", 
            "capabilities": {
                "max_upload_chunk_size": 1048576,
                "max_download_chunk_size": 1048576,
                "concurrent_connections": 1,
                "test_types": ["upload", "download"],
                "multi_peer": true
            }
        })";
        
        uint8_t header[11];
        uint32_t total_length = 11 + hello_payload.length();
        header[0] = 0x01; // HELLO
        *(uint32_t*)&header[1] = htonl(total_length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(1); // Sequence
        
        if (send(connection.control_socket, header, 11, 0) != 11) {
            return false;
        }
        if (send(connection.control_socket, hello_payload.c_str(), hello_payload.length(), 0) != 
            static_cast<ssize_t>(hello_payload.length())) {
            return false;
        }
        
        // Receive HELLO response
        uint8_t response[1024];
        ssize_t received = recv(connection.control_socket, response, sizeof(response), 0);
        
        return received > 11; // Basic validation
    }
    
    // Send upload request to a peer
    bool sendUploadRequest(PeerConnection& connection, int duration_seconds, size_t chunk_size) {
        size_t estimated_bytes = (100 * 1000000 / 8) * duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string upload_request = R"({
            "session_id": "multi_upload_)" + connection.peer_id + "_" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(duration_seconds) + R"(,
            "test_type": "upload"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + upload_request.length();
        header[0] = 0x02; // UPLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20;
        header[6] = 0x00;
        *(uint32_t*)&header[7] = htonl(2);
        
        if (send(connection.control_socket, header, 11, 0) != 11) {
            return false;
        }
        if (send(connection.control_socket, upload_request.c_str(), upload_request.length(), 0) != 
            static_cast<ssize_t>(upload_request.length())) {
            return false;
        }
        
        // Wait for confirmation
        uint8_t response[1024];
        ssize_t received = recv(connection.control_socket, response, sizeof(response), 0);
        
        return received > 11;
    }
    
    // Send download request to a peer  
    bool sendDownloadRequest(PeerConnection& connection, int duration_seconds, size_t chunk_size) {
        size_t estimated_bytes = (100 * 1000000 / 8) * duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string download_request = R"({
            "session_id": "multi_download_)" + connection.peer_id + "_" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(duration_seconds) + R"(,
            "test_type": "download"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + download_request.length();
        header[0] = 0x05; // DOWNLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20;
        header[6] = 0x00;
        *(uint32_t*)&header[7] = htonl(3);
        
        if (send(connection.control_socket, header, 11, 0) != 11) {
            return false;
        }
        if (send(connection.control_socket, download_request.c_str(), download_request.length(), 0) != 
            static_cast<ssize_t>(download_request.length())) {
            return false;
        }
        
        // Wait for confirmation
        uint8_t response[1024];
        ssize_t received = recv(connection.control_socket, response, sizeof(response), 0);
        
        return received > 11;
    }
    
    // Perform upload test on a single connection
    void performSingleUploadTest(size_t connection_index, int duration_seconds, size_t chunk_size) {
        auto& connection = connections_[connection_index];
        
        if (!sendUploadRequest(*connection, duration_seconds, chunk_size)) {
            connection->state = ConnectionState::DEGRADED;
            return;
        }
        
        // Generate test data
        std::vector<uint8_t> chunk_data(chunk_size);
        for (size_t i = 0; i < chunk_size; ++i) {
            chunk_data[i] = (uint8_t)(i & 0xFF);
        }
        
        connection->test_start = std::chrono::steady_clock::now();
        connection->bytes_transferred = 0;
        connection->chunks_transferred = 0;
        
        // Upload data for specified duration
        auto end_time = connection->test_start + std::chrono::seconds(duration_seconds);
        
        while (std::chrono::steady_clock::now() < end_time && test_active_) {
            ssize_t sent = send(connection->data_socket, chunk_data.data(), chunk_size, 0);
            if (sent != static_cast<ssize_t>(chunk_size)) {
                break;
            }
            
            connection->bytes_transferred += sent;
            connection->chunks_transferred++;
        }
        
        // Calculate throughput
        auto test_end = std::chrono::steady_clock::now();
        double duration = std::chrono::duration<double>(test_end - connection->test_start).count();
        connection->measured_throughput = (connection->bytes_transferred * 8.0 / 1000000.0) / duration;
        
        connection->state = ConnectionState::ACTIVE;
    }
    
    // Perform download test on a single connection
    void performSingleDownloadTest(size_t connection_index, int duration_seconds, size_t chunk_size) {
        auto& connection = connections_[connection_index];
        
        if (!sendDownloadRequest(*connection, duration_seconds, chunk_size)) {
            connection->state = ConnectionState::DEGRADED;
            return;
        }
        
        // Prepare receive buffer
        std::vector<uint8_t> recv_buffer(chunk_size * 2);
        
        connection->test_start = std::chrono::steady_clock::now();
        connection->bytes_transferred = 0;
        connection->chunks_transferred = 0;
        
        // Receive data for specified duration
        auto end_time = connection->test_start + std::chrono::seconds(duration_seconds);
        
        while (std::chrono::steady_clock::now() < end_time && test_active_) {
            ssize_t received = recv(connection->data_socket, recv_buffer.data(), recv_buffer.size(), 0);
            if (received <= 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                continue;
            }
            
            connection->bytes_transferred += received;
            connection->chunks_transferred++;
        }
        
        // Calculate throughput
        auto test_end = std::chrono::steady_clock::now();
        double duration = std::chrono::duration<double>(test_end - connection->test_start).count();
        connection->measured_throughput = (connection->bytes_transferred * 8.0 / 1000000.0) / duration;
        
        connection->state = ConnectionState::ACTIVE;
    }
    
    // Send GOODBYE message to a peer
    void sendGoodbyeMessage(PeerConnection& connection) {
        std::string goodbye = R"({"reason": "multi_peer_test_complete"})";
        uint8_t header[11];
        uint32_t length = 11 + goodbye.length();
        header[0] = 0x04; // GOODBYE
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20;
        header[6] = 0x00;
        *(uint32_t*)&header[7] = htonl(4);
        
        send(connection.control_socket, header, 11, 0);
        send(connection.control_socket, goodbye.c_str(), goodbye.length(), 0);
    }
    
    // Aggregate upload results from all connections
    void aggregateUploadResults(MultiPeerResult& result) {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        
        for (const auto& connection : connections_) {
            if (connection->state == ConnectionState::ACTIVE) {
                result.successful_connections++;
                result.peer_upload_speeds[connection->peer_id] = connection->measured_throughput;
                result.peer_latencies[connection->peer_id] = connection->connection_latency_ms;
                result.total_bytes_transferred += connection->bytes_transferred;
            } else {
                result.failed_connections++;
            }
        }
        
        result.calculateAggregates();
    }
    
    // Aggregate download results from all connections
    void aggregateDownloadResults(MultiPeerResult& result) {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        
        for (const auto& connection : connections_) {
            if (connection->state == ConnectionState::ACTIVE) {
                result.successful_connections++;
                result.peer_download_speeds[connection->peer_id] = connection->measured_throughput;
                result.peer_latencies[connection->peer_id] = connection->connection_latency_ms;
                result.total_bytes_transferred += connection->bytes_transferred;
            } else {
                result.failed_connections++;
            }
        }
        
        result.calculateAggregates();
    }
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_MULTI_PEER_CONNECTION_H