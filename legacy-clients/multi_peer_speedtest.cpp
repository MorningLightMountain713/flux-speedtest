#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <signal.h>
#include <cstring>
#include "client/include/peer-pool.h"
#include "client/include/multi-peer-connection.h"

using namespace speedtest;

// Multi-peer speedtest orchestrator
class MultiPeerSpeedTest {
private:
    PeerPool peer_pool_;
    MultiPeerConnection connection_manager_;
    
    size_t target_peer_count_;
    int test_duration_seconds_;
    size_t chunk_size_kb_;
    bool verbose_;

public:
    MultiPeerSpeedTest(size_t target_peers = 3, int duration = 10, size_t chunk_kb = 64, bool verbose = true)
        : peer_pool_(PeerSelectionStrategy::PERFORMANCE_BASED)
        , connection_manager_(target_peers * 2) // Allow more connections than peers for flexibility
        , target_peer_count_(target_peers)
        , test_duration_seconds_(duration)
        , chunk_size_kb_(chunk_kb)
        , verbose_(verbose) {}
    
    // Initialize with default localhost server instances
    void setupDefaultPeers() {
        // Add multiple server instances on different port pairs
        peer_pool_.addPeer("127.0.0.1", 8080, 8081); // Primary server
        peer_pool_.addPeer("127.0.0.1", 8082, 8083); // Secondary server  
        peer_pool_.addPeer("127.0.0.1", 8084, 8085); // Tertiary server
        peer_pool_.addPeer("127.0.0.1", 8086, 8087); // Quaternary server
        peer_pool_.addPeer("127.0.0.1", 8088, 8089); // Quinary server
        
        if (verbose_) {
            std::cout << "Added " << peer_pool_.size() << " default peers to pool" << std::endl;
        }
    }
    
    // Add custom peers
    bool addPeer(const std::string& address, uint16_t control_port, uint16_t data_port) {
        return peer_pool_.addPeer(address, control_port, data_port);
    }
    
    // Run upload test across multiple peers
    void runUploadTest() {
        if (verbose_) {
            std::cout << "\n======================================" << std::endl;
            std::cout << "      MULTI-PEER UPLOAD TEST" << std::endl;
            std::cout << "======================================" << std::endl;
            std::cout << "Target peers: " << target_peer_count_ << std::endl;
            std::cout << "Duration: " << test_duration_seconds_ << " seconds" << std::endl;
            std::cout << "Chunk size: " << chunk_size_kb_ << " KB" << std::endl;
            std::cout << std::endl;
        }
        
        // Select peers for this test
        auto selected_peers = peer_pool_.selectPeers(target_peer_count_);
        if (selected_peers.empty()) {
            std::cerr << "No peers available for testing!" << std::endl;
            return;
        }
        
        if (verbose_) {
            std::cout << "Connecting to " << selected_peers.size() << " peers..." << std::endl;
            for (const auto& peer : selected_peers) {
                std::cout << "  - " << peer.getEndpoint() << std::endl;
            }
            std::cout << std::endl;
        }
        
        // Establish connections
        auto connected_peers = connection_manager_.connectToPeers(selected_peers);
        if (connected_peers.empty()) {
            std::cerr << "Failed to connect to any peers!" << std::endl;
            return;
        }
        
        if (verbose_) {
            std::cout << "Successfully connected to " << connected_peers.size() << " peers" << std::endl;
            std::cout << "Starting upload test..." << std::endl;
            std::cout << std::endl;
            
            std::cout << "Peer                     Status      Upload Speed" << std::endl;
            std::cout << "----------------------   --------    ------------" << std::endl;
        }
        
        // Perform upload test
        auto result = connection_manager_.performUploadTest(test_duration_seconds_, chunk_size_kb_);
        
        // Update peer pool with results
        for (const auto& [peer_id, upload_speed] : result.peer_upload_speeds) {
            double latency = result.peer_latencies.count(peer_id) ? result.peer_latencies[peer_id] : 0.0;
            peer_pool_.updatePeerMetrics(peer_id, upload_speed, 0.0, latency, true);
        }
        
        // Display results
        displayUploadResults(result);
        
        // Cleanup
        connection_manager_.disconnectAll();
    }
    
