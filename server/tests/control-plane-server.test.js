const ControlPlaneServer = require('../src/control-plane-server');
const PeerRegistry = require('../src/peer-registry');
const ThroughputMonitor = require('../src/throughput-monitor');
const EventEmitter = require('events');

class MockSocket extends EventEmitter {
    constructor() {
        super();
        this.writtenData = [];
        this.ended = false;
    }

    write(data) {
        this.writtenData.push(data);
        return true;
    }

    end() {
        this.ended = true;
        this.emit('close');
    }
}

describe('ControlPlaneServer', () => {
    let controlServer;
    let peerRegistry;
    let throughputMonitor;
    let mockSocket;

    beforeEach(() => {
        peerRegistry = new PeerRegistry();
        throughputMonitor = new ThroughputMonitor();
        controlServer = new ControlPlaneServer(peerRegistry, throughputMonitor);
        mockSocket = new MockSocket();
    });

    afterEach(() => {
        if (throughputMonitor) {
            throughputMonitor.stop();
        }
    });

    describe('Message Handling', () => {
        test('should handle HELLO message correctly', (done) => {
            const helloMessage = {
                client_id: 'test_client_123',
                version: '1.0',
                capabilities: {
                    max_connections: 20,
                    supported_chunk_sizes: [4096, 8192, 16384, 32768, 65536],
                    compression_support: ['none'],
                    encryption_support: ['none']
                }
            };

            const messageBuffer = createTestMessage(0x01, helloMessage);
            
            controlServer.handleConnection(mockSocket, 'test_conn_123');
            
            setTimeout(() => {
                mockSocket.emit('data', messageBuffer);
                
                setTimeout(() => {
                    // Check that HELLO_RESPONSE was sent
                    expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                    
                    // Parse the response
                    const response = parseMessage(mockSocket.writtenData[0]);
                    expect(response.type).toBe(0x02); // HELLO_RESPONSE
                    
                    const responseData = JSON.parse(response.payload);
                    expect(responseData.accepted).toBe(true);
                    expect(responseData.version).toBe('1.0');
                    
                    done();
                }, 50);
            }, 50);
        });

        test('should handle PEER_REQUEST message correctly', (done) => {
            // First authenticate with HELLO
            const helloMessage = {
                client_id: 'test_client_456',
                version: '1.0',
                capabilities: { max_connections: 20 }
            };

            const peerRequestMessage = {
                requested_count: 5,
                performance_criteria: {
                    min_throughput: 1000000,
                    reliability_threshold: 0.8
                },
                exclude_peers: []
            };

            controlServer.handleConnection(mockSocket, 'test_conn_456');
            
            // Send HELLO first
            const helloBuffer = createTestMessage(0x01, helloMessage);
            mockSocket.emit('data', helloBuffer);
            
            setTimeout(() => {
                // Send PEER_REQUEST
                const peerRequestBuffer = createTestMessage(0x03, peerRequestMessage);
                mockSocket.emit('data', peerRequestBuffer);
                
                setTimeout(() => {
                    // Should have HELLO_RESPONSE and PEER_RESPONSE
                    expect(mockSocket.writtenData.length).toBe(2);
                    
                    const peerResponse = parseMessage(mockSocket.writtenData[1]);
                    expect(peerResponse.type).toBe(0x04); // PEER_RESPONSE
                    
                    const responseData = JSON.parse(peerResponse.payload);
                    expect(responseData.peers).toBeDefined();
                    expect(Array.isArray(responseData.peers)).toBe(true);
                    expect(responseData.total_available).toBeGreaterThanOrEqual(0);
                    
                    done();
                }, 50);
            }, 50);
        });

        test('should handle CHUNK_REQUEST message correctly', (done) => {
            // First authenticate
            const helloMessage = {
                client_id: 'test_client_789',
                version: '1.0',
                capabilities: { max_connections: 20 }
            };

            const chunkRequestMessage = {
                session_id: 'test_session_123',
                chunk_size: 65536,
                chunk_count: 100,
                transfer_type: 'download',
                priority: 'high'
            };

            controlServer.handleConnection(mockSocket, 'test_conn_789');
            
            const helloBuffer = createTestMessage(0x01, helloMessage);
            mockSocket.emit('data', helloBuffer);
            
            setTimeout(() => {
                const chunkRequestBuffer = createTestMessage(0x05, chunkRequestMessage);
                mockSocket.emit('data', chunkRequestBuffer);
                
                setTimeout(() => {
                    expect(mockSocket.writtenData.length).toBe(2);
                    
                    const chunkResponse = parseMessage(mockSocket.writtenData[1]);
                    expect(chunkResponse.type).toBe(0x06); // CHUNK_RESPONSE
                    
                    const responseData = JSON.parse(chunkResponse.payload);
                    expect(responseData.session_id).toBe('test_session_123');
                    expect(responseData.accepted).toBe(true);
                    expect(responseData.start_time).toBeDefined();
                    
                    done();
                }, 50);
            }, 50);
        });

        test('should handle PERFORMANCE_UPDATE message correctly', (done) => {
            // First authenticate
            const helloMessage = {
                client_id: 'test_client_perf',
                version: '1.0',
                capabilities: { max_connections: 20 }
            };

            const performanceMessage = {
                peer_id: 'target_peer_123',
                session_id: 'test_session_perf',
                metrics: {
                    throughput: 5242880,
                    latency: 25,
                    packet_loss: 0.001,
                    chunks_received: 500,
                    bytes_received: 32768000
                },
                timestamp: Date.now()
            };

            controlServer.handleConnection(mockSocket, 'test_conn_perf');
            
            const helloBuffer = createTestMessage(0x01, helloMessage);
            mockSocket.emit('data', helloBuffer);
            
            setTimeout(() => {
                const perfBuffer = createTestMessage(0x07, performanceMessage);
                mockSocket.emit('data', perfBuffer);
                
                setTimeout(() => {
                    // Performance update doesn't send a response, just processes
                    expect(mockSocket.writtenData.length).toBe(1); // Only HELLO_RESPONSE
                    done();
                }, 50);
            }, 50);
        });

        test('should handle GOODBYE message correctly', (done) => {
            const helloMessage = {
                client_id: 'test_client_goodbye',
                version: '1.0',
                capabilities: { max_connections: 20 }
            };

            const goodbyeMessage = {
                reason: 'client_shutdown',
                final_metrics: {
                    total_bytes_transferred: 1073741824,
                    session_duration: 300000,
                    average_throughput: 3579139
                }
            };

            controlServer.handleConnection(mockSocket, 'test_conn_goodbye');
            
            const helloBuffer = createTestMessage(0x01, helloMessage);
            mockSocket.emit('data', helloBuffer);
            
            setTimeout(() => {
                const goodbyeBuffer = createTestMessage(0x09, goodbyeMessage);
                mockSocket.emit('data', goodbyeBuffer);
                
                setTimeout(() => {
                    expect(mockSocket.ended).toBe(true);
                    done();
                }, 50);
            }, 50);
        });
    });

    describe('Error Handling', () => {
        test('should send error for invalid message type', (done) => {
            const invalidMessage = { test: 'data' };
            const messageBuffer = createTestMessage(0xFF, invalidMessage); // Invalid type
            
            controlServer.handleConnection(mockSocket, 'test_conn_error');
            mockSocket.emit('data', messageBuffer);
            
            setTimeout(() => {
                expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                const response = parseMessage(mockSocket.writtenData[0]);
                expect(response.type).toBe(0xFF); // ERROR
                done();
            }, 50);
        });

        test('should reject PEER_REQUEST when not authenticated', (done) => {
            const peerRequestMessage = { requested_count: 5 };
            const messageBuffer = createTestMessage(0x03, peerRequestMessage);
            
            controlServer.handleConnection(mockSocket, 'test_conn_unauth');
            mockSocket.emit('data', messageBuffer);
            
            setTimeout(() => {
                expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                const response = parseMessage(mockSocket.writtenData[0]);
                expect(response.type).toBe(0xFF); // ERROR
                
                const errorData = JSON.parse(response.payload);
                expect(errorData.error_message).toContain('Not authenticated');
                done();
            }, 50);
        });
    });
});

