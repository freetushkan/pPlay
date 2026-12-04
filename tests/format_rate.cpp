#include "format_rate.h"

#include <cassert>
#include <iostream>
#include <limits>

int main() {
    using pplay::RateFormat::bytesPerSecond;
    assert(bytesPerSecond(0.0) == "0 bit/s");
    assert(bytesPerSecond(1.0) == "8 bit/s");
    assert(bytesPerSecond(1023.0) == "8.18 kbit/s");
    assert(bytesPerSecond(1024.0) == "8.19 kbit/s");
    assert(bytesPerSecond(1536.0) == "12.3 kbit/s");
    assert(bytesPerSecond(1024.0 * 1024.0) == "8.39 Mbit/s");
    assert(bytesPerSecond(1.5 * 1024.0 * 1024.0) == "12.6 Mbit/s");
    assert(bytesPerSecond(125000000.0) == "1.00 Gbit/s");
    assert(bytesPerSecond(-1.0).empty());
    assert(bytesPerSecond(std::numeric_limits<double>::quiet_NaN()).empty());
    assert(bytesPerSecond(std::numeric_limits<double>::infinity()).empty());
    std::cout << "PASS rate formatting: bit/s, kbit/s, Mbit/s, Gbit/s and invalid samples\n";
}
