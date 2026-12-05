// Ss5Gate.cpp -- see Ss5Gate.h.
//
// Pass 1 uses only the vendored SS5PlayerData.h structs: no textures, no ResourceManager, no
// Player.  Its numbers must equal tools/ss5_inspect.py --sweep's, which is an independent
// implementation of the same read -- so agreement is a real cross-check on the vendoring.
//
// Pass 2 drives the vendored runtime over a bounded sample, which is where the adaptation
// (quad emitter, CustomCommand, the ss5_compat.h bridge) actually gets exercised.

#include "Ss5Gate.h"

#include "SS5Player.h"
#include "SS5PlayerData.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

namespace
{
using ax::FileUtils;

struct Totals
{
    long long files  = 0;
    long long v1     = 0;
    long long packs  = 0;
    long long anims  = 0;
    long long parts  = 0;
    long long frames = 0;
    long long badId  = 0;
    long long badVer = 0;
};

std::vector<std::string> findSsbp(const std::string& root)
{
    std::vector<std::string> out;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(root, ec), end; it != end; it.increment(ec))
    {
        if (ec)
            break;
        if (it->is_regular_file() && it->path().extension() == ".ssbp")
            out.push_back(it->path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

/// Pass 1: enumerate through the vendored structs only.
Totals enumerate(const std::vector<std::string>& files, bool verbose)
{
    Totals t;
    for (const auto& f : files)
    {
        auto data = FileUtils::getInstance()->getDataFromFile(f);
        if (data.getSize() < (ssize_t)sizeof(ss::ProjectData))
            continue;

        const ss::ProjectData* proj = reinterpret_cast<const ss::ProjectData*>(data.getBytes());
        t.files++;
        if (proj->dataId != 0x42505353u)  // "SSPB"
        {
            t.badId++;
            continue;
        }
        if (proj->version == 1)
            t.v1++;
        else
        {
            t.badVer++;
            continue;
        }

        // Offsets in the blob are relative to the file's own base, and the Data buffer is the base.
        const char* base = reinterpret_cast<const char*>(data.getBytes());
        auto at          = [base](int32_t off) { return base + off; };

        const ss::AnimePackData* packs = reinterpret_cast<const ss::AnimePackData*>(at(proj->animePacks));
        for (int i = 0; i < proj->numAnimePacks; ++i)
        {
            t.packs++;
            t.parts += packs[i].numParts;
            const ss::AnimationData* anims = reinterpret_cast<const ss::AnimationData*>(at(packs[i].animations));
            for (int j = 0; j < packs[i].numAnimations; ++j)
            {
                t.anims++;
                t.frames += anims[j].numFrames;
            }
        }
    }
    if (verbose)
        std::printf("SS5GATE_PASS1: files=%lld v1=%lld badId=%lld badVer=%lld\n", t.files, t.v1, t.badId, t.badVer);
    return t;
}

/// Pass 2: actually drive the vendored runtime over `decodeMaxFiles` files.
struct DecodeResult
{
    long long filesLoaded     = 0;
    long long framesDecoded   = 0;
    long long fail            = 0;
    long long instanceParts   = 0;  // AX-85: parts whose refname names a sub-animation
    long long instanceMissing = 0;  // of those, how many own no sub-player (a hard fail)
    long long instanceMoved   = 0;  // sub-players whose frame advanced across the timeline
};

DecodeResult decode(const std::vector<std::string>& files, int maxFiles, bool verbose)
{
    DecodeResult r;
    ss::ResourceManager* resman = ss::ResourceManager::getInstance();

    const int n = std::min<int>(maxFiles, (int)files.size());
    for (int i = 0; i < n; ++i)
    {
        const std::string& path = files[i];
        auto data               = FileUtils::getInstance()->getDataFromFile(path);
        if (data.getSize() < (ssize_t)sizeof(ss::ProjectData))
            continue;
        const ss::ProjectData* proj = reinterpret_cast<const ss::ProjectData*>(data.getBytes());
        if (proj->dataId != 0x42505353u || proj->version != 1)
            continue;

        // The key must be unique per file; the file stem repeats across the localized copies.
        std::string key = std::filesystem::path(path).stem().string() + "#" + std::to_string(i);

        {
            ax::AutoreleasePool pool;  // one file's nodes at a time -- keeps this bounded
            resman->addDataWithKey(key, path, ss::ResourceManager::s_null);

            ss::Player* player = ss::Player::create(resman);
            if (player == nullptr)
            {
                r.fail++;
                continue;
            }
            player->setData(key);

            const char* base               = reinterpret_cast<const char*>(data.getBytes());
            auto at                        = [base](int32_t off) { return base + off; };
            const ss::AnimePackData* packs = reinterpret_cast<const ss::AnimePackData*>(at(proj->animePacks));

            long long framesHere = 0;
            for (int p = 0; p < proj->numAnimePacks; ++p)
            {
                const char* packName           = reinterpret_cast<const char*>(at(packs[p].name));
                const ss::AnimationData* anims = reinterpret_cast<const ss::AnimationData*>(at(packs[p].animations));
                for (int j = 0; j < packs[p].numAnimations; ++j)
                {
                    const char* animeName = reinterpret_cast<const char*>(at(anims[j].name));
                    if (verbose)
                    {
                        std::printf("SS5GATE_PLAY: %s pack=%s anime=%s\n", path.c_str(), packName, animeName);
                        // What setPartsParentage() will walk: parentIndex + refname per part.
                        const ss::PartData* pd = reinterpret_cast<const ss::PartData*>(at(packs[p].parts));
                        for (int k = 0; k < packs[p].numParts; ++k)
                        {
                            const char* rn = pd[k].refname ? reinterpret_cast<const char*>(at(pd[k].refname)) : "";
                            std::printf("   part[%d] name=%s parent=%d ref='%s'\n", k,
                                        reinterpret_cast<const char*>(at(pd[k].name)), (int)pd[k].parentIndex, rn);
                        }
                    }
                    player->play(packName, animeName);
                    const int maxFrame = player->getMaxFrame();
                    const int last     = std::min(static_cast<int>(anims[j].numFrames), std::max(0, maxFrame));

                    // AX-85 (audit correction): `setFrameNo` only assigns `_playingFrame`, so the
                    // 2.x-era loop that stood here proved file load + frame 0 and nothing else.
                    // Drive `update` - the scheduled path the runtime uses - so `setFrame` really
                    // decodes.  One call advances one source frame (dt = 1/fps, step 1).
                    const int fps = std::max(1, static_cast<int>(anims[j].fps));

                    // Every instance part must own a sub-player (`setPartsParentage`), and the
                    // parent's `setFrame` writes that sub-player's frame from the INSTANCE_*
                    // parameters - so a missing or frozen sub-player is exactly the defect this
                    // catches.
                    const ss::PartData* pd = reinterpret_cast<const ss::PartData*>(at(packs[p].parts));
                    std::vector<ss::Player*> subs;
                    for (int k = 0; k < packs[p].numParts; ++k)
                    {
                        const char* rn = pd[k].refname ? reinterpret_cast<const char*>(at(pd[k].refname)) : "";
                        if (rn == nullptr || rn[0] == '\0')
                            continue;
                        ss::Player* sub = player->getInstancePlayer(k);
                        r.instanceParts++;
                        if (sub == nullptr)
                        {
                            r.instanceMissing++;
                            if (verbose)
                                std::printf("SS5GATE_INSTANCE_MISSING: %s part=%s\n", path.c_str(),
                                            reinterpret_cast<const char*>(at(pd[k].name)));
                        }
                        subs.push_back(sub);
                    }
                    std::vector<int> before;
                    for (auto* s : subs)
                        before.push_back(s ? s->getFrameNo() : -1);

                    for (int f = 0; f < last; ++f)
                    {
                        player->update(1.0f / static_cast<float>(fps));
                        framesHere++;
                    }

                    for (size_t si = 0; si < subs.size(); ++si)
                    {
                        if (subs[si] != nullptr && subs[si]->getFrameNo() != before[si])
                            r.instanceMoved++;
                    }
                    if (verbose)
                        std::printf("SS5GATE_DECODE: %s pack=%s anime=%s frames=%d instances=%zu\n", path.c_str(),
                                    packName, animeName, last, subs.size());
                }
            }
            if (framesHere == 0)
                r.fail++;
            r.framesDecoded += framesHere;
            r.filesLoaded++;
            if (verbose)
                std::printf("SS5GATE_DECODE: %s frames=%lld\n", path.c_str(), framesHere);

            player->releaseAnime();
            player->releaseData();
        }
        // Everything the Pool owned -- the Player AND the instance sub-players that
        // setPartsParentage() hung off it -- is destroyed when the pool drains above.  The resource
        // is handed back only now: freeing the data while a sub-player still pointed into it was a
        // crash, and never freeing it grew the texture footprint until the driver fell over
        // (~19 files).  One file in, one file out, keeps both bounded.
        resman->removeData(key);
    }

    return r;
}

}  // namespace

namespace ss5gate
{

int run(const std::string& root,
        long long expectPacks,
        long long expectAnims,
        long long expectParts,
        long long expectFrames,
        int decodeMaxFiles,
        bool verbose)
{
    const auto files = findSsbp(root);
    std::printf("SS5GATE: root=%s files=%zu\n", root.c_str(), files.size());
    if (files.empty())
    {
        std::printf("SS5GATE: FAIL -- no .ssbp found under %s\n", root.c_str());
        return 1;
    }

    const Totals t = enumerate(files, verbose);
    std::printf("SS5GATE_PASS1: animePacks=%lld animations=%lld parts=%lld frames=%lld\n", t.packs, t.anims, t.parts,
                t.frames);

    // The agreement test: these must equal tools/ss5_inspect.py --sweep's totals.
    const bool match =
        (t.packs == expectPacks && t.anims == expectAnims && t.parts == expectParts && t.frames == expectFrames);
    std::printf("SS5GATE_EXPECT: animePacks=%lld animations=%lld parts=%lld frames=%lld\n", expectPacks, expectAnims,
                expectParts, expectFrames);
    std::printf("SS5GATE_PASS1_AGREES: %s\n", match ? "yes" : "NO");

    const DecodeResult d = decode(files, decodeMaxFiles, verbose);
    std::printf("SS5GATE_PASS2: filesLoaded=%lld framesDecoded=%lld fail=%lld\n", d.filesLoaded, d.framesDecoded,
                d.fail);
    std::printf("SS5GATE_INSTANCES: parts=%lld missing=%lld moved=%lld\n", d.instanceParts, d.instanceMissing,
                d.instanceMoved);

    const bool ok = match && t.badId == 0 && t.badVer == 0 && d.fail == 0 && d.filesLoaded > 0 &&
                    d.instanceMissing == 0 && (d.instanceParts == 0 || d.instanceMoved > 0);
    std::printf("SS5GATE_RESULT: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

}  // namespace ss5gate
