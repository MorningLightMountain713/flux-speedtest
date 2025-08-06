#include "protocol-handler.h"
#include <sys/socket.h>
#include <fcntl.h>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cstring>

namespace speedtest {

ProtocolHandler::ProtocolHandler(const Config& config)
    : config_(config)
    , state_(ProtocolState::DISCONNECTED)
    , control_socket_fd_(-1)
    , running_(false)
    , next_sequence_number_(1)
    , peer_count_(0)
    , wait_condition_(false) {
    
    control_protocol_ = std::make_unique<ControlProtocol>();
    
    // Set up message callback
    control_protocol_->setMessageCallback([this](const ControlMessage& msg) {
        handleIncomingMessage(msg);
    });
}

ProtocolHandler::~ProtocolHandler() {
    shutdown();
}

bool ProtocolHandler::initialize(int control_socket_fd) {
    if (running_.load()) {
        return false; // Already initialized
    }
    
    control_socket_fd_ = control_socket_fd;
    
    // Make socket non-blocking for message processing
    int flags = fcntl(control_socket_fd_, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(control_socket_fd_, F_SETFL, flags | O_NONBLOCK);
    }
    
    running_ = true;
    setState(ProtocolState::CONNECTING);
    
    // Start processing threads
    message_thread_ = std::make_unique<std::thread>(&ProtocolHandler::messageProcessingLoop, this);
    timeout_thread_ = std::make_unique<std::thread>(&ProtocolHandler::timeoutProcessingLoop, this);
    
    std::cout << "ProtocolHandler initialized with socket " << control_socket_fd_ << std::endl;
    return true;
}

void ProtocolHandler::shutdown() {
    if (!running_.load()) {
        return;
    }
    
    std::cout << "Shutting down ProtocolHandler..." << std::endl;
    
    running_ = false;
    setState(ProtocolState::DISCONNECTING);
    
    // Wake up any waiting threads
    wait_cv_.notify_all();
    
    // Join worker threads
    if (message_thread_ && message_thread_->joinable()) {
        message_thread_->join();
    }
    
    if (timeout_thread_ && timeout_thread_->joinable()) {
        timeout_thread_->join();
    }
    
    // Clear pending requests
    {
        std::lock_guard<std::mutex> lock(requests_mutex_);
        pending_requests_.clear();
    }
    
    setState(ProtocolState::DISCONNECTED);
    std::cout << "ProtocolHandler shutdown complete" << std::endl;
}

bool ProtocolHandler::sendHelloAndWait(const std::string& client_id, int timeout_ms) {
    if (state_.load() != ProtocolState::CONNECTING) {
        std::cout << "Cannot send HELLO - invalid state: " << static_cast<int>(state_.load()) << std::endl;
        return false;
    }
    
    client_id_ = client_id.empty() ? ControlProtocol::generateClientId() : client_id;
    
    std::cout << "Sending HELLO message with client_id: " << client_id_ << std::endl;
    
    // Add pending request
    uint32_t seq = addPendingRequest(MessageType::HELLO, "HELLO_REQUEST"); // Server responds with HELLO
    
    // Send HELLO message
    if (!control_protocol_->sendHello(control_socket_fd_, client_id_)) {
        removePendingRequest(seq);
        std::cout << "Failed to send HELLO message" << std::endl;
        return false;
    }
    
    setState(ProtocolState::HELLO_SENT);
    
    // Wait for response
    std::unique_lock<std::mutex> lock(wait_mutex_);
    wait_condition_ = false;
    
    bool success = wait_cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [this] {
        return wait_condition_.load() || state_.load() == ProtocolState::AUTHENTICATED;
    });
    
    if (success && state_.load() == ProtocolState::AUTHENTICATED) {
        std::cout << "HELLO handshake completed successfully" << std::endl;
        return true;
    } else {
        std::cout << "HELLO handshake failed or timed out" << std::endl;
        setState(ProtocolState::ERROR_STATE);
        return false;
    }
}

bool ProtocolHandler::requestPeers(size_t count, const std::vector<PeerId>& exclude_peers) {
    if (state_.load() != ProtocolState::AUTHENTICATED) {
        std::cout << "Cannot request peers - not authenticated" << std::endl;
        return false;
    }
    
    std::cout << "Requesting " << count << " peers" << std::endl;
    
    setState(ProtocolState::UPLOAD_REQUESTING); // Updated for new protocol
    
    // Add pending request
    uint32_t seq = addPendingRequest(MessageType::UPLOAD_REQUEST, "UPLOAD_REQUEST"); // Updated for new protocol
    
    // Send peer request
    if (!control_protocol_->sendPeerRequest(control_socket_fd_, count, exclude_peers)) {
        removePendingRequest(seq);
        setState(ProtocolState::AUTHENTICATED);
        return false;
    }
    
    return true;
}

