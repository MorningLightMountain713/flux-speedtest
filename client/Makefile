# BitTorrent-like Speedtest Client Makefile
# C++14 Standard Compliant

# Compiler and flags
CXX = g++
CXXFLAGS = -std=c++14 -Wall -Wextra -Wpedantic -O2
DEBUG_FLAGS = -g -O0 -DDEBUG
RELEASE_FLAGS = -O3 -DNDEBUG

# Directories
SRC_DIR = src
INCLUDE_DIR = include
TEST_DIR = tests
BUILD_DIR = build
OBJ_DIR = $(BUILD_DIR)/obj
BIN_DIR = $(BUILD_DIR)/bin
LIB_DIR = $(BUILD_DIR)/lib

# Target executable
TARGET = $(BIN_DIR)/speedtest-client
TEST_TARGET = $(BIN_DIR)/unit_tests
DATA_PLANE_TEST_TARGET = $(BIN_DIR)/data-plane-test

# Source files
SOURCES = $(wildcard $(SRC_DIR)/*.cpp)
TEST_SOURCES = $(wildcard $(TEST_DIR)/*.cpp)

# Object files  
OBJECTS = $(SOURCES:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
TEST_OBJECTS = $(TEST_SOURCES:$(TEST_DIR)/%.cpp=$(OBJ_DIR)/test_%.o)

# Main executable objects (exclude test-main and data-plane-test)
MAIN_OBJECTS = $(filter-out $(OBJ_DIR)/test-main.o $(OBJ_DIR)/data-plane-test.o, $(OBJECTS))

# Data plane test objects (exclude test-main and peer-manager which has its own main)
DATA_PLANE_TEST_OBJECTS = $(filter-out $(OBJ_DIR)/test-main.o $(OBJ_DIR)/peer-manager.o, $(OBJECTS))

# Library object files (exclude test-main, but include peer-manager for tests)
LIB_OBJECTS = $(filter-out $(OBJ_DIR)/test-main.o, $(OBJECTS))

# Include paths
INCLUDES = -I$(INCLUDE_DIR)

# System libraries
LIBS = -lpthread

# Custom test framework (C++14 compatible)
TEST_MAIN_OBJ = $(OBJ_DIR)/test-main.o

# Platform specific settings
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
    # macOS specific flags
    CXXFLAGS += -stdlib=libc++
endif

# Default target
all: $(TARGET)

# Release build
release: CXXFLAGS += $(RELEASE_FLAGS)
release: $(TARGET)

# Debug build
debug: CXXFLAGS += $(DEBUG_FLAGS)
debug: $(TARGET)

# Create directories
$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(OBJ_DIR): | $(BUILD_DIR)
	@mkdir -p $(OBJ_DIR)

$(BIN_DIR): | $(BUILD_DIR)
	@mkdir -p $(BIN_DIR)

$(LIB_DIR): | $(BUILD_DIR)
	@mkdir -p $(LIB_DIR)

# Compile source files
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp | $(OBJ_DIR)
	@echo "Compiling $<..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

# Compile test files
$(OBJ_DIR)/test_%.o: $(TEST_DIR)/%.cpp | $(OBJ_DIR)
	@echo "Compiling test $<..."
	$(CXX) $(CXXFLAGS) -DTESTING_MODE $(INCLUDES) -c $< -o $@

# Link main executable
$(TARGET): $(MAIN_OBJECTS) | $(BIN_DIR)
	@echo "Linking $(TARGET)..."
	$(CXX) $(CXXFLAGS) $(MAIN_OBJECTS) -o $@ $(LIBS)

# Create static library (without main function)
lib: $(LIB_DIR)/libspeedtest.a

$(LIB_DIR)/libspeedtest.a: $(LIB_OBJECTS) | $(LIB_DIR)
	@echo "Creating static library..."
	ar rcs $@ $(LIB_OBJECTS)

# Test-specific object files (compiled with TESTING_MODE)
TEST_LIB_OBJECTS = $(SOURCES:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/test_lib_%.o)
TEST_LIB_OBJECTS_FILTERED = $(filter-out $(OBJ_DIR)/test_lib_test-main.o $(OBJ_DIR)/test_lib_data-plane-test.o, $(TEST_LIB_OBJECTS))

# Compile library files for testing (with TESTING_MODE)
$(OBJ_DIR)/test_lib_%.o: $(SRC_DIR)/%.cpp | $(OBJ_DIR)
	@echo "Compiling library for test $<..."
	$(CXX) $(CXXFLAGS) -DTESTING_MODE $(INCLUDES) -c $< -o $@

# Build tests (custom C++14 compatible framework) 
test: $(TEST_TARGET)

$(TEST_TARGET): $(TEST_LIB_OBJECTS_FILTERED) $(TEST_OBJECTS) $(TEST_MAIN_OBJ) | $(BIN_DIR)
	@echo "Linking test executable..."
	$(CXX) $(CXXFLAGS) $(TEST_LIB_OBJECTS_FILTERED) $(TEST_OBJECTS) $(TEST_MAIN_OBJ) -o $@ $(LIBS)

# Run tests
run-tests: $(TEST_TARGET)
	@echo "Running unit tests..."
	./$(TEST_TARGET)

# Build data plane test
data-plane-test: $(DATA_PLANE_TEST_TARGET)

$(DATA_PLANE_TEST_TARGET): $(DATA_PLANE_TEST_OBJECTS) | $(BIN_DIR)
	@echo "Linking data plane test..."
	$(CXX) $(CXXFLAGS) $(DATA_PLANE_TEST_OBJECTS) -o $@ $(LIBS)

# Run data plane test
run-data-plane-test: $(DATA_PLANE_TEST_TARGET)
	@echo "Running data plane test..."
	./$(DATA_PLANE_TEST_TARGET)

# Multi-peer test target
MULTI_PEER_TEST_TARGET = $(BIN_DIR)/multi-peer-test
MULTI_PEER_TEST_OBJ = $(OBJ_DIR)/test_multi-peer.o

multi-peer-test: $(MULTI_PEER_TEST_TARGET)

$(MULTI_PEER_TEST_TARGET): $(TEST_LIB_OBJECTS_FILTERED) $(MULTI_PEER_TEST_OBJ) | $(BIN_DIR)
	@echo "Linking multi-peer test..."
	$(CXX) $(CXXFLAGS) $(TEST_LIB_OBJECTS_FILTERED) $(MULTI_PEER_TEST_OBJ) -o $@ $(LIBS)

run-multi-peer-test: $(MULTI_PEER_TEST_TARGET)
	@echo "Running multi-peer tests..."
	./$(MULTI_PEER_TEST_TARGET)

# New speedtest client v4
SPEEDTEST_CLIENT_V4_TARGET = $(BIN_DIR)/speedtest-client-v4
SPEEDTEST_CLIENT_V4_OBJECTS = $(filter-out $(OBJ_DIR)/test-main.o $(OBJ_DIR)/data-plane-test.o, $(OBJECTS))

speedtest-client-v4: $(SPEEDTEST_CLIENT_V4_TARGET)

$(SPEEDTEST_CLIENT_V4_TARGET): $(SPEEDTEST_CLIENT_V4_OBJECTS) $(OBJ_DIR)/speedtest_client.o $(OBJ_DIR)/peer-manager-lib.o | $(BIN_DIR)
	@echo "Linking speedtest client v4..."
	$(CXX) $(CXXFLAGS) $(filter-out $(OBJ_DIR)/peer-manager.o, $(SPEEDTEST_CLIENT_V4_OBJECTS)) $(OBJ_DIR)/peer-manager-lib.o $(OBJ_DIR)/speedtest_client.o -o $@ $(LIBS)

# Compile peer-manager for library use (without main function)
$(OBJ_DIR)/peer-manager-lib.o: $(SRC_DIR)/peer-manager.cpp | $(OBJ_DIR)
	@echo "Compiling peer-manager (library mode)..."
	$(CXX) $(CXXFLAGS) -DPEER_MANAGER_LIBRARY_MODE $(INCLUDES) -c $< -o $@

# Compile speedtest client main
$(OBJ_DIR)/speedtest_client.o: speedtest_client.cpp | $(OBJ_DIR)
	@echo "Compiling speedtest_client.cpp..."
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

# Run speedtest client v4
run-speedtest-v4: $(SPEEDTEST_CLIENT_V4_TARGET)
	@echo "Running speedtest client v4..."
	./$(SPEEDTEST_CLIENT_V4_TARGET)

# Run the client
run: $(TARGET)
	@echo "Running speedtest client..."
	./$(TARGET)

# Run with server
run-with-server: $(TARGET)
	@echo "Starting server in background..."
	@cd ../server && node src/connection-manager.js &
	@sleep 2
	@echo "Running client..."
	./$(TARGET)
	@echo "Stopping server..."
	@pkill -f "node.*connection-manager.js" || true

# Run data plane test with server
run-data-plane-test-with-server: $(DATA_PLANE_TEST_TARGET)
	@echo "Starting server in background..."
	@cd ../server && node src/connection-manager.js &
	@sleep 3
	@echo "Running data plane test..."
	./$(DATA_PLANE_TEST_TARGET)
	@echo "Stopping server..."
	@pkill -f "node.*connection-manager.js" || true

# Check C++14 compliance
check-cpp14:
	@echo "Checking C++14 compliance..."
	$(CXX) -std=c++14 -fsyntax-only $(INCLUDES) $(SOURCES)
	@echo "C++14 compliance check passed!"

# Format code (if clang-format is available)
format:
	@echo "Formatting code..."
	@command -v clang-format >/dev/null 2>&1 && \
		find $(SRC_DIR) $(INCLUDE_DIR) $(TEST_DIR) -name "*.cpp" -o -name "*.h" | \
		xargs clang-format -i -style="{BasedOnStyle: Google, IndentWidth: 4, ColumnLimit: 100}" || \
		echo "clang-format not found, skipping formatting"

# Static analysis (if cppcheck is available)
analyze:
	@echo "Running static analysis..."
	@command -v cppcheck >/dev/null 2>&1 && \
		cppcheck --enable=all --std=c++14 --inconclusive \
		--suppress=missingIncludeSystem $(INCLUDES) $(SRC_DIR) || \
		echo "cppcheck not found, skipping analysis"

# Memory check (if valgrind is available)
memcheck: debug
	@echo "Running memory check..."
	@command -v valgrind >/dev/null 2>&1 && \
		valgrind --tool=memcheck --leak-check=full --show-leak-kinds=all \
		--track-origins=yes --verbose $(TARGET) || \
		echo "valgrind not found, skipping memory check"

# Install (copy to system path)
install: $(TARGET)
	@echo "Installing speedtest-client..."
	@sudo cp $(TARGET) /usr/local/bin/ || cp $(TARGET) ~/bin/
	@echo "Installation complete!"

# Uninstall
uninstall:
	@echo "Uninstalling speedtest-client..."
	@sudo rm -f /usr/local/bin/speedtest-client || rm -f ~/bin/speedtest-client
	@echo "Uninstallation complete!"

# Generate documentation (if doxygen is available)
docs:
	@echo "Generating documentation..."
	@command -v doxygen >/dev/null 2>&1 && \
		doxygen Doxyfile || \
		echo "doxygen not found, skipping documentation generation"

# Show dependencies
deps:
	@echo "Source files:"
	@echo $(SOURCES)
	@echo ""
	@echo "Object files:"
	@echo $(OBJECTS)
	@echo ""
	@echo "Include directories:"
	@echo $(INCLUDES)

# Show build information
info:
	@echo "Compiler: $(CXX)"
	@echo "C++ Standard: C++14"
	@echo "Flags: $(CXXFLAGS)"
	@echo "Libraries: $(LIBS)"
	@echo "Target: $(TARGET)"
	@echo "Platform: $(UNAME_S)"

# Clean build artifacts
clean:
	@echo "Cleaning build artifacts..."
	rm -rf $(BUILD_DIR)

# Clean and rebuild
rebuild: clean all

# Help target
help:
	@echo "BitTorrent-like Speedtest Client Makefile"
	@echo "========================================="
	@echo ""
	@echo "Targets:"
	@echo "  all              - Build the client (default)"
	@echo "  release          - Build optimized release version"
	@echo "  debug            - Build debug version with symbols"
	@echo "  lib              - Create static library"
	@echo "  test             - Build unit tests"
	@echo "  run-tests        - Build and run unit tests"
	@echo "  run              - Build and run the client"
	@echo "  run-with-server  - Start server and run client"
	@echo "  check-cpp14      - Check C++14 standard compliance"
	@echo "  format           - Format code with clang-format"
	@echo "  analyze          - Run static analysis with cppcheck"
	@echo "  memcheck         - Run memory check with valgrind"
	@echo "  install          - Install to system path"
	@echo "  uninstall        - Remove from system path"
	@echo "  docs             - Generate documentation"
	@echo "  deps             - Show build dependencies"
	@echo "  info             - Show build information"
	@echo "  clean            - Remove build artifacts"
	@echo "  rebuild          - Clean and rebuild"
	@echo "  help             - Show this help message"
	@echo ""
	@echo "Examples:"
	@echo "  make                    # Build client"
	@echo "  make debug              # Build debug version"
	@echo "  make run                # Build and run client"
	@echo "  make run-with-server    # Start server and run client"
	@echo "  make test run-tests     # Build and run tests"
	@echo "  make clean all          # Clean rebuild"

# Phony targets
.PHONY: all release debug lib test run-tests run run-with-server check-cpp14 format analyze memcheck install uninstall docs deps info clean rebuild help

# Default target
.DEFAULT_GOAL := all