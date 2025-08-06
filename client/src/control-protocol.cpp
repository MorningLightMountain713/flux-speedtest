#include "control-protocol.h"
#include <sys/socket.h>
#include <sstream>
#include <random>
#include <algorithm>
#include <cstring>
#include <iomanip>
#include <iostream>

namespace speedtest {

ControlProtocol::ControlProtocol() 
    : sequence_counter_(1)
    , client_id_(generateClientId()) {
}

ControlProtocol::~ControlProtocol() {
}

bool ControlProtocol::sendHello(int socket_fd, const std::string& client_id) {
    std::string id = client_id.empty() ? client_id_ : client_id;
    
    std::ostringstream json;
    json << "{"
         << "\"client_id\":\"" << id << "\","
         << "\"version\":\"2.0\","
         << "\"capabilities\":{"
         << "\"max_upload_chunk_size\":1048576,"
         << "\"concurrent_connections\":20,"
         << "\"supported_chunk_sizes\":[4096,8192,16384,32768,65536,131072,262144,524288,1048576],"
         << "\"compression_support\":[\"none\"],"
         << "\"encryption_support\":[\"none\"]"
         << "}"
         << "}";
    
    return sendMessage(socket_fd, MessageType::HELLO, json.str());
}

// DEPRECATED: Peer discovery removed in client-centric architecture
bool ControlProtocol::sendPeerRequest(int socket_fd, size_t requested_count, const std::vector<PeerId>& exclude_peers) {
    (void)socket_fd; (void)requested_count; (void)exclude_peers; // Suppress unused parameter warnings
    std::cerr << "WARNING: sendPeerRequest() is deprecated in client-centric architecture. Use external peer sources." << std::endl;
    return false;
}

bool ControlProtocol::sendChunkRequest(int socket_fd, const std::string& session_id, size_t chunk_size, size_t chunk_count) {
    std::ostringstream json;
    json << "{"
         << "\"session_id\":\"" << session_id << "\","
         << "\"chunk_size\":" << chunk_size << ","
         << "\"chunk_count\":" << chunk_count << ","
         << "\"transfer_type\":\"download\","
         << "\"priority\":\"high\""
         << "}";
    
    return sendMessage(socket_fd, MessageType::UPLOAD_REQUEST, json.str()); // Updated to use available message type
}

bool ControlProtocol::sendPerformanceUpdate(int socket_fd, const PeerId& peer_id, const PerformanceMetrics& metrics) {
    (void)socket_fd; (void)peer_id; (void)metrics; // Suppress unused parameter warnings
    std::ostringstream json;
    json << "{"
         << "\"peer_id\":\"" << peer_id << "\","
         << "\"session_id\":\"" << generateSessionId() << "\","
         << "\"metrics\":{"
         << "\"throughput\":" << metrics.throughput << ","
         << "\"latency\":" << metrics.latency << ","
         << "\"packet_loss\":" << metrics.packet_loss_rate << ","
         << "\"chunks_received\":" << metrics.chunks_transferred << ","
         << "\"bytes_received\":" << metrics.bytes_transferred
         << "},"
         << "\"timestamp\":" << std::chrono::duration_cast<std::chrono::milliseconds>(
                metrics.timestamp.time_since_epoch()).count()
         << "}";
    
    return false; // Deprecated - no longer sends performance updates
}

bool ControlProtocol::sendConnectionStatus(int socket_fd, const PeerId& peer_id, const std::string& status) {
    (void)socket_fd; (void)peer_id; (void)status; // Suppress unused parameter warnings
    std::ostringstream json;
    json << "{"
         << "\"peer_id\":\"" << peer_id << "\","
         << "\"status\":\"" << status << "\","
         << "\"reason\":\"normal\","
         << "\"metadata\":{"
         << "\"error_code\":0,"
         << "\"retry_count\":0,"
         << "\"last_successful_transfer\":" << std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()
         << "}"
         << "}";
    
    return false; // Deprecated - no longer sends connection status
}

bool ControlProtocol::sendGoodbye(int socket_fd, const std::string& reason) {
    std::ostringstream json;
    json << "{"
         << "\"reason\":\"" << reason << "\","
         << "\"final_metrics\":{"
         << "\"total_bytes_transferred\":0,"
         << "\"session_duration\":0,"
         << "\"average_throughput\":0"
         << "}"
         << "}";
    
    return sendMessage(socket_fd, MessageType::GOODBYE, json.str());
}

// NEW: Upload request for client-centric architecture
bool ControlProtocol::sendUploadRequest(int socket_fd, const std::string& session_id, size_t chunk_size, size_t chunk_count, int duration_seconds) {
    std::ostringstream json;
    json << "{"
         << "\"session_id\":\"" << session_id << ","
         << "\"chunk_size\":" << chunk_size << ","
         << "\"chunk_count\":" << chunk_count << ","
         << "\"test_duration_seconds\":" << duration_seconds
         << "}";
    
    return sendMessage(socket_fd, MessageType::UPLOAD_REQUEST, json.str());
}

bool ControlProtocol::sendMessage(int socket_fd, MessageType type, const std::string& json_payload) {
    static const size_t WIRE_HEADER_SIZE = 11; // type(1) + length(4) + version(1) + flags(1) + sequence(4)
    
    if (json_payload.length() > MAX_MESSAGE_SIZE - WIRE_HEADER_SIZE) {
        return false; // Payload too large
    }
    
    MessageHeader header;
    header.type = static_cast<uint8_t>(type);
    header.length = WIRE_HEADER_SIZE + json_payload.length();
    header.version = PROTOCOL_VERSION;
    header.flags = 0;
    header.sequence_number = sequence_counter_++;
    
    auto serialized = serializeMessage(header, json_payload);
    
    std::cout << "Sending message: type=" << static_cast<int>(header.type) 
              << ", seq=" << header.sequence_number << ", size=" << serialized.size() << std::endl;
    
    ssize_t bytes_sent = send(socket_fd, serialized.data(), serialized.size(), 0);
    return bytes_sent == static_cast<ssize_t>(serialized.size());
}

std::vector<uint8_t> ControlProtocol::serializeMessage(const MessageHeader& header, const std::string& payload) {
    std::vector<uint8_t> buffer;
    buffer.reserve(sizeof(MessageHeader) + payload.length());
    
    // Serialize header
    buffer.push_back(header.type);
    
    // Serialize length (network byte order)
    uint32_t len = htonl(header.length);
    const uint8_t* len_bytes = reinterpret_cast<const uint8_t*>(&len);
    buffer.insert(buffer.end(), len_bytes, len_bytes + 4);
    
    buffer.push_back(header.version);
    buffer.push_back(header.flags);
    
    // Serialize sequence number (network byte order)
    uint32_t seq = htonl(header.sequence_number);
    const uint8_t* seq_bytes = reinterpret_cast<const uint8_t*>(&seq);
    buffer.insert(buffer.end(), seq_bytes, seq_bytes + 4);
    
    // Add payload
    buffer.insert(buffer.end(), payload.begin(), payload.end());
    
    return buffer;
}

bool ControlProtocol::receiveMessage(int socket_fd, ControlMessage& message) {
    static const size_t WIRE_HEADER_SIZE = 11; // type(1) + length(4) + version(1) + flags(1) + sequence(4)
    
    // First, receive the header
    uint8_t header_buffer[WIRE_HEADER_SIZE];
    ssize_t bytes_received = recv(socket_fd, header_buffer, WIRE_HEADER_SIZE, MSG_DONTWAIT);
    
    if (bytes_received <= 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return false; // No data available
        }
        std::cout << "Socket error or closed, errno=" << errno << std::endl;
        return false; // Error or connection closed
    }
    