void ProtocolHandler::requestPeersAsync(size_t count, PeerListCallback callback, const std::vector<PeerId>& exclude_peers) {
    if (state_.load() != ProtocolState::AUTHENTICATED) {
        if (callback) {
            callback({});  // Empty peer list indicates failure
        }
        return;
    }
    
    setState(ProtocolState::UPLOAD_REQUESTING); // Updated for new protocol
    
    // Add pending request with callback
    uint32_t seq = addPendingRequest(MessageType::PEER_RESPONSE, "PEER_REQUEST_ASYNC",
        [this, callback](const ControlMessage& msg) {
            std::vector<PeerInfo> peers;
            if (parsePeerResponse(msg.payload, peers)) {
                if (callback) callback(peers);
            } else {
                if (callback) callback({});
            }
        });
    
    // Send peer request
    if (!control_protocol_->sendPeerRequest(control_socket_fd_, count, exclude_peers)) {
        removePendingRequest(seq);
        setState(ProtocolState::AUTHENTICATED);
        if (callback) callback({});
    }
}

bool ProtocolHandler::requestChunks(const std::string& session_id, size_t chunk_size, size_t chunk_count) {
    if (state_.load() != ProtocolState::AUTHENTICATED && state_.load() != ProtocolState::PEER_RECEIVED) {
        return false;
    }
    
    setState(ProtocolState::CHUNK_REQUESTING);
    
    // Add pending request
    uint32_t seq = addPendingRequest(MessageType::CHUNK_RESPONSE, "CHUNK_REQUEST");
    
    // Send chunk request
    if (!control_protocol_->sendChunkRequest(control_socket_fd_, session_id, chunk_size, chunk_count)) {
        removePendingRequest(seq);
        setState(ProtocolState::AUTHENTICATED);
        return false;
    }
    
    return true;
}

bool ProtocolHandler::sendPerformanceUpdate(const PeerId& peer_id, const PerformanceMetrics& metrics) {
    if (state_.load() != ProtocolState::AUTHENTICATED && state_.load() != ProtocolState::ACTIVE) {
        return false;
    }
    
    return control_protocol_->sendPerformanceUpdate(control_socket_fd_, peer_id, metrics);
}

bool ProtocolHandler::sendConnectionStatus(const PeerId& peer_id, const std::string& status) {
    if (state_.load() != ProtocolState::AUTHENTICATED && state_.load() != ProtocolState::ACTIVE) {
        return false;
    }
    
    return control_protocol_->sendConnectionStatus(control_socket_fd_, peer_id, status);
}

bool ProtocolHandler::sendGoodbye(const std::string& reason) {
    if (state_.load() == ProtocolState::DISCONNECTED) {
        return false;
    }
    
    setState(ProtocolState::DISCONNECTING);
    return control_protocol_->sendGoodbye(control_socket_fd_, reason);
}