    // Run download test across multiple peers
    void runDownloadTest() {
        if (verbose_) {
            std::cout << "\n======================================" << std::endl;
            std::cout << "     MULTI-PEER DOWNLOAD TEST" << std::endl;
            std::cout << "======================================" << std::endl;
            std::cout << "Target peers: " << target_peer_count_ << std::endl;
            std::cout << "Duration: " << test_duration_seconds_ << " seconds" << std::endl;
            std::cout << "Chunk size: " << chunk_size_kb_ << " KB" << std::endl;
            std::cout << std::endl;
        }
        
        // Select peers for this test  
        auto selected_peers = peer_pool_.selectPeers(target_peer_count_);
        if (selected_peers.empty()) {
            std::cerr << "No peers available for testing!" << std::endl;
            return;
        }
        
        if (verbose_) {
            std::cout << "Connecting to " << selected_peers.size() << " peers..." << std::endl;
            for (const auto& peer : selected_peers) {
                std::cout << "  - " << peer.getEndpoint() << std::endl;
            }
            std::cout << std::endl;
        }
        
        // Establish connections
        auto connected_peers = connection_manager_.connectToPeers(selected_peers);
        if (connected_peers.empty()) {
            std::cerr << "Failed to connect to any peers!" << std::endl;
            return;
        }
        
        if (verbose_) {
            std::cout << "Successfully connected to " << connected_peers.size() << " peers" << std::endl;
            std::cout << "Starting download test..." << std::endl;
            std::cout << std::endl;
            
            std::cout << "Peer                     Status      Download Speed" << std::endl;
            std::cout << "----------------------   --------    --------------" << std::endl;
        }
        
        // Perform download test
        auto result = connection_manager_.performDownloadTest(test_duration_seconds_, chunk_size_kb_);
        
        // Update peer pool with results
        for (const auto& [peer_id, download_speed] : result.peer_download_speeds) {
            double latency = result.peer_latencies.count(peer_id) ? result.peer_latencies[peer_id] : 0.0;
            peer_pool_.updatePeerMetrics(peer_id, 0.0, download_speed, latency, true);
        }
        
        // Display results
        displayDownloadResults(result);
        
        // Cleanup
        connection_manager_.disconnectAll();
    }
    
    // Run full bidirectional test
    void runBidirectionalTest() {
        if (verbose_) {
            std::cout << "Multi-Peer Bidirectional Speedtest" << std::endl;
            std::cout << "===================================" << std::endl;
            std::cout << "Running upload test first..." << std::endl;
        }
        
        runUploadTest();
        
        // Brief pause between tests
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        
        if (verbose_) {
            std::cout << "\nRunning download test..." << std::endl;
        }
        
        runDownloadTest();
        
        // Display combined summary
        displayFinalSummary();
    }
    
