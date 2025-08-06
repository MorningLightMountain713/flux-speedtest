#!/bin/bash
# Traffic Control Script for Network Simulation
# Implements bandwidth limiting, latency, packet loss, and jitter simulation

set -euo pipefail

# Source network setup functions
source "$(dirname "$0")/network-setup.sh"

# Default configuration
DEFAULT_INTERFACE="${INTERFACE:-eth0}"
DEFAULT_BANDWIDTH="${BANDWIDTH_LIMIT:-1000mbit}"
DEFAULT_LATENCY="${LATENCY_MS:-0}"
DEFAULT_PACKET_LOSS="${PACKET_LOSS:-0}"
DEFAULT_JITTER="${JITTER_MS:-0}"

# Network preset configurations
declare -A NETWORK_PRESETS=(
    ["fiber"]="1000mbit 5ms 0.01% 1ms"
    ["cable"]="100mbit 20ms 0.1% 5ms"
    ["dsl"]="25mbit 50ms 0.5% 10ms"
    ["mobile_4g"]="50mbit 100ms 1% 20ms"
    ["mobile_3g"]="5mbit 200ms 2% 50ms"
    ["satellite"]="20mbit 500ms 0.5% 100ms"
    ["congested"]="10mbit 100ms 5% 30ms"
    ["unstable"]="50mbit 80ms 3% 40ms"
    ["lossy"]="100mbit 30ms 10% 15ms"
    ["high_latency"]="500mbit 300ms 0.1% 50ms"
)

# Function to parse preset configuration
parse_preset() {
    local preset="$1"
    
    if [[ -n "${NETWORK_PRESETS[$preset]:-}" ]]; then
        echo "${NETWORK_PRESETS[$preset]}"
        return 0
    else
        error "Unknown network preset: $preset"
        echo "Available presets: ${!NETWORK_PRESETS[*]}"
        return 1
    fi
}

# Function to apply traffic control rules
apply_traffic_control() {
    local interface="$1"
    local bandwidth="$2"
    local latency="$3"
    local packet_loss="$4"
    local jitter="$5"
    
    if ! check_net_admin; then
        error "NET_ADMIN capability required for traffic control"
        return 1
    fi
    
    log "Applying traffic control rules to $interface"
    log "  Bandwidth: $bandwidth"
    log "  Latency: $latency"
    log "  Packet Loss: $packet_loss"
    log "  Jitter: $jitter"
    
    # Clean up existing rules
    cleanup_tc "$interface"
    
    # Create root qdisc with bandwidth limiting
    if [[ "$bandwidth" != "unlimited" ]] && [[ "$bandwidth" != "0" ]]; then
        tc qdisc add dev "$interface" root handle 1: htb default 10
        tc class add dev "$interface" parent 1: classid 1:1 htb rate "$bandwidth"
        tc class add dev "$interface" parent 1:1 classid 1:10 htb rate "$bandwidth" ceil "$bandwidth"
        log "  Applied bandwidth limit: $bandwidth"
        
        # Add netem for latency, jitter, and packet loss
        local netem_params=""
        
        if [[ "$latency" != "0" ]] && [[ -n "$latency" ]]; then
            netem_params="$netem_params delay $latency"
        fi
        
        if [[ "$jitter" != "0" ]] && [[ -n "$jitter" ]]; then
            netem_params="$netem_params ${jitter}"
        fi
        
        if [[ "$packet_loss" != "0" ]] && [[ -n "$packet_loss" ]]; then
            netem_params="$netem_params loss $packet_loss"
        fi
        
        if [[ -n "$netem_params" ]]; then
            tc qdisc add dev "$interface" parent 1:10 handle 10: netem $netem_params
            log "  Applied netem rules: $netem_params"
        fi
    else
        # No bandwidth limiting, just netem
        local netem_params=""
        
        if [[ "$latency" != "0" ]] && [[ -n "$latency" ]]; then
            netem_params="$netem_params delay $latency"
        fi
        
        if [[ "$jitter" != "0" ]] && [[ -n "$jitter" ]]; then
            netem_params="$netem_params ${jitter}"
        fi
        
        if [[ "$packet_loss" != "0" ]] && [[ -n "$packet_loss" ]]; then
            netem_params="$netem_params loss $packet_loss"
        fi
        
        if [[ -n "$netem_params" ]]; then
            tc qdisc add dev "$interface" root netem $netem_params
            log "  Applied netem rules: $netem_params"
        fi
    fi
    
    # Verify the configuration
    show_tc_rules "$interface"
}

