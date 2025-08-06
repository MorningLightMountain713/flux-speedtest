#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <iomanip>
#include <cstring>
#include <signal.h>

// Full bidirectional speedtest client
class FullSpeedTest {
private:
    int control_sock;
    int data_sock;
    bool running;
    
    // Test parameters
    size_t chunk_size;
    int test_duration_seconds;
    
    // Statistics
    size_t total_bytes_transferred;
    size_t chunks_transferred;
    std::chrono::steady_clock::time_point start_time;
    std::chrono::steady_clock::time_point last_report_time;
    size_t last_report_bytes;

public:
    FullSpeedTest(size_t chunk_kb = 64, int duration_s = 5) 
        : control_sock(-1), data_sock(-1), running(false),
          chunk_size(chunk_kb * 1024), test_duration_seconds(duration_s),
          total_bytes_transferred(0), chunks_transferred(0), last_report_bytes(0) {
    }
    
    ~FullSpeedTest() {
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
        setsockopt(data_sock, SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
        
        // Server addresses
        struct sockaddr_in control_addr, data_addr;
        
        control_addr.sin_family = AF_INET;
        control_addr.sin_port = htons(8080);
        inet_pton(AF_INET, server_ip.c_str(), &control_addr.sin_addr);
        
        data_addr.sin_family = AF_INET;
        data_addr.sin_port = htons(8081);
        inet_pton(AF_INET, server_ip.c_str(), &data_addr.sin_addr);
        
        // Connect to servers
        std::cout << "Connecting to control plane (127.0.0.1:8080)...";
        if (::connect(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
            std::cerr << " FAILED" << std::endl;
            return false;
        }
        std::cout << " OK" << std::endl;
        
        std::cout << "Connecting to data plane (127.0.0.1:8081)...";
        if (::connect(data_sock, (struct sockaddr*)&data_addr, sizeof(data_addr)) < 0) {
            std::cerr << " FAILED" << std::endl;
            return false;
        }
        std::cout << " OK" << std::endl;
        
        return true;
    }
    
    bool performHandshake() {
        // Send HELLO message
        std::string hello_payload = R"({
            "client_id": "full_speedtest_client",
            "version": "2.0", 
            "capabilities": {
                "max_upload_chunk_size": 1048576,
                "max_download_chunk_size": 1048576,
                "concurrent_connections": 1,
                "test_types": ["upload", "download"],
                "supported_chunk_sizes": [65536, 131072, 262144],
                "compression_support": ["none"],
                "encryption_support": ["none"]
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
        
        // Receive HELLO response
        uint8_t response[1024];
        ssize_t received = recv(control_sock, response, sizeof(response), 0);
        if (received > 11) {
            std::cout << "Handshake successful" << std::endl;
            return true;
        }
        std::cerr << "Handshake failed" << std::endl;
        return false;
    }
    
    bool sendUploadRequest() {
        // Calculate estimated chunks for the duration
        size_t estimated_bytes = (100 * 1000000 / 8) * test_duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string upload_request = R"({
            "session_id": "upload_session_)" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(test_duration_seconds) + R"(,
            "test_type": "upload"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + upload_request.length();
        header[0] = 0x02; // UPLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(2); // Sequence
        
        send(control_sock, header, 11, 0);
        send(control_sock, upload_request.c_str(), upload_request.length(), 0);
        
        // Receive confirmation
        uint8_t response[1024];
        ssize_t received = recv(control_sock, response, sizeof(response), 0);
        if (received > 11) {
            std::cout << "Upload request confirmed" << std::endl;
            return true;
        }
        return false;
    }
    
    bool sendDownloadRequest() {
        // Calculate estimated chunks for the duration
        size_t estimated_bytes = (100 * 1000000 / 8) * test_duration_seconds;
        size_t estimated_chunks = (estimated_bytes / chunk_size) + 1;
        
        std::string download_request = R"({
            "session_id": "download_session_)" + std::to_string(time(nullptr)) + R"(",
            "chunk_size": )" + std::to_string(chunk_size) + R"(,
            "chunk_count": )" + std::to_string(estimated_chunks) + R"(,
            "test_duration_seconds": )" + std::to_string(test_duration_seconds) + R"(,
            "test_type": "download"
        })";
        
        uint8_t header[11];
        uint32_t length = 11 + download_request.length();
        header[0] = 0x05; // DOWNLOAD_REQUEST
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(3); // Sequence
        
        send(control_sock, header, 11, 0);
        send(control_sock, download_request.c_str(), download_request.length(), 0);
        
        // Receive confirmation
        uint8_t response[1024];
        ssize_t received = recv(control_sock, response, sizeof(response), 0);
        if (received > 11) {
            std::cout << "Download request confirmed" << std::endl;
            return true;
        }
        return false;
    }
    
    void runUploadTest() {
        std::cout << "\n======================================" << std::endl;
        std::cout << "      UPLOAD SPEED TEST" << std::endl;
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
        
        resetCounters();
        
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
                std::cerr << "\nSend error after " << chunks_transferred << " chunks" << std::endl;
                break;
            }
            
            total_bytes_transferred += sent;
            chunks_transferred++;
            
            // Report progress every second
            reportProgressIfNeeded();
        }
        
