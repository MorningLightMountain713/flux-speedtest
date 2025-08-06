const EventEmitter = require('events');

class ThroughputMonitor extends EventEmitter {
    constructor(config = {}) {
        super();
        this.config = {
            historySize: config.historySize || 1000,
            aggregationIntervalMs: config.aggregationIntervalMs || 1000,
            alertThresholds: {
                lowThroughput: config.lowThroughputThreshold || 100000, // 100 KB/s
                highLatency: config.highLatencyThreshold || 1000, // 1000ms
                highPacketLoss: config.highPacketLossThreshold || 0.05 // 5%
            },
            ...config
        };

        this.clientMetrics = new Map(); // clientId -> ClientMetrics
        this.globalHistory = [];
        this.aggregationTimer = null;
        this.startTime = Date.now();

        this.startAggregation();
    }

    // Update metrics for a specific client
    updateMetrics(clientId, metrics) {
        if (!clientId || !metrics) {
            console.warn('Invalid client ID or metrics provided');
            return;
        }

        const timestamp = Date.now();
        
        // Get or create client metrics
        if (!this.clientMetrics.has(clientId)) {
            this.clientMetrics.set(clientId, {
                clientId,
                history: [],
                currentMetrics: null,
                totalBytesTransferred: 0,
                totalChunksTransferred: 0,
                sessionStartTime: timestamp,
                lastUpdateTime: timestamp,
                alerts: []
            });
        }

        const clientData = this.clientMetrics.get(clientId);
        
        // Validate metrics
        const validatedMetrics = this.validateAndNormalizeMetrics(metrics, timestamp);
        if (!validatedMetrics) {
            console.warn(`Invalid metrics from client ${clientId}:`, metrics);
            return;
        }

        // Update client data
        clientData.currentMetrics = validatedMetrics;
        clientData.lastUpdateTime = timestamp;
        clientData.totalBytesTransferred += validatedMetrics.bytes_transferred || 0;
        clientData.totalChunksTransferred += validatedMetrics.chunks_transferred || 0;

        // Add to history
        clientData.history.push(validatedMetrics);
        if (clientData.history.length > this.config.historySize) {
            clientData.history.shift();
        }

        // Check for alerts
        this.checkAlerts(clientId, validatedMetrics);

        // Emit update event
        this.emit('metricsUpdated', clientId, validatedMetrics);

        console.log(`Upload metrics for ${clientId}: ${(validatedMetrics.throughput / 1000000).toFixed(2)} Mbps upload speed, ${validatedMetrics.bytes_transferred} bytes total`);
    }

    // Get current metrics for a client
    getClientMetrics(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        return clientData ? {
            clientId: clientData.clientId,
            currentMetrics: clientData.currentMetrics,
            totalBytesTransferred: clientData.totalBytesTransferred,
            totalChunksTransferred: clientData.totalChunksTransferred,
            sessionDuration: Date.now() - clientData.sessionStartTime,
            averageThroughput: this.calculateAverageThroughput(clientData.history),
            isActive: this.isClientActive(clientId)
        } : null;
    }

    // Get aggregated metrics for all clients
    getAggregatedMetrics() {
        const activeClients = Array.from(this.clientMetrics.values())
            .filter(client => this.isClientActive(client.clientId));

        if (activeClients.length === 0) {
            return {
                totalThroughput: 0,
                averageLatency: 0,
                totalPacketLoss: 0,
                activeClientCount: 0,
                totalBytesTransferred: 0,
                timestamp: Date.now()
            };
        }

        const totalThroughput = activeClients.reduce((sum, client) => 
            sum + (client.currentMetrics?.throughput || 0), 0);
        
        const averageLatency = activeClients.reduce((sum, client) => 
            sum + (client.currentMetrics?.latency || 0), 0) / activeClients.length;
        
        const averagePacketLoss = activeClients.reduce((sum, client) => 
            sum + (client.currentMetrics?.packet_loss_rate || 0), 0) / activeClients.length;
        
        const totalBytesTransferred = activeClients.reduce((sum, client) => 
            sum + client.totalBytesTransferred, 0);

        return {
            totalThroughput,
            averageLatency,
            totalPacketLoss: averagePacketLoss,
            activeClientCount: activeClients.length,
            totalBytesTransferred,
            sessionDuration: Date.now() - this.startTime,
            timestamp: Date.now()
        };
    }

    // Get global performance history
    getGlobalHistory() {
        return [...this.globalHistory];
    }

    // Get client history
    getClientHistory(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        return clientData ? [...clientData.history] : [];
    }

    // Get performance statistics
    getPerformanceStats(clientId = null) {
        if (clientId) {
            return this.getClientStats(clientId);
        } else {
            return this.getGlobalStats();
        }
    }

    // Remove client metrics
    removeClient(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        if (clientData) {
            this.clientMetrics.delete(clientId);
            this.emit('clientRemoved', clientId);
            console.log(`Removed metrics for client: ${clientId}`);
            return true;
        }
        return false;
    }

    // Get active client list
    getActiveClients() {
        return Array.from(this.clientMetrics.keys())
            .filter(clientId => this.isClientActive(clientId));
    }

    // Get client alerts
    getClientAlerts(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        return clientData ? [...clientData.alerts] : [];
    }

    // Clear client alerts
    clearClientAlerts(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        if (clientData) {
            clientData.alerts = [];
            return true;
        }
        return false;
    }

    // Private methods

