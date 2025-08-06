// Error Classification System Implementation
#include "../../include/error-handling/error-classifier.h"
#include <algorithm>
#include <regex>
#include <cstring>
#include <errno.h>

namespace speedtest {
namespace resilience {

// Static member definitions
std::shared_ptr<ErrorClassifier> ErrorClassifierFactory::classifier_;
std::shared_ptr<ErrorAggregator> ErrorClassifierFactory::aggregator_;
std::mutex ErrorClassifierFactory::mutex_;

// ClassifiedError implementation
std::string ClassifiedError::getCodeString() const {
    return std::to_string(static_cast<int>(code));
}

std::string ClassifiedError::getCategoryString() const {
    switch (category) {
        case ErrorCategory::NETWORK: return "NETWORK";
        case ErrorCategory::PROTOCOL: return "PROTOCOL";
        case ErrorCategory::RESOURCE: return "RESOURCE";
        case ErrorCategory::APPLICATION: return "APPLICATION";
        default: return "UNKNOWN";
    }
}

std::string ClassifiedError::getSeverityString() const {
    switch (severity) {
        case ErrorSeverity::INFO: return "INFO";
        case ErrorSeverity::WARNING: return "WARNING";
        case ErrorSeverity::ERROR: return "ERROR";
        case ErrorSeverity::CRITICAL: return "CRITICAL";
        case ErrorSeverity::FATAL: return "FATAL";
        default: return "UNKNOWN";
    }
}

std::string ClassifiedError::getRecoveryActionString() const {
    switch (recovery_action) {
        case RecoveryAction::NONE: return "NONE";
        case RecoveryAction::RETRY_IMMEDIATELY: return "RETRY_IMMEDIATELY";
        case RecoveryAction::RETRY_WITH_BACKOFF: return "RETRY_WITH_BACKOFF";
        case RecoveryAction::RETRY_WITH_DIFFERENT_PEER: return "RETRY_WITH_DIFFERENT_PEER";
        case RecoveryAction::REDUCE_LOAD: return "REDUCE_LOAD";
        case RecoveryAction::RESET_CONNECTION: return "RESET_CONNECTION";
        case RecoveryAction::ESCALATE_TO_ADMIN: return "ESCALATE_TO_ADMIN";
        case RecoveryAction::ABORT_OPERATION: return "ABORT_OPERATION";
        case RecoveryAction::RESTART_SERVICE: return "RESTART_SERVICE";
        default: return "UNKNOWN";
    }
}

std::string ClassifiedError::toJson() const {
    std::stringstream json;
    json << "{";
    json << "\"code\":" << static_cast<int>(code) << ",";
    json << "\"category\":\"" << getCategoryString() << "\",";
    json << "\"severity\":\"" << getSeverityString() << "\",";
    json << "\"recovery_action\":\"" << getRecoveryActionString() << "\",";
    json << "\"message\":\"" << message << "\",";
    json << "\"details\":\"" << details << "\",";
    
    // Format timestamp
    auto time_t = std::chrono::system_clock::to_time_t(timestamp);
    json << "\"timestamp\":\"" << std::put_time(std::gmtime(&time_t), "%Y-%m-%dT%H:%M:%SZ") << "\"";
    
    // Add context if present
    if (!context.empty()) {
        json << ",\"context\":{";
        bool first = true;
        for (const auto& [key, value] : context) {
            if (!first) json << ",";
            json << "\"" << key << "\":\"" << value << "\"";
            first = false;
        }
        json << "}";
    }
    
    json << "}";
    return json.str();
}

// ErrorClassifier implementation
ErrorClassifier::ErrorClassifier() {
    initializeErrorMappings();
}

void ErrorClassifier::initializeErrorMappings() {
    // Initialize error patterns
    error_patterns_["connection refused"] = ErrorCode::CONNECTION_REFUSED;
    error_patterns_["connection reset"] = ErrorCode::CONNECTION_RESET;
    error_patterns_["timeout"] = ErrorCode::CONNECTION_TIMEOUT;
    error_patterns_["timed out"] = ErrorCode::CONNECTION_TIMEOUT;
    error_patterns_["network unreachable"] = ErrorCode::NETWORK_UNREACHABLE;
    error_patterns_["no route to host"] = ErrorCode::NETWORK_UNREACHABLE;
    error_patterns_["dns"] = ErrorCode::DNS_RESOLUTION_FAILED;
    error_patterns_["name resolution"] = ErrorCode::DNS_RESOLUTION_FAILED;
    error_patterns_["socket"] = ErrorCode::SOCKET_ERROR;
    error_patterns_["out of memory"] = ErrorCode::OUT_OF_MEMORY;
    error_patterns_["too many open files"] = ErrorCode::FILE_DESCRIPTOR_LIMIT;
    error_patterns_["too many connections"] = ErrorCode::TOO_MANY_CONNECTIONS;
    error_patterns_["invalid message"] = ErrorCode::INVALID_MESSAGE_FORMAT;
    error_patterns_["protocol"] = ErrorCode::INVALID_RESPONSE;
    error_patterns_["authentication"] = ErrorCode::AUTHENTICATION_FAILED;
    error_patterns_["aborted"] = ErrorCode::TEST_ABORTED_BY_USER;
    
    // Initialize severities
    error_severities_[ErrorCode::CONNECTION_REFUSED] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::CONNECTION_TIMEOUT] = ErrorSeverity::WARNING;
    error_severities_[ErrorCode::NETWORK_UNREACHABLE] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::DNS_RESOLUTION_FAILED] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::CONNECTION_RESET] = ErrorSeverity::WARNING;
    error_severities_[ErrorCode::SOCKET_ERROR] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::INVALID_MESSAGE_FORMAT] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::UNSUPPORTED_PROTOCOL_VERSION] = ErrorSeverity::CRITICAL;
    error_severities_[ErrorCode::AUTHENTICATION_FAILED] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::MESSAGE_SEQUENCE_VIOLATION] = ErrorSeverity::ERROR;
    error_severities_[ErrorCode::OUT_OF_MEMORY] = ErrorSeverity::FATAL;
    error_severities_[ErrorCode::TOO_MANY_CONNECTIONS] = ErrorSeverity::WARNING;
    error_severities_[ErrorCode::FILE_DESCRIPTOR_LIMIT] = ErrorSeverity::CRITICAL;
    error_severities_[ErrorCode::INVALID_CONFIGURATION] = ErrorSeverity::CRITICAL;
    error_severities_[ErrorCode::TEST_ABORTED_BY_USER] = ErrorSeverity::INFO;
    error_severities_[ErrorCode::UNKNOWN_ERROR] = ErrorSeverity::ERROR;
    
    // Initialize recovery actions
    recovery_actions_[ErrorCode::CONNECTION_REFUSED] = RecoveryAction::RETRY_WITH_DIFFERENT_PEER;
    recovery_actions_[ErrorCode::CONNECTION_TIMEOUT] = RecoveryAction::RETRY_WITH_BACKOFF;
    recovery_actions_[ErrorCode::NETWORK_UNREACHABLE] = RecoveryAction::RETRY_WITH_DIFFERENT_PEER;
    recovery_actions_[ErrorCode::DNS_RESOLUTION_FAILED] = RecoveryAction::ESCALATE_TO_ADMIN;
    recovery_actions_[ErrorCode::CONNECTION_RESET] = RecoveryAction::RESET_CONNECTION;
    recovery_actions_[ErrorCode::SOCKET_ERROR] = RecoveryAction::RESET_CONNECTION;
    recovery_actions_[ErrorCode::INVALID_MESSAGE_FORMAT] = RecoveryAction::ABORT_OPERATION;
    recovery_actions_[ErrorCode::UNSUPPORTED_PROTOCOL_VERSION] = RecoveryAction::ABORT_OPERATION;
    recovery_actions_[ErrorCode::AUTHENTICATION_FAILED] = RecoveryAction::ESCALATE_TO_ADMIN;
    recovery_actions_[ErrorCode::OUT_OF_MEMORY] = RecoveryAction::RESTART_SERVICE;
    recovery_actions_[ErrorCode::TOO_MANY_CONNECTIONS] = RecoveryAction::REDUCE_LOAD;
    recovery_actions_[ErrorCode::FILE_DESCRIPTOR_LIMIT] = RecoveryAction::REDUCE_LOAD;
    recovery_actions_[ErrorCode::TEST_ABORTED_BY_USER] = RecoveryAction::NONE;
    recovery_actions_[ErrorCode::UNKNOWN_ERROR] = RecoveryAction::RETRY_WITH_BACKOFF;
}

