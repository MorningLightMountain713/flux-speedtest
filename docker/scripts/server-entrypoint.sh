#!/bin/bash
# Server Container Entrypoint Script
# Handles network configuration and speedtest server execution

set -euo pipefail

# Source network utilities
source /app/scripts/network-setup.sh
source /app/scripts/traffic-control.sh

# Configuration defaults
INTERFACE="${INTERFACE:-eth0}"
SERVER_DIR="/app/server"
LOGS_DIR="/app/logs"
CONFIG_DIR="/app/config"

# Logging setup
setup_logging() {
    local log_file="${LOG_FILE:-/app/logs/server.log}"
    mkdir -p "$(dirname "$log_file")"
    
    # Setup log rotation
    exec > >(tee -a "$log_file")
    exec 2>&1
    
    log "Logging initialized: $log_file"
}

# Health check endpoint setup
setup_health_check() {
    local control_port="${CONTROL_PORT:-8080}"
    
    # Create a simple health check endpoint
    cat > "$SERVER_DIR/health-check.js" << 'EOF'
const http = require('http');
const port = process.env.CONTROL_PORT || 8080;

const server = http.createServer((req, res) => {
    if (req.url === '/health') {
        res.writeHead(200, {'Content-Type': 'application/json'});
        res.end(JSON.stringify({
            status: 'healthy',
            timestamp: new Date().toISOString(),
            uptime: process.uptime(),
            memory: process.memoryUsage(),
            pid: process.pid
        }));
    } else {
        res.writeHead(404);
        res.end('Not Found');
    }
});

// Start health check server on a different port
const healthPort = parseInt(port) + 1000;
server.listen(healthPort, '0.0.0.0', () => {
    console.log(`Health check server running on port ${healthPort}`);
});
EOF
    
    # Start health check server in background
    node "$SERVER_DIR/health-check.js" &
    log "Health check endpoint started on port $((control_port + 1000))"
}

# Apply network conditions
setup_network() {
    log "Setting up network configuration..."
    
    # Check network setup
    /app/scripts/network-setup.sh check --interface "$INTERFACE"
    
    # Apply traffic control based on preset or individual settings (non-fatal)
    if [[ -n "${NETWORK_PRESET:-}" ]]; then
        log "Applying network preset: $NETWORK_PRESET"
        if /app/scripts/traffic-control.sh preset --interface "$INTERFACE" --preset "$NETWORK_PRESET"; then
            log "Network preset applied successfully"
        else
            warn "Failed to apply network preset (continuing without traffic control)"
        fi
    elif [[ "${BANDWIDTH_LIMIT:-}" != "1000mbit" ]] || [[ "${LATENCY_MS:-0}" != "0" ]] || [[ "${PACKET_LOSS:-0}" != "0" ]] || [[ "${JITTER_MS:-0}" != "0" ]]; then
        log "Applying custom network conditions"
        if /app/scripts/traffic-control.sh apply \
            --interface "$INTERFACE" \
            --bandwidth "${BANDWIDTH_LIMIT:-1000mbit}" \
            --latency "${LATENCY_MS:-0}ms" \
            --loss "${PACKET_LOSS:-0}%" \
            --jitter "${JITTER_MS:-0}ms"; then
            log "Custom network conditions applied successfully"
        else
            warn "Failed to apply custom network conditions (continuing without traffic control)"
        fi
    else
        log "No custom network conditions specified, using defaults"
    fi
}

# Load network preset configuration
load_network_preset() {
    local preset="${NETWORK_PRESET:-}"
    local config_file="$CONFIG_DIR/network-conditions.json"
    
    if [[ -n "$preset" ]] && [[ -f "$config_file" ]]; then
        log "Loading network preset '$preset' from $config_file"
        
        # Extract preset configuration using node
        node -e "
            const fs = require('fs');
            const config = JSON.parse(fs.readFileSync('$config_file', 'utf8'));
            const preset = config.presets['$preset'];
            if (preset) {
                console.log('BANDWIDTH_LIMIT=' + preset.bandwidth);
                console.log('LATENCY_MS=' + preset.latency);
                console.log('PACKET_LOSS=' + preset.loss);
                console.log('JITTER_MS=' + preset.jitter);
            }
        " > /tmp/preset_config.env
        
        if [[ -s /tmp/preset_config.env ]]; then
            source /tmp/preset_config.env
            log "Loaded preset configuration for '$preset'"
            rm -f /tmp/preset_config.env
        else
            warn "Preset '$preset' not found in configuration file"
        fi
    fi
}