        // Final report
        std::cout << "------  --------    --------   -------" << std::endl;
        reportFinalResults("UPLOAD");
    }
    
    void runDownloadTest() {
        std::cout << "\n======================================" << std::endl;
        std::cout << "     DOWNLOAD SPEED TEST" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << "Duration: " << test_duration_seconds << " seconds" << std::endl;
        std::cout << "Chunk size: " << (chunk_size / 1024) << " KB" << std::endl;
        std::cout << "\nStarting download test..." << std::endl;
        std::cout << "Time    Current     Average     Total" << std::endl;
        std::cout << "(sec)    (Mbps)      (Mbps)      (MB)" << std::endl;
        std::cout << "------  --------    --------   -------" << std::endl;
        
        // Prepare receive buffer
        std::vector<uint8_t> recv_buffer(chunk_size * 2); // Double size for safety
        
        resetCounters();
        
        // Set socket to non-blocking for timeout handling
        int flags = fcntl(data_sock, F_GETFL, 0);
        fcntl(data_sock, F_SETFL, flags | O_NONBLOCK);
        
        while (running) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
            
            // Check if test duration exceeded
            if (elapsed.count() >= test_duration_seconds * 1000) {
                running = false;
                break;
            }
            
            // Try to receive data
            ssize_t received = recv(data_sock, recv_buffer.data(), recv_buffer.size(), 0);
            
            if (received > 0) {
                total_bytes_transferred += received;
                chunks_transferred++;
                
                reportProgressIfNeeded();
            } else if (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                // Real error occurred
                std::cerr << "\nReceive error: " << strerror(errno) << std::endl;
                break;
            }
            
            // Small sleep to prevent CPU spinning when no data available
            if (received <= 0) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        
        // Reset socket to blocking
        fcntl(data_sock, F_SETFL, flags);
        
        // Final report
        std::cout << "------  --------    --------   -------" << std::endl;
        reportFinalResults("DOWNLOAD");
    }
    
    void resetCounters() {
        running = true;
        total_bytes_transferred = 0;
        chunks_transferred = 0;
        
        start_time = std::chrono::steady_clock::now();
        last_report_time = start_time;
        last_report_bytes = 0;
    }
    
    void reportProgressIfNeeded() {
        auto now = std::chrono::steady_clock::now();
        auto since_last_report = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time);
        
        if (since_last_report.count() >= 1000) {
            reportProgress();
            last_report_time = now;
            last_report_bytes = total_bytes_transferred;
        }
    }
    
    void reportProgress() {
        auto now = std::chrono::steady_clock::now();
        auto total_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
        auto interval_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time);
        
        // Calculate speeds
        double total_seconds = total_elapsed.count() / 1000.0;
        double interval_seconds = interval_elapsed.count() / 1000.0;
        
        double average_mbps = (total_bytes_transferred * 8.0 / 1000000.0) / total_seconds;
        double current_mbps = ((total_bytes_transferred - last_report_bytes) * 8.0 / 1000000.0) / interval_seconds;
        double total_mb = total_bytes_transferred / (1024.0 * 1024.0);
        
        std::cout << std::fixed << std::setprecision(1);
        std::cout << std::setw(5) << (int)total_seconds << "   ";
        std::cout << std::setw(8) << current_mbps << "    ";
        std::cout << std::setw(8) << average_mbps << "   ";
        std::cout << std::setw(7) << total_mb << std::endl;
    }
    
    void reportFinalResults(const std::string& test_type) {
        auto end_time = std::chrono::steady_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
        
        double seconds = duration.count() / 1000.0;
        double mbps = (total_bytes_transferred * 8.0 / 1000000.0) / seconds;
        double mb_transferred = total_bytes_transferred / (1024.0 * 1024.0);
        
        std::cout << "\n======================================" << std::endl;
        std::cout << "      " << test_type << " TEST COMPLETE" << std::endl;
        std::cout << "======================================" << std::endl;
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Duration:         " << seconds << " seconds" << std::endl;
        std::cout << "Data transferred: " << mb_transferred << " MB" << std::endl;
        std::cout << "Chunks processed: " << chunks_transferred << std::endl;
        std::cout << "Average speed:    " << mbps << " Mbps" << std::endl;
    }
    
    void sendGoodbye() {
        std::string goodbye = R"({"reason": "full_speedtest_complete"})";
        uint8_t header[11];
        uint32_t length = 11 + goodbye.length();
        header[0] = 0x04; // GOODBYE
        *(uint32_t*)&header[1] = htonl(length);
        header[5] = 0x20; // Version 2.0
        header[6] = 0x00; // Flags
        *(uint32_t*)&header[7] = htonl(4); // Sequence
        
        send(control_sock, header, 11, 0);
        send(control_sock, goodbye.c_str(), goodbye.length(), 0);
        std::cout << "\nSent GOODBYE message" << std::endl;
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
    
    void runFullTest() {
        if (!connectToServer()) {
            std::cerr << "Connection failed" << std::endl;
            return;
        }
        
        if (!performHandshake()) {
            std::cerr << "Handshake failed" << std::endl;
            return;
        }
        
        // Run upload test
        if (!sendUploadRequest()) {
            std::cerr << "Upload request failed" << std::endl;
            return;
        }
        
        runUploadTest();
        
        // Brief pause between tests
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        // Run download test
        if (!sendDownloadRequest()) {
            std::cerr << "Download request failed" << std::endl;
            return;
        }
        
        // Give server a moment to start sending
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        
        runDownloadTest();
        
        sendGoodbye();
        cleanup();
        
        std::cout << "\n========================================" << std::endl;
        std::cout << "    FULL BIDIRECTIONAL TEST COMPLETE" << std::endl;
        std::cout << "========================================" << std::endl;
    }
};