# Function to show current traffic control rules
show_tc_rules() {
    local interface="$1"
    
    log "Current traffic control rules for $interface:"
    
    echo "  Queueing disciplines:"
    tc qdisc show dev "$interface" | sed 's/^/    /'
    
    echo "  Traffic classes:"
    tc class show dev "$interface" 2>/dev/null | sed 's/^/    /' || echo "    No classes configured"
    
    echo "  Filters:"
    tc filter show dev "$interface" 2>/dev/null | sed 's/^/    /' || echo "    No filters configured"
}

# Function to test network conditions
test_network_conditions() {
    local interface="$1"
    local target="${2:-8.8.8.8}"
    local count="${3:-10}"
    
    log "Testing network conditions on $interface (target: $target, count: $count)"
    
    # Test with ping
    if command -v ping >/dev/null 2>&1; then
        log "Running ping test..."
        ping -c "$count" -i 0.2 "$target" | grep -E "transmitted|rtt" || true
    fi
    
    # Show interface statistics
    log "Interface statistics:"
    ip -s link show "$interface" | sed 's/^/  /'
}

# Function to monitor network conditions
monitor_network() {
    local interface="$1"
    local duration="${2:-60}"
    local interval="${3:-5}"
    
    log "Monitoring network conditions on $interface for ${duration}s (interval: ${interval}s)"
    
    local end_time=$((SECONDS + duration))
    
    while [[ $SECONDS -lt $end_time ]]; do
        echo "=== $(date) ==="
        show_tc_rules "$interface"
        ip -s link show "$interface" | grep -A2 -B2 "bytes\|packets"
        echo ""
        sleep "$interval"
    done
}

# Function to simulate network instability
simulate_instability() {
    local interface="$1"
    local duration="${2:-300}"
    local base_bandwidth="${3:-100mbit}"
    local base_latency="${4:-50ms}"
    
    log "Simulating network instability on $interface for ${duration}s"
    
    local end_time=$((SECONDS + duration))
    local change_interval=30
    local last_change=0
    
    while [[ $SECONDS -lt $end_time ]]; do
        if [[ $((SECONDS - last_change)) -ge $change_interval ]]; then
            # Randomly vary network conditions
            local bandwidth_multiplier=$(echo "scale=1; ($(shuf -i 20-200 -n1))/100" | bc -l)
            local latency_multiplier=$(echo "scale=1; ($(shuf -i 50-300 -n1))/100" | bc -l)
            local packet_loss=$(shuf -i 0-5 -n1)
            
            local new_bandwidth="${base_bandwidth%mbit}"
            new_bandwidth=$(echo "scale=0; $new_bandwidth * $bandwidth_multiplier" | bc -l)
            new_bandwidth="${new_bandwidth}mbit"
            
            local new_latency="${base_latency%ms}"
            new_latency=$(echo "scale=0; $new_latency * $latency_multiplier" | bc -l)
            new_latency="${new_latency}ms"
            
            log "Changing network conditions: $new_bandwidth, $new_latency, ${packet_loss}%"
            apply_traffic_control "$interface" "$new_bandwidth" "$new_latency" "${packet_loss}%" "0"
            
            last_change=$SECONDS
        fi
        
        sleep 5
    done
}

# Function to show available presets
show_presets() {
    log "Available network presets:"
    for preset in "${!NETWORK_PRESETS[@]}"; do
        echo "  $preset: ${NETWORK_PRESETS[$preset]}"
    done
}

