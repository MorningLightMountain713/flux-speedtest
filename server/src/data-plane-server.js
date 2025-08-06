const EventEmitter = require('events');
const crypto = require('crypto');

class DataPlaneServer extends EventEmitter {
    constructor() {
        super();
        this.activeSessions = new Map();
        this.chunkBuffers = new Map();
        this.sessionMetrics = new Map();
        this.clientToConnectionMap = new Map(); // Map client IDs to connection IDs
    }

    handleConnection(socket, connectionId) {
        console.log(`Data plane handling connection: ${connectionId}`);
        
        const session = {
            connectionId,
            socket,
            startTime: Date.now(),
            bytesTransferred: 0,
            chunksTransferred: 0,
            currentTransfer: null,
            active: true
        };

        this.activeSessions.set(connectionId, session);

        socket.on('data', (data) => {
            this.handleIncomingData(session, data);
        });

        socket.on('error', (error) => {
            console.error(`Data plane error ${connectionId}:`, error.message);
            this.cleanupSession(connectionId);
        });

        socket.on('close', () => {
            console.log(`Data plane connection closed: ${connectionId}`);
            this.cleanupSession(connectionId);
        });
    }

    handleIncomingData(session, data) {
        if (!session.currentTransfer) {
            // Auto-start upload measurement if we receive data without explicit transfer
            console.log(`Auto-starting upload measurement for ${session.connectionId}`);
            session.currentTransfer = {
                sessionId: `auto_upload_${Date.now()}`,
                type: 'upload',
                chunkSize: data.length,
                chunkCount: 1,
                chunksCompleted: 0,
                startTime: Date.now(),
                targetBytes: 0 // Unknown target for auto-start
            };
        }

        session.bytesTransferred += data.length;
        session.chunksTransferred++;
        session.currentTransfer.chunksCompleted++;

        // Update metrics with high precision timing
        this.updateUploadMetrics(session, data.length);

        // Log upload progress periodically
        if (session.chunksTransferred % 100 === 0) {
            const metrics = this.sessionMetrics.get(session.connectionId);
            console.log(`Upload progress ${session.connectionId}: ${metrics.bytesTransferred} bytes, ${(metrics.throughput / 1000000).toFixed(2)} Mbps`);
        }
    }

    // Called by control plane when chunk request is approved
    startChunkTransfer(sessionId, clientId, chunkSize, chunkCount, transferType, testDuration = 10) {
        const session = this.findSessionByClient(clientId);
        if (!session) {
            console.error(`No data plane session found for client: ${clientId}`);
            return false;
        }

        // Map client to this session's connection
        this.clientToConnectionMap.set(clientId, session.connectionId);

        console.log(`Starting ${transferType} transfer: ${chunkCount} chunks of ${chunkSize} bytes`);

        session.currentTransfer = {
            sessionId,
            type: transferType,
            chunkSize,
            chunkCount,
            chunksCompleted: 0,
            startTime: Date.now(),
            targetBytes: chunkSize * chunkCount,
            testDuration: testDuration
        };

        if (transferType === 'download') {
            this.startDownloadTransfer(session);
        } else if (transferType === 'upload') {
            this.startUploadTransfer(session);
        }

        return true;
    }

    startDownloadTransfer(session) {
        const transfer = session.currentTransfer;
        const chunkData = this.generateChunkData(transfer.chunkSize);
        
        // Store chunk for reuse
        this.chunkBuffers.set(transfer.sessionId, chunkData);
        
        console.log(`Starting download transfer: sending ${transfer.chunkSize} byte chunks for ${transfer.testDuration}s`);

        // Time-based sending (like proper speedtest)
        const startTime = Date.now();
        const endTime = startTime + (transfer.testDuration * 1000);
        
        // Send chunks as fast as possible until time expires
        const sendNextChunk = () => {
            const now = Date.now();
            
            // Check time limit and session status
            if (now >= endTime || !session.active || !session.socket.writable) {
                console.log(`Download transfer completed for ${transfer.sessionId}: ${session.bytesTransferred} bytes in ${now - startTime}ms`);
                this.completeTransfer(session);
                return;
            }

            try {
                const written = session.socket.write(chunkData);
                if (written) {
                    transfer.chunksCompleted++;
                    session.bytesTransferred += chunkData.length;
                    session.chunksTransferred++;

                    // Update download metrics
                    this.updateDownloadMetrics(session, chunkData.length);

                    // Log progress periodically
                    if (transfer.chunksCompleted % 1000 === 0) {
                        const elapsed = now - startTime;
                        const throughputMbps = (session.bytesTransferred * 8) / (elapsed / 1000) / 1000000;
                        console.log(`Download progress ${session.connectionId}: ${session.bytesTransferred} bytes, ${throughputMbps.toFixed(2)} Mbps`);
                    }
                }

                // Schedule next chunk immediately for maximum throughput
                setImmediate(sendNextChunk);
            } catch (error) {
                console.error(`Error sending download chunk:`, error);
                this.completeTransfer(session, error);
            }
        };

        sendNextChunk();
    }

    startUploadTransfer(session) {
        const transfer = session.currentTransfer;
        console.log(`Ready to receive ${transfer.chunkCount} upload chunks of ${transfer.chunkSize} bytes`);
        
        // For upload, we just wait for data and track it
        // The data handling is done in handleIncomingData
    }

