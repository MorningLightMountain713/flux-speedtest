#ifndef SPEEDTEST_CLIENT_CONTROL_PROTOCOL_H
#define SPEEDTEST_CLIENT_CONTROL_PROTOCOL_H

#include "common.h"
#include <string>
#include <vector>
#include <functional>

namespace speedtest {

// Forward declarations
struct ControlMessage;

class ControlProtocol {
public:
    // Message callback
    using MessageCallback = std::function<void(const ControlMessage&)>;

    ControlProtocol();
    ~ControlProtocol();

    // Message sending - Client-centric architecture (4 message types)
    bool sendHello(int socket_fd, const std::string& client_id = "");
    bool sendUploadRequest(int socket_fd, const std::string& session_id, size_t chunk_size, size_t chunk_count, int duration_seconds = 30);
    bool sendGoodbye(int socket_fd, const std::string& reason = "client_shutdown");
    
    // DEPRECATED methods - kept for compatibility but deprecated
    bool sendPeerRequest(int socket_fd, size_t requested_count, const std::vector<PeerId>& exclude_peers = {});
    bool sendChunkRequest(int socket_fd, const std::string& session_id, size_t chunk_size, size_t chunk_count);
    bool sendPerformanceUpdate(int socket_fd, const PeerId& peer_id, const PerformanceMetrics& metrics);
    bool sendConnectionStatus(int socket_fd, const PeerId& peer_id, const std::string& status);

    // Message receiving
    bool receiveMessage(int socket_fd, ControlMessage& message);
    bool processIncomingData(int socket_fd, const uint8_t* data, size_t length);

    // Callbacks
    void setMessageCallback(MessageCallback callback);

    // Utilities
    static std::string generateSessionId();
    static std::string generateClientId();

private:
    struct MessageHeader {
        uint8_t type;
        uint32_t length;      // Changed from uint8_t to uint32_t to support larger messages
        uint8_t version;
        uint8_t flags;
        uint32_t sequence_number;
    };

    // Internal message handling
    bool sendMessage(int socket_fd, MessageType type, const std::string& json_payload);
    bool parseMessage(const uint8_t* data, size_t length, ControlMessage& message);
    std::string createJsonPayload(MessageType type, const std::string& content);
    
    // Serialization
    std::vector<uint8_t> serializeMessage(const MessageHeader& header, const std::string& payload);
    bool deserializeHeader(const uint8_t* data, MessageHeader& header);
    
    // Validation
    bool validateMessage(const ControlMessage& message);
    bool validateJsonPayload(const std::string& json, MessageType type);

    MessageCallback message_callback_;
    uint32_t sequence_counter_;
    std::string client_id_;
    
    static constexpr size_t MAX_MESSAGE_SIZE = 1048576; // 1MB
    static constexpr uint8_t PROTOCOL_VERSION = 0x20; // Version 2.0 - Client-centric
};

// Message structure
struct ControlMessage {
    MessageType type;
    uint8_t version;
    uint8_t flags;
    uint32_t sequence_number;
    std::string payload;
    Timestamp received_at;
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_CONTROL_PROTOCOL_H