void ProtocolHandler::messageProcessingLoop() {
    std::cout << "Message processing loop started" << std::endl;
    
    while (running_.load()) {
        ControlMessage message;
        
        if (control_protocol_->receiveMessage(control_socket_fd_, message)) {
            handleIncomingMessage(message);
        } else {
            // No message available, small delay
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    
    std::cout << "Message processing loop ended" << std::endl;
}

void ProtocolHandler::timeoutProcessingLoop() {
    std::cout << "Timeout processing loop started" << std::endl;
    
    while (running_.load()) {
        timeoutPendingRequests();
        std::this_thread::sleep_for(std::chrono::milliseconds(1000)); // Check every second
    }
    
    std::cout << "Timeout processing loop ended" << std::endl;
}

void ProtocolHandler::handleIncomingMessage(const ControlMessage& message) {
    std::cout << "Received message type: " << static_cast<int>(message.type) 
              << " with payload length: " << message.payload.length() << std::endl;
    
    updateProtocolMetrics(message);
    
    // Client-centric architecture - handle new 4-message protocol
    switch (message.type) {
        case MessageType::HELLO:
            handleHelloResponse(message);  // Server responds with HELLO, not HELLO_RESPONSE
            break;
        case MessageType::UPLOAD_REQUEST:
            handleUploadResponse(message);  // Server confirms upload request
            break;
        case MessageType::METRICS_REPORT:
            handleMetricsReport(message);   // Server reports upload metrics
            break;
        case MessageType::GOODBYE:
            handleGoodbye(message);         // Server confirms goodbye
            break;
        case MessageType::ERROR:
            handleError(message);
            break;
        default:
            std::cout << "Unhandled message type: " << static_cast<int>(message.type) << std::endl;
            break;
    }
    
    // Remove from pending requests
    removePendingRequest(message.sequence_number);
}

void ProtocolHandler::handleHelloResponse(const ControlMessage& message) {
    std::string server_id;
    int peer_count;
    
    if (parseHelloResponse(message.payload, server_id, peer_count)) {
        {
            std::lock_guard<std::mutex> lock(protocol_data_mutex_);
            server_id_ = server_id;
            peer_count_ = peer_count;
        }
        
        setState(ProtocolState::AUTHENTICATED);
        
        std::cout << "Authenticated with server: " << server_id 
                  << ", available peers: " << peer_count << std::endl;
        
        // Notify callback
        if (authenticated_callback_) {
            authenticated_callback_(server_id, peer_count);
        }
        
        // Wake up waiting thread
        wait_condition_ = true;
        wait_cv_.notify_all();
        
    } else {
        std::cout << "Failed to parse HELLO_RESPONSE" << std::endl;
        setState(ProtocolState::ERROR_STATE);
        notifyError(ErrorCode::PROTOCOL_ERROR, "Invalid HELLO_RESPONSE format");
    }
}

// DEPRECATED: Peer discovery removed in client-centric architecture
void ProtocolHandler::handlePeerResponse(const ControlMessage& message) {
    std::cerr << "WARNING: handlePeerResponse() is deprecated - peer discovery removed" << std::endl;
    setState(ProtocolState::ERROR_STATE);
    notifyError(ErrorCode::PROTOCOL_ERROR, "Peer discovery no longer supported");
}

// DEPRECATED: Chunk requests replaced with upload requests
void ProtocolHandler::handleChunkResponse(const ControlMessage& message) {
    std::cerr << "WARNING: handleChunkResponse() is deprecated - use handleUploadResponse()" << std::endl;
    setState(ProtocolState::ERROR_STATE);
    notifyError(ErrorCode::PROTOCOL_ERROR, "Chunk requests no longer supported - use upload requests");
}

void ProtocolHandler::handleError(const ControlMessage& message) {
    ErrorCode error_code;
    std::string error_message;
    
    if (parseError(message.payload, error_code, error_message)) {
        std::cout << "Received error from server: " << static_cast<int>(error_code) 
                  << " - " << error_message << std::endl;
        
        setState(ProtocolState::ERROR_STATE);
        notifyError(error_code, error_message);
    } else {
        std::cout << "Failed to parse ERROR message" << std::endl;
        notifyError(ErrorCode::PROTOCOL_ERROR, "Invalid ERROR message format");
    }
}

// NEW: Upload response handler for client-centric architecture
void ProtocolHandler::handleUploadResponse(const ControlMessage& message) {
    // Parse server's confirmation of upload request
    std::cout << "Received upload request confirmation from server" << std::endl;
    
    setState(ProtocolState::UPLOADING);
    
    // TODO: Parse specific fields from server response if needed
    // For now, just confirm that upload can proceed
}

// NEW: Metrics report handler - server reports upload performance
void ProtocolHandler::handleMetricsReport(const ControlMessage& message) {
    std::cout << "Received metrics report from server: " << message.payload << std::endl;
    
    // TODO: Parse and store upload performance metrics from server
    // This replaces the old performance update messages that client sent to server
}

// NEW: Goodbye handler - server confirms disconnection
void ProtocolHandler::handleGoodbye(const ControlMessage& message) {
    std::cout << "Received goodbye confirmation from server" << std::endl;
    
    setState(ProtocolState::DISCONNECTING);
    
    // TODO: Parse final metrics if included in goodbye message
}

uint32_t ProtocolHandler::addPendingRequest(MessageType expected_response, 
                                           const std::string& request_data,
                                           std::function<void(const ControlMessage&)> callback,
                                           std::function<void(ErrorCode)> error_callback) {
    std::lock_guard<std::mutex> lock(requests_mutex_);
    
    uint32_t seq = next_sequence_number_++;
    
    auto request = std::make_unique<PendingRequest>();
    request->sequence_number = seq;
    request->expected_response = expected_response;
    request->request_data = request_data;
    request->sent_at = std::chrono::steady_clock::now();
    request->callback = callback;
    request->error_callback = error_callback;
    
    pending_requests_[seq] = std::move(request);
    
    return seq;
}

bool ProtocolHandler::removePendingRequest(uint32_t sequence_number) {
    std::lock_guard<std::mutex> lock(requests_mutex_);
    
    auto it = pending_requests_.find(sequence_number);
    if (it != pending_requests_.end()) {
        pending_requests_.erase(it);
        return true;
    }
    
    return false;
}

void ProtocolHandler::timeoutPendingRequests() {
    std::lock_guard<std::mutex> lock(requests_mutex_);
    
    auto now = std::chrono::steady_clock::now();
    auto timeout_threshold = std::chrono::milliseconds(config_.response_timeout_ms);
    
    for (auto it = pending_requests_.begin(); it != pending_requests_.end(); ) {
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - it->second->sent_at);
        
        if (elapsed > timeout_threshold) {
            std::cout << "Request timed out: " << it->second->request_data << std::endl;
            
            // Notify error callback
            if (it->second->error_callback) {
                it->second->error_callback(ErrorCode::TIMEOUT);
            }
            
            it = pending_requests_.erase(it);
        } else {
            ++it;
        }
    }
}

void ProtocolHandler::setState(ProtocolState new_state) {
    ProtocolState old_state = state_.exchange(new_state);
    
    if (old_state != new_state) {
        std::cout << "Protocol state changed: " << static_cast<int>(old_state) 
                  << " -> " << static_cast<int>(new_state) << std::endl;
    }
}

void ProtocolHandler::updateProtocolMetrics(const ControlMessage& message) {
    std::lock_guard<std::mutex> lock(metrics_mutex_);
    
    protocol_metrics_.chunks_transferred++;
    protocol_metrics_.bytes_transferred += message.payload.length();
    protocol_metrics_.timestamp = std::chrono::steady_clock::now();
    
    // Simple throughput calculation
    static auto start_time = std::chrono::steady_clock::now();
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        protocol_metrics_.timestamp - start_time);
    
    if (elapsed.count() > 0) {
        protocol_metrics_.throughput = (protocol_metrics_.bytes_transferred * 1000.0) / elapsed.count();
    }
}