    if (bytes_received != WIRE_HEADER_SIZE) {
        std::cout << "Partial header received: " << bytes_received << " bytes, expected " << WIRE_HEADER_SIZE << std::endl;
        return false;
    }
    
    MessageHeader header;
    if (!deserializeHeader(header_buffer, header)) {
        std::cout << "Failed to deserialize header" << std::endl;
        return false;
    }
    
    std::cout << "Received header: type=" << static_cast<int>(header.type) 
              << ", length=" << header.length << ", version=" << static_cast<int>(header.version) 
              << ", seq=" << header.sequence_number << std::endl;
    
    // Validate header
    if (header.length < WIRE_HEADER_SIZE || header.length > MAX_MESSAGE_SIZE) {
        std::cout << "Invalid header length: " << header.length << std::endl;
        return false;
    }
    
    size_t payload_size = header.length - WIRE_HEADER_SIZE;
    
    // Receive payload if present
    std::string payload;
    if (payload_size > 0) {
        std::vector<uint8_t> payload_buffer(payload_size);
        bytes_received = recv(socket_fd, payload_buffer.data(), payload_size, MSG_WAITALL);
        
        if (bytes_received != static_cast<ssize_t>(payload_size)) {
            return false;
        }
        
        payload.assign(payload_buffer.begin(), payload_buffer.end());
    }
    