ClassifiedError ErrorClassifier::classify(const std::exception& e) {
    return classify(std::string(e.what()));
}

ClassifiedError ErrorClassifier::classify(const std::string& error_message) {
    ErrorCode code = detectErrorCode(error_message);
    return classify(code, error_message);
}

ClassifiedError ErrorClassifier::classify(ErrorCode code, const std::string& message) {
    ClassifiedError error;
    error.code = code;
    error.category = getCategory(code);
    error.severity = getSeverity(code);
    error.recovery_action = getRecoveryAction(code);
    error.message = message.empty() ? "Error code " + std::to_string(static_cast<int>(code)) : message;
    error.timestamp = std::chrono::system_clock::now();
    
    // Update statistics
    error_counts_[code]++;
    
    return error;
}

ClassifiedError ErrorClassifier::classifyNetworkError(int error_code, const std::string& operation) {
    ErrorCode code = ErrorCode::SOCKET_ERROR;
    std::string message = operation.empty() ? "Network error" : "Network error during " + operation;
    
    // Map errno to specific error codes
    switch (error_code) {
        case ECONNREFUSED:
            code = ErrorCode::CONNECTION_REFUSED;
            message += ": Connection refused";
            break;
        case ETIMEDOUT:
            code = ErrorCode::CONNECTION_TIMEOUT;
            message += ": Connection timed out";
            break;
        case ENETUNREACH:
        case EHOSTUNREACH:
            code = ErrorCode::NETWORK_UNREACHABLE;
            message += ": Network unreachable";
            break;
        case ECONNRESET:
            code = ErrorCode::CONNECTION_RESET;
            message += ": Connection reset by peer";
            break;
        default:
            message += ": " + std::string(strerror(error_code));
    }
    
    auto error = classify(code, message);
    error.context["errno"] = std::to_string(error_code);
    error.context["operation"] = operation;
    return error;
}

