# BitTorrent-like Multi-Peer Speedtest Client Makefile
# Builds unified speedtest client with all capabilities
# Legacy client source files are archived in legacy-clients/ directory

CXX = c++
CXXFLAGS = -std=c++14 -Wall -Wextra -O2 -pthread
TARGET = speedtest-client
SOURCE = multi_peer_simple.cpp

# Build unified speedtest client
$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET)

# Default target
all: $(TARGET)

# Clean build artifacts
clean:
	rm -f $(TARGET) *.o test-circuit-breaker test-error-classifier test-retry-policy test-graceful-degradation

# Remove legacy binaries (optional cleanup)
clean-legacy:
	rm -f download_test full_speedtest simple_download_test simple_test speedtest_proper upload_test multi_peer_simple

# Install client to system (optional)
install: $(TARGET)
	cp $(TARGET) /usr/local/bin/

# Uninstall from system (optional)  
uninstall:
	rm -f /usr/local/bin/$(TARGET)

# Development targets
debug: CXXFLAGS += -g -DDEBUG
debug: $(TARGET)

# Test compilation and execution targets
TEST_INCLUDES = -Iinclude -Isrc
TEST_LIBS = -pthread

# Individual test compilation
test-circuit-breaker: tests/error-handling/circuit-breaker.test.cpp src/error-handling/circuit-breaker.cpp src/test-framework.cpp
	$(CXX) $(CXXFLAGS) $(TEST_INCLUDES) $^ -o test-circuit-breaker $(TEST_LIBS)

test-error-classifier: tests/error-handling/error-classifier.test.cpp src/error-handling/error-classifier.cpp src/test-framework.cpp
	$(CXX) $(CXXFLAGS) $(TEST_INCLUDES) $^ -o test-error-classifier $(TEST_LIBS)

test-retry-policy: tests/error-handling/retry-policy.test.cpp src/error-handling/retry-policy.cpp src/error-handling/error-classifier.cpp src/test-framework.cpp
	$(CXX) $(CXXFLAGS) $(TEST_INCLUDES) $^ -o test-retry-policy $(TEST_LIBS)

test-graceful-degradation: tests/error-handling/graceful-degradation.test.cpp src/error-handling/graceful-degradation.cpp src/error-handling/circuit-breaker.cpp src/error-handling/error-classifier.cpp src/test-framework.cpp
	$(CXX) $(CXXFLAGS) $(TEST_INCLUDES) $^ -o test-graceful-degradation $(TEST_LIBS)

# Build all tests
build-tests: test-circuit-breaker test-error-classifier test-retry-policy test-graceful-degradation

# Run individual tests
run-circuit-breaker-test: test-circuit-breaker
	./test-circuit-breaker

run-error-classifier-test: test-error-classifier
	./test-error-classifier

run-retry-policy-test: test-retry-policy
	./test-retry-policy

run-graceful-degradation-test: test-graceful-degradation
	./test-graceful-degradation

# Run all error handling tests
run-tests: build-tests
	@echo "Running Error Handling Framework Tests..."
	@echo "========================================="
	@./test-circuit-breaker && echo "✅ Circuit Breaker tests passed" || echo "❌ Circuit Breaker tests failed"
	@./test-error-classifier && echo "✅ Error Classifier tests passed" || echo "❌ Error Classifier tests failed"
	@./test-retry-policy && echo "✅ Retry Policy tests passed" || echo "❌ Retry Policy tests failed"
	@./test-graceful-degradation && echo "✅ Graceful Degradation tests passed" || echo "❌ Graceful Degradation tests failed"
	@echo "========================================="

# Integration test targets
test-upload: $(TARGET)
	./$(TARGET) -u -p 1 -t 5

test-download: $(TARGET)
	./$(TARGET) -d -p 1 -t 5

test-bidirectional: $(TARGET)
	./$(TARGET) -b -p 1 -t 5

test-json: $(TARGET)
	./$(TARGET) -b -p 1 -t 3 --json

# Help target
help:
	@echo "Available targets:"
	@echo "  all (default)     - Build speedtest-client"
	@echo "  clean             - Remove build artifacts"
	@echo "  clean-legacy      - Remove old client binaries"
	@echo "  debug             - Build with debug symbols"
	@echo "  install           - Install to /usr/local/bin"
	@echo "  uninstall         - Remove from /usr/local/bin"
	@echo ""
	@echo "Unit Tests:"
	@echo "  build-tests       - Build all error handling tests"
	@echo "  run-tests         - Run all error handling tests"
	@echo "  run-circuit-breaker-test    - Run circuit breaker tests"
	@echo "  run-error-classifier-test   - Run error classifier tests"
	@echo "  run-retry-policy-test       - Run retry policy tests"
	@echo "  run-graceful-degradation-test - Run graceful degradation tests"
	@echo ""
	@echo "Integration Tests:"
	@echo "  test-upload       - Run upload test"
	@echo "  test-download     - Run download test"
	@echo "  test-bidirectional - Run bidirectional test"
	@echo "  test-json         - Run JSON output test"
	@echo "  help              - Show this help message"

.PHONY: all clean clean-legacy install uninstall debug build-tests run-tests run-circuit-breaker-test run-error-classifier-test run-retry-policy-test run-graceful-degradation-test test-upload test-download test-bidirectional test-json help