    generateChunkData(size) {
        // Generate pseudo-random data for testing
        // Using a deterministic pattern for consistency
        const buffer = Buffer.alloc(size);
        const pattern = Buffer.from('SPEEDTEST_DATA_CHUNK_');
        
        for (let i = 0; i < size; i++) {
            buffer[i] = pattern[i % pattern.length];
        }
        
        return buffer;
    }

    updateSessionMetrics(session) {
        const now = Date.now();
        const duration = now - session.startTime;
        const throughput = duration > 0 ? (session.bytesTransferred * 8) / (duration / 1000) : 0; // bits per second

        const metrics = {
            connectionId: session.connectionId,
            bytesTransferred: session.bytesTransferred,
            chunksTransferred: session.chunksTransferred,
            duration: duration,
            throughput: throughput,
            timestamp: now
        };

        this.sessionMetrics.set(session.connectionId, metrics);

        // Emit metrics event
        this.emit('metricsUpdate', metrics);
    }

    updateUploadMetrics(session, chunkSize) {
        const now = Date.now();
        const duration = now - session.startTime;
        const throughput = duration > 0 ? (session.bytesTransferred * 8) / (duration / 1000) : 0; // bits per second
        
        // Calculate instantaneous speed for this chunk
        if (!session.lastChunkTime) {
            session.lastChunkTime = session.startTime;
        }
        const chunkDuration = now - session.lastChunkTime;
        const instantThroughput = chunkDuration > 0 ? (chunkSize * 8) / (chunkDuration / 1000) : 0;
        session.lastChunkTime = now;

        const metrics = {
            connectionId: session.connectionId,
            bytesTransferred: session.bytesTransferred,
            chunksTransferred: session.chunksTransferred,
            duration: duration,
            throughput: throughput,
            instantThroughput: instantThroughput,
            uploadSpeed: throughput / 8, // bytes per second
            timestamp: now
        };

        this.sessionMetrics.set(session.connectionId, metrics);

        // Emit metrics event for real-time monitoring
        this.emit('metricsUpdate', metrics);
    }

    updateDownloadMetrics(session, chunkSize) {
        const now = Date.now();
        const duration = now - session.startTime;
        const throughput = duration > 0 ? (session.bytesTransferred * 8) / (duration / 1000) : 0; // bits per second
        
        // Calculate instantaneous speed for this chunk
        if (!session.lastChunkTime) {
            session.lastChunkTime = session.startTime;
        }
        const chunkDuration = now - session.lastChunkTime;
        const instantThroughput = chunkDuration > 0 ? (chunkSize * 8) / (chunkDuration / 1000) : 0;
        session.lastChunkTime = now;

        const metrics = {
            connectionId: session.connectionId,
            bytesTransferred: session.bytesTransferred,
            chunksTransferred: session.chunksTransferred,
            duration: duration,
            throughput: throughput,
            instantThroughput: instantThroughput,
            downloadSpeed: throughput / 8, // bytes per second  
            timestamp: now
        };

        this.sessionMetrics.set(session.connectionId, metrics);

        // Emit metrics event for real-time monitoring
        this.emit('metricsUpdate', metrics);
    }

    completeTransfer(session, error = null) {
        if (!session.currentTransfer) {
            return;
        }

        const transfer = session.currentTransfer;
        const finalMetrics = this.sessionMetrics.get(session.connectionId);

        console.log(`Transfer completed for ${session.connectionId}: ${JSON.stringify(finalMetrics)}`);

        // Emit completion event
        this.emit('transferComplete', {
            sessionId: transfer.sessionId,
            type: transfer.type,
            success: !error,
            error: error ? error.message : null,
            metrics: finalMetrics
        });

        // Cleanup transfer state
        session.currentTransfer = null;
        this.chunkBuffers.delete(transfer.sessionId);
    }

    findSessionByClient(clientId) {
        // Check if we have a mapped connection for this client
        const connectionId = this.clientToConnectionMap.get(clientId);
        if (connectionId && this.activeSessions.has(connectionId)) {
            const session = this.activeSessions.get(connectionId);
            if (session.active) {
                return session;
            }
        }

        // Fall back to first available active session (for new clients)
        for (const session of this.activeSessions.values()) {
            if (session.active && !session.currentTransfer) {
                return session;
            }
        }
        
        return null;
    }

    cleanupSession(connectionId) {
        const session = this.activeSessions.get(connectionId);
        if (session) {
            session.active = false;
            if (session.currentTransfer) {
                this.completeTransfer(session, new Error('Connection closed'));
            }
            
            // Clean up client mapping
            for (const [clientId, connId] of this.clientToConnectionMap.entries()) {
                if (connId === connectionId) {
                    this.clientToConnectionMap.delete(clientId);
                }
            }
            
            this.activeSessions.delete(connectionId);
            this.sessionMetrics.delete(connectionId);
        }
    }

    getActiveSessionCount() {
        return this.activeSessions.size;
    }

    getSessionMetrics(connectionId) {
        return this.sessionMetrics.get(connectionId);
    }

    getAllMetrics() {
        return Array.from(this.sessionMetrics.values());
    }
}

module.exports = DataPlaneServer;