const DataPlaneServer = require('../src/data-plane-server');
const EventEmitter = require('events');

// Mock socket for testing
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

describe('DataPlaneServer', () => {
    let server;
    let mockSocket;

    beforeEach(() => {
        server = new DataPlaneServer();
        mockSocket = new MockSocket();
    });

    afterEach(() => {
        if (server) {
            // Clean up any active sessions
            server.activeSessions.clear();
            server.sessionMetrics.clear();
            server.chunkBuffers.clear();
        }
    });

    test('should handle new connections', () => {
        const connectionId = 'test_conn_1';
        
        server.handleConnection(mockSocket, connectionId);
        
        expect(server.getActiveSessionCount()).toBe(1);
        expect(server.activeSessions.has(connectionId)).toBe(true);
    });

    test('should cleanup sessions on socket close', () => {
        const connectionId = 'test_conn_1';
        
        server.handleConnection(mockSocket, connectionId);
        expect(server.getActiveSessionCount()).toBe(1);
        
        mockSocket.end();
        
        expect(server.getActiveSessionCount()).toBe(0);
        expect(server.activeSessions.has(connectionId)).toBe(false);
    });

    test('should start download transfer', (done) => {
        const connectionId = 'test_conn_1';
        const sessionId = 'test_session_1';
        const clientId = 'test_client';
        
        server.handleConnection(mockSocket, connectionId);
        
        const success = server.startChunkTransfer(sessionId, clientId, 1024, 10, 'download');
        expect(success).toBe(true);
        
        // Allow some time for chunks to be sent
        setTimeout(() => {
            expect(mockSocket.getWrittenDataLength()).toBeGreaterThan(0);
            done();
        }, 100);
    });

    test('should handle upload transfer', () => {
        const connectionId = 'test_conn_1';
        const sessionId = 'test_session_1';
        const clientId = 'test_client';
        
        server.handleConnection(mockSocket, connectionId);
        
        const success = server.startChunkTransfer(sessionId, clientId, 1024, 10, 'upload');
        expect(success).toBe(true);
        
        // Simulate incoming data for upload test
        const testData = Buffer.alloc(1024, 'A');
        mockSocket.simulateIncomingData(testData);
        
        const session = Array.from(server.activeSessions.values())[0];
        expect(session.bytesTransferred).toBe(1024);
        expect(session.chunksTransferred).toBe(1);
    });

    test('should emit metrics updates', (done) => {
        const connectionId = 'test_conn_1';
        const sessionId = 'test_session_1';
        const clientId = 'test_client';
        
        server.handleConnection(mockSocket, connectionId);
        
        server.on('metricsUpdate', (metrics) => {
            expect(metrics.connectionId).toBe(connectionId);
            expect(metrics.bytesTransferred).toBeGreaterThan(0);
            expect(metrics.throughput).toBeGreaterThanOrEqual(0);
            done();
        });
        
        server.startChunkTransfer(sessionId, clientId, 512, 5, 'upload');
        
        // Simulate some data transfer
        const testData = Buffer.alloc(512, 'B');
        mockSocket.simulateIncomingData(testData);
    });

    test('should emit transfer completion', (done) => {
        const connectionId = 'test_conn_1';
        const sessionId = 'test_session_1';
        const clientId = 'test_client';
        
        server.handleConnection(mockSocket, connectionId);
        
        server.on('transferComplete', (completionData) => {
            expect(completionData.sessionId).toBe(sessionId);
            expect(completionData.success).toBe(true);
            expect(completionData.metrics).toBeDefined();
            done();
        });
        
        server.startChunkTransfer(sessionId, clientId, 100, 1, 'download');
        
        // Complete the transfer by closing the session
        setTimeout(() => {
            const session = Array.from(server.activeSessions.values())[0];
            if (session) {
                server.completeTransfer(session);
            }
        }, 50);
    });

    test('should generate consistent chunk data', () => {
        const size = 1024;
        const data1 = server.generateChunkData(size);
        const data2 = server.generateChunkData(size);
        
        expect(data1.length).toBe(size);
        expect(data2.length).toBe(size);
        expect(data1.equals(data2)).toBe(true); // Should be deterministic
    });

    test('should handle socket errors gracefully', () => {
        const connectionId = 'test_conn_1';
        
        server.handleConnection(mockSocket, connectionId);
        expect(server.getActiveSessionCount()).toBe(1);
        
        const error = new Error('Socket error');
        mockSocket.simulateError(error);
        
        expect(server.getActiveSessionCount()).toBe(0);
    });

    test('should return session metrics', () => {
        const connectionId = 'test_conn_1';
        const sessionId = 'test_session_1';
        const clientId = 'test_client';
        
        server.handleConnection(mockSocket, connectionId);
        server.startChunkTransfer(sessionId, clientId, 1024, 5, 'upload');
        
        // Simulate some data transfer
        const testData = Buffer.alloc(1024, 'C');
        mockSocket.simulateIncomingData(testData);
        
        const metrics = server.getSessionMetrics(connectionId);
        expect(metrics).toBeDefined();
        expect(metrics.bytesTransferred).toBe(1024);
        expect(metrics.chunksTransferred).toBe(1);
    });

    test('should handle multiple concurrent sessions', () => {
        const connections = [];
        const sessions = [];
        
        // Create multiple connections
        for (let i = 0; i < 3; i++) {
            const connectionId = `test_conn_${i}`;
            const sessionId = `test_session_${i}`;
            const clientId = `test_client_${i}`;
            const socket = new MockSocket();
            
            server.handleConnection(socket, connectionId);
            server.startChunkTransfer(sessionId, clientId, 512, 3, 'upload');
            
            connections.push(socket);
            sessions.push({ connectionId, sessionId, clientId });
        }
        
        expect(server.getActiveSessionCount()).toBe(3);
        
        // Simulate data transfer for each session
        connections.forEach((socket, index) => {
            const testData = Buffer.alloc(512, String.fromCharCode(65 + index)); // A, B, C
            socket.simulateIncomingData(testData);
        });
        
        // Check that all sessions received data
        const allMetrics = server.getAllMetrics();
        expect(allMetrics.length).toBe(3);
        allMetrics.forEach(metrics => {
            expect(metrics.bytesTransferred).toBe(512);
            expect(metrics.chunksTransferred).toBe(1);
        });
    });
});