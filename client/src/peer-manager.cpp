#include "peer-manager.h"
#include "control-protocol.h"
#include "data-transfer-engine.h"
#include "peer-selection.h"
#include "throughput-aggregator.h"
#include "protocol-handler.h"

#include <iostream>
#include <sstream>
#include <random>
#include <algorithm>
#include <cstring>

// Socket headers
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>

namespace speedtest {

PeerManager::PeerManager(const Config& config)
    : config_(config)
    , running_(false)
    , stopping_(false)
    , active_connections_(0) {
}

PeerManager::~PeerManager() {
    stop();
}

bool PeerManager::initialize() {
    try {
        // Initialize components
        control_protocol_ = std::make_unique<ControlProtocol>();
        data_engine_ = std::make_unique<DataTransferEngine>();
        peer_selection_ = std::make_unique<PeerSelection>();
        throughput_aggregator_ = std::make_unique<ThroughputAggregator>();
        protocol_handler_ = std::make_unique<ProtocolHandler>();

        std::cout << "PeerManager initialized successfully" << std::endl;
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Failed to initialize PeerManager: " << e.what() << std::endl;
        return false;
    }
}

bool PeerManager::start() {
    if (running_.load()) {
        std::cerr << "PeerManager already running" << std::endl;
        return false;
    }

    running_ = true;
    stopping_ = false;

    // Start worker threads
    main_thread_ = std::make_unique<std::thread>(&PeerManager::mainLoop, this);
    selection_thread_ = std::make_unique<std::thread>(&PeerManager::selectionLoop, this);
    monitoring_thread_ = std::make_unique<std::thread>(&PeerManager::monitoringLoop, this);

    std::cout << "PeerManager started" << std::endl;
    return true;
}

void PeerManager::stop() {
    if (!running_.load()) {
        return;
    }

    std::cout << "Stopping PeerManager..." << std::endl;

    stopping_ = true;
    running_ = false;

    // Wake up waiting threads
    cv_.notify_all();

    // Close all connections
    {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        for (auto& pair : connections_) {
            closeConnection(pair.second.get());
        }
        connections_.clear();
    }

    // Join worker threads
    if (main_thread_ && main_thread_->joinable()) {
        main_thread_->join();
    }
    if (selection_thread_ && selection_thread_->joinable()) {
        selection_thread_->join();
    }
    if (monitoring_thread_ && monitoring_thread_->joinable()) {
        monitoring_thread_->join();
    }

    std::cout << "PeerManager stopped" << std::endl;
}

bool PeerManager::connectToServer(const std::string& address, uint16_t control_port, uint16_t data_port) {
    PeerInfo server_peer;
    server_peer.id = "server_" + address + "_" + std::to_string(control_port);
    server_peer.address = address;
    server_peer.control_port = control_port;
    server_peer.data_port = data_port;
    server_peer.estimated_throughput = 0.0;
    server_peer.reliability_score = 1.0;
    server_peer.last_seen = std::chrono::steady_clock::now();

    // Establish connection
    if (!establishConnection(server_peer)) {
        return false;
    }

    // Wait for authentication to complete by checking connection state
    const int auth_timeout_ms = 5000;
    auto start_time = std::chrono::steady_clock::now();
    
    // Find the connection we just established
    PeerConnection* connection = nullptr;
    {
        std::lock_guard<std::mutex> lock(connections_mutex_);
        auto it = connections_.find(server_peer.id);
        if (it != connections_.end()) {
            connection = it->second.get();
        }
    }
    
    if (!connection) {
        std::cerr << "Could not find established connection" << std::endl;
        return false;
    }
    
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - start_time).count() < auth_timeout_ms) {
        
        if (connection->state == ConnectionState::ACTIVE) {
            std::cout << "Authentication completed successfully" << std::endl;
            return true;
        }
        
        if (connection->state == ConnectionState::TERMINATED) {
            std::cerr << "Connection terminated during authentication" << std::endl;
            return false;
        }
        
        // Small delay to avoid busy waiting
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    
    std::cerr << "Authentication timeout - server connection failed" << std::endl;
    return false;
}