# Create server configuration
create_server_config() {
    local config_file="$SERVER_DIR/runtime-config.json"
    
    cat > "$config_file" << EOF
{
  "server": {
    "id": "${SERVER_ID:-$(hostname)}",
    "control_port": ${CONTROL_PORT:-8080},
    "data_port": ${DATA_PORT:-8081},
    "max_connections": ${MAX_CONNECTIONS:-100},
    "chunk_size": ${CHUNK_SIZE:-65536},
    "buffer_size": ${BUFFER_SIZE:-1048576}
  },
  "network": {
    "interface": "$INTERFACE",
    "container_ip": "$(get_container_ip "$INTERFACE")",
    "preset": "${NETWORK_PRESET:-}",
    "conditions": {
      "bandwidth_limit": "${BANDWIDTH_LIMIT:-1000mbit}",
      "latency_ms": "${LATENCY_MS:-0}",
      "packet_loss": "${PACKET_LOSS:-0}",
      "jitter_ms": "${JITTER_MS:-0}"
    }
  },
  "runtime": {
    "timestamp": "$(date -u +"%Y-%m-%dT%H:%M:%SZ")",
    "container": "$(hostname)",
    "node_version": "$(node --version)",
    "environment": "${NODE_ENV:-production}",
    "log_level": "${LOG_LEVEL:-info}"
  }
}
EOF
    
    log "Server configuration created: $config_file"
}

# Validate server configuration
validate_config() {
    local control_port="${CONTROL_PORT:-8080}"
    local data_port="${DATA_PORT:-8081}"
    
    # Check port availability
    if netstat -tuln 2>/dev/null | grep -q ":$control_port "; then
        error "Control port $control_port is already in use"
        return 1
    fi
    
    if netstat -tuln 2>/dev/null | grep -q ":$data_port "; then
        error "Data port $data_port is already in use"
        return 1
    fi
    
    # Validate port range
    if [[ $control_port -lt 1024 ]] || [[ $control_port -gt 65535 ]]; then
        error "Invalid control port: $control_port"
        return 1
    fi
    
    if [[ $data_port -lt 1024 ]] || [[ $data_port -gt 65535 ]]; then
        error "Invalid data port: $data_port"
        return 1
    fi
    
    # Check if ports are sequential (recommended)
    if [[ $((data_port - control_port)) -ne 1 ]]; then
        warn "Data port ($data_port) is not sequential with control port ($control_port)"
    fi
    
    log "Port configuration validated: control=$control_port, data=$data_port"
    return 0
}

# Monitor server performance
monitor_server() {
    local interval="${1:-30}"
    
    while true; do
        sleep "$interval"
        
        # Log server statistics
        local timestamp=$(date -u +"%Y-%m-%dT%H:%M:%SZ")
        log "[$timestamp] Server Statistics:"
        log "  Memory: $(free -h | grep Mem | awk '{print $3 "/" $2}')"
        log "  Load: $(uptime | awk -F'load average:' '{ print $2 }')"
        log "  Network: $(ip -s link show "$INTERFACE" | grep 'RX:\|TX:' | tr '\n' ' ')"
        
        # Check server process
        if ! pgrep -f "node.*connection-manager.js" >/dev/null; then
            error "Server process not found!"
        fi
    done
}

