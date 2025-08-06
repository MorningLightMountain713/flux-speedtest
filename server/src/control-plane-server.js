const EventEmitter = require('events');

// Message types for client-centric architecture (5 essential types)
const MessageType = {
    HELLO: 0x01,
    UPLOAD_REQUEST: 0x02,
    DOWNLOAD_REQUEST: 0x05,    // NEW - Download speedtest request
    METRICS_REPORT: 0x03,
    GOODBYE: 0x04,
    ERROR: 0xFF
};

// Error codes
const ErrorCode = {
    SUCCESS: 0,
    CONNECTION_FAILED: 1,
    TIMEOUT: 2,
    PROTOCOL_ERROR: 3,
    RESOURCE_EXHAUSTED: 4,
    PEER_UNAVAILABLE: 5,
    INVALID_MESSAGE: 6,
    UNKNOWN_ERROR: 255
};

class ControlPlaneServer extends EventEmitter {
    constructor(peerRegistry = null, throughputMonitor = null) {
        super();
        this.throughputMonitor = throughputMonitor;
        this.clientSessions = new Map();
        this.sequenceCounter = 1;
        this.protocolVersion = 0x20; // Version 2.0 - Client-centric
    }

    handleConnection(socket, connectionId) {
        console.log(`Control plane handling connection: ${connectionId}`);
        
        const session = {
            connectionId,
            socket,
            clientId: null,
            capabilities: null,
            state: 'connected',
            lastActivity: Date.now(),
            messageBuffer: Buffer.alloc(0)
        };

        this.clientSessions.set(connectionId, session);

        socket.on('data', (data) => {
            this.handleIncomingData(session, data);
        });

        socket.on('error', (error) => {
            console.error(`Control plane error ${connectionId}:`, error.message);
            this.sendError(session, ErrorCode.CONNECTION_FAILED, error.message);
        });

        socket.on('close', () => {
            console.log(`Control plane connection closed: ${connectionId}`);
            this.clientSessions.delete(connectionId);
        });
    }

    handleIncomingData(session, data) {
        console.log(`Received ${data.length} bytes from ${session.connectionId}:`, data.slice(0, Math.min(20, data.length)));
        // Append new data to buffer
        session.messageBuffer = Buffer.concat([session.messageBuffer, data]);
        session.lastActivity = Date.now();

        // Process complete messages
        while (session.messageBuffer.length >= 11) { // Minimum header size (1+4+1+1+4)
            const message = this.parseMessage(session.messageBuffer);
            if (!message) {
                break; // Incomplete message, wait for more data
            }

            // Remove processed message from buffer
            session.messageBuffer = session.messageBuffer.slice(message.totalLength);

            // Handle the parsed message
            this.handleMessage(session, message);
        }
    }

    parseMessage(buffer) {
        if (buffer.length < 11) {
            return null; // Not enough data for header
        }

        const header = {
            type: buffer.readUInt8(0),
            length: buffer.readUInt32BE(1),      // Changed to 4-byte length
            version: buffer.readUInt8(5),        // Offset adjusted
            flags: buffer.readUInt8(6),          // Offset adjusted
            sequenceNumber: buffer.readUInt32BE(7) // Offset adjusted
        };

        if (buffer.length < header.length) {
            return null; // Not enough data for complete message
        }

        const payloadLength = header.length - 11;
        const payload = payloadLength > 0 ? buffer.slice(11, header.length).toString('utf8') : '';

        return {
            ...header,
            payload,
            totalLength: header.length
        };
    }

