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
	rm -f $(TARGET) *.o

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

# Test targets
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
	@echo "  test-upload       - Run upload test"
	@echo "  test-download     - Run download test"
	@echo "  test-bidirectional - Run bidirectional test"
	@echo "  test-json         - Run JSON output test"
	@echo "  help              - Show this help message"

.PHONY: all clean clean-legacy install uninstall debug test-upload test-download test-bidirectional test-json help