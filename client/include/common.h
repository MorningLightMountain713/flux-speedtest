#ifndef SPEEDTEST_CLIENT_COMMON_H
#define SPEEDTEST_CLIENT_COMMON_H

#include <string>
#include <vector>
#include <chrono>
#include <cstdint>
#include <memory>

namespace speedtest {

// Type aliases
using PeerId = std::string;
using ConnectionId = std::string;
using Timestamp = std::chrono::steady_clock::time_point;

// Configuration constants
constexpr uint16_t DEFAULT_CONTROL_PORT = 8080;
constexpr uint16_t DEFAULT_DATA_PORT = 8081;
constexpr size_t DEFAULT_TARGET_PEERS = 20;
constexpr size_t MAX_PEER_CONNECTIONS = 50;
constexpr size_t DEFAULT_CHUNK_SIZE = 65536; // 64KB
constexpr size_t MIN_CHUNK_SIZE = 4096;      // 4KB
constexpr size_t MAX_CHUNK_SIZE = 1048576;   // 1MB

// Timeout constants (milliseconds)
constexpr int CONNECTION_TIMEOUT_MS = 10000;    // 10 seconds
constexpr int CONTROL_MSG_TIMEOUT_MS = 30000;   // 30 seconds
constexpr int DATA_TRANSFER_TIMEOUT_MS = 60000; // 60 seconds
constexpr int KEEPALIVE_INTERVAL_MS = 30000;    // 30 seconds

// Protocol version - Updated for client-centric architecture
constexpr uint8_t PROTOCOL_VERSION_MAJOR = 2;
constexpr uint8_t PROTOCOL_VERSION_MINOR = 0;

// Message types - Client-centric architecture (5 essential types)
enum class MessageType : uint8_t {
    HELLO = 0x01,
    UPLOAD_REQUEST = 0x02,
    DOWNLOAD_REQUEST = 0x05,    // NEW - Download speedtest request
    METRICS_REPORT = 0x03,
    GOODBYE = 0x04,
    ERROR = 0xFF
    // Removed in v2.0: PEER_REQUEST, PEER_RESPONSE, CHUNK_REQUEST, CHUNK_RESPONSE, PERFORMANCE_UPDATE, CONNECTION_STATUS
};

// Connection states
enum class ConnectionState {
    CONNECTING,
    CONNECTED,      // Added back for compatibility
    ESTABLISHED,
    ACTIVE,
    DEGRADED,
    TERMINATING,
    TERMINATED
};

// Error codes
enum class ErrorCode {
    SUCCESS = 0,
    CONNECTION_FAILED = 1,
    TIMEOUT = 2,
    PROTOCOL_ERROR = 3,
    RESOURCE_EXHAUSTED = 4,
    PEER_UNAVAILABLE = 5,
    INVALID_MESSAGE = 6,
    UNKNOWN_ERROR = 255
};

// Peer performance metrics
struct PeerMetrics {
    double upload_throughput;      // Mbps - last measured upload speed
    double download_throughput;    // Mbps - last measured download speed  
    double avg_latency;           // milliseconds - connection latency
    double reliability_score;     // 0.0-1.0 - success rate over time
    size_t total_tests;          // number of tests performed with this peer
    size_t successful_tests;     // number of successful tests
    Timestamp last_tested;       // when this peer was last used
    Timestamp last_updated;      // when metrics were last updated
    
    PeerMetrics() 
        : upload_throughput(0.0), download_throughput(0.0), avg_latency(0.0)
        , reliability_score(1.0), total_tests(0), successful_tests(0) {}
};

// Peer information structure
struct PeerInfo {
    PeerId id;
    std::string address;
    uint16_t control_port;
    uint16_t data_port;
    double estimated_throughput;
    double reliability_score;
    Timestamp last_seen;
    Timestamp added_at;
    bool active;
    std::unique_ptr<PeerMetrics> metrics; // Performance tracking
    
    // Default constructor
    PeerInfo();
    
    PeerInfo(const std::string& peer_id, const std::string& addr, 
             uint16_t ctrl_port, uint16_t data_port);
    
    PeerInfo(const PeerInfo& other);
    PeerInfo& operator=(const PeerInfo& other);
    PeerInfo(PeerInfo&& other) = default;
    PeerInfo& operator=(PeerInfo&& other) = default;
    ~PeerInfo();
    
    // Get display string for this peer
    std::string getEndpoint() const {
        return address + ":" + std::to_string(control_port) + "/" + std::to_string(data_port);
    }
};

// Performance metrics structure
struct PerformanceMetrics {
    double throughput;        // bytes per second
    double latency;          // milliseconds
    double packet_loss_rate; // percentage (0.0 - 1.0)
    double success_rate;     // percentage (0.0 - 1.0)
    size_t bytes_transferred;
    size_t chunks_transferred;
    Timestamp timestamp;
};

// Connection statistics
struct ConnectionStats {
    ConnectionId id;
    PeerId peer_id;
    ConnectionState state;
    PerformanceMetrics metrics;
    Timestamp established_at;
    Timestamp last_activity;
    size_t retry_count;
    ErrorCode last_error;
};

// SpeedTest results structure
struct SpeedTestResult {
    double total_throughput;     // bytes per second
    size_t total_bytes;          // total bytes transferred
    int active_connections;      // number of active peer connections
    int duration_ms;            // test duration in milliseconds
    std::vector<ConnectionStats> connection_stats; // per-connection stats
    
    SpeedTestResult()
        : total_throughput(0.0)
        , total_bytes(0)
        , active_connections(0) 
        , duration_ms(0) {}
};

// Utility functions
inline std::string connectionStateToString(ConnectionState state) {
    switch (state) {
        case ConnectionState::CONNECTING: return "CONNECTING";
        case ConnectionState::ESTABLISHED: return "ESTABLISHED";
        case ConnectionState::ACTIVE: return "ACTIVE";
        case ConnectionState::DEGRADED: return "DEGRADED";
        case ConnectionState::TERMINATING: return "TERMINATING";
        case ConnectionState::TERMINATED: return "TERMINATED";
        default: return "UNKNOWN";
    }
}

inline std::string errorCodeToString(ErrorCode code) {
    switch (code) {
        case ErrorCode::SUCCESS: return "SUCCESS";
        case ErrorCode::CONNECTION_FAILED: return "CONNECTION_FAILED";
        case ErrorCode::TIMEOUT: return "TIMEOUT";
        case ErrorCode::PROTOCOL_ERROR: return "PROTOCOL_ERROR";
        case ErrorCode::RESOURCE_EXHAUSTED: return "RESOURCE_EXHAUSTED";
        case ErrorCode::PEER_UNAVAILABLE: return "PEER_UNAVAILABLE";
        case ErrorCode::INVALID_MESSAGE: return "INVALID_MESSAGE";
        case ErrorCode::UNKNOWN_ERROR: return "UNKNOWN_ERROR";
        default: return "UNDEFINED_ERROR";
    }
}

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_COMMON_H