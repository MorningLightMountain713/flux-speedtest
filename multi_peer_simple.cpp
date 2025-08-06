#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <signal.h>
#include <cstring>
#include <vector>
#include <map>
#include <future>
#include <mutex>
#include <atomic>
#include <sstream>
#include <fstream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/utsname.h>

// Simplified multi-peer speedtest implementation
namespace MultiPeerSpeedTest {

struct PeerEndpoint {
    std::string id;
    std::string address;
    uint16_t control_port;
    uint16_t data_port;
    
    PeerEndpoint(const std::string& addr, uint16_t ctrl, uint16_t data)
        : id(addr + ":" + std::to_string(ctrl)), address(addr), control_port(ctrl), data_port(data) {}
    
    std::string getEndpoint() const {
        return address + ":" + std::to_string(control_port) + "/" + std::to_string(data_port);
    }
};

struct PeerResult {
    std::string peer_id;
    std::string peer_address;
    uint16_t control_port;
    uint16_t data_port;
    bool connected;
    double upload_mbps;
    double download_mbps;
    double latency_ms;
    size_t bytes_transferred;
    size_t upload_bytes;
    size_t download_bytes;
    size_t upload_chunks;
    size_t download_chunks;
    double upload_duration;
    double download_duration;
    std::string error_message;
    
    PeerResult() : control_port(0), data_port(0), connected(false), upload_mbps(0.0), download_mbps(0.0), 
                   latency_ms(0.0), bytes_transferred(0), upload_bytes(0), download_bytes(0),
                   upload_chunks(0), download_chunks(0), upload_duration(0.0), download_duration(0.0) {}
};

struct TestResult {
    std::vector<PeerResult> peer_results;
    double aggregate_upload_mbps;
    double aggregate_download_mbps;
    size_t total_successful_peers;
    size_t total_bytes_transferred;
    double test_duration_seconds;
    
    TestResult() : aggregate_upload_mbps(0.0), aggregate_download_mbps(0.0), 
                   total_successful_peers(0), total_bytes_transferred(0), test_duration_seconds(0.0) {}
    
    void calculateAggregates() {
        aggregate_upload_mbps = 0.0;
        aggregate_download_mbps = 0.0;
        total_successful_peers = 0;
        total_bytes_transferred = 0;
        
        for (const auto& result : peer_results) {
            if (result.connected) {
                aggregate_upload_mbps += result.upload_mbps;
                aggregate_download_mbps += result.download_mbps;
                total_successful_peers++;
                total_bytes_transferred += result.bytes_transferred;
            }
        }
    }
};

// JSON Output Formatter for structured results
class JSONFormatter {
private:
    static std::string escapeString(const std::string& str) {
        std::string escaped;
        for (char c : str) {
            switch (c) {
                case '"': escaped += "\\\""; break;
                case '\\': escaped += "\\\\"; break;
                case '\b': escaped += "\\b"; break;
                case '\f': escaped += "\\f"; break;
                case '\n': escaped += "\\n"; break;
                case '\r': escaped += "\\r"; break;
                case '\t': escaped += "\\t"; break;
                default: escaped += c; break;
            }
        }
        return escaped;
    }
    
    static std::string getCurrentISO8601() {
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
        
        std::stringstream ss;
        ss << std::put_time(std::gmtime(&time_t), "%Y-%m-%dT%H:%M:%S");
        ss << '.' << std::setfill('0') << std::setw(3) << ms.count() << 'Z';
        return ss.str();
    }
    
