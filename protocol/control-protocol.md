# Control Plane Protocol Specification v2.0
## Client-Centric Architecture

## Overview

The control plane protocol manages upload speed testing between clients and simplified "dumb" servers. This is a client-centric architecture where clients manage all peer connections and the server only tracks connections and measures upload speed. The protocol has been simplified from 9 message types to 4 essential types.

## Architecture Changes in v2.0

- **Servers are "dumb"**: Only track connections and measure upload speed
- **Clients manage peers**: Client receives peer pool externally and manages all connections
- **Upload-focused**: Primary purpose is measuring client upload speed to multiple servers
- **Simplified protocol**: 4 message types instead of 9

## Message Format

All control plane messages follow this structure:

```
+--------+--------+--------+--------+--------+
| Type   |        Length (4 bytes)          |
+--------+--------+--------+--------+--------+
| Version| Flags  | Sequence Number (4 bytes) |
+--------+--------+--------+--------+--------+
| Payload (variable length, up to 1MB)       |
+--------+--------+--------+--------+--------+
```

### Header Fields

- **Type** (1 byte): Message type identifier
- **Length** (4 bytes): Total message length including header (max 1MB)
- **Version** (1 byte): Protocol version 2.0 = 0x20
- **Flags** (1 byte): Message-specific flags
- **Sequence Number** (4 bytes): Unique message identifier for request/response matching
- **Payload**: Message-specific data in JSON format

## Message Types (4 Essential Types)

### 1. HELLO (0x01)

Initial handshake message sent by client to server.

**Direction**: Client → Server

**Payload Format:**
```json
{
  "client_id": "unique-client-identifier",
  "version": "2.0",
  "capabilities": {
    "max_upload_chunk_size": 1048576,
    "concurrent_connections": 20,
    "supported_chunk_sizes": [4096, 8192, 16384, 32768, 65536, 131072, 262144, 524288, 1048576],
    "compression_support": ["none"],
    "encryption_support": ["none"]
  }
}
```

**Server Response**: HELLO message (same type, different payload)

**Server Response Payload:**
```json
{
  "server_id": "unique-server-identifier",
  "version": "2.0",
  "accepted": true,
  "capabilities": {
    "max_chunk_size": 1048576,
    "upload_measurement": true,
    "compression": "none",
    "encryption": "none"
  }
}
```

### 2. UPLOAD_REQUEST (0x02)

Client requests to start upload speed test.

**Direction**: Client → Server

**Payload Format:**
```json
{
  "session_id": "unique-upload-session-id",
  "chunk_size": 65536,
  "chunk_count": 1000,
  "test_duration_seconds": 30
}
```

**Server Response**: Same message type with acceptance confirmation

**Server Response Payload:**
```json
{
  "session_id": "unique-upload-session-id",
  "accepted": true,
  "start_time": 1633024900000,
  "max_chunk_size": 1048576,
  "expected_duration": 30000
}
```

### 3. METRICS_REPORT (0x03)

Server reports upload performance metrics back to client.

**Direction**: Server → Client

**Payload Format:**
```json
{
  "session_id": "unique-upload-session-id",
  "upload_speed": 5242880,
  "bytes_transferred": 67108864,
  "duration": 12500,
  "chunk_count": 1024,
  "average_chunk_time": 12.2,
  "timestamp": 1633024800000
}
```

### 4. GOODBYE (0x04)

Clean disconnection message (bidirectional).

**Direction**: Client ↔ Server

**Payload Format:**
```json
{
  "reason": "client_shutdown",
  "final_metrics": {
    "total_bytes_transferred": 1073741824,
    "session_duration": 300000,
    "average_upload_speed": 3579139
  }
}
```

### 255. ERROR (0xFF)

Error notification (bidirectional).

**Direction**: Client ↔ Server

**Payload Format:**
```json
{
  "error_code": 3,
  "error_message": "Protocol version mismatch",
  "details": {
    "expected_version": "2.0",
    "received_version": "1.0",
    "timestamp": 1633024800000,
    "connection_id": "conn_12345"
  }
}
```

## Protocol Flow

### Typical Upload Speed Test Flow

1. **Connection Establishment**
   - Client connects to server
   - Client sends HELLO (0x01) with capabilities
   - Server responds with HELLO (0x01) accepting connection

2. **Upload Test Initialization**
   - Client sends UPLOAD_REQUEST (0x02) with test parameters
   - Server responds with UPLOAD_REQUEST (0x02) confirming acceptance

3. **Upload Data Transfer**
   - Client uploads data chunks via data plane
   - Server measures upload speed in real-time

4. **Metrics Reporting**
   - Server sends METRICS_REPORT (0x03) with performance data
   - May send multiple reports during long tests

5. **Test Completion**
   - Client sends GOODBYE (0x04) when finished
   - Server responds with GOODBYE (0x04) and final metrics

## Error Codes

- 0: Success
- 1: Connection Failed
- 2: Timeout
- 3: Protocol Error
- 4: Resource Exhausted
- 5: Server Unavailable
- 6: Invalid Message
- 7: Upload Test Failed
- 8: Chunk Size Too Large
- 255: Unknown Error

## Version Information

- **Current Version**: 2.0 (0x20)
- **Previous Version**: 1.0 (0x10) - Server-centric with peer discovery
- **Version Encoding**: `(major << 4) | minor`

### Compatibility Rules

- Version 2.0 is **NOT** backward compatible with 1.0
- Version 2.0 introduces fundamental architectural changes
- Clients and servers must both support version 2.0
- Future minor versions (2.1, 2.2, etc.) will be backward compatible within major version 2

## Removed Features from v1.0

The following message types have been **removed** in v2.0:

- ~~PEER_REQUEST (0x03)~~ - Clients get peer lists externally
- ~~PEER_RESPONSE (0x04)~~ - No peer discovery from servers
- ~~CHUNK_REQUEST (0x05)~~ - Replaced with UPLOAD_REQUEST
- ~~CHUNK_RESPONSE (0x06)~~ - Integrated into UPLOAD_REQUEST response
- ~~PERFORMANCE_UPDATE (0x07)~~ - Replaced with METRICS_REPORT
- ~~CONNECTION_STATUS (0x08)~~ - Simplified connection tracking

## Client-Centric Peer Management

### External Peer Pool Integration

Clients receive peer information from external sources in this format:

```json
{
  "peers": [
    {
      "address": "192.168.1.100",
      "control_port": 8080,
      "data_port": 8081
    },
    {
      "address": "192.168.1.101", 
      "control_port": 8080,
      "data_port": 8081
    }
  ]
}
```

### Multi-Peer Connection Management

- Clients establish connections to 15-25 servers simultaneously
- Each connection follows the same 4-message protocol
- Upload speed is aggregated across all connections
- BitTorrent-style algorithms manage peer selection and replacement

## Security Considerations

1. **Message Size Limits**: Maximum 1MB per message (increased from 255 bytes)
2. **Connection Limits**: Servers should limit concurrent connections per client
3. **Rate Limiting**: Implement connection and message rate limiting
4. **Input Validation**: Validate all JSON payloads and numeric ranges
5. **Session Management**: Proper cleanup of upload sessions
6. **Resource Management**: Monitor memory and CPU usage for concurrent uploads

## Performance Considerations

1. **Upload-Optimized**: Protocol designed specifically for upload speed measurement
2. **High Throughput**: Support for 1MB chunks for maximum throughput
3. **Real-time Metrics**: Server provides immediate feedback on upload performance
4. **Concurrent Testing**: Designed for 20+ simultaneous server connections
5. **Minimal Overhead**: Simplified protocol reduces processing overhead