bool PeerManager::connectToPeers(const std::vector<PeerInfo>& peers) {
    if (peers.empty()) {
        std::cerr << "No peers provided" << std::endl;
        return false;
    }

    size_t successful_connections = 0;
    size_t target_connections = std::min(peers.size(), config_.target_peers);

    for (size_t i = 0; i < target_connections && active_connections_ < config_.max_peers; ++i) {
        if (establishConnection(peers[i])) {
            successful_connections++;
        }

        // Small delay between connections to avoid overwhelming the network
        if (i < target_connections - 1) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    std::cout << "Connected to " << successful_connections << " out of "
              << target_connections << " peers" << std::endl;

    return successful_connections > 0;
}

bool PeerManager::establishConnection(const PeerInfo& peer) {
    std::lock_guard<std::mutex> lock(connections_mutex_);

    // Check if already connected
    if (connections_.find(peer.id) != connections_.end()) {
        std::cout << "Already connected to peer: " << peer.id << std::endl;
        return true;
    }

    // Check connection limit
    if (active_connections_ >= config_.max_peers) {
        std::cerr << "Maximum peer connections reached" << std::endl;
        return false;
    }

    auto connection = std::make_unique<PeerConnection>();
    connection->peer_id = peer.id;
    connection->address = peer.address;
    connection->control_port = peer.control_port;
    connection->data_port = peer.data_port;
    connection->state = ConnectionState::CONNECTING;
    connection->active = true;
    connection->last_activity = std::chrono::steady_clock::now();

    // Create and connect control socket
    if (!createSocket(connection->control_socket)) {
        std::cerr << "Failed to create control socket for peer: " << peer.id << std::endl;
        return false;
    }

    if (!connectSocket(connection->control_socket, peer.address, peer.control_port)) {
        std::cerr << "Failed to connect control socket to peer: " << peer.id << std::endl;
        close(connection->control_socket);
        return false;
    }

    configureSocket(connection->control_socket, false);

    // Create and connect data socket
    if (!createSocket(connection->data_socket)) {
        std::cerr << "Failed to create data socket for peer: " << peer.id << std::endl;
        close(connection->control_socket);
        return false;
    }

    if (!connectSocket(connection->data_socket, peer.address, peer.data_port)) {
        std::cerr << "Failed to connect data socket to peer: " << peer.id << std::endl;
        close(connection->control_socket);
        close(connection->data_socket);
        return false;
    }

    configureSocket(connection->data_socket, true);

    // Update state
    connection->state = ConnectionState::ESTABLISHED;
    active_connections_++;

    // Start connection threads
    PeerConnection* conn_ptr = connection.get();
    connection->control_thread = std::make_unique<std::thread>(
        &PeerManager::handleControlConnection, this, conn_ptr);
    connection->data_thread = std::make_unique<std::thread>(
        &PeerManager::handleDataConnection, this, conn_ptr);

    // Store connection
    connections_[peer.id] = std::move(connection);

    std::cout << "Established connection to peer: " << peer.id << std::endl;

    // Notify callback
    ConnectionStats stats;
    stats.id = generateConnectionId();
    stats.peer_id = peer.id;
    stats.state = ConnectionState::ESTABLISHED;
    stats.established_at = std::chrono::steady_clock::now();
    stats.last_activity = stats.established_at;
    stats.retry_count = 0;
    stats.last_error = ErrorCode::SUCCESS;

    notifyConnectionChange(stats);

    return true;
}

bool PeerManager::createSocket(int& socket_fd) {
    socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd < 0) {
        std::cerr << "Failed to create socket: " << strerror(errno) << std::endl;
        return false;
    }
    return true;
}

bool PeerManager::connectSocket(int socket_fd, const std::string& address, uint16_t port) {
    struct sockaddr_in server_addr;
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);

    if (inet_pton(AF_INET, address.c_str(), &server_addr.sin_addr) <= 0) {
        std::cerr << "Invalid address: " << address << std::endl;
        return false;
    }

    // Set socket to non-blocking for timeout control
    int flags = fcntl(socket_fd, F_GETFL, 0);
    fcntl(socket_fd, F_SETFL, flags | O_NONBLOCK);

    int result = connect(socket_fd, (struct sockaddr*)&server_addr, sizeof(server_addr));
    if (result < 0 && errno != EINPROGRESS) {
        std::cerr << "Connect failed: " << strerror(errno) << std::endl;
        return false;
    }

    // Wait for connection with timeout
    struct pollfd pfd;
    pfd.fd = socket_fd;
    pfd.events = POLLOUT;

    int poll_result = poll(&pfd, 1, config_.connection_timeout_ms);
    if (poll_result <= 0) {
        std::cerr << "Connection timeout or error" << std::endl;
        return false;
    }

    // Check if connection succeeded
    int error = 0;
    socklen_t len = sizeof(error);
    if (getsockopt(socket_fd, SOL_SOCKET, SO_ERROR, &error, &len) < 0 || error != 0) {
        std::cerr << "Connection failed: " << strerror(error) << std::endl;
        return false;
    }

    // Set back to blocking mode
    fcntl(socket_fd, F_SETFL, flags);

    return true;
}

