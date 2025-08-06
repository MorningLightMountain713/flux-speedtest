#include "include/peer-manager.h"
#include <iostream>
#include <chrono>
#include <vector>
#include <string>
#include <cstring>
#include <algorithm>

struct ServerInfo {
    std::string host;
    int port;
};

struct ClientConfig {
    std::vector<ServerInfo> servers;
    std::string mode = "bidirectional";  // bidirectional, upload, download
    int peers = 3;
    int duration = 10;
    int chunk_size = 65536;
    bool json_output = false;
    bool help = false;
};

void showHelp() {
    std::cout << "BitTorrent-like Speedtest Client v4.0\n";
    std::cout << "Usage: speedtest-client [OPTIONS]\n\n";
    std::cout << "Options:\n";
    std::cout << "  -b, --bidirectional   Run both upload and download tests (default)\n";
    std::cout << "  -u, --upload          Run upload test only\n";
    std::cout << "  -d, --download        Run download test only\n";
    std::cout << "  -p, --peers NUM       Number of peers/connections (default: 3)\n";
    std::cout << "  -t, --time SECONDS    Test duration in seconds (default: 10)\n";
    std::cout << "  -c, --chunk-size SIZE Chunk size in bytes (default: 65536)\n";
    std::cout << "  --server HOST:PORT    Add server to connect to (can be used multiple times)\n";
    std::cout << "  --json                Output results in JSON format\n";
    std::cout << "  -h, --help            Show this help message\n\n";
    std::cout << "Examples:\n";
    std::cout << "  speedtest-client --server server1:8080 --server server2:8082\n";
    std::cout << "  speedtest-client -b -p 5 -t 15 --json --server 192.168.1.100:8080\n";
}

ClientConfig parseArguments(int argc, char* argv[]) {
    ClientConfig config;
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            config.help = true;
            return config;
        } else if (arg == "-b" || arg == "--bidirectional") {
            config.mode = "bidirectional";
        } else if (arg == "-u" || arg == "--upload") {
            config.mode = "upload";
        } else if (arg == "-d" || arg == "--download") {
            config.mode = "download";
        } else if (arg == "--json") {
            config.json_output = true;
        } else if ((arg == "-p" || arg == "--peers") && i + 1 < argc) {
            config.peers = std::atoi(argv[++i]);
        } else if ((arg == "-t" || arg == "--time") && i + 1 < argc) {
            config.duration = std::atoi(argv[++i]);
        } else if ((arg == "-c" || arg == "--chunk-size") && i + 1 < argc) {
            config.chunk_size = std::atoi(argv[++i]);
        } else if (arg == "--server" && i + 1 < argc) {
            std::string server_str = argv[++i];
            size_t colon_pos = server_str.find(':');
            if (colon_pos != std::string::npos) {
                ServerInfo server;
                server.host = server_str.substr(0, colon_pos);
                server.port = std::atoi(server_str.substr(colon_pos + 1).c_str());
                config.servers.push_back(server);
            }
        }
    }
    
    // Default servers if none specified
    if (config.servers.empty()) {
        config.servers.push_back({"127.0.0.1", 8080});
    }
    
    return config;
}

std::string getCurrentTimestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t = std::chrono::system_clock::to_time_t(now);
    auto tm = *gmtime(&time_t);
    
    char buffer[100];
    strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return std::string(buffer);
}

