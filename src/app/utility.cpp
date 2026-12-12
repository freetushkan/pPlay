//
// Created by cpasjuste on 03/10/18.
//

#include <dirent.h>
#include <sstream>
#include <iomanip>
#include <codecvt>
#include <locale>
#include <fstream>
#include <ctime>

#include "cross2d/c2d.h"
#include "i18n.h"

#ifdef __SWITCH__
#if __has_include("cross2d/platforms/switch/switch_sys.h")
#include "cross2d/platforms/switch/switch_sys.h"
#elif __has_include("platforms/switch/switch_sys.h")
#include "platforms/switch/switch_sys.h"
#endif
#endif

#include "utility.h"
#include "io.h"
#include "poster_cache.h"
#include <string>
#include <vector>
#ifdef __PS5__
#include <openssl/evp.h>
#include <ps5/klog.h>
#else
#include <mbedtls/md5.h>
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#endif
#include <cstdio>
#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>

#include <algorithm>
#include <cstring>
#include <cstdint>

#include <chrono>
#include <mutex>

using namespace pplay;
static Utility::LogLevel g_logLevel = Utility::LogLevel::Info;
static c2d::Color g_accentColor = c2d::Color(16, 120, 200, 255);
static std::string g_dataPath;
static std::string g_logHeader;

static void writeLog(const std::string &message);

void Utility::setDataPath(const std::string &path) {
    g_dataPath = path;
    if (!g_dataPath.empty() && g_dataPath.back() != '/') {
        g_dataPath += "/";
    }
}

const std::string &Utility::getDataPath() {
    return g_dataPath;
}

std::string Utility::getMediaInfoPath(const c2d::Io::File &file) {
    std::string hash = std::to_string(std::hash<std::string>()(file.path));
    return getDataPath() + "cache/" + hash + ".info";
}

std::vector<std::string> Utility::getMediaExtensions() {
    return {".8svx", ".aac", ".ac3",  ".aif",  ".aiff", ".ape", ".asf", ".avi",  ".dsf",  ".dts", ".dv",
            ".eac3", ".flac", ".flv", ".m2ts", ".m2v", ".m4a", ".m4b", ".m4v", ".mka", ".mkv",  ".mov",
            ".mp3",  ".mp4", ".mpc", ".mpeg", ".mpg",  ".mts", ".oga", ".ogg",  ".ogv", ".opus", ".rmvb",
            ".swf",  ".ts",  ".tta", ".vob",  ".wav",  ".webm", ".wma", ".wmv",  ".wv",  ".3gp",  ".m3u", ".m3u8"};
}

bool Utility::isMedia(const c2d::Io::File &file) {

    if (file.type == c2d::Io::Type::File) {
        std::vector<std::string> extensions = getMediaExtensions();
        for (auto &ext: extensions) {
            if (c2d::Utility::endsWith(file.name, ext, false)) {
                return true;
            }
        }
    }

    return false;
}

int Utility::hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool Utility::isValidHexColor(const std::string &hex) {
    const size_t offset = !hex.empty() && hex[0] == '#' ? 1 : 0;
    if (hex.size() - offset != 6) {
        return false;
    }
    for (size_t i = offset; i < hex.size(); i++) {
        if (hexValue(hex[i]) < 0) {
            return false;
        }
    }
    return true;
}

c2d::Color Utility::hexToColor(const std::string &hex) {
    if (!isValidHexColor(hex)) {
        return c2d::Color(16, 120, 200, 255);
    }
    const size_t offset = hex[0] == '#' ? 1 : 0;
    auto byteAt = [&](size_t i) -> uint8_t {
        return (uint8_t) ((hexValue(hex[offset + i]) << 4) | hexValue(hex[offset + i + 1]));
    };
    return c2d::Color(byteAt(0), byteAt(2), byteAt(4), 255);
}

void Utility::setAccentColor(const std::string &hex) {
    g_accentColor = hexToColor(hex);
}

c2d::Color &Utility::getAccentColor() {
    return g_accentColor;
}