void PeerManager::configureSocket(int socket_fd, bool is_data_socket) {
    int flag = 1;

    // Disable Nagle's algorithm for low latency
    setsockopt(socket_fd, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

    // Enable keep-alive
    setsockopt(socket_fd, SOL_SOCKET, SO_KEEPALIVE, &flag, sizeof(flag));

    // Set socket buffer sizes for data sockets
    if (is_data_socket) {
        int buffer_size = 1048576; // 1MB
        setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, &buffer_size, sizeof(buffer_size));
        setsockopt(socket_fd, SOL_SOCKET, SO_SNDBUF, &buffer_size, sizeof(buffer_size));
    }

    // Set socket timeout
    struct timeval timeout;
    timeout.tv_sec = (is_data_socket ? DATA_TRANSFER_TIMEOUT_MS : CONTROL_MSG_TIMEOUT_MS) / 1000;
    timeout.tv_usec = ((is_data_socket ? DATA_TRANSFER_TIMEOUT_MS : CONTROL_MSG_TIMEOUT_MS) % 1000) * 1000;

    setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(socket_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
}

void PeerManager::handleControlConnection(PeerConnection* connection) {
    std::cout << "Control thread started for peer: " << connection->peer_id << std::endl;

    // Initialize protocol handler for this connection
    if (!protocol_handler_->initialize(connection->control_socket)) {
        std::cerr << "Failed to initialize protocol handler for peer: " << connection->peer_id << std::endl;
        connection->active = false;
        return;
    }

    // Set up callbacks for this connection
    protocol_handler_->setAuthenticatedCallback([connection](const std::string& server_id, int peer_count) {
        std::cout << "Authenticated with " << connection->peer_id << " (server: " << server_id << ", peers: " << peer_count << ")" << std::endl;
        connection->state = ConnectionState::ACTIVE;
        // Note: Peer discovery will be handled separately via discoverPeers() call
    });

    protocol_handler_->setErrorCallback([connection](ErrorCode error, const std::string& message) {
        std::cerr << "Protocol error for " << connection->peer_id << ": " << static_cast<int>(error) << " - " << message << std::endl;
        connection->state = ConnectionState::TERMINATED;
    });

    // Perform HELLO handshake
    std::string client_id = "client_" + connection->peer_id;
    if (!protocol_handler_->sendHelloAndWait(client_id, 10000)) {
        std::cerr << "HELLO handshake failed for peer: " << connection->peer_id << std::endl;
        connection->active = false;
        protocol_handler_->shutdown();
        return;
    }

    // Main protocol loop - let ProtocolHandler manage the connection
    while (connection->active.load() && running_.load() && protocol_handler_->isConnected()) {
        // Update last activity based on protocol handler state
        connection->last_activity = std::chrono::steady_clock::now();

        // Check for timeout
        auto now = std::chrono::steady_clock::now();
        auto idle_time = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - connection->last_activity).count();

        if (idle_time > KEEPALIVE_INTERVAL_MS * 2) {
            std::cerr << "Control connection timeout for peer: " << connection->peer_id << std::endl;
            break;
        }

        // Small delay to avoid busy waiting
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    // Clean shutdown
    protocol_handler_->sendGoodbye("connection_closing");
    protocol_handler_->shutdown();
    connection->active = false;
    std::cout << "Control thread ending for peer: " << connection->peer_id << std::endl;
}

void PeerManager::handleDataConnection(PeerConnection* connection) {
    std::cout << "Data thread started for peer: " << connection->peer_id << std::endl;

    // Basic data loop (placeholder)
    std::vector<uint8_t> buffer(DEFAULT_CHUNK_SIZE);
    while (connection->active.load() && running_.load()) {
        ssize_t bytes_received = recv(connection->data_socket, buffer.data(), buffer.size(), 0);

        if (bytes_received > 0) {
            connection->last_activity = std::chrono::steady_clock::now();

            // Update metrics
            connection->metrics.bytes_transferred += bytes_received;
            connection->metrics.chunks_transferred++;

            // Process data (placeholder)
            std::cout << "Data received from " << connection->peer_id
                     << ": " << bytes_received << " bytes" << std::endl;

            // Echo back for now
            send(connection->data_socket, buffer.data(), bytes_received, 0);
        } else if (bytes_received == 0) {
            // Connection closed by peer
            std::cout << "Data connection closed by peer: " << connection->peer_id << std::endl;
            break;
        } else {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::cerr << "Data recv error for peer " << connection->peer_id
                         << ": " << strerror(errno) << std::endl;
                break;
            }
        }
    }

    connection->active = false;
    std::cout << "Data thread ending for peer: " << connection->peer_id << std::endl;
}

void PeerManager::closeConnection(PeerConnection* connection) {
    if (!connection) return;

    connection->active = false;
    connection->state = ConnectionState::TERMINATING;

    // Close sockets
    if (connection->control_socket >= 0) {
        shutdown(connection->control_socket, SHUT_RDWR);
        close(connection->control_socket);
        connection->control_socket = -1;
    }

    if (connection->data_socket >= 0) {
        shutdown(connection->data_socket, SHUT_RDWR);
        close(connection->data_socket);
        connection->data_socket = -1;
    }

    // Wait for threads to finish
    if (connection->control_thread && connection->control_thread->joinable()) {
        connection->control_thread->join();
    }

    if (connection->data_thread && connection->data_thread->joinable()) {
        connection->data_thread->join();
    }

    connection->state = ConnectionState::TERMINATED;
    active_connections_--;
}

void PeerManager::mainLoop() {
    std::cout << "Main loop started" << std::endl;

    while (running_.load()) {
        std::unique_lock<std::mutex> lock(cv_mutex_);
        cv_.wait_for(lock, std::chrono::seconds(1), [this] {
            return !running_.load() || stopping_.load();
        });

        if (!running_.load()) break;

        // Periodic maintenance tasks
        // TODO: Implement connection health checks, statistics updates, etc.
    }

    std::cout << "Main loop ended" << std::endl;
}

void PeerManager::selectionLoop() {
    std::cout << "Selection loop started" << std::endl;

    while (running_.load()) {
        std::unique_lock<std::mutex> lock(cv_mutex_);
        cv_.wait_for(lock, std::chrono::milliseconds(config_.optimistic_choking_interval_ms),
                    [this] { return !running_.load() || stopping_.load(); });

        if (!running_.load()) break;

        if (config_.enable_optimistic_choking) {
            performOptimisticChoking();
        }
    }

    std::cout << "Selection loop ended" << std::endl;
}

