//
// libcurl based HTTP helpers.
//

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>
#include <set>
#include <strings.h>

#include <curl/curl.h>

// curl with mbedTLS: its certificates parsed once (see setCertificates)
#if defined(__ANDROID__) && __has_include(<mbedtls/ssl.h>)
#define PPLAY_CERTIFICATES_ONCE
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#endif

#include "net_http.h"
#include "io.h"
#include "utility.h"

using namespace pplay;

namespace {

    struct WriteContext {
        std::string *out;
        size_t maxSize;
    };

    struct HeaderContext {
        time_t *date;
        std::string *location;
    };

    size_t writeCallback(void *ptr, size_t size, size_t count, void *userdata) {
        auto *ctx = static_cast<WriteContext *>(userdata);
        size_t len = size * count;
        if (ctx->out->size() + len > ctx->maxSize) {
            return 0; // abort, too big
        }
        ctx->out->append(static_cast<char *>(ptr), len);
        return len;
    }

    // "Date" header
    size_t headerCallback(char *ptr, size_t size, size_t count, void *userdata) {
        size_t len = size * count;
        auto *ctx = static_cast<HeaderContext *>(userdata);
        if (len > 5 && strncasecmp(ptr, "date:", 5) == 0) {
            std::string value(ptr + 5, len - 5);
            time_t date = curl_getdate(value.c_str(), nullptr);
            if (date > 0) *ctx->date = date;
        } else if (len > 9 && strncasecmp(ptr, "location:", 9) == 0) {
            std::string value(ptr + 9, len - 9);
            const size_t first = value.find_first_not_of(" \t");
            const size_t last = value.find_last_not_of(" \t\r\n");
            *ctx->location = first == std::string::npos ? std::string() : value.substr(first, last - first + 1);
        }
        return len;
    }

    bool isHex(char c) {
        return std::isxdigit((unsigned char) c) != 0;
    }

    // escape what is not allowed in an url path/query, keep valid %XX sequences
    std::string normalizeUrl(const std::string &url) {
        static const char *hex = "0123456789ABCDEF";
        size_t scheme = url.find("://");
        size_t start = scheme == std::string::npos ? 0 : url.find('/', scheme + 3);
        if (start == std::string::npos) {
            return url;
        }
        std::string out = url.substr(0, start);
        for (size_t i = start; i < url.size(); i++) {
            unsigned char c = (unsigned char) url[i];
            if (c == '%' && i + 2 < url.size() && isHex(url[i + 1]) && isHex(url[i + 2])) {
                out += (char) c;
            } else if (std::isalnum(c) || strchr("-._~!$&'()*+,;=:@/?#", c) != nullptr) {
                out += (char) c;
            } else {
                out += '%';
                out += hex[c >> 4];
                out += hex[c & 15];
            }
        }
        return out;
    }

}

namespace {
    // the connections (and TLS sessions, names) kept between the requests of all threads: no
    // new handshake (and certificates parsed again) each time, slow on a weak CPU
    CURLSH *g_share = nullptr;
    bool g_initialized = false;
    std::mutex g_shareLocks[CURL_LOCK_DATA_LAST];

    void shareLock(CURL *, curl_lock_data data, curl_lock_access, void *) {
        g_shareLocks[data].lock();
    }

    void shareUnlock(CURL *, curl_lock_data data, void *) {
        g_shareLocks[data].unlock();
    }

#ifdef PPLAY_CERTIFICATES_ONCE
    // curl (mbedTLS) parses the certificates file on each new connection: 200 KB, a long
    // while on a weak CPU. Parsed once here, given to each connection.
    mbedtls_x509_crt g_certificates;
    bool g_certificatesLoaded = false;