std::string Utility::formatTime(double seconds) {

    if (seconds <= 0) {
        return "00:00:00";
    }

    int h((int) seconds / 3600);
    int min((int) seconds / 60 - h * 60);
    int sec((int) seconds - (h * 60 + min) * 60);

    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << h << ":";
    oss << std::setfill('0') << std::setw(2) << min << ":";
    oss << std::setfill('0') << std::setw(2) << sec;

    return oss.str();
}

static std::string convertToString(double num) {
    std::ostringstream convert;
    convert << num;
    return convert.str();
}

static double roundOff(double n) {
    double d = n * 100.0;
    int i = (int) lround(d); //(int) (d + 0.5);
    d = (float) i / 100.0;
    return d;
}

std::string Utility::formatSize(uint64_t size) {

    static const char *sizes[] = {"B", "KB", "MB", "GB", "TB"};
    int div = 0;
    uint64_t rem = 0;

    while (size >= 1024 && (size_t) div + 1 < (sizeof sizes / sizeof *sizes)) {
        rem = size % 1024;
        div++;
        size /= 1024;
    }

    double size_d = (float) size + (float) rem / 1024.0;
    return convertToString(roundOff(size_d)) + " " + sizes[div];
}

void Utility::setLogLevel(Utility::LogLevel level) {
    bool wasOff = g_logLevel == Utility::LogLevel::Off;
    g_logLevel = level;
    if (wasOff && level != Utility::LogLevel::Off && !g_logHeader.empty()) {
        writeLog(g_logHeader);
    }
}

Utility::LogLevel Utility::getLogLevel() {
    return g_logLevel;
}

#ifdef __SWITCH__
static std::recursive_mutex &networkMutex() {
    static std::recursive_mutex mutex;
    return mutex;
}

Utility::NetworkLock::NetworkLock() {
    networkMutex().lock();
}

Utility::NetworkLock::~NetworkLock() {
    networkMutex().unlock();
}
#else
Utility::NetworkLock::NetworkLock() = default;

Utility::NetworkLock::~NetworkLock() = default;
#endif

void Utility::shutdownStage(const char *stage, bool begin) {
    if (g_dataPath.empty()) return;
    std::ofstream out(g_dataPath + "shutdown.log", begin ? std::ios::trunc : std::ios::app);
    if (out) {
        out << stage << std::endl;
    }
}

void Utility::log(Utility::LogLevel level, const std::string &message) {
    if ((int) level > (int) g_logLevel || g_logLevel == Utility::LogLevel::Off) {
        return;
    }
    writeLog(message);
}

void Utility::setLogHeader(const std::string &header) {
    g_logHeader = header;
    if (g_logLevel != Utility::LogLevel::Off) {
        writeLog(header);
    }
}

std::string Utility::getLogPath() {
    return g_dataPath.empty() ? "" : g_dataPath + "pplay.log";
}

bool Utility::clearLog() {
    std::string path = getLogPath();
    if (path.empty()) {
        return false;
    }
    std::remove(path.c_str());
    if (!g_logHeader.empty() && g_logLevel != Utility::LogLevel::Off) {
        writeLog(g_logHeader);
    }
    return true;
}

static void writeLog(const std::string &message) {
#ifdef __PS4__
    sceKernelDebugOutText(0, ("[pPlay] " + message + "\n").c_str());
#elif __PS5__
    klog_printf("[pPlay] %s\n", message.c_str());
#endif
    if (g_dataPath.empty()) {
        return;
    }
    std::string path = Utility::getLogPath();
    bool writeBom = !Utility::fileExists(path);
    std::ofstream out(path, std::ios::app);
    if (!out.is_open()) {
        return;
    }
    if (writeBom) {
        const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
        out.write((const char *) bom, 3);
    }
    auto now = std::chrono::system_clock::now();
    auto now_ms = std::chrono::time_point_cast<std::chrono::milliseconds>(now);
    long long raw_ms = now_ms.time_since_epoch().count();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_info;
    gmtime_r(&t, &tm_info);
    int ms = raw_ms % 1000;
    std::ostringstream time_ss;
    time_ss << std::put_time(&tm_info, "%Y.%m.%d %H:%M:%S") << "." << std::setfill('0') << std::setw(3) << ms;
    out << time_ss.str() << " UTC (" << raw_ms << ") | " << message << "\n";
}

