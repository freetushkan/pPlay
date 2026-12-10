//
// Created by cpasjuste on 02/04/19.
//

#include <SDL_video.h>
#include <algorithm>
#include <cmath>
#include "mpv.h"
#include "utility.h"
#include "io.h"
#ifdef __SMB2__
#include "smb.h"
#endif

#include <vector>
#include <string>
#include <sstream>

// read ahead: the memory setting is the limit (the length one the least)
#define CACHE_SECS_ALL (24 * 3600)

#ifdef __PS4__
extern "C" int ps4_mpv_use_precompiled_shaders;
extern "C" int ps4_mpv_dump_shaders;
#endif

#ifdef __ANDROID__
#include <dirent.h>
#include <sys/stat.h>

// the shader cache (64 hex digits names) of the older versions: in its own directory
static void moveShaderCache(const std::string &configPath, const std::string &cacheDir) {
    DIR *dir = opendir(configPath.c_str());
    if (dir == nullptr) {
        return;
    }
    mkdir(cacheDir.c_str(), 0755);
    while (struct dirent *ent = readdir(dir)) {
        std::string name = ent->d_name;
        if (name.size() == 64 && name.find_first_not_of("0123456789ABCDEFabcdef") == std::string::npos) {
            rename((configPath + "/" + name).c_str(), (cacheDir + "/" + name).c_str());
        }
    }
    closedir(dir);
}
#endif

static void *get_proc_address_mpv(void *unused, const char *name) {
    return SDL_GL_GetProcAddress(name);
}

