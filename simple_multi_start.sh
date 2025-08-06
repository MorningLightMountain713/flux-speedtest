#!/bin/bash

# Simple multi-server startup for testing
# Starts multiple instances of the existing server on different terminals

echo "Multi-Peer Speedtest - Simple Server Startup"
echo "============================================="
echo ""
echo "This script will help you start multiple server instances manually."
echo "You'll need to run each command in a separate terminal window."
echo ""

# Create logs directory
mkdir -p logs

echo "Commands to run in separate terminal windows:"
echo ""

echo "Terminal 1 (Primary Server - 8080/8081):"
echo "cd server && npm start"
echo ""

echo "Terminal 2 (Secondary Server - 8082/8083):" 
echo "cd server && CONTROL_PORT=8082 DATA_PORT=8083 node src/connection-manager.js"
echo ""

echo "Terminal 3 (Tertiary Server - 8084/8085):"
echo "cd server && CONTROL_PORT=8084 DATA_PORT=8085 node src/connection-manager.js" 
echo ""

echo "Terminal 4 (Quaternary Server - 8086/8087):"
echo "cd server && CONTROL_PORT=8086 DATA_PORT=8087 node src/connection-manager.js"
echo ""

echo "Terminal 5 (Quinary Server - 8088/8089):"
echo "cd server && CONTROL_PORT=8088 DATA_PORT=8089 node src/connection-manager.js"
echo ""

echo "After starting the servers, run the multi-peer test:"
echo "./multi_peer_simple -p 3 -t 10"
echo ""

echo "Or for a quick bidirectional test:"
echo "./multi_peer_simple -b -p 3 -t 5"
echo ""

# Let's start just the first server automatically for testing
echo "Starting primary server (8080/8081) in background for initial testing..."
cd server && npm start > ../logs/primary_server.log 2>&1 &
SERVER_PID=$!
echo "Primary server started with PID: $SERVER_PID"
echo "Log file: logs/primary_server.log"
echo ""

echo "You can now test with single server: ./multi_peer_simple -p 1 -t 5"
echo "To stop the primary server: kill $SERVER_PID"
echo "To start additional servers, use the terminal commands shown above."