std::string Utility::md5hash(const std::string &input) {
    unsigned char output[16];

#ifdef __PS5__
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    if (context != nullptr) {
        if (EVP_DigestInit_ex(context, EVP_md5(), nullptr) == 1) {
            EVP_DigestUpdate(context, input.c_str(), input.length());
            unsigned int length = 0;
            EVP_DigestFinal_ex(context, output, &length);
        }
        EVP_MD_CTX_free(context);
    }
#else
    mbedtls_md5_context ctx;
    mbedtls_md5_init(&ctx);
#if MBEDTLS_VERSION_MAJOR >= 3
    // 3.x (Android): the "_ret" ones renamed
    mbedtls_md5_starts(&ctx);
    mbedtls_md5_update(&ctx, (const unsigned char *) input.c_str(), input.length());
    mbedtls_md5_finish(&ctx, output);
#else
    mbedtls_md5_starts_ret(&ctx);
    mbedtls_md5_update_ret(&ctx, (const unsigned char *) input.c_str(), input.length());
    mbedtls_md5_finish_ret(&ctx, output);
#endif
    mbedtls_md5_free(&ctx);
#endif

    std::stringstream ss;
    for (int i = 0; i < 16; i++) {
        ss << std::hex << std::setw(2) << std::setfill('0') << (int) output[i];
    }
    return ss.str();
}

std::string Utility::sha256hash(const std::string &input) {
    unsigned char output[32] = {};
#ifdef __PS5__
    unsigned int length = 0;
    if (EVP_Digest(input.data(), input.size(), output, &length, EVP_sha256(), nullptr) != 1 || length != 32) {
        return {};
    }
#else
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
#if MBEDTLS_VERSION_MAJOR >= 3
    int status = mbedtls_sha256_starts(&ctx, 0);
    if (status == 0) status = mbedtls_sha256_update(&ctx, reinterpret_cast<const unsigned char *>(input.data()), input.size());
    if (status == 0) status = mbedtls_sha256_finish(&ctx, output);
#else
    int status = mbedtls_sha256_starts_ret(&ctx, 0);
    if (status == 0) status = mbedtls_sha256_update_ret(&ctx, reinterpret_cast<const unsigned char *>(input.data()), input.size());
    if (status == 0) status = mbedtls_sha256_finish_ret(&ctx, output);
#endif
    mbedtls_sha256_free(&ctx);
    if (status != 0) return {};
#endif
    static const char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (unsigned char byte : output) {
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 15]);
    }
    return result;
}

bool Utility::deleteFile(const std::string &path) {
    if (std::remove(path.c_str()) == 0) {
        return true;
    } else {
        return false;
    }
}

bool Utility::fileExists(const std::string &path) {
    if (FILE *file = std::fopen(path.c_str(), "r")) {
        std::fclose(file);
        return true;
    }
    return false;
}

// mpv 0.39 names the urls watch later files by their base name too, with
// ignore-path-in-watch-later-config (its url check is made on an unset string)
#ifdef __PS5__
static bool watchLaterUrlBaseName = true;
#else
static bool watchLaterUrlBaseName = false;
#endif

void Utility::setMpvVersion(const std::string &version) {
    // "mpv 0.39.0", "mpv v0.39.0-..."
    int major = -1, minor = -1;
    size_t digit = version.find_first_of("0123456789");
    if (digit != std::string::npos) {
        sscanf(version.c_str() + digit, "%d.%d", &major, &minor);
    }
    watchLaterUrlBaseName = major == 0 && minor == 39;
    log(LogLevel::Info, "Utility: watch later url base name: " + std::to_string(watchLaterUrlBaseName ? 1 : 0));
}

#if defined(__PS4__) || defined(__PS5__)
// mpv mp_is_url: "proto://", proto made of letters, digits, '+', '-', '.'
static bool isMpvUrl(const std::string &path) {
    size_t sep = path.find("://");
    if (sep == std::string::npos || sep == 0) {
        return false;
    }
    for (size_t i = 0; i < sep; i++) {
        unsigned char c = path[i];
        if (!isalnum(c) && c != '+' && c != '-' && c != '.') {
            return false;
        }
    }
    return true;
}
#endif

