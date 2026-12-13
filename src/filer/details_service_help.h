#ifndef PPLAY_DETAILS_SERVICE_HELP_H
#define PPLAY_DETAILS_SERVICE_HELP_H

#include <string>
#include <utility>

namespace pplay::FilerDetailsServiceHelp {

    inline std::string append(std::string details, const std::string &help, bool expanded) {
        if (!expanded || help.empty()) return details;
        if (!details.empty()) details += "\n\n";
        details += help;
        return details;
    }

} // namespace pplay::FilerDetailsServiceHelp

#endif // PPLAY_DETAILS_SERVICE_HELP_H
