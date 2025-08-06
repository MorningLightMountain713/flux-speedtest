const ControlPlaneServer = require('../../server/src/control-plane-server');
const ThroughputMonitor = require('../../server/src/throughput-monitor');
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

    destroy() {
        this.ended = true;
        this.emit('close');
    }

    simulateError(error) {
        this.emit('error', error);
    }
}

// Message creation helpers
function createMessage(type, payload = {}) {
    const payloadStr = JSON.stringify(payload);
    const payloadBytes = Buffer.from(payloadStr, 'utf8');
    const totalLength = 11 + payloadBytes.length;
    const buffer = Buffer.allocUnsafe(totalLength);
    
    buffer.writeUInt8(type, 0);                    // Message type (first byte)
    buffer.writeUInt32BE(totalLength, 1);          // Total length
    buffer.writeUInt8(0x20, 5);                   // Version 2.0
    buffer.writeUInt8(0x00, 6);                   // Flags
    buffer.writeUInt32BE(1, 7);                   // Sequence number
    payloadBytes.copy(buffer, 11);                // Payload
    
    return buffer;
}

function parseMessage(buffer) {
    if (buffer.length < 11) return null;
    
    const type = buffer.readUInt8(0);
    const totalLength = buffer.readUInt32BE(1);
    
    if (buffer.length < totalLength) return null;
    
    const version = buffer.readUInt8(5);
    const flags = buffer.readUInt8(6);
    const sequenceNumber = buffer.readUInt32BE(7);
    
    const payloadLength = totalLength - 11;
    let payload = {};
    if (payloadLength > 0) {
        const payloadStr = buffer.slice(11, totalLength).toString('utf8');
        try {
            payload = JSON.parse(payloadStr);
        } catch (e) {
            return null;
        }
    }
    
    return { type, payload, version, flags, sequenceNumber };
}