std::string Utility::getWatchLater(const std::string &video_path) {
    std::string mpvPath = video_path;
#ifdef __SMB2__
    if (c2d::Utility::startWith(mpvPath, "smb://")) {
        std::replace(mpvPath.begin(), mpvPath.end(), '\\', '/');
        mpvPath.replace(0, strlen("smb://"), "smb2://");
    }
#endif
#if defined(__PS4__) || defined(__PS5__)
    // ignore-path-in-watch-later-config: mpv hashes the part after the last slash
    // (urls: full, but mpv 0.39)
    const bool basename = !isMpvUrl(mpvPath) || watchLaterUrlBaseName;
#elif defined(__LINUX__) || defined(__ANDROID__)
    // the whole path
    const bool basename = false;
#else
    const bool basename = !mpvPath.empty() && mpvPath[0] == '/';
#endif
    size_t last_slash = mpvPath.find_last_of('/');
    if (basename && last_slash != std::string::npos) {
        mpvPath = mpvPath.substr(last_slash + 1);
    }
    std::string hash = pplay::Utility::md5hash(mpvPath);
    std::transform(hash.begin(), hash.end(), hash.begin(), ::toupper);
    std::string path = getDataPath() + "mpv/watch_later/" + hash;
    log(LogLevel::Trace,
        "Utility::getWatchLater video_path=" + video_path + " mpv_path=" + mpvPath + " wl_path=" + path);
    return path;
}

// the watch later files read once in a while (the rows ask often, a slow storage): changed
// by mpv in the background too, so kept a few seconds only, dropped on own writes
namespace {
    struct WatchLaterInfo {
        bool exists = false;
        bool watched = false;
        double position = 0;
        std::chrono::steady_clock::time_point read;
    };
    std::mutex g_watchLaterMutex;
    std::unordered_map<std::string, WatchLaterInfo> g_watchLater;
    constexpr int WatchLaterKeepSecs = 3;
}

#define WATCHED_MARK "# pplay: watched"

static WatchLaterInfo readWatchLater(const std::string &path) {
    auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(g_watchLaterMutex);
        auto it = g_watchLater.find(path);
        if (it != g_watchLater.end() && now - it->second.read < std::chrono::seconds(WatchLaterKeepSecs)) {
            return it->second;
        }
    }
    WatchLaterInfo info;
    info.read = now;
    FILE *f = fopen(path.c_str(), "rb");
    if (f != nullptr) {
        info.exists = true;
        char line[256];
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (std::strncmp(line, WATCHED_MARK, strlen(WATCHED_MARK)) == 0) {
                info.watched = true;
            } else if (std::strncmp(line, "start=", 6) == 0) {
                info.position = std::atof(line + 6);
                break;
            }
        }
        fclose(f);
    }
    std::lock_guard<std::mutex> lock(g_watchLaterMutex);
    // (a size bound: the oldest ones not tracked, all dropped)
    if (g_watchLater.size() > 4096) {
        g_watchLater.clear();
    }
    g_watchLater[path] = info;
    return info;
}

void Utility::forgetWatchLater(const std::string &video_path) {
    std::lock_guard<std::mutex> lock(g_watchLaterMutex);
    if (video_path.empty()) {
        g_watchLater.clear();
    } else {
        g_watchLater.erase(getWatchLater(video_path));
    }
}

bool Utility::isWatchLaterExist(const std::string &video_path) {
    return readWatchLater(getWatchLater(video_path)).exists;
}

void Utility::fixWatchLater(const std::string &video_path) {
    // audio files: "aid=no" saved while the visualizer had the track, the file then fails to load
    std::string path = getWatchLater(video_path);
    std::ifstream in(path);
    if (!in.is_open()) {
        return;
    }
    std::string text, line;
    bool changed = false;
    while (std::getline(in, line)) {
        if (line == "aid=no" || line.rfind("lavfi-complex=", 0) == 0) {
            changed = true;
            continue;
        }
        text += line + "\n";
    }
    in.close();
    if (changed) {
        forgetWatchLater(video_path);
        std::ofstream out(path, std::ios::trunc);
        out << text;
        log(LogLevel::Info, "Utility::fixWatchLater: " + path);
    }
}