# Start the speedtest server
start_server() {
    local control_port="${CONTROL_PORT:-8080}"
    local data_port="${DATA_PORT:-8081}"
    
    log "Starting BitTorrent-like Speedtest Server"
    log "  Server ID: ${SERVER_ID:-$(hostname)}"
    log "  Control Port: $control_port"
    log "  Data Port: $data_port"
    log "  Max Connections: ${MAX_CONNECTIONS:-100}"
    log "  Working Directory: $SERVER_DIR"
    
    # Change to server directory
    cd "$SERVER_DIR"
    
    # Set environment variables for the Node.js server
    export CONTROL_PORT="$control_port"
    export DATA_PORT="$data_port"
    export MAX_CONNECTIONS="${MAX_CONNECTIONS:-100}"
    export CHUNK_SIZE="${CHUNK_SIZE:-65536}"
    export BUFFER_SIZE="${BUFFER_SIZE:-1048576}"
    export LOG_LEVEL="${LOG_LEVEL:-info}"
    
    # Start performance monitoring in background
    if [[ "${ENABLE_MONITORING:-true}" == "true" ]]; then
        monitor_server &
        MONITOR_PID=$!
        log "Performance monitoring started (PID: $MONITOR_PID)"
    fi
    
    # Start the server with proper error handling
    log "Executing: node src/connection-manager.js"
    
    if [[ "${NODE_ENV:-production}" == "development" ]]; then
        # Development mode with more verbose logging
        exec node --inspect=0.0.0.0:9229 src/connection-manager.js
    else
        # Production mode
        exec node src/connection-manager.js
    fi
}

# Save server state
save_server_state() {
    local state_file="$LOGS_DIR/server-state-$(date +%Y%m%d-%H%M%S).json"
    
    cat > "$state_file" << EOF
{
  "timestamp": "$(date -u +"%Y-%m-%dT%H:%M:%SZ")",
  "server_id": "${SERVER_ID:-$(hostname)}",
  "container_ip": "$(get_container_ip "$INTERFACE")",
  "ports": {
    "control": ${CONTROL_PORT:-8080},
    "data": ${DATA_PORT:-8081}
  },
  "network_conditions": {
    "preset": "${NETWORK_PRESET:-}",
    "bandwidth_limit": "${BANDWIDTH_LIMIT:-1000mbit}",
    "latency_ms": "${LATENCY_MS:-0}",
    "packet_loss": "${PACKET_LOSS:-0}",
    "jitter_ms": "${JITTER_MS:-0}"
  },
  "system": {
    "hostname": "$(hostname)",
    "uptime": "$(uptime)",
    "memory": "$(free -h | grep Mem)",
    "disk": "$(df -h / | tail -1)"
  },
  "process": {
    "node_version": "$(node --version)",
    "npm_version": "$(npm --version)",
    "environment": "${NODE_ENV:-production}"
  }
}
EOF
    
    log "Server state saved: $state_file"
}

# Cleanup function
cleanup() {
    log "Cleaning up server..."
    
    # Stop monitoring
    if [[ -n "${MONITOR_PID:-}" ]]; then
        kill "$MONITOR_PID" 2>/dev/null || true
    fi
    
    # Remove traffic control rules
    /app/scripts/traffic-control.sh cleanup --interface "$INTERFACE" || true
    
    # Save final state
    save_server_state
    
    log "Server cleanup completed"
}

# Signal handlers
trap cleanup EXIT
trap 'log "Received SIGTERM, shutting down gracefully..."; exit 0' TERM
trap 'log "Received SIGINT, shutting down gracefully..."; exit 0' INT

# Main entrypoint logic
main() {
    log "BitTorrent-like Speedtest Server starting..."
    log "Container: $(hostname)"
    log "Arguments: $*"
    
    # Setup logging
    setup_logging
    
    # Create required directories
    mkdir -p "$LOGS_DIR" "$CONFIG_DIR"
    
    # Load network preset if specified
    load_network_preset
    
    # Create server configuration
    create_server_config
    
    # Check if we're running the server or another command
    if [[ $# -eq 0 ]] || [[ "$1" == "node" ]] || [[ "$1" == "/app/scripts/server-entrypoint.sh" ]]; then
        # Validate configuration
        validate_config
        
        # Setup network
        setup_network
        
        # Setup health check
        setup_health_check
        
        # Show network information
        /app/scripts/network-setup.sh info --interface "$INTERFACE"
        /app/scripts/traffic-control.sh show --interface "$INTERFACE" || true
        
        # Start server
        start_server
    else
        # Run custom command
        log "Running custom command: $*"
        exec "$@"
    fi
}

# Run main function with all arguments
main "$@"