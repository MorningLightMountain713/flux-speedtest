#!/bin/bash
# Network setup and validation script
# Common network utilities for both client and server containers

set -euo pipefail

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

# Logging function
log() {
    echo -e "${GREEN}[$(date +'%Y-%m-%d %H:%M:%S')] $1${NC}"
}

warn() {
    echo -e "${YELLOW}[$(date +'%Y-%m-%d %H:%M:%S')] WARNING: $1${NC}"
}

error() {
    echo -e "${RED}[$(date +'%Y-%m-%d %H:%M:%S')] ERROR: $1${NC}"
}

# Function to check if running as root for traffic control
check_root() {
    if [[ $EUID -eq 0 ]]; then
        return 0
    else
        return 1
    fi
}

# Function to check if NET_ADMIN capability is available
check_net_admin() {
    if grep -q "cap_net_admin" /proc/self/status 2>/dev/null; then
        return 0
    elif check_root; then
        return 0
    else
        return 1
    fi
}

# Function to validate network interface
check_interface() {
    local interface="${1:-eth0}"
    
    if ip link show "$interface" >/dev/null 2>&1; then
        log "Network interface $interface is available"
        return 0
    else
        error "Network interface $interface not found"
        return 1
    fi
}

# Function to get container IP address
get_container_ip() {
    local interface="${1:-eth0}"
    ip addr show "$interface" | grep 'inet ' | awk '{print $2}' | cut -d'/' -f1
}

# Function to test network connectivity
test_connectivity() {
    local target="${1:-8.8.8.8}"
    local timeout="${2:-5}"
    
    if timeout "$timeout" ping -c 1 "$target" >/dev/null 2>&1; then
        log "Network connectivity test passed (target: $target)"
        return 0
    else
        warn "Network connectivity test failed (target: $target)"
        return 1
    fi
}

# Function to display current network configuration
show_network_info() {
    local interface="${1:-eth0}"
    
    log "Network Configuration:"
    echo "  Interface: $interface"
    echo "  IP Address: $(get_container_ip "$interface")"
    echo "  MAC Address: $(ip link show "$interface" | grep 'link/ether' | awk '{print $2}')"
    
    # Show routing table
    echo "  Routes:"
    ip route | sed 's/^/    /'
    
    # Show current qdisc (if any)
    echo "  Current qdisc:"
    if tc qdisc show dev "$interface" 2>/dev/null; then
        tc qdisc show dev "$interface" | sed 's/^/    /'
    else
        echo "    Traffic control not available (requires Linux kernel)"
    fi
}

# Function to clean up existing traffic control rules
cleanup_tc() {
    local interface="${1:-eth0}"
    
    if check_net_admin; then
        log "Cleaning up existing traffic control rules on $interface"
        tc qdisc del dev "$interface" root 2>/dev/null || true
        tc qdisc del dev "$interface" ingress 2>/dev/null || true
    else
        warn "Cannot cleanup traffic control rules - no NET_ADMIN capability"
    fi
}

# Function to validate bandwidth format
validate_bandwidth() {
    local bandwidth="$1"
    
    if [[ "$bandwidth" =~ ^[0-9]+[kmg]?bit$ ]]; then
        return 0
    else
        error "Invalid bandwidth format: $bandwidth (expected: e.g., 100mbit, 1gbit)"
        return 1
    fi
}

# Function to validate latency format
validate_latency() {
    local latency="$1"
    
    if [[ "$latency" =~ ^[0-9]+ms$ ]] || [[ "$latency" == "0" ]]; then
        return 0
    else
        error "Invalid latency format: $latency (expected: e.g., 50ms)"
        return 1
    fi
}

# Function to validate packet loss format
validate_packet_loss() {
    local loss="$1"
    
    if [[ "$loss" =~ ^[0-9]*\.?[0-9]+%$ ]] || [[ "$loss" == "0" ]]; then
        return 0
    else
        error "Invalid packet loss format: $loss (expected: e.g., 1%, 0.5%)"
        return 1
    fi
}

# Function to show help
show_help() {
    cat << EOF
Network Setup Script - BitTorrent-like Speedtest Framework

Usage: $0 [COMMAND] [OPTIONS]

Commands:
  check           - Check network configuration and capabilities
  info            - Show detailed network information
  test            - Test network connectivity
  cleanup         - Clean up existing traffic control rules
  help            - Show this help message

Options:
  --interface IF  - Network interface to use (default: eth0)
  --target IP     - Target IP for connectivity test (default: 8.8.8.8)

Environment Variables:
  INTERFACE       - Network interface (default: eth0)
  
Examples:
  $0 check                           # Check network setup
  $0 info --interface eth0           # Show interface info
  $0 test --target 172.20.1.10       # Test connectivity to specific target
  $0 cleanup                         # Clean up traffic control rules

EOF
}

# Main function
main() {
    local command="${1:-check}"
    local interface="${INTERFACE:-eth0}"
    local target="8.8.8.8"
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            --interface)
                interface="$2"
                shift 2
                ;;
            --target)
                target="$2"
                shift 2
                ;;
            check|info|test|cleanup|help)
                command="$1"
                shift
                ;;
            *)
                warn "Unknown option: $1"
                shift
                ;;
        esac
    done
    
    case "$command" in
        check)
            log "Checking network setup..."
            check_interface "$interface"
            if check_net_admin; then
                log "NET_ADMIN capability available - traffic control enabled"
            else
                warn "NET_ADMIN capability not available - traffic control disabled"
            fi
            test_connectivity "$target" || warn "Connectivity test failed"
            ;;
        info)
            show_network_info "$interface"
            ;;
        test)
            log "Testing network connectivity..."
            test_connectivity "$target"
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