double Utility::watchLaterPosition(const std::string &video_path) {
    return readWatchLater(getWatchLater(video_path)).position;
}

bool Utility::isWatchLaterNearEnd(const std::string &video_path, double duration) {
    constexpr double MinRemainingSeconds = 10.0;
    if (duration <= 0.0) {
        return false;
    }
    const WatchLaterInfo info = readWatchLater(getWatchLater(video_path));
    return info.exists && info.position > 0.0 && duration - info.position <= MinRemainingSeconds;
}

// "watched": the end kept, with a mark (a comment for mpv) so it starts over

bool Utility::setWatchLaterWatched(const std::string &video_path, double duration) {
    std::string path = getWatchLater(video_path);
    forgetWatchLater(video_path);
    if (pplay::Io::get() != nullptr) {
        pplay::Io::get()->create(path.substr(0, path.find_last_of('/')));
    }
    FILE *f = fopen(path.c_str(), "wb");
    if (f == nullptr) {
        return false;
    }
    fprintf(f, WATCHED_MARK "\nstart=%.6f\n", duration);
    fclose(f);
    return true;
}

bool Utility::isWatchLaterWatched(const std::string &video_path) {
    return readWatchLater(getWatchLater(video_path)).watched;
}

bool Utility::deleteWatchLater(const std::string &video_path) {
    std::string path = getWatchLater(video_path);
    forgetWatchLater(video_path);
    if (fileExists(path)) {
        return deleteFile(path);
    }
    return false;
}

std::string Utility::formatMinutes(int minutes) {
    int hours = minutes / 60, rest = minutes % 60;
    std::string text;
    if (hours > 0) {
        text = std::to_string(hours) + " " + pplay::tr("h");
    }
    if (rest > 0 || hours == 0) {
        text += (text.empty() ? "" : " ") + std::to_string(rest) + " " + pplay::tr("min");
    }
    return text;
}

static std::atomic<int> g_watchedTolerance{0};

void Utility::setWatchedTolerance(int seconds) {
    g_watchedTolerance = seconds;
}

bool Utility::isNearEnd(double position, double duration) {
    int tolerance = g_watchedTolerance;
    return tolerance > 0 && duration > 0 && position > 0 && duration - position <= tolerance;
}

#if defined(__SWITCH__)
// the system store exported as PEM once per run
std::string Utility::getCertificatesPath() {
    static std::once_flag once;
    static std::string path;
    std::call_once(once, [] {
        if (R_FAILED(sslInitialize(1))) {
            Utility::log(LogLevel::Error, "Utility: ssl service not available");
            return;
        }
        u32 all = (u32) SslCaCertificateId_All, size = 0, count = 0;
        std::vector<u8> buffer;
        if (R_SUCCEEDED(sslGetCertificateBufSize(&all, 1, &size)) && size > 0) {
            buffer.resize(size);
            if (R_FAILED(sslGetCertificates(buffer.data(), size, &all, 1, &count))) {
                count = 0;
            }
        }
        sslExit();
        static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string pem;
        auto *infos = (SslBuiltInCertificateInfo *) buffer.data();
        int written = 0;
        for (u32 i = 0; i < count; i++) {
            if (infos[i].status != SslTrustedCertStatus_EnabledTrusted || infos[i].cert_data == nullptr) {
                continue;
            }
            std::string text;
            const u8 *d = infos[i].cert_data;
            for (u64 j = 0; j < infos[i].cert_size; j += 3) {
                u32 n = (u32) d[j] << 16;
                if (j + 1 < infos[i].cert_size) n |= (u32) d[j + 1] << 8;
                if (j + 2 < infos[i].cert_size) n |= d[j + 2];
                text += b64[(n >> 18) & 63];
                text += b64[(n >> 12) & 63];
                text += j + 1 < infos[i].cert_size ? b64[(n >> 6) & 63] : '=';
                text += j + 2 < infos[i].cert_size ? b64[n & 63] : '=';
            }
            pem += "-----BEGIN CERTIFICATE-----\n";
            for (size_t k = 0; k < text.size(); k += 64) {
                pem += text.substr(k, 64) + "\n";
            }
            pem += "-----END CERTIFICATE-----\n";
            written++;
        }
        std::string file = getDataPath() + "system_ca.pem";
        FILE *f = written > 0 ? fopen(file.c_str(), "wb") : nullptr;
        if (f != nullptr) {
            fwrite(pem.data(), 1, pem.size(), f);
            fclose(f);
            path = file;
        }
        Utility::log(LogLevel::Info, "Utility: system certificates: " + std::to_string(written));
    });
    return path;
}
#elif defined(__PS4__) || defined(__PS5__) || defined(__ANDROID__)
std::string Utility::getCertificatesPath() {
    return getDataPath() + "cacert.pem";
}
#elif defined(__LINUX__)
std::string Utility::getCertificatesPath() {
    static const char *paths[] = {
            "/etc/ssl/certs/ca-certificates.crt",
            "/etc/pki/tls/certs/ca-bundle.crt",
            "/etc/ssl/ca-bundle.pem",
            "/etc/pki/tls/cacert.pem",
            "/etc/ssl/cert.pem",
    };
    for (const char *path: paths) {
        if (fileExists(path)) {
            return path;
        }
    }
    return "";
}
#else
std::string Utility::getCertificatesPath() {
    return "";
}
#endif

