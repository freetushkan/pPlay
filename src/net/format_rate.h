#ifndef PPLAY_FORMAT_RATE_H
#define PPLAY_FORMAT_RATE_H

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace pplay::RateFormat {

// P2Play exposes payload rates in bytes per second. Network throughput is
// displayed in decimal bits per second (kbit/s, Mbit/s), not binary byte units.
inline std::string bytesPerSecond(double value) {
    if (!std::isfinite(value) || value < 0.0) return {};
    const double bits = value * 8.0;
    if (bits < 1000.0) {
        std::ostringstream out;
        out << static_cast<unsigned long long>(std::llround(bits)) << " bit/s";
        return out.str();
    }
    const char *unit = "kbit/s";
    double scaled = bits / 1000.0;
    if (bits >= 1000000.0) {
        unit = "Mbit/s";
        scaled = bits / 1000000.0;
    }
    if (bits >= 1000000000.0) {
        unit = "Gbit/s";
        scaled = bits / 1000000000.0;
    }
    std::ostringstream out;
    out << std::fixed << std::setprecision(scaled < 10.0 ? 2 : 1) << scaled << " " << unit;
    return out.str();
}

} // namespace pplay::RateFormat

#endif // PPLAY_FORMAT_RATE_H
