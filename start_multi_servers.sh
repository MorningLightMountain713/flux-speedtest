#!/bin/bash

# Multi-peer speedtest server startup script
# This script starts multiple server instances on different port pairs

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SERVER_DIR="$SCRIPT_DIR/server"
LOG_DIR="$SCRIPT_DIR/logs"

# Create logs directory if it doesn't exist
mkdir -p "$LOG_DIR"

# Function to start a server instance
start_server() {
    local control_port=$1
    local data_port=$2
    local instance_name="server_${control_port}_${data_port}"
    local log_file="$LOG_DIR/${instance_name}.log"
    
    echo "Starting server instance on ports $control_port/$data_port..."
    
    cd "$SERVER_DIR"
    
    # Set environment variables for this instance
    export CONTROL_PORT=$control_port
    export DATA_PORT=$data_port
    export SERVER_INSTANCE_NAME=$instance_name
    
    # Start server in background
    node src/connection-manager.js > "$log_file" 2>&1 &
    local pid=$!
    
    echo "$pid" > "$LOG_DIR/${instance_name}.pid"
    echo "  PID: $pid (log: $log_file)"
    
    # Brief delay to allow server to start
    sleep 0.5
    
    cd - > /dev/null
}

# Function to check if a port is available
check_port() {
    local port=$1
    if lsof -i :$port > /dev/null 2>&1; then
        echo "Warning: Port $port is already in use"
        return 1
    fi
    return 0
}