// Signal handler for clean shutdown
FullSpeedTest* g_test = nullptr;

void signal_handler(int sig) {
    if (g_test) {
        std::cout << "\n\nTest interrupted by user" << std::endl;
        exit(0);
    }
}

int main(int argc, char* argv[]) {
    // Parse command line arguments
    int duration = 5;
    int chunk_kb = 64;
    
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "-d" && i + 1 < argc) {
            duration = std::atoi(argv[++i]);
        } else if (arg == "-c" && i + 1 < argc) {
            chunk_kb = std::atoi(argv[++i]);
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: " << argv[0] << " [-d duration_seconds] [-c chunk_kb]" << std::endl;
            std::cout << "  -d: Test duration in seconds (default: 5)" << std::endl;
            std::cout << "  -c: Chunk size in KB (default: 64)" << std::endl;
            return 0;
        }
    }
    
    // Setup signal handler
    signal(SIGINT, signal_handler);
    
    // Run test
    std::cout << "Full Bidirectional Speedtest - Client-Centric Architecture" << std::endl;
    std::cout << "==========================================================" << std::endl;
    std::cout << "Test Duration: " << duration << " seconds per test" << std::endl;
    std::cout << "Chunk Size: " << chunk_kb << " KB" << std::endl;
    std::cout << "\n";
    
    FullSpeedTest test(chunk_kb, duration);
    g_test = &test;
    test.runFullTest();
    
    return 0;
}