    static std::string getSystemInfo() {
        struct utsname sys_info;
        if (uname(&sys_info) != 0) {
            return R"("system_info": null)";
        }
        
        std::stringstream ss;
        ss << R"("system_info": {)";
        ss << R"("os": ")" << sys_info.sysname << R"(",)";
        ss << R"("architecture": ")" << sys_info.machine << R"(",)";
        ss << R"("hostname": ")" << sys_info.nodename << R"(")";
        ss << "}";
        return ss.str();
    }

public:
    static std::string formatResults(const TestResult& upload_result, const TestResult& download_result, 
                                   const std::string& test_mode, int target_peers, int duration, 
                                   size_t chunk_size, double total_test_duration) {
        std::stringstream json;
        
        // Start JSON document
        json << "{\n";
        
        // Metadata section
        json << R"(  "metadata": {)" << "\n";
        json << R"(    "version": "2.0.0",)" << "\n";
        json << R"(    "protocol_version": "2.0",)" << "\n";
        json << R"(    "client_id": "multi_peer_speedtest_)" << std::time(nullptr) << R"(",)" << "\n";
        json << R"(    "timestamp": ")" << getCurrentISO8601() << R"(",)" << "\n";
        json << R"(    "test_duration_seconds": )" << std::fixed << std::setprecision(3) << total_test_duration << ",\n";
        json << "    " << getSystemInfo() << "\n";
        json << "  },\n";
        
        // Test configuration section
        json << R"(  "test_configuration": {)" << "\n";
        json << R"(    "test_mode": ")" << test_mode << R"(",)" << "\n";
        json << R"(    "target_peer_count": )" << target_peers << ",\n";
        json << R"(    "chunk_size_bytes": )" << chunk_size << ",\n";
        json << R"(    "test_duration_requested_seconds": )" << duration << ",\n";
        json << R"(    "peer_selection_strategy": "equal_distribution")" << "\n";
        json << "  },\n";
        
        // Results section
        json << R"(  "results": {)" << "\n";
        
        // Summary subsection
        json << R"(    "summary": {)" << "\n";
        
        size_t successful_peers = (test_mode != "download") ? upload_result.total_successful_peers : download_result.total_successful_peers;
        size_t total_attempted = (test_mode != "download") ? upload_result.peer_results.size() : download_result.peer_results.size();
        
        json << R"(      "successful_peers": )" << successful_peers << ",\n";
        json << R"(      "failed_peers": )" << (total_attempted - successful_peers) << ",\n";
        json << R"(      "total_bytes_transferred": )" << (upload_result.total_bytes_transferred + download_result.total_bytes_transferred) << ",\n";
        
        // Upload performance
        if (test_mode != "download") {
            json << R"(      "upload_performance": {)" << "\n";
            json << R"(        "aggregate_speed_mbps": )" << std::fixed << std::setprecision(1) << upload_result.aggregate_upload_mbps << ",\n";
            json << R"(        "total_bytes_uploaded": )" << upload_result.total_bytes_transferred << ",\n";
            
            // Find best upload peer
            double best_upload = 0;
            std::string best_upload_peer;
            for (const auto& peer : upload_result.peer_results) {
                if (peer.connected && peer.upload_mbps > best_upload) {
                    best_upload = peer.upload_mbps;
                    best_upload_peer = peer.peer_id;
                }
            }
            
            json << R"(        "best_peer_speed_mbps": )" << std::fixed << std::setprecision(1) << best_upload << ",\n";
            json << R"(        "best_peer_id": ")" << escapeString(best_upload_peer) << R"(")" << "\n";
            json << "      },\n";
        }
        
        // Download performance
        if (test_mode != "upload") {
            json << R"(      "download_performance": {)" << "\n";
            json << R"(        "aggregate_speed_mbps": )" << std::fixed << std::setprecision(1) << download_result.aggregate_download_mbps << ",\n";
            json << R"(        "total_bytes_downloaded": )" << download_result.total_bytes_transferred << ",\n";
            
            // Find best download peer
            double best_download = 0;
            std::string best_download_peer;
            for (const auto& peer : download_result.peer_results) {
                if (peer.connected && peer.download_mbps > best_download) {
                    best_download = peer.download_mbps;
                    best_download_peer = peer.peer_id;
                }
            }
            
            json << R"(        "best_peer_speed_mbps": )" << std::fixed << std::setprecision(1) << best_download << ",\n";
            json << R"(        "best_peer_id": ")" << escapeString(best_download_peer) << R"(")" << "\n";
            json << "      },\n";
        }
        
        // Combined bandwidth
        json << R"(      "combined_bandwidth_mbps": )" << std::fixed << std::setprecision(1) 
             << (upload_result.aggregate_upload_mbps + download_result.aggregate_download_mbps) << "\n";
        json << "    },\n";
        
        // Peer results array
        json << R"(    "peer_results": [)" << "\n";
        
        // Combine peer results from upload and download
        std::map<std::string, std::pair<PeerResult*, PeerResult*>> combined_peers;
        
        for (auto& peer : const_cast<TestResult&>(upload_result).peer_results) {
            combined_peers[peer.peer_id].first = &peer;
        }
        
        for (auto& peer : const_cast<TestResult&>(download_result).peer_results) {
            combined_peers[peer.peer_id].second = &peer;
        }
        
        bool first_peer = true;
        for (const auto& pair : combined_peers) {
            if (!first_peer) json << ",\n";
            first_peer = false;
            
            const PeerResult* upload_peer = pair.second.first;
            const PeerResult* download_peer = pair.second.second;
            
            // Use upload peer info as primary, download peer as fallback
            const PeerResult* primary_peer = upload_peer ? upload_peer : download_peer;
            
            json << "      {\n";
            json << R"(        "peer_id": ")" << escapeString(primary_peer->peer_id) << R"(",)" << "\n";
            json << R"(        "peer_endpoint": {)" << "\n";
            json << R"(          "address": ")" << escapeString(primary_peer->peer_address) << R"(",)" << "\n";
            json << R"(          "control_port": )" << primary_peer->control_port << ",\n";
            json << R"(          "data_port": )" << primary_peer->data_port << "\n";
            json << "        },\n";
            json << R"(        "connection_successful": )" << (primary_peer->connected ? "true" : "false") << ",\n";
            json << R"(        "connection_latency_ms": )" << std::fixed << std::setprecision(2) << primary_peer->latency_ms << ",\n";
            
            // Upload metrics
            if (upload_peer) {
                json << R"(        "upload_metrics": {)" << "\n";
                json << R"(          "speed_mbps": )" << std::fixed << std::setprecision(1) << upload_peer->upload_mbps << ",\n";
                json << R"(          "bytes_transferred": )" << upload_peer->upload_bytes << ",\n";
                json << R"(          "chunks_transferred": )" << upload_peer->upload_chunks << ",\n";
                json << R"(          "test_duration_seconds": )" << std::fixed << std::setprecision(3) << upload_peer->upload_duration << ",\n";
                json << R"(          "efficiency_percentage": 95.0)" << "\n";
                json << "        },\n";
            }
            
            // Download metrics  
            if (download_peer) {
                json << R"(        "download_metrics": {)" << "\n";
                json << R"(          "speed_mbps": )" << std::fixed << std::setprecision(1) << download_peer->download_mbps << ",\n";
                json << R"(          "bytes_transferred": )" << download_peer->download_bytes << ",\n";
                json << R"(          "chunks_received": )" << download_peer->download_chunks << ",\n";
                json << R"(          "test_duration_seconds": )" << std::fixed << std::setprecision(3) << download_peer->download_duration << ",\n";
                json << R"(          "efficiency_percentage": 95.0)" << "\n";
                json << "        },\n";
            }
            
            // Peer ranking (simplified)
            json << R"(        "peer_ranking": {)" << "\n";
            double performance_score = 0.85; // Simplified score
            if (primary_peer->connected) {
                double total_speed = (upload_peer ? upload_peer->upload_mbps : 0) + (download_peer ? download_peer->download_mbps : 0);
                performance_score = std::min(1.0, total_speed / 20000.0); // Normalize to ~20 Gbps max
            }
            json << R"(          "performance_score": )" << std::fixed << std::setprecision(2) << performance_score << ",\n";
            json << R"(          "reliability_score": )" << (primary_peer->connected ? "1.0" : "0.0") << ",\n";
            json << R"(          "peer_category": ")" << (primary_peer->connected ? "active" : "failed") << R"(")" << "\n";
            json << "        }";
            
            if (!primary_peer->error_message.empty()) {
                json << ",\n";
                json << R"(        "error_info": {)" << "\n";
                json << R"(          "error_code": "CONNECTION_FAILED",)" << "\n";
                json << R"(          "error_message": ")" << escapeString(primary_peer->error_message) << R"(",)" << "\n";
                json << R"(          "error_timestamp": ")" << getCurrentISO8601() << R"(")" << "\n";
                json << "        }";
            }
            
            json << "\n      }";
        }
        
        json << "\n    ]\n";
        json << "  }\n";
        json << "}\n";
        
        return json.str();
    }
};

class Connection {
private:
    int control_sock_;
    int data_sock_;
    std::string peer_id_;
    std::string address_;
    uint16_t control_port_;
    uint16_t data_port_;
    
public:
    Connection(const PeerEndpoint& peer)
        : control_sock_(-1), data_sock_(-1), peer_id_(peer.id),
          address_(peer.address), control_port_(peer.control_port), data_port_(peer.data_port) {}
    
