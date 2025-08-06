#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <iomanip>
#include <signal.h>
#include <cstring>

// Proper speedtest with configurable duration and chunk size
class SpeedTest {
private:
    int control_sock;
    int data_sock;
    bool running;
    
    // Test parameters
    size_t chunk_size;
    int test_duration_seconds;
    bool verbose;
    
    // Statistics
    size_t total_bytes;
    size_t chunks_sent;
    std::chrono::steady_clock::time_point start_time;
    std::chrono::steady_clock::time_point last_report_time;
    size_t last_report_bytes;

public:
    SpeedTest(size_t chunk_kb = 64, int duration_s = 10, bool verbose = true) 
        : control_sock(-1), data_sock(-1), running(false),
          chunk_size(chunk_kb * 1024), test_duration_seconds(duration_s),
          verbose(verbose), total_bytes(0), chunks_sent(0), last_report_bytes(0) {
    }
    
    ~SpeedTest() {
        cleanup();
    }
    
    bool connectToServer(const std::string& server_ip = "127.0.0.1") {
        // Create sockets
        control_sock = socket(AF_INET, SOCK_STREAM, 0);
        data_sock = socket(AF_INET, SOCK_STREAM, 0);
        
        if (control_sock < 0 || data_sock < 0) {
            std::cerr << "Failed to create sockets" << std::endl;
            return false;
        }
        
        // Set socket options for better performance
        int flag = 1;
        setsockopt(data_sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
        
        // Increase socket buffer sizes for high-speed transfers
        int bufsize = 4 * 1024 * 1024; // 4MB buffers
        setsockopt(data_sock, SOL_SOCKET, SO_SNDBUF, &bufsize, sizeof(bufsize));
        
        // Server addresses
        struct sockaddr_in control_addr, data_addr;
        
        control_addr.sin_family = AF_INET;
        control_addr.sin_port = htons(8080);
        inet_pton(AF_INET, server_ip.c_str(), &control_addr.sin_addr);
        
        data_addr.sin_family = AF_INET;
        data_addr.sin_port = htons(8081);
        inet_pton(AF_INET, server_ip.c_str(), &data_addr.sin_addr);
        
        // Connect to servers
        if (verbose) std::cout << "Connecting to control plane..." << std::endl;
        if (::connect(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            std::cerr << "Failed to connect to control plane" << std::endl;
            return false;
        }
        
        if (verbose) std::cout << "Connecting to data plane..." << std::endl;
        if (::connect(data_sock, (struct sockaddr*)&data_addr, sizeof(data_addr)) < 0) {
            std::cerr << "Failed to connect to data plane" << std::endl;
            return false;
        }
        
        return true;
    }
    
    bool performHandshake() {
        // Send HELLO
        std::string hello_payload = R"({
            "client_id": "speedtest_proper_client",
            "version": "2.0", 
            "capabilities": {
                "max_upload_chunk_size": 1048576,
                "concurrent_connections": 1,
                "test_duration_support": true
            }
        })";
        
        uint8_t header[11];
        uint32_t total_length = 11 + hello_payload.length();
        header[0] = 0x01; // HELLO
        *(uint32_t*)&header[1] = htonl(total_length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(1); // Sequence
        
        send(control_sock, header, 11, 0);
        send(control_sock, hello_payload.c_str(), hello_payload.length(), 0);
        
        // Receive response
        uint8_t response[1024];
        ssize_t received = recv(control_sock, response, sizeof(response), 0);
        if (received > 11) {
            if (verbose) std::cout << "Handshake successful" << std::endl;
            return true;
        }
        return false;
    }
    
    bool sendUploadRequest() {
        // Calculate estimated chunks based on duration and expected speed
        // Assume 100 Mbps minimum speed for calculation
        size_t estimated_bytes = (100 * 1000000 / 8) * test_duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string upload_request = R"({
            "session_id": "speedtest_session_)" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(test_duration_seconds) + R"(,
            "test_type": "duration_based"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + upload_request.length();
        header[0] = 0x02; // UPLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20;
        header[6] = 0x00;
        *(uint32_t*)&header[7] = htonl(2);
        
        send(control_sock, header, 11, 0);
        send(control_sock, upload_request.c_str(), upload_request.length(), 0);
        
        // Get confirmation
        uint8_t response[1024];
        recv(control_sock, response, sizeof(response), 0);
        return true;
    }
    
    void runUploadTest() {
        std::cout << "\n======================================" << std::endl;
        std::cout << "    UPLOAD SPEED TEST" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << "Duration: " << test_duration_seconds << " seconds" << std::endl;
        std::cout << "Chunk size: " << (chunk_size / 1024) << " KB" << std::endl;
        std::cout << "\nStarting upload test..." << std::endl;
        std::cout << "Time    Current     Average     Total" << std::endl;
        std::cout << "(sec)    (Mbps)      (Mbps)      (MB)" << std::endl;
        std::cout << "------  --------    --------   -------" << std::endl;
        
        // Create test data
        std::vector<uint8_t> chunk_data(chunk_size);
        for (size_t i = 0; i < chunk_size; i++) {
            chunk_data[i] = (uint8_t)(i & 0xFF);
        }
        
        running = true;
        total_bytes = 0;
        chunks_sent = 0;
        
        start_time = std::chrono::steady_clock::now();
        last_report_time = start_time;
        last_report_bytes = 0;
        
        while (running) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
            
            // Check if test duration exceeded
            if (elapsed.count() >= test_duration_seconds * 1000) {
                running = false;
                break;
            }
            
            // Send chunk
            ssize_t sent = send(data_sock, chunk_data.data(), chunk_size, 0);
            if (sent != static_cast<ssize_t>(chunk_size)) {
                std::cerr << "Send error after " << chunks_sent << " chunks" << std::endl;
                break;
            }
            
            total_bytes += sent;
            chunks_sent++;
            
            // Report progress every second
            auto since_last_report = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time);
            if (since_last_report.count() >= 1000) {
                reportProgress();
                last_report_time = now;
                last_report_bytes = total_bytes;
            }
        }
        
