# BitTorrent-like Speedtest Framework - Docker Makefile
# Comprehensive Docker environment management

.PHONY: help build up down logs test clean rebuild status health

# Default target
.DEFAULT_GOAL := help

# Configuration
COMPOSE_FILE := docker-compose.yml
STRESS_COMPOSE_FILE := docker-compose.stress-test.yml
PROJECT_NAME := speedtest
BUILD_ARGS := --no-cache

# Docker Compose command detection
DOCKER_COMPOSE := $(shell command -v docker-compose 2>/dev/null || echo "docker compose")

# Colors for output
GREEN := \033[0;32m
YELLOW := \033[1;33m
RED := \033[0;31m
NC := \033[0m

# Help target
help:
	@echo "BitTorrent-like Speedtest Framework - Docker Environment"
	@echo "========================================================"
	@echo ""
	@echo "$(GREEN)Build Commands:$(NC)"
	@echo "  build          - Build all Docker images"
	@echo "  build-client   - Build only client image"
	@echo "  build-server   - Build only server image"
	@echo "  rebuild        - Clean build all images"
	@echo ""
	@echo "$(GREEN)Environment Commands:$(NC)"
	@echo "  up             - Start basic environment (3 servers)"
	@echo "  up-stress      - Start stress test environment (10+ servers)"
	@echo "  up-monitoring  - Start with monitoring services"
	@echo "  down           - Stop and remove all containers"
	@echo "  restart        - Restart all services"
	@echo ""
	@echo "$(GREEN)Testing Commands:$(NC)"
	@echo "  test           - Run comprehensive test suite"
	@echo "  test-basic     - Run basic 3-server test"
	@echo "  test-stress    - Run 10-server stress test"
	@echo "  test-network   - Test network conditions"
	@echo "  run-client     - Run client with default settings"
	@echo ""
	@echo "$(GREEN)Monitoring Commands:$(NC)"
	@echo "  status         - Show container status"
	@echo "  health         - Check container health"
	@echo "  logs           - Show all container logs"
	@echo "  logs-client    - Show client logs"
	@echo "  logs-server    - Show server logs"
	@echo "  stats          - Show resource usage"
	@echo ""
	@echo "$(GREEN)Maintenance Commands:$(NC)"
	@echo "  clean          - Remove containers, networks, and volumes"
	@echo "  clean-all      - Remove everything including images"
	@echo "  update         - Pull base images and rebuild"
	@echo "  validate       - Validate Docker configuration"
	@echo ""
	@echo "$(GREEN)Configuration:$(NC)"
	@echo "  config         - Show Docker Compose configuration"
	@echo "  env            - Show environment variables"
	@echo ""
	@echo "$(GREEN)Examples:$(NC)"
	@echo "  make build up                    # Build and start basic environment"
	@echo "  make test                        # Run full test suite"
	@echo "  SPEEDTEST_DURATION=30 make run-client  # Run 30-second test"
	@echo "  make up-stress test-stress       # Stress test with 10+ servers"

# Build targets
build:
	@echo "$(GREEN)Building all Docker images...$(NC)"
	docker build $(BUILD_ARGS) -f Dockerfile.client -t speedtest-client:latest ..
	docker build $(BUILD_ARGS) -f Dockerfile.server -t speedtest-server:latest ..
	@echo "$(GREEN)Build completed successfully$(NC)"

build-client:
	@echo "$(GREEN)Building client image...$(NC)"
	docker build $(BUILD_ARGS) -f Dockerfile.client -t speedtest-client:latest ..

build-server:
	@echo "$(GREEN)Building server image...$(NC)"
	docker build $(BUILD_ARGS) -f Dockerfile.server -t speedtest-server:latest ..

rebuild: clean-images build

# Environment management
up:
	@echo "$(GREEN)Starting basic environment (3 servers)...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) up -d server-1 server-2 server-3
	@echo "$(GREEN)Environment started. Use 'make status' to check health$(NC)"

up-stress:
	@echo "$(GREEN)Starting stress test environment (10+ servers)...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) \
		--profile stress-test up -d \
		server-1 server-2 server-3 server-4 server-5 \
		server-6 server-7 server-8 server-9 server-10
	@echo "$(GREEN)Stress environment started$(NC)"

up-monitoring:
	@echo "$(GREEN)Starting environment with monitoring...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) --profile monitoring up -d

down:
	@echo "$(YELLOW)Stopping all services...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) \
		--profile default --profile stress-test --profile monitoring \
		down --remove-orphans
	@echo "$(GREEN)All services stopped$(NC)"

restart: down up

# Testing targets
test:
	@echo "$(GREEN)Running comprehensive test suite...$(NC)"
	chmod +x scripts/test-scenarios.sh
	./scripts/test-scenarios.sh

test-basic:
	@echo "$(GREEN)Running basic test scenario...$(NC)"
	chmod +x scripts/test-scenarios.sh
	./scripts/test-scenarios.sh --test basic

test-stress:
	@echo "$(GREEN)Running stress test scenario...$(NC)"
	chmod +x scripts/test-scenarios.sh
	./scripts/test-scenarios.sh --test stress

test-network:
	@echo "$(GREEN)Running network conditions test...$(NC)"
	chmod +x scripts/test-scenarios.sh
	./scripts/test-scenarios.sh --test network

run-client:
	@echo "$(GREEN)Running speedtest client...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) run --rm client

run-client-json:
	@echo "$(GREEN)Running speedtest client (JSON output)...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) run --rm -e JSON_OUTPUT=true client

# Monitoring targets
status:
	@echo "$(GREEN)Container Status:$(NC)"
	@$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) ps || true
	@echo ""
	@echo "$(GREEN)Network Status:$(NC)"
	@docker network ls | grep speedtest || echo "No speedtest networks found"

health:
	@echo "$(GREEN)Container Health Checks:$(NC)"
	@for container in $$(docker ps --format "{{.Names}}" | grep speedtest); do \
		echo -n "  $$container: "; \
		if docker exec $$container curl -f http://localhost:9080/health >/dev/null 2>&1; then \
			echo "$(GREEN)HEALTHY$(NC)"; \
		else \
			echo "$(RED)UNHEALTHY$(NC)"; \
		fi; \
	done

logs:
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) logs -f

logs-client:
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) logs -f client

logs-server:
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) logs -f server-1 server-2 server-3

