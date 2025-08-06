# Client Tests Makefile
# Build all client tests for current architecture

# Compiler and flags
CXX = g++
CXXFLAGS = -std=c++14 -Wall -Wextra -Wpedantic -O2
DEBUG_FLAGS = -g -O0 -DDEBUG

# Directories
CLIENT_SRC_DIR = ../../client/src
CLIENT_INCLUDE_DIR = ../../client/include
TEST_DIR = .
BUILD_DIR = build
OBJ_DIR = $(BUILD_DIR)/obj
BIN_DIR = $(BUILD_DIR)/bin

# Include paths
INCLUDES = -I$(CLIENT_INCLUDE_DIR)

# System libraries
LIBS = -lpthread

# Platform specific settings
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
    CXXFLAGS += -stdlib=libc++
endif

# Error handling source files (these exist)
ERROR_HANDLING_SOURCES = $(CLIENT_SRC_DIR)/error-handling/circuit-breaker.cpp \
                        $(CLIENT_SRC_DIR)/error-handling/error-classifier.cpp \
                        $(CLIENT_SRC_DIR)/error-handling/graceful-degradation.cpp \
                        $(CLIENT_SRC_DIR)/error-handling/retry-policy.cpp

# Core source files that exist
CORE_SOURCES = $(CLIENT_SRC_DIR)/control-protocol.cpp \
               $(CLIENT_SRC_DIR)/data-transfer-engine.cpp \
               $(CLIENT_SRC_DIR)/peer-manager.cpp \
               $(CLIENT_SRC_DIR)/peer-selection.cpp \
               $(CLIENT_SRC_DIR)/throughput-aggregator.cpp \
               $(CLIENT_SRC_DIR)/protocol-handler.cpp \
               $(CLIENT_SRC_DIR)/test-framework.cpp

# All source files
ALL_SOURCES = $(ERROR_HANDLING_SOURCES) $(CORE_SOURCES)

