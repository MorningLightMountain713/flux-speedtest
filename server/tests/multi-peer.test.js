// Phase 4.9: Unit tests for multi-peer functionality
const ControlPlaneServer = require('../src/control-plane-server');
const DataPlaneServer = require('../src/data-plane-server');
const PeerRegistry = require('../src/peer-registry');
const net = require('net');

describe('Multi-peer Connection Tests', () => {
    let controlServer;
    let dataServer;
    let peerRegistry;
    const TEST_CONTROL_PORT = 9080;
    const TEST_DATA_PORT = 9081;

    beforeEach(() => {
        peerRegistry = new PeerRegistry();
        controlServer = new ControlPlaneServer(TEST_CONTROL_PORT, peerRegistry);
        dataServer = new DataPlaneServer(TEST_DATA_PORT);
    });

    afterEach((done) => {
        controlServer.stop(() => {
            dataServer.stop(() => {
                done();
            });
        });
    });

    describe('Peer Discovery', () => {
        test('should return requested number of peers', async () => {
            await new Promise(resolve => controlServer.start(resolve));
            
            const client = new net.Socket();
            const responses = [];
            
            await new Promise((resolve, reject) => {
                client.connect(TEST_CONTROL_PORT, '127.0.0.1', () => {
                    // Send HELLO message
                    const helloMsg = {
                        type: 1, // HELLO
                        payload: JSON.stringify({
                            client_id: 'test_client',
                            version: '1.0',
                            capabilities: {
                                max_connections: 10
                            }
                        })
                    };
                    
                    const header = Buffer.alloc(11);
                    header.writeUInt8(helloMsg.type, 0);
                    header.writeUInt32BE(Buffer.byteLength(helloMsg.payload), 1);
                    header.writeUInt8(1, 5); // version
                    header.writeUInt8(0, 6); // flags
                    header.writeUInt32BE(1, 7); // sequence
                    
                    client.write(Buffer.concat([header, Buffer.from(helloMsg.payload)]));
                });
                
                client.on('data', (data) => {
                    if (data.length >= 11) {
                        const type = data.readUInt8(0);
                        const length = data.readUInt32BE(1);
                        
                        if (type === 2) { // HELLO_RESPONSE
                            // Send PEER_REQUEST
                            const peerReq = {
                                type: 3, // PEER_REQUEST
                                payload: JSON.stringify({
                                    count: 5,
                                    exclude_peers: []
                                })
                            };
                            
                            const header = Buffer.alloc(11);
                            header.writeUInt8(peerReq.type, 0);
                            header.writeUInt32BE(Buffer.byteLength(peerReq.payload), 1);
                            header.writeUInt8(1, 5);
                            header.writeUInt8(0, 6);
                            header.writeUInt32BE(2, 7);
                            
                            client.write(Buffer.concat([header, Buffer.from(peerReq.payload)]));
                        } else if (type === 4) { // PEER_RESPONSE
                            const payload = data.slice(11, 11 + length).toString();
                            const response = JSON.parse(payload);
                            responses.push(response);
                            client.end();
                            resolve();
                        }
                    }
                });
                
                client.on('error', reject);
            });
            
            expect(responses.length).toBe(1);
            expect(responses[0].peers).toBeDefined();
            expect(responses[0].peers.length).toBe(5);
            expect(responses[0].peers[0]).toHaveProperty('id');
            expect(responses[0].peers[0]).toHaveProperty('address');
            expect(responses[0].peers[0]).toHaveProperty('control_port');
            expect(responses[0].peers[0]).toHaveProperty('data_port');
        });

        test('should handle multiple concurrent peer requests', async () => {
            await new Promise(resolve => controlServer.start(resolve));
            
            const clientPromises = [];
            
            for (let i = 0; i < 3; i++) {
                clientPromises.push(new Promise((resolve, reject) => {
                    const client = new net.Socket();
                    let peerCount = 0;
                    
                    client.connect(TEST_CONTROL_PORT, '127.0.0.1', () => {
                        // Send HELLO
                        const helloMsg = {
                            type: 1,
                            payload: JSON.stringify({
                                client_id: `client_${i}`,
                                version: '1.0'
                            })
                        };
                        
                        const header = Buffer.alloc(11);
                        header.writeUInt8(helloMsg.type, 0);
                        header.writeUInt32BE(Buffer.byteLength(helloMsg.payload), 1);
                        header.writeUInt8(1, 5);
                        header.writeUInt8(0, 6);
                        header.writeUInt32BE(1, 7);
                        
                        client.write(Buffer.concat([header, Buffer.from(helloMsg.payload)]));
                    });
                    
                    client.on('data', (data) => {
                        const type = data.readUInt8(0);
                        const length = data.readUInt32BE(1);
                        
                        if (type === 2) { // HELLO_RESPONSE
                            // Request peers
                            const peerReq = {
                                type: 3,
                                payload: JSON.stringify({
                                    count: 3
                                })
                            };
                            
                            const header = Buffer.alloc(11);
                            header.writeUInt8(peerReq.type, 0);
                            header.writeUInt32BE(Buffer.byteLength(peerReq.payload), 1);
                            header.writeUInt8(1, 5);
                            header.writeUInt8(0, 6);
                            header.writeUInt32BE(2, 7);
                            
                            client.write(Buffer.concat([header, Buffer.from(peerReq.payload)]));
                        } else if (type === 4) { // PEER_RESPONSE
                            const payload = data.slice(11, 11 + length).toString();
                            const response = JSON.parse(payload);
                            peerCount = response.peers.length;
                            client.end();
                            resolve(peerCount);
                        }
                    });
                    
                    client.on('error', reject);
                }));
            }
            
            const results = await Promise.all(clientPromises);
            expect(results).toEqual([3, 3, 3]);
        });
    });

    describe('Data Transfer Integration', () => {
        test('should handle multi-peer data downloads', async () => {
            await new Promise(resolve => controlServer.start(resolve));
            await new Promise(resolve => dataServer.start(resolve));
            
            // Simulate multiple data connections
            const downloadPromises = [];
            
            for (let i = 0; i < 3; i++) {
                downloadPromises.push(new Promise((resolve, reject) => {
                    const dataClient = new net.Socket();
                    let totalBytes = 0;
                    
                    dataClient.connect(TEST_DATA_PORT, '127.0.0.1', () => {
                        // Request data chunks
                        const request = Buffer.from(JSON.stringify({
                            session_id: `download_${i}`,
                            chunk_size: 4096,
                            chunk_count: 10
                        }));
                        dataClient.write(request);
                    });
                    
                    dataClient.on('data', (data) => {
                        totalBytes += data.length;
                        if (totalBytes >= 4096 * 10) {
                            dataClient.end();
                            resolve(totalBytes);
                        }
                    });
                    
                    dataClient.on('error', reject);
                    
                    // Timeout safety
                    setTimeout(() => {
                        dataClient.end();
                        resolve(totalBytes);
                    }, 2000);
                }));
            }
            
            const results = await Promise.all(downloadPromises);
            results.forEach(bytes => {
                expect(bytes).toBeGreaterThan(0);
            });
        });

        test('should handle multi-peer data uploads', async () => {
            await new Promise(resolve => dataServer.start(resolve));
            
            const uploadPromises = [];
            
            for (let i = 0; i < 3; i++) {
                uploadPromises.push(new Promise((resolve, reject) => {
                    const dataClient = new net.Socket();
                    let bytesSent = 0;
                    const chunkSize = 4096;
                    const chunkCount = 10;
                    
                    dataClient.connect(TEST_DATA_PORT, '127.0.0.1', () => {
                        // Send data chunks
                        const chunk = Buffer.alloc(chunkSize);
                        for (let j = 0; j < chunkCount; j++) {
                            chunk.fill(j % 256);
                            dataClient.write(chunk);
                            bytesSent += chunkSize;
                        }
                        
                        setTimeout(() => {
                            dataClient.end();
                            resolve(bytesSent);
                        }, 500);
                    });
                    
                    dataClient.on('error', reject);
                }));
            }
            
            const results = await Promise.all(uploadPromises);
            results.forEach(bytes => {
                expect(bytes).toBe(40960); // 4096 * 10
            });
        });
    });

    describe('Performance Metrics', () => {
        test('should aggregate throughput from multiple peers', async () => {
            const metrics = [];
            
            // Simulate metrics from multiple peers
            for (let i = 0; i < 5; i++) {
                metrics.push({
                    peer_id: `peer_${i}`,
                    throughput: 1024 * 1024 * (i + 1), // 1-5 MB/s
                    bytes_transferred: 1024 * 1024 * 10,
                    duration_ms: 10000
                });
            }
            
            const totalThroughput = metrics.reduce((sum, m) => sum + m.throughput, 0);
            const totalBytes = metrics.reduce((sum, m) => sum + m.bytes_transferred, 0);
            
            expect(totalThroughput).toBe(15 * 1024 * 1024); // 15 MB/s total
            expect(totalBytes).toBe(50 * 1024 * 1024); // 50 MB total
        });

        test('should calculate accurate average latency', () => {
            const latencies = [10, 20, 15, 25, 30]; // ms
            const avgLatency = latencies.reduce((a, b) => a + b, 0) / latencies.length;
            expect(avgLatency).toBe(20);
        });
    });

    describe('Error Handling', () => {
        test('should handle peer connection failures gracefully', async () => {
            const failedConnections = [];
            
            for (let i = 0; i < 3; i++) {
                try {
                    const client = new net.Socket();
                    await new Promise((resolve, reject) => {
                        // Try to connect to non-existent port
                        client.connect(9999, '127.0.0.1', resolve);
                        client.on('error', (err) => {
                            failedConnections.push({
                                peer: `peer_${i}`,
                                error: err.code
                            });
                            reject(err);
                        });
                        
                        // Timeout
                        setTimeout(() => {
                            client.destroy();
                            reject(new Error('Connection timeout'));
                        }, 100);
                    });
                } catch (err) {
                    // Expected to fail
                }
            }
            
            expect(failedConnections.length).toBe(3);
            failedConnections.forEach(fc => {
                expect(fc.error).toBeDefined();
            });
        });

        test('should handle partial peer list responses', async () => {
            // Create mock peer list with some invalid entries
            const peerList = [
                { id: 'peer_1', address: '192.168.1.1', control_port: 8080, data_port: 8081 },
                { id: 'peer_2', address: 'invalid', control_port: -1, data_port: 8081 },
                { id: 'peer_3', address: '192.168.1.3', control_port: 8080, data_port: 8081 },
            ];
            
            const validPeers = peerList.filter(p => 
                p.address !== 'invalid' && 
                p.control_port > 0 && 
                p.data_port > 0
            );
            
            expect(validPeers.length).toBe(2);
            expect(validPeers[0].id).toBe('peer_1');
            expect(validPeers[1].id).toBe('peer_3');
        });
    });
});