    handleMessage(session, message) {
        console.log(`Processing message type: ${message.type} from ${session.connectionId}`);

        try {
            switch (message.type) {
                case MessageType.HELLO:
                    this.handleHello(session, message);
                    break;
                case MessageType.UPLOAD_REQUEST:
                    this.handleUploadRequest(session, message);
                    break;
                case MessageType.DOWNLOAD_REQUEST:
                    this.handleDownloadRequest(session, message);
                    break;
                case MessageType.METRICS_REPORT:
                    this.handleMetricsReport(session, message);
                    break;
                case MessageType.GOODBYE:
                    this.handleGoodbye(session, message);
                    break;
                default:
                    this.sendError(session, ErrorCode.INVALID_MESSAGE, `Unknown message type: ${message.type}`);
            }
        } catch (error) {
            console.error(`Error handling message:`, error);
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, error.message);
        }
    }

    handleHello(session, message) {
        try {
            const helloData = JSON.parse(message.payload);
            
            // Validate required fields
            if (!helloData.client_id || !helloData.version || !helloData.capabilities) {
                this.sendError(session, ErrorCode.INVALID_MESSAGE, 'Missing required HELLO fields');
                return;
            }

            // Store client information
            session.clientId = helloData.client_id;
            session.capabilities = helloData.capabilities;
            session.state = 'authenticated';

            console.log(`Client authenticated: ${session.clientId}`);

            // Send HELLO_RESPONSE
            const response = {
                server_id: `server_${Date.now()}`,
                version: '2.0', // Updated for client-centric architecture
                accepted: true,
                capabilities: {
                    max_chunk_size: 1048576, // 1MB max chunk for upload
                    upload_measurement: true,
                    compression: 'none',
                    encryption: 'none'
                }
            };

            console.log(`Sending HELLO_RESPONSE to ${session.connectionId}:`, response);
            this.sendMessage(session, MessageType.HELLO_RESPONSE, response);

        } catch (error) {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, `Invalid HELLO payload: ${error.message}`);
        }
    }

    handleUploadRequest(session, message) {
        if (session.state !== 'authenticated') {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, 'Not authenticated');
            return;
        }

        try {
            const requestData = JSON.parse(message.payload);
            const sessionId = requestData.session_id || `upload_${Date.now()}_${Math.random().toString(36).substr(2, 9)}`;
            const chunkSize = requestData.chunk_size || 65536;
            const chunkCount = requestData.chunk_count || 100;

            console.log(`Upload request from ${session.clientId}: ${chunkCount} chunks of ${chunkSize} bytes`);

            // Prepare for upload speed measurement
            const response = {
                session_id: sessionId,
                accepted: true,
                start_time: Date.now(),
                max_chunk_size: 1048576, // 1MB max chunk
                expected_duration: Math.ceil((chunkSize * chunkCount) / 1000000) * 1000 // Estimate in ms
            };

            this.sendMessage(session, MessageType.UPLOAD_REQUEST, response);

            // Emit event for data plane coordination
            this.emit('uploadRequest', {
                sessionId,
                clientId: session.clientId,
                chunkSize,
                chunkCount
            });

        } catch (error) {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, `Invalid UPLOAD_REQUEST payload: ${error.message}`);
        }
    }

    handleDownloadRequest(session, message) {
        if (session.state !== 'authenticated') {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, 'Not authenticated');
            return;
        }

        try {
            const requestData = JSON.parse(message.payload);
            const sessionId = requestData.session_id || `download_${Date.now()}_${Math.random().toString(36).substr(2, 9)}`;
            const chunkSize = requestData.chunk_size || 65536;
            const chunkCount = requestData.chunk_count || 1000;
            const testDuration = requestData.test_duration_seconds || 10;

            console.log(`Download request from ${session.clientId}: ${chunkCount} chunks of ${chunkSize} bytes for ${testDuration}s`);

            // Prepare for download speed test
            const response = {
                session_id: sessionId,
                accepted: true,
                start_time: Date.now(),
                chunk_size: chunkSize,
                chunk_count: chunkCount,
                test_duration_seconds: testDuration,
                server_ready: true
            };

            this.sendMessage(session, MessageType.DOWNLOAD_REQUEST, response);

            // Emit event for data plane coordination
            this.emit('downloadRequest', {
                sessionId,
                clientId: session.clientId,
                chunkSize,
                chunkCount,
                testDuration
            });

        } catch (error) {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, `Invalid DOWNLOAD_REQUEST payload: ${error.message}`);
        }
    }

    handleMetricsReport(session, message) {
        try {
            const reportData = JSON.parse(message.payload);
            
            if (this.throughputMonitor) {
                this.throughputMonitor.updateMetrics(session.clientId, {
                    upload_speed: reportData.upload_speed,
                    bytes_transferred: reportData.bytes_transferred,
                    duration: reportData.duration,
                    chunk_count: reportData.chunk_count,
                    timestamp: reportData.timestamp || Date.now()
                });
            }

            console.log(`Upload metrics from ${session.clientId}: ${(reportData.upload_speed * 8 / 1000000).toFixed(2)} Mbps, ${reportData.bytes_transferred} bytes transferred`);

        } catch (error) {
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, `Invalid METRICS_REPORT payload: ${error.message}`);
        }
    }


    handleGoodbye(session, message) {
        try {
            const goodbyeData = JSON.parse(message.payload);
            console.log(`Client ${session.clientId} disconnecting: ${goodbyeData.reason}`);
            
            if (goodbyeData.final_metrics) {
                console.log(`Final metrics:`, goodbyeData.final_metrics);
            }

            // Close the connection gracefully
            session.socket.end();

        } catch (error) {
            console.error(`Error processing GOODBYE:`, error.message);
            session.socket.end();
        }
    }

    sendMessage(session, type, payload) {
        try {
            const payloadJson = JSON.stringify(payload);
            const payloadBuffer = Buffer.from(payloadJson, 'utf8');
            const totalLength = 11 + payloadBuffer.length; // Updated header size

            // Check against 1MB limit instead of 255 bytes
            if (totalLength > 1048576) {
                throw new Error('Message too large (exceeds 1MB limit)');
            }

            const header = Buffer.alloc(11); // Updated header size
            header.writeUInt8(type, 0);
            header.writeUInt32BE(totalLength, 1);        // 4-byte length
            header.writeUInt8(this.protocolVersion, 5);  // Offset adjusted
            header.writeUInt8(0, 6);                     // flags, offset adjusted
            header.writeUInt32BE(this.sequenceCounter++, 7); // Offset adjusted

            const message = Buffer.concat([header, payloadBuffer]);
            session.socket.write(message);

            console.log(`Sent message type ${type} to ${session.connectionId} (${totalLength} bytes)`);

        } catch (error) {
            console.error(`Error sending message:`, error);
            this.sendError(session, ErrorCode.PROTOCOL_ERROR, error.message);
        }
    }

    sendError(session, errorCode, errorMessage) {
        try {
            const errorPayload = {
                error_code: errorCode,
                error_message: errorMessage,
                details: {
                    timestamp: Date.now(),
                    connection_id: session.connectionId
                }
            };

            this.sendMessage(session, MessageType.ERROR, errorPayload);

        } catch (error) {
            console.error(`Error sending error message:`, error);
            // Last resort - close connection
            session.socket.end();
        }
    }


    // Cleanup inactive sessions
    cleanupInactiveSessions() {
        const now = Date.now();
        const timeoutMs = 300000; // 5 minutes

        for (const [connectionId, session] of this.clientSessions) {
            if (now - session.lastActivity > timeoutMs) {
                console.log(`Cleaning up inactive session: ${connectionId}`);
                session.socket.end();
                this.clientSessions.delete(connectionId);
            }
        }
    }

    getActiveSessionCount() {
        return this.clientSessions.size;
    }

    getSessionInfo(connectionId) {
        const session = this.clientSessions.get(connectionId);
        return session ? {
            connectionId: session.connectionId,
            clientId: session.clientId,
            state: session.state,
            lastActivity: session.lastActivity
        } : null;
    }
}

module.exports = ControlPlaneServer;