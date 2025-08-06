# Test Organization

This directory contains all tests organized by component:

## Structure

```
tests/
├── client/              # C++ client tests
│   ├── *.test.cpp       # Individual component tests  
│   ├── error-handling/  # Error handling tests
│   ├── test-circuit-breaker        # Circuit breaker test executable
│   └── test-circuit-breaker-simple # Simple circuit breaker test executable
└── server/              # Node.js server tests
    ├── *.test.js        # Jest test files
    └── *-updated.test.js # Updated test files matching new architecture
```

## Running Tests

### All Tests
```bash
./run_tests.sh
```

### Client Tests Only
```bash
./tests/client/test-circuit-breaker-simple
```

### Server Tests Only
```bash
cd server && npm test
```

### Specific Server Test File
```bash
cd server && npm test -- tests/control-plane-server-updated.test.js
```

## Test Counts

### ✅ Currently Passing
- **Client Tests**: 30 tests (12 error classifier, 7+7 circuit breaker, 4 control protocol)
- **Server Tests**: 35 tests (8 control plane, 19 data plane, 8 integration)  
- **Total Verified**: 65 tests

### 🔧 Tests with API Incompatibilities (Need Rewrite)
- **Graceful Degradation Test**: Major API mismatches with current implementation
- **Retry Policy Test**: Template and method signature mismatches
- **Other Tests**: Some remaining tests need dependency resolution

## Test Files

### Client Tests (tests/client/)
- `build/bin/error-classifier-test` - ✅ **12 TESTS PASSING** (Fixed API mismatches + explicit registration)
- `build/bin/circuit-breaker-test` - ✅ **7 TESTS PASSING** (Fixed with explicit registration)
- `build/bin/control-protocol-test` - ✅ **4 TESTS PASSING** (Fixed with explicit registration)
- `build/bin/circuit-breaker-simple-test` - ✅ **7 TESTS PASSING** (Working from start)
- `error-handling/graceful-degradation.test.cpp` - ⚠️ Major API incompatibilities
- `error-handling/retry-policy.test.cpp` - ⚠️ Major API incompatibilities

### Server Tests (tests/server/)
- `control-plane-server-updated.test.js` - Control plane protocol tests (8 tests)
- `data-plane-server-updated.test.js` - Data plane functionality tests (19 tests) 
- `simple-integration.test.js` - Integration tests (8 tests)

## Build System

### Client Test Building
```bash
cd tests/client
make clean && make error-handling-tests  # Build working tests
make core-tests                          # Build core component tests (some have issues)
```

### Test Execution Status
- ✅ **Working**: 30 client tests passing (error classifier, circuit breakers, control protocol)
- ✅ **Test Framework Issue SOLVED**: Explicit registration implemented successfully
- ⚠️ **API Incompatibilities**: 2 test files need complete rewrites for current API