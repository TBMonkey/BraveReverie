// VideoNode -- one two-stream VP9 Matroska (colour + alpha) on an Axmol quad, with its Opus audio.
//
// This is the two-stream VP9 POC, not the production player: single-threaded decode, RGBA upload. The
// production path (content_families.md §2.1-2.2) moves to planar Y/U/V planes and a background decode
// thread; the API here deliberately hides the decoder so that swap is local.

#pragma once

#include "MainScene.h"

#include <functional>
#include <memory>
#include <string>

class VideoNode : public ax::Node
{
public:
    static VideoNode* create(const std::string& path);

    bool initWithFile(const std::string& path);
    void setLooping(bool loop);
    void setOnComplete(std::function<void()> callback);
    void update(float dt) override;

    ~VideoNode() override;

private:
    struct Impl;

    std::unique_ptr<Impl> _impl;
    ax::Sprite* _sprite     = nullptr;
    ax::Texture2D* _texture = nullptr;
    std::function<void()> _onComplete;
    bool _loop           = true;
    float _frameDuration = 1.0f / 30.0f;
    float _accum         = 0.0f;
    int _framesShown     = 0;
};
