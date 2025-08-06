const ConnectionManager = require('../../server/src/connection-manager');

describe('Simple Integration Tests', () => {
    let connectionManager;

    beforeAll(async () => {
        connectionManager = new ConnectionManager({
            controlPort: 9095,
            dataPort: 9096
        });
        
        // Start the connection manager
        await connectionManager.start();
    });

    afterAll(async () => {
        if (connectionManager) {
            await connectionManager.stop();
        }
    });

    test('should initialize connection manager', () => {
        expect(connectionManager).toBeDefined();
        expect(connectionManager.config.controlPort).toBe(9095);
        expect(connectionManager.config.dataPort).toBe(9096);
    });

    test('should have control plane server', () => {
        expect(connectionManager.controlPlaneServer).toBeDefined();
        expect(typeof connectionManager.controlPlaneServer.handleConnection).toBe('function');
    });

    test('should have data plane server', () => {
        expect(connectionManager.dataPlaneServer).toBeDefined();
        expect(typeof connectionManager.dataPlaneServer.handleConnection).toBe('function');
    });

    test('should have active servers after start', () => {
        expect(connectionManager.controlServer).toBeDefined();
        expect(connectionManager.dataServer).toBeDefined();
        expect(connectionManager.controlServer.listening).toBe(true);
        expect(connectionManager.dataServer.listening).toBe(true);
    });

    test('should provide server status', () => {
        const status = connectionManager.getStatus();
        expect(status).toBeDefined();
        expect(status.uptime).toBeDefined();
        expect(typeof status.connectionCount).toBe('number');
        expect(typeof status.activeClientCount).toBe('number');
        expect(status.uptime).toBeGreaterThan(0);
    });

    test('should provide detailed statistics', () => {
        const stats = connectionManager.getDetailedStats();
        expect(stats).toBeDefined();
        expect(stats.connectionCount).toBeDefined();
        expect(stats.activeClientCount).toBeDefined();
        expect(stats.uptime).toBeDefined();
        expect(stats.globalMetrics).toBeDefined();
        expect(stats.activeClients).toBeDefined();
    });

    test('should track connections', () => {
        const connectionCount = connectionManager.getConnectionCount();
        expect(typeof connectionCount).toBe('number');
        expect(connectionCount).toBeGreaterThanOrEqual(0);
        
        const connections = connectionManager.getConnections();
        expect(Array.isArray(connections)).toBe(true);
    });

    test('should have configuration available', () => {
        expect(connectionManager.config).toBeDefined();
        expect(connectionManager.config.controlPort).toBe(9095);
        expect(connectionManager.config.dataPort).toBe(9096);
        expect(connectionManager.config.host).toBeDefined();
        expect(connectionManager.config.maxConnections).toBeDefined();
    });
});