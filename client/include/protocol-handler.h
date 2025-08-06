#ifndef SPEEDTEST_CLIENT_PROTOCOL_HANDLER_H
#define SPEEDTEST_CLIENT_PROTOCOL_HANDLER_H

#include "common.h"
#include "control-protocol.h"
#include <memory>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <atomic>
#include <thread>
#include <map>

namespace speedtest {

// Protocol state machine states - Simplified for client-centric architecture
enum class ProtocolState {
    DISCONNECTED,
    CONNECTING,
    HELLO_SENT,
    AUTHENTICATED,
    UPLOAD_REQUESTING,  // Replaces PEER_REQUESTING and CHUNK_REQUESTING
    UPLOADING,          // Replaces PEER_RECEIVED and ACTIVE
    DISCONNECTING,
    ERROR_STATE
    // Removed: PEER_REQUESTING, PEER_RECEIVED, CHUNK_REQUESTING (simplified flow)
};

// Pending request structure
struct PendingRequest {
    uint32_t sequence_number;
    MessageType expected_response;
    std::string request_data;
    Timestamp sent_at;
    std::function<void(const ControlMessage&)> callback;
    std::function<void(ErrorCode)> error_callback;
};

class ProtocolHandler {
public:
    // Configuration
    struct Config {
        int response_timeout_ms;
        int max_pending_requests;
        int keepalive_interval_ms;
        bool enable_automatic_retries;
        int max_retry_attempts;
        
        Config() 
            : response_timeout_ms(30000)
            , max_pending_requests(100)
            , keepalive_interval_ms(60000)
            , enable_automatic_retries(true)
            , max_retry_attempts(3) {}
    };

    // Callbacks for protocol events
    using AuthenticatedCallback = std::function<void(const std::string& server_id, int peer_count)>;
    using PeerListCallback = std::function<void(const std::vector<PeerInfo>& peers)>;
    using ChunkResponseCallback = std::function<void(const std::string& session_id, bool accepted)>;
    using ErrorCallback = std::function<void(ErrorCode, const std::string& message)>;

    ProtocolHandler(const Config& config = Config());
    ~ProtocolHandler();

    // Connection management
    bool initialize(int control_socket_fd);
    void shutdown();
    bool isConnected() const { return state_.load() != ProtocolState::DISCONNECTED; }
    ProtocolState getState() const { return state_.load(); }

    // Protocol operations
    bool sendHelloAndWait(const std::string& client_id = "", int timeout_ms = 10000);
    bool requestPeers(size_t count, const std::vector<PeerId>& exclude_peers = {});
    bool requestChunks(const std::string& session_id, size_t chunk_size, size_t chunk_count);
    bool sendPerformanceUpdate(const PeerId& peer_id, const PerformanceMetrics& metrics);
    bool sendConnectionStatus(const PeerId& peer_id, const std::string& status);
    bool sendGoodbye(const std::string& reason = "client_shutdown");

    // Async operations with callbacks
    void requestPeersAsync(size_t count, PeerListCallback callback, 
                          const std::vector<PeerId>& exclude_peers = {});
    void requestChunksAsync(const std::string& session_id, size_t chunk_size, 
                           size_t chunk_count, ChunkResponseCallback callback);

    // Event callbacks
    void setAuthenticatedCallback(AuthenticatedCallback callback);
    void setPeerListCallback(PeerListCallback callback);
    void setChunkResponseCallback(ChunkResponseCallback callback);
    void setErrorCallback(ErrorCallback callback);

    // Protocol state queries
    std::string getServerInfo() const;
    int getPeerCount() const { return peer_count_.load(); }
    std::vector<PeerInfo> getLastPeerList() const;

    // Statistics
    size_t getPendingRequestCount() const;
    PerformanceMetrics getProtocolMetrics() const;

private:
    Config config_;
    std::atomic<ProtocolState> state_;
    std::unique_ptr<ControlProtocol> control_protocol_;
    
    // Socket management
    int control_socket_fd_;
    std::atomic<bool> running_;
    std::unique_ptr<std::thread> message_thread_;
    std::unique_ptr<std::thread> timeout_thread_;

    // Request management
    mutable std::mutex requests_mutex_;
    std::map<uint32_t, std::unique_ptr<PendingRequest>> pending_requests_;
    uint32_t next_sequence_number_;

    // Protocol data
    mutable std::mutex protocol_data_mutex_;
    std::string server_id_;
    std::string client_id_;
    std::atomic<int> peer_count_;
    std::vector<PeerInfo> last_peer_list_;

    // Event callbacks
    AuthenticatedCallback authenticated_callback_;
    PeerListCallback peer_list_callback_;
    ChunkResponseCallback chunk_response_callback_;
    ErrorCallback error_callback_;

    // Synchronization for blocking operations
    std::mutex wait_mutex_;
    std::condition_variable wait_cv_;
    std::atomic<bool> wait_condition_;

    // Protocol metrics
    mutable std::mutex metrics_mutex_;
    PerformanceMetrics protocol_metrics_;
    
    // Thread functions
    void messageProcessingLoop();
    void timeoutProcessingLoop();

    // Message handling
    // Message handlers - Client-centric architecture (4 message types)
    void handleIncomingMessage(const ControlMessage& message);
    void handleHelloResponse(const ControlMessage& message);     // Server HELLO response
    void handleUploadResponse(const ControlMessage& message);    // Server UPLOAD_REQUEST confirmation
    void handleMetricsReport(const ControlMessage& message);     // Server METRICS_REPORT
    void handleGoodbye(const ControlMessage& message);          // Server GOODBYE confirmation
    void handleError(const ControlMessage& message);
    
    // DEPRECATED message handlers
    // void handlePeerResponse() - peer discovery removed
    // void handleChunkResponse() - replaced with handleUploadResponse()

    // Request management
    uint32_t addPendingRequest(MessageType expected_response, 
                              const std::string& request_data,
                              std::function<void(const ControlMessage&)> callback = nullptr,
                              std::function<void(ErrorCode)> error_callback = nullptr);
    bool removePendingRequest(uint32_t sequence_number);
    void timeoutPendingRequests();

    // State management
    void setState(ProtocolState new_state);
    bool isValidStateTransition(ProtocolState from, ProtocolState to) const;

    // Utility methods
    void updateProtocolMetrics(const ControlMessage& message);
    void notifyError(ErrorCode error, const std::string& message);
    
    // JSON parsing helpers
    bool parseHelloResponse(const std::string& json, std::string& server_id, int& peer_count);
    bool parsePeerResponse(const std::string& json, std::vector<PeerInfo>& peers);
    bool parseChunkResponse(const std::string& json, std::string& session_id, bool& accepted);
    bool parseError(const std::string& json, ErrorCode& error_code, std::string& error_message);
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_PROTOCOL_HANDLER_H