void ProtocolHandler::notifyError(ErrorCode error, const std::string& message) {
    if (error_callback_) {
        error_callback_(error, message);
    }
}

// JSON parsing helper implementations
bool ProtocolHandler::parseHelloResponse(const std::string& json, std::string& server_id, int& peer_count) {
    // Simple JSON parsing (in production, use a proper JSON library)
    size_t server_id_pos = json.find("\"server_id\":\"");
    size_t peer_count_pos = json.find("\"peer_count\":");
    
    if (server_id_pos != std::string::npos && peer_count_pos != std::string::npos) {
        // Extract server_id
        server_id_pos += 13; // Length of "\"server_id\":\""
        size_t server_id_end = json.find("\"", server_id_pos);
        if (server_id_end != std::string::npos) {
            server_id = json.substr(server_id_pos, server_id_end - server_id_pos);
        }
        
        // Extract peer_count
        peer_count_pos += 13; // Length of "\"peer_count\":"
        size_t peer_count_end = json.find_first_of(",}", peer_count_pos);
        if (peer_count_end != std::string::npos) {
            std::string count_str = json.substr(peer_count_pos, peer_count_end - peer_count_pos);
            peer_count = std::stoi(count_str);
        }
        
        return !server_id.empty();
    }
    
    return false;
}