stats:
	@echo "$(GREEN)Resource Usage:$(NC)"
	@docker stats --no-stream --format "table {{.Name}}\t{{.CPUPerc}}\t{{.MemUsage}}\t{{.NetIO}}" \
		$$(docker ps --format "{{.Names}}" | grep speedtest) 2>/dev/null || \
		echo "No speedtest containers running"

# Maintenance targets
clean:
	@echo "$(YELLOW)Cleaning up containers, networks, and volumes...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) \
		--profile default --profile stress-test --profile monitoring \
		down --remove-orphans --volumes
	docker system prune -f
	@echo "$(GREEN)Cleanup completed$(NC)"

clean-images:
	@echo "$(YELLOW)Removing speedtest Docker images...$(NC)"
	docker images | grep speedtest | awk '{print $$3}' | xargs docker rmi -f 2>/dev/null || true

clean-all: down clean-images
	@echo "$(YELLOW)Performing complete cleanup...$(NC)"
	docker network ls | grep speedtest | awk '{print $$1}' | xargs docker network rm 2>/dev/null || true
	docker volume ls | grep speedtest | awk '{print $$2}' | xargs docker volume rm 2>/dev/null || true
	docker system prune -af --volumes
	@echo "$(GREEN)Complete cleanup finished$(NC)"

update:
	@echo "$(GREEN)Updating base images and rebuilding...$(NC)"
	docker pull alpine:3.18
	docker pull node:18-alpine
	$(MAKE) rebuild

validate:
	@echo "$(GREEN)Validating Docker configuration...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) config
	@if [ -f $(STRESS_COMPOSE_FILE) ]; then \
		echo "Validating stress test configuration..."; \
		$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) -f $(STRESS_COMPOSE_FILE) config; \
	fi
	@echo "$(GREEN)Configuration validation completed$(NC)"