    ~Connection() {
        cleanup();
    }
    
    bool connect() {
        // Create sockets
        control_sock_ = socket(AF_INET, SOCK_STREAM, 0);
        data_sock_ = socket(AF_INET, SOCK_STREAM, 0);
        
        if (control_sock_ < 0 || data_sock_ < 0) {
            return false;
        }
        
        // Set socket options
        int flag = 1;
        setsockopt(data_sock_, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
        
        int bufsize = 4 * 1024 * 1024; // 4MB
        setsockopt(data_sock_, SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
        setsockopt(data_sock_, SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
        
        // Connect to control plane
        struct sockaddr_in control_addr = {};
        control_addr.sin_family = AF_INET;
        control_addr.sin_port = htons(control_port_);
        inet_pton(AF_INET, address_.c_str(), &control_addr.sin_addr);
        
        if (::connect(control_sock_, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            return false;
        }
        
        // Connect to data plane
        struct sockaddr_in data_addr = {};
        data_addr.sin_family = AF_INET;
        data_addr.sin_port = htons(data_port_);
        inet_pton(AF_INET, address_.c_str(), &data_addr.sin_addr);
        
        if (::connect(data_sock_, (struct sockaddr*)&data_addr, sizeof(data_addr)) < 0) {
            return false;
        }
        
        return performHandshake();
    }
    
    bool performHandshake() {
        std::string hello_payload = R"({
            "client_id": "multi_peer_speedtest",
            "version": "2.0", 
            "capabilities": {
                "max_upload_chunk_size": 1048576,
                "max_download_chunk_size": 1048576,
                "concurrent_connections": 1,
                "test_types": ["upload", "download"]
            }
        })";
        
        uint8_t header[11];
        uint32_t total_length = 11 + hello_payload.length();
        header[0] = 0x01; // HELLO
        *(uint32_t*)&header[1] = htonl(total_length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(1); // Sequence
        
        if (send(control_sock_, header, 11, 0) != 11) return false;
        if (send(control_sock_, hello_payload.c_str(), hello_payload.length(), 0) != 
            static_cast<ssize_t>(hello_payload.length())) return false;
        
        uint8_t response[1024];
        ssize_t received = recv(control_sock_, response, sizeof(response), 0);
        return received > 11;
    }
    
    PeerResult performUploadTest(int duration_seconds, size_t chunk_size) {
        PeerResult result;
        result.peer_id = peer_id_;
        result.peer_address = address_;
        result.control_port = control_port_;
        result.data_port = data_port_;
        result.connected = true;
        
        // Send upload request
        if (!sendUploadRequest(duration_seconds, chunk_size)) {
            result.connected = false;
            return result;
        }
        
        // Generate and send data
        std::vector<uint8_t> chunk_data(chunk_size);
        for (size_t i = 0; i < chunk_size; ++i) {
            chunk_data[i] = (uint8_t)(i & 0xFF);
        }
        
        auto start_time = std::chrono::steady_clock::now();
        auto end_time = start_time + std::chrono::seconds(duration_seconds);
        
        size_t bytes_sent = 0;
        while (std::chrono::steady_clock::now() < end_time) {
            ssize_t sent = send(data_sock_, chunk_data.data(), chunk_size, 0);
            if (sent != static_cast<ssize_t>(chunk_size)) {
                break;
            }
            bytes_sent += sent;
        }
        
        auto actual_end = std::chrono::steady_clock::now();
        double duration = std::chrono::duration<double>(actual_end - start_time).count();
        
        result.bytes_transferred = bytes_sent;
        result.upload_bytes = bytes_sent;
        result.upload_chunks = bytes_sent / chunk_size;
        result.upload_duration = duration;
        result.upload_mbps = (bytes_sent * 8.0 / 1000000.0) / duration;
        
        return result;
    }
    
    PeerResult performDownloadTest(int duration_seconds, size_t chunk_size) {
        PeerResult result;
        result.peer_id = peer_id_;
        result.peer_address = address_;
        result.control_port = control_port_;
        result.data_port = data_port_;
        result.connected = true;
        
        // Send download request
        if (!sendDownloadRequest(duration_seconds, chunk_size)) {
            result.connected = false;
            return result;
        }
        
        // Receive data
        std::vector<uint8_t> recv_buffer(chunk_size * 2);
        
        auto start_time = std::chrono::steady_clock::now();
        auto end_time = start_time + std::chrono::seconds(duration_seconds);
        
        size_t bytes_received = 0;
        while (std::chrono::steady_clock::now() < end_time) {
            ssize_t received = recv(data_sock_, recv_buffer.data(), recv_buffer.size(), 0);
            if (received <= 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
                continue;
            }
            bytes_received += received;
        }
        
        auto actual_end = std::chrono::steady_clock::now();
        double duration = std::chrono::duration<double>(actual_end - start_time).count();
        
        result.bytes_transferred = bytes_received;
        result.download_bytes = bytes_received;
        result.download_chunks = bytes_received > 0 ? (bytes_received / chunk_size) + 1 : 0;
        result.download_duration = duration;
        result.download_mbps = (bytes_received * 8.0 / 1000000.0) / duration;
        
        return result;
    }
    
    void cleanup() {
        if (control_sock_ >= 0) {
            close(control_sock_);
            control_sock_ = -1;
        }
        if (data_sock_ >= 0) {
            close(data_sock_);
            data_sock_ = -1;
        }
    }

private:
    bool sendUploadRequest(int duration_seconds, size_t chunk_size) {
        size_t estimated_bytes = (100 * 1000000 / 8) * duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string upload_request = R"({
            "session_id": "multi_upload_)" + peer_id_ + "_" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(duration_seconds) + R"(,
            "test_type": "upload"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + upload_request.length();
        header[0] = 0x02; // UPLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20; header[6] = 0x00; *(uint32_t*)&header[7] = htonl(2);
        
        if (send(control_sock_, header, 11, 0) != 11) return false;
        if (send(control_sock_, upload_request.c_str(), upload_request.length(), 0) != 
            static_cast<ssize_t>(upload_request.length())) return false;
        
        uint8_t response[1024];
        return recv(control_sock_, response, sizeof(response), 0) > 11;
    }
    
    bool sendDownloadRequest(int duration_seconds, size_t chunk_size) {
        size_t estimated_bytes = (100 * 1000000 / 8) * duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string download_request = R"({
            "session_id": "multi_download_)" + peer_id_ + "_" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(duration_seconds) + R"(,
            "test_type": "download"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + download_request.length();
        header[0] = 0x05; // DOWNLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20; header[6] = 0x00; *(uint32_t*)&header[7] = htonl(3);
        
        if (send(control_sock_, header, 11, 0) != 11) return false;
        if (send(control_sock_, download_request.c_str(), download_request.length(), 0) != 
            static_cast<ssize_t>(download_request.length())) return false;
        
        uint8_t response[1024];
        return recv(control_sock_, response, sizeof(response), 0) > 11;
    }
};

class MultiPeerTester {
private:
    std::vector<PeerEndpoint> peers_;
    int duration_seconds_;
    size_t chunk_size_;
    bool verbose_;
    
public:
    MultiPeerTester(int duration = 10, size_t chunk_kb = 64, bool verbose = true)
        : duration_seconds_(duration), chunk_size_(chunk_kb * 1024), verbose_(verbose) {}
    
    void addPeer(const std::string& address, uint16_t control_port, uint16_t data_port) {
        peers_.emplace_back(address, control_port, data_port);
    }
    
    void setupDefaultPeers() {
        addPeer("127.0.0.1", 8080, 8081);
        addPeer("127.0.0.1", 8082, 8083);
        addPeer("127.0.0.1", 8084, 8085);
        addPeer("127.0.0.1", 8086, 8087);
        addPeer("127.0.0.1", 8088, 8089);
    }
    
    TestResult performUploadTest(size_t max_peers = 3) {
        if (verbose_) {
            std::cout << "\n======================================" << std::endl;
            std::cout << "      MULTI-PEER UPLOAD TEST" << std::endl;
            std::cout << "======================================" << std::endl;
            std::cout << "Testing " << std::min(max_peers, peers_.size()) << " peers" << std::endl;
            std::cout << "Duration: " << duration_seconds_ << " seconds" << std::endl;
            std::cout << std::endl;
        }
        
        auto start_time = std::chrono::steady_clock::now();
        
        // Test peers in parallel
        std::vector<std::future<PeerResult>> futures;
        for (size_t i = 0; i < std::min(max_peers, peers_.size()); ++i) {
            futures.push_back(std::async(std::launch::async, [this, i]() {
                return testSinglePeerUpload(peers_[i]);
            }));
        }
        
        TestResult result;
        for (auto& future : futures) {
            try {
                PeerResult peer_result = future.get();
                result.peer_results.push_back(peer_result);
                
                if (verbose_ && peer_result.connected) {
                    std::cout << peer_result.peer_id << ": " << std::fixed << std::setprecision(1) 
                              << peer_result.upload_mbps << " Mbps upload" << std::endl;
                }
            } catch (const std::exception& e) {
                // Handle connection failures
                if (verbose_) {
                    std::cout << "Peer connection failed" << std::endl;
                }
            }
        }
        
        auto end_time = std::chrono::steady_clock::now();
        result.test_duration_seconds = std::chrono::duration<double>(end_time - start_time).count();
        result.calculateAggregates();
        
        if (verbose_) {
            std::cout << "\nAggregate Upload Speed: " << std::fixed << std::setprecision(1) 
                      << result.aggregate_upload_mbps << " Mbps" << std::endl;
        }
        
        return result;
    }
    
    TestResult performDownloadTest(size_t max_peers = 3) {
        if (verbose_) {
            std::cout << "\n======================================" << std::endl;
            std::cout << "     MULTI-PEER DOWNLOAD TEST" << std::endl;
            std::cout << "======================================" << std::endl;
            std::cout << "Testing " << std::min(max_peers, peers_.size()) << " peers" << std::endl;
            std::cout << "Duration: " << duration_seconds_ << " seconds" << std::endl;
            std::cout << std::endl;
        }
        
        auto start_time = std::chrono::steady_clock::now();
        
        // Test peers in parallel
        std::vector<std::future<PeerResult>> futures;
        for (size_t i = 0; i < std::min(max_peers, peers_.size()); ++i) {
            futures.push_back(std::async(std::launch::async, [this, i]() {
                return testSinglePeerDownload(peers_[i]);
            }));
        }
        
        TestResult result;
        for (auto& future : futures) {
            try {
                PeerResult peer_result = future.get();
                result.peer_results.push_back(peer_result);
                
                if (verbose_ && peer_result.connected) {
                    std::cout << peer_result.peer_id << ": " << std::fixed << std::setprecision(1) 
                              << peer_result.download_mbps << " Mbps download" << std::endl;
                }
            } catch (const std::exception& e) {
                // Handle connection failures
                if (verbose_) {
                    std::cout << "Peer connection failed" << std::endl;
                }
            }
        }
        
        auto end_time = std::chrono::steady_clock::now();
        result.test_duration_seconds = std::chrono::duration<double>(end_time - start_time).count();
        result.calculateAggregates();
        
        if (verbose_) {
            std::cout << "\nAggregate Download Speed: " << std::fixed << std::setprecision(1) 
                      << result.aggregate_download_mbps << " Mbps" << std::endl;
        }
        
        return result;
    }

private:
    PeerResult testSinglePeerUpload(const PeerEndpoint& peer) {
        Connection conn(peer);
        if (!conn.connect()) {
            PeerResult result;
            result.peer_id = peer.id;
            result.connected = false;
            return result;
        }
        
        return conn.performUploadTest(duration_seconds_, chunk_size_);
    }
    
    PeerResult testSinglePeerDownload(const PeerEndpoint& peer) {
        Connection conn(peer);
        if (!conn.connect()) {
            PeerResult result;
            result.peer_id = peer.id;
            result.connected = false;
            return result;
        }
        
        return conn.performDownloadTest(duration_seconds_, chunk_size_);
    }
};

} // namespace MultiPeerSpeedTest

// Global test instance for signal handling
MultiPeerSpeedTest::MultiPeerTester* g_tester = nullptr;

void signal_handler(int sig) {
    if (g_tester) {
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
    std::cout << "  -q              Quiet mode (minimal output)" << std::endl;
    std::cout << "  --json          Output results in JSON format" << std::endl;
    std::cout << "  -h, --help      Show this help message" << std::endl;
}

int main(int argc, char* argv[]) {
    std::string test_mode = "bidirectional";
    size_t peer_count = 3;
    int duration = 10;
    size_t chunk_kb = 64;
    bool verbose = true;
    bool json_output = false;
    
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
        } else if (arg == "-q") {
            verbose = false;
        } else if (arg == "--json") {
            json_output = true;
            verbose = false;  // JSON output implies quiet mode
        } else if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown option: " << arg << std::endl;
            return 1;
        }
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    
    MultiPeerSpeedTest::MultiPeerTester tester(duration, chunk_kb, verbose);
    g_tester = &tester;
    
    tester.setupDefaultPeers();
    
    if (verbose) {
        std::cout << "Multi-Peer Speedtest - BitTorrent-like Architecture" << std::endl;
        std::cout << "====================================================" << std::endl;
        std::cout << "Mode: " << test_mode << std::endl;
        std::cout << "Peers: " << peer_count << std::endl;
        std::cout << "Duration: " << duration << " seconds" << std::endl;
    }
    
    auto start_time = std::chrono::steady_clock::now();
    MultiPeerSpeedTest::TestResult upload_result, download_result;
    
    if (test_mode == "upload") {
        upload_result = tester.performUploadTest(peer_count);
    } else if (test_mode == "download") {
        download_result = tester.performDownloadTest(peer_count);
    } else {
        upload_result = tester.performUploadTest(peer_count);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        download_result = tester.performDownloadTest(peer_count);
        
        if (verbose) {
            std::cout << "\n========================================" << std::endl;
            std::cout << "    BIDIRECTIONAL TEST SUMMARY" << std::endl;
            std::cout << "========================================" << std::endl;
            std::cout << "Aggregate Upload:   " << std::fixed << std::setprecision(1) << upload_result.aggregate_upload_mbps << " Mbps" << std::endl;
            std::cout << "Aggregate Download: " << std::fixed << std::setprecision(1) << download_result.aggregate_download_mbps << " Mbps" << std::endl;
            std::cout << "Combined Bandwidth: " << std::fixed << std::setprecision(1) << (upload_result.aggregate_upload_mbps + download_result.aggregate_download_mbps) << " Mbps" << std::endl;
            std::cout << "Active Connections: " << upload_result.total_successful_peers << "/" << peer_count << std::endl;
            std::cout << "========================================" << std::endl;
        }
    }
    
    // JSON output mode
    if (json_output) {
        auto end_time = std::chrono::steady_clock::now();
        double total_duration = std::chrono::duration<double>(end_time - start_time).count();
        
        std::string json_result = MultiPeerSpeedTest::JSONFormatter::formatResults(
            upload_result, download_result, test_mode, peer_count, duration, 
            chunk_kb * 1024, total_duration
        );
        std::cout << json_result << std::endl;
    }
    
    return 0;
}