#!/bin/bash
# Client Container Entrypoint Script
# Handles network configuration and speedtest client execution

set -euo pipefail

# Source network utilities
source /app/scripts/network-setup.sh
source /app/scripts/traffic-control.sh

# Configuration defaults
INTERFACE="${INTERFACE:-eth0}"
RESULTS_DIR="/app/results"
CONFIG_DIR="/app/config"

# Logging setup
setup_logging() {
    local log_file="${LOG_FILE:-/app/results/client.log}"
    mkdir -p "$(dirname "$log_file")"
    exec > >(tee -a "$log_file")
    exec 2>&1
}

# Wait for servers to be ready
wait_for_servers() {
    local servers="$1"
    local timeout="${2:-60}"
    
    log "Waiting for servers to be ready..."
    
    local IFS=','
    read -ra SERVER_LIST <<< "$servers"
    for server_addr in "${SERVER_LIST[@]}"; do
        local IFS=':'
        read -r server_host server_port <<< "$server_addr"
        
        log "Checking server: $server_host:$server_port"
        
        local count=0
        while ! nc -z "$server_host" "$server_port" 2>/dev/null; do
            if [[ $count -ge $timeout ]]; then
                error "Timeout waiting for server $server_host:$server_port"
                exit 1
            fi
            sleep 1
            ((count++))
        done
        
        log "Server $server_host:$server_port is ready"
    done
}

# Apply network conditions
setup_network() {
    log "Setting up network configuration..."
    
    # Check network setup
    /app/scripts/network-setup.sh check --interface "$INTERFACE"
    
    # Apply traffic control if configured (non-fatal)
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
    fi
}

# Build speedtest client command
build_client_command() {
    local cmd="/app/bin/speedtest-client"
    
    # Test mode
    case "${SPEEDTEST_MODE:-bidirectional}" in
        upload|u)
            cmd="$cmd -u"
            ;;
        download|d)
            cmd="$cmd -d"
            ;;
        bidirectional|b)
            cmd="$cmd -b"
            ;;
        *)
            warn "Unknown speedtest mode: ${SPEEDTEST_MODE}, defaulting to bidirectional"
            cmd="$cmd -b"
            ;;
    esac
    
    # Number of peers
    if [[ -n "${SPEEDTEST_PEERS:-}" ]]; then
        cmd="$cmd -p ${SPEEDTEST_PEERS}"
    fi
    
    # Test duration
    if [[ -n "${SPEEDTEST_DURATION:-}" ]]; then
        cmd="$cmd -t ${SPEEDTEST_DURATION}"
    fi
    
    # Chunk size
    if [[ -n "${SPEEDTEST_CHUNK_SIZE:-}" ]]; then
        cmd="$cmd -c ${SPEEDTEST_CHUNK_SIZE}"
    fi
    
    # JSON output
    if [[ "${JSON_OUTPUT:-false}" == "true" ]]; then
        cmd="$cmd --json"
    fi
    
    # Server list (if not using default)
    if [[ -n "${SPEEDTEST_SERVERS:-}" ]]; then
        # Convert server list to individual server arguments
        local IFS=','
        read -ra SERVER_LIST <<< "${SPEEDTEST_SERVERS}"
        for server_addr in "${SERVER_LIST[@]}"; do
            local IFS=':'
            read -r server_host server_port <<< "$server_addr"
            cmd="$cmd --server ${server_host}:${server_port}"
        done
    fi
    
    echo "$cmd"
}

# Save test configuration
save_test_config() {
    local config_file="$RESULTS_DIR/test-config.json"
    
    cat > "$config_file" << EOF
{
  "timestamp": "$(date -u +"%Y-%m-%dT%H:%M:%SZ")",
  "client_container": "$(hostname)",
  "client_ip": "$(get_container_ip "$INTERFACE")",
  "network_interface": "$INTERFACE",
  "speedtest_config": {
    "mode": "${SPEEDTEST_MODE:-bidirectional}",
    "peers": "${SPEEDTEST_PEERS:-3}",
    "duration": "${SPEEDTEST_DURATION:-10}",
    "chunk_size": "${SPEEDTEST_CHUNK_SIZE:-65536}",
    "json_output": "${JSON_OUTPUT:-false}",
    "servers": "${SPEEDTEST_SERVERS:-}"
  },
  "network_conditions": {
    "preset": "${NETWORK_PRESET:-}",
    "bandwidth_limit": "${BANDWIDTH_LIMIT:-1000mbit}",
    "latency_ms": "${LATENCY_MS:-0}",
    "packet_loss": "${PACKET_LOSS:-0}",
    "jitter_ms": "${JITTER_MS:-0}"
  },
  "environment": {
    "container_image": "$(cat /etc/hostname 2>/dev/null || echo 'unknown')",
    "docker_network": "$(ip route | grep default | awk '{print $3}' | head -1)"
  }
}
EOF
    
    log "Test configuration saved to $config_file"
}

