// Comprehensive Unit Tests for Error Classifier
#include "../../include/error-handling/error-classifier.h"
#include "../../include/test-framework.h"
#include <stdexcept>
#include <thread>

using namespace speedtest::resilience;
using namespace speedtest::test;

class ErrorClassifierTest : public TestFixture {
public:
    void SetUp() override {
        classifier = std::make_shared<ErrorClassifier>();
        aggregator = std::make_shared<ErrorAggregator>();
    }
    
    void TearDown() override {
        classifier.reset();
        aggregator.reset();
    }
    
protected:
    std::shared_ptr<ErrorClassifier> classifier;
    std::shared_ptr<ErrorAggregator> aggregator;
};

// Test error classification from exception
TEST_F(ErrorClassifierTest, ClassifyFromException) {
    std::runtime_error ex("Connection refused");
    auto error = classifier->classify(ex);
    
    ASSERT_EQ(error.code, ErrorCode::CONNECTION_REFUSED);
    ASSERT_EQ(error.category, ErrorCategory::NETWORK);
    ASSERT_EQ(error.severity, ErrorSeverity::ERROR);
    ASSERT_EQ(error.recovery_action, RecoveryAction::RETRY_WITH_DIFFERENT_PEER);
    ASSERT_FALSE(error.message.empty());
}

// Test error classification from string
TEST_F(ErrorClassifierTest, ClassifyFromString) {
    auto error = classifier->classify("Connection timed out while connecting to server");
    
    ASSERT_EQ(error.code, ErrorCode::CONNECTION_TIMEOUT);
    ASSERT_EQ(error.category, ErrorCategory::NETWORK);
    ASSERT_EQ(error.severity, ErrorSeverity::WARNING);
    ASSERT_EQ(error.recovery_action, RecoveryAction::RETRY_WITH_BACKOFF);
}

// Test classification with specific error code
TEST_F(ErrorClassifierTest, ClassifyWithSpecificCode) {
    auto error = classifier->classify(ErrorCode::OUT_OF_MEMORY, "System ran out of memory");
    
    ASSERT_EQ(error.code, ErrorCode::OUT_OF_MEMORY);
    ASSERT_EQ(error.category, ErrorCategory::RESOURCE);
    ASSERT_EQ(error.severity, ErrorSeverity::FATAL);
    ASSERT_EQ(error.recovery_action, RecoveryAction::RESTART_SERVICE);
    ASSERT_EQ(error.message, "System ran out of memory");
}

// Test network error classification
TEST_F(ErrorClassifierTest, ClassifyNetworkError) {
    auto error = classifier->classifyNetworkError(ECONNREFUSED, "connect");
    
    ASSERT_EQ(error.code, ErrorCode::CONNECTION_REFUSED);
    ASSERT_EQ(error.category, ErrorCategory::NETWORK);
    ASSERT_TRUE(error.message.find("Connection refused") != std::string::npos);
    ASSERT_EQ(error.context["operation"], "connect");
    ASSERT_EQ(error.context["errno"], std::to_string(ECONNREFUSED));
}

// Test protocol error classification
TEST_F(ErrorClassifierTest, ClassifyProtocolError) {
    auto error = classifier->classifyProtocolError("Invalid message format received", "HELLO_RESPONSE");
    
    ASSERT_EQ(error.code, ErrorCode::INVALID_MESSAGE_FORMAT);
    ASSERT_EQ(error.category, ErrorCategory::PROTOCOL);
    ASSERT_EQ(error.severity, ErrorSeverity::ERROR);
    ASSERT_EQ(error.context["expected"], "HELLO_RESPONSE");
}

// Test resource error classification
TEST_F(ErrorClassifierTest, ClassifyResourceError) {
    auto error = classifier->classifyResourceError("connections", 1024, 1024);
    
    ASSERT_EQ(error.code, ErrorCode::TOO_MANY_CONNECTIONS);
    ASSERT_EQ(error.category, ErrorCategory::RESOURCE);
    ASSERT_TRUE(error.message.find("Resource limit exceeded") != std::string::npos);
    ASSERT_EQ(error.context["resource_type"], "connections");
    ASSERT_EQ(error.context["current"], "1024");
    ASSERT_EQ(error.context["limit"], "1024");
}