    validateAndNormalizeMetrics(metrics, timestamp) {
        try {
            return {
                throughput: Math.max(0, Number(metrics.throughput) || 0), // bits per second
                upload_speed: Math.max(0, Number(metrics.upload_speed) || Number(metrics.throughput) / 8 || 0), // bytes per second
                latency: Math.max(0, Number(metrics.latency) || 0),
                packet_loss_rate: Math.max(0, Math.min(1, Number(metrics.packet_loss_rate) || 0)),
                success_rate: Math.max(0, Math.min(1, Number(metrics.success_rate) || 1)),
                bytes_transferred: Math.max(0, Number(metrics.bytes_transferred) || 0),
                chunks_transferred: Math.max(0, Number(metrics.chunks_transferred) || 0),
                duration: Math.max(0, Number(metrics.duration) || 0),
                instantThroughput: Math.max(0, Number(metrics.instantThroughput) || 0),
                timestamp: timestamp
            };
        } catch (error) {
            console.error('Error validating metrics:', error);
            return null;
        }
    }

    checkAlerts(clientId, metrics) {
        const clientData = this.clientMetrics.get(clientId);
        const alerts = [];

        // Low upload speed alert
        if (metrics.upload_speed < this.config.alertThresholds.lowThroughput / 8) {
            alerts.push({
                type: 'low_upload_speed',
                message: `Low upload speed: ${(metrics.upload_speed * 8 / 1000000).toFixed(2)} Mbps`,
                timestamp: metrics.timestamp,
                severity: 'warning'
            });
        }

        // High latency alert
        if (metrics.latency > this.config.alertThresholds.highLatency) {
            alerts.push({
                type: 'high_latency',
                message: `High latency: ${metrics.latency}ms`,
                timestamp: metrics.timestamp,
                severity: 'warning'
            });
        }

        // High packet loss alert
        if (metrics.packet_loss_rate > this.config.alertThresholds.highPacketLoss) {
            alerts.push({
                type: 'high_packet_loss',
                message: `High packet loss: ${(metrics.packet_loss_rate * 100).toFixed(2)}%`,
                timestamp: metrics.timestamp,
                severity: 'critical'
            });
        }

        // Add alerts to client data
        if (alerts.length > 0) {
            clientData.alerts.push(...alerts);
            
            // Limit alert history
            if (clientData.alerts.length > 100) {
                clientData.alerts = clientData.alerts.slice(-100);
            }

            // Emit alert events
            alerts.forEach(alert => {
                this.emit('alert', clientId, alert);
            });
        }
    }

    isClientActive(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        if (!clientData) return false;

        const now = Date.now();
        const inactiveThreshold = 60000; // 1 minute
        return (now - clientData.lastUpdateTime) < inactiveThreshold;
    }

    calculateAverageThroughput(history) {
        if (history.length === 0) return 0;
        
        const totalThroughput = history.reduce((sum, metrics) => sum + metrics.throughput, 0);
        return totalThroughput / history.length;
    }

    getClientStats(clientId) {
        const clientData = this.clientMetrics.get(clientId);
        if (!clientData || clientData.history.length === 0) {
            return null;
        }

        const history = clientData.history;
        const throughputs = history.map(m => m.throughput);
        const latencies = history.map(m => m.latency).filter(l => l > 0);

        return {
            clientId,
            sampleCount: history.length,
            avgThroughput: throughputs.reduce((a, b) => a + b, 0) / throughputs.length,
            maxThroughput: Math.max(...throughputs),
            minThroughput: Math.min(...throughputs.filter(t => t > 0)),
            avgLatency: latencies.length > 0 ? latencies.reduce((a, b) => a + b, 0) / latencies.length : 0,
            totalBytesTransferred: clientData.totalBytesTransferred,
            sessionDuration: Date.now() - clientData.sessionStartTime,
            alertCount: clientData.alerts.length
        };
    }

    getGlobalStats() {
        const allClients = Array.from(this.clientMetrics.values());
        if (allClients.length === 0) {
            return { clientCount: 0, totalThroughput: 0, totalBytesTransferred: 0 };
        }

        const activeClients = allClients.filter(client => this.isClientActive(client.clientId));
        const totalThroughput = activeClients.reduce((sum, client) => 
            sum + (client.currentMetrics?.throughput || 0), 0);
        const totalBytesTransferred = allClients.reduce((sum, client) => 
            sum + client.totalBytesTransferred, 0);

        return {
            totalClientCount: allClients.length,
            activeClientCount: activeClients.length,
            totalThroughput,
            averageThroughputPerClient: activeClients.length > 0 ? totalThroughput / activeClients.length : 0,
            totalBytesTransferred,
            totalAlerts: allClients.reduce((sum, client) => sum + client.alerts.length, 0),
            sessionDuration: Date.now() - this.startTime
        };
    }

    startAggregation() {
        this.aggregationTimer = setInterval(() => {
            const aggregated = this.getAggregatedMetrics();
            
            // Add to global history
            this.globalHistory.push(aggregated);
            if (this.globalHistory.length > this.config.historySize) {
                this.globalHistory.shift();
            }

            // Emit aggregated metrics
            this.emit('aggregatedMetrics', aggregated);

            // Clean up inactive clients
            this.cleanupInactiveClients();

        }, this.config.aggregationIntervalMs);
    }

    cleanupInactiveClients() {
        const now = Date.now();
        const cleanupThreshold = 300000; // 5 minutes

        for (const [clientId, clientData] of this.clientMetrics) {
            if (now - clientData.lastUpdateTime > cleanupThreshold) {
                this.removeClient(clientId);
            }
        }
    }

    stop() {
        if (this.aggregationTimer) {
            clearInterval(this.aggregationTimer);
            this.aggregationTimer = null;
        }
        console.log('ThroughputMonitor stopped');
    }
}

module.exports = ThroughputMonitor;