# Run pre-test network validation
validate_network() {
    log "Validating network conditions..."
    
    # Show current network setup
    /app/scripts/network-setup.sh info --interface "$INTERFACE"
    
    # Test connectivity to servers
    if [[ -n "${SPEEDTEST_SERVERS:-}" ]]; then
        local IFS=','
        read -ra SERVER_LIST <<< "${SPEEDTEST_SERVERS}"
        for server_addr in "${SERVER_LIST[@]}"; do
            local IFS=':'
            read -r server_host server_port <<< "$server_addr"
            
            if /app/scripts/network-setup.sh test --target "$server_host"; then
                log "Connectivity to $server_host: OK"
            else
                warn "Connectivity to $server_host: FAILED"
            fi
        done
    fi
    
    # Show current traffic control rules
    /app/scripts/traffic-control.sh show --interface "$INTERFACE" || true
}

# Main execution function
run_speedtest() {
    local client_cmd
    client_cmd=$(build_client_command)
    
    log "Starting speedtest with command: $client_cmd"
    log "Results will be saved to: $RESULTS_DIR"
    
    # Create results directory
    mkdir -p "$RESULTS_DIR"
    
    # Save test configuration
    save_test_config
    
    # Run the speedtest
    local exit_code=0
    if [[ "${JSON_OUTPUT:-false}" == "true" ]]; then
        # JSON output - save to file and display
        local json_file="$RESULTS_DIR/speedtest-results-$(date +%Y%m%d-%H%M%S).json"
        if $client_cmd > "$json_file" 2>&1; then
            log "Speedtest completed successfully"
            log "Results saved to: $json_file"
            
            # Also display results
            log "Test Results:"
            cat "$json_file"
        else
            exit_code=$?
            error "Speedtest failed with exit code: $exit_code"
            cat "$json_file" || true
        fi
    else
        # Standard output
        $client_cmd || exit_code=$?
    fi
    
    # Post-test network information
    log "Post-test network statistics:"
    ip -s link show "$INTERFACE" | grep -A2 "RX:\|TX:" || true
    
    return $exit_code
}

# Cleanup function
cleanup() {
    log "Cleaning up..."
    
    # Remove traffic control rules
    /app/scripts/traffic-control.sh cleanup --interface "$INTERFACE" || true
    
    # Save final network stats
    if [[ -d "$RESULTS_DIR" ]]; then
        ip -s link show "$INTERFACE" > "$RESULTS_DIR/final-network-stats.txt" 2>/dev/null || true
    fi
}

# Signal handlers
trap cleanup EXIT
trap 'log "Received SIGTERM, shutting down..."; exit 0' TERM
trap 'log "Received SIGINT, shutting down..."; exit 0' INT

# Main entrypoint logic
main() {
    log "BitTorrent-like Speedtest Client starting..."
    log "Container: $(hostname)"
    log "Arguments: $*"
    
    # Setup logging
    setup_logging
    
    # Check if we're running the client or another command
    if [[ $# -eq 0 ]] || [[ "$1" == "/app/bin/speedtest-client" ]] || [[ "$1" == "speedtest-client" ]]; then
        # Setup network
        setup_network
        
        # Wait for servers
        if [[ -n "${SPEEDTEST_SERVERS:-}" ]]; then
            wait_for_servers "$SPEEDTEST_SERVERS"
        fi
        
        # Validate network
        validate_network
        
        # Run speedtest
        run_speedtest
    else
        # Run custom command
        log "Running custom command: $*"
        exec "$@"
    fi
}

# Run main function with all arguments
main "$@"