void PeerManager::monitoringLoop() {
    std::cout << "Monitoring loop started" << std::endl;

    while (running_.load()) {
        std::unique_lock<std::mutex> lock(cv_mutex_);
        cv_.wait_for(lock, std::chrono::seconds(5), [this] {
            return !running_.load() || stopping_.load();
        });

        if (!running_.load()) break;

        // Collect and aggregate metrics
        PerformanceMetrics aggregated = getAggregatedMetrics();
        notifyMetrics(aggregated);
    }

    std::cout << "Monitoring loop ended" << std::endl;
}

void PeerManager::performOptimisticChoking() {
    // Placeholder for optimistic choking algorithm
    std::cout << "Performing optimistic choking evaluation..." << std::endl;

    // TODO: Implement actual algorithm
    // 1. Analyze current peer performance
    // 2. Identify underperforming peers
    // 3. Select new peers to test
    // 4. Replace poor performers
}

size_t PeerManager::getActiveConnectionCount() const {
    return active_connections_.load();
}

std::vector<ConnectionStats> PeerManager::getConnectionStats() const {
    std::lock_guard<std::mutex> lock(connections_mutex_);
    std::vector<ConnectionStats> stats;

    for (const auto& pair : connections_) {
        const auto& conn = pair.second;
        ConnectionStats stat;
        stat.id = generateConnectionId();
        stat.peer_id = conn->peer_id;
        stat.state = conn->state;
        stat.metrics = conn->metrics;
        stat.established_at = std::chrono::steady_clock::now(); // Placeholder
        stat.last_activity = conn->last_activity;
        stat.retry_count = 0;
        stat.last_error = ErrorCode::SUCCESS;
        stats.push_back(stat);
    }

    return stats;
}

PerformanceMetrics PeerManager::getAggregatedMetrics() const {
    std::lock_guard<std::mutex> lock(connections_mutex_);
    PerformanceMetrics aggregated = {};

    size_t active_count = 0;
    for (const auto& pair : connections_) {
        const auto& conn = pair.second;
        if (conn->state == ConnectionState::ACTIVE || conn->state == ConnectionState::ESTABLISHED) {
            aggregated.bytes_transferred += conn->metrics.bytes_transferred;
            aggregated.chunks_transferred += conn->metrics.chunks_transferred;
            aggregated.throughput += conn->metrics.throughput;
            active_count++;
        }
    }

    // Average metrics
    if (active_count > 0) {
        aggregated.success_rate = 1.0; // Placeholder
        aggregated.packet_loss_rate = 0.0; // Placeholder
    }

    aggregated.timestamp = std::chrono::steady_clock::now();
    return aggregated;
}

void PeerManager::setConnectionCallback(ConnectionCallback callback) {
    connection_callback_ = callback;
}

void PeerManager::setErrorCallback(ErrorCallback callback) {
    error_callback_ = callback;
}

void PeerManager::setMetricsCallback(MetricsCallback callback) {
    metrics_callback_ = callback;
}

void PeerManager::notifyConnectionChange(const ConnectionStats& stats) {
    if (connection_callback_) {
        connection_callback_(stats);
    }
}

void PeerManager::notifyError(const PeerId& peer_id, ErrorCode error) {
    if (error_callback_) {
        error_callback_(peer_id, error);
    }
}

void PeerManager::notifyMetrics(const PerformanceMetrics& metrics) {
    if (metrics_callback_) {
        metrics_callback_(metrics);
    }
}

ConnectionId PeerManager::generateConnectionId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);

    std::stringstream ss;
    ss << "conn_" << std::chrono::steady_clock::now().time_since_epoch().count() << "_";

    for (int i = 0; i < 8; ++i) {
        ss << std::hex << dis(gen);
    }

    return ss.str();
}

void PeerManager::runSpeedTest(int duration_seconds) {
    std::cout << "Starting speed test for " << duration_seconds << " seconds..." << std::endl;

    // Run download test
    auto download_result = runDownloadTest();
    (void)download_result; // Suppress unused warning

    // Brief pause
    std::this_thread::sleep_for(std::chrono::seconds(1));

    // Run upload test
    auto upload_result = runUploadTest();
    (void)upload_result; // Suppress unused warning

    // Report final metrics
    PerformanceMetrics final_metrics = getAggregatedMetrics();
    std::cout << "Speed test complete. Aggregate throughput: "
              << (final_metrics.throughput * 8.0 / 1000000.0) << " Mbps" << std::endl;
}

