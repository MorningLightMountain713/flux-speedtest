#ifndef SPEEDTEST_CLIENT_PEER_MANAGER_H
#define SPEEDTEST_CLIENT_PEER_MANAGER_H

#include "common.h"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <map>
#include <memory>
#include <functional>

namespace speedtest {

// Forward declarations
class ControlProtocol;
class DataTransferEngine;
class PeerSelection;
class ThroughputAggregator;
class ProtocolHandler;

class PeerManager {
public:
    // Configuration structure
    struct Config {
        std::string server_address;
        uint16_t control_port;
        uint16_t data_port;
        size_t target_peers;
        size_t max_peers;
        int connection_timeout_ms;
        bool enable_optimistic_choking;
        int optimistic_choking_interval_ms;
        
        Config() 
            : server_address("localhost")
            , control_port(DEFAULT_CONTROL_PORT)
            , data_port(DEFAULT_DATA_PORT)
            , target_peers(DEFAULT_TARGET_PEERS)
            , max_peers(MAX_PEER_CONNECTIONS)
            , connection_timeout_ms(CONNECTION_TIMEOUT_MS)
            , enable_optimistic_choking(true)
            , optimistic_choking_interval_ms(30000) {}
    };

    // Callbacks
    using ConnectionCallback = std::function<void(const ConnectionStats&)>;
    using ErrorCallback = std::function<void(const PeerId&, ErrorCode)>;
    using MetricsCallback = std::function<void(const PerformanceMetrics&)>;

    explicit PeerManager(const Config& config = Config());
    ~PeerManager();

    // Prevent copying
    PeerManager(const PeerManager&) = delete;
    PeerManager& operator=(const PeerManager&) = delete;

    // Main operations
    bool initialize();
    bool start();
    void stop();
    bool isRunning() const { return running_.load(); }

    // Connection management
    bool connectToPeers(const std::vector<PeerInfo>& peers);
    bool connectToServer(const std::string& address, uint16_t control_port, uint16_t data_port);
    void disconnectPeer(const PeerId& peer_id);
    size_t getActiveConnectionCount() const;
    std::vector<ConnectionStats> getConnectionStats() const;
    
    // New API: Bulk peer addition for client-centric architecture
    bool addPeers(const std::vector<std::pair<std::string, int>>& peers);
    bool connectToMultipleServers(const std::vector<PeerInfo>& servers);
    void clearPeerPool();
    size_t getPeerPoolSize() const;
    std::vector<PeerInfo> getActivePeers() const;

    // Performance metrics
    PerformanceMetrics getAggregatedMetrics() const;
    PerformanceMetrics getPeerMetrics(const PeerId& peer_id) const;

    // Callbacks
    void setConnectionCallback(ConnectionCallback callback);
    void setErrorCallback(ErrorCallback callback);
    void setMetricsCallback(MetricsCallback callback);

    // Testing support
    void runSpeedTest(int duration_seconds);
    SpeedTestResult runDownloadTest();
    SpeedTestResult runUploadTest();
    

private:
    // Internal structures
    struct PeerConnection {
        PeerId peer_id;
        std::string address;
        uint16_t control_port;
        uint16_t data_port;
        int control_socket;
        int data_socket;
        ConnectionState state;
        std::unique_ptr<std::thread> control_thread;
        std::unique_ptr<std::thread> data_thread;
        PerformanceMetrics metrics;
        Timestamp last_activity;
        std::atomic<bool> active;
    };

    // Configuration
    Config config_;

    // State management
    std::atomic<bool> running_;
    std::atomic<bool> stopping_;

    // Thread management
    std::unique_ptr<std::thread> main_thread_;
    std::unique_ptr<std::thread> selection_thread_;
    std::unique_ptr<std::thread> monitoring_thread_;

    // Connection management
    mutable std::mutex connections_mutex_;
    std::map<PeerId, std::unique_ptr<PeerConnection>> connections_;
    std::atomic<size_t> active_connections_;

    // Components
    std::unique_ptr<ControlProtocol> control_protocol_;
    std::unique_ptr<DataTransferEngine> data_engine_;
    std::unique_ptr<PeerSelection> peer_selection_;
    std::unique_ptr<ThroughputAggregator> throughput_aggregator_;
    std::unique_ptr<ProtocolHandler> protocol_handler_;

    // Callbacks
    ConnectionCallback connection_callback_;
    ErrorCallback error_callback_;
    MetricsCallback metrics_callback_;
    
    // Phase 4.5: Available peers tracking
    mutable std::mutex available_peers_mutex_;
    std::vector<PeerInfo> available_peers_;

    // Synchronization
    std::condition_variable cv_;
    std::mutex cv_mutex_;

    // Internal methods
    void mainLoop();
    void selectionLoop();
    void monitoringLoop();
    
    bool establishConnection(const PeerInfo& peer);
    void handleControlConnection(PeerConnection* connection);
    void handleDataConnection(PeerConnection* connection);
    
    void closeConnection(PeerConnection* connection);
    void updateConnectionState(PeerConnection* connection, ConnectionState new_state);
    
    bool createSocket(int& socket_fd);
    bool connectSocket(int socket_fd, const std::string& address, uint16_t port);
    void configureSocket(int socket_fd, bool is_data_socket);
    
    // Phase 4.5: Multi-peer data transfer helpers
    size_t downloadFromSinglePeer(const PeerInfo& peer, int duration_ms);
    size_t uploadToSinglePeer(const PeerInfo& peer, int duration_ms);
    
    void performOptimisticChoking();
    void redistributeWorkload();
    
    void notifyConnectionChange(const ConnectionStats& stats);
    void notifyError(const PeerId& peer_id, ErrorCode error);
    void notifyMetrics(const PerformanceMetrics& metrics);
    
    static ConnectionId generateConnectionId();
};

} // namespace speedtest

#endif // SPEEDTEST_CLIENT_PEER_MANAGER_H