# Function to stop all servers
stop_all_servers() {
    echo "Stopping all server instances..."
    
    # Kill all server processes
    for pid_file in "$LOG_DIR"/*.pid; do
        if [ -f "$pid_file" ]; then
            local pid=$(cat "$pid_file")
            local instance_name=$(basename "$pid_file" .pid)
            
            if kill -0 "$pid" 2>/dev/null; then
                echo "Stopping $instance_name (PID: $pid)..."
                kill "$pid"
                sleep 0.5
                
                # Force kill if still running
                if kill -0 "$pid" 2>/dev/null; then
                    echo "Force stopping $instance_name..."
                    kill -9 "$pid"
                fi
            fi
            
            rm -f "$pid_file"
        fi
    done
    
    # Also kill any lingering node processes running connection-manager.js
    pkill -f "node src/connection-manager.js" 2>/dev/null || true
    
    echo "All servers stopped."
}

# Function to show server status
show_status() {
    echo "Server Status:"
    echo "=============="
    
    local running_count=0
    
    for pid_file in "$LOG_DIR"/*.pid; do
        if [ -f "$pid_file" ]; then
            local pid=$(cat "$pid_file")
            local instance_name=$(basename "$pid_file" .pid)
            
            if kill -0 "$pid" 2>/dev/null; then
                echo "✓ $instance_name (PID: $pid) - RUNNING"
                running_count=$((running_count + 1))
            else
                echo "✗ $instance_name - STOPPED"
                rm -f "$pid_file"
            fi
        fi
    done
    
    if [ $running_count -eq 0 ]; then
        echo "No servers are currently running."
    else
        echo ""
        echo "$running_count server(s) running."
    fi
}

# Function to modify server to use environment variables
setup_server_env() {
    local server_file="$SERVER_DIR/src/connection-manager.js"
    local backup_file="$SERVER_DIR/src/connection-manager.js.backup"
    
    # Create backup if it doesn't exist
    if [ ! -f "$backup_file" ]; then
        cp "$server_file" "$backup_file"
        echo "Created backup: $backup_file"
    fi
    
    # Check if server already supports environment variables
    if grep -q "process.env.CONTROL_PORT" "$server_file"; then
        echo "Server already configured for environment variables"
        return 0
    fi
    
    echo "Configuring server to use environment variables..."
    
    # Create modified server file
    cat > "$SERVER_FILE.tmp" << 'EOF'
const net = require('net');
const EventEmitter = require('events');
const ControlPlaneServer = require('./control-plane-server');
const DataPlaneServer = require('./data-plane-server');
const ThroughputMonitor = require('./throughput-monitor');

class ConnectionManager extends EventEmitter {
    constructor(config = {}) {
        super();
        
        // Use environment variables if available, otherwise use defaults
        this.config = {
            controlPort: process.env.CONTROL_PORT ? parseInt(process.env.CONTROL_PORT) : (config.controlPort || 8080),
            dataPort: process.env.DATA_PORT ? parseInt(process.env.DATA_PORT) : (config.dataPort || 8081),
            host: config.host || '0.0.0.0',
            maxConnections: config.maxConnections || 1000,
            instanceName: process.env.SERVER_INSTANCE_NAME || 'default',
            ...config
        };
        
        console.log(`Starting server instance: ${this.config.instanceName}`);
        console.log(`Control port: ${this.config.controlPort}, Data port: ${this.config.dataPort}`);
        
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
EOF
    
    # Append the rest of the original file (skip the constructor)
    sed -n '/setupPlaneCoordination/,$p' "$backup_file" >> "$server_file.tmp"
    
    mv "$server_file.tmp" "$server_file"
    echo "Server configured for multi-instance support"
}

# Main script logic
case "${1:-start}" in
    "start")
        echo "Multi-Peer Speedtest Server Manager"
        echo "==================================="
        
        # Setup server for environment variables
        # setup_server_env
        
        # Stop any existing servers
        stop_all_servers
        sleep 1
        
        echo ""
        echo "Starting server instances..."
        
        # Define server instances (control_port, data_port)
        declare -a SERVERS=(
            "8080 8081"  # Primary server
            "8082 8083"  # Secondary server  
            "8084 8085"  # Tertiary server
            "8086 8087"  # Quaternary server
            "8088 8089"  # Quinary server
        )
        
        # Start each server instance
        for server_config in "${SERVERS[@]}"; do
            read -r control_port data_port <<< "$server_config"
            
            # Check if ports are available
            if check_port $control_port && check_port $data_port; then
                start_server $control_port $data_port
            else
                echo "Skipping server on ports $control_port/$data_port (ports in use)"
            fi
        done
        
        echo ""
        echo "All servers started. Waiting for initialization..."
        sleep 3
        
        show_status
        
        echo ""
        echo "Multi-peer servers are ready!"
        echo "Run: ./multi_peer_simple -p 3 -t 10"
        echo "To stop all servers: $0 stop"
        ;;
        
    "stop")
        stop_all_servers
        ;;
        
    "status")
        show_status
        ;;
        
    "restart")
        echo "Restarting all servers..."
        stop_all_servers
        sleep 2
        exec "$0" start
        ;;
        
    "logs")
        echo "Recent logs from all servers:"
        echo "============================="
        for log_file in "$LOG_DIR"/*.log; do
            if [ -f "$log_file" ]; then
                local instance_name=$(basename "$log_file" .log)
                echo ""
                echo "=== $instance_name ==="
                tail -10 "$log_file"
            fi
        done
        ;;
        
    "help"|"-h"|"--help")
        echo "Multi-Peer Speedtest Server Manager"
        echo ""
        echo "Usage: $0 [COMMAND]"
        echo ""
        echo "Commands:"
        echo "  start     Start all server instances (default)"
        echo "  stop      Stop all server instances"
        echo "  restart   Restart all server instances"
        echo "  status    Show status of all instances"
        echo "  logs      Show recent logs from all instances"
        echo "  help      Show this help message"
        echo ""
        echo "Server instances will be started on these ports:"
        echo "  127.0.0.1:8080/8081 (Primary)"
        echo "  127.0.0.1:8082/8083 (Secondary)" 
        echo "  127.0.0.1:8084/8085 (Tertiary)"
        echo "  127.0.0.1:8086/8087 (Quaternary)"
        echo "  127.0.0.1:8088/8089 (Quinary)"
        ;;
        
    *)
        echo "Unknown command: $1"
        echo "Use '$0 help' for usage information"
        exit 1
        ;;
esac