# Object files
ALL_OBJECTS = $(ALL_SOURCES:$(CLIENT_SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)

# Test executables - all converted to use our test framework
ERROR_HANDLING_TESTS = circuit-breaker-test circuit-breaker-simple-test error-classifier-test \
                      graceful-degradation-test retry-policy-test

CORE_TESTS = control-protocol-test data-transfer-engine-test peer-manager-test \
            peer-selection-test throughput-aggregator-test multi-peer-test

ALL_TESTS = $(ERROR_HANDLING_TESTS) $(CORE_TESTS)

# Test targets
ERROR_HANDLING_TARGETS = $(ERROR_HANDLING_TESTS:%=$(BIN_DIR)/%)
CORE_TARGETS = $(CORE_TESTS:%=$(BIN_DIR)/%)
ALL_TARGETS = $(ALL_TESTS:%=$(BIN_DIR)/%)

# Create directories
$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(OBJ_DIR): | $(BUILD_DIR)
	@mkdir -p $(OBJ_DIR) $(OBJ_DIR)/error-handling

$(BIN_DIR): | $(BUILD_DIR)
	@mkdir -p $(BIN_DIR)

# Compile source files
$(OBJ_DIR)/error-handling/%.o: $(CLIENT_SRC_DIR)/error-handling/%.cpp | $(OBJ_DIR)
	@echo "Compiling $<..."
	$(CXX) $(CXXFLAGS) -DTESTING_MODE $(INCLUDES) -c $< -o $@

$(OBJ_DIR)/%.o: $(CLIENT_SRC_DIR)/%.cpp | $(OBJ_DIR)
	@echo "Compiling $<..."
	$(CXX) $(CXXFLAGS) -DTESTING_MODE $(INCLUDES) -c $< -o $@

# Default target - build all working tests
all: error-handling-tests

# Build only error handling tests (which we know work)
error-handling-tests: $(ERROR_HANDLING_TARGETS)

# Build core tests (may need architecture updates)
core-tests: $(CORE_TARGETS)

# Build all tests
all-tests: $(ALL_TARGETS)

# Error handling test targets
$(BIN_DIR)/circuit-breaker-test: error-handling/circuit-breaker.test.cpp $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building circuit-breaker-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/circuit-breaker-simple-test: error-handling/circuit-breaker-simple.test.cpp $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building circuit-breaker-simple-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/error-classifier-test: error-handling/error-classifier.test.cpp $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building error-classifier-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/graceful-degradation-test: error-handling/graceful-degradation.test.cpp $(OBJ_DIR)/error-handling/graceful-degradation.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building graceful-degradation-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/graceful-degradation.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/retry-policy-test: error-handling/retry-policy.test.cpp $(OBJ_DIR)/error-handling/retry-policy.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building retry-policy-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/retry-policy.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

# Core test targets (may need updates)
$(BIN_DIR)/control-protocol-test: control-protocol.test.cpp $(OBJ_DIR)/control-protocol.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building control-protocol-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/control-protocol.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/data-transfer-engine-test: data-transfer-engine.test.cpp $(OBJ_DIR)/data-transfer-engine.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building data-transfer-engine-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/data-transfer-engine.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/peer-manager-test: peer-manager.test.cpp $(OBJ_DIR)/peer-manager.o $(OBJ_DIR)/control-protocol.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building peer-manager-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/peer-manager.o $(OBJ_DIR)/control-protocol.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/peer-selection-test: peer-selection.test.cpp $(OBJ_DIR)/peer-selection.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building peer-selection-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/peer-selection.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/throughput-aggregator-test: throughput-aggregator.test.cpp $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building throughput-aggregator-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/multi-peer-test: multi-peer.test.cpp $(ALL_OBJECTS) | $(BIN_DIR)
	@echo "Building multi-peer-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(ALL_OBJECTS) -o $@ $(LIBS)

# Updated error handling tests (converted from Google Test)
$(BIN_DIR)/error-classifier-test: error-handling/error-classifier.test.cpp $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building error-classifier-test (converted)..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/graceful-degradation-test: error-handling/graceful-degradation.test.cpp $(OBJ_DIR)/error-handling/graceful-degradation.o $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building graceful-degradation-test (converted)..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/graceful-degradation.o $(OBJ_DIR)/error-handling/circuit-breaker.o $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/retry-policy-test: error-handling/retry-policy.test.cpp $(OBJ_DIR)/error-handling/retry-policy.o $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building retry-policy-test (converted)..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/error-handling/retry-policy.o $(OBJ_DIR)/error-handling/error-classifier.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

# Core component tests
$(BIN_DIR)/data-transfer-engine-test: data-transfer-engine.test.cpp $(OBJ_DIR)/data-transfer-engine.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building data-transfer-engine-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/data-transfer-engine.o $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/throughput-aggregator-test: throughput-aggregator.test.cpp $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building throughput-aggregator-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/throughput-aggregator.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/peer-manager-test: peer-manager.test.cpp $(OBJ_DIR)/peer-manager.o $(OBJ_DIR)/common.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building peer-manager-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/peer-manager.o $(OBJ_DIR)/common.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(BIN_DIR)/peer-selection-test: peer-selection.test.cpp $(OBJ_DIR)/peer-selection.o $(OBJ_DIR)/common.o $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building peer-selection-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/peer-selection.o $(OBJ_DIR)/common.o $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

$(OBJ_DIR)/common.o: $(CLIENT_SRC_DIR)/common.cpp | $(OBJ_DIR)
	@echo "Compiling $(CLIENT_SRC_DIR)/common.cpp..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $(CLIENT_SRC_DIR)/common.cpp -o $@

$(BIN_DIR)/multi-peer-test: multi-peer.test.cpp $(OBJ_DIR)/test-framework.o | $(BIN_DIR)
	@echo "Building multi-peer-test..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) $< $(OBJ_DIR)/test-framework.o -o $@ $(LIBS)

# Run tests
run-error-handling-tests: error-handling-tests
	@echo "Running error handling tests..."
	@for test in $(ERROR_HANDLING_TARGETS); do \
		if [ -f $$test ]; then \
			echo "Running $$test..."; \
			$$test; \
		fi; \
	done

run-core-tests: core-tests
	@echo "Running core tests..."
	@for test in $(CORE_TARGETS); do \
		if [ -f $$test ]; then \
			echo "Running $$test..."; \
			$$test; \
		fi; \
	done

run-all-tests: all-tests
	@echo "Running all tests..."
	@for test in $(ALL_TARGETS); do \
		if [ -f $$test ]; then \
			echo "Running $$test..."; \
			$$test; \
		fi; \
	done

# Clean
clean:
	@echo "Cleaning..."
	rm -rf $(BUILD_DIR)

# Help
help:
	@echo "Client Tests Makefile"
	@echo "===================="
	@echo "Targets:"
	@echo "  all                    - Build error handling tests (working)"
	@echo "  error-handling-tests   - Build error handling tests"  
	@echo "  core-tests            - Build core component tests"
	@echo "  all-tests             - Build all tests"
	@echo "  run-error-handling-tests - Run error handling tests"
	@echo "  run-core-tests        - Run core tests"  
	@echo "  run-all-tests         - Run all tests"
	@echo "  clean                 - Clean build artifacts"

# Phony targets
.PHONY: all error-handling-tests core-tests all-tests run-error-handling-tests run-core-tests run-all-tests clean help

.DEFAULT_GOAL := all