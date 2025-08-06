#!/bin/bash
# Multi-Container Testing Scenarios
# Comprehensive test suite for the Docker-based speedtest environment

set -euo pipefail

# Configuration
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DOCKER_DIR="$(dirname "$SCRIPT_DIR")"
PROJECT_ROOT="$(dirname "$DOCKER_DIR")"

# Docker Compose command detection
if command -v docker-compose >/dev/null 2>&1; then
    DOCKER_COMPOSE="docker-compose"
elif docker compose version >/dev/null 2>&1; then
    DOCKER_COMPOSE="docker compose"
else
    DOCKER_COMPOSE=""
fi

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
CYAN='\033[0;36m'
NC='\033[0m' # No Color

# Logging functions
log() { echo -e "${GREEN}[$(date +'%H:%M:%S')] $1${NC}"; }
warn() { echo -e "${YELLOW}[$(date +'%H:%M:%S')] WARNING: $1${NC}"; }
error() { echo -e "${RED}[$(date +'%H:%M:%S')] ERROR: $1${NC}"; }
info() { echo -e "${BLUE}[$(date +'%H:%M:%S')] INFO: $1${NC}"; }
section() { echo -e "${CYAN}[$(date +'%H:%M:%S')] === $1 ===${NC}"; }

# Test result tracking
TESTS_PASSED=0
TESTS_FAILED=0
TEST_RESULTS=()

# Function to record test result
record_test_result() {
    local test_name="$1"
    local result="$2"
    local details="${3:-}"
    
    if [[ "$result" == "PASS" ]]; then
        ((TESTS_PASSED++))
        log "✅ $test_name: PASSED"
    else
        ((TESTS_FAILED++))
        error "❌ $test_name: FAILED - $details"
    fi
    
    TEST_RESULTS+=("$test_name: $result${details:+ - }$details")
}

