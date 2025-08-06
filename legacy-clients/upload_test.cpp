#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <chrono>
#include <thread>

// Simple upload speedtest to validate the new client-centric architecture
int main() {
    std::cout << "Upload Speedtest - Client-Centric Architecture" << std::endl;
    std::cout << "==============================================" << std::endl;
    
    // Test parameters
    const size_t chunk_size = 65536; // 64KB chunks
    const size_t chunk_count = 100;  // 100 chunks = ~6.4MB
    const size_t total_bytes = chunk_size * chunk_count;
    
    std::cout << "Test parameters:" << std::endl;
    std::cout << "  Chunk size: " << chunk_size << " bytes" << std::endl;
    std::cout << "  Chunk count: " << chunk_count << std::endl;
    std::cout << "  Total data: " << (total_bytes / 1024 / 1024) << " MB" << std::endl;
    std::cout << std::endl;
    
    // Create control connection
    int control_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (control_sock < 0) {
        std::cerr << "Failed to create control socket" << std::endl;
        return 1;
    }
    
    // Create data connection  
    int data_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (data_sock < 0) {
        std::cerr << "Failed to create data socket" << std::endl;
        close(control_sock);
        return 1;
    }
    
    // Server addresses
    struct sockaddr_in control_addr, data_addr;
    
    // Control connection (port 8080)
    control_addr.sin_family = AF_INET;
    control_addr.sin_port = htons(8080);
    inet_pton(AF_INET, "127.0.0.1", &control_addr.sin_addr);
    
    // Data connection (port 8081)
    data_addr.sin_family = AF_INET;
    data_addr.sin_port = htons(8081);
    inet_pton(AF_INET, "127.0.0.1", &data_addr.sin_addr);
    
    std::cout << "Connecting to control plane (127.0.0.1:8080)..." << std::endl;
    if (connect(control_sock, (struct sockaddr*)&control_addr, sizeof(control_addr)) < 0) {
        std::cerr << "Failed to connect to control plane" << std::endl;
        close(control_sock);
        close(data_sock);
        return 1;
    }
    
    std::cout << "Connecting to data plane (127.0.0.1:8081)..." << std::endl;
    if (connect(data_sock, (struct sockaddr*)&data_addr, sizeof(data_addr)) < 0) {
        std::cerr << "Failed to connect to data plane" << std::endl;
        close(control_sock);
        close(data_sock);
        return 1;
    }
    
    std::cout << "Both connections established!" << std::endl;
    
    // Step 1: Send HELLO on control plane
    std::string hello_payload = R"({
        "client_id": "upload_test_client",
        "version": "2.0", 
        "capabilities": {
            "max_upload_chunk_size": 1048576,
            "concurrent_connections": 1,
            "supported_chunk_sizes": [65536],
            "compression_support": ["none"],
            "encryption_support": ["none"]
        }
    })";
    
    uint8_t hello_header[11];
    uint32_t hello_length = 11 + hello_payload.length();
    hello_header[0] = 0x01; // HELLO
    *(uint32_t*)&hello_header[1] = htonl(hello_length);
    hello_header[5] = 0x20; // Version 2.0
    hello_header[6] = 0x00; // Flags
    *(uint32_t*)&hello_header[7] = htonl(1); // Sequence
    
    send(control_sock, hello_header, 11, 0);
    send(control_sock, hello_payload.c_str(), hello_payload.length(), 0);
    std::cout << "Sent HELLO message" << std::endl;
    
    // Receive HELLO response
    uint8_t response_buffer[1024];
    ssize_t received = recv(control_sock, response_buffer, sizeof(response_buffer), 0);
    if (received > 11) {
        std::string response_payload(reinterpret_cast<char*>(&response_buffer[11]), received - 11);
        std::cout << "Received HELLO response: " << response_payload.substr(0, 100) << "..." << std::endl;
    }
    
    // Step 2: Send UPLOAD_REQUEST
    std::string upload_request = R"({
        "session_id": "upload_test_session_1",
        "chunk_size": )" + std::to_string(chunk_size) + R"(,
        "chunk_count": )" + std::to_string(chunk_count) + R"(,
        "test_duration_seconds": 30
    })";
    
    uint8_t upload_header[11];
    uint32_t upload_length = 11 + upload_request.length();
    upload_header[0] = 0x02; // UPLOAD_REQUEST
    *(uint32_t*)&upload_header[1] = htonl(upload_length);
    upload_header[5] = 0x20; // Version 2.0
    upload_header[6] = 0x00; // Flags
    *(uint32_t*)&upload_header[7] = htonl(2); // Sequence
    
    send(control_sock, upload_header, 11, 0);
    send(control_sock, upload_request.c_str(), upload_request.length(), 0);
    std::cout << "Sent UPLOAD_REQUEST message" << std::endl;
    
    // Receive upload confirmation
    received = recv(control_sock, response_buffer, sizeof(response_buffer), 0);
    if (received > 11) {
        std::string response_payload(reinterpret_cast<char*>(&response_buffer[11]), received - 11);
        std::cout << "Received upload confirmation: " << response_payload.substr(0, 100) << "..." << std::endl;
    }
    
    // Step 3: Upload data via data plane
    std::cout << "Starting upload test..." << std::endl;
    
    // Create test data
    std::vector<uint8_t> chunk_data(chunk_size, 0xAB); // Fill with test pattern
    
    auto start_time = std::chrono::high_resolution_clock::now();
    
    for (size_t i = 0; i < chunk_count; ++i) {
        ssize_t sent = send(data_sock, chunk_data.data(), chunk_size, 0);
        if (sent != static_cast<ssize_t>(chunk_size)) {
            std::cerr << "Failed to send chunk " << i << std::endl;
            break;
        }
        
        // Progress indicator
        if ((i + 1) % 10 == 0) {
            std::cout << "Uploaded " << (i + 1) << "/" << chunk_count << " chunks" << std::endl;
        }
    }
    
    auto end_time = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end_time - start_time);
    
    // Calculate upload speed in Mbps
    double seconds = duration.count() / 1000.0;
    double megabits = (total_bytes * 8) / 1000000.0;
    double speed_mbps = megabits / seconds;
    
    std::cout << "Upload completed!" << std::endl;
    std::cout << "Results:" << std::endl;
    std::cout << "  Duration: " << duration.count() << " ms" << std::endl;
    std::cout << "  Upload speed: " << speed_mbps << " Mbps" << std::endl;
    
    // Wait a bit to see if server sends metrics
    std::cout << "Waiting for server metrics..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // Check for METRICS_REPORT
    fd_set read_fds;
    FD_ZERO(&read_fds);
    FD_SET(control_sock, &read_fds);
    struct timeval timeout = {1, 0}; // 1 second timeout
    
    if (select(control_sock + 1, &read_fds, nullptr, nullptr, &timeout) > 0) {
        received = recv(control_sock, response_buffer, sizeof(response_buffer), 0);
        if (received > 11) {
            uint8_t msg_type = response_buffer[0];
            std::string payload(reinterpret_cast<char*>(&response_buffer[11]), received - 11);
            std::cout << "Received message type 0x" << std::hex << (int)msg_type << std::dec;
            std::cout << ": " << payload << std::endl;
        }
    } else {
        std::cout << "No metrics received from server" << std::endl;
    }
    
    // Step 4: Send GOODBYE
    std::string goodbye_payload = R"({"reason": "upload_test_complete"})";
    uint8_t goodbye_header[11];
    uint32_t goodbye_length = 11 + goodbye_payload.length();
    goodbye_header[0] = 0x04; // GOODBYE
    *(uint32_t*)&goodbye_header[1] = htonl(goodbye_length);
    goodbye_header[5] = 0x20; // Version 2.0
    goodbye_header[6] = 0x00; // Flags
    *(uint32_t*)&goodbye_header[7] = htonl(3); // Sequence
    
    send(control_sock, goodbye_header, 11, 0);
    send(control_sock, goodbye_payload.c_str(), goodbye_payload.length(), 0);
    std::cout << "Sent GOODBYE message" << std::endl;
    
    close(control_sock);
    close(data_sock);
    
    std::cout << "Upload speedtest completed successfully!" << std::endl;
    return 0;
}