#include "protocol-handler.h"
#include "data-transfer-engine.h"
#include "peer-manager.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

using namespace speedtest;

// Test client that demonstrates Phase 3 functionality
class DataPlaneTest {
public:
    DataPlaneTest() 
        : data_engine_(std::make_unique<DataTransferEngine>())
        , protocol_handler_(std::make_unique<ProtocolHandler>()) {}

    bool connectToServer(const std::string& host, int control_port, int data_port) {
        std::cout << "Connecting to server " << host << ":" << control_port << std::endl;
        
        // Connect control socket
        control_socket_ = socket(AF_INET, SOCK_STREAM, 0);
        if (control_socket_ < 0) {
            std::cerr << "Failed to create control socket" << std::endl;
            return false;
        }

        struct sockaddr_in server_addr = {};
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(control_port);
        
        if (inet_pton(AF_INET, host.c_str(), &server_addr.sin_addr) <= 0) {
            std::cerr << "Invalid server address: " << host << std::endl;
            close(control_socket_);
            return false;
        }

        if (connect(control_socket_, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            std::cerr << "Failed to connect to control plane" << std::endl;
            close(control_socket_);
            return false;
        }

        std::cout << "Control plane connected successfully" << std::endl;

        // Connect data socket
        data_socket_ = socket(AF_INET, SOCK_STREAM, 0);
        if (data_socket_ < 0) {
            std::cerr << "Failed to create data socket" << std::endl;
            close(control_socket_);
            return false;
        }

        server_addr.sin_port = htons(data_port);
        
        if (connect(data_socket_, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            std::cerr << "Failed to connect to data plane" << std::endl;
            close(control_socket_);
            close(data_socket_);
            return false;
        }

        std::cout << "Data plane connected successfully" << std::endl;
        return true;
    }

    bool performSpeedTest() {
        // Initialize protocol handler
        if (!protocol_handler_->initialize(control_socket_)) {
            std::cerr << "Failed to initialize protocol handler" << std::endl;
            return false;
        }

        // Perform HELLO handshake
        std::cout << "Starting HELLO handshake..." << std::endl;
        if (!protocol_handler_->sendHelloAndWait("test_client_phase3", 10000)) {
            std::cerr << "HELLO handshake failed" << std::endl;
            return false;
        }

        std::cout << "HELLO handshake completed" << std::endl;
        std::cout << "Server has " << protocol_handler_->getPeerCount() << " peers available" << std::endl;

        // Request some peers
        std::cout << "Requesting peers..." << std::endl;
        if (!protocol_handler_->requestPeers(5)) {
            std::cerr << "Failed to request peers" << std::endl;
            return false;
        }

        // Wait a bit for peer response
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));

        auto peers = protocol_handler_->getLastPeerList();
        if (peers.empty()) {
            std::cerr << "No peers received" << std::endl;
            return false;
        }

        std::cout << "Received " << peers.size() << " peers" << std::endl;

        // Start a download test session
        std::cout << "Starting download test..." << std::endl;
        std::string session_id = data_engine_->startDownloadSession(
            peers[0].id, 
            data_socket_, 
            4096,  // 4KB chunks
            100    // 100 chunks = 400KB total
        );

        if (session_id.empty()) {
            std::cerr << "Failed to start download session" << std::endl;
            return false;
        }

        // Request chunks from server
        if (!protocol_handler_->requestChunks(session_id, 4096, 100)) {
            std::cerr << "Failed to request chunks" << std::endl;
            return false;
        }

        std::cout << "Chunk request sent, session: " << session_id << std::endl;

        // Simulate receiving chunks (in real implementation, this would be handled by message loops)
        std::cout << "Simulating data transfer..." << std::endl;
        std::this_thread::sleep_for(std::chrono::milliseconds(3000));

        // Get session metrics
        auto metrics = data_engine_->getSessionMetrics(session_id);
        
        std::cout << "Download test results:" << std::endl;
        std::cout << "  Bytes transferred: " << metrics.bytes_transferred << std::endl;
        std::cout << "  Chunks transferred: " << metrics.chunks_transferred << std::endl;
        std::cout << "  Throughput: " << (metrics.throughput / 1024.0) << " KB/s" << std::endl;
        std::cout << "  Success rate: " << (metrics.success_rate * 100.0) << "%" << std::endl;

        // Test upload
        std::cout << "\nStarting upload test..." << std::endl;
        std::string upload_session_id = data_engine_->startUploadSession(
            peers[0].id,
            data_socket_,
            8192,  // 8KB chunks  
            50     // 50 chunks = 400KB total
        );

        if (!upload_session_id.empty()) {
            // Request to send chunks
            if (data_engine_->requestChunks(upload_session_id, 50)) {
                std::cout << "Upload chunks sent" << std::endl;
                std::this_thread::sleep_for(std::chrono::milliseconds(2000));
                
                auto upload_metrics = data_engine_->getSessionMetrics(upload_session_id);
                std::cout << "Upload test results:" << std::endl;
                std::cout << "  Bytes transferred: " << upload_metrics.bytes_transferred << std::endl;
                std::cout << "  Chunks transferred: " << upload_metrics.chunks_transferred << std::endl;
                std::cout << "  Throughput: " << (upload_metrics.throughput / 1024.0) << " KB/s" << std::endl;
            }
        }

        // Send goodbye
        protocol_handler_->sendGoodbye("test_completed");
        
        return true;
    }

    void cleanup() {
        if (data_engine_) {
            // Stop any active sessions
        }
        
        if (protocol_handler_) {
            protocol_handler_->shutdown();
        }
        
        if (control_socket_ >= 0) {
            close(control_socket_);
            control_socket_ = -1;
        }
        
        if (data_socket_ >= 0) {
            close(data_socket_);
            data_socket_ = -1;
        }
    }

private:
    std::unique_ptr<DataTransferEngine> data_engine_;
    std::unique_ptr<ProtocolHandler> protocol_handler_;
    int control_socket_ = -1;
    int data_socket_ = -1;
};

int main(int argc, char* argv[]) {
    std::string host = "127.0.0.1";
    int control_port = 8080;
    int data_port = 8081;

    if (argc >= 2) {
        host = argv[1];
    }
    if (argc >= 3) {
        control_port = std::atoi(argv[2]);
    }
    if (argc >= 4) {
        data_port = std::atoi(argv[3]);
    }

    std::cout << "=== Phase 3 Data Plane Test ===" << std::endl;
    std::cout << "Connecting to: " << host << ":" << control_port << "/" << data_port << std::endl;

    DataPlaneTest test;
    
    if (!test.connectToServer(host, control_port, data_port)) {
        std::cerr << "Failed to connect to server" << std::endl;
        return 1;
    }

    if (!test.performSpeedTest()) {
        std::cerr << "Speed test failed" << std::endl;
        test.cleanup();
        return 1;
    }

    std::cout << "Speed test completed successfully!" << std::endl;
    test.cleanup();
    return 0;
}