    bool certificatesLoaded() {
        static std::once_flag once;
        std::call_once(once, [] {
            const curl_version_info_data *info = curl_version_info(CURLVERSION_NOW);
            if (info == nullptr || info->ssl_version == nullptr || strncmp(info->ssl_version, "mbedTLS", 7) != 0) {
                return;
            }
            std::string path = Utility::getCertificatesPath();
            mbedtls_x509_crt_init(&g_certificates);
            int res = path.empty() ? -1 : mbedtls_x509_crt_parse_file(&g_certificates, path.c_str());
            // >= 0: some parsed (the count of the others)
            g_certificatesLoaded = res >= 0;
            if (!g_certificatesLoaded) {
                mbedtls_x509_crt_free(&g_certificates);
            }
            Utility::log(Utility::LogLevel::Info, std::string("Http: certificates ")
                                                          + (g_certificatesLoaded ? "parsed once" : "not parsed"));
        });
        return g_certificatesLoaded;
    }

    CURLcode setCertificates(CURL *, void *config, void *) {
        mbedtls_ssl_conf_ca_chain((mbedtls_ssl_config *) config, &g_certificates, nullptr);
        return CURLE_OK;
    }
#endif
}

void Http::init() {
    if (g_initialized) {
        return;
    }
    const CURLcode globalResult = curl_global_init(CURL_GLOBAL_ALL);
    if (globalResult != CURLE_OK) {
        Utility::log(Utility::LogLevel::Error,
                     "Http::init: curl_global_init failed: " + std::to_string((int) globalResult));
        return;
    }
    g_share = curl_share_init();
    if (g_share != nullptr) {
        curl_share_setopt(g_share, CURLSHOPT_LOCKFUNC, shareLock);
        curl_share_setopt(g_share, CURLSHOPT_UNLOCKFUNC, shareUnlock);
        curl_share_setopt(g_share, CURLSHOPT_SHARE, CURL_LOCK_DATA_CONNECT);
        curl_share_setopt(g_share, CURLSHOPT_SHARE, CURL_LOCK_DATA_SSL_SESSION);
        curl_share_setopt(g_share, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
    }
    g_initialized = true;
}

bool Http::cleanup() {
    // On Switch this uses the same recursive lock as every HTTP request. This waits for
    // an active transfer and prevents its shared handle from surviving socketExit().
    Utility::NetworkLock lock;
    if (!g_initialized) {
        return true;
    }
    if (g_share != nullptr) {
        const CURLSHcode result = curl_share_cleanup(g_share);
        if (result != CURLSHE_OK) {
            Utility::log(Utility::LogLevel::Error,
                         "Http::cleanup: shared curl handle still in use: " +
                         std::to_string((int) result));
            return false;
        }
        g_share = nullptr;
    }
    curl_global_cleanup();
    g_initialized = false;
    return true;
}

Http::Response Http::perform(const Request &request) {
    Utility::NetworkLock lock;
    Response response;
    CURL *curl = curl_easy_init();
    if (!curl) {
        response.error = "curl_easy_init failed";
        return response;
    }

    char errbuf[CURL_ERROR_SIZE];
    errbuf[0] = 0;
    WriteContext ctx{&response.body, request.maxSize};
    // the network user and password in place of the url ones (TS Silo: its token)
    std::string user, password;
    bool credentials = request.useNetworkCredentials && pplay::Io::get() != nullptr &&
                       pplay::Io::get()->credentialsOf(request.url, &user, &password);
    std::string url = request.useNetworkCredentials && pplay::Io::get() != nullptr
                              ? pplay::Io::get()->withCredentials(request.url)
                              : request.url;
    url = normalizeUrl(url);

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    if (credentials) {
        curl_easy_setopt(curl, CURLOPT_USERNAME, user.c_str());
        curl_easy_setopt(curl, CURLOPT_PASSWORD, password.c_str());
    }
    if (g_share != nullptr) {
        curl_easy_setopt(curl, CURLOPT_SHARE, g_share);
    }
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, headerCallback);
    HeaderContext headerContext{&response.date, &response.location};
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &headerContext);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long) request.timeout);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, (long) std::min(request.timeout, 10));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, request.followRedirects ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, request.followRedirects ? 5L : 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 1L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_ANY);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "pPlay/" APP_VERSION);
    if (pplay::Io::get() != nullptr && !pplay::Io::get()->tlsVerify(request.url, request.context)) {
        // not checked: no certificates read
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_CAINFO, nullptr);
        curl_easy_setopt(curl, CURLOPT_CAPATH, nullptr);
    } else {
        bool parsed = false;
#ifdef PPLAY_CERTIFICATES_ONCE
        parsed = certificatesLoaded() && curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, setCertificates) == CURLE_OK;
        if (parsed) {
            // (no file read by curl)
            curl_easy_setopt(curl, CURLOPT_CAINFO, nullptr);
            curl_easy_setopt(curl, CURLOPT_CAPATH, nullptr);
        }