ClassifiedError ErrorClassifier::classifyProtocolError(const std::string& message, const std::string& expected) {
    auto error = classify(ErrorCode::INVALID_MESSAGE_FORMAT, message);
    if (!expected.empty()) {
        error.context["expected"] = expected;
    }
    return error;
}

ClassifiedError ErrorClassifier::classifyResourceError(const std::string& resource_type, size_t current, size_t limit) {
    ErrorCode code = ErrorCode::UNKNOWN_ERROR;
    
    if (resource_type == "memory") {
        code = ErrorCode::OUT_OF_MEMORY;
    } else if (resource_type == "connections") {
        code = ErrorCode::TOO_MANY_CONNECTIONS;
    } else if (resource_type == "file_descriptors") {
        code = ErrorCode::FILE_DESCRIPTOR_LIMIT;
    } else if (resource_type == "threads") {
        code = ErrorCode::THREAD_POOL_EXHAUSTED;
    }
    
    std::string message = "Resource limit exceeded for " + resource_type + 
                         ": " + std::to_string(current) + "/" + std::to_string(limit);
    
    auto error = classify(code, message);
    error.context["resource_type"] = resource_type;
    error.context["current"] = std::to_string(current);
    error.context["limit"] = std::to_string(limit);
    return error;
}

ErrorCode ErrorClassifier::detectErrorCode(const std::string& message) const {
    std::string lower_message = message;
    std::transform(lower_message.begin(), lower_message.end(), lower_message.begin(), ::tolower);
    
    for (const auto& [pattern, code] : error_patterns_) {
        if (lower_message.find(pattern) != std::string::npos) {
            return code;
        }
    }
    
    return ErrorCode::UNKNOWN_ERROR;
}

ErrorCategory ErrorClassifier::getCategory(ErrorCode code) const {
    int code_value = static_cast<int>(code);
    if (code_value >= 1000 && code_value < 2000) return ErrorCategory::NETWORK;
    if (code_value >= 2000 && code_value < 3000) return ErrorCategory::PROTOCOL;
    if (code_value >= 3000 && code_value < 4000) return ErrorCategory::RESOURCE;
    if (code_value >= 4000 && code_value < 5000) return ErrorCategory::APPLICATION;
    return ErrorCategory::UNKNOWN;
}