SpeedTestResult PeerManager::runDownloadTest() {
    std::cout << "Running download test..." << std::endl;
    
    SpeedTestResult result;
    
    try {
        // Phase 4.5: Real multi-peer download test
        // First, get the list of available peers
        std::vector<PeerInfo> test_peers;
        
        // Use discovered peers if available
        {
            std::lock_guard<std::mutex> lock(available_peers_mutex_);
            if (!available_peers_.empty()) {
                // Select up to target_peers for testing
                size_t peer_count = std::min(available_peers_.size(), config_.target_peers);
                for (size_t i = 0; i < peer_count; ++i) {
                    test_peers.push_back(available_peers_[i]);
                }
            }
        }
        
        if (test_peers.empty()) {
            // Fallback: use server as single peer for testing
            PeerInfo server_peer;
            server_peer.id = "server_localhost";
            server_peer.address = "127.0.0.1";
            server_peer.control_port = config_.control_port;
            server_peer.data_port = config_.data_port;
            test_peers.push_back(server_peer);
        }
        
        // Run actual multi-peer download test
        auto start_time = std::chrono::steady_clock::now();
        size_t total_bytes = 0;
        
        // Download from each peer in parallel
        std::vector<std::thread> download_threads;
        std::mutex result_mutex;
        
        for (const auto& peer : test_peers) {
            download_threads.emplace_back([this, &peer, &total_bytes, &result_mutex]() {
                size_t peer_bytes = downloadFromSinglePeer(peer, 2000); // 2 second test per peer
                std::lock_guard<std::mutex> lock(result_mutex);
                total_bytes += peer_bytes;
            });
        }
        
        // Wait for all downloads to complete
        for (auto& thread : download_threads) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        
        auto end_time = std::chrono::steady_clock::now();
        
        // Calculate results
        result.total_bytes = total_bytes;
        result.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            end_time - start_time).count();
        result.active_connections = test_peers.size();
        
        if (result.duration_ms > 0) {
            result.total_throughput = static_cast<double>(result.total_bytes) / 
                                    (result.duration_ms / 1000.0);
        }
        
        std::cout << "Download test completed: " << (result.total_throughput * 8.0 / 1000000.0) 
                  << " Mbps across " << result.active_connections << " peers" << std::endl;
                  
    } catch (const std::exception& e) {
        std::cerr << "Download test failed: " << e.what() << std::endl;
    }
    
    return result;
}

SpeedTestResult PeerManager::runUploadTest() {
    std::cout << "Running upload test..." << std::endl;
    
    SpeedTestResult result;
    
    try {
        // Phase 4.5: Real multi-peer upload test
        std::vector<PeerInfo> test_peers;
        
        // Use discovered peers if available
        {
            std::lock_guard<std::mutex> lock(available_peers_mutex_);
            if (!available_peers_.empty()) {
                size_t peer_count = std::min(available_peers_.size(), config_.target_peers);
                for (size_t i = 0; i < peer_count; ++i) {
                    test_peers.push_back(available_peers_[i]);
                }
            }
        }
        
        if (test_peers.empty()) {
            // Fallback: use server as single peer
            PeerInfo server_peer;
            server_peer.id = "server_localhost";
            server_peer.address = "127.0.0.1";
            server_peer.control_port = config_.control_port;
            server_peer.data_port = config_.data_port;
            test_peers.push_back(server_peer);
        }
        
        // Run actual multi-peer upload test
        auto start_time = std::chrono::steady_clock::now();
        size_t total_bytes = 0;
        
        // Upload to each peer in parallel
        std::vector<std::thread> upload_threads;
        std::mutex result_mutex;
        
        for (const auto& peer : test_peers) {
            upload_threads.emplace_back([this, &peer, &total_bytes, &result_mutex]() {
                size_t peer_bytes = uploadToSinglePeer(peer, 2000); // 2 second test per peer
                std::lock_guard<std::mutex> lock(result_mutex);
                total_bytes += peer_bytes;
            });
        }
        
        // Wait for all uploads to complete
        for (auto& thread : upload_threads) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        
        auto end_time = std::chrono::steady_clock::now();
        
        // Calculate results
        result.total_bytes = total_bytes;
        result.duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            end_time - start_time).count();
        result.active_connections = test_peers.size();
        
        if (result.duration_ms > 0) {
            result.total_throughput = static_cast<double>(result.total_bytes) / 
                                    (result.duration_ms / 1000.0);
        }
        
        std::cout << "Upload test completed: " << (result.total_throughput * 8.0 / 1000000.0) 
                  << " Mbps across " << result.active_connections << " peers" << std::endl;
                  
    } catch (const std::exception& e) {
        std::cerr << "Upload test failed: " << e.what() << std::endl;
    }
    
    return result;
}

// DEPRECATED: Single server connection deprecated in client-centric architecture
// Use addPeers() and connectToMultipleServers() instead