std::string Utility::getKeysString(unsigned int keys) {
    if (keys == 0) {
        return "";
    }

    static const std::pair<unsigned int, const char *> btns[] = {
            {c2d::Input::Up, "Up"},       {c2d::Input::Down, "Down"},    {c2d::Input::Left, "Left"},
            {c2d::Input::Right, "Right"}, {c2d::Input::LB, "LB"},        {c2d::Input::RB, "RB"},
            {c2d::Input::LT, "LT"},       {c2d::Input::RT, "RT"},        {c2d::Input::A, "A"},
            {c2d::Input::B, "B"},         {c2d::Input::X, "X"},          {c2d::Input::Y, "Y"},
            {c2d::Input::Start, "Start"}, {c2d::Input::Select, "Select"}};

    std::string res = "Keys(" + std::to_string(keys) + "): ";
    for (const auto &[bit, name]: btns) {
        if (keys & bit) {
            res += std::string(name) + " ";
        }
    }
    return res;
}

void Utility::setCpuClock(const CpuClock &clock) {
#ifdef __SWITCH__
    if (clock == CpuClock::Min) {
        if (c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu)
            != c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu, true)) {
            int clock_old = c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu);
            c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Cpu, (int) c2d::SwitchSys::CPUClock::Stock);
            c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Gpu, (int) c2d::SwitchSys::GPUClock::Stock);
            c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Emc, (int) c2d::SwitchSys::EMCClock::Stock);
            printf("restoring cpu speed (old: %i, new: %i)\n", clock_old,
                   c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu));
        }
    } else {
        int clock_old = c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu);
        c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Cpu, (int) c2d::SwitchSys::CPUClock::Max);
        c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Gpu, (int) c2d::SwitchSys::GPUClock::Max);
        c2d::SwitchSys::setClock(c2d::SwitchSys::Module::Emc, (int) c2d::SwitchSys::EMCClock::Max);
        printf("setting max cpu speed (old: %i, new: %i)\n", clock_old,
               c2d::SwitchSys::getClock(c2d::SwitchSys::Module::Cpu));
    }
#else
    (void) clock;
#endif
}

int Utility::clearCache() {
    int count = pplay::PosterCache::clear();
    // the media information files only
    std::string dir = getDataPath() + "cache/";
    DIR *d = opendir(dir.c_str());
    if (d != nullptr) {
        std::vector<std::string> names;
        while (struct dirent *entry = readdir(d)) {
            std::string name = entry->d_name;
            if (c2d::Utility::endsWith(name, ".info")) {
                names.push_back(name);
            }
        }
        closedir(d);
        for (auto &name: names) {
            count += deleteFile(dir + name) ? 1 : 0;
        }
    }
    log(LogLevel::Info, "Utility: cache cleared, " + std::to_string(count) + " files");
    return count;
}
