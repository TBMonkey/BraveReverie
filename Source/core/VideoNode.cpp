#include "MainScene.h"
#include "VideoNode.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/channel_layout.h>
}

#include <AL/al.h>
#include <AL/alc.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

// Two-stream VP9 POC: colour + alpha, straight-alpha RGBA upload, Opus through OpenAL. The production
// player (content_families.md §2.2) moves to planar Y/U/V/A and a worker; this API stays.

namespace
{
constexpr int kMaxCatchUp = 4;

void logAvError(const char* what, int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    std::printf("VIDEO: %s: %s\n", what, buf);
}
}  // namespace

struct VideoNode::Impl
{
    AVFormatContext* fmt     = nullptr;
    AVCodecContext* colorCtx = nullptr;
    AVCodecContext* alphaCtx = nullptr;
    SwsContext* sws          = nullptr;
    AVPixelFormat swsSrc     = AV_PIX_FMT_NONE;

    int colorStream = -1;
    int alphaStream = -1;
    int width       = 0;
    int height      = 0;
    double fps      = 30.0;
    bool loop       = true;
    bool eof        = false;
    bool flushed    = false;
    bool finished   = false;

    std::deque<AVFrame*> colorQ;
    std::deque<AVFrame*> alphaQ;
    std::vector<uint8_t> rgba;
    int frames           = 0;
    int readRc           = 0;
    int64_t skipUntilPts = 0;

    AVFormatContext* audioFmt = nullptr;
    std::vector<int16_t> pcm;
    size_t pcmPos          = 0;
    ALuint source          = 0;
    ALuint audioBuffers[4] = {};
    bool audioStarted      = false;
    bool audioEnabled      = true;

    ~Impl() { close(); }

    void close()
    {
        if (source)
        {
            alSourceStop(source);
            alDeleteSources(1, &source);
            source = 0;
            alDeleteBuffers(4, audioBuffers);
        }
        clearQ(colorQ);
        clearQ(alphaQ);
        if (sws)
        {
            sws_freeContext(sws);
            sws = nullptr;
        }
        if (colorCtx)
        {
            avcodec_free_context(&colorCtx);
        }
        if (alphaCtx)
        {
            avcodec_free_context(&alphaCtx);
        }
        if (fmt)
        {
            avformat_close_input(&fmt);
        }
    }

    static void clearQ(std::deque<AVFrame*>& q)
    {
        while (!q.empty())
        {
            AVFrame* f = q.front();
            q.pop_front();
            av_frame_free(&f);
        }
    }

    static AVCodecContext* openCodec(AVFormatContext* f, int index)
    {
        AVCodecParameters* par = f->streams[index]->codecpar;
        const AVCodec* codec   = avcodec_find_decoder(par->codec_id);
        if (codec == nullptr)
        {
            std::printf("VIDEO: no decoder for stream %d (codec %s)\n", index, avcodec_get_name(par->codec_id));
            return nullptr;
        }
        AVCodecContext* ctx = avcodec_alloc_context3(codec);
        if (ctx == nullptr)
        {
            return nullptr;
        }
        if (avcodec_parameters_to_context(ctx, par) < 0 || avcodec_open2(ctx, codec, nullptr) < 0)
        {
            std::printf("VIDEO: cannot open decoder for stream %d (%s)\n", index, codec->name);
            avcodec_free_context(&ctx);
            return nullptr;
        }
        ctx->thread_count = 1;
        return ctx;
    }