RecoveryAction ErrorClassifier::getRecoveryAction(ErrorCode code) const {
    auto it = recovery_actions_.find(code);
    return (it != recovery_actions_.end()) ? it->second : RecoveryAction::RETRY_WITH_BACKOFF;
}

ErrorSeverity ErrorClassifier::getSeverity(ErrorCode code) const {
    auto it = error_severities_.find(code);
    return (it != error_severities_.end()) ? it->second : ErrorSeverity::ERROR;
}

void ErrorClassifier::registerError(const std::string& pattern, ErrorCode code) {
    error_patterns_[pattern] = code;
}

std::map<ErrorCode, size_t> ErrorClassifier::getErrorStatistics() const {
    return error_counts_;
}

void ErrorClassifier::clearStatistics() {
    error_counts_.clear();
}

// ErrorAggregator implementation
ErrorAggregator::ErrorAggregator()
    : start_time_(std::chrono::system_clock::now()) {
}

void ErrorAggregator::recordError(const ClassifiedError& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    error_history_.push_back(error);
    pruneOldErrors();
    notifyHandlers(error);
}

std::vector<ClassifiedError> ErrorAggregator::getRecentErrors(size_t count) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    size_t start = error_history_.size() > count ? error_history_.size() - count : 0;
    return std::vector<ClassifiedError>(error_history_.begin() + start, error_history_.end());
}

std::vector<ClassifiedError> ErrorAggregator::getErrorsByCategory(ErrorCategory category) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<ClassifiedError> filtered;
    for (const auto& error : error_history_) {
        if (error.category == category) {
            filtered.push_back(error);
        }
    }
    return filtered;
}

std::vector<ClassifiedError> ErrorAggregator::getErrorsBySeverity(ErrorSeverity severity) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<ClassifiedError> filtered;
    for (const auto& error : error_history_) {
        if (error.severity == severity) {
            filtered.push_back(error);
        }
    }
    return filtered;
}

ErrorAggregator::ErrorSummary ErrorAggregator::getSummary() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    ErrorSummary summary;
    summary.total_errors = error_history_.size();
    
    for (const auto& error : error_history_) {
        summary.errors_by_category[error.category]++;
        summary.errors_by_severity[error.severity]++;
        summary.top_errors[error.code]++;
    }
    
    // Calculate error rate
    auto now = std::chrono::system_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::minutes>(now - start_time_).count();
    if (duration > 0) {
        summary.error_rate_per_minute = static_cast<double>(summary.total_errors) / duration;
    }
    
    return summary;
}

void ErrorAggregator::registerHandler(ErrorSeverity min_severity, ErrorHandler handler) {
    std::lock_guard<std::mutex> lock(mutex_);
    handlers_[min_severity].push_back(handler);
}

void ErrorAggregator::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    error_history_.clear();
    start_time_ = std::chrono::system_clock::now();
}

std::string ErrorAggregator::exportToJson() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::stringstream json;
    json << "{\"errors\":[";
    
    bool first = true;
    for (const auto& error : error_history_) {
        if (!first) json << ",";
        json << error.toJson();
        first = false;
    }
    
    json << "]}";
    return json.str();
}

void ErrorAggregator::notifyHandlers(const ClassifiedError& error) {
    for (const auto& [min_severity, handlers] : handlers_) {
        if (error.severity >= min_severity) {
            for (const auto& handler : handlers) {
                handler(error);
            }
        }
    }
}

void ErrorAggregator::pruneOldErrors() {
    if (error_history_.size() > MAX_ERROR_HISTORY) {
        error_history_.erase(error_history_.begin(), 
                           error_history_.begin() + (error_history_.size() - MAX_ERROR_HISTORY));
    }
}

// ErrorClassifierFactory implementation
std::shared_ptr<ErrorClassifier> ErrorClassifierFactory::getInstance() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!classifier_) {
        classifier_ = std::make_shared<ErrorClassifier>();
    }
    return classifier_;
}

std::shared_ptr<ErrorAggregator> ErrorClassifierFactory::getAggregator() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!aggregator_) {
        aggregator_ = std::make_shared<ErrorAggregator>();
    }
    return aggregator_;
}

} // namespace resilience
} // namespace speedtest