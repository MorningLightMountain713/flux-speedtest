#include "test-framework.h"
#include <iostream>

int main() {
    std::cout << "BitTorrent-like Speedtest Client - Unit Tests" << std::endl;
    std::cout << "=============================================" << std::endl;
    std::cout << "C++14 Standard Compliant Test Framework" << std::endl;
    std::cout << std::endl;
    
    return speedtest::test::runAllTests();
}