// Phase 4.5: Helper method for single peer download
size_t PeerManager::downloadFromSinglePeer(const PeerInfo& peer, int duration_ms) {
    size_t bytes_transferred = 0;
    
    try {
        // Create data connection to peer
        int data_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (data_socket < 0) {
            return 0;
        }
        
        struct sockaddr_in peer_addr;
        memset(&peer_addr, 0, sizeof(peer_addr));
        peer_addr.sin_family = AF_INET;
        peer_addr.sin_port = htons(peer.data_port);
        
        if (inet_pton(AF_INET, peer.address.c_str(), &peer_addr.sin_addr) <= 0) {
            close(data_socket);
            return 0;
        }
        
        if (connect(data_socket, (struct sockaddr*)&peer_addr, sizeof(peer_addr)) < 0) {
            close(data_socket);
            return 0;
        }
        
        // Configure socket for performance
        configureSocket(data_socket, true);
        
        // Download data for specified duration
        auto start_time = std::chrono::steady_clock::now();
        auto end_time = start_time + std::chrono::milliseconds(duration_ms);
        
        std::vector<uint8_t> buffer(DEFAULT_CHUNK_SIZE);
        
        while (std::chrono::steady_clock::now() < end_time) {
            ssize_t bytes_received = recv(data_socket, buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (bytes_received > 0) {
                bytes_transferred += bytes_received;
                
                // Data could be processed through data engine here if needed
            } else if (bytes_received == 0) {
                // Connection closed
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                // Real error
                break;
            }
            
            // Small delay to avoid busy waiting
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        
        close(data_socket);
        
    } catch (const std::exception& e) {
        std::cerr << "Download from " << peer.id << " failed: " << e.what() << std::endl;
    }
    
    return bytes_transferred;
}

// Phase 4.5: Helper method for single peer upload
size_t PeerManager::uploadToSinglePeer(const PeerInfo& peer, int duration_ms) {
    size_t bytes_transferred = 0;
    
    try {
        // Create data connection to peer
        int data_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (data_socket < 0) {
            return 0;
        }
        
        struct sockaddr_in peer_addr;
        memset(&peer_addr, 0, sizeof(peer_addr));
        peer_addr.sin_family = AF_INET;
        peer_addr.sin_port = htons(peer.data_port);
        
        if (inet_pton(AF_INET, peer.address.c_str(), &peer_addr.sin_addr) <= 0) {
            close(data_socket);
            return 0;
        }
        
        if (connect(data_socket, (struct sockaddr*)&peer_addr, sizeof(peer_addr)) < 0) {
            close(data_socket);
            return 0;
        }
        
        // Configure socket for performance
        configureSocket(data_socket, true);
        
        // Upload data for specified duration
        auto start_time = std::chrono::steady_clock::now();
        auto end_time = start_time + std::chrono::milliseconds(duration_ms);
        
        // Generate test data
        std::vector<uint8_t> buffer(DEFAULT_CHUNK_SIZE);
        for (size_t i = 0; i < buffer.size(); ++i) {
            buffer[i] = static_cast<uint8_t>(i % 256);
        }
        
        while (std::chrono::steady_clock::now() < end_time) {
            ssize_t bytes_sent = send(data_socket, buffer.data(), buffer.size(), MSG_DONTWAIT);
            if (bytes_sent > 0) {
                bytes_transferred += bytes_sent;
                
                // Data could be tracked through data engine here if needed
            } else if (bytes_sent == 0) {
                // Connection closed
                break;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK) {
                // Real error
                break;
            }
            
            // Small delay to avoid busy waiting
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        
        close(data_socket);
        
    } catch (const std::exception& e) {
        std::cerr << "Upload to " << peer.id << " failed: " << e.what() << std::endl;
    }
    
    return bytes_transferred;
}

// DEPRECATED: Server-based peer discovery removed in client-centric architecture
// Use addPeers() with external peer source instead


// New API: Bulk peer addition for client-centric architecture
bool PeerManager::addPeers(const std::vector<std::pair<std::string, int>>& peers) {
    if (peers.empty()) {
        std::cerr << "No peers provided to addPeers" << std::endl;
        return false;
    }

    std::vector<PeerInfo> peer_infos;
    peer_infos.reserve(peers.size());
    
    // Convert address:port pairs to PeerInfo structures
    for (size_t i = 0; i < peers.size(); ++i) {
        const auto& peer = peers[i];
        PeerInfo info;
        
        // Generate unique peer ID
        std::ostringstream id_stream;
        id_stream << "peer_" << peer.first << "_" << peer.second << "_" << i;
        info.id = id_stream.str();
        
        info.address = peer.first;
        info.control_port = static_cast<uint16_t>(peer.second);
        info.data_port = static_cast<uint16_t>(peer.second + 1); // Assume data port is control_port + 1
        
        // Validate port ranges
        if (info.control_port == 0 || info.control_port >= 65535 || 
            info.data_port == 0 || info.data_port >= 65535) {
            std::cerr << "Invalid port for peer " << peer.first << ":" << peer.second << std::endl;
            continue;
        }
        
        peer_infos.push_back(info);
    }
    
    if (peer_infos.empty()) {
        std::cerr << "No valid peers after validation" << std::endl;
        return false;
    }
    
    // Store in available peers pool
    {
        std::lock_guard<std::mutex> lock(available_peers_mutex_);
        available_peers_.insert(available_peers_.end(), peer_infos.begin(), peer_infos.end());
        
        // Remove duplicates based on address:port combination
        std::sort(available_peers_.begin(), available_peers_.end(), 
            [](const PeerInfo& a, const PeerInfo& b) {
                if (a.address != b.address) return a.address < b.address;
                return a.control_port < b.control_port;
            });
        
        available_peers_.erase(
            std::unique(available_peers_.begin(), available_peers_.end(),
                [](const PeerInfo& a, const PeerInfo& b) {
                    return a.address == b.address && a.control_port == b.control_port;
                }),
            available_peers_.end());
    }
    
    std::cout << "Added " << peer_infos.size() << " peers to pool. Total peers: " 
              << getPeerPoolSize() << std::endl;
    
    return true;
}

bool PeerManager::connectToMultipleServers(const std::vector<PeerInfo>& servers) {
    if (servers.empty()) {
        std::cerr << "No servers provided to connectToMultipleServers" << std::endl;
        return false;
    }
    
    // Limit to target_peers to avoid overwhelming the client
    size_t target_connections = std::min(servers.size(), config_.target_peers);
    size_t successful_connections = 0;
    
    std::cout << "Connecting to " << target_connections << " servers..." << std::endl;
    
    for (size_t i = 0; i < target_connections && active_connections_ < config_.max_peers; ++i) {
        if (establishConnection(servers[i])) {
            successful_connections++;
            std::cout << "Connected to server " << (i+1) << "/" << target_connections 
                      << " (" << servers[i].address << ":" << servers[i].control_port << ")" << std::endl;
        } else {
            std::cerr << "Failed to connect to server " << servers[i].address 
                      << ":" << servers[i].control_port << std::endl;
        }
        
        // Small delay between connections to avoid overwhelming servers
        if (i < target_connections - 1) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
    
    std::cout << "Successfully connected to " << successful_connections 
              << " out of " << target_connections << " servers" << std::endl;
    
    return successful_connections > 0;
}

void PeerManager::clearPeerPool() {
    std::lock_guard<std::mutex> lock(available_peers_mutex_);
    available_peers_.clear();
    std::cout << "Cleared peer pool" << std::endl;
}

size_t PeerManager::getPeerPoolSize() const {
    std::lock_guard<std::mutex> lock(available_peers_mutex_);
    return available_peers_.size();
}

std::vector<PeerInfo> PeerManager::getActivePeers() const {
    std::vector<PeerInfo> active_peers;
    
    std::lock_guard<std::mutex> lock(connections_mutex_);
    active_peers.reserve(connections_.size());
    
    for (const auto& pair : connections_) {
        const auto& connection = pair.second;
        if (connection->active.load() && connection->state == ConnectionState::CONNECTED) {
            PeerInfo info;
            info.id = connection->peer_id;
            info.address = connection->address;
            info.control_port = connection->control_port;
            info.data_port = connection->data_port;
            active_peers.push_back(info);
        }
    }
    
    return active_peers;
}

} // namespace speedtest

// Command-line argument parsing functions
void printUsage(const char* program_name) {
    std::cout << "BitTorrent-like Speedtest Client - C++14 Standard Compliant\n";
    std::cout << "===========================================================\n\n";
    std::cout << "USAGE:\n";
    std::cout << "  " << program_name << " [OPTIONS]\n\n";
    std::cout << "DESCRIPTION:\n";
    std::cout << "  A distributed speedtest client that connects to multiple servers using\n";
    std::cout << "  BitTorrent-like peer selection algorithms to maximize throughput measurement.\n\n";
    std::cout << "OPTIONS:\n";
    std::cout << "  -h, --help                    Show this help message and exit\n";
    std::cout << "  -s, --server HOST             Server address (default: 127.0.0.1)\n";
    std::cout << "  -c, --control-port PORT       Control plane port (default: 8080)\n";
    std::cout << "  -d, --data-port PORT          Data plane port (default: 8081)\n";
    std::cout << "  -t, --duration SECONDS        Test duration in seconds (default: 10)\n";
    std::cout << "  -p, --peers COUNT             Number of peers to connect to (default: 5)\n";
    std::cout << "  --download-only               Run download test only\n";
    std::cout << "  --upload-only                 Run upload test only\n";
    std::cout << "  -v, --verbose                 Enable verbose output\n";
    std::cout << "  --client-id ID                Custom client identifier\n\n";
    std::cout << "EXAMPLES:\n";
    std::cout << "  " << program_name << "                              # Connect to localhost with defaults\n";
    std::cout << "  " << program_name << " -s 192.168.1.100 -t 30       # Connect to remote server for 30s\n";
    std::cout << "  " << program_name << " --download-only -v            # Download test with verbose output\n";
    std::cout << "  " << program_name << " -p 10 --client-id myclient    # Connect to 10 peers with custom ID\n\n";
    std::cout << "ARCHITECTURE:\n";
    std::cout << "  Control Plane: Protocol messages, peer discovery, session management\n";
    std::cout << "  Data Plane:    High-throughput chunk transfers, performance metrics\n";
    std::cout << "  Multi-Peer:    BitTorrent-like algorithms for optimal peer selection\n\n";
}

struct CommandLineArgs {
    std::string server_address = "127.0.0.1";
    uint16_t control_port = 8080;
    uint16_t data_port = 8081;
    int duration = 10;
    int peer_count = 5;
    bool download_only = false;
    bool upload_only = false;
    bool verbose = false;
    std::string client_id = "";
    bool show_help = false;
};

bool parseArguments(int argc, char* argv[], CommandLineArgs& args) {
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];

        if (arg == "-h" || arg == "--help") {
            args.show_help = true;
            return true;
        }
        else if (arg == "-s" || arg == "--server") {
            if (i + 1 < argc) {
                args.server_address = argv[++i];
            } else {
                std::cerr << "Error: " << arg << " requires a server address\n";
                return false;
            }
        }
        else if (arg == "-c" || arg == "--control-port") {
            if (i + 1 < argc) {
                args.control_port = static_cast<uint16_t>(std::atoi(argv[++i]));
            } else {
                std::cerr << "Error: " << arg << " requires a port number\n";
                return false;
            }
        }
        else if (arg == "-d" || arg == "--data-port") {
            if (i + 1 < argc) {
                args.data_port = static_cast<uint16_t>(std::atoi(argv[++i]));
            } else {
                std::cerr << "Error: " << arg << " requires a port number\n";
                return false;
            }
        }
        else if (arg == "-t" || arg == "--duration") {
            if (i + 1 < argc) {
                args.duration = std::atoi(argv[++i]);
            } else {
                std::cerr << "Error: " << arg << " requires a duration in seconds\n";
                return false;
            }
        }
        else if (arg == "-p" || arg == "--peers") {
            if (i + 1 < argc) {
                args.peer_count = std::atoi(argv[++i]);
            } else {
                std::cerr << "Error: " << arg << " requires a peer count\n";
                return false;
            }
        }
        else if (arg == "--download-only") {
            args.download_only = true;
        }
        else if (arg == "--upload-only") {
            args.upload_only = true;
        }
        else if (arg == "-v" || arg == "--verbose") {
            args.verbose = true;
        }
        else if (arg == "--client-id") {
            if (i + 1 < argc) {
                args.client_id = argv[++i];
            } else {
                std::cerr << "Error: " << arg << " requires a client ID\n";
                return false;
            }
        }
        else {
            std::cerr << "Error: Unknown option '" << arg << "'\n";
            std::cerr << "Use --help for usage information.\n";
            return false;
        }
    }

    return true;
}

// Main entry point
#ifndef TESTING_MODE
#ifndef PEER_MANAGER_LIBRARY_MODE
int main(int argc, char* argv[]) {
    CommandLineArgs args;

    // Parse command line arguments
    if (!parseArguments(argc, argv, args)) {
        return 1;
    }

    // Show help if requested
    if (args.show_help) {
        printUsage(argv[0]);
        return 0;
    }

    // Validate arguments
    if (args.download_only && args.upload_only) {
        std::cerr << "Error: Cannot specify both --download-only and --upload-only\n";
        return 1;
    }

    if (args.peer_count <= 0 || args.peer_count > 50) {
        std::cerr << "Error: Peer count must be between 1 and 50\n";
        return 1;
    }

    if (args.duration <= 0 || args.duration > 3600) {
        std::cerr << "Error: Duration must be between 1 and 3600 seconds\n";
        return 1;
    }

    if (args.verbose) {
        std::cout << "BitTorrent-like Speedtest Client Starting...\n";
        std::cout << "Server: " << args.server_address << "\n";
        std::cout << "Control Port: " << args.control_port << "\n";
        std::cout << "Data Port: " << args.data_port << "\n";
        std::cout << "Duration: " << args.duration << "s\n";
        std::cout << "Peer Count: " << args.peer_count << "\n";
        if (!args.client_id.empty()) {
            std::cout << "Client ID: " << args.client_id << "\n";
        }
        std::cout << "Test Mode: ";
        if (args.download_only) std::cout << "Download Only\n";
        else if (args.upload_only) std::cout << "Upload Only\n";
        else std::cout << "Download + Upload\n";
        std::cout << "=====================================\n\n";
    }

    // Configure PeerManager
    speedtest::PeerManager::Config config;
    config.server_address = args.server_address;
    config.control_port = args.control_port;
    config.data_port = args.data_port;
    config.connection_timeout_ms = 10000;
    config.max_peers = args.peer_count;

    if (!args.client_id.empty()) {
        // Set client ID if provided (would need to add this to config)
        if (args.verbose) {
            std::cout << "Using custom client ID: " << args.client_id << "\n";
        }
    }

    speedtest::PeerManager manager(config);

    if (!manager.initialize()) {
        std::cerr << "Failed to initialize PeerManager" << std::endl;
        return 1;
    }

    if (!manager.start()) {
        std::cerr << "Failed to start PeerManager" << std::endl;
        return 1;
    }

    // Test basic connection to server
    if (manager.connectToServer(config.server_address, config.control_port, config.data_port)) {
        if (args.verbose) {
            std::cout << "Successfully connected to server\n";
        }

        // Run test for specified duration
        std::this_thread::sleep_for(std::chrono::seconds(args.duration));

        auto stats = manager.getConnectionStats();
        auto metrics = manager.getAggregatedMetrics();

        // Display results
        std::cout << "\n=== Speedtest Results ===\n";
        std::cout << "Active connections: " << stats.size() << "\n";
        std::cout << "Total throughput: " << (metrics.throughput * 8.0 / 1000000.0) << " Mbps\n";
        std::cout << "Test duration: " << args.duration << " seconds\n";

        if (args.verbose) {
            std::cout << "Bytes transferred: " << metrics.bytes_transferred << "\n";
            std::cout << "Chunks transferred: " << metrics.chunks_transferred << "\n";
            std::cout << "Success rate: " << (metrics.success_rate * 100.0) << "%\n";
            std::cout << "Packet loss rate: " << (metrics.packet_loss_rate * 100.0) << "%\n";
        }

    } else {
        std::cerr << "Failed to connect to server at " << args.server_address
                  << ":" << args.control_port << std::endl;
        std::cerr << "Make sure the server is running and accessible.\n";
        manager.stop();
        return 1;
    }

    if (args.verbose) {
        std::cout << "\nShutting down PeerManager...\n";
    }

    manager.stop();
    return 0;
}
#endif // PEER_MANAGER_LIBRARY_MODE
#endif // TESTING_MODE
