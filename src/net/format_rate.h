#ifndef PPLAY_FORMAT_RATE_H
#define PPLAY_FORMAT_RATE_H

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace pplay::RateFormat {

// P2Play exposes payload rates in bytes per second. Keep units binary (KiB/MiB)
// and do not confuse network throughput with media codec bitrates (kb/s).
inline std::string bytesPerSecond(double value) {
    if (!std::isfinite(value) || value < 0.0) return {};
    if (value < 1024.0) {
        std::ostringstream out;
        out << static_cast<unsigned long long>(std::llround(value)) << " B/s";
        return out.str();
    }
    const bool mebibytes = value >= 1024.0 * 1024.0;
    const double scaled = mebibytes ? value / (1024.0 * 1024.0) : value / 1024.0;
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << scaled
        << (mebibytes ? " MiB/s" : " KiB/s");
    return out.str();
}

} // namespace pplay::RateFormat

#endif // PPLAY_FORMAT_RATE_H