# Function to check if Docker and docker-compose are available
check_prerequisites() {
    section "Checking Prerequisites"
    
    local missing_tools=()
    
    if ! command -v docker >/dev/null 2>&1; then
        missing_tools+=("docker")
    fi
    
    if [[ -z "$DOCKER_COMPOSE" ]]; then
        missing_tools+=("docker-compose or docker compose")
    fi
    
    if [[ ${#missing_tools[@]} -gt 0 ]]; then
        error "Missing required tools: ${missing_tools[*]}"
        return 1
    fi
    
    # Check Docker daemon
    if ! docker info >/dev/null 2>&1; then
        error "Docker daemon is not running"
        return 1
    fi
    
    log "Prerequisites check passed"
    log "Using Docker Compose command: $DOCKER_COMPOSE"
    return 0
}

# Function to clean up existing containers and networks
cleanup_environment() {
    section "Cleaning Up Environment"
    
    cd "$DOCKER_DIR"
    
    # Stop and remove all speedtest containers
    $DOCKER_COMPOSE -f docker-compose.yml -f docker-compose.stress-test.yml \
        --profile default --profile stress-test --profile monitoring \
        down --remove-orphans --volumes 2>/dev/null || true
    
    # Remove any dangling speedtest images
    docker images | grep speedtest | awk '{print $3}' | xargs docker rmi -f 2>/dev/null || true
    
    # Clean up any remaining speedtest networks
    docker network ls | grep speedtest | awk '{print $1}' | xargs docker network rm 2>/dev/null || true
    
    log "Environment cleaned up"
}

# Function to build all Docker images
build_images() {
    section "Building Docker Images"
    
    cd "$DOCKER_DIR"
    
    # Build client image
    info "Building client image..."
    if docker build -f Dockerfile.client -t speedtest-client:latest "$PROJECT_ROOT"; then
        log "Client image built successfully"
    else
        error "Failed to build client image"
        return 1
    fi
    
    # Build server image
    info "Building server image..."
    if docker build -f Dockerfile.server -t speedtest-server:latest "$PROJECT_ROOT"; then
        log "Server image built successfully"
    else
        error "Failed to build server image"
        return 1
    fi
    
    return 0
}

# Test 1: Basic 3-server scenario
test_basic_scenario() {
    section "Test 1: Basic 3-Server Scenario"
    
    cd "$DOCKER_DIR"
    
    local test_name="Basic 3-Server Test"
    local results_dir="$PROJECT_ROOT/test-results/basic-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$results_dir"
    
    # Start the basic environment
    info "Starting 3 servers..."
    if ! $DOCKER_COMPOSE up -d server-1 server-2 server-3; then
        record_test_result "$test_name" "FAIL" "Failed to start servers"
        return 1
    fi
    
    # Wait for servers to be healthy with timeout
    info "Waiting for servers to be healthy..."
    local timeout=60
    local elapsed=0
    local healthy_servers=0
    
    while [[ $elapsed -lt $timeout ]]; do
        healthy_servers=0
        local server_list="server-1 server-2 server-3"
        for server in $server_list; do
            if $DOCKER_COMPOSE ps $server | grep -q "Up.*healthy\|Up.*starting"; then
                healthy_servers=$((healthy_servers + 1))
            fi
        done
        
        if [[ $healthy_servers -eq 3 ]]; then
            info "All 3 servers are healthy"
            break
        fi
        
        sleep 5
        ((elapsed+=5))
        info "Waiting... $healthy_servers/3 servers ready (${elapsed}s/${timeout}s)"
    done
    
    if [[ $healthy_servers -ne 3 ]]; then
        error "Timeout waiting for servers to be healthy: $healthy_servers/3"
        $DOCKER_COMPOSE ps
        $DOCKER_COMPOSE logs --tail=20
        record_test_result "$test_name" "FAIL" "Only $healthy_servers/3 servers healthy after ${timeout}s timeout"
        $DOCKER_COMPOSE down
        return 1
    fi
    
    # Run client test
    info "Running client test..."
    local client_output="$results_dir/client-output.log"
    
    if $DOCKER_COMPOSE run --rm \
        -e SPEEDTEST_DURATION=5 \
        -e SPEEDTEST_SERVERS=server-1:8080,server-2:8082,server-3:8084 \
        -e JSON_OUTPUT=true \
        client > "$client_output" 2>&1; then
        
        # Check if JSON output contains expected fields
        if grep -q '"aggregate_upload_mbps"' "$client_output" && grep -q '"aggregate_download_mbps"' "$client_output"; then
            record_test_result "$test_name" "PASS" "JSON output validated"
        else
            record_test_result "$test_name" "FAIL" "Invalid JSON output"
        fi
    else
        record_test_result "$test_name" "FAIL" "Client execution failed"
        cat "$client_output"
    fi
    
    # Cleanup
    $DOCKER_COMPOSE down
    
    log "Basic scenario test completed, results in: $results_dir"
}

# Test 2: Network conditions simulation
test_network_conditions() {
    section "Test 2: Network Conditions Simulation"
    
    cd "$DOCKER_DIR"
    
    local test_name="Network Conditions Test"
    local results_dir="$PROJECT_ROOT/test-results/network-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$results_dir"
    
    # Test different network presets
    local presets=("fiber" "cable" "dsl" "mobile_4g")
    local successful_presets=0
    
    for preset in "${presets[@]}"; do
        info "Testing preset: $preset"
        
        # Start servers with different presets
        NETWORK_PRESET="$preset" $DOCKER_COMPOSE up -d server-1 || continue
        
        sleep 5
        
        # Run a quick test
        local preset_output="$results_dir/preset-$preset.log"
        if timeout 30 $DOCKER_COMPOSE run --rm \
            -e SPEEDTEST_DURATION=3 \
            -e SPEEDTEST_PEERS=1 \
            -e SPEEDTEST_SERVERS=server-1:8080 \
            client > "$preset_output" 2>&1; then
            
            ((successful_presets++))
            info "✅ Preset $preset: SUCCESS"
        else
            warn "❌ Preset $preset: FAILED"
        fi
        
        $DOCKER_COMPOSE down
        sleep 2
    done
    
    if [[ $successful_presets -eq ${#presets[@]} ]]; then
        record_test_result "$test_name" "PASS" "All $successful_presets presets tested successfully"
    else
        record_test_result "$test_name" "PARTIAL" "$successful_presets/${#presets[@]} presets successful"
    fi
    
    log "Network conditions test completed, results in: $results_dir"
}

# Test 3: Stress test with 10 servers
test_stress_scenario() {
    section "Test 3: Stress Test (10 Servers)"
    
    cd "$DOCKER_DIR"
    
    local test_name="Stress Test (10 Servers)"
    local results_dir="$PROJECT_ROOT/test-results/stress-$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$results_dir"
    
    # Start stress test environment
    info "Starting 10 servers for stress test..."
    
    if ! $DOCKER_COMPOSE -f docker-compose.yml -f docker-compose.stress-test.yml \
        --profile stress-test up -d \
        server-1 server-2 server-3 server-4 server-5 \
        server-6 server-7 server-8 server-9 server-10; then
        record_test_result "$test_name" "FAIL" "Failed to start stress test servers"
        return 1
    fi
    
    # Wait for servers to stabilize
    info "Waiting for servers to stabilize..."
    sleep 20
    
    # Check server health
    local healthy_servers=0
    for i in {1..10}; do
        if $DOCKER_COMPOSE ps "server-$i" | grep -q "Up"; then
            ((healthy_servers++))
        fi
    done
    
    info "Healthy servers: $healthy_servers/10"
    
    if [[ $healthy_servers -lt 8 ]]; then
        record_test_result "$test_name" "FAIL" "Only $healthy_servers/10 servers healthy (minimum 8 required)"
        $DOCKER_COMPOSE -f docker-compose.yml -f docker-compose.stress-test.yml down
        return 1
    fi
    
    # Run stress test
    info "Running stress test with $healthy_servers servers..."
    local stress_output="$results_dir/stress-output.log"
    
    # Build server list for healthy servers
    local server_list=""
    for i in {1..10}; do
        if $DOCKER_COMPOSE ps "server-$i" | grep -q "Up"; then
            if [[ -n "$server_list" ]]; then
                server_list="$server_list,"
            fi
            server_list="$server_list""server-$i:$((8078 + i * 2))"
        fi
    done
    
    if timeout 60 $DOCKER_COMPOSE run --rm \
        -e SPEEDTEST_SERVERS="$server_list" \
        -e SPEEDTEST_DURATION=10 \
        -e SPEEDTEST_PEERS=$healthy_servers \
        -e JSON_OUTPUT=true \
        client > "$stress_output" 2>&1; then
        
        # Analyze results
        local upload_speed download_speed
        upload_speed=$(grep -o '"aggregate_upload_mbps":[0-9.]*' "$stress_output" | cut -d: -f2 || echo "0")
        download_speed=$(grep -o '"aggregate_download_mbps":[0-9.]*' "$stress_output" | cut -d: -f2 || echo "0")
        
        if (( $(echo "$upload_speed > 1000" | bc -l) )) && (( $(echo "$download_speed > 1000" | bc -l) )); then
            record_test_result "$test_name" "PASS" "Upload: ${upload_speed}Mbps, Download: ${download_speed}Mbps"
        else
            record_test_result "$test_name" "PARTIAL" "Low performance - Upload: ${upload_speed}Mbps, Download: ${download_speed}Mbps"
        fi
    else
        record_test_result "$test_name" "FAIL" "Stress test execution failed"
    fi
    
    # Cleanup
    $DOCKER_COMPOSE -f docker-compose.yml -f docker-compose.stress-test.yml down
    
    log "Stress test completed, results in: $results_dir"
}

# Test 4: Container isolation and networking
test_container_networking() {
    section "Test 4: Container Networking and Isolation"
    
    cd "$DOCKER_DIR"
    
    local test_name="Container Networking Test"
    
    # Start basic environment
    $DOCKER_COMPOSE up -d server-1 server-2 >/dev/null 2>&1
    sleep 5
    
    local networking_tests_passed=0
    local total_networking_tests=0
    
    # Test 1: Container can reach servers by hostname
    ((total_networking_tests++))
    if $DOCKER_COMPOSE run --rm client ping -c 1 server-1 >/dev/null 2>&1; then
        ((networking_tests_passed++))
        info "✅ Hostname resolution: PASS"
    else
        warn "❌ Hostname resolution: FAIL"
    fi
    
    # Test 2: Network isolation (containers can't reach host directly)
    ((total_networking_tests++))
    if ! $DOCKER_COMPOSE run --rm client ping -c 1 -W 2 172.17.0.1 >/dev/null 2>&1; then
        ((networking_tests_passed++))
        info "✅ Network isolation: PASS"
    else
        warn "❌ Network isolation: FAIL (containers can reach Docker host)"
    fi
    
    # Test 3: Custom subnet assignment
    ((total_networking_tests++))
    local client_ip
    client_ip=$($DOCKER_COMPOSE run --rm client hostname -i 2>/dev/null | tr -d '\r')
    if [[ "$client_ip" =~ ^172\.20\. ]]; then
        ((networking_tests_passed++))
        info "✅ Custom subnet (172.20.x.x): PASS - Client IP: $client_ip"
    else
        warn "❌ Custom subnet: FAIL - Client IP: $client_ip"
    fi
    
    # Test 4: Port connectivity
    ((total_networking_tests++))
    if $DOCKER_COMPOSE run --rm client nc -z server-1 8080 >/dev/null 2>&1; then
        ((networking_tests_passed++))
        info "✅ Port connectivity: PASS"
    else
        warn "❌ Port connectivity: FAIL"
    fi
    
    $DOCKER_COMPOSE down >/dev/null 2>&1
    
    if [[ $networking_tests_passed -eq $total_networking_tests ]]; then
        record_test_result "$test_name" "PASS" "All $total_networking_tests networking tests passed"
    else
        record_test_result "$test_name" "PARTIAL" "$networking_tests_passed/$total_networking_tests tests passed"
    fi
}

# Test 5: Traffic control validation
test_traffic_control() {
    section "Test 5: Traffic Control Validation"
    
    cd "$DOCKER_DIR"
    
    local test_name="Traffic Control Test"
    
    # Test traffic control script functionality
    info "Testing traffic control scripts..."
    
    local tc_tests_passed=0
    local total_tc_tests=0
    
    # Test 1: Script execution without errors
    ((total_tc_tests++))
    if docker run --rm --cap-add NET_ADMIN speedtest-server:latest \
        /app/scripts/traffic-control.sh presets >/dev/null 2>&1; then
        ((tc_tests_passed++))
        info "✅ Traffic control script execution: PASS"
    else
        warn "❌ Traffic control script execution: FAIL"
    fi
    
    # Test 2: Bandwidth limiting (functional test)
    ((total_tc_tests++))
    # Start server with bandwidth limit
    BANDWIDTH_LIMIT="10mbit" $DOCKER_COMPOSE up -d server-1 >/dev/null 2>&1
    sleep 5
    
    if $DOCKER_COMPOSE exec server-1 /app/scripts/traffic-control.sh show 2>/dev/null | grep -q "10Mbit"; then
        ((tc_tests_passed++))
        info "✅ Bandwidth limiting configuration: PASS"
    else
        warn "❌ Bandwidth limiting configuration: FAIL"
    fi
    
    $DOCKER_COMPOSE down >/dev/null 2>&1
    
    if [[ $tc_tests_passed -eq $total_tc_tests ]]; then
        record_test_result "$test_name" "PASS" "All $total_tc_tests traffic control tests passed"
    else
        record_test_result "$test_name" "PARTIAL" "$tc_tests_passed/$total_tc_tests tests passed"
    fi
}

# Test 6: Container resource limits and health checks
test_container_health() {
    section "Test 6: Container Health and Resource Management"
    
    cd "$DOCKER_DIR"
    
    local test_name="Container Health Test"
    
    # Start environment
    $DOCKER_COMPOSE up -d server-1 >/dev/null 2>&1
    sleep 10
    
    local health_tests_passed=0
    local total_health_tests=0
    
    # Test 1: Health check endpoint
    ((total_health_tests++))
    if $DOCKER_COMPOSE exec server-1 curl -f http://localhost:9080/health >/dev/null 2>&1; then
        ((health_tests_passed++))
        info "✅ Health check endpoint: PASS"
    else
        warn "❌ Health check endpoint: FAIL"
    fi
    
    # Test 2: Container resource usage
    ((total_health_tests++))
    local memory_usage
    memory_usage=$(docker stats --no-stream --format "{{.MemUsage}}" speedtest-server-1 2>/dev/null || echo "unknown")
    if [[ "$memory_usage" != "unknown" ]]; then
        ((health_tests_passed++))
        info "✅ Resource monitoring: PASS - Memory: $memory_usage"
    else
        warn "❌ Resource monitoring: FAIL"
    fi
    
    # Test 3: Log output
    ((total_health_tests++))
    if $DOCKER_COMPOSE logs server-1 2>/dev/null | grep -q "Speedtest Server starting"; then
        ((health_tests_passed++))
        info "✅ Log output: PASS"
    else
        warn "❌ Log output: FAIL"
    fi
    
    $DOCKER_COMPOSE down >/dev/null 2>&1
    
    if [[ $health_tests_passed -eq $total_health_tests ]]; then
        record_test_result "$test_name" "PASS" "All $total_health_tests health tests passed"
    else
        record_test_result "$test_name" "PARTIAL" "$health_tests_passed/$total_health_tests tests passed"
    fi
}

# Generate test report
generate_report() {
    section "Test Report"
    
    local total_tests=$((TESTS_PASSED + TESTS_FAILED))
    local success_rate=0
    
    if [[ $total_tests -gt 0 ]]; then
        success_rate=$(( (TESTS_PASSED * 100) / total_tests ))
    fi
    
    echo ""
    echo "======================================"
    echo "Docker Integration Test Results"
    echo "======================================"
    echo "Total Tests: $total_tests"
    echo "Passed: $TESTS_PASSED"
    echo "Failed: $TESTS_FAILED"
    echo "Success Rate: ${success_rate}%"
    echo ""
    
    if [[ $TESTS_FAILED -eq 0 ]]; then
        log "🎉 All tests passed! Docker integration is working correctly."
    else
        warn "⚠️  Some tests failed. Please review the results above."
    fi
    
    echo ""
    echo "Detailed Results:"
    echo "=================="
    for result in "${TEST_RESULTS[@]}"; do
        echo "  $result"
    done
    echo ""
    
    # Save report to file
    local report_file="$PROJECT_ROOT/test-results/docker-integration-report-$(date +%Y%m%d-%H%M%S).txt"
    mkdir -p "$(dirname "$report_file")"
    
    {
        echo "Docker Integration Test Report"
        echo "Generated: $(date)"
        echo "======================================"
        echo ""
        echo "Summary:"
        echo "  Total Tests: $total_tests"
        echo "  Passed: $TESTS_PASSED"
        echo "  Failed: $TESTS_FAILED"
        echo "  Success Rate: ${success_rate}%"
        echo ""
        echo "Detailed Results:"
        for result in "${TEST_RESULTS[@]}"; do
            echo "  $result"
        done
    } > "$report_file"
    
    info "Test report saved to: $report_file"
    
    return $TESTS_FAILED
}

# Main function
main() {
    local run_all=true
    local specific_test=""
    local cleanup_only=false
    
    # Parse arguments
    while [[ $# -gt 0 ]]; do
        case $1 in
            --test)
                specific_test="$2"
                run_all=false
                shift 2
                ;;
            --cleanup)
                cleanup_only=true
                shift
                ;;
            --help)
                show_help
                exit 0
                ;;
            *)
                warn "Unknown option: $1"
                shift
                ;;
        esac
    done
    
    if [[ "$cleanup_only" == "true" ]]; then
        cleanup_environment
        exit 0
    fi
    
    # Main test execution
    echo ""
    section "BitTorrent-like Speedtest Docker Integration Tests"
    echo "Starting comprehensive test suite..."
    echo ""
    
    # Prerequisites
    if ! check_prerequisites; then
        error "Prerequisites check failed"
        exit 1
    fi
    
    # Cleanup and build
    cleanup_environment
    if ! build_images; then
        error "Image build failed"
        exit 1
    fi
    
    # Run tests
    if [[ "$run_all" == "true" ]]; then
        test_basic_scenario
        test_network_conditions
        test_container_networking
        test_traffic_control
        test_container_health
        # Stress test is optional and takes longer
        if [[ "${INCLUDE_STRESS_TEST:-false}" == "true" ]]; then
            test_stress_scenario
        else
            info "Skipping stress test (set INCLUDE_STRESS_TEST=true to enable)"
        fi
    else
        case "$specific_test" in
            basic)
                test_basic_scenario
                ;;
            network)
                test_network_conditions
                ;;
            stress)
                test_stress_scenario
                ;;
            networking)
                test_container_networking
                ;;
            traffic)
                test_traffic_control
                ;;
            health)
                test_container_health
                ;;
            *)
                error "Unknown test: $specific_test"
                echo "Available tests: basic, network, stress, networking, traffic, health"
                exit 1
                ;;
        esac
    fi
    
    # Final cleanup
    cleanup_environment
    
    # Generate report and exit with appropriate code
    generate_report
}

# Help function
show_help() {
    cat << EOF
Docker Integration Test Suite

Usage: $0 [OPTIONS]

Options:
  --test TEST     Run specific test (basic, network, stress, networking, traffic, health)
  --cleanup       Clean up Docker environment and exit
  --help          Show this help message

Environment Variables:
  INCLUDE_STRESS_TEST=true    Include stress test in full run (default: false)

Examples:
  $0                          # Run all tests except stress test
  $0 --test basic            # Run only basic scenario test
  $0 --cleanup               # Clean up Docker environment
  INCLUDE_STRESS_TEST=true $0  # Run all tests including stress test

EOF
}

# Run main function if script is executed directly
if [[ "${BASH_SOURCE[0]}" == "${0}" ]]; then
    main "$@"
fi