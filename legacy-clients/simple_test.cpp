#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <string>
#include <sstream>

// Simple test to verify client-server communication with new protocol
int main() {
    std::cout << "Simple Client-Server Communication Test" << std::endl;
    std::cout << "=======================================" << std::endl;
    
    // Create socket
    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        std::cerr << "Failed to create socket" << std::endl;
        return 1;
    }
    
    // Server address
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(8080); // Control port
    
    if (inet_pton(AF_INET, "127.0.0.1", &server_addr.sin_addr) <= 0) {
        std::cerr << "Invalid server address" << std::endl;
        close(sock);
        return 1;
    }
    
    std::cout << "Connecting to server at 127.0.0.1:8080..." << std::endl;
    
    // Connect to server
    if (connect(sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        std::cerr << "Failed to connect to server" << std::endl;
        close(sock);
        return 1;
    }
    
    std::cout << "Connected successfully!" << std::endl;
    
    // Send HELLO message (new protocol v2.0)
    std::string hello_payload = R"({
        "client_id": "simple_test_client",
        "version": "2.0",
        "capabilities": {
            "max_upload_chunk_size": 1048576,
            "concurrent_connections": 20,
            "supported_chunk_sizes": [4096, 8192, 16384, 32768, 65536],
            "compression_support": ["none"],
            "encryption_support": ["none"]
        }
    })";
    
    // Create message header (11 bytes) - use network byte order
    // type(1) + length(4) + version(1) + flags(1) + sequence(4)
    uint8_t header[11];
    uint32_t total_length = 11 + hello_payload.length();
    
    header[0] = 0x01; // HELLO
    *(uint32_t*)&header[1] = htonl(total_length); // Network byte order
    header[5] = 0x20; // Version 2.0  
    header[6] = 0x00; // Flags
    *(uint32_t*)&header[7] = htonl(1); // Sequence in network byte order
    
    // Send header and payload together
    send(sock, header, 11, 0);
    
    // Send payload
    send(sock, hello_payload.c_str(), hello_payload.length(), 0);
    
    std::cout << "Sent HELLO message (" << total_length << " bytes)" << std::endl;
    
    // Try to receive response
    uint8_t response_buffer[1024];
    ssize_t received = recv(sock, response_buffer, sizeof(response_buffer), 0);
    
    if (received > 0) {
        std::cout << "Received response (" << received << " bytes)" << std::endl;
        
        if (received >= 11) {
            uint8_t resp_type = response_buffer[0];
            uint32_t resp_length;
            memcpy(&resp_length, &response_buffer[1], 4);
            uint8_t resp_version = response_buffer[5];
            uint8_t resp_flags = response_buffer[6];
            uint32_t resp_sequence;
            memcpy(&resp_sequence, &response_buffer[7], 4);
            
            std::cout << "Response header:" << std::endl;
            std::cout << "  Type: 0x" << std::hex << (int)resp_type << std::dec << std::endl;
            std::cout << "  Length: " << resp_length << std::endl;
            std::cout << "  Version: 0x" << std::hex << (int)resp_version << std::dec << std::endl;
            std::cout << "  Flags: 0x" << std::hex << (int)resp_flags << std::dec << std::endl;
            std::cout << "  Sequence: " << resp_sequence << std::endl;
            
            if (received > 11) {
                std::string payload(reinterpret_cast<char*>(&response_buffer[11]), received - 11);
                std::cout << "Response payload: " << payload << std::endl;
            }
        }
    } else {
        std::cout << "No response received or connection closed" << std::endl;
    }
    
    // Send GOODBYE
    std::string goodbye_payload = R"({"reason": "test_complete"})";
    uint8_t goodbye_header[11];
    uint32_t goodbye_length = 11 + goodbye_payload.length();
    
    goodbye_header[0] = 0x04; // GOODBYE
    *(uint32_t*)&goodbye_header[1] = htonl(goodbye_length);
    goodbye_header[5] = 0x20; // Version 2.0
    goodbye_header[6] = 0x00; // Flags
    *(uint32_t*)&goodbye_header[7] = htonl(2); // Sequence
    
    send(sock, goodbye_header, 11, 0);
    send(sock, goodbye_payload.c_str(), goodbye_payload.length(), 0);
    
    std::cout << "Sent GOODBYE message" << std::endl;
    
    close(sock);
    std::cout << "Test completed!" << std::endl;
    
    return 0;
}