    // Fill message structure
    message.type = static_cast<MessageType>(header.type);
    message.version = header.version;
    message.flags = header.flags;
    message.sequence_number = header.sequence_number;
    message.payload = payload;
    message.received_at = std::chrono::steady_clock::now();
    
    // Validate complete message
    if (!validateMessage(message)) {
        return false;
    }
    
    // Notify callback if set
    if (message_callback_) {
        message_callback_(message);
    }
    
    return true;
}

bool ControlProtocol::deserializeHeader(const uint8_t* data, MessageHeader& header) {
    if (!data) return false;
    
    header.type = data[0];
    
    // Deserialize length (network byte order)
    uint32_t len;
    memcpy(&len, &data[1], 4);
    header.length = ntohl(len);
    
    header.version = data[5];
    header.flags = data[6];
    
    // Deserialize sequence number (network byte order)
    uint32_t seq;
    memcpy(&seq, &data[7], 4);
    header.sequence_number = ntohl(seq);
    
    return true;
}

bool ControlProtocol::validateMessage(const ControlMessage& message) {
    // Validate message type
    if (message.type < MessageType::HELLO || message.type > MessageType::ERROR) {
        return false;
    }
    
    // Validate version compatibility
    uint8_t major = (message.version >> 4) & 0x0F;
    uint8_t minor = message.version & 0x0F;
    (void)minor; // Suppress unused variable warning - reserved for future use
    
    if (major != PROTOCOL_VERSION_MAJOR) {
        return false; // Incompatible major version
    }
    
    // Validate payload for specific message types
    return validateJsonPayload(message.payload, message.type);
}

bool ControlProtocol::validateJsonPayload(const std::string& json, MessageType type) {
    if (json.empty()) {
        return type == MessageType::GOODBYE; // Some messages may have empty payload
    }
    
    // Basic JSON validation (simplified)
    size_t brace_count = 0;
    for (char c : json) {
        if (c == '{') brace_count++;
        else if (c == '}') brace_count--;
    }
    
    return brace_count == 0; // Balanced braces
}

void ControlProtocol::setMessageCallback(MessageCallback callback) {
    message_callback_ = callback;
}

std::string ControlProtocol::generateSessionId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);
    
    std::ostringstream ss;
    ss << "session_";
    
    for (int i = 0; i < 32; ++i) {
        ss << std::hex << dis(gen);
    }
    
    return ss.str();
}

std::string ControlProtocol::generateClientId() {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis(0, 15);
    
    std::ostringstream ss;
    ss << "client_";
    
    auto now = std::chrono::steady_clock::now();
    ss << std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() << "_";
    
    for (int i = 0; i < 16; ++i) {
        ss << std::hex << dis(gen);
    }
    
    return ss.str();
}

} // namespace speedtest