// Helper functions
function createTestMessage(type, payload) {
    const payloadJson = JSON.stringify(payload);
    const payloadBuffer = Buffer.from(payloadJson, 'utf8');
    const totalLength = 11 + payloadBuffer.length; // Updated header size
    
    const header = Buffer.alloc(11); // Updated header size
    header.writeUInt8(type, 0);
    header.writeUInt32BE(totalLength, 1);    // 4-byte length
    header.writeUInt8(0x10, 5);              // version 1.0, offset adjusted
    header.writeUInt8(0, 6);                 // flags, offset adjusted
    header.writeUInt32BE(1, 7);              // sequence number, offset adjusted
    
    return Buffer.concat([header, payloadBuffer]);
}

function parseMessage(buffer) {
    const type = buffer.readUInt8(0);
    const length = buffer.readUInt32BE(1);       // 4-byte length
    const version = buffer.readUInt8(5);         // Offset adjusted
    const flags = buffer.readUInt8(6);           // Offset adjusted
    const sequenceNumber = buffer.readUInt32BE(7); // Offset adjusted
    
    const payloadLength = length - 11;           // Updated header size
    const payload = payloadLength > 0 ? buffer.slice(11, length).toString('utf8') : ''; // Updated offset
    
    return { type, length, version, flags, sequenceNumber, payload };
}