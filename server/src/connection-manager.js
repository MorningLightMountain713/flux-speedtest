const net = require('net');
const EventEmitter = require('events');
const ControlPlaneServer = require('./control-plane-server');
const DataPlaneServer = require('./data-plane-server');
const ThroughputMonitor = require('./throughput-monitor');

class ConnectionManager extends EventEmitter {
    constructor(config = {}) {
        super();
        this.config = {
            controlPort: config.controlPort || 8080,
            dataPort: config.dataPort || 8081,
            host: config.host || '0.0.0.0',
            maxConnections: config.maxConnections || 1000,
            ...config
        };
        
        this.controlServer = null;
        this.dataServer = null;
        this.connections = new Map();
        this.connectionCount = 0;
        this.startTime = Date.now();
        
        // Initialize components
        this.throughputMonitor = new ThroughputMonitor();
        this.controlPlaneServer = new ControlPlaneServer(null, this.throughputMonitor);
        this.dataPlaneServer = new DataPlaneServer();
        
        // Connect control and data planes
        this.setupPlaneCoordination();
        
    }

    async start() {
        try {
            // Start control plane server
            this.controlServer = net.createServer({
                allowHalfOpen: false,
                pauseOnConnect: false
            });
            
            this.controlServer.on('connection', (socket) => {
                this.handleControlConnection(socket);
            });
            
            await this.startServer(this.controlServer, this.config.controlPort);
            console.log(`Control plane server listening on port ${this.config.controlPort}`);
            
            // Start data plane server
            this.dataServer = net.createServer({
                allowHalfOpen: false,
                pauseOnConnect: false
            });
            
            this.dataServer.on('connection', (socket) => {
                this.handleDataConnection(socket);
            });
            
            await this.startServer(this.dataServer, this.config.dataPort);
            console.log(`Data plane server listening on port ${this.config.dataPort}`);
            
            this.emit('started');
        } catch (error) {
            console.error('Failed to start servers:', error);
            await this.stop();
            throw error;
        }
    }

    startServer(server, port) {
        return new Promise((resolve, reject) => {
            server.on('error', reject);
            server.listen(port, this.config.host, () => {
                server.removeListener('error', reject);
                resolve();
            });
        });
    }

    handleControlConnection(socket) {
        if (this.connectionCount >= this.config.maxConnections) {
            console.warn('Max connections reached, rejecting new connection');
            socket.end();
            return;
        }

        const connectionId = this.generateConnectionId();
        const connection = {
            id: connectionId,
            type: 'control',
            socket,
            createdAt: Date.now(),
            state: 'connected'
        };

        this.connections.set(connectionId, connection);
        this.connectionCount++;

        // Configure socket
        socket.setNoDelay(true);
        socket.setKeepAlive(true, 60000);
        socket.setTimeout(30000);

        console.log(`Control connection established: ${connectionId}`);
        
        // Delegate to control plane server immediately
        this.controlPlaneServer.handleConnection(socket, connectionId);

        socket.on('error', (error) => {
            console.error(`Control connection error ${connectionId}:`, error.message);
        });

        socket.on('close', () => {
            this.handleConnectionClose(connection);
        });

        socket.on('timeout', () => {
            console.warn(`Control connection timeout ${connectionId}`);
            socket.destroy();
        });
    }

    handleDataConnection(socket) {
        if (this.connectionCount >= this.config.maxConnections) {
            console.warn('Max connections reached, rejecting new data connection');
            socket.end();
            return;
        }

        const connectionId = this.generateConnectionId();
        const connection = {
            id: connectionId,
            type: 'data',
            socket,
            createdAt: Date.now(),
            state: 'connected'
        };

        this.connections.set(connectionId, connection);
        this.connectionCount++;

        // Configure socket for high throughput
        socket.setNoDelay(true);
        socket.setKeepAlive(true, 60000);
        socket.setTimeout(60000);

        console.log(`Data connection established: ${connectionId}`);
        
        // Delegate to data plane server
        this.dataPlaneServer.handleConnection(socket, connectionId);

        socket.on('data', (data) => {
            // Data handling is now managed by DataPlaneServer
        });

        socket.on('error', (error) => {
            console.error(`Data connection error ${connectionId}:`, error.message);
        });

        socket.on('close', () => {
            this.handleConnectionClose(connection);
        });

        socket.on('timeout', () => {
            console.warn(`Data connection timeout ${connectionId}`);
            socket.destroy();
        });
    }

