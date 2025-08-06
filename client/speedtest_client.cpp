#include "include/peer-manager.h"
#include <iostream>
#include <chrono>

int main(int argc, char* argv[]) {
    std::string host = "127.0.0.1";
    int control_port = 8080;
    int data_port = 8081;
    
    // Parse command line arguments
    if (argc >= 2) host = argv[1];
    if (argc >= 3) control_port = std::atoi(argv[2]);
    if (argc >= 4) data_port = std::atoi(argv[3]);
    
    std::cout << "=== BitTorrent-like Speedtest Client v4.0 ===" << std::endl;
    std::cout << "Connecting to: " << host << ":" << control_port << "/" << data_port << std::endl;
    
    try {
        // Create client configuration
        speedtest::PeerManager::Config config;
        config.control_port = control_port;
        config.data_port = data_port;
        config.target_peers = 5;  // Start with 5 peers for Phase 4
        config.server_address = host;
        
        // Create PeerManager with configuration
        speedtest::PeerManager peer_manager(config);
        
        // Initialize the peer manager
        if (!peer_manager.initialize()) {
            std::cerr << "Failed to initialize PeerManager" << std::endl;
            return 1;
        }
        
        std::cout << "PeerManager initialized successfully" << std::endl;
        
        // Connect to the server and perform handshake
        std::cout << "Connecting to server..." << std::endl;
        if (!peer_manager.connectToServer(host)) {
            std::cerr << "Failed to connect to server" << std::endl;
            return 1;
        }
        
        std::cout << "Connected and authenticated with server" << std::endl;
        
        // Discover peers
        std::cout << "Discovering peers..." << std::endl;
        if (!peer_manager.discoverPeers()) {
            std::cerr << "Failed to discover peers" << std::endl;
            return 1;
        }
        
        auto peer_count = peer_manager.getAvailablePeerCount();
        std::cout << "Discovered " << peer_count << " peers" << std::endl;
        
        // Run download speedtest
        std::cout << "\\n=== Running Download Test ===" << std::endl;
        auto download_results = peer_manager.runDownloadTest();
        
        if (download_results.total_throughput > 0) {
            std::cout << "Download Results:" << std::endl;
            std::cout << "  Total Throughput: " << (download_results.total_throughput * 8.0 / 1000000.0) << " Mbps" << std::endl;
            std::cout << "  Bytes Transferred: " << download_results.total_bytes << " bytes" << std::endl;
            std::cout << "  Active Connections: " << download_results.active_connections << std::endl;
            std::cout << "  Test Duration: " << download_results.duration_ms << " ms" << std::endl;
        } else {
            std::cout << "Download test failed or returned no data" << std::endl;
        }
        
        // Run upload speedtest
        std::cout << "\\n=== Running Upload Test ===" << std::endl;
        auto upload_results = peer_manager.runUploadTest();
        
        if (upload_results.total_throughput > 0) {
            std::cout << "Upload Results:" << std::endl;
            std::cout << "  Total Throughput: " << (upload_results.total_throughput * 8.0 / 1000000.0) << " Mbps" << std::endl;
            std::cout << "  Bytes Transferred: " << upload_results.total_bytes << " bytes" << std::endl;
            std::cout << "  Active Connections: " << upload_results.active_connections << std::endl;
            std::cout << "  Test Duration: " << upload_results.duration_ms << " ms" << std::endl;
        } else {
            std::cout << "Upload test failed or returned no data" << std::endl;
        }
        
        // Show summary
        std::cout << "\\n=== Speedtest Summary ===" << std::endl;
        std::cout << "Download: " << (download_results.total_throughput * 8.0 / 1000000.0) << " Mbps" << std::endl;
        std::cout << "Upload: " << (upload_results.total_throughput * 8.0 / 1000000.0) << " Mbps" << std::endl;
        
        // Cleanup
        peer_manager.stop();
        std::cout << "Speedtest completed successfully!" << std::endl;
        
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        return 1;
    }
    
    return 0;
}