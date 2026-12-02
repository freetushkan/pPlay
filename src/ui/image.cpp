//
// Image files to textures (see image.h).
//

#include <algorithm>
#include <cstring>

#include "image.h"
#include "utility.h"

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>
#include <libswscale/swscale.h>
}

using namespace c2d;

namespace {

    c2d::Texture *loadFfmpeg(const std::string &path, const c2d::Vector2i &maxSize, std::string *error) {
        AVFormatContext *fmt = nullptr;
        AVCodecContext *ctx = nullptr;
        AVPacket *pkt = nullptr;
        AVFrame *frame = nullptr;
        SwsContext *sws = nullptr;
        uint8_t *scaledData[4] = {nullptr, nullptr, nullptr, nullptr};
        int scaledLinesize[4] = {0, 0, 0, 0};
        c2d::Texture *texture = nullptr;
        bool got = false;
        int index;
        const AVCodec *codec;

        if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) {
            if (error) {
                *error = "unknown image format";
            }
            return nullptr;
        }
        avformat_find_stream_info(fmt, nullptr);
        index = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (index < 0 || !(codec = avcodec_find_decoder(fmt->streams[index]->codecpar->codec_id))) {
            if (error) {
                *error = "no image decoder";
            }
            goto end;
        }
        if (!(ctx = avcodec_alloc_context3(codec))
            || avcodec_parameters_to_context(ctx, fmt->streams[index]->codecpar) < 0
            || avcodec_open2(ctx, codec, nullptr) < 0) {
            if (error) {
                *error = std::string("can't open the ") + codec->name + " decoder";
            }
            goto end;
        }

        pkt = av_packet_alloc();
        frame = av_frame_alloc();
        while (!got && av_read_frame(fmt, pkt) >= 0) {
            if (pkt->stream_index == index && avcodec_send_packet(ctx, pkt) >= 0) {
                got = avcodec_receive_frame(ctx, frame) == 0;
            }
            av_packet_unref(pkt);
        }
        if (!got) {
            // flush (decoders with delay)
            avcodec_send_packet(ctx, nullptr);
            got = avcodec_receive_frame(ctx, frame) == 0;
        }
        if (!got || frame->width <= 0 || frame->height <= 0) {
            if (error) {
                *error = std::string("can't decode the ") + codec->name + " image";
            }
            goto end;
        }

        {
            // fit in maxSize, keep the aspect ratio
            float scale = std::min(1.0f, std::min((float) maxSize.x / (float) frame->width,
                                                  (float) maxSize.y / (float) frame->height));
            int w = std::max(1, (int) ((float) frame->width * scale));
            int h = std::max(1, (int) ((float) frame->height * scale));
            sws = sws_getContext(frame->width, frame->height, (AVPixelFormat) frame->format, w, h, AV_PIX_FMT_RGBA,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!sws) {
                if (error) {
                    *error = "can't convert the image";
                }
                goto end;
            }
            // Keep libswscale's output away from the renderer-owned pixel buffer.
            // Its destination uses FFmpeg's aligned image layout; copy only active
            // RGBA bytes into the texture after verifying the output geometry.
            const int scaledBufferSize = av_image_alloc(
                scaledData, scaledLinesize, w, h, AV_PIX_FMT_RGBA, 32);
            const size_t rowBytes = static_cast<size_t>(w) * 4u;
            if (scaledBufferSize < 0 || scaledData[0] == nullptr ||
                scaledLinesize[0] < 0 || static_cast<size_t>(scaledLinesize[0]) < rowBytes) {
                if (error) {
                    *error = "can't allocate the scaled image";
                }
                goto end;
            }
            const int scaledRows = sws_scale(
                sws, frame->data, frame->linesize, 0, frame->height, scaledData, scaledLinesize);
            if (scaledRows != h) {
                if (error) {
                    *error = "incomplete image scaling";
                }
                goto end;
            }

            texture = new C2DTexture(c2d::Vector2i{w, h}, c2d::Texture::Format::RGBA8);
            uint8_t *pixels = nullptr;
            int pitch = 0;
            if (!texture->available || texture->lock(&pixels, &pitch) != 0 ||
                pixels == nullptr || pitch < 0 || static_cast<size_t>(pitch) < rowBytes) {
                delete (texture);
                texture = nullptr;
                if (error) {
                    *error = "can't create the texture";
                }
                goto end;
            }
            for (int y = 0; y < h; ++y) {
                std::memcpy(pixels + static_cast<size_t>(y) * static_cast<size_t>(pitch),
                            scaledData[0] + static_cast<size_t>(y) *
                                static_cast<size_t>(scaledLinesize[0]),
                            rowBytes);
            }
            texture->unlock();
        }

    end:
        if (scaledData[0] != nullptr) {
            av_freep(&scaledData[0]);
        }
        if (sws) {
            sws_freeContext(sws);
        }
        if (frame) {
            av_frame_free(&frame);
        }
        if (pkt) {
            av_packet_free(&pkt);
        }
        if (ctx) {
            avcodec_free_context(&ctx);
        }
        avformat_close_input(&fmt);
        return texture;
    }
}

namespace pplay::Image {

    c2d::Texture *load(const std::string &path, const c2d::Vector2i &maxSize, std::string *error) {
        auto *texture = new C2DTexture(path);
        if (texture->available && texture->getTextureSize().x > 0 && texture->getTextureSize().y > 0) {
            return texture;
        }
        delete (texture);
        return loadFfmpeg(path, maxSize, error);
    }

    c2d::Color average(c2d::Texture *texture) {
        uint8_t *pixels = nullptr;
        int pitch = 0;
        Vector2i size = texture->getTextureSize();
        if (texture->lock(&pixels, &pitch) != 0 || pixels == nullptr || size.x <= 0 || size.y <= 0) {
            return Color::Black;
        }
        // the pixels kept by the texture: read only, no unlock (upload)
        uint64_t sum[3] = {0, 0, 0}, count = 0;
        int step = std::max(1, std::min(size.x, size.y) / 64);
        for (int y = 0; y < size.y; y += step) {
            const uint8_t *row = pixels + (size_t) y * pitch;
            for (int x = 0; x < size.x; x += step) {
                sum[0] += row[x * 4];
                sum[1] += row[x * 4 + 1];
                sum[2] += row[x * 4 + 2];
                count++;
            }
        }
        return {(uint8_t) (sum[0] / count), (uint8_t) (sum[1] / count), (uint8_t) (sum[2] / count), 255};
    }
}
