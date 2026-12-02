#include "format_rate.h"

#include <cassert>
#include <iostream>
#include <limits>

int main() {
    using pplay::RateFormat::bytesPerSecond;
    assert(bytesPerSecond(0.0) == "0 B/s");
    assert(bytesPerSecond(1.0) == "1 B/s");
    assert(bytesPerSecond(1023.0) == "1023 B/s");
    assert(bytesPerSecond(1024.0) == "1.0 KiB/s");
    assert(bytesPerSecond(1536.0) == "1.5 KiB/s");
    assert(bytesPerSecond(1024.0 * 1024.0) == "1.0 MiB/s");
    assert(bytesPerSecond(1.5 * 1024.0 * 1024.0) == "1.5 MiB/s");
    assert(bytesPerSecond(-1.0).empty());
    assert(bytesPerSecond(std::numeric_limits<double>::quiet_NaN()).empty());
    assert(bytesPerSecond(std::numeric_limits<double>::infinity()).empty());
    std::cout << "PASS rate formatting: B/s, KiB/s, MiB/s and invalid samples\n";
}