// Test unknown error classification
TEST_F(ErrorClassifierTest, ClassifyUnknownError) {
    auto error = classifier->classify("Some random error message");
    
    ASSERT_EQ(error.code, ErrorCode::UNKNOWN_ERROR);
    ASSERT_EQ(error.category, ErrorCategory::UNKNOWN);
    ASSERT_EQ(error.severity, ErrorSeverity::ERROR);
    ASSERT_EQ(error.recovery_action, RecoveryAction::RETRY_WITH_BACKOFF);
}

// Test error pattern registration
TEST_F(ErrorClassifierTest, RegisterCustomErrorPattern) {
    classifier->registerError("custom error", ErrorCode::INVALID_CONFIGURATION);
    
    auto error = classifier->classify("This is a custom error message");
    ASSERT_EQ(error.code, ErrorCode::INVALID_CONFIGURATION);
    ASSERT_EQ(error.category, ErrorCategory::APPLICATION);
}

// Test error statistics
TEST_F(ErrorClassifierTest, ErrorStatistics) {
    // Generate some errors
    classifier->classify("Connection refused");
    classifier->classify("Connection refused");
    classifier->classify("Timeout occurred");
    
    auto stats = classifier->getErrorStatistics();
    
    ASSERT_EQ(stats[ErrorCode::CONNECTION_REFUSED], 2);
    ASSERT_EQ(stats[ErrorCode::CONNECTION_TIMEOUT], 1);
    
    // Clear statistics
    classifier->clearStatistics();
    stats = classifier->getErrorStatistics();
    ASSERT_TRUE(stats.empty());
}

// Test ClassifiedError JSON conversion
TEST_F(ErrorClassifierTest, ErrorToJson) {
    auto error = classifier->classify(ErrorCode::CONNECTION_REFUSED, "Test error");
    error.context["peer"] = "127.0.0.1:8080";
    
    std::string json = error.toJson();
    
    ASSERT_TRUE(json.find("\"code\":1001") != std::string::npos);
    ASSERT_TRUE(json.find("\"category\":\"NETWORK\"") != std::string::npos);
    ASSERT_TRUE(json.find("\"severity\":\"ERROR\"") != std::string::npos);
    ASSERT_TRUE(json.find("\"message\":\"Test error\"") != std::string::npos);
    ASSERT_TRUE(json.find("\"peer\":\"127.0.0.1:8080\"") != std::string::npos);
}

// ErrorAggregator test fixture
class ErrorAggregatorTest : public TestFixture {
public:
    void SetUp() override {
        classifier = std::make_shared<ErrorClassifier>();
        aggregator = std::make_shared<ErrorAggregator>();
    }
    
    void TearDown() override {
        classifier.reset();
        aggregator.reset();
    }
    
protected:
    std::shared_ptr<ErrorClassifier> classifier;
    std::shared_ptr<ErrorAggregator> aggregator;
};

// Test ErrorAggregator record and retrieve
TEST_F(ErrorAggregatorTest, RecordAndRetrieveErrors) {
    auto error1 = classifier->classify(ErrorCode::CONNECTION_REFUSED, "Error 1");
    auto error2 = classifier->classify(ErrorCode::OUT_OF_MEMORY, "Error 2");
    auto error3 = classifier->classify(ErrorCode::INVALID_MESSAGE_FORMAT, "Error 3");
    
    aggregator->recordError(error1);
    aggregator->recordError(error2);
    aggregator->recordError(error3);
    
    auto recent = aggregator->getRecentErrors(2);
    ASSERT_EQ(recent.size(), 2);
    ASSERT_EQ(recent[0].message, "Error 2");
    ASSERT_EQ(recent[1].message, "Error 3");
}

// Test ErrorAggregator filter by category
TEST_F(ErrorAggregatorTest, FilterByCategory) {
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_REFUSED, "Network error"));
    aggregator->recordError(classifier->classify(ErrorCode::OUT_OF_MEMORY, "Memory error"));
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_TIMEOUT, "Another network error"));
    
    auto network_errors = aggregator->getErrorsByCategory(ErrorCategory::NETWORK);
    ASSERT_EQ(network_errors.size(), 2);
    
    auto resource_errors = aggregator->getErrorsByCategory(ErrorCategory::RESOURCE);
    ASSERT_EQ(resource_errors.size(), 1);
}

// Test ErrorAggregator filter by severity
TEST_F(ErrorAggregatorTest, FilterBySeverity) {
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_TIMEOUT, "Warning"));
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_REFUSED, "Error"));
    aggregator->recordError(classifier->classify(ErrorCode::OUT_OF_MEMORY, "Fatal"));
    
    auto warnings = aggregator->getErrorsBySeverity(ErrorSeverity::WARNING);
    ASSERT_EQ(warnings.size(), 1);
    
    auto fatal_errors = aggregator->getErrorsBySeverity(ErrorSeverity::FATAL);
    ASSERT_EQ(fatal_errors.size(), 1);
}