bool ProtocolHandler::parsePeerResponse(const std::string& json, std::vector<PeerInfo>& peers) {
    // Simplified JSON parsing for peer list
    peers.clear();
    
    size_t peers_array_pos = json.find("\"peers\":[");
    if (peers_array_pos == std::string::npos) {
        return false;
    }
    
    // For this implementation, we'll create a simple parser
    // In production, use a proper JSON library like nlohmann/json
    size_t pos = peers_array_pos + 9; // Skip "\"peers\":["
    
    while (pos < json.length()) {
        size_t obj_start = json.find("{", pos);
        if (obj_start == std::string::npos) break;
        
        size_t obj_end = json.find("}", obj_start);
        if (obj_end == std::string::npos) break;
        
        std::string peer_obj = json.substr(obj_start, obj_end - obj_start + 1);
        
        // Parse individual peer object
        PeerInfo peer;
        
        // Extract peer_id, address, ports, etc.
        if (peer_obj.find("\"peer_id\":\"") != std::string::npos) {
            size_t id_start = peer_obj.find("\"peer_id\":\"") + 12;
            size_t id_end = peer_obj.find("\"", id_start);
            if (id_end != std::string::npos) {
                peer.id = peer_obj.substr(id_start, id_end - id_start);
            }
        }
        
        if (peer_obj.find("\"address\":\"") != std::string::npos) {
            size_t addr_start = peer_obj.find("\"address\":\"") + 11;
            size_t addr_end = peer_obj.find("\"", addr_start);
            if (addr_end != std::string::npos) {
                peer.address = peer_obj.substr(addr_start, addr_end - addr_start);
            }
        }
        
        // Set default values for testing
        peer.control_port = DEFAULT_CONTROL_PORT;
        peer.data_port = DEFAULT_DATA_PORT;
        peer.estimated_throughput = 1000000;
        peer.reliability_score = 0.9;
        peer.last_seen = std::chrono::steady_clock::now();
        
        if (!peer.id.empty()) {
            peers.push_back(peer);
        }
        
        pos = obj_end + 1;
        
        // Look for next peer or end of array
        size_t next_comma = json.find(",", pos);
        size_t array_end = json.find("]", pos);
        
        if (array_end != std::string::npos && (next_comma == std::string::npos || array_end < next_comma)) {
            break; // End of array
        }
        
        pos = next_comma + 1;
    }
    
    return true;
}

bool ProtocolHandler::parseChunkResponse(const std::string& json, std::string& session_id, bool& accepted) {
    size_t session_pos = json.find("\"session_id\":\"");
    size_t accepted_pos = json.find("\"accepted\":");
    
    if (session_pos != std::string::npos && accepted_pos != std::string::npos) {
        // Extract session_id
        session_pos += 14;
        size_t session_end = json.find("\"", session_pos);
        if (session_end != std::string::npos) {
            session_id = json.substr(session_pos, session_end - session_pos);
        }
        
        // Extract accepted
        accepted_pos += 11;
        size_t accepted_end = json.find_first_of(",}", accepted_pos);
        if (accepted_end != std::string::npos) {
            std::string accepted_str = json.substr(accepted_pos, accepted_end - accepted_pos);
            accepted = (accepted_str == "true");
        }
        
        return !session_id.empty();
    }
    
    return false;
}

bool ProtocolHandler::parseError(const std::string& json, ErrorCode& error_code, std::string& error_message) {
    size_t code_pos = json.find("\"error_code\":");
    size_t msg_pos = json.find("\"error_message\":\"");
    
    if (code_pos != std::string::npos && msg_pos != std::string::npos) {
        // Extract error_code
        code_pos += 13;
        size_t code_end = json.find_first_of(",}", code_pos);
        if (code_end != std::string::npos) {
            std::string code_str = json.substr(code_pos, code_end - code_pos);
            error_code = static_cast<ErrorCode>(std::stoi(code_str));
        }
        
        // Extract error_message
        msg_pos += 17;
        size_t msg_end = json.find("\"", msg_pos);
        if (msg_end != std::string::npos) {
            error_message = json.substr(msg_pos, msg_end - msg_pos);
        }
        
        return !error_message.empty();
    }
    
    return false;
}

// Getters and setters
void ProtocolHandler::setAuthenticatedCallback(AuthenticatedCallback callback) {
    authenticated_callback_ = callback;
}

void ProtocolHandler::setPeerListCallback(PeerListCallback callback) {
    peer_list_callback_ = callback;
}

void ProtocolHandler::setChunkResponseCallback(ChunkResponseCallback callback) {
    chunk_response_callback_ = callback;
}

void ProtocolHandler::setErrorCallback(ErrorCallback callback) {
    error_callback_ = callback;
}

std::string ProtocolHandler::getServerInfo() const {
    std::lock_guard<std::mutex> lock(protocol_data_mutex_);
    return server_id_;
}

std::vector<PeerInfo> ProtocolHandler::getLastPeerList() const {
    std::lock_guard<std::mutex> lock(protocol_data_mutex_);
    return last_peer_list_;
}

size_t ProtocolHandler::getPendingRequestCount() const {
    std::lock_guard<std::mutex> lock(requests_mutex_);
    return pending_requests_.size();
}

PerformanceMetrics ProtocolHandler::getProtocolMetrics() const {
    std::lock_guard<std::mutex> lock(metrics_mutex_);
    return protocol_metrics_;
}

} // namespace speedtest