Mpv::Mpv(const std::string &configPath, bool initRender) {
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Mpv::Mpv: configPath=" + configPath);
#ifdef __PS4__
    ps4_mpv_use_precompiled_shaders = 1;
    ps4_mpv_dump_shaders = 0;
#endif

// read ahead: the memory setting is the limit (the length one the least)
#define CACHE_SECS_ALL (24 * 3600)

    handle = mpv_create();
    if (!handle) {
        pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Mpv::Mpv: error: mpv_create");
        return;
    }

    mpv_set_option_string(handle, "config", "yes");
    mpv_set_option_string(handle, "config-dir", configPath.c_str());
#if defined(__LINUX__) || defined(__ANDROID__)
    // where Utility::getWatchLater() looks (default: ~/.local/state/mpv)
    mpv_set_option_string(handle, "watch-later-directory", (configPath + "/watch_later").c_str());
#endif
    mpv_set_option_string(handle, "osd-scale", "0.5");
    // the fonts apart (libass tries each file of the directory, the shader cache too)
    mpv_set_option_string(handle, "sub-fonts-dir", (configPath + "/fonts").c_str());
    mpv_set_option_string(handle, "osd-fonts-dir", (configPath + "/fonts").c_str());
#ifndef NDEBUG
    mpv_set_option_string(handle, "terminal", "yes");
    mpv_set_option_string(handle, "msg-level", "all=v");
#endif

#ifdef __SWITCH__
    mpv_set_option_string(handle, "vd-lavc-threads", "4");
#else
    mpv_set_option_string(handle, "vd-lavc-threads", "6");
    mpv_set_option_string(handle, "video-sync", "audio");
#endif

    mpv_set_option_string(handle, "audio-normalize-downmix", "yes");
    mpv_set_option_string(handle, "cache-pause", "yes");
    // The default wait is only one second; wait for a useful reserve before resuming.
    mpv_set_option_string(handle, "cache-pause-wait", "5");
    // Apply the same reserve after opening a stream and after seeks.
    mpv_set_option_string(handle, "cache-pause-initial", "yes");
    mpv_set_option_string(handle, "cache-secs", std::to_string(CACHE_SECS_ALL).c_str());
    mpv_set_option_string(handle, "stream-lavf-o", "reconnect_on_network_error=1");
#if defined(__PS4__) || defined(__PS5__)
    mpv_set_option_string(handle, "ignore-path-in-watch-later-config", "yes");
    mpv_set_option_string(handle, "osd-rendering-mode", "normal");
    mpv_set_option_string(handle, "sub-font-provider", "none");
    mpv_set_option_string(handle, "osd-font-provider", "none");
    mpv_set_option_string(handle, "sub-font", "subfont.ttf");
    mpv_set_option_string(handle, "osd-font", "subfont.ttf");
#endif

#ifdef __ANDROID__
    // no fontconfig: the bundled font
    mpv_set_option_string(handle, "sub-font-provider", "none");
    mpv_set_option_string(handle, "osd-font-provider", "none");
    mpv_set_option_string(handle, "sub-font", "subfont.ttf");
    mpv_set_option_string(handle, "osd-font", "subfont.ttf");
    moveShaderCache(configPath, configPath + "/cache");
    mpv_set_option_string(handle, "gpu-shader-cache-dir", (configPath + "/cache").c_str());
#endif

#if MPV_CLIENT_API_VERSION >= MPV_MAKE_VERSION(2, 0)
    mpv_set_option_string(handle, "vo", "libmpv");
#endif

#ifdef __SMB2__
    pplay::Smb::registerStream(handle);
#endif

#ifdef __SWITCH__
    // h264, hevc, vp8/9, mpeg1/2/4, vc1, mjpeg; the rest falls back to software
    mpv_set_option_string(handle, "hwdec-codecs", "all");
#endif

    if (!initRender) {
        mpv_set_option_string(handle, "vid", "no");
        mpv_set_option_string(handle, "aid", "no");
        mpv_set_option_string(handle, "sid", "no");
        mpv_set_option_string(handle, "vo", "null");
        mpv_set_option_string(handle, "ao", "null");
    }

    int res = mpv_initialize(handle);
    if (res) {
        pplay::Utility::log(pplay::Utility::LogLevel::Info,
                            std::string("Mpv::Mpv: error: mpv_initialize:\n") + mpv_error_string(res));

        mpv_terminate_destroy(handle);
        handle = nullptr;
        return;
    }

    // a saved copy opened in place of its network file (see Player::onMpvEvent)
    mpv_hook_add(handle, 0, "on_load", 0);

    watchProperties();

    // pPlay sets these itself (audio filter, volume, speed): not per file
    for (const char *name: {"af", "volume", "speed"}) {
        const char *cmd[] = {"change-list", "watch-later-options", "remove", name, nullptr};
        mpv_command(handle, cmd);
    }

    char *mpvVersion = mpv_get_property_string(handle, "mpv-version");
    std::string versionStr = mpvVersion ? mpvVersion : "unknown";
    pplay::Utility::setMpvVersion(versionStr);
    mpv_node node;
    std::string protoList = "unknown";
    if (mpv_get_property(handle, "protocol-list", MPV_FORMAT_NODE, &node) >= 0) {
        if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list) {
            protoList.clear();
            for (int i = 0; i < node.u.list->num; i++) {
                const mpv_node &v = node.u.list->values[i];
                if (v.format == MPV_FORMAT_STRING && v.u.string) {
                    if (!protoList.empty()) {
                        protoList += " ";
                    }
                    protoList += v.u.string;
                }
            }
        }
        mpv_free_node_contents(&node);
    }
    pplay::Utility::log(pplay::Utility::LogLevel::Info,
                        "Mpv::Mpv: version: " + versionStr + " | protocols: " + protoList);
    if (mpvVersion) {
        mpv_free(mpvVersion);
    }

    // quality preset "best": the values after mpv.conf
    for (const char *name: qualityOptions()) {
        char *value = mpv_get_property_string(handle, name);
        if (value) {
            qualityDefaults[name] = value;
            mpv_free(value);
        }
    }

    if (initRender) {
#if MPV_CLIENT_API_VERSION < MPV_MAKE_VERSION(2, 0)
        mpv_opengl_init_params gl_init_params{get_proc_address_mpv, nullptr, nullptr};
#else
        mpv_opengl_init_params gl_init_params{get_proc_address_mpv, nullptr};
#endif
        mpv_render_param params[]{{MPV_RENDER_PARAM_API_TYPE, (void *) MPV_RENDER_API_TYPE_OPENGL},
                                  {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl_init_params},
                                  {MPV_RENDER_PARAM_INVALID, nullptr}};

        int renderRes = mpv_render_context_create(&context, handle, params);
        if (renderRes < 0) {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug,
                                std::string("Mpv::Mpv: error: mpv_render_context_create: ")
                                        + mpv_error_string(renderRes));
            mpv_terminate_destroy(handle);
            handle = nullptr;
        }
    }
}

Mpv::~Mpv() {
    pplay::Utility::shutdownStage("Mpv destructor: free render context");
    if (context) {
        mpv_render_context_free(context);
    }
    if (handle) {
        pplay::Utility::shutdownStage("Mpv destructor: quit / drain hooks");
        const char *quit[] = {"quit", nullptr};
        mpv_command_async(handle, 0, quit);
        for (;;) {
            mpv_event *event = mpv_wait_event(handle, -1);
            if (event->event_id == MPV_EVENT_HOOK) {
                auto *hook = (mpv_event_hook *) event->data;
                mpv_hook_continue(handle, hook->id);
            } else if (event->event_id == MPV_EVENT_SHUTDOWN) {
                break;
            }
        }
        mpv_terminate_destroy(handle);
    }
    pplay::Utility::shutdownStage("Mpv destructor: complete");
}