        // Final report
        std::cout << "------  --------    --------   -------" << std::endl;
        reportFinalResults();
    }
    
    void reportProgress() {
        auto now = std::chrono::steady_clock::now();
        auto total_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
        auto interval_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time);
        
        // Calculate speeds
        double total_seconds = total_elapsed.count() / 1000.0;
        double interval_seconds = interval_elapsed.count() / 1000.0;
        
        double average_mbps = (total_bytes * 8.0 / 1000000.0) / total_seconds;
        double current_mbps = ((total_bytes - last_report_bytes) * 8.0 / 1000000.0) / interval_seconds;
        double total_mb = total_bytes / (1024.0 * 1024.0);
        
        std::cout << std::fixed << std::setprecision(1);
        std::cout << std::setw(5) << (int)total_seconds << "   ";
        std::cout << std::setw(8) << current_mbps << "    ";
        std::cout << std::setw(8) << average_mbps << "   ";
        std::cout << std::setw(7) << total_mb << std::endl;
    }
    
    void reportFinalResults() {
        auto end_time = std::chrono::steady_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
        
        double seconds = duration.count() / 1000.0;
        double mbps = (total_bytes * 8.0 / 1000000.0) / seconds;
        double mb_transferred = total_bytes / (1024.0 * 1024.0);
        
        std::cout << "\n======================================" << std::endl;
        std::cout << "         TEST COMPLETE" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Duration:        " << seconds << " seconds" << std::endl;
        std::cout << "Data transferred: " << mb_transferred << " MB" << std::endl;
        std::cout << "Chunks sent:     " << chunks_sent << std::endl;
        std::cout << "Average speed:   " << mbps << " Mbps" << std::endl;
        
        // Calculate efficiency
        double expected_chunks = seconds * (mbps * 1000000 / 8) / chunk_size;
        double efficiency = (chunks_sent / expected_chunks) * 100;
        std::cout << "Efficiency:      " << efficiency << "%" << std::endl;
    }
    
    void sendGoodbye() {
        std::string goodbye = R"({"reason": "test_complete"})";
        uint8_t header[11];
        uint32_t length = 11 + goodbye.length();
        header[0] = 0x04; // GOODBYE
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20;
        header[6] = 0x00;
        *(uint32_t*)&header[7] = htonl(3);
        
        send(control_sock, header, 11, 0);
        send(control_sock, goodbye.c_str(), goodbye.length(), 0);
    }
    
    void cleanup() {
        if (control_sock >= 0) {
            close(control_sock);
            control_sock = -1;
        }
        if (data_sock >= 0) {
            close(data_sock);
            data_sock = -1;
        }
    }
    
    void run() {
        if (!connectToServer()) {
            std::cerr << "Connection failed" << std::endl;
            return;
        }
        
        if (!performHandshake()) {
            std::cerr << "Handshake failed" << std::endl;
            return;
        }
        
        if (!sendUploadRequest()) {
            std::cerr << "Upload request failed" << std::endl;
            return;
        }
        
        runUploadTest();
        sendGoodbye();
        cleanup();
    }
};

// Signal handler for clean shutdown
SpeedTest* g_test = nullptr;

void signal_handler(int sig) {
    if (g_test) {
        std::cout << "\n\nTest interrupted by user" << std::endl;
        exit(0);
    }
}

int main(int argc, char* argv[]) {
    // Parse arguments
    int duration = 10;
    int chunk_kb = 64;
    std::string server = "127.0.0.1";
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "-d" && i + 1 < argc) {
            duration = std::atoi(argv[++i]);
        } else if (arg == "-c" && i + 1 < argc) {
            chunk_kb = std::atoi(argv[++i]);
        } else if (arg == "-s" && i + 1 < argc) {
            server = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: " << argv[0] << " [-d duration_seconds] [-c chunk_kb] [-s server_ip]" << std::endl;
            std::cout << "  -d: Test duration in seconds (default: 10)" << std::endl;
            std::cout << "  -c: Chunk size in KB (default: 64)" << std::endl;
            std::cout << "  -s: Server IP address (default: 127.0.0.1)" << std::endl;
            return 0;
        }
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    
    // Run test
    SpeedTest test(chunk_kb, duration, true);
    g_test = &test;
    
    std::cout << "BitTorrent-Style Upload Speed Test" << std::endl;
    std::cout << "Server: " << server << std::endl;
    test.run();
    
    return 0;
}