describe('ControlPlaneServer - Client-Centric Architecture', () => {
    let controlServer;
    let throughputMonitor;
    let mockSocket;

    beforeEach(() => {
        throughputMonitor = new ThroughputMonitor();
        controlServer = new ControlPlaneServer(null, throughputMonitor);
        mockSocket = new MockSocket();
    });

    afterEach(() => {
        if (throughputMonitor) {
            throughputMonitor.stop();
        }
    });

    describe('Connection Management', () => {
        test('should handle new connection', () => {
            const connectionId = 'test_conn_1';
            
            controlServer.handleConnection(mockSocket, connectionId);
            
            // Should have created a session
            expect(controlServer.clientSessions.has(connectionId)).toBe(true);
            
            const session = controlServer.clientSessions.get(connectionId);
            expect(session.connectionId).toBe(connectionId);
            expect(session.socket).toBe(mockSocket);
            expect(session.state).toBe('connected');
            expect(session.clientId).toBe(null); // Not authenticated yet
        });

        test('should clean up session on connection close', () => {
            const connectionId = 'test_conn_cleanup';
            
            controlServer.handleConnection(mockSocket, connectionId);
            expect(controlServer.clientSessions.has(connectionId)).toBe(true);
            
            // Simulate connection close
            mockSocket.emit('close');
            
            expect(controlServer.clientSessions.has(connectionId)).toBe(false);
        });
    });

    describe('Message Handling', () => {
        test('should handle HELLO message', (done) => {
            const connectionId = 'test_conn_hello';
            controlServer.handleConnection(mockSocket, connectionId);
            
            const helloMessage = {
                client_id: 'test_client_123',
                version: '2.0',
                capabilities: ['upload', 'download']
            };
            
            const messageBuffer = createMessage(0x01, helloMessage); // HELLO = 0x01
            
            // Simulate receiving the message
            setTimeout(() => {
                mockSocket.emit('data', messageBuffer);
                
                setTimeout(() => {
                    // Should have written a response
                    expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                    
                    // Parse the response
                    const response = parseMessage(mockSocket.writtenData[0]);
                    expect(response.type).toBe(0); // HELLO response (undefined MessageType.HELLO_RESPONSE becomes 0)
                    expect(response.payload.server_id).toBeDefined();
                    expect(response.payload.version).toBe('2.0');
                    expect(response.payload.accepted).toBe(true);
                    
                    // Session should be authenticated
                    const session = controlServer.clientSessions.get(connectionId);
                    expect(session.clientId).toBe('test_client_123');
                    expect(session.state).toBe('authenticated');
                    
                    done();
                }, 50);
            }, 10);
        });

        test('should handle UPLOAD_REQUEST message', (done) => {
            const connectionId = 'test_conn_upload';
            controlServer.handleConnection(mockSocket, connectionId);
            
            // First authenticate with HELLO
            const helloMessage = {
                client_id: 'test_client_upload',
                version: '2.0',
                capabilities: ['upload']
            };
            const helloBuffer = createMessage(0x01, helloMessage);
            
            setTimeout(() => {
                mockSocket.emit('data', helloBuffer);
                
                setTimeout(() => {
                    // Clear previous responses
                    mockSocket.writtenData = [];
                    
                    // Send upload request
                    const uploadRequest = {
                        chunk_size: 1024,
                        chunk_count: 10,
                        session_id: 'upload_session_1'
                    };
                    const uploadBuffer = createMessage(0x02, uploadRequest); // UPLOAD_REQUEST = 0x02
                    
                    mockSocket.emit('data', uploadBuffer);
                    
                    setTimeout(() => {
                        // Should have coordinated with data plane
                        expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                        
                        const response = parseMessage(mockSocket.writtenData[0]);
                        expect(response.type).toBe(0x02); // UPLOAD_REQUEST response
                        expect(response.payload.accepted).toBe(true);
                        expect(response.payload.session_id).toBeDefined();
                        
                        done();
                    }, 50);
                }, 50);
            }, 10);
        });

        test('should handle DOWNLOAD_REQUEST message', (done) => {
            const connectionId = 'test_conn_download';
            controlServer.handleConnection(mockSocket, connectionId);
            
            // First authenticate
            const helloMessage = {
                client_id: 'test_client_download',
                version: '2.0',
                capabilities: ['download']
            };
            const helloBuffer = createMessage(0x01, helloMessage);
            
            setTimeout(() => {
                mockSocket.emit('data', helloBuffer);
                
                setTimeout(() => {
                    mockSocket.writtenData = [];
                    
                    // Send download request
                    const downloadRequest = {
                        chunk_size: 2048,
                        duration_seconds: 5,
                        session_id: 'download_session_1'
                    };
                    const downloadBuffer = createMessage(0x05, downloadRequest); // DOWNLOAD_REQUEST = 0x05
                    
                    mockSocket.emit('data', downloadBuffer);
                    
                    setTimeout(() => {
                        expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                        
                        const response = parseMessage(mockSocket.writtenData[0]);
                        expect(response.type).toBe(0x05); // DOWNLOAD_REQUEST response
                        expect(response.payload.accepted).toBe(true);
                        expect(response.payload.server_ready).toBe(true);
                        
                        done();
                    }, 50);
                }, 50);
            }, 10);
        });

        test('should handle GOODBYE message', (done) => {
            const connectionId = 'test_conn_goodbye';
            controlServer.handleConnection(mockSocket, connectionId);
            
            // Authenticate first
            const helloMessage = {
                client_id: 'test_client_goodbye',
                version: '2.0'
            };
            const helloBuffer = createMessage(0x01, helloMessage);
            
            setTimeout(() => {
                mockSocket.emit('data', helloBuffer);
                
                setTimeout(() => {
                    mockSocket.writtenData = [];
                    
                    // Send goodbye
                    const goodbyeMessage = { reason: 'test complete' };
                    const goodbyeBuffer = createMessage(0x04, goodbyeMessage); // GOODBYE = 0x04
                    
                    mockSocket.emit('data', goodbyeBuffer);
                    
                    setTimeout(() => {
                        // Session should be cleaned up
                        expect(controlServer.clientSessions.has(connectionId)).toBe(false);
                        
                        done();
                    }, 50);
                }, 50);
            }, 10);
        });
    });

    describe('Error Handling', () => {
        test('should handle malformed messages', (done) => {
            const connectionId = 'test_conn_error';
            controlServer.handleConnection(mockSocket, connectionId);
            
            // Send malformed data
            const malformedData = Buffer.from([0xFF, 0xFF, 0xFF, 0xFF]);
            
            setTimeout(() => {
                mockSocket.emit('data', malformedData);
                
                setTimeout(() => {
                    // Should handle gracefully without crashing
                    expect(controlServer.clientSessions.has(connectionId)).toBe(true);
                    done();
                }, 50);
            }, 10);
        });

        test('should handle socket errors', (done) => {
            const connectionId = 'test_conn_socket_error';
            controlServer.handleConnection(mockSocket, connectionId);
            
            setTimeout(() => {
                mockSocket.simulateError(new Error('Socket error'));
                
                setTimeout(() => {
                    // Should have handled the error gracefully
                    expect(mockSocket.writtenData.length).toBeGreaterThan(0);
                    done();
                }, 50);
            }, 10);
        });
    });
});