# Function to show help
show_help() {
    cat << EOF
Traffic Control Script - BitTorrent-like Speedtest Framework

Usage: $0 [COMMAND] [OPTIONS]

Commands:
  apply           - Apply traffic control rules
  preset          - Apply traffic control from preset
  show            - Show current traffic control rules
  test            - Test network conditions
  monitor         - Monitor network conditions
  simulate        - Simulate unstable network conditions
  presets         - Show available network presets
  cleanup         - Remove all traffic control rules
  help            - Show this help message

Options:
  --interface IF  - Network interface (default: eth0)
  --bandwidth BW  - Bandwidth limit (e.g., 100mbit, 1gbit)
  --latency LAT   - Latency (e.g., 50ms)
  --loss LOSS     - Packet loss percentage (e.g., 1%)
  --jitter JIT    - Jitter (e.g., 10ms)
  --preset NAME   - Network preset name
  --target IP     - Target IP for testing
  --duration SEC  - Duration for monitoring/simulation
  --count NUM     - Number of test packets

Environment Variables:
  INTERFACE       - Network interface
  BANDWIDTH_LIMIT - Bandwidth limit
  LATENCY_MS      - Latency in ms
  PACKET_LOSS     - Packet loss percentage
  JITTER_MS       - Jitter in ms
  NETWORK_PRESET  - Network preset name

Examples:
  $0 apply --bandwidth 100mbit --latency 50ms --loss 1%
  $0 preset --preset cable
  $0 show
  $0 test --target 172.20.1.10
  $0 monitor --duration 120
  $0 simulate --duration 300 --bandwidth 100mbit --latency 50ms

Available Presets:
$(show_presets | sed 's/^/  /')

EOF
}

# Main function
main() {
    local command="${1:-help}"
    local interface="$DEFAULT_INTERFACE"
    local bandwidth="$DEFAULT_BANDWIDTH"
    local latency="$DEFAULT_LATENCY"
    local packet_loss="$DEFAULT_PACKET_LOSS"
    local jitter="$DEFAULT_JITTER"
    local preset="${NETWORK_PRESET:-}"
    local target="8.8.8.8"
    local duration="60"
    local count="10"
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            --interface)
                interface="$2"
                shift 2
                ;;
            --bandwidth)
                bandwidth="$2"
                shift 2
                ;;
            --latency)
                latency="$2"
                shift 2
                ;;
            --loss)
                packet_loss="$2"
                shift 2
                ;;
            --jitter)
                jitter="$2"
                shift 2
                ;;
            --preset)
                preset="$2"
                shift 2
                ;;
            --target)
                target="$2"
                shift 2
                ;;
            --duration)
                duration="$2"
                shift 2
                ;;
            --count)
                count="$2"
                shift 2
                ;;
            apply|preset|show|test|monitor|simulate|presets|cleanup|help)
                command="$1"
                shift
                ;;
            *)
                warn "Unknown option: $1"
                shift
                ;;
        esac
    done
    
    # Handle preset override
    if [[ -n "$preset" ]]; then
        local preset_config
        if preset_config=$(parse_preset "$preset"); then
            read -r bandwidth latency packet_loss jitter <<< "$preset_config"
            log "Using preset '$preset': $bandwidth $latency $packet_loss $jitter"
        else
            exit 1
        fi
    fi
    
    case "$command" in
        apply)
            check_interface "$interface"
            apply_traffic_control "$interface" "$bandwidth" "$latency" "$packet_loss" "$jitter"
            ;;
        preset)
            if [[ -z "$preset" ]]; then
                error "Preset name required with --preset option"
                show_presets
                exit 1
            fi
            check_interface "$interface"
            apply_traffic_control "$interface" "$bandwidth" "$latency" "$packet_loss" "$jitter"
            ;;
        show)
            check_interface "$interface"
            show_tc_rules "$interface"
            ;;
        test)
            check_interface "$interface"
            test_network_conditions "$interface" "$target" "$count"
            ;;
        monitor)
            check_interface "$interface"
            monitor_network "$interface" "$duration"
            ;;
        simulate)
            check_interface "$interface"
            simulate_instability "$interface" "$duration" "$bandwidth" "$latency"
            ;;
        presets)
            show_presets
            ;;
        cleanup)
            cleanup_tc "$interface"
            ;;
        help)
            show_help
            ;;
        *)
            error "Unknown command: $command"
            show_help
            exit 1
            ;;
    esac
}

# Only run main if script is executed directly
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
    main "$@"
fi