int main(int argc, char* argv[]) {
    ClientConfig config = parseArguments(argc, argv);
    
    if (config.help) {
        showHelp();
        return 0;
    }
    
    if (!config.json_output) {
        std::cout << "=== BitTorrent-like Speedtest Client v4.0 ===" << std::endl;
        std::cout << "Mode: " << config.mode << std::endl;
        std::cout << "Peers: " << config.peers << std::endl;
        std::cout << "Duration: " << config.duration << "s" << std::endl;
        std::cout << "Chunk Size: " << config.chunk_size << " bytes" << std::endl;
        std::cout << "Servers: ";
        for (size_t i = 0; i < config.servers.size(); ++i) {
            if (i > 0) std::cout << ", ";
            std::cout << config.servers[i].host << ":" << config.servers[i].port;
        }
        std::cout << std::endl << std::endl;
    }
    
    double total_upload_mbps = 0.0;
    double total_download_mbps = 0.0;
    int successful_connections = 0;
    int total_servers = config.servers.size();
    auto test_start_time = std::chrono::steady_clock::now();
    
    try {
        // Test each server and aggregate results
        for (const auto& server : config.servers) {
            if (!config.json_output) {
                std::cout << "Testing server: " << server.host << ":" << server.port << std::endl;
            }
            
            // Create client configuration for this server
            speedtest::PeerManager::Config pm_config;
            pm_config.control_port = server.port;
            pm_config.data_port = server.port + 1;  // Assume data port is control_port + 1
            pm_config.target_peers = config.peers;
            pm_config.server_address = server.host;
            
            // Create PeerManager with configuration
            speedtest::PeerManager peer_manager(pm_config);
            
            // Initialize the peer manager
            if (!peer_manager.initialize()) {
                if (!config.json_output) {
                    std::cerr << "Failed to initialize PeerManager for " << server.host << ":" << server.port << std::endl;
                }
                continue;
            }
            
            // Connect to the server and perform handshake
            if (!peer_manager.connectToServer(server.host)) {
                if (!config.json_output) {
                    std::cerr << "Failed to connect to server " << server.host << ":" << server.port << std::endl;
                }
                continue;
            }
            
            successful_connections++;
            if (!config.json_output) {
                std::cout << "Connected to " << server.host << ":" << server.port << std::endl;
            }
            
            // Discover peers
            if (!peer_manager.discoverPeers()) {
                if (!config.json_output) {
                    std::cerr << "Failed to discover peers for " << server.host << ":" << server.port << std::endl;
                }
                continue;
            }
            
            // Run tests based on mode
            if (config.mode == "download" || config.mode == "bidirectional") {
                auto download_results = peer_manager.runDownloadTest();
                if (download_results.total_throughput > 0) {
                    double download_mbps = download_results.total_throughput * 8.0 / 1000000.0;
                    total_download_mbps += download_mbps;
                    if (!config.json_output) {
                        std::cout << "  Download: " << download_mbps << " Mbps" << std::endl;
                    }
                }
            }
            
            if (config.mode == "upload" || config.mode == "bidirectional") {
                auto upload_results = peer_manager.runUploadTest();
                if (upload_results.total_throughput > 0) {
                    double upload_mbps = upload_results.total_throughput * 8.0 / 1000000.0;
                    total_upload_mbps += upload_mbps;
                    if (!config.json_output) {
                        std::cout << "  Upload: " << upload_mbps << " Mbps" << std::endl;
                    }
                }
            }
            
            // Cleanup
            peer_manager.stop();
        }
        
        auto test_end_time = std::chrono::steady_clock::now();
        auto test_duration_ms = std::chrono::duration_cast<std::chrono::milliseconds>(test_end_time - test_start_time).count();
        
        // Output results
        if (config.json_output) {
            std::cout << "{\n";
            std::cout << "  \"metadata\": {\n";
            std::cout << "    \"version\": \"4.0\",\n";
            std::cout << "    \"timestamp\": \"" << getCurrentTimestamp() << "\",\n";
            std::cout << "    \"test_type\": \"bittorrent_speedtest\"\n";
            std::cout << "  },\n";
            std::cout << "  \"configuration\": {\n";
            std::cout << "    \"mode\": \"" << config.mode << "\",\n";
            std::cout << "    \"peers\": " << config.peers << ",\n";
            std::cout << "    \"duration_seconds\": " << config.duration << ",\n";
            std::cout << "    \"chunk_size\": " << config.chunk_size << ",\n";
            std::cout << "    \"server_count\": " << total_servers << "\n";
            std::cout << "  },\n";
            std::cout << "  \"results\": {\n";
            std::cout << "    \"successful_connections\": " << successful_connections << ",\n";
            std::cout << "    \"total_servers\": " << total_servers << ",\n";
            std::cout << "    \"aggregate_upload_mbps\": " << total_upload_mbps << ",\n";
            std::cout << "    \"aggregate_download_mbps\": " << total_download_mbps << ",\n";
            std::cout << "    \"test_duration_ms\": " << test_duration_ms << ",\n";
            std::cout << "    \"connection_success_rate\": " << (double(successful_connections) / total_servers * 100.0) << "\n";
            std::cout << "  }\n";
            std::cout << "}\n";
        } else {
            std::cout << "\n=== Speedtest Summary ===" << std::endl;
            std::cout << "Successful Connections: " << successful_connections << "/" << total_servers << std::endl;
            std::cout << "Connection Success Rate: " << (double(successful_connections) / total_servers * 100.0) << "%" << std::endl;
            std::cout << "Aggregate Upload Speed: " << total_upload_mbps << " Mbps" << std::endl;
            std::cout << "Aggregate Download Speed: " << total_download_mbps << " Mbps" << std::endl;
            std::cout << "Test Duration: " << test_duration_ms << " ms" << std::endl;
            std::cout << "Speedtest completed successfully!" << std::endl;
        }
        
    } catch (const std::exception& e) {
        if (config.json_output) {
            std::cout << "{\n";
            std::cout << "  \"error\": \"" << e.what() << "\",\n";
            std::cout << "  \"timestamp\": \"" << getCurrentTimestamp() << "\"\n";
            std::cout << "}\n";
        } else {
            std::cerr << "Error: " << e.what() << std::endl;
        }
        return 1;
    }
    
    return 0;
}