int Mpv::load(const std::string &file, LoadType loadType, const std::string &fileOptions) {
    std::string options = fileOptions;
    // the settings of its network
    pplay::Io *io = pplay::Io::get();
    bool verify = io == nullptr || io->tlsVerify(file);
    options += std::string(options.empty() ? "" : ",") + "tls-verify=" + (verify ? "yes" : "no")
               + ",network-timeout=" + std::to_string(io != nullptr ? io->networkTimeout(file) : 15);
    // ffmpeg's TLS has no default CA store on some platforms: the certificates, when checked (the
    // file not read otherwise)
    if (verify) {
        std::string certificates = pplay::Utility::getCertificatesPath();
        if (!certificates.empty()) {
            options += std::string(options.empty() ? "" : ",") + "tls-ca-file=%"
                       + std::to_string(certificates.size()) + "%" + certificates;
        }
    }
    pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Mpv::load(" + file + ")");
    if (handle) {
        // loadfile replace already stops the current file; Append/AppendPlay must not stop it.
        std::string type = "replace";
        if (loadType == LoadType::Append) {
            type = "append";
        } else if (loadType == LoadType::AppendPlay) {
            type = "append-play";
        }
#if MPV_CLIENT_API_VERSION < MPV_MAKE_VERSION(2, 3)
        const char *cmd[] = {"loadfile", file.c_str(), type.c_str(), options.c_str(), nullptr};
#else
        const char *cmd[] = {"loadfile", file.c_str(), type.c_str(), "-1", options.c_str(), nullptr};
#endif
        int res = mpv_command(handle, cmd);
        refresh();
        return res;
    }

    return -1;
}

const std::vector<const char *> &Mpv::qualityOptions() {
    static const std::vector<const char *> names = {"scale",
                                                    "dscale",
                                                    "cscale",
                                                    "correct-downscaling",
                                                    "linear-downscaling",
                                                    "sigmoid-upscaling",
                                                    "deband",
                                                    "hdr-compute-peak",
                                                    "vd-lavc-skiploopfilter",
                                                    "vd-lavc-fast",
                                                    "framedrop",
                                                    "sws-scaler"};
    return names;
}

void Mpv::setQualityPreset(int preset) {
    if (!isAvailable()) {
        return;
    }
    // balanced: cheap scaling (a weak GPU), loop filter skipped on
    // non reference frames; fast: loop filter skipped, fast decoding, late frames not decoded
    std::map<std::string, std::string> values = qualityDefaults;
    if (preset >= 1) {
        for (const char *name: {"scale", "dscale", "cscale", "sws-scaler"}) {
            values[name] = "bilinear";
        }
        for (const char *name:
             {"correct-downscaling", "linear-downscaling", "sigmoid-upscaling", "deband", "hdr-compute-peak"}) {
            values[name] = "no";
        }
        values["vd-lavc-skiploopfilter"] = preset >= 2 ? "all" : "nonref";
    }
    if (preset >= 2) {
        values["vd-lavc-fast"] = "yes";
        values["framedrop"] = "decoder+vo";
    }
    for (auto &value: values) {
        int res = mpv_set_property_string(handle, value.first.c_str(), value.second.c_str());
        if (res < 0) {
            pplay::Utility::log(pplay::Utility::LogLevel::Debug, "Mpv::setQualityPreset: " + value.first + "="
                                                                         + value.second + ": " + mpv_error_string(res));
        }
    }
    pplay::Utility::log(pplay::Utility::LogLevel::Info, "Mpv::setQualityPreset: " + std::to_string(preset));
}

void Mpv::setSubPos(double pos) {
    pos = std::round(pos * 10) / 10;
    if (!isAvailable() || pos == lastSubPos) {
        return;
    }
    if (!subPosInt && mpv_set_property(handle, "sub-pos", MPV_FORMAT_DOUBLE, &pos) == MPV_ERROR_PROPERTY_FORMAT) {
        subPosInt = true;
    }
    if (subPosInt) {
        int64_t value = std::lround(pos);
        if (value == std::lround(lastSubPos)) {
            lastSubPos = pos;
            return;
        }
        mpv_set_property(handle, "sub-pos", MPV_FORMAT_INT64, &value);
    }
    lastSubPos = pos;
}

void Mpv::setSubFontSize(int size) {
    if (isAvailable()) mpv_set_property_string(handle, "sub-font-size", std::to_string(size).c_str());
}
void Mpv::setSubColor(const std::string &color) {
    if (isAvailable()) mpv_set_property_string(handle, "sub-color", color.c_str());
}
void Mpv::setSubOutlineColor(const std::string &color) {
    if (isAvailable()) mpv_set_property_string(handle, "sub-border-color", color.c_str());
}

void Mpv::setCache(int megabytes) {
    if (!isAvailable()) {
        return;
    }
    // The old seconds control never changed this fixed read-ahead horizon.
    mpv_set_property_string(handle, "cache-secs", std::to_string(CACHE_SECS_ALL).c_str());
    mpv_set_property_string(handle, "demuxer-max-bytes", (std::to_string(std::max(10, megabytes)) + "MiB").c_str());
}