#endif
#if defined(__PS4__) || defined(__PS5__) || defined(__ANDROID__)
        if (!parsed) {
            curl_easy_setopt(curl, CURLOPT_CAINFO, Utility::getCertificatesPath().c_str());
        }
#elif defined(__LINUX__)
        std::string certificates = Utility::getCertificatesPath();
        if (!parsed && !certificates.empty()) {
            curl_easy_setopt(curl, CURLOPT_CAINFO, certificates.c_str());
        }
#endif
        (void) parsed;
    }

    struct curl_slist *resolve = nullptr;
    if (!request.resolve.empty()) {
        resolve = curl_slist_append(resolve, request.resolve.c_str());
        curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve);
    }
    if (!request.useProxy) {
        curl_easy_setopt(curl, CURLOPT_PROXY, "");
    }
    struct curl_slist *headers = nullptr;
    for (auto &h: request.headers) {
        headers = curl_slist_append(headers, h.c_str());
    }
    if (headers) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }
    if (request.method != "GET") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, request.method.c_str());
    }
    if (!request.body.empty() || request.method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long) request.body.size());
    }

    Utility::log(Utility::LogLevel::Debug, "Http::" + request.method + " " + url);
    CURLcode res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        response.error = std::string(curl_easy_strerror(res)) + (errbuf[0] ? std::string(": ") + errbuf : "");
        Utility::log(Utility::LogLevel::Error, "Http::" + request.method + " " + url + " failed: " + response.error);
    }
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
    char *effective = nullptr;
    if (curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effective) == CURLE_OK && effective) {
        response.effectiveUrl = effective;
    }
    Utility::log(Utility::LogLevel::Debug, "Http::" + request.method + " status=" + std::to_string(response.status)
                                                   + " size=" + std::to_string(response.body.size()));

    if (headers) curl_slist_free_all(headers);
    if (resolve) curl_slist_free_all(resolve);
    curl_easy_cleanup(curl);
    return response;
}

Http::Response Http::get(const std::string &url, int timeout) {
    Request request;
    request.url = url;
    request.timeout = timeout;
    return perform(request);
}

Http::Response Http::postJson(const std::string &url, const std::string &json, int timeout) {
    Request request;
    request.url = url;
    request.method = "POST";
    request.body = json;
    request.timeout = timeout;
    request.headers = {"Content-Type: application/json", "Accept: application/json"};
    return perform(request);
}

std::string Http::normalize(const std::string &url) {
    return normalizeUrl(url);
}

std::string Http::escape(const std::string &value) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c: value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char) c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string Http::unescape(const std::string &value) {
    std::string out;
    out.reserve(value.size());
    for (size_t i = 0; i < value.size(); i++) {
        if (value[i] == '%' && i + 2 < value.size() && isHex(value[i + 1]) && isHex(value[i + 2])) {
            out += (char) ((Utility::hexValue(value[i + 1]) << 4) | Utility::hexValue(value[i + 2]));
            i += 2;
        } else {
            out += value[i];
        }
    }
    return out;
}

std::string Http::origin(const std::string &url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return url;
    }
    size_t slash = url.find('/', scheme + 3);
    return slash == std::string::npos ? url : url.substr(0, slash);
}

std::string Http::resolve(const std::string &base, const std::string &href) {
    if (href.find("://") != std::string::npos) {
        return href;
    }
    if (c2d::Utility::startWith(href, "//")) {
        return base.substr(0, base.find("://") + 1) + href;
    }
    if (c2d::Utility::startWith(href, "/")) {
        return origin(base) + href;
    }
    std::string dir = base.substr(0, base.find_last_of('/') + 1);
    std::string rel = href;
    while (c2d::Utility::startWith(rel, "./")) {
        rel.erase(0, 2);
    }
    return dir + rel;
}