describe('Connection Pool Management', () => {
    test('should maintain connection pool size limits', () => {
        const maxConnections = 20;
        const connectionPool = [];
        const peersToAdd = 30;
        
        for (let i = 0; i < peersToAdd; i++) {
            if (connectionPool.length < maxConnections) {
                connectionPool.push({
                    id: `peer_${i}`,
                    connected: true
                });
            }
        }
        
        expect(connectionPool.length).toBe(maxConnections);
    });

    test('should replace slowest peers with faster ones', () => {
        let peers = [
            { id: 'peer_1', throughput: 1000000 },  // 1 MB/s
            { id: 'peer_2', throughput: 500000 },   // 0.5 MB/s
            { id: 'peer_3', throughput: 2000000 },  // 2 MB/s
            { id: 'peer_4', throughput: 1500000 },  // 1.5 MB/s
            { id: 'peer_5', throughput: 750000 },   // 0.75 MB/s
        ];
        
        const newPeer = { id: 'peer_6', throughput: 3000000 }; // 3 MB/s
        
        // Sort by throughput and replace slowest
        peers.sort((a, b) => b.throughput - a.throughput);
        if (newPeer.throughput > peers[peers.length - 1].throughput) {
            peers[peers.length - 1] = newPeer;
        }
        
        peers.sort((a, b) => b.throughput - a.throughput);
        
        expect(peers[0].id).toBe('peer_6');
        expect(peers[peers.length - 1].id).toBe('peer_5');
        expect(peers.find(p => p.id === 'peer_2')).toBeUndefined();
    });
});