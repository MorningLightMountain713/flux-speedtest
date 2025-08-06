#include "test-framework.h"
#include "control-protocol.h"
#include <memory>

using namespace speedtest::test;

namespace speedtest {

// Test helper: Create a protocol instance for testing
std::unique_ptr<ControlProtocol> createTestProtocol() {
    return std::make_unique<ControlProtocol>();
}

TEST(ControlProtocol_GeneratesUniqueClientIds) {
    std::string id1 = ControlProtocol::generateClientId();
    std::string id2 = ControlProtocol::generateClientId();
    
    ASSERT_NE(id1, id2);
    ASSERT_FALSE(id1.empty());
    ASSERT_FALSE(id2.empty());
}

TEST(ControlProtocol_GeneratesUniqueSessionIds) {
    std::string session1 = ControlProtocol::generateSessionId();
    std::string session2 = ControlProtocol::generateSessionId();
    
    ASSERT_NE(session1, session2);
    ASSERT_FALSE(session1.empty());
    ASSERT_FALSE(session2.empty());
}

TEST(ControlProtocol_BasicProtocolCreation) {
    auto protocol = createTestProtocol();
    ASSERT_TRUE(protocol != nullptr);
}

TEST(ControlProtocol_MessageValidation) {
    auto protocol = createTestProtocol();
    
    // Test that we can create a protocol instance
    ASSERT_TRUE(protocol != nullptr);
    
    // Test client ID generation format (should be reasonable length)
    std::string client_id = ControlProtocol::generateClientId();
    ASSERT_GT(client_id.length(), 5);  // Should be more than 5 characters
    ASSERT_LT(client_id.length(), 100); // Should be less than 100 characters
}

} // namespace speedtest

// Explicit test registration to avoid static initialization issues
void registerTests() {
    speedtest::test::g_test_cases.push_back({"ControlProtocol_GeneratesUniqueClientIds", speedtest::test_ControlProtocol_GeneratesUniqueClientIds});
    speedtest::test::g_test_cases.push_back({"ControlProtocol_GeneratesUniqueSessionIds", speedtest::test_ControlProtocol_GeneratesUniqueSessionIds});
    speedtest::test::g_test_cases.push_back({"ControlProtocol_BasicProtocolCreation", speedtest::test_ControlProtocol_BasicProtocolCreation});
    speedtest::test::g_test_cases.push_back({"ControlProtocol_MessageValidation", speedtest::test_ControlProtocol_MessageValidation});
}

// Run all tests
int main() {
    registerTests();
    return speedtest::test::runAllTests();
}