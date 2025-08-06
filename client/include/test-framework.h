#ifndef SPEEDTEST_TEST_FRAMEWORK_H
#define SPEEDTEST_TEST_FRAMEWORK_H

#include <iostream>
#include <string>
#include <vector>
#include <functional>
#include <sstream>
#include <exception>

namespace speedtest {
namespace test {

// Test statistics
struct TestStats {
    int total_tests = 0;
    int passed_tests = 0;
    int failed_tests = 0;
    std::vector<std::string> failures;
};

// Global test stats
extern TestStats g_test_stats;

// Test registration
struct TestCase {
    std::string name;
    std::function<void()> test_func;
};

extern std::vector<TestCase> g_test_cases;

// Test registration macro
#define TEST(test_name) \
    void test_##test_name(); \
    namespace { \
        struct TestRegister_##test_name { \
            TestRegister_##test_name() { \
                speedtest::test::g_test_cases.push_back({#test_name, test_##test_name}); \
            } \
        }; \
        static TestRegister_##test_name test_register_##test_name; \
    } \
    void test_##test_name()

// Assertion macros
#define ASSERT_TRUE(condition) \
    do { \
        if (!(condition)) { \
            std::ostringstream oss; \
            oss << "ASSERT_TRUE failed: " << #condition << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_FALSE(condition) \
    do { \
        if (condition) { \
            std::ostringstream oss; \
            oss << "ASSERT_FALSE failed: " << #condition << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_EQ(expected, actual) \
    do { \
        if ((expected) != (actual)) { \
            std::ostringstream oss; \
            oss << "ASSERT_EQ failed: expected " << (expected) << " but got " << (actual) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_NE(not_expected, actual) \
    do { \
        if ((not_expected) == (actual)) { \
            std::ostringstream oss; \
            oss << "ASSERT_NE failed: expected != " << (not_expected) << " but got " << (actual) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_LT(left, right) \
    do { \
        if (!((left) < (right))) { \
            std::ostringstream oss; \
            oss << "ASSERT_LT failed: " << (left) << " < " << (right) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_GT(left, right) \
    do { \
        if (!((left) > (right))) { \
            std::ostringstream oss; \
            oss << "ASSERT_GT failed: " << (left) << " > " << (right) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_LE(left, right) \
    do { \
        if (!((left) <= (right))) { \
            std::ostringstream oss; \
            oss << "ASSERT_LE failed: " << (left) << " <= " << (right) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_GE(left, right) \
    do { \
        if (!((left) >= (right))) { \
            std::ostringstream oss; \
            oss << "ASSERT_GE failed: " << (left) << " >= " << (right) \
                << " at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_STREQ(expected, actual) \
    do { \
        std::string exp_str(expected); \
        std::string act_str(actual); \
        if (exp_str != act_str) { \
            std::ostringstream oss; \
            oss << "ASSERT_STREQ failed: expected \"" << exp_str << "\" but got \"" << act_str \
                << "\" at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

#define ASSERT_STRNE(not_expected, actual) \
    do { \
        std::string not_exp_str(not_expected); \
        std::string act_str(actual); \
        if (not_exp_str == act_str) { \
            std::ostringstream oss; \
            oss << "ASSERT_STRNE failed: expected != \"" << not_exp_str << "\" but got \"" << act_str \
                << "\" at " << __FILE__ << ":" << __LINE__; \
            throw std::runtime_error(oss.str()); \
        } \
    } while(0)

// Expect macros (non-fatal)
#define EXPECT_TRUE(condition) \
    do { \
        try { \
            ASSERT_TRUE(condition); \
        } catch (const std::exception& e) { \
            speedtest::test::g_test_stats.failures.push_back(e.what()); \
            std::cerr << "EXPECT_TRUE failed: " << e.what() << std::endl; \
        } \
    } while(0)

#define EXPECT_FALSE(condition) \
    do { \
        try { \
            ASSERT_FALSE(condition); \
        } catch (const std::exception& e) { \
            speedtest::test::g_test_stats.failures.push_back(e.what()); \
            std::cerr << "EXPECT_FALSE failed: " << e.what() << std::endl; \
        } \
    } while(0)

#define EXPECT_EQ(expected, actual) \
    do { \
        try { \
            ASSERT_EQ(expected, actual); \
        } catch (const std::exception& e) { \
            speedtest::test::g_test_stats.failures.push_back(e.what()); \
            std::cerr << "EXPECT_EQ failed: " << e.what() << std::endl; \
        } \
    } while(0)

// Test runner function
inline int runAllTests() {
    std::cout << "Running " << g_test_cases.size() << " tests..." << std::endl << std::endl;
    
    for (const auto& test : g_test_cases) {
        g_test_stats.total_tests++;
        std::cout << "[ RUN      ] " << test.name << std::endl;
        
        try {
            test.test_func();
            g_test_stats.passed_tests++;
            std::cout << "[       OK ] " << test.name << std::endl;
        } catch (const std::exception& e) {
            g_test_stats.failed_tests++;
            g_test_stats.failures.push_back(test.name + ": " + e.what());
            std::cout << "[  FAILED  ] " << test.name << std::endl;
            std::cout << "             " << e.what() << std::endl;
        }
    }
    
    std::cout << std::endl;
    std::cout << "===========================================================" << std::endl;
    std::cout << "Test Results:" << std::endl;
    std::cout << "  Total:  " << g_test_stats.total_tests << std::endl;
    std::cout << "  Passed: " << g_test_stats.passed_tests << std::endl;
    std::cout << "  Failed: " << g_test_stats.failed_tests << std::endl;
    
    if (g_test_stats.failed_tests > 0) {
        std::cout << std::endl << "Failures:" << std::endl;
        for (const auto& failure : g_test_stats.failures) {
            std::cout << "  " << failure << std::endl;
        }
    }
    
    std::cout << "===========================================================" << std::endl;
    
    return g_test_stats.failed_tests == 0 ? 0 : 1;
}

} // namespace test
} // namespace speedtest

#endif // SPEEDTEST_TEST_FRAMEWORK_H