    bool sendPacket(AVCodecContext* ctx, AVPacket* pkt, std::deque<AVFrame*>& q)
    {
        if (ctx == nullptr)
        {
            return false;
        }
        int r = avcodec_send_packet(ctx, pkt);
        if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_EOF)
        {
            logAvError("send_packet", r);
        }
        while (true)
        {
            AVFrame* frame = av_frame_alloc();
            if (frame == nullptr)
            {
                return false;
            }
            r = avcodec_receive_frame(ctx, frame);
            if (r == 0)
            {
                q.push_back(frame);
                continue;
            }
            av_frame_free(&frame);
            if (r != AVERROR(EAGAIN) && r != AVERROR_EOF)
            {
                logAvError("receive_frame", r);
            }
            break;
        }
        return true;
    }

    void flush(AVCodecContext* ctx, std::deque<AVFrame*>& q)
    {
        if (ctx == nullptr)
        {
            return;
        }
        avcodec_send_packet(ctx, nullptr);
        while (true)
        {
            AVFrame* frame = av_frame_alloc();
            if (frame == nullptr)
            {
                return;
            }
            int r = avcodec_receive_frame(ctx, frame);
            if (r == 0)
            {
                q.push_back(frame);
                continue;
            }
            av_frame_free(&frame);
            break;
        }
    }

    bool seekTo(double seconds)
    {
        if (fmt == nullptr || colorStream < 0)
        {
            return false;
        }
        AVStream* st     = fmt->streams[colorStream];
        const int64_t ts = static_cast<int64_t>(std::llround(seconds / av_q2d(st->time_base)));
        const int r      = av_seek_frame(fmt, colorStream, ts, AVSEEK_FLAG_BACKWARD);
        if (r < 0)
        {
            logAvError("seek", r);
            return false;
        }
        if (colorCtx)
        {
            avcodec_flush_buffers(colorCtx);
        }
        if (alphaCtx)
        {
            avcodec_flush_buffers(alphaCtx);
        }
        clearQ(colorQ);
        clearQ(alphaQ);
        eof          = false;
        flushed      = false;
        finished     = false;
        skipUntilPts = ts;
        std::printf("VIDEO: seek %.3fs -> ts=%lld\n", seconds, static_cast<long long>(ts));
        return true;
    }

    bool open(const std::string& path, double seekSeconds)
    {
        av_log_set_level(AV_LOG_ERROR);
        int r = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
        if (r < 0)
        {
            logAvError("open_input", r);
            return false;
        }
        if (avformat_find_stream_info(fmt, nullptr) < 0)
        {
            std::printf("VIDEO: find_stream_info failed\n");
            return false;
        }

        std::vector<int> videoStreams;
        for (unsigned i = 0; i < fmt->nb_streams; ++i)
        {
            if (fmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
            {
                videoStreams.push_back(static_cast<int>(i));
            }
        }
        if (videoStreams.empty())
        {
            std::printf("VIDEO: no video stream\n");
            return false;
        }
        colorStream = videoStreams[0];
        alphaStream = videoStreams.size() > 1 ? videoStreams[1] : -1;

        colorCtx = openCodec(fmt, colorStream);
        if (colorCtx == nullptr)
        {
            return false;
        }
        if (alphaStream >= 0)
        {
            alphaCtx = openCodec(fmt, alphaStream);
            if (alphaCtx == nullptr)
            {
                return false;
            }
        }

        AVStream* st = fmt->streams[colorStream];
        fps          = av_q2d(st->avg_frame_rate);
        if (fps <= 0.0)
        {
            fps = av_q2d(st->r_frame_rate);
        }
        if (fps <= 0.0)
        {
            fps = 30.0;
        }
        width  = colorCtx->width;
        height = colorCtx->height;
        rgba.assign(static_cast<size_t>(width) * height * 4, 0);

        std::printf("VIDEO: open %s | video_streams=%zu colour=%d alpha=%d | %dx%d %.3f fps | %s%s\n", path.c_str(),
                    videoStreams.size(), colorStream, alphaStream, width, height, fps,
                    avcodec_get_name(colorCtx->codec_id), alphaCtx ? " + alpha decoder" : " (opaque)");

        if (seekSeconds > 0.0 && !seekTo(seekSeconds))
        {
            return false;
        }
        if (const char* a = std::getenv("PROBE_VIDEO_AUDIO"))
        {
            audioEnabled = std::atoi(a) != 0;
        }
        if (audioEnabled)
        {
            loadAudio(path, seekSeconds);
        }
        return true;
    }

    bool fillAudioBuffer(ALuint buffer)
    {
        if (pcmPos >= pcm.size())
        {
            return false;
        }
        const size_t remaining = pcm.size() - pcmPos;
        const size_t frames    = std::min<size_t>(1024, remaining / 2);
        if (frames == 0)
        {
            return false;
        }
        alBufferData(buffer, AL_FORMAT_STEREO16, pcm.data() + pcmPos,
                     static_cast<ALsizei>(frames * 2 * sizeof(int16_t)), 48000);
        pcmPos += frames * 2;
        return true;
    }

    void startAudio()
    {
        audioStarted = true;
        if (!audioEnabled || pcm.empty())
        {
            return;
        }
        if (alcGetCurrentContext() == nullptr)
        {
            std::printf("VIDEO: no current OpenAL context; audio skipped\n");
            return;
        }
        alGenSources(1, &source);
        if (alGetError() != AL_NO_ERROR || source == 0)
        {
            std::printf("VIDEO: OpenAL source creation failed; audio skipped\n");
            source = 0;
            return;
        }
        alGenBuffers(4, audioBuffers);
        alSourcei(source, AL_LOOPING, AL_FALSE);
        alSourcef(source, AL_GAIN, 1.0f);
        int queued = 0;
        for (ALuint buffer : audioBuffers)
        {
            if (fillAudioBuffer(buffer))
            {
                alSourceQueueBuffers(source, 1, &buffer);
                ++queued;
            }
        }
        if (queued > 0)
        {
            alSourcePlay(source);
        }
        std::printf("VIDEO: audio start, %zu samples (%.2f s), 48 kHz stereo, %d buffer(s)\n", pcm.size() / 2,
                    static_cast<double>(pcm.size() / 2) / 48000.0, queued);
    }

    void refillAudio()
    {
        if (!audioStarted)
        {
            startAudio();
            return;
        }
        if (source == 0)
        {
            return;
        }
        ALint processed = 0;
        alGetSourcei(source, AL_BUFFERS_PROCESSED, &processed);
        while (processed-- > 0)
        {
            ALuint buffer = 0;
            alSourceUnqueueBuffers(source, 1, &buffer);
            if (fillAudioBuffer(buffer))
            {
                alSourceQueueBuffers(source, 1, &buffer);
            }
        }
        ALint state = 0;
        alGetSourcei(source, AL_SOURCE_STATE, &state);
        if (state != AL_PLAYING && pcmPos < pcm.size())
        {
            alSourcePlay(source);
        }
    }

    bool loadAudio(const std::string& path, double seekSeconds)
    {
        int r = avformat_open_input(&audioFmt, path.c_str(), nullptr, nullptr);
        if (r < 0)
        {
            logAvError("audio open_input", r);
            return false;
        }
        if (avformat_find_stream_info(audioFmt, nullptr) < 0)
        {
            avformat_close_input(&audioFmt);
            return false;
        }
        int index = -1;
        for (unsigned i = 0; i < audioFmt->nb_streams; ++i)
        {
            if (audioFmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0)
        {
            std::printf("VIDEO: no audio stream\n");
            avformat_close_input(&audioFmt);
            return false;
        }
        AVCodecContext* codecCtx = openCodec(audioFmt, index);
        if (codecCtx == nullptr)
        {
            avformat_close_input(&audioFmt);
            return false;
        }
        AVChannelLayout inLayout;
        AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
        av_channel_layout_default(&inLayout, codecCtx->ch_layout.nb_channels);
        SwrContext* swr = nullptr;
        if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_S16, 48000, &inLayout, codecCtx->sample_fmt,
                                codecCtx->sample_rate, 0, nullptr) < 0 ||
            swr_init(swr) < 0)
        {
            std::printf("VIDEO: audio resampler init failed\n");
            swr_free(&swr);
            avcodec_free_context(&codecCtx);
            avformat_close_input(&audioFmt);
            return false;
        }
        av_channel_layout_uninit(&inLayout);

        AVPacket* packet = av_packet_alloc();
        AVFrame* frame   = av_frame_alloc();
        while (packet != nullptr && av_read_frame(audioFmt, packet) >= 0)
        {
            if (packet->stream_index == index)
            {
                avcodec_send_packet(codecCtx, packet);
                while (avcodec_receive_frame(codecCtx, frame) == 0)
                {
                    const int outSamples = swr_get_out_samples(swr, frame->nb_samples);
                    if (outSamples > 0)
                    {
                        std::vector<int16_t> out(static_cast<size_t>(outSamples) * 2);
                        uint8_t* outData[1] = {reinterpret_cast<uint8_t*>(out.data())};
                        const int got =
                            swr_convert(swr, outData, outSamples, const_cast<const uint8_t**>(frame->extended_data),
                                        frame->nb_samples);
                        if (got > 0)
                        {
                            pcm.insert(pcm.end(), out.begin(), out.begin() + static_cast<size_t>(got) * 2);
                        }
                    }
                }
            }
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
        av_frame_free(&frame);
        swr_free(&swr);
        avcodec_free_context(&codecCtx);
        avformat_close_input(&audioFmt);

        const size_t seekSamples = static_cast<size_t>(std::llround(seekSeconds * 48000.0)) * 2;
        pcmPos                   = std::min(seekSamples, pcm.size());
        std::printf("VIDEO: audio decoded, %zu samples (%.2f s)%s\n", pcm.size() / 2,
                    static_cast<double>(pcm.size() / 2) / 48000.0, pcmPos > 0 ? ", seek applied" : "");
        return !pcm.empty();
    }

    bool readUntilPair()
    {
        AVPacket* pkt = av_packet_alloc();
        if (pkt == nullptr)
        {
            return false;
        }
        while (true)
        {
            if (!colorQ.empty() && (alphaStream < 0 || !alphaQ.empty()))
            {
                av_packet_free(&pkt);
                return true;
            }
            if (eof)
            {
                if (!flushed)
                {
                    flush(colorCtx, colorQ);
                    flush(alphaCtx, alphaQ);
                    flushed = true;
                    continue;
                }
                if (loop && seekTo(0.0))
                {
                    continue;
                }
                av_packet_free(&pkt);
                return false;
            }
            readRc = av_read_frame(fmt, pkt);
            if (readRc < 0)
            {
                eof = true;
                av_packet_unref(pkt);
                continue;
            }
            if (pkt->stream_index == colorStream)
            {
                sendPacket(colorCtx, pkt, colorQ);
            }
            else if (alphaStream >= 0 && pkt->stream_index == alphaStream)
            {
                sendPacket(alphaCtx, pkt, alphaQ);
            }
            av_packet_unref(pkt);
        }
    }

    bool combine(AVFrame* cf, AVFrame* af)
    {
        if (cf == nullptr)
        {
            return false;
        }
        const AVPixelFormat src = static_cast<AVPixelFormat>(cf->format);
        if (sws == nullptr || swsSrc != src)
        {
            if (sws)
            {
                sws_freeContext(sws);
            }
            sws    = sws_getContext(width, height, src, width, height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr,
                                    nullptr);
            swsSrc = src;
            if (sws == nullptr)
            {
                std::printf("VIDEO: sws_getContext failed for format %d\n", static_cast<int>(src));
                return false;
            }
            const int srcRange = (cf->color_range == AVCOL_RANGE_JPEG) ? 0 : 1;
            sws_setColorspaceDetails(sws, sws_getCoefficients(SWS_CS_ITU601), srcRange,
                                     sws_getCoefficients(SWS_CS_ITU601), 0, 0, 1 << 16, 1 << 16);
        }

        uint8_t* dst[4]  = {rgba.data(), nullptr, nullptr, nullptr};
        int dstStride[4] = {width * 4, 0, 0, 0};
        if (sws_scale(sws, cf->data, cf->linesize, 0, height, dst, dstStride) <= 0)
        {
            std::printf("VIDEO: sws_scale failed\n");
            return false;
        }

        if (af != nullptr && af->data[0] != nullptr)
        {
            for (int y = 0; y < height; ++y)
            {
                const uint8_t* a = af->data[0] + static_cast<ptrdiff_t>(y) * af->linesize[0];
                uint8_t* d       = rgba.data() + static_cast<size_t>(y) * width * 4 + 3;
                for (int x = 0; x < width; ++x)
                {
                    d[x * 4] = a[x];
                }
            }
        }
        else
        {
            for (int y = 0; y < height; ++y)
            {
                uint8_t* d = rgba.data() + static_cast<size_t>(y) * width * 4 + 3;
                for (int x = 0; x < width; ++x)
                {
                    d[x * 4] = 255;
                }
            }
        }
        return true;
    }

    bool nextPair()
    {
        while (true)
        {
            if (!readUntilPair())
            {
                finished = true;
                return false;
            }
            AVFrame* cf = colorQ.front();
            AVFrame* af = alphaStream >= 0 ? alphaQ.front() : nullptr;
            if (skipUntilPts > 0 && cf->pts >= 0 && cf->pts < skipUntilPts)
            {
                av_frame_free(&cf);
                colorQ.pop_front();
                if (af != nullptr)
                {
                    av_frame_free(&af);
                    alphaQ.pop_front();
                }
                continue;
            }
            skipUntilPts  = 0;
            const bool ok = combine(cf, af);
            av_frame_free(&cf);
            colorQ.pop_front();
            if (af != nullptr)
            {
                av_frame_free(&af);
                alphaQ.pop_front();
            }
            if (!ok)
            {
                finished = true;
                return false;
            }
            ++frames;
            return true;
        }
    }
};

