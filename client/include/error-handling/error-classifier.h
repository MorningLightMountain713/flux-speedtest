// Error Classification System for Production Debugging and Monitoring
// Provides structured error codes, categories, and recovery actions

#ifndef ERROR_CLASSIFIER_H
#define ERROR_CLASSIFIER_H

#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <sstream>
#include <iomanip>

namespace speedtest {
namespace resilience {

// Error categories for classification
enum class ErrorCategory {
    NETWORK = 1000,      // Network-related errors
    PROTOCOL = 2000,     // Protocol violations
    RESOURCE = 3000,     // Resource exhaustion
    APPLICATION = 4000,  // Application-level errors
    UNKNOWN = 9000       // Unclassified errors
};

// Specific error codes within categories
enum class ErrorCode {
    // Network errors (1xxx)
    CONNECTION_REFUSED = 1001,
    CONNECTION_TIMEOUT = 1002,
    NETWORK_UNREACHABLE = 1003,
    DNS_RESOLUTION_FAILED = 1004,
    CONNECTION_RESET = 1005,
    SOCKET_ERROR = 1006,
    
    // Protocol errors (2xxx)
    INVALID_MESSAGE_FORMAT = 2001,
    UNSUPPORTED_PROTOCOL_VERSION = 2002,
    AUTHENTICATION_FAILED = 2003,
    MESSAGE_SEQUENCE_VIOLATION = 2004,
    INVALID_RESPONSE = 2005,
    PROTOCOL_TIMEOUT = 2006,
    
    // Resource errors (3xxx)
    OUT_OF_MEMORY = 3001,
    TOO_MANY_CONNECTIONS = 3002,
    DISK_SPACE_EXHAUSTED = 3003,
    CPU_LIMIT_EXCEEDED = 3004,
    FILE_DESCRIPTOR_LIMIT = 3005,
    THREAD_POOL_EXHAUSTED = 3006,
    
    // Application errors (4xxx)
    INVALID_CONFIGURATION = 4001,
    PEER_CAPACITY_EXCEEDED = 4002,
    TEST_ABORTED_BY_USER = 4003,
    INCOMPATIBLE_TEST_PARAMETERS = 4004,
    PEER_NOT_AVAILABLE = 4005,
    TEST_DURATION_EXCEEDED = 4006,
    
    // Unknown error
    UNKNOWN_ERROR = 9999
};

// Severity levels for errors
enum class ErrorSeverity {
    INFO,       // Informational, no action needed
    WARNING,    // Warning, may need attention
    ERROR,      // Error, operation failed but recoverable
    CRITICAL,   // Critical, operation failed and may affect system
    FATAL       // Fatal, system cannot continue
};

// Recovery action suggestions
enum class RecoveryAction {
    NONE,                   // No action needed
    RETRY_IMMEDIATELY,      // Retry the operation immediately
    RETRY_WITH_BACKOFF,     // Retry with exponential backoff
    RETRY_WITH_DIFFERENT_PEER, // Try a different peer
    REDUCE_LOAD,            // Reduce request rate or size
    RESET_CONNECTION,       // Reset and reconnect
    ESCALATE_TO_ADMIN,      // Requires manual intervention
    ABORT_OPERATION,        // Cannot recover, abort
    RESTART_SERVICE         // Service restart required
};

// Structured error information
struct ClassifiedError {
    ErrorCode code;
    ErrorCategory category;
    ErrorSeverity severity;
    RecoveryAction recovery_action;
    std::string message;
    std::string details;
    std::chrono::system_clock::time_point timestamp;
    std::map<std::string, std::string> context;  // Additional context
    
    // Helper methods
    std::string getCodeString() const;
    std::string getCategoryString() const;
    std::string getSeverityString() const;
    std::string getRecoveryActionString() const;
    std::string toJson() const;
};

// Error classifier main class
class ErrorClassifier {
public:
    ErrorClassifier();
    ~ErrorClassifier() = default;
    
    // Classify an error based on exception
    ClassifiedError classify(const std::exception& e);
    
    // Classify an error based on error message
    ClassifiedError classify(const std::string& error_message);
    
    // Classify with specific code
    ClassifiedError classify(ErrorCode code, const std::string& message = "");
    
    // Classify network errors based on errno
    ClassifiedError classifyNetworkError(int error_code, const std::string& operation = "");
    
    // Classify protocol errors
    ClassifiedError classifyProtocolError(const std::string& message, const std::string& expected = "");
    
    // Classify resource errors
    ClassifiedError classifyResourceError(const std::string& resource_type, size_t current, size_t limit);
    
    // Get suggested recovery action for an error code
    RecoveryAction getRecoveryAction(ErrorCode code) const;
    
    // Get severity for an error code
    ErrorSeverity getSeverity(ErrorCode code) const;
    
    // Register custom error mapping
    void registerError(const std::string& pattern, ErrorCode code);
    
    // Get error statistics
    std::map<ErrorCode, size_t> getErrorStatistics() const;
    
    // Clear error statistics
    void clearStatistics();
    
private:
    // Error patterns for classification
    std::map<std::string, ErrorCode> error_patterns_;
    
    // Error metadata
    std::map<ErrorCode, ErrorSeverity> error_severities_;
    std::map<ErrorCode, RecoveryAction> recovery_actions_;
    
    // Statistics tracking
    std::map<ErrorCode, size_t> error_counts_;
    
    // Helper methods
    void initializeErrorMappings();
    ErrorCode detectErrorCode(const std::string& message) const;
    ErrorCategory getCategory(ErrorCode code) const;
};

// Error aggregator for tracking errors across components
class ErrorAggregator {
public:
    using ErrorHandler = std::function<void(const ClassifiedError&)>;
    
    ErrorAggregator();
    ~ErrorAggregator() = default;
    
    // Record an error
    void recordError(const ClassifiedError& error);
    
    // Get recent errors
    std::vector<ClassifiedError> getRecentErrors(size_t count = 10) const;
    
    // Get errors by category
    std::vector<ClassifiedError> getErrorsByCategory(ErrorCategory category) const;
    
    // Get errors by severity
    std::vector<ClassifiedError> getErrorsBySeverity(ErrorSeverity severity) const;
    
    // Get error summary
    struct ErrorSummary {
        size_t total_errors;
        std::map<ErrorCategory, size_t> errors_by_category;
        std::map<ErrorSeverity, size_t> errors_by_severity;
        std::map<ErrorCode, size_t> top_errors;
        double error_rate_per_minute;
    };
    ErrorSummary getSummary() const;
    
    // Register error handler
    void registerHandler(ErrorSeverity min_severity, ErrorHandler handler);
    
    // Clear error history
    void clear();
    
    // Export errors to JSON
    std::string exportToJson() const;
    
private:
    static const size_t MAX_ERROR_HISTORY = 1000;
    
    std::vector<ClassifiedError> error_history_;
    std::map<ErrorSeverity, std::vector<ErrorHandler>> handlers_;
    std::chrono::system_clock::time_point start_time_;
    mutable std::mutex mutex_;
    
    void notifyHandlers(const ClassifiedError& error);
    void pruneOldErrors();
};

// Global error classifier instance
class ErrorClassifierFactory {
public:
    static std::shared_ptr<ErrorClassifier> getInstance();
    static std::shared_ptr<ErrorAggregator> getAggregator();
    
private:
    static std::shared_ptr<ErrorClassifier> classifier_;
    static std::shared_ptr<ErrorAggregator> aggregator_;
    static std::mutex mutex_;
};

} // namespace resilience
} // namespace speedtest

#endif // ERROR_CLASSIFIER_H