    // Display peer pool statistics
    void displayPeerStats() {
        auto stats = peer_pool_.getStats();
        
        std::cout << "\n======================================" << std::endl;
        std::cout << "        PEER POOL STATISTICS" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << "Total peers: " << stats.total_peers << std::endl;
        std::cout << "Active peers: " << stats.active_peers << std::endl;
        std::cout << "Average performance score: " << std::fixed << std::setprecision(2) 
                  << stats.avg_performance_score << std::endl;
        std::cout << "Best upload speed: " << stats.best_upload_speed << " Mbps" << std::endl;
        std::cout << "Best download speed: " << stats.best_download_speed << " Mbps" << std::endl;
        if (!stats.best_performer_id.empty()) {
            std::cout << "Best performer: " << stats.best_performer_id << std::endl;
        }
        std::cout << std::endl;
    }

private:
    void displayUploadResults(const MultiPeerResult& result) {
        // Display per-peer results
        for (const auto& [peer_id, upload_speed] : result.peer_upload_speeds) {
            std::string status = "ACTIVE";
            double latency = result.peer_latencies.count(peer_id) ? result.peer_latencies[peer_id] : 0.0;
            
            std::cout << std::left << std::setw(23) << peer_id << "  ";
            std::cout << std::setw(8) << status << "  ";
            std::cout << std::fixed << std::setprecision(1) << std::setw(8) << upload_speed << " Mbps";
            if (peer_id == result.best_upload_peer) {
                std::cout << " [BEST]";
            }
            std::cout << std::endl;
        }
        
        std::cout << "----------------------   --------    ------------" << std::endl;
        
        // Display aggregate results
        std::cout << "\n======================================" << std::endl;
        std::cout << "      UPLOAD TEST COMPLETE" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Test duration:        " << result.test_duration_seconds << " seconds" << std::endl;
        std::cout << "Successful connections: " << result.successful_connections << "/" << result.total_peers_attempted << std::endl;
        std::cout << "Total data uploaded:  " << (result.total_bytes_transferred / (1024.0 * 1024.0)) << " MB" << std::endl;
        std::cout << "Aggregate upload speed: " << result.aggregate_upload_mbps << " Mbps" << std::endl;
        std::cout << "Best single peer:     " << result.best_upload_speed << " Mbps (" << result.best_upload_peer << ")" << std::endl;
        std::cout << std::endl;
    }
    
    void displayDownloadResults(const MultiPeerResult& result) {
        // Display per-peer results
        for (const auto& [peer_id, download_speed] : result.peer_download_speeds) {
            std::string status = "ACTIVE";
            double latency = result.peer_latencies.count(peer_id) ? result.peer_latencies[peer_id] : 0.0;
            
            std::cout << std::left << std::setw(23) << peer_id << "  ";
            std::cout << std::setw(8) << status << "  ";
            std::cout << std::fixed << std::setprecision(1) << std::setw(8) << download_speed << " Mbps";
            if (peer_id == result.best_download_peer) {
                std::cout << " [BEST]";
            }
            std::cout << std::endl;
        }
        
        std::cout << "----------------------   --------    --------------" << std::endl;
        
        // Display aggregate results
        std::cout << "\n======================================" << std::endl;
        std::cout << "     DOWNLOAD TEST COMPLETE" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Test duration:          " << result.test_duration_seconds << " seconds" << std::endl;
        std::cout << "Successful connections: " << result.successful_connections << "/" << result.total_peers_attempted << std::endl;
        std::cout << "Total data downloaded:  " << (result.total_bytes_transferred / (1024.0 * 1024.0)) << " MB" << std::endl;
        std::cout << "Aggregate download speed: " << result.aggregate_download_mbps << " Mbps" << std::endl;
        std::cout << "Best single peer:       " << result.best_download_speed << " Mbps (" << result.best_download_peer << ")" << std::endl;
        std::cout << std::endl;
    }
    
    void displayFinalSummary() {
        auto stats = peer_pool_.getStats();
        
        std::cout << "\n===========================================" << std::endl;
        std::cout << "    MULTI-PEER BIDIRECTIONAL SUMMARY" << std::endl;
        std::cout << "===========================================" << std::endl;
        std::cout << std::fixed << std::setprecision(1);
        std::cout << "Total aggregate upload:   " << stats.best_upload_speed << " Mbps" << std::endl;
        std::cout << "Total aggregate download: " << stats.best_download_speed << " Mbps" << std::endl;
        std::cout << "Combined bandwidth:       " << (stats.best_upload_speed + stats.best_download_speed) << " Mbps" << std::endl;
        std::cout << "Active peer connections:  " << stats.active_peers << std::endl;
        std::cout << "\nBitTorrent-like optimization: CLIENT INTELLIGENCE ENABLED" << std::endl;
        std::cout << "===========================================" << std::endl;
        std::cout << std::endl;
    }
};