VideoNode::~VideoNode() {}

VideoNode* VideoNode::create(const std::string& path)
{
    auto* node = new (std::nothrow) VideoNode();
    if (node != nullptr && node->initWithFile(path))
    {
        node->autorelease();
        return node;
    }
    delete node;
    return nullptr;
}

bool VideoNode::initWithFile(const std::string& path)
{
    if (!Node::init())
    {
        return false;
    }

    _impl       = std::make_unique<Impl>();
    _impl->loop = _loop;
    double seek = 0.0;
    if (const char* s = std::getenv("PROBE_VIDEO_SEEK"))
    {
        seek = std::atof(s);
    }
    if (const char* l = std::getenv("PROBE_VIDEO_LOOP"))
    {
        _loop       = std::atoi(l) != 0;
        _impl->loop = _loop;
    }
    if (!_impl->open(path, seek))
    {
        return false;
    }
    if (!_impl->nextPair())
    {
        std::printf("VIDEO: no decodable frame\n");
        return false;
    }
    _frameDuration = static_cast<float>(1.0 / _impl->fps);

    auto* texture = new ax::Texture2D();
    if (!texture->initWithData(_impl->rgba.data(), static_cast<ssize_t>(_impl->rgba.size()),
                               ax::rhi::PixelFormat::RGBA8, _impl->width, _impl->height, false))
    {
        std::printf("VIDEO: texture init failed\n");
        delete texture;
        return false;
    }
    texture->autorelease();
    _texture = texture;

    _sprite = ax::Sprite::createWithTexture(texture);
    if (_sprite == nullptr)
    {
        return false;
    }
    _sprite->setAnchorPoint(ax::Vec2(0.0f, 0.0f));
    _sprite->setPosition(ax::Vec2(0.0f, 0.0f));
    addChild(_sprite);
    setContentSize(ax::Size(static_cast<float>(_impl->width), static_cast<float>(_impl->height)));
    scheduleUpdate();
    std::printf("VIDEO: first frame %dx%d (straight alpha, RGBA POC)\n", _impl->width, _impl->height);
    return true;
}

void VideoNode::setLooping(bool loop)
{
    _loop = loop;
    if (_impl)
    {
        _impl->loop = loop;
    }
}

void VideoNode::setOnComplete(std::function<void()> callback)
{
    _onComplete = std::move(callback);
}

void VideoNode::update(float dt)
{
    if (!_impl)
    {
        return;
    }
    _impl->refillAudio();
    if (_impl->finished)
    {
        return;
    }
    _accum += dt;
    int budget = kMaxCatchUp;
    while (_accum >= _frameDuration && budget-- > 0)
    {
        if (!_impl->nextPair())
        {
            std::printf("VIDEO: end after %d frame(s)\n", _impl->frames);
            if (_onComplete)
            {
                auto callback = std::move(_onComplete);
                _onComplete   = nullptr;
                callback();
            }
            return;
        }
        _texture->updateData(_impl->rgba.data(), _impl->width, _impl->height);
        _accum -= _frameDuration;
        ++_framesShown;
        if (_framesShown % 30 == 0)
        {
            std::printf("VIDEO: frame %d\n", _framesShown);
        }
    }
    if (_accum > _frameDuration * 4)
    {
        _accum = _frameDuration * 4;
    }
}