// Test ErrorAggregator summary
TEST_F(ErrorAggregatorTest, GetSummary) {
    // Record various errors
    for (int i = 0; i < 5; i++) {
        aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_REFUSED, "Error"));
    }
    for (int i = 0; i < 3; i++) {
        aggregator->recordError(classifier->classify(ErrorCode::OUT_OF_MEMORY, "Error"));
    }
    
    auto summary = aggregator->getSummary();
    
    ASSERT_EQ(summary.total_errors, 8);
    ASSERT_EQ(summary.errors_by_category[ErrorCategory::NETWORK], 5);
    ASSERT_EQ(summary.errors_by_category[ErrorCategory::RESOURCE], 3);
    ASSERT_EQ(summary.top_errors[ErrorCode::CONNECTION_REFUSED], 5);
    ASSERT_EQ(summary.top_errors[ErrorCode::OUT_OF_MEMORY], 3);
}

// Test ErrorAggregator handlers
TEST_F(ErrorAggregatorTest, ErrorHandlers) {
    int error_count = 0;
    int critical_count = 0;
    
    // Register handlers
    aggregator->registerHandler(ErrorSeverity::ERROR, [&error_count](const ClassifiedError& error) {
        error_count++;
    });
    
    aggregator->registerHandler(ErrorSeverity::CRITICAL, [&critical_count](const ClassifiedError& error) {
        critical_count++;
    });
    
    // Record errors with different severities
    aggregator->recordError(classifier->classify(ErrorCode::TEST_ABORTED_BY_USER, "Info"));  // INFO
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_REFUSED, "Error"));  // ERROR
    aggregator->recordError(classifier->classify(ErrorCode::FILE_DESCRIPTOR_LIMIT, "Critical"));  // CRITICAL
    aggregator->recordError(classifier->classify(ErrorCode::OUT_OF_MEMORY, "Fatal"));  // FATAL
    
    ASSERT_EQ(error_count, 3);  // ERROR, CRITICAL, FATAL
    ASSERT_EQ(critical_count, 2);  // CRITICAL, FATAL
}

// Test ErrorAggregator JSON export
TEST_F(ErrorAggregatorTest, ExportToJson) {
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_REFUSED, "Error 1"));
    aggregator->recordError(classifier->classify(ErrorCode::CONNECTION_TIMEOUT, "Error 2"));
    
    std::string json = aggregator->exportToJson();
    
    ASSERT_TRUE(json.find("\"errors\":[") != std::string::npos);
    ASSERT_TRUE(json.find("\"code\":1001") != std::string::npos);
    ASSERT_TRUE(json.find("\"code\":1002") != std::string::npos);
}

// Test ErrorClassifierFactory singleton
TEST_F(ErrorClassifierTest, FactorySingleton) {
    auto classifier1 = ErrorClassifierFactory::getInstance();
    auto classifier2 = ErrorClassifierFactory::getInstance();
    
    ASSERT_EQ(classifier1, classifier2);
    
    auto aggregator1 = ErrorClassifierFactory::getAggregator();
    auto aggregator2 = ErrorClassifierFactory::getAggregator();
    
    ASSERT_EQ(aggregator1, aggregator2);
}

// Test concurrent access
TEST_F(ErrorClassifierTest, ConcurrentAccess) {
    std::vector<std::thread> threads;
    std::atomic<int> total_errors(0);
    
    // Launch multiple threads classifying errors
    for (int i = 0; i < 10; i++) {
        threads.emplace_back([this, &total_errors, i]() {
            for (int j = 0; j < 100; j++) {
                std::string message = "Error from thread " + std::to_string(i);
                auto error = classifier->classify(message);
                aggregator->recordError(error);
                total_errors++;
            }
        });
    }
    
    // Wait for all threads
    for (auto& thread : threads) {
        thread.join();
    }
    
    auto summary = aggregator->getSummary();
    ASSERT_EQ(summary.total_errors, total_errors.load());
}

// Run all tests
int main(int argc, char** argv) {
    TestRunner runner;
    runner.addTest(new ErrorClassifierTest());
    runner.addTest(new ErrorAggregatorTest());
    return runner.run() ? 0 : 1;
}