// Global test instance for signal handling
MultiPeerSpeedTest* g_test = nullptr;

void signal_handler(int sig) {
    if (g_test) {
        std::cout << "\n\nMulti-peer test interrupted by user" << std::endl;
        exit(0);
    }
}

void printUsage(const char* program_name) {
    std::cout << "Usage: " << program_name << " [OPTIONS]" << std::endl;
    std::cout << "\nOptions:" << std::endl;
    std::cout << "  -u              Run upload test only" << std::endl;
    std::cout << "  -d              Run download test only" << std::endl;
    std::cout << "  -b              Run bidirectional test (default)" << std::endl;
    std::cout << "  -p PEERS        Number of peers to use (default: 3)" << std::endl;
    std::cout << "  -t DURATION     Test duration in seconds (default: 10)" << std::endl;
    std::cout << "  -c CHUNK_KB     Chunk size in KB (default: 64)" << std::endl;
    std::cout << "  -s              Show peer statistics after test" << std::endl;
    std::cout << "  -q              Quiet mode (minimal output)" << std::endl;
    std::cout << "  -h, --help      Show this help message" << std::endl;
    std::cout << "\nExamples:" << std::endl;
    std::cout << "  " << program_name << " -p 5 -t 15      # Test with 5 peers for 15 seconds" << std::endl;
    std::cout << "  " << program_name << " -u -p 3         # Upload test only with 3 peers" << std::endl;
    std::cout << "  " << program_name << " -d -t 30        # Download test for 30 seconds" << std::endl;
}

int main(int argc, char* argv[]) {
    // Default parameters
    std::string test_mode = "bidirectional"; // upload, download, bidirectional
    size_t peer_count = 3;
    int duration = 10;
    size_t chunk_kb = 64;
    bool show_stats = false;
    bool verbose = true;
    
    // Parse command line arguments
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-u") {
            test_mode = "upload";
        } else if (arg == "-d") {
            test_mode = "download";
        } else if (arg == "-b") {
            test_mode = "bidirectional";
        } else if (arg == "-p" && i + 1 < argc) {
            peer_count = std::atoi(argv[++i]);
        } else if (arg == "-t" && i + 1 < argc) {
            duration = std::atoi(argv[++i]);
        } else if (arg == "-c" && i + 1 < argc) {
            chunk_kb = std::atoi(argv[++i]);
        } else if (arg == "-s") {
            show_stats = true;
        } else if (arg == "-q") {
            verbose = false;
        } else if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            printUsage(argv[0]);
            return 1;
        }
    }
    
    // Validate parameters
    if (peer_count < 1 || peer_count > 10) {
        std::cerr << "Peer count must be between 1 and 10" << std::endl;
        return 1;
    }
    
    if (duration < 1 || duration > 300) {
        std::cerr << "Duration must be between 1 and 300 seconds" << std::endl;
        return 1;
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    
    // Create and configure test
    MultiPeerSpeedTest test(peer_count, duration, chunk_kb, verbose);
    g_test = &test;
    
    // Setup default peers (multiple localhost servers)
    test.setupDefaultPeers();
    
    // Print header
    if (verbose) {
        std::cout << "Multi-Peer Speedtest - BitTorrent-like Client Architecture" << std::endl;
        std::cout << "==========================================================" << std::endl;
        std::cout << "Test mode: " << test_mode << std::endl;
        std::cout << "Peer count: " << peer_count << std::endl;
        std::cout << "Duration: " << duration << " seconds per test" << std::endl;
        std::cout << "Chunk size: " << chunk_kb << " KB" << std::endl;
        std::cout << std::endl;
    }
    
    // Run tests based on mode
    if (test_mode == "upload") {
        test.runUploadTest();
    } else if (test_mode == "download") {
        test.runDownloadTest();
    } else {
        test.runBidirectionalTest();
    }
    
    // Show peer statistics if requested
    if (show_stats) {
        test.displayPeerStats();
    }
    
    return 0;
}