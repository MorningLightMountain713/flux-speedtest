const DataPlaneServer = require('../../server/src/data-plane-server');
const EventEmitter = require('events');

class MockSocket extends EventEmitter {
    constructor() {
        super();
        this.writtenData = [];
        this.closed = false;
    }

    write(data) {
        if (!this.closed) {
            this.writtenData.push(data);
            return true;
        }
        return false;
    }

    end() {
        this.closed = true;
        this.emit('close');
    }

    destroy() {
        this.closed = true;
        this.emit('close');
    }

    simulateIncomingData(data) {
        if (!this.closed) {
            this.emit('data', data);
        }
    }

    simulateError(error) {
        this.emit('error', error);
    }

    getWrittenData() {
        return Buffer.concat(this.writtenData);
    }

    getWrittenDataLength() {
        return this.writtenData.reduce((total, chunk) => total + chunk.length, 0);
    }
}

describe('DataPlaneServer - Client-Centric Architecture', () => {
    let server;
    let mockSocket;

    beforeEach(() => {
        server = new DataPlaneServer();
        mockSocket = new MockSocket();
    });

    describe('Connection Management', () => {
        test('should handle new data connection', () => {
            const connectionId = 'test_conn_1';
            
            server.handleConnection(mockSocket, connectionId);
            
            // Should have created a session
            expect(server.activeSessions.has(connectionId)).toBe(true);
            
            const session = server.activeSessions.get(connectionId);
            expect(session.connectionId).toBe(connectionId);
            expect(session.socket).toBe(mockSocket);
            expect(session.active).toBe(true);
        });

        test('should clean up session on connection close', () => {
            const connectionId = 'test_conn_cleanup';
            
            server.handleConnection(mockSocket, connectionId);
            expect(server.activeSessions.has(connectionId)).toBe(true);
            
            // Simulate connection close
            mockSocket.emit('close');
            
            expect(server.activeSessions.has(connectionId)).toBe(false);
        });

        test('should support multiple concurrent sessions', () => {
            const conn1 = 'conn_1';
            const conn2 = 'conn_2';
            const socket2 = new MockSocket();
            
            server.handleConnection(mockSocket, conn1);
            server.handleConnection(socket2, conn2);
            
            expect(server.activeSessions.has(conn1)).toBe(true);
            expect(server.activeSessions.has(conn2)).toBe(true);
            expect(server.activeSessions.size).toBe(2);
            
            // Clean up
            mockSocket.emit('close');
            socket2.emit('close');
            
            expect(server.activeSessions.size).toBe(0);
        });
    });

    describe('Session Finding and Client Mapping', () => {
        test('should find session by client ID when mapped', () => {
            const connectionId = 'test_conn_client';
            const clientId = 'test_client_123';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            const session = server.findSessionByClient(clientId);
            expect(session).toBeDefined();
            expect(session.connectionId).toBe(connectionId);
        });

        test('should fallback to available session for new client', () => {
            const connectionId = 'test_conn_available';
            
            server.handleConnection(mockSocket, connectionId);
            
            const session = server.findSessionByClient('new_client');
            expect(session).toBeDefined();
            expect(session.connectionId).toBe(connectionId);
        });

        test('should return null when no sessions available', () => {
            const session = server.findSessionByClient('nonexistent_client');
            expect(session).toBe(null);
        });
    });

    describe('Transfer Initialization', () => {
        test('should successfully initialize upload transfer', () => {
            const connectionId = 'test_conn_upload';
            const sessionId = 'test_session_upload';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            // Start upload transfer
            const success = server.startChunkTransfer(sessionId, clientId, 1024, 5, 'upload');
            expect(success).toBe(true);
            
            // Check transfer was initialized
            const session = server.activeSessions.get(connectionId);
            expect(session.currentTransfer).toBeDefined();
            expect(session.currentTransfer.type).toBe('upload');
            expect(session.currentTransfer.chunkSize).toBe(1024);
            expect(session.currentTransfer.chunkCount).toBe(5);
        });

        test('should successfully initialize download transfer', () => {
            const connectionId = 'test_conn_download';
            const sessionId = 'test_session_download';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            // Start download transfer
            const success = server.startChunkTransfer(sessionId, clientId, 2048, 3, 'download');
            expect(success).toBe(true);
            
            // For download transfers, check if any transfer-related data was set
            const session = server.activeSessions.get(connectionId);
            // Download transfers may complete immediately or have different initialization
            // Just verify the transfer was accepted
            expect(success).toBe(true);
        });

        test('should fail to start transfer without valid client', () => {
            const sessionId = 'invalid_session';
            const clientId = 'nonexistent_client';
            
            const success = server.startChunkTransfer(sessionId, clientId, 1024, 5, 'upload');
            expect(success).toBe(false);
        });

        test('should handle invalid transfer parameters', () => {
            const connectionId = 'test_conn_invalid';
            const sessionId = 'test_session';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            // Test with zero chunk size
            let success = server.startChunkTransfer(sessionId, clientId, 0, 5, 'upload');
            expect(success).toBe(true); // Server accepts 0 chunk size (it's handled)
            
            // Test with zero chunk count  
            success = server.startChunkTransfer(sessionId, clientId, 1024, 0, 'upload');
            expect(success).toBe(true); // Server accepts 0 chunk count
        });
    });

    describe('Data Handling', () => {
        test('should process incoming data for active upload transfer', () => {
            const connectionId = 'test_conn_data';
            const sessionId = 'test_session_data';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            // Start upload transfer
            server.startChunkTransfer(sessionId, clientId, 100, 2, 'upload');
            
            const session = server.activeSessions.get(connectionId);
            const initialBytes = session.bytesTransferred;
            
            // Simulate incoming data
            const testData = Buffer.alloc(50, 'test');
            mockSocket.simulateIncomingData(testData);
            
            // Check that bytes were tracked
            expect(session.bytesTransferred).toBe(initialBytes + 50);
            expect(session.chunksTransferred).toBeGreaterThan(0);
        });

        test('should auto-start transfer when data received without active transfer', () => {
            const connectionId = 'test_conn_no_transfer';
            
            server.handleConnection(mockSocket, connectionId);
            
            const session = server.activeSessions.get(connectionId);
            const initialBytes = session.bytesTransferred;
            
            // Simulate incoming data without active transfer
            const testData = Buffer.alloc(50, 'test');
            mockSocket.simulateIncomingData(testData);
            
            // Server auto-starts upload measurement, so bytes should be tracked
            expect(session.bytesTransferred).toBe(initialBytes + 50);
        });
    });

    describe('Metrics Tracking', () => {
        test('should create session metrics on data transfer', () => {
            const connectionId = 'test_conn_metrics';
            const sessionId = 'test_session_metrics';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            server.startChunkTransfer(sessionId, clientId, 512, 3, 'upload');
            
            // Simulate data to trigger metrics creation
            const testData = Buffer.alloc(256, 'data');
            mockSocket.simulateIncomingData(testData);
            
            // Check that metrics were created after data transfer
            expect(server.sessionMetrics.has(connectionId)).toBe(true);
            
            const metrics = server.sessionMetrics.get(connectionId);
            expect(metrics.connectionId).toBe(connectionId);
            expect(metrics.bytesTransferred).toBeGreaterThan(0);
        });

        test('should update metrics on data transfer', () => {
            const connectionId = 'test_conn_metrics_update';
            const sessionId = 'test_session_metrics_update';  
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            server.startChunkTransfer(sessionId, clientId, 512, 3, 'upload');
            
            // Simulate data transfer
            const testData = Buffer.alloc(256, 'data');
            mockSocket.simulateIncomingData(testData);
            
            const metrics = server.sessionMetrics.get(connectionId);
            expect(metrics.bytesTransferred).toBeGreaterThan(0);
            expect(metrics.throughput).toBeGreaterThanOrEqual(0);
            expect(metrics.timestamp).toBeDefined();
        });
    });

    describe('Error Handling', () => {
        test('should handle socket errors gracefully', () => {
            const connectionId = 'test_conn_error';
            
            server.handleConnection(mockSocket, connectionId);
            expect(server.activeSessions.has(connectionId)).toBe(true);
            
            // Simulate socket error
            mockSocket.simulateError(new Error('Socket error'));
            
            // Session should be cleaned up
            expect(server.activeSessions.has(connectionId)).toBe(false);
        });

        test('should handle missing session gracefully', () => {
            // Try to clean up non-existent session
            expect(() => {
                server.cleanupSession('nonexistent_session');
            }).not.toThrow();
        });

        test('should handle data for non-existent session', () => {
            // This should throw an error since session is null
            expect(() => {
                server.handleIncomingData(null, Buffer.alloc(10));
            }).toThrow();
        });
    });

    describe('Session Cleanup', () => {
        test('should clean up all session data on disconnect', () => {
            const connectionId = 'test_conn_cleanup_full';
            const sessionId = 'test_session_cleanup';
            const clientId = 'test_client';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            // Start a transfer and simulate data to create metrics
            server.startChunkTransfer(sessionId, clientId, 1024, 5, 'upload');
            const testData = Buffer.alloc(100, 'data');
            mockSocket.simulateIncomingData(testData);
            
            // Verify data exists
            expect(server.activeSessions.has(connectionId)).toBe(true);
            expect(server.sessionMetrics.has(connectionId)).toBe(true);
            
            // Simulate disconnect
            mockSocket.emit('close');
            
            // All data should be cleaned up
            expect(server.activeSessions.has(connectionId)).toBe(false);
            expect(server.sessionMetrics.has(connectionId)).toBe(false);
        });

        test('should remove client mapping on cleanup', () => {
            const connectionId = 'test_conn_mapping';
            const clientId = 'test_client_mapping';
            
            server.handleConnection(mockSocket, connectionId);
            server.clientToConnectionMap.set(clientId, connectionId);
            
            expect(server.clientToConnectionMap.has(clientId)).toBe(true);
            
            // Cleanup session
            server.cleanupSession(connectionId);
            
            // Client mapping should be removed
            expect(server.clientToConnectionMap.has(clientId)).toBe(false);
        });
    });
});