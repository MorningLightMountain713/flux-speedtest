# Data Plane Protocol Specification

## Overview

The data plane protocol handles high-performance data transfer between speedtest clients and servers. It uses a minimal binary format to maximize throughput and minimize overhead.

## Design Principles

1. **Minimal Overhead**: Raw binary format with minimal headers
2. **Direct Socket Operations**: Bypass application-level buffering
3. **Adaptive Chunk Sizing**: Dynamic adjustment based on network conditions
4. **Flow Control**: Simple sliding window mechanism
5. **Integrity Verification**: CRC-32 checksums for data validation

## Chunk Format

Each data chunk follows this structure:

```
+--------+--------+--------+--------+
| Magic  | Chunk ID (4 bytes)        |
+--------+--------+--------+--------+
| Size (4 bytes)   | Checksum (4B)   |
+--------+--------+--------+--------+
| Session ID (16 bytes)              |
+--------+--------+--------+--------+
| Data (variable length)             |
+--------+--------+--------+--------+
```

### Header Fields

- **Magic** (1 byte): 0xSP (0x53 0x50) - identifies speedtest data chunks
- **Chunk ID** (4 bytes): Sequential chunk identifier within session
- **Size** (4 bytes): Size of data payload (excluding header)
- **Checksum** (4 bytes): CRC-32 checksum of data payload
- **Session ID** (16 bytes): UUID identifying the transfer session
- **Data**: Raw binary data payload

## Chunk Sizes

Adaptive chunk sizing based on network performance:

| Performance Level | Chunk Size | Use Case |
|------------------|------------|----------|
| Minimum | 4 KB | High packet loss, congested networks |
| Small | 16 KB | Moderate network conditions |
| Default | 64 KB | Normal network conditions |
| Large | 256 KB | Good network conditions |
| Maximum | 1 MB | Excellent network conditions, LAN |

## Transfer Modes

### Download Mode

Server sends data chunks to client:

```
Client                          Server
  |                               |
  |-------- CHUNK_REQUEST ------->|
  |                               |
  |<------- Data Chunk 1 ---------|
  |<------- Data Chunk 2 ---------|
  |<------- Data Chunk 3 ---------|
  |           ...                 |
  |<------- Data Chunk N ---------|
  |                               |
  |------ TRANSFER_COMPLETE ----->|
```

### Upload Mode

Client sends data chunks to server:

```
Client                          Server
  |                               |
  |-------- CHUNK_REQUEST ------->|
  |<------ READY_TO_RECEIVE ------|
  |                               |
  |-------- Data Chunk 1 -------->|
  |-------- Data Chunk 2 -------->|
  |-------- Data Chunk 3 -------->|
  |           ...                 |
  |-------- Data Chunk N -------->|
  |                               |
  |<----- TRANSFER_COMPLETE ------|
```

## Flow Control

Simple credit-based flow control:

1. Receiver advertises receive window size
2. Sender limits outstanding chunks to window size
3. Receiver sends ACK messages to update window
4. Window size adjusted based on performance

### ACK Message Format

```
+--------+--------+--------+--------+
| Type   | Reserved                 |
+--------+--------+--------+--------+
| Last Received Chunk ID (4 bytes) |
+--------+--------+--------+--------+
| Window Size (4 bytes)            |
+--------+--------+--------+--------+
```

## Performance Optimization

### Socket Configuration

```c
// Recommended socket options for data plane
SO_RCVBUF = 1048576  // 1MB receive buffer
SO_SNDBUF = 1048576  // 1MB send buffer
TCP_NODELAY = 1      // Disable Nagle's algorithm
SO_KEEPALIVE = 1     // Enable keepalive
```

### Memory Management

1. **Buffer Pools**: Pre-allocate chunk buffers
2. **Zero-Copy**: Use sendfile() where available
3. **Direct I/O**: Bypass kernel buffering for large transfers
4. **NUMA Awareness**: Allocate buffers on correct NUMA node

### Chunk Size Adaptation Algorithm

```
if (success_rate > 0.95 && throughput > target_throughput) {
    chunk_size = min(chunk_size * 1.5, MAX_CHUNK_SIZE)
} else if (success_rate < 0.85 || packet_loss > 0.01) {
    chunk_size = max(chunk_size * 0.75, MIN_CHUNK_SIZE)
}
```

## Error Handling

### Chunk Validation

1. Verify magic bytes
2. Check chunk size bounds
3. Validate CRC-32 checksum
4. Ensure sequential chunk IDs

### Error Recovery

1. **Missing Chunks**: Request retransmission after timeout
2. **Corrupted Chunks**: Discard and request retransmission
3. **Out-of-Order**: Buffer and reorder within window
4. **Connection Loss**: Report to control plane for recovery

## Bandwidth Calculation

Throughput measured at multiple levels:

1. **Instantaneous**: Per-chunk transfer rate
2. **Moving Average**: 1-second sliding window
3. **Session Average**: Total bytes / total time
4. **Peak**: Maximum observed rate

```
throughput = bytes_transferred / time_elapsed
effective_throughput = throughput * (1 - packet_loss_rate)
```

## Implementation Notes

### C++ Client

```cpp
// Optimal data reception loop
while (active) {
    ssize_t bytes = recv(socket, buffer, chunk_size, MSG_WAITALL);
    if (bytes > 0) {
        if (validateChunk(buffer, bytes)) {
            updateMetrics(bytes);
            processChunk(buffer, bytes);
        }
    }
}
```

### NodeJS Server

```javascript
// High-performance data sending
const stream = net.createConnection(port);
stream.cork(); // Buffer multiple chunks
for (let chunk of chunks) {
    stream.write(chunk);
}
stream.uncork(); // Flush all at once
```

## Security Considerations

1. **Size Limits**: Enforce maximum chunk size
2. **Rate Limiting**: Prevent resource exhaustion
3. **Session Validation**: Verify session IDs
4. **Memory Bounds**: Limit buffer allocation

## Testing Patterns

### Throughput Test Pattern

Generate pseudo-random data that compresses poorly:

```
data[i] = (i * 0x1234567) ^ (i >> 3)
```

### Latency Test Pattern

Small chunks with timestamps for RTT measurement:

```
| Timestamp (8 bytes) | Sequence (4 bytes) | Padding |
```