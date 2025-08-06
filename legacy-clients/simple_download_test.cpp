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

// Simple download test that connects directly to data plane
// This demonstrates download capability without protocol changes
int main() {
    std::cout << "Simple Download Test - Direct Data Plane Connection" << std::endl;
    std::cout << "===================================================" << std::endl;
    
    // Note: This is a demonstration of download capability
    // The current client-centric architecture focuses on upload testing
    std::cout << "NOTE: Current protocol v2.0 is optimized for upload testing" << std::endl;
    std::cout << "This demo shows download potential using direct connection\n" << std::endl;
    
    // Create socket
    int data_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (data_sock < 0) {
        std::cerr << "Failed to create socket" << std::endl;
        return 1;
    }
    
    // Set socket options
    int flag = 1;
    setsockopt(data_sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    
    // Large receive buffer
    int bufsize = 4 * 1024 * 1024; // 4MB
    setsockopt(data_sock, SOL_SOCKET, SO_RCVBUF, &bufsize, sizeof(bufsize));
    
    // Connect to data plane
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8081); // Data plane port
    inet_pton(AF_INET, "127.0.0.1", &server_addr.sin_addr);
    
    std::cout << "Connecting to data plane (127.0.0.1:8081)..." << std::endl;
    if (::connect(data_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cerr << "Failed to connect to data plane" << std::endl;
        std::cerr << "Make sure the server is running" << std::endl;
        close(data_sock);
        return 1;
    }
    
    std::cout << "Connected to data plane!" << std::endl;
    
    // Test parameters
    const int test_duration_seconds = 5;
    const size_t buffer_size = 64 * 1024; // 64KB receive buffer
    
    std::cout << "\nTesting receive capability for " << test_duration_seconds << " seconds..." << std::endl;
    std::cout << "Time    Current     Total" << std::endl;
    std::cout << "(sec)    (Mbps)      (MB)" << std::endl;
    std::cout << "------  --------   -------" << std::endl;
    
    // Receive buffer
    std::vector<uint8_t> recv_buffer(buffer_size);
    
    // Statistics
    size_t total_bytes_received = 0;
    size_t last_report_bytes = 0;
    
    auto start_time = std::chrono::steady_clock::now();
    auto last_report_time = start_time;
    
    // Set non-blocking for timeout control
    int flags = fcntl(data_sock, F_GETFL, 0);
    fcntl(data_sock, F_SETFL, flags | O_NONBLOCK);
    
    bool running = true;
    while (running) {
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time);
        
        // Check test duration
        if (elapsed.count() >= test_duration_seconds * 1000) {
            running = false;
            break;
        }
        
        // Try to receive data
        ssize_t received = recv(data_sock, recv_buffer.data(), recv_buffer.size(), 0);
        
        if (received > 0) {
            total_bytes_received += received;
        } else if (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
            // Real error
            std::cerr << "\\nReceive error: " << strerror(errno) << std::endl;
            break;
        }
        
        // Progress report every second
        auto since_last_report = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_report_time);
        if (since_last_report.count() >= 1000) {
            double interval_seconds = since_last_report.count() / 1000.0;
            double current_mbps = ((total_bytes_received - last_report_bytes) * 8.0 / 1000000.0) / interval_seconds;
            double total_mb = total_bytes_received / (1024.0 * 1024.0);
            
            std::cout << std::fixed << std::setprecision(1);
            std::cout << std::setw(5) << (elapsed.count() / 1000) << "   ";
            std::cout << std::setw(8) << current_mbps << "   ";
            std::cout << std::setw(7) << total_mb << std::endl;
            
            last_report_time = now;
            last_report_bytes = total_bytes_received;
        }
        
        // Small sleep to prevent CPU spinning when no data
        if (received <= 0) {
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    }
    
    auto end_time = std::chrono::steady_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    
    std::cout << "------  --------   -------" << std::endl;
    
    // Final results
    double seconds = duration.count() / 1000.0;
    double mbps = (total_bytes_received * 8.0 / 1000000.0) / seconds;
    double mb_total = total_bytes_received / (1024.0 * 1024.0);
    
    std::cout << "\n======================================" << std::endl;
    std::cout << "      DOWNLOAD TEST RESULTS" << std::endl;
    std::cout << "======================================" << std::endl;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Duration:       " << seconds << " seconds" << std::endl;
    std::cout << "Data received:  " << mb_total << " MB" << std::endl;
    std::cout << "Average speed:  " << mbps << " Mbps" << std::endl;
    
    if (total_bytes_received == 0) {
        std::cout << "\nNOTE: No data received. This is expected because:" << std::endl;
        std::cout << "- Current server protocol is upload-focused (client sends, server receives)" << std::endl;
        std::cout << "- For download testing, server would need to implement data sending" << std::endl;
        std::cout << "- This demo shows the client's download measurement capability" << std::endl;
    }
    
    close(data_sock);
    
    std::cout << "\nDownload test completed." << std::endl;
    std::cout << "\nTo implement full download testing:" << std::endl;
    std::cout << "1. Add DOWNLOAD_REQUEST message type to protocol" << std::endl;
    std::cout << "2. Implement server-side data generation and sending" << std::endl;
    std::cout << "3. Add download coordination between control/data planes" << std::endl;
    
    return 0;
}