    setupPlaneCoordination() {
        // Listen for upload requests from control plane
        this.controlPlaneServer.on('uploadRequest', (requestData) => {
            console.log(`Coordinating upload test: ${requestData.sessionId}`);
            
            // Start the upload transfer in data plane - always upload type for new architecture
            const success = this.dataPlaneServer.startChunkTransfer(
                requestData.sessionId,
                requestData.clientId,
                requestData.chunkSize,
                requestData.chunkCount,
                'upload' // Always upload in client-centric architecture
            );
            
            if (!success) {
                console.error(`Failed to start upload transfer for session: ${requestData.sessionId}`);
            }
        });

        // Listen for download requests from control plane
        this.controlPlaneServer.on('downloadRequest', (requestData) => {
            console.log(`Coordinating download test: ${requestData.sessionId}`);
            
            // Start the download transfer in data plane - server sends data to client
            const success = this.dataPlaneServer.startChunkTransfer(
                requestData.sessionId,
                requestData.clientId,
                requestData.chunkSize,
                requestData.chunkCount,
                'download', // Download type - server sends to client
                requestData.testDuration || 10 // Test duration in seconds
            );
            
            if (!success) {
                console.error(`Failed to start download transfer for session: ${requestData.sessionId}`);
            }
        });

        // Listen for transfer completion from data plane
        this.dataPlaneServer.on('transferComplete', (completionData) => {
            console.log(`Transfer completed: ${completionData.sessionId}`);
            
            // Update throughput monitor with final metrics
            if (completionData.metrics && this.throughputMonitor) {
                this.throughputMonitor.updateMetrics(completionData.sessionId, completionData.metrics);
            }
        });

        // Listen for metrics updates from data plane
        this.dataPlaneServer.on('metricsUpdate', (metrics) => {
            if (this.throughputMonitor) {
                this.throughputMonitor.updateMetrics(metrics.connectionId, {
                    throughput: metrics.throughput,
                    bytes_transferred: metrics.bytesTransferred,
                    chunks_transferred: metrics.chunksTransferred,
                    duration: metrics.duration,
                    timestamp: metrics.timestamp
                });
            }
        });
    }

    handleConnectionClose(connection) {
        console.log(`Connection closed: ${connection.id} (${connection.type})`);
        
        this.connections.delete(connection.id);
        this.connectionCount--;
        
        this.emit('connectionClosed', connection);
    }

    generateConnectionId() {
        return `conn_${Date.now()}_${Math.random().toString(36).substr(2, 9)}`;
    }

    async stop() {
        console.log('Stopping connection manager...');
        
        // Close all active connections
        for (const [id, connection] of this.connections) {
            try {
                connection.socket.destroy();
            } catch (error) {
                console.error(`Error closing connection ${id}:`, error.message);
            }
        }
        
        // Stop servers
        const stopPromises = [];
        
        if (this.controlServer) {
            stopPromises.push(this.stopServer(this.controlServer));
        }
        
        if (this.dataServer) {
            stopPromises.push(this.stopServer(this.dataServer));
        }
        
        await Promise.all(stopPromises);
        
        this.connections.clear();
        this.connectionCount = 0;
        
        // Stop components
        if (this.throughputMonitor) {
            this.throughputMonitor.stop();
        }
        
        console.log('Connection manager stopped');
        this.emit('stopped');
    }

    stopServer(server) {
        return new Promise((resolve) => {
            server.close(() => {
                resolve();
            });
        });
    }

    getConnectionCount() {
        return this.connectionCount;
    }

    getConnections() {
        return Array.from(this.connections.values());
    }

    // Get system status
    getStatus() {
        return {
            connectionCount: this.connectionCount,
            activeClientCount: this.controlPlaneServer ? this.controlPlaneServer.getActiveSessionCount() : 0,
            throughputStats: this.throughputMonitor ? this.throughputMonitor.getGlobalStats() : null,
            uptime: Date.now() - this.startTime
        };
    }

    // Get detailed statistics
    getDetailedStats() {
        const status = this.getStatus();
        return {
            ...status,
            globalMetrics: this.throughputMonitor ? this.throughputMonitor.getAggregatedMetrics() : null,
            activeClients: this.throughputMonitor ? this.throughputMonitor.getActiveClients() : []
        };
    }
}

// Main entry point
if (require.main === module) {
    const config = {
        controlPort: parseInt(process.env.CONTROL_PORT) || 8080,
        dataPort: parseInt(process.env.DATA_PORT) || 8081,
        maxConnections: parseInt(process.env.MAX_CONNECTIONS) || 1000
    };
    const manager = new ConnectionManager(config);
    
    // Graceful shutdown handling
    process.on('SIGINT', async () => {
        console.log('\nReceived SIGINT, shutting down gracefully...');
        await manager.stop();
        process.exit(0);
    });
    
    process.on('SIGTERM', async () => {
        console.log('\nReceived SIGTERM, shutting down gracefully...');
        await manager.stop();
        process.exit(0);
    });
    
    // Start the server
    manager.start().catch((error) => {
        console.error('Failed to start server:', error);
        process.exit(1);
    });
}

module.exports = ConnectionManager;