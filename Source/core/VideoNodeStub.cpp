// VideoNodeStub.cpp -- the AX_ENABLE_VIDEO_PROBE=OFF body for the video probe.
//
// Same class, same header, no decoder: the call sites stay unconditional and a build without FFmpeg reports the
// missing feature instead of failing to link. Video is an MVP feature with no hotpath use yet; the Windows
// artifact ships with this stub until FFmpeg is provisioned there.

#include "VideoNode.h"

#include <cstdio>

struct VideoNode::Impl
{};

VideoNode* VideoNode::create(const std::string& path)
{
    std::printf("VIDEO: this build has no decoder (AX_ENABLE_VIDEO_PROBE=OFF): %s\n", path.c_str());
    return nullptr;
}

bool VideoNode::initWithFile(const std::string&)
{
    return false;
}

void VideoNode::setLooping(bool loop)
{
    _loop = loop;
}

void VideoNode::setOnComplete(std::function<void()> callback)
{
    _onComplete = std::move(callback);
}

void VideoNode::update(float)
{
    // no decoder scheduled
}

VideoNode::~VideoNode() = default;