# Configuration targets
config:
	@echo "$(GREEN)Docker Compose Configuration:$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) config

env:
	@echo "$(GREEN)Environment Variables:$(NC)"
	@env | grep -E "(SPEEDTEST_|DOCKER_|COMPOSE_)" | sort || echo "No speedtest environment variables set"

# Development targets
dev-build:
	@echo "$(GREEN)Building development images...$(NC)"
	docker build -f Dockerfile.client -t speedtest-client:dev ..
	docker build -f Dockerfile.server -t speedtest-server:dev ..

dev-up:
	@echo "$(GREEN)Starting development environment...$(NC)"
	DEVELOPMENT_MODE=true $(DOCKER_COMPOSE) -f $(COMPOSE_FILE) up -d
	@echo "$(GREEN)Development environment started with debug ports exposed$(NC)"

# Interactive targets
shell-client:
	@echo "$(GREEN)Starting interactive client shell...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) run --rm client /bin/bash

shell-server:
	@echo "$(GREEN)Starting interactive server shell...$(NC)"
	$(DOCKER_COMPOSE) -f $(COMPOSE_FILE) run --rm server-1 /bin/bash

# Benchmark targets
benchmark:
	@echo "$(GREEN)Running performance benchmark...$(NC)"
	$(MAKE) up
	@sleep 10
	time $(MAKE) run-client-json
	$(MAKE) down

benchmark-stress:
	@echo "$(GREEN)Running stress test benchmark...$(NC)"
	$(MAKE) up-stress
	@sleep 20
	time $(DOCKER_COMPOSE) run --rm \
		-e SPEEDTEST_DURATION=30 \
		-e SPEEDTEST_PEERS=10 \
		-e JSON_OUTPUT=true \
		client
	$(MAKE) down

# Network testing targets
test-bandwidth:
	@echo "$(GREEN)Testing bandwidth limiting...$(NC)"
	BANDWIDTH_LIMIT=100mbit $(MAKE) up
	@sleep 5
	$(MAKE) run-client
	$(MAKE) down

test-latency:
	@echo "$(GREEN)Testing latency simulation...$(NC)"
	LATENCY_MS=100 $(MAKE) up
	@sleep 5
	$(MAKE) run-client
	$(MAKE) down

test-packet-loss:
	@echo "$(GREEN)Testing packet loss simulation...$(NC)"
	PACKET_LOSS=1 $(MAKE) up
	@sleep 5
	$(MAKE) run-client
	$(MAKE) down

# Quick start targets
quickstart: build up
	@echo "$(GREEN)Quick start complete! Environment is ready.$(NC)"
	@echo "Use '$(YELLOW)make run-client$(NC)' to run a speedtest"
	@echo "Use '$(YELLOW)make status$(NC)' to check container health"
	@echo "Use '$(YELLOW)make logs$(NC)' to view logs"
	@echo "Use '$(YELLOW)make down$(NC)' to stop the environment"

demo:
	@echo "$(GREEN)Starting demo environment...$(NC)"
	$(MAKE) up
	@sleep 10
	@echo "$(GREEN)Running demo speedtest...$(NC)"
	$(MAKE) run-client-json
	@echo "$(GREEN)Demo completed. Use '$(YELLOW)make down$(NC)' to cleanup$(NC)"

# Install system dependencies (Ubuntu/Debian)
install-deps:
	@echo "$(GREEN)Installing system dependencies...$(NC)"
	@if command -v apt-get >/dev/null 2>&1; then \
		sudo apt-get update && \
		sudo apt-get install -y docker.io docker-compose make curl; \
	elif command -v yum >/dev/null 2>&1; then \
		sudo yum install -y docker docker-compose make curl; \
	else \
		echo "$(RED)Please install Docker and docker-compose manually$(NC)"; \
		exit 1; \
	fi
	@echo "$(GREEN)Dependencies installed$(NC)"