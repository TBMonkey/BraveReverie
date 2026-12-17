//
//  SS5Player.cpp
//

#include "SS5Player.h"
#include "SS5PlayerData.h"
#include <cstring>
#include <string>
#include <utility>

namespace ss
{

/**
 * definition
 */

static const ss_u32 DATA_ID      = 0x42505353;
static const ss_u32 DATA_VERSION = 1;

/**
 * utilites
 */

static void splitPath(std::string& directoty, std::string& filename, const std::string& path)
{
    std::string f = path;
    std::string d = "";

    size_t pos = path.find_last_of("/");
    if (pos == std::string::npos)
        pos = path.find_last_of("\\");  // for win

    if (pos != std::string::npos)
    {
        d = path.substr(0, pos + 1);
        f = path.substr(pos + 1);
    }

    directoty = d;
    filename  = f;
}

/**
 * ToPointer
 */
class ToPointer
{
public:
    explicit ToPointer(const void* base) : _base(static_cast<const char*>(base)) {}

    const void* operator()(ss_offset offset) const { return (_base + offset); }

private:
    const char* _base;
};

/**
 * DataArrayReader
 */
class DataArrayReader
{
public:
    DataArrayReader(const ss_u16* dataPtr) : _dataPtr(dataPtr) {}

    ss_u16 readU16() { return *_dataPtr++; }
    ss_s16 readS16() { return static_cast<ss_s16>(*_dataPtr++); }

    unsigned int readU32()
    {
        unsigned int l = readU16();
        unsigned int u = readU16();
        return static_cast<unsigned int>((u << 16) | l);
    }

    int readS32() { return static_cast<int>(readU32()); }

    float readFloat()
    {
        union
        {
            float f;
            unsigned int i;
        } c;
        c.i = readU32();
        return c.f;
    }

    void readColor(cocos2d::Color32& color)
    {
        unsigned int raw = readU32();
        color.a          = static_cast<uint8_t>(raw >> 24);
        color.r          = static_cast<uint8_t>(raw >> 16);
        color.g          = static_cast<uint8_t>(raw >> 8);
        color.b          = static_cast<uint8_t>(raw);
    }

    ss_offset readOffset() { return static_cast<ss_offset>(readS32()); }

private:
    const ss_u16* _dataPtr;
};

/**
 * CellRef
 */
struct CellRef : public cocos2d::Ref
{
    const Cell* cell;
    cocos2d::Texture2D* texture;
    cocos2d::Rect rect;
    std::string texname;
};

/**
 * CellCache
 */
class CellCache : public cocos2d::Ref
{
public:
    static CellCache* create(const ProjectData* data, const std::string& imageBaseDir)
    {
        CellCache* obj = new CellCache();
        if (obj)
        {
            obj->init(data, imageBaseDir);
            obj->autorelease();
        }
        return obj;
    }

    CellRef* getReference(int index)
    {
        if (index < 0 || index >= _refs.size())
        {
            AXLOGE("Index out of range > {}", index);
            CC_ASSERT(0);
        }
        CellRef* ref = _refs.at(index);
        return ref;
    }

    // 指定した名前のセルの参照テクスチャを変更する
    bool setCellRefTexture(const ProjectData* data, const char* cellName, cocos2d::Texture2D* texture)
    {
        bool rc = false;

        ToPointer ptr(data);
        const Cell* cells = static_cast<const Cell*>(ptr(data->cells));

        // 名前からインデックスの取得
        int cellindex = -1;
        for (int i = 0; i < data->numCells; i++)
        {
            const Cell* cell       = &cells[i];
            const CellMap* cellMap = static_cast<const CellMap*>(ptr(cell->cellMap));
            const char* name       = static_cast<const char*>(ptr(cellMap->name));
            if (strcmp(cellName, name) == 0)
            {
                CellRef* ref = getReference(i);
                ref->texture = texture;
                rc           = true;
            }
        }

        return (rc);
    }

    // 指定したデータのテクスチャを破棄する
    bool releseTexture(const ProjectData* data)
    {
        bool rc = false;

        ToPointer ptr(data);
        const Cell* cells = static_cast<const Cell*>(ptr(data->cells));
        for (int i = 0; i < data->numCells; i++)
        {
            const Cell* cell       = &cells[i];
            const CellMap* cellMap = static_cast<const CellMap*>(ptr(cell->cellMap));
            {
                CellRef* ref = _refs.at(i);
                if (ref->texture)
                {
                    cocos2d::TextureCache* texCache = cocos2d::Director::getInstance()->getTextureCache();
                    texCache->removeTexture(ref->texture);
                    ref->texture = nullptr;
                    rc           = true;
                }
            }
        }
        return (rc);
    }

    // 指定したセルマップのテクスチャを取得
    cocos2d::Texture2D* getTexture(const ProjectData* data, const char* cellName)
    {
        cocos2d::Texture2D* tex = nullptr;

        ToPointer ptr(data);
        const Cell* cells = static_cast<const Cell*>(ptr(data->cells));

        // 名前からインデックスの取得
        int cellindex = -1;
        for (int i = 0; i < data->numCells; i++)
        {
            const Cell* cell       = &cells[i];
            const CellMap* cellMap = static_cast<const CellMap*>(ptr(cell->cellMap));
            const char* name       = static_cast<const char*>(ptr(cellMap->name));
            if (strcmp(cellName, name) == 0)
            {
                CellRef* ref = _refs.at(i);
                // テクスチャキャッシュ内を検索する
                cocos2d::TextureCache* texCache = cocos2d::Director::getInstance()->getTextureCache();
                tex                             = texCache->getTextureForKey(ref->texname);
                break;
            }
        }

        return (tex);
    }

protected:
    void init(const ProjectData* data, const std::string& imageBaseDir)
    {
        CCASSERT(data != nullptr, "Invalid data");

        _textures.clear();
        _refs.clear();
        _texname.clear();

        ToPointer ptr(data);
        const Cell* cells = static_cast<const Cell*>(ptr(data->cells));

        for (int i = 0; i < data->numCells; i++)
        {
            const Cell* cell       = &cells[i];
            const CellMap* cellMap = static_cast<const CellMap*>(ptr(cell->cellMap));

            if (cellMap->index >= _textures.size())
            {
                const char* imagePath = static_cast<const char*>(ptr(cellMap->imagePath));
                addTexture(imagePath, imageBaseDir);
            }
            if (cellMap->index >= _textures.size())
            {
                AXLOGE("SS5: cell {} has no loaded texture; cell skipped", i);
                continue;
            }

            CellRef* ref = new CellRef();
            ref->cell    = cell;
            ref->texture = _textures.at(cellMap->index);
            ref->texname = _texname.at(cellMap->index);
            ref->rect    = cocos2d::Rect(cell->x, cell->y, cell->width, cell->height);
            _refs.pushBack(ref);
        }
    }

    void addTexture(const std::string& imagePath, const std::string& imageBaseDir)
    {
        std::string path = "";

        if (cocos2d::FileUtils::getInstance()->isAbsolutePath(imagePath))
        {
            // 絶対パスのときはそのまま扱う
            path = imagePath;
        }
        else
        {
            // 相対パスのときはimageBaseDirを付与する
            path.append(imageBaseDir);
            size_t pathLen = path.length();
            if (pathLen && path.at(pathLen - 1) != '/' && path.at(pathLen - 1) != '\\')
            {
                path.append("/");
            }
            path.append(imagePath);
        }

        cocos2d::TextureCache* texCache = cocos2d::Director::getInstance()->getTextureCache();
        cocos2d::Texture2D* tex         = texCache->addImage(path);
        if (tex == nullptr)
        {
            AXLOGE("Can't load image > {}", path);
            return;
        }
        AXLOGI("load: {}", path);
        _textures.pushBack(tex);
        _texname.push_back(path);
    }

protected:
    std::vector<std::string> _texname;
    cocos2d::Vector<cocos2d::Texture2D*> _textures;
    cocos2d::Vector<CellRef*> _refs;
};

/**
 * AnimeRef
 */
struct AnimeRef : public cocos2d::Ref
{
    std::string packName;
    std::string animeName;
    const AnimationData* animationData;
    const AnimePackData* animePackData;
};

/**
 * AnimeCache
 */
class AnimeCache : public cocos2d::Ref
{
public:
    static AnimeCache* create(const ProjectData* data)
    {
        AnimeCache* obj = new AnimeCache();
        if (obj)
        {
            obj->init(data);
            obj->autorelease();
        }
        return obj;
    }

    /**
     * packNameとanimeNameを指定してAnimeRefを得る
     */
    AnimeRef* getReference(const std::string& packName, const std::string& animeName)
    {
        std::string key = toPackAnimeKey(packName, animeName);
        AnimeRef* ref   = _dic.at(key);
        return ref;
    }

    /**
     * animeNameのみ指定してAnimeRefを得る
     */
    AnimeRef* getReference(const std::string& animeName)
    {
        AnimeRef* ref = _dic.at(animeName);
        return ref;
    }

    void dump()
    {
        std::map<std::string, AnimeRef*>::iterator it = _dic.begin();
        while (it != _dic.end())
        {
            // Upstream passed the AnimeRef* to a `%s` — a no-op even then; print the key.
            AXLOGI("{}", (*it).first);
            ++it;
        }
    }

protected:
    void init(const ProjectData* data)
    {
        CCASSERT(data != nullptr, "Invalid data");

        ToPointer ptr(data);
        const AnimePackData* animePacks = static_cast<const AnimePackData*>(ptr(data->animePacks));

        for (int packIndex = 0; packIndex < data->numAnimePacks; packIndex++)
        {
            const AnimePackData* pack       = &animePacks[packIndex];
            const AnimationData* animations = static_cast<const AnimationData*>(ptr(pack->animations));
            const char* packName            = static_cast<const char*>(ptr(pack->name));

            for (int animeIndex = 0; animeIndex < pack->numAnimations; animeIndex++)
            {
                const AnimationData* anime = &animations[animeIndex];
                const char* animeName      = static_cast<const char*>(ptr(anime->name));

                AnimeRef* ref      = new AnimeRef();
                ref->packName      = packName;
                ref->animeName     = animeName;
                ref->animationData = anime;
                ref->animePackData = pack;

                // packName + animeNameでの登録
                std::string key = toPackAnimeKey(packName, animeName);
                AXLOGI("anime key: {}", key);
                _dic.insert(std::map<std::string, AnimeRef*>::value_type(key, ref));

                // animeNameのみでの登録
                _dic.insert(std::map<std::string, AnimeRef*>::value_type(animeName, ref));
            }
        }
    }

    static std::string toPackAnimeKey(const std::string& packName, const std::string& animeName)
    {
        return fmt::format("{}/{}", packName, animeName);
    }

protected:
    std::map<std::string, AnimeRef*> _dic;
};

/**
 * ResourceSet
 */
struct ResourceSet : public cocos2d::Ref
{
    const ProjectData* data;
    bool isDataAutoRelease;
    void* ownedData = nullptr;  // LOCAL DELTA 2026-09-13: the buffer addDataWithKey() malloc'd.
                                // Upstream's FileUtils::getFileData() buffer was caller-owned and simply
                                // leaked; a local cocos2d::Data would be freed on return, leaving every
                                // cache pointing at freed memory (use-after-free).  Held here so it lives
                                // exactly as long as the set.  See PROVENANCE.md beside this file.
    CellCache* cellCache;
    AnimeCache* animeCache;

    virtual ~ResourceSet()
    {
        if (ownedData)
        {
            free(ownedData);
            ownedData = nullptr;
            data      = nullptr;
        }
        if (isDataAutoRelease)
        {
            delete data;
            data = NULL;
        }
        if (animeCache)
        {
            delete animeCache;
            animeCache = NULL;
        }
        if (cellCache)
        {
            delete cellCache;
            cellCache = NULL;
        }
    }
};

/**
 * ResourceManager
 */

static ResourceManager* defaultInstance = nullptr;
const std::string ResourceManager::s_null;

ResourceManager* ResourceManager::getInstance()
{
    if (!defaultInstance)
    {
        defaultInstance = ResourceManager::create();
        defaultInstance->retain();
    }
    return defaultInstance;
}

ResourceManager::ResourceManager(void) {}

ResourceManager::~ResourceManager()
{
    removeAllData();
}

ResourceManager* ResourceManager::create()
{
    ResourceManager* obj = new ResourceManager();
    if (obj)
    {
        obj->autorelease();
    }
    return obj;
}

ResourceSet* ResourceManager::getData(const std::string& dataKey)
{
    ResourceSet* rs = NULL;
    if (_dataDic.find(dataKey) != _dataDic.end())
    {
        rs = _dataDic.at(dataKey);
    }
    CCAssert(rs != NULL, "Invalid data");
    return rs;
}

std::string ResourceManager::addData(const std::string& dataKey,
                                     const ProjectData* data,
                                     const std::string& imageBaseDir)
{
    CCASSERT(data != nullptr, "Invalid data");
    CCASSERT(data->dataId == DATA_ID, "Not data id matched");
    CCASSERT(data->version == DATA_VERSION, "Version number of data does not match");

    // imageBaseDirの指定がないときコンバート時に指定されたパスを使用する
    std::string baseDir = imageBaseDir;
    if (imageBaseDir == s_null && data->imageBaseDir)
    {
        ToPointer ptr(data);
        const char* dir = static_cast<const char*>(ptr(data->imageBaseDir));
        baseDir         = dir;
    }

    CellCache* cellCache = CellCache::create(data, baseDir);
    cellCache->retain();

    AnimeCache* animeCache = AnimeCache::create(data);
    animeCache->retain();

    ResourceSet* rs       = new ResourceSet();
    rs->data              = data;
    rs->isDataAutoRelease = false;
    rs->cellCache         = cellCache;
    rs->animeCache        = animeCache;
    _dataDic.insert(std::map<std::string, ResourceSet*>::value_type(dataKey, rs));

    return dataKey;
}

std::string ResourceManager::addDataWithKey(const std::string& dataKey,
                                            const std::string& ssbpFilepath,
                                            const std::string& imageBaseDir)
{
    std::string fullpath = cocos2d::FileUtils::getInstance()->fullPathForFilename(ssbpFilepath);

    // LOCAL DELTA 2026-09-13: was
    //     void* loadData = FileUtils::getInstance()->getFileData(fullpath, "rb", &nSize);
    // FileUtils exposes no such call any more.  getDataFromFile() returns a ref-counted Data
    // that would free its bytes on return — a use-after-free, because every cache built below
    // points into that buffer.  Copy into a buffer the ResourceSet owns instead.
    cocos2d::Data ssbpData = cocos2d::FileUtils::getInstance()->getDataFromFile(fullpath);
    ssize_t nSize          = static_cast<ssize_t>(ssbpData.getSize());
    void* loadData         = nullptr;
    if (nSize > 0)
    {
        loadData = malloc(static_cast<size_t>(nSize));
        if (loadData != nullptr)
            memcpy(loadData, ssbpData.getBytes(), static_cast<size_t>(nSize));
    }
    if (loadData == nullptr)
    {
        std::string msg = "Can't load project data > " + fullpath;
        CCASSERT(loadData != nullptr, msg.c_str());
    }

    const ProjectData* data = static_cast<const ProjectData*>(loadData);
    CCASSERT(data->dataId == DATA_ID, "Not data id matched");
    CCASSERT(data->version == DATA_VERSION, "Version number of data does not match");

    std::string baseDir = imageBaseDir;
    if (imageBaseDir == s_null)
    {
        // imageBaseDirの指定がないとき
        if (data->imageBaseDir)
        {
            // コンバート時に指定されたパスを使用する
            ToPointer ptr(data);
            const char* dir = static_cast<const char*>(ptr(data->imageBaseDir));
            baseDir         = dir;
        }
        else
        {
            // プロジェクトファイルと同じディレクトリを指定する
            std::string directory;
            std::string filename;
            splitPath(directory, filename, ssbpFilepath);
            baseDir = directory;
        }
        // AXLOGI("imageBaseDir: %s", baseDir.c_str());
    }

    addData(dataKey, data, baseDir);

    // リソースが破棄されるとき一緒にロードしたデータも破棄する
    ResourceSet* rs = getData(dataKey);
    CCASSERT(rs != nullptr, "");
    // LOCAL DELTA 2026-09-13: upstream set isDataAutoRelease = true here, whose destructor does
    // `delete data`.  This buffer is malloc'd (see the top of this function), so hand it to the
    // free() path instead — freeing it any other way, or not at all, is a leak or a mismatch.
    rs->ownedData = loadData;

    return dataKey;
}

std::string ResourceManager::addData(const std::string& ssbpFilepath, const std::string& imageBaseDir)
{
    // ファイル名を取り出す
    std::string directory;
    std::string filename;
    splitPath(directory, filename, ssbpFilepath);

    // 拡張子を取る
    std::string dataKey = filename;
    size_t pos          = filename.find_last_of(".");
    if (pos != std::string::npos)
    {
        dataKey = filename.substr(0, pos);
    }

    // 登録されている名前か判定する
    std::map<std::string, ResourceSet*>::iterator it = _dataDic.find(dataKey);
    if (it != _dataDic.end())
    {
        // 登録されている場合は処理を行わない
        std::string str = "";
        return str;
    }

    return addDataWithKey(dataKey, ssbpFilepath, imageBaseDir);
}

// バイナリデータの解放
void ResourceManager::removeData(const std::string& ssbpName)
{
    ResourceSet* rs = getData(ssbpName);

    // テクスチャの解放
    rs->cellCache->releseTexture(rs->data);

    // バイナリデータの削除
    delete rs;
    _dataDic.erase(ssbpName);
}

void ResourceManager::removeAllData()
{
    // 全リソースの解放
    while (!_dataDic.empty())
    {
        std::map<std::string, ResourceSet*>::iterator it = _dataDic.begin();
        std::string ssbpName                             = it->first;
        removeData(ssbpName);
    }
    _dataDic.clear();
}

// データ名、セル名を指定して、セルで使用しているテクスチャを変更する
bool ResourceManager::changeTexture(char* ssbpName, char* ssceName, cocos2d::Texture2D* texture)
{
    bool rc = false;

    ResourceSet* rs = getData(ssbpName);
    rc              = rs->cellCache->setCellRefTexture(rs->data, ssceName, texture);

    return (rc);
}

// セルとして読み込んだテクスチャを取得する
cocos2d::Texture2D* ResourceManager::getTexture(char* ssbpName, char* ssceName)
{
    cocos2d::Texture2D* tex = nullptr;

    ResourceSet* rs = getData(ssbpName);
    tex             = rs->cellCache->getTexture(rs->data, ssceName);

    return (tex);
}

// アニメーションの総フレーム数を取得する
int ResourceManager::getMaxFrame(std::string ssbpName, std::string animeName)
{
    int rc = -1;

    ResourceSet* rs    = getData(ssbpName);
    AnimeRef* animeRef = rs->animeCache->getReference(animeName);
    if (animeRef == nullptr)
    {
        auto msg = fmt::format("Not found animation > anime={}", animeName);
        CCASSERT(animeRef != nullptr, msg.c_str());
    }
    rc = animeRef->animationData->numFrames;

    return (rc);
}

/**
 * State
 */
struct State
{
    int flags;                /// このフレームで更新が行われるステータスのフラグ
    int cellIndex;            /// パーツに割り当てられたセルの番号
    float x;                  /// SS5アトリビュート：X座標
    float y;                  /// SS5アトリビュート：Y座標
    float z;                  /// SS5アトリビュート：Z座標
    float anchorX;            /// 原点Xオフセット＋セルに設定された原点オフセットX
    float anchorY;            /// 原点Yオフセット＋セルに設定された原点オフセットY
    float rotationX;          /// X回転（親子関係計算済）
    float rotationY;          /// Y回転（親子関係計算済）
    float rotationZ;          /// Z回転（親子関係計算済）
    float scaleX;             /// Xスケール（親子関係計算済）
    float scaleY;             /// Yスケール（親子関係計算済）
    int opacity;              /// 不透明度（0～255）（親子関係計算済）
    float size_X;             /// SS5アトリビュート：Xサイズ
    float size_Y;             /// SS5アトリビュート：Xサイズ
    float uv_move_X;          /// SS5アトリビュート：UV X移動
    float uv_move_Y;          /// SS5アトリビュート：UV Y移動
    float uv_rotation;        /// SS5アトリビュート：UV 回転
    float uv_scale_X;         /// SS5アトリビュート：UV Xスケール
    float uv_scale_Y;         /// SS5アトリビュート：UV Yスケール
    float boundingRadius;     /// SS5アトリビュート：当たり半径
    int colorBlendFunc;       /// SS5アトリビュート：カラーブレンドのブレンド方法
    int colorBlendType;       /// SS5アトリビュート：カラーブレンドの単色か頂点カラーか。
    bool flipX;               /// 横反転（親子関係計算済）
    bool flipY;               /// 縦反転（親子関係計算済）
    bool isVisibled;          /// 非表示（親子関係計算済）
    float instancerotationX;  /// インスタンスパーツに設定されたX回転
    float instancerotationY;  /// インスタンスパーツに設定されたY回転
    float instancerotationZ;  /// インスタンスパーツに設定されたZ回転

    void init()
    {
        flags             = 0;
        cellIndex         = 0;
        x                 = 0.0f;
        y                 = 0.0f;
        z                 = 0.0f;
        anchorX           = 0.0f;
        anchorY           = 0.0f;
        rotationX         = 0.0f;
        rotationY         = 0.0f;
        rotationZ         = 0.0f;
        scaleX            = 1.0f;
        scaleY            = 1.0f;
        opacity           = 255;
        size_X            = 1.0f;
        size_Y            = 1.0f;
        uv_move_X         = 0.0f;
        uv_move_Y         = 0.0f;
        uv_rotation       = 0.0f;
        uv_scale_X        = 1.0f;
        uv_scale_Y        = 1.0f;
        boundingRadius    = 0.0f;
        colorBlendFunc    = 0;
        colorBlendType    = 0;
        flipX             = false;
        flipY             = false;
        isVisibled        = false;
        instancerotationX = 0.0f;
        instancerotationY = 0.0f;
        instancerotationZ = 0.0f;
    }

    State() { init(); }
};

/**
 * Ss5PartNode
 */
/**
 * Ss5PartNode - one SS5 part's quad emitter.
 *
 * WHY NOT A Sprite.  The 2.x-era class derived from `Sprite` and overrode
 * `draw(Renderer*, const Mat4&, uint32_t)`.  At 3.x the virtual is
 * `Node::draw(const SceneRenderState&, const Mat4&, uint32_t)`, so that override compiles as a
 * hiding overload that is never called and every part renders through `Sprite::draw` while the
 * animation runs underneath.  A native `ax::Node` with a real `override` makes the compiler
 * enforce the seam.  The decoder, the part-state model and the matrix maths stay vendored; only
 * the render surface is ours (see `PROVENANCE.md`).
 */
class Ss5PartNode : public ax::Node
{
private:
    ax::Texture2D* _texture;
    ax::V3F_T2F_C4B_Quad _quad;
    ax::Rect _rect;
    ax::BlendFunc _blendFunc;
    ax::rhi::ProgramState* _programState;
    ax::CustomCommand _command;
    bool _commandReady;
    bool _useCustomShaderProgram;
    float _opacity;
    int _hasPremultipliedAlpha;
    int _colorBlendFuncNo;
    bool _flippedX;
    bool _flippedY;

public:
    ax::Mat4 _mat;
    State _state;
    bool _isStateChanged;
    Ss5PartNode* _parent;
    ss::Player* _ssplayer;
    float _liveFrame;

public:
    Ss5PartNode();
    ~Ss5PartNode() override;

    static Ss5PartNode* create();

    void initState()
    {
        _mat = ax::Mat4::identity;
        _state.init();
        _isStateChanged = true;
    }

    void setStateValue(float& ref, float value)
    {
        if (ref != value)
        {
            ref             = value;
            _isStateChanged = true;
        }
    }
    void setStateValue(int& ref, int value)
    {
        if (ref != value)
        {
            ref             = value;
            _isStateChanged = true;
        }
    }
    void setStateValue(bool& ref, bool value)
    {
        if (ref != value)
        {
            ref             = value;
            _isStateChanged = true;
        }
    }

    void setState(const State& state)
    {
        setStateValue(_state.flags, state.flags);
        setStateValue(_state.cellIndex, state.cellIndex);
        setStateValue(_state.x, state.x);
        setStateValue(_state.y, state.y);
        setStateValue(_state.z, state.z);
        setStateValue(_state.anchorX, state.anchorX);
        setStateValue(_state.anchorY, state.anchorY);
        setStateValue(_state.rotationX, state.rotationX);
        setStateValue(_state.rotationY, state.rotationY);
        setStateValue(_state.rotationZ, state.rotationZ);
        setStateValue(_state.scaleX, state.scaleX);
        setStateValue(_state.scaleY, state.scaleY);
        setStateValue(_state.opacity, state.opacity);
        setStateValue(_state.size_X, state.size_X);
        setStateValue(_state.size_Y, state.size_Y);
        setStateValue(_state.uv_move_X, state.uv_move_X);
        setStateValue(_state.uv_move_Y, state.uv_move_Y);
        setStateValue(_state.uv_rotation, state.uv_rotation);
        setStateValue(_state.uv_scale_X, state.uv_scale_X);
        setStateValue(_state.uv_scale_Y, state.uv_scale_Y);
        setStateValue(_state.boundingRadius, state.boundingRadius);
        setStateValue(_state.isVisibled, state.isVisibled);
        setStateValue(_state.flipX, state.flipX);
        setStateValue(_state.flipY, state.flipY);
        setStateValue(_state.colorBlendFunc, state.colorBlendFunc);
        setStateValue(_state.colorBlendType, state.colorBlendType);

        setStateValue(_state.instancerotationX, state.instancerotationX);
        setStateValue(_state.instancerotationY, state.instancerotationY);
        setStateValue(_state.instancerotationZ, state.instancerotationZ);
    }

    // The API Player::setFrame() drives.
    void setTexture(ax::Texture2D* texture);
    ax::Texture2D* getTexture() const { return _texture; }
    void setTextureRect(const ax::Rect& rect);
    ax::V3F_T2F_C4B_Quad& getAttributeRef() { return _quad; }
    void setFlippedX(bool flipped);
    void setFlippedY(bool flipped);
    void setBlendFunc(const ax::BlendFunc& blendFunc) { _blendFunc = blendFunc; }
    const ax::BlendFunc& getBlendFunc() const { return _blendFunc; }
    void setColorBlendFunc(int colorBlendFuncNo) { _colorBlendFuncNo = colorBlendFuncNo; }
    void changeShaderProgram(bool useCustomShaderProgram);
    bool isCustomShaderProgramEnabled() const;
    void sethasPremultipliedAlpha(int PremultipliedAlpha);

    void setOpacity(uint8_t opacity) override;

    // Render.
    void draw(const ax::SceneRenderState& state, const ax::Mat4& transform, uint32_t flags) override;
    const ax::Mat4& getNodeToParentTransform() const override;

private:
    void updateTextureCoords();
    void updateVertexCoords();
};

/**
 * Player
 */

static const std::string s_nullString;

// SS5 COLOUR BLEND, applied to the VERTEX colour — the reference program's arithmetic without the program.
//
// `PART_FLAG_COLOR_BLEND` stores (blend rgb, rate) in the vertex colour's rgb and ALPHA respectively. The
// reference fragment shader (this directory's `ssShader_frag.h`, carried verbatim from the pin) reads
//     float rate = v_fragmentColor.a;   vec4 blend = v_fragmentColor * rate;
//     vec4 _color = (selecter <= 1) ? pixel * (1.0 - rate) : pixel;
//     _color += (selecter == 1) ? (pixel * blend) : ((selecter == 3) ? -blend : blend);
//     pixel.rgb = _color.rgb;   pixel.a *= u_alpha;
// so the RATE is a mix weight and the sprite's own opacity arrives separately as `u_alpha` (the same value
// `CustomSprite::setOpacity` divides by 255). Upstream's reader encodes the pair as `color4 = (blend rgb,
// rate * 255)` **for that shader**.
//
// This host has no `u_selector` program yet (PROVENANCE.md delta 23; `ss5_port.md` increment 3), so the same
// arithmetic is applied where the pipeline can carry it — the vertex colour — with `pixel` := that colour.
// It is exact where the texel is white and differs elsewhere only by the additive term's texture modulation.
// WHAT MUST NOT COME BACK: `color4.a = rate * 255`. Without the shader that alpha is the SPRITE's alpha, so a
// part pulsing at rate 0.08 renders at 8 % opacity — the footer's AUTO/REPEAT indicator text vanished.
static cocos2d::Color32 applyColorBlendToVertex(const cocos2d::Color32& vertex,
                                                const cocos2d::Color32& blend,
                                                int selector,
                                                float rate)
{
    const float r  = rate < 0.0f ? 0.0f : (rate > 1.0f ? 1.0f : rate);
    const float cr = blend.r / 255.0f, cg = blend.g / 255.0f, cb = blend.b / 255.0f;
    float vr = vertex.r / 255.0f, vg = vertex.g / 255.0f, vb = vertex.b / 255.0f;
    switch (selector)
    {
    case 0:  // MIX: pixel * (1 - rate) + colour * rate
    default:
        vr = vr * (1.0f - r) + cr * r;
        vg = vg * (1.0f - r) + cg * r;
        vb = vb * (1.0f - r) + cb * r;
        break;
    case 1:  // MUL: pixel * (1 - rate) + pixel * colour * rate
        vr = vr * (1.0f - r) + vr * cr * r;
        vg = vg * (1.0f - r) + vg * cg * r;
        vb = vb * (1.0f - r) + vb * cb * r;
        break;
    case 2:  // ADD: pixel + colour * rate
        vr += cr * r;
        vg += cg * r;
        vb += cb * r;
        break;
    case 3:  // SUB: pixel - colour * rate
        vr -= cr * r;
        vg -= cg * r;
        vb -= cb * r;
        break;
    }
    const auto to8 = [](float v) { return static_cast<uint8_t>(v <= 0.0f ? 0.0f : (v >= 1.0f ? 255.0f : v * 255.0f)); };
    cocos2d::Color32 out;
    out.r = to8(vr);
    out.g = to8(vg);
    out.b = to8(vb);
    out.a = vertex.a;  // the part's own opacity -- never the rate (see above)
    return out;
}

Player::Player(void)
    : _resman(nullptr)
    , _currentRs(nullptr)
    , _currentAnimeRef(nullptr)

    , _frameSkipEnabled(true)
    , _playingFrame(0.0f)
    , _step(1.0f)
    , _loop(0)
    , _loopCount(0)
    , _isPlaying(false)
    , _isPausing(false)
    , _prevDrawFrameNo(-1)
    , _InstanceAlpha(255)
    , _InstanceRotX(0.0f)
    , _InstanceRotY(0.0f)
    , _InstanceRotZ(0.0f)
    , _isContentScaleFactorAuto(true)
    , _col_r(255)
    , _col_g(255)
    , _col_b(255)
    , _instanceOverWrite(false)

    , _userDataCallback(nullptr)
    , _playEndCallback(nullptr)
{
    int i;
    for (i = 0; i < PART_VISIBLE_MAX; i++)
    {
        _partVisible[i] = true;
        _partIndex[i]   = -1;
    }
    _instanseParam.clear();
}

Player::~Player()
{
    this->unscheduleUpdate();
    releaseParts();
    releaseData();
    releaseResourceManager();
}

Player* Player::create(ResourceManager* resman)
{
    Player* obj = new Player();
    if (obj && obj->init())
    {
        obj->setResourceManager(resman);
        obj->autorelease();
        obj->scheduleUpdate();
        return obj;
    }
    CC_SAFE_DELETE(obj);
    return nullptr;
}

bool Player::init()
{
    if (!cocos2d::Sprite::init())
    {
        return false;
    }
    return true;
}

void Player::releaseResourceManager()
{
    CC_SAFE_RELEASE_NULL(_resman);
}

void Player::setResourceManager(ResourceManager* resman)
{
    if (_resman)
        releaseResourceManager();

    if (!resman)
    {
        // nullのときはデフォルトを使用する
        resman = ResourceManager::getInstance();
    }

    CC_SAFE_RETAIN(resman);
    _resman = resman;
}

int Player::getMaxFrame() const
{
    if (_currentAnimeRef)
    {
        return (_currentAnimeRef->animationData->numFrames);
    }
    else
    {
        return (0);
    }
}

int Player::getFrameNo() const
{
    return static_cast<int>(_playingFrame);
}

void Player::setFrameNo(int frameNo)
{
    _playingFrame = frameNo;
}

float Player::getStep() const
{
    return _step;
}

void Player::setStep(float step)
{
    _step = step;
}

int Player::getLoop() const
{
    return _loop;
}

void Player::setLoop(int loop)
{
    if (loop < 0)
        return;
    _loop = loop;
}

int Player::getLoopCount() const
{
    return _loopCount;
}

void Player::clearLoopCount()
{
    _loopCount = 0;
}

void Player::setFrameSkipEnabled(bool enabled)
{
    _frameSkipEnabled = enabled;
    _playingFrame     = (int)_playingFrame;
}

bool Player::isFrameSkipEnabled() const
{
    return _frameSkipEnabled;
}

void Player::setUserDataCallback(const UserDataCallback& callback)
{
    _userDataCallback = callback;
}

void Player::setPlayEndCallback(const PlayEndCallback& callback)
{
    _playEndCallback = callback;
}

void Player::setData(const std::string& dataKey)
{
    ResourceSet* rs = _resman->getData(dataKey);
    _currentdataKey = dataKey;
    if (rs == nullptr)
    {
        std::string msg = fmt::format("Not found data > {}", dataKey);
        CCASSERT(rs != nullptr, msg.c_str());
    }

    if (_currentRs != rs)
    {
        releaseData();
        rs->retain();
        _currentRs = rs;
    }
}

void Player::releaseData()
{
    releaseAnime();
    CC_SAFE_RELEASE_NULL(_currentRs);
}

void Player::releaseAnime()
{
    releaseParts();
    CC_SAFE_RELEASE_NULL(_currentAnimeRef);
}

void Player::play(const std::string& packName, const std::string& animeName, int loop, int startFrameNo)
{
    CCASSERT(_currentRs != nullptr, "Not select data");

    AnimeRef* animeRef = _currentRs->animeCache->getReference(packName, animeName);
    if (animeRef == nullptr)
    {
        auto msg = fmt::format("Not found animation > pack={}, anime={}", packName, animeName);
        CCASSERT(animeRef != nullptr, msg.c_str());
    }
    _currentAnimename = animeName;

    play(animeRef, loop, startFrameNo);
}

void Player::play(const std::string& animeName, int loop, int startFrameNo)
{
    CCASSERT(_currentRs != nullptr, "Not select data");

    AnimeRef* animeRef = _currentRs->animeCache->getReference(animeName);
    if (animeRef == nullptr)
    {
        auto msg = fmt::format("Not found animation > anime={}", animeName);
        CCASSERT(animeRef != nullptr, msg.c_str());
    }
    _currentAnimename = animeName;

    play(animeRef, loop, startFrameNo);
}

void Player::play(AnimeRef* animeRef, int loop, int startFrameNo)
{
    if (_currentAnimeRef != animeRef)
    {
        CC_SAFE_RELEASE_NULL(_currentAnimeRef);

        animeRef->retain();
        _currentAnimeRef = animeRef;

        allocParts(animeRef->animePackData->numParts, false);
        setPartsParentage();
    }
    _playingFrame             = static_cast<float>(startFrameNo);
    _step                     = 1.0f;
    _loop                     = loop;
    _loopCount                = 0;
    _isPlaying                = true;
    _isPausing                = false;
    _prevDrawFrameNo          = -1;
    _isPlayFirstUserdataChack = true;
    _animefps                 = _currentAnimeRef->animationData->fps;

    setFrame(_playingFrame);
}

void Player::animePause()
{
    _isPausing = true;
}

void Player::animeResume()
{
    _isPausing = false;
}

void Player::stop()
{
    _isPlaying = false;
}

const std::string& Player::getPlayPackName() const
{
    return _currentAnimeRef != nullptr ? _currentAnimeRef->packName : s_nullString;
}

const std::string& Player::getPlayAnimeName() const
{
    return _currentAnimeRef != nullptr ? _currentAnimeRef->animeName : s_nullString;
}

void Player::update(float dt)
{
    updateFrame(dt);
}

void Player::updateFrame(float dt)
{
    if (!_currentAnimeRef)
        return;
    if (!_currentRs->data)
        return;

    bool playEnd     = false;
    bool toNextFrame = _isPlaying && !_isPausing;
    if (toNextFrame && (_loop == 0 || _loopCount < _loop))
    {
        // フレームを進める.
        // forward frame.
        const int numFrames = _currentAnimeRef->animationData->numFrames;

        float fdt = _frameSkipEnabled ? dt : cocos2d::Director::getInstance()->getAnimationInterval();
        float s   = fdt / (1.0f / _currentAnimeRef->animationData->fps);

        // if (!m_frameSkipEnabled) AXLOGI("%f", s);

        float next = _playingFrame + (s * _step);

        int nextFrameNo        = static_cast<int>(next);
        float nextFrameDecimal = next - static_cast<float>(nextFrameNo);
        int currentFrameNo     = static_cast<int>(_playingFrame);

        // playを行って最初のupdateでは現在のフレームのユーザーデータを確認する
        if (_isPlayFirstUserdataChack == true)
        {
            checkUserData(currentFrameNo);
            _isPlayFirstUserdataChack = false;
        }

        if (_step >= 0)
        {
            // 順再生時.
            // normal plays.
            for (int c = nextFrameNo - currentFrameNo; c; c--)
            {
                int incFrameNo = currentFrameNo + 1;
                if (incFrameNo >= numFrames)
                {
                    // アニメが一巡
                    // turned animation.
                    _loopCount += 1;
                    if (_loop && _loopCount >= _loop)
                    {
                        // 再生終了.
                        // play end.
                        playEnd = true;
                        break;
                    }

                    incFrameNo = 0;
                }
                currentFrameNo = incFrameNo;

                // このフレームのユーザーデータをチェック
                // check the user data of this frame.
                checkUserData(currentFrameNo);
            }
        }
        else
        {
            // 逆再生時.
            // reverse play.
            for (int c = currentFrameNo - nextFrameNo; c; c--)
            {
                int decFrameNo = currentFrameNo - 1;
                if (decFrameNo < 0)
                {
                    // アニメが一巡
                    // turned animation.
                    _loopCount += 1;
                    if (_loop && _loopCount >= _loop)
                    {
                        // 再生終了.
                        // play end.
                        playEnd = true;
                        break;
                    }

                    decFrameNo = numFrames - 1;
                }
                currentFrameNo = decFrameNo;

                // このフレームのユーザーデータをチェック
                // check the user data of this frame.
                checkUserData(currentFrameNo);
            }
        }
        _playingFrame = static_cast<float>(currentFrameNo) + nextFrameDecimal;
    }
    else
    {
        // アニメを手動で更新する場合
        checkUserData(getFrameNo());
    }

    setFrame(getFrameNo());

    if (playEnd)
    {
        stop();

        // 再生終了コールバックの呼び出し
        if (_playEndCallback)
        {
            _playEndCallback(this);
        }
    }
}

void Player::allocParts(int numParts, bool useCustomShaderProgram)
{
    if (getChildrenCount() < numParts)
    {
        // パーツ数だけCustomSpriteを作成する
        // create Ss5PartNode objects.
        float globalZOrder = getGlobalZOrder();
        for (auto i = getChildrenCount(); i < numParts; i++)
        {
            Ss5PartNode* sprite = Ss5PartNode::create();
            sprite->changeShaderProgram(useCustomShaderProgram);

            if (globalZOrder != 0.0f)
            {
                sprite->setGlobalZOrder(globalZOrder);
            }

            _parts.pushBack(sprite);
            addChild(sprite);
        }
    }
    else
    {
        // 多い分は解放する
        for (auto i = getChildrenCount() - 1; i >= numParts; i--)
        {
            Ss5PartNode* sprite = static_cast<Ss5PartNode*>(getChildren().at(i));
            removeChild(sprite, true);
            _parts.eraseObject(sprite);
        }

        // パラメータ初期化
        for (int i = 0; i < numParts; i++)
        {
            Ss5PartNode* sprite = static_cast<Ss5PartNode*>(getChildren().at(i));
            sprite->initState();
        }
    }

    // 全て一旦非表示にする
    for (auto child : getChildren())
    {
        child->setVisible(false);
    }
}

void Player::releaseParts()
{
    // パーツの子CustomSpriteを全て削除
    // remove children CCSprite objects.
    removeAllChildrenWithCleanup(true);
    _parts.clear();
}

void Player::setPartsParentage()
{
    if (!_currentAnimeRef)
        return;

    ToPointer ptr(_currentRs->data);
    const AnimePackData* packData = _currentAnimeRef->animePackData;
    const PartData* parts         = static_cast<const PartData*>(ptr(packData->parts));

    // 親子関係を設定
    for (int partIndex = 0; partIndex < packData->numParts; partIndex++)
    {
        const PartData* partData = &parts[partIndex];
        Ss5PartNode* sprite      = static_cast<Ss5PartNode*>(_parts.at(partIndex));

        if (partIndex > 0)
        {
            Ss5PartNode* parent = static_cast<Ss5PartNode*>(_parts.at(partData->parentIndex));
            sprite->_parent     = parent;
        }
        else
        {
            sprite->_parent = nullptr;
        }

        // インスタンスパーツの生成
        sprite->removeAllChildrenWithCleanup(true);  // 子供のパーツを削除

        std::string refanimeName = static_cast<const char*>(ptr(partData->refname));
        if (refanimeName != "")
        {
            // インスタンスパーツが設定されている
            sprite->_ssplayer = ss::Player::create();
            sprite->_ssplayer->setData(_currentdataKey);
            sprite->_ssplayer->play(
                refanimeName);  // アニメーション名を指定(ssae名/アニメーション名も可能、詳しくは後述)
            sprite->_ssplayer->stop();
            sprite->addChild(sprite->_ssplayer);
        }
    }
}

void Player::setGlobalZOrder(float globalZOrder)
{
    if (_globalZOrder != globalZOrder)
    {
        cocos2d::Sprite::setGlobalZOrder(globalZOrder);

        for (auto child : getChildren())
        {
            child->setGlobalZOrder(globalZOrder);
        }
    }
}

// indexからパーツ名を取得
const char* Player::getPartName(int partId) const
{
    ToPointer ptr(_currentRs->data);

    const AnimePackData* packData = _currentAnimeRef->animePackData;
    CCAssert(partId >= 0 && partId < packData->numParts, "partId is out of range.");

    const PartData* partData = static_cast<const PartData*>(ptr(packData->parts));
    const char* name         = static_cast<const char*>(ptr(partData[partId].name));
    return name;
}

// The instance sub-player owned by a part (see the header).
Player* Player::getInstancePlayer(int partIndex) const
{
    if (partIndex < 0 || partIndex >= static_cast<int>(_parts.size()))
        return nullptr;
    return static_cast<Ss5PartNode*>(_parts.at(partIndex))->_ssplayer;
}

// パーツ名からindexを取得
int Player::indexOfPart(const char* partName) const
{
    const AnimePackData* packData = _currentAnimeRef->animePackData;
    for (int i = 0; i < packData->numParts; i++)
    {
        const char* name = getPartName(i);
        if (strcmp(partName, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

/*
 パーツ名から指定フレームのパーツステータスを取得します。
 必要に応じて　ResluteState　を編集しデータを取得してください。
*/
bool Player::getPartState(ResluteState& result, const char* name, int frameNo)
{
    bool rc = false;
    if (_currentAnimeRef)
    {
        {
            // カレントフレームのパーツステータスを取得する
            if (frameNo == -1)
            {
                // フレームの指定が省略された場合は現在のフレームを使用する
                frameNo = getFrameNo();
            }

            if (frameNo != getFrameNo())
            {
                // 取得する再生フレームのデータが違う場合プレイヤーを更新する
                // パーツステータスの更新
                setFrame(frameNo);
            }

            ToPointer ptr(_currentRs->data);

            const AnimePackData* packData = _currentAnimeRef->animePackData;
            const PartData* parts         = static_cast<const PartData*>(ptr(packData->parts));

            for (int index = 0; index < packData->numParts; index++)
            {
                int partIndex = _partIndex[index];

                const PartData* partData = &parts[partIndex];
                const char* partName     = static_cast<const char*>(ptr(partData->name));
                if (strcmp(partName, name) == 0)
                {
                    // 必要に応じて取得するパラメータを追加してください。
                    // 当たり判定などのパーツに付属するフラグを取得する場合は　partData　のメンバを参照してください。
                    // 親から継承したスケールを反映させる場合はxスケールは_mat.m[0]、yスケールは_mat.m[5]をかけて使用してください。
                    Ss5PartNode* sprite = static_cast<Ss5PartNode*>(_parts.at(partIndex));

                    // プレイヤーの位置を取得
                    cocos2d::Vec2 pos = getPosition();
                    // プレイヤーのスケール値を取得
                    float scaleX = getScaleX() * sprite->_mat.m[0];
                    float scaleY = getScaleY() * sprite->_mat.m[5];

                    // パーツアトリビュート
                    //					sprite->_state;
                    ////SpriteStudio上のアトリビュートの値は_stateから取得してください
                    result.flags          = sprite->_state.flags;      // このフレームで更新が行われるステータスのフラグ
                    result.cellIndex      = sprite->_state.cellIndex;  // パーツに割り当てられたセルの番号
                    result.x              = (sprite->_mat.m[12] * scaleX) + pos.x;  // 画面上のX座標を取得
                    result.y              = (sprite->_mat.m[13] * scaleY) + pos.y;  // 画面上のY座標を取得
                    result.z              = sprite->_state.z;                       // Z座標アトリビュートを取得
                    result.anchorX        = sprite->_state.anchorX;  // 原点Xオフセット＋セルに設定された原点オフセットX
                    result.anchorY        = sprite->_state.anchorY;  // 原点Yオフセット＋セルに設定された原点オフセットY
                    result.rotationX      = sprite->_state.rotationX;        // SS5アトリビュート：X回転
                    result.rotationY      = sprite->_state.rotationY;        // SS5アトリビュート：Y回転
                    result.rotationZ      = sprite->_state.rotationZ;        // SS5アトリビュート：Z回転
                    result.scaleX         = sprite->_state.scaleX;           // SS5アトリビュート：Xスケール
                    result.scaleY         = sprite->_state.scaleY;           // SS5アトリビュート：Yスケール
                    result.opacity        = sprite->_state.opacity;          // 不透明度（0～255）（親子関係計算済）
                    result.size_X         = sprite->_state.size_X;           // SS5アトリビュート：Xサイズ
                    result.size_Y         = sprite->_state.size_Y;           // SS5アトリビュート：Yサイズ
                    result.scaledsize_X   = sprite->_state.size_X * scaleX;  /// 画面上のXサイズ（親子関係計算済）
                    result.scaledsize_Y   = sprite->_state.size_Y * scaleY;  /// 画面上のYサイズ（親子関係計算済）
                    result.uv_move_X      = sprite->_state.uv_move_X;        // SS5アトリビュート：UV X移動
                    result.uv_move_Y      = sprite->_state.uv_move_Y;        // SS5アトリビュート：UV Y移動
                    result.uv_rotation    = sprite->_state.uv_rotation;      // SS5アトリビュート：UV 回転
                    result.uv_scale_X     = sprite->_state.uv_scale_X;       // SS5アトリビュート：UV Xスケール
                    result.uv_scale_Y     = sprite->_state.uv_scale_Y;       // SS5アトリビュート：UV Yスケール
                    result.boundingRadius = sprite->_state.boundingRadius;   // SS5アトリビュート：当たり半径
                    result.colorBlendFunc =
                        sprite->_state.colorBlendFunc;  // SS5アトリビュート：カラーブレンドのブレンド方法
                    result.colorBlendType =
                        sprite->_state.colorBlendType;  // SS5アトリビュート：カラーブレンドの単色か頂点カラーか。
                    result.flipX      = sprite->_state.flipX;       // 横反転（親子関係計算済）
                    result.flipY      = sprite->_state.flipY;       // 縦反転（親子関係計算済）
                    result.isVisibled = sprite->_state.isVisibled;  // 非表示（親子関係計算済）

                    // パーツ設定
                    result.part_type           = partData->type;            // パーツ種別
                    result.part_boundsType     = partData->boundsType;      // 当たり判定種類
                    result.part_alphaBlendType = partData->alphaBlendType;  // BlendType

                    rc = true;
                    break;
                }
            }
            // パーツステータスを表示するフレームの内容で更新
            if (frameNo != getFrameNo())
            {
                // 取得する再生フレームのデータが違う場合プレイヤーの状態をもとに戻す
                // パーツステータスの更新
                setFrame(getFrameNo());
            }
        }
    }
    return (rc);
}

// ラベル名からラベルの設定されているフレームを取得
// ラベルが存在しない場合は戻り値が-1となります。
// ラベル名が全角でついていると取得に失敗します。
int Player::getLabelToFrame(char* findLabelName)
{
    int rc = -1;

    ToPointer ptr(_currentRs->data);

    const AnimePackData* packData  = _currentAnimeRef->animePackData;
    const AnimationData* animeData = _currentAnimeRef->animationData;

    if (!animeData->labelData)
        return -1;
    const ss_offset* labelDataIndex = static_cast<const ss_offset*>(ptr(animeData->labelData));

    int idx = 0;
    for (idx = 0; idx < animeData->labelNum; idx++)
    {
        if (!labelDataIndex[idx])
            return -1;
        const ss_u16* labelDataArray = static_cast<const ss_u16*>(ptr(labelDataIndex[idx]));

        DataArrayReader reader(labelDataArray);

        LabelData ldata;
        ss_offset offset = reader.readOffset();
        const char* str  = static_cast<const char*>(ptr(offset));
        int labelFrame   = reader.readU16();
        ldata.str        = str;
        ldata.frameNo    = labelFrame;

        if (ldata.str.compare(findLabelName) == 0)
        {
            // 同じ名前のラベルが見つかった
            return (ldata.frameNo);
        }
    }

    return (rc);
}

// パーツ名からパーツの表示、非表示を設定します
void Player::setPartVisible(std::string partsname, bool flg)
{
    bool rc = false;
    if (_currentAnimeRef)
    {
        ToPointer ptr(_currentRs->data);

        const AnimePackData* packData = _currentAnimeRef->animePackData;
        const PartData* parts         = static_cast<const PartData*>(ptr(packData->parts));

        for (int index = 0; index < packData->numParts; index++)
        {
            int partIndex = _partIndex[index];

            const PartData* partData = &parts[partIndex];
            const char* partName     = static_cast<const char*>(ptr(partData->name));
            if (strcmp(partName, partsname.c_str()) == 0)
            {
                _partVisible[index] = flg;
                break;
            }
        }
    }
}

// setContentScaleFactorの数値に合わせて内部のUV補正を有効にするか設定します。
// 専用解像度のテクスチャを用意する場合はfalseにしてください。
void Player::setContentScaleEneble(bool eneble)
{
    _isContentScaleFactorAuto = eneble;
}

// インスタンスパーツが再生するアニメを変更します。
bool Player::changeInstanceAnime(std::string partsname, std::string animename, bool overWrite, Instance keyParam)
{
    // 名前からパーツを取得
    bool rc = false;
    if (_currentAnimeRef)
    {
        ToPointer ptr(_currentRs->data);

        const AnimePackData* packData = _currentAnimeRef->animePackData;
        const PartData* parts         = static_cast<const PartData*>(ptr(packData->parts));

        for (int index = 0; index < packData->numParts; index++)
        {
            int partIndex = _partIndex[index];

            const PartData* partData = &parts[partIndex];
            const char* partName     = static_cast<const char*>(ptr(partData->name));
            if (strcmp(partName, partsname.c_str()) == 0)
            {
                Ss5PartNode* sprite = static_cast<Ss5PartNode*>(_parts.at(partIndex));
                if (sprite->_ssplayer)
                {
                    // パーツがインスタンスパーツの場合は再生するアニメを設定する
                    // アニメが入れ子にならないようにチェックする
                    if (_currentAnimename != animename)
                    {
                        sprite->_ssplayer->play(animename);
                        setInstanceParam(overWrite, keyParam);  // インスタンスパラメータの設定
                        sprite->_ssplayer->animeResume();       // アニメ切り替え時にがたつく問題の対応
                        sprite->_liveFrame = 0;                 // 独立動作の場合再生位置をリセット
                        rc                 = true;
                    }
                }

                break;
            }
        }
    }

    return (rc);
}

// アニメーションの色成分を変更します
void Player::setColor(int r, int g, int b)
{
    _col_r = r;
    _col_g = g;
    _col_b = b;
}

// インスタンスパラメータを設定します
void Player::setInstanceParam(bool overWrite, Instance keyParam)
{
    _instanceOverWrite = overWrite;  // インスタンス情報を上書きするか？
    _instanseParam     = keyParam;   // インスタンスパラメータ
}
// インスタンスパラメータを取得します
void Player::getInstanceParam(bool* overWrite, Instance* keyParam)
{
    *overWrite = _instanceOverWrite;  // インスタンス情報を上書きするか？
    *keyParam  = _instanseParam;      // インスタンスパラメータ
}

void Player::setFrame(int frameNo)
{
    if (!_currentAnimeRef)
        return;
    if (!_currentRs->data)
        return;

    bool forceUpdate = false;
    {
        // フリップに変化があったときは必ず描画を更新する
        Ss5PartNode* root = static_cast<Ss5PartNode*>(_parts.at(0));
        float scaleX      = isFlippedX() ? -1.0f : 1.0f;
        float scaleY      = isFlippedY() ? -1.0f : 1.0f;
        root->setStateValue(root->_state.scaleX, scaleX);
        root->setStateValue(root->_state.scaleY, scaleY);
        forceUpdate = root->_isStateChanged;
    }

    // 前回の描画フレームと同じときはスキップ
    // インスタンスアニメがあるので毎フレーム更新するためコメントに変更
    //	if (!forceUpdate && frameNo == _prevDrawFrameNo) return;
    _prevDrawFrameNo = frameNo;

    ToPointer ptr(_currentRs->data);

    const AnimePackData* packData = _currentAnimeRef->animePackData;
    // プレイヤーが再生できるパーツの最大数を超えたアニメーションを再生している。
    // SS5Player.hに記載されている定数 #define PART_VISIBLE_MAX (xxx) の数値を編集してください。
    CCASSERT(packData->numParts < PART_VISIBLE_MAX, "Change #define PART_VISIBLE_MAX");

    const PartData* parts = static_cast<const PartData*>(ptr(packData->parts));

    const AnimationData* animeData  = _currentAnimeRef->animationData;
    const ss_offset* frameDataIndex = static_cast<const ss_offset*>(ptr(animeData->frameData));

    const ss_u16* frameDataArray = static_cast<const ss_u16*>(ptr(frameDataIndex[frameNo]));
    DataArrayReader reader(frameDataArray);

    const AnimationInitialData* initialDataList = static_cast<const AnimationInitialData*>(ptr(animeData->defaultData));

    State state;

    for (int index = 0; index < packData->numParts; index++)
    {
        int partIndex                    = reader.readS16();
        const PartData* partData         = &parts[partIndex];
        const AnimationInitialData* init = &initialDataList[partIndex];

        // optional parameters
        int flags            = reader.readU32();
        int cellIndex        = flags & PART_FLAG_CELL_INDEX ? reader.readS16() : init->cellIndex;
        float x              = flags & PART_FLAG_POSITION_X ? reader.readS16() : init->positionX;
        float y              = flags & PART_FLAG_POSITION_Y ? reader.readS16() : init->positionY;
        float z              = flags & PART_FLAG_POSITION_Z ? reader.readS16() : init->positionZ;
        float anchorX        = flags & PART_FLAG_ANCHOR_X ? reader.readFloat() : init->anchorX;
        float anchorY        = flags & PART_FLAG_ANCHOR_Y ? reader.readFloat() : init->anchorY;
        float rotationX      = flags & PART_FLAG_ROTATIONX ? -reader.readFloat() : -init->rotationX;
        float rotationY      = flags & PART_FLAG_ROTATIONY ? -reader.readFloat() : -init->rotationY;
        float rotationZ      = flags & PART_FLAG_ROTATIONZ ? -reader.readFloat() : -init->rotationZ;
        float scaleX         = flags & PART_FLAG_SCALE_X ? reader.readFloat() : init->scaleX;
        float scaleY         = flags & PART_FLAG_SCALE_Y ? reader.readFloat() : init->scaleY;
        int opacity          = flags & PART_FLAG_OPACITY ? reader.readU16() : init->opacity;
        float size_X         = flags & PART_FLAG_SIZE_X ? reader.readFloat() : init->size_X;
        float size_Y         = flags & PART_FLAG_SIZE_Y ? reader.readFloat() : init->size_Y;
        float uv_move_X      = flags & PART_FLAG_U_MOVE ? reader.readFloat() : init->uv_move_X;
        float uv_move_Y      = flags & PART_FLAG_V_MOVE ? reader.readFloat() : init->uv_move_Y;
        float uv_rotation    = flags & PART_FLAG_UV_ROTATION ? reader.readFloat() : init->uv_rotation;
        float uv_scale_X     = flags & PART_FLAG_U_SCALE ? reader.readFloat() : init->uv_scale_X;
        float uv_scale_Y     = flags & PART_FLAG_V_SCALE ? reader.readFloat() : init->uv_scale_Y;
        float boundingRadius = flags & PART_FLAG_BOUNDINGRADIUS ? reader.readFloat() : init->boundingRadius;

        bool flipX      = (bool)(flags & PART_FLAG_FLIP_H);
        bool flipY      = (bool)(flags & PART_FLAG_FLIP_V);
        bool isVisibled = !(flags & PART_FLAG_INVISIBLE);

        if (_partVisible[index] == false)
        {
            // ユーザーが任意に非表示としたパーツは非表示に設定
            isVisibled = false;
        }

        // 固定少数を少数へ戻す
        x = x / DOT;
        y = y / DOT;

        z = z / DOT;

        _partIndex[index] = partIndex;

        // インスタンスパーツのパラメータを加える
        // 不透明度はすでにコンバータで親の透明度が計算されているため
        // 全パーツにインスタンスの透明度を加える必要がある
        opacity = (opacity * _InstanceAlpha) / 255;

        // ステータス保存
        state.flags             = flags;
        state.cellIndex         = cellIndex;
        state.x                 = x;
        state.y                 = y;
        state.z                 = z;
        state.anchorX           = anchorX;
        state.anchorY           = anchorY;
        state.rotationX         = rotationX;
        state.rotationY         = rotationY;
        state.rotationZ         = rotationZ;
        state.scaleX            = scaleX;
        state.scaleY            = scaleY;
        state.opacity           = opacity;
        state.size_X            = size_X;
        state.size_Y            = size_Y;
        state.uv_move_X         = uv_move_X;
        state.uv_move_Y         = uv_move_Y;
        state.uv_rotation       = uv_rotation;
        state.uv_scale_X        = uv_scale_X;
        state.uv_scale_Y        = uv_scale_Y;
        state.boundingRadius    = boundingRadius;
        state.isVisibled        = isVisibled;
        state.flipX             = flipX;
        state.flipY             = flipY;
        state.instancerotationX = _InstanceRotX;
        state.instancerotationY = _InstanceRotY;
        state.instancerotationZ = _InstanceRotZ;

        Ss5PartNode* sprite = static_cast<Ss5PartNode*>(_parts.at(partIndex));

        // 表示設定
        if (opacity == 0)
        {
            // 不透明度0の時は非表示にする
            isVisibled = false;
        }
        sprite->setState(state);
        sprite->setLocalZOrder(index);

        sprite->setPosition(cocos2d::Point(x, y));
        //		sprite->setRotation(rotationZ);				// for Cocos2d-x ver 3.6
        // for Cocos2d-x ver 3.7
        cocos2d::Vec3 rot(rotationX, rotationY, rotationZ);
        sprite->setRotation3D(rot);
        // --

        CellRef* cellRef     = cellIndex >= 0 ? _currentRs->cellCache->getReference(cellIndex) : nullptr;
        bool setBlendEnabled = true;
        if (cellRef)
        {
            if (cellRef->texture)
            {
                sprite->setTexture(cellRef->texture);
                sprite->setTextureRect(cellRef->rect);

                if (setBlendEnabled)
                {
                    // ブレンド方法を設定
                    // 標準状態でMIXブレンド相当になります
                    // BlendFuncの値を変更することでブレンド方法を切り替えます
                    cocos2d::BlendFunc blendFunc = sprite->getBlendFunc();

                    if (flags & PART_FLAG_COLOR_BLEND)
                    {
                        // カラーブレンドを行うときはカスタムシェーダーを使用する
                        sprite->changeShaderProgram(true);

                        if (!cellRef->texture->hasPremultipliedAlpha())
                        {
                            blendFunc.src = cocos2d::backend::BlendFactor::SRC_ALPHA;
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                        }
                        else
                        {
                            blendFunc.src = AX_BLEND_SRC;
                            blendFunc.dst = AX_BLEND_DST;
                        }

                        // カスタムシェーダを使用する場合
                        blendFunc.src = cocos2d::backend::BlendFactor::SRC_ALPHA;

                        // 加算ブレンド
                        if (partData->alphaBlendType == BLEND_ADD)
                        {
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE;
                        }
                        // 減算ブレンド
                        if (partData->alphaBlendType == BLEND_SUB)
                        {
                            blendFunc.src = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_COLOR;
                        }
                    }
                    else
                    {
                        sprite->changeShaderProgram(false);
                        // 通常ブレンド
                        if (partData->alphaBlendType == BLEND_MIX)
                        {
                            if (opacity < 255)
                            {
                                if (!cellRef->texture->hasPremultipliedAlpha())
                                {
                                    blendFunc.src = cocos2d::backend::BlendFactor::SRC_ALPHA;
                                    blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                                }
                                else
                                {
                                    blendFunc.src = cocos2d::backend::BlendFactor::ONE;
                                    blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                                }
                            }
                            else
                            {
                                blendFunc.src = cocos2d::backend::BlendFactor::ONE;
                                blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                            }
                        }
                        // 加算ブレンド
                        if (partData->alphaBlendType == BLEND_ADD)
                        {
                            blendFunc.src = cocos2d::backend::BlendFactor::SRC_ALPHA;
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE;
                        }
                        // 乗算ブレンド
                        if (partData->alphaBlendType == BLEND_MUL)
                        {
                            blendFunc.src = cocos2d::backend::BlendFactor::DST_COLOR;
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                        }
                        // 減算ブレンド
                        if (partData->alphaBlendType == BLEND_SUB)
                        {
                            blendFunc.src = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_ALPHA;
                            blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_COLOR;
                        }
                        /*
                        //除外
                        if (partData->alphaBlendType == BLEND_) {
                                blendFunc.src = GL_ONE_MINUS_DST_COLOR;
                                blendFunc.dst = cocos2d::backend::BlendFactor::ONE_MINUS_SRC_COLOR;
                        }
                        //スクリーン
                        if (partData->alphaBlendType == BLEND_) {
                                blendFunc.src = GL_ONE_MINUS_DST_COLOR;
                                blendFunc.dst = cocos2d::backend::BlendFactor::ONE;
                        }
                        */
                    }

                    sprite->setBlendFunc(blendFunc);
                }
            }
            else
            {
                sprite->setTexture(nullptr);
                sprite->setTextureRect(cocos2d::Rect());
                // セルが無く通常パーツ、ヌルパーツの時は非表示にする
                if ((partData->type == PARTTYPE_NORMAL) || (partData->type == PARTTYPE_NULL))
                {
                    isVisibled = false;
                }
            }
        }
        else
        {
            sprite->setTexture(nullptr);
            sprite->setTextureRect(cocos2d::Rect());
            // セルが無く通常パーツ、ヌルパーツの時は非表示にする
            if ((partData->type == PARTTYPE_NORMAL) || (partData->type == PARTTYPE_NULL))
            {
                isVisibled = false;
            }
        }
        sprite->setVisible(isVisibled);

        sprite->setAnchorPoint(cocos2d::Point(anchorX, 1.0f - anchorY));  // cocosは下が-なので座標を反転させる
        sprite->setFlippedX(flags & PART_FLAG_FLIP_H);
        sprite->setFlippedY(flags & PART_FLAG_FLIP_V);
        sprite->setOpacity(opacity);

        // 頂点データの取得
        cocos2d::V3F_T2F_C4B_Quad& quad = sprite->getAttributeRef();
        if (_isContentScaleFactorAuto == true)
        {
            // ContentScaleFactor対応
            float cScale = cocos2d::Director::getInstance()->getContentScaleFactor();
            quad.tl.texCoord.u /= cScale;
            quad.tr.texCoord.u /= cScale;
            quad.bl.texCoord.u /= cScale;
            quad.br.texCoord.u /= cScale;
            quad.tl.texCoord.v /= cScale;
            quad.tr.texCoord.v /= cScale;
            quad.bl.texCoord.v /= cScale;
            quad.br.texCoord.v /= cScale;
        }

        // サイズ設定
        if (flags & PART_FLAG_SIZE_X)
        {
            float w      = 0;
            float center = 0;
            w            = (quad.tr.position.x - quad.tl.position.x) / 2.0f;
            if (w != 0.0f)
            {
                center      = quad.tl.position.x + w;
                float scale = (size_X / 2.0f) / w;

                quad.bl.position.x = center - (w * scale);
                quad.br.position.x = center + (w * scale);
                quad.tl.position.x = center - (w * scale);
                quad.tr.position.x = center + (w * scale);
            }
        }
        if (flags & PART_FLAG_SIZE_Y)
        {
            float h      = 0;
            float center = 0;
            h            = (quad.bl.position.y - quad.tl.position.y) / 2.0f;
            if (h != 0.0f)
            {
                center      = quad.tl.position.y + h;
                float scale = (size_Y / 2.0f) / h;

                quad.bl.position.y = center - (h * scale);
                quad.br.position.y = center - (h * scale);
                quad.tl.position.y = center + (h * scale);
                quad.tr.position.y = center + (h * scale);
            }
        }
        sprite->setScale(scaleX, scaleY);  // スケール設定

        // 頂点変形のオフセット値を反映
        if (flags & PART_FLAG_VERTEX_TRANSFORM)
        {
            int vt_flags = reader.readU16();
            if (vt_flags & VERTEX_FLAG_LT)
            {
                quad.tl.position.x += reader.readS16();
                quad.tl.position.y += reader.readS16();
            }
            if (vt_flags & VERTEX_FLAG_RT)
            {
                quad.tr.position.x += reader.readS16();
                quad.tr.position.y += reader.readS16();
            }
            if (vt_flags & VERTEX_FLAG_LB)
            {
                quad.bl.position.x += reader.readS16();
                quad.bl.position.y += reader.readS16();
            }
            if (vt_flags & VERTEX_FLAG_RB)
            {
                quad.br.position.x += reader.readS16();
                quad.br.position.y += reader.readS16();
            }
        }

        // 頂点情報の取得
        uint8_t alpha           = (uint8_t)opacity;
        cocos2d::Color32 color4 = {0xff, 0xff, 0xff, alpha};

        sprite->sethasPremultipliedAlpha(0);  //
        if (cellRef)
        {
            if (cellRef->texture)
            {
                if (cellRef->texture->hasPremultipliedAlpha())
                {
                    // テクスチャのカラー値にアルファがかかっている場合は、アルファ値をカラー値に反映させる
                    color4.r = color4.r * alpha * _col_r / 255 / 255;
                    color4.g = color4.g * alpha * _col_g / 255 / 255;
                    color4.b = color4.b * alpha * _col_b / 255 / 255;
                    // 加算ブレンド
                    if (partData->alphaBlendType == BLEND_ADD)
                    {
                        color4.a =
                            255;  // 加算の場合はアルファの計算を行わない。(カラー値にアルファ分が計算されているため)
                    }
                    sprite->sethasPremultipliedAlpha(1);
                }
                else
                {
                    // テクスチャのカラー値を変更する
                    color4.r = color4.r * _col_r / 255;
                    color4.g = color4.g * _col_g / 255;
                    color4.b = color4.b * _col_b / 255;
                }
            }
        }
        quad.tl.color = quad.tr.color = quad.bl.color = quad.br.color = color4;

        // The part's own vertex colour — white x opacity (premultiplied-aware). The colour blend mixes INTO
        // this; it must not replace its alpha (applyColorBlendToVertex above carries the reference program's
        // formula and the delta note).
        const cocos2d::Color32 partColor = color4;

        // カラーブレンドの反映
        if (flags & PART_FLAG_COLOR_BLEND)
        {

            int typeAndFlags = reader.readU16();
            int funcNo       = typeAndFlags & 0xff;
            int cb_flags     = (typeAndFlags >> 8) & 0xff;
            float blend_rate = 1.0f;

            sprite->setColorBlendFunc(funcNo);
            cocos2d::Color32 blend;
            blend.r = blend.g = blend.b = blend.a = 0xff;

            if (cb_flags & VERTEX_FLAG_ONE)
            {
                blend_rate = reader.readFloat();
                reader.readColor(blend);

                quad.tl.color = quad.tr.color = quad.bl.color = quad.br.color =
                    applyColorBlendToVertex(partColor, blend, funcNo, blend_rate);
            }
            else
            {
                if (cb_flags & VERTEX_FLAG_LT)
                {
                    blend_rate = reader.readFloat();
                    reader.readColor(blend);
                    quad.tl.color = applyColorBlendToVertex(partColor, blend, funcNo, blend_rate);
                }
                if (cb_flags & VERTEX_FLAG_RT)
                {
                    blend_rate = reader.readFloat();
                    reader.readColor(blend);
                    quad.tr.color = applyColorBlendToVertex(partColor, blend, funcNo, blend_rate);
                }
                if (cb_flags & VERTEX_FLAG_LB)
                {
                    blend_rate = reader.readFloat();
                    reader.readColor(blend);
                    quad.bl.color = applyColorBlendToVertex(partColor, blend, funcNo, blend_rate);
                }
                if (cb_flags & VERTEX_FLAG_RB)
                {
                    blend_rate = reader.readFloat();
                    reader.readColor(blend);
                    quad.br.color = applyColorBlendToVertex(partColor, blend, funcNo, blend_rate);
                }
            }
        }
        // uvスクロール
        {
            quad.tl.texCoord.u += uv_move_X;
            quad.tr.texCoord.u += uv_move_X;
            quad.bl.texCoord.u += uv_move_X;
            quad.br.texCoord.u += uv_move_X;
        }
        {
            quad.tl.texCoord.v += uv_move_Y;
            quad.tr.texCoord.v += uv_move_Y;
            quad.bl.texCoord.v += uv_move_Y;
            quad.br.texCoord.v += uv_move_Y;
        }

        float u_wide   = 0;
        float v_height = 0;
        float u_center = 0;
        float v_center = 0;
        float u_code   = 1;
        float v_code   = 1;

        if (flags & PART_FLAG_FLIP_H)
        {
            // 左右反転を行う場合はテクスチャUVを逆にする
            u_wide   = (quad.tl.texCoord.u - quad.tr.texCoord.u) / 2.0f;
            u_center = quad.tr.texCoord.u + u_wide;
            u_code   = -1;
        }
        else
        {
            u_wide   = (quad.tr.texCoord.u - quad.tl.texCoord.u) / 2.0f;
            u_center = quad.tl.texCoord.u + u_wide;
        }
        if (flags & PART_FLAG_FLIP_V)
        {
            // 左右反転を行う場合はテクスチャUVを逆にする
            v_height = (quad.tl.texCoord.v - quad.bl.texCoord.v) / 2.0f;
            v_center = quad.bl.texCoord.v + v_height;
            v_code   = -1;
        }
        else
        {
            v_height = (quad.bl.texCoord.v - quad.tl.texCoord.v) / 2.0f;
            v_center = quad.tl.texCoord.v + v_height;
        }

        // UVスケール
        if (flags & PART_FLAG_U_SCALE)
        {
            quad.tl.texCoord.u = u_center - (u_wide * uv_scale_X * u_code);
            quad.tr.texCoord.u = u_center + (u_wide * uv_scale_X * u_code);
            quad.bl.texCoord.u = u_center - (u_wide * uv_scale_X * u_code);
            quad.br.texCoord.u = u_center + (u_wide * uv_scale_X * u_code);
        }
        if (flags & PART_FLAG_V_SCALE)
        {
            quad.tl.texCoord.v = v_center - (v_height * uv_scale_Y * v_code);
            quad.tr.texCoord.v = v_center - (v_height * uv_scale_Y * v_code);
            quad.bl.texCoord.v = v_center + (v_height * uv_scale_Y * v_code);
            quad.br.texCoord.v = v_center + (v_height * uv_scale_Y * v_code);
        }

        // UV回転
        if (flags & PART_FLAG_UV_ROTATION)
        {
            // 頂点位置を回転させる
            get_uv_rotation(&quad.tl.texCoord.u, &quad.tl.texCoord.v, u_center, v_center, uv_rotation);
            get_uv_rotation(&quad.tr.texCoord.u, &quad.tr.texCoord.v, u_center, v_center, uv_rotation);
            get_uv_rotation(&quad.bl.texCoord.u, &quad.bl.texCoord.v, u_center, v_center, uv_rotation);
            get_uv_rotation(&quad.br.texCoord.u, &quad.br.texCoord.v, u_center, v_center, uv_rotation);
        }

        // インスタンスパーツの場合
        if (partData->type == PARTTYPE_INSTANCE)
        {
            bool overWrite;
            Instance keyParam;
            getInstanceParam(&overWrite, &keyParam);
            // 描画
            int refKeyframe   = 0;
            int refStartframe = 0;
            int refEndframe   = 0;
            float refSpeed    = 0;
            int refloopNum    = 0;
            bool infinity     = false;
            bool reverse      = false;
            bool pingpong     = false;
            bool independent  = false;
            if (flags & PART_FLAG_INSTANCE_KEYFRAME)
            {
                refKeyframe = reader.readS16();
            }
            if (flags & PART_FLAG_INSTANCE_START)
            {
                refStartframe = reader.readS16();
            }
            if (flags & PART_FLAG_INSTANCE_END)
            {
                refEndframe = reader.readS16();
            }
            if (flags & PART_FLAG_INSTANCE_SPEED)
            {
                refSpeed = reader.readFloat();
            }
            if (flags & PART_FLAG_INSTANCE_LOOP)
            {
                refloopNum = reader.readS16();
            }
            if (flags & PART_FLAG_INSTANCE_LOOP_FLG)
            {
                int lflags = reader.readS16();
                if (lflags & INSTANCE_LOOP_FLAG_INFINITY)
                {
                    // 無限ループ
                    infinity = true;
                }
                if (lflags & INSTANCE_LOOP_FLAG_REVERSE)
                {
                    // 逆再生
                    reverse = true;
                }
                if (lflags & INSTANCE_LOOP_FLAG_PINGPONG)
                {
                    // 往復
                    pingpong = true;
                }
                if (lflags & INSTANCE_LOOP_FLAG_INDEPENDENT)
                {
                    // 独立
                    independent = true;
                }
            }
            // インスタンスパラメータを上書きする
            if (overWrite == true)
            {
                refStartframe = keyParam.refStartframe;  // 開始フレーム
                refEndframe   = keyParam.refEndframe;    // 終了フレーム
                refSpeed      = keyParam.refSpeed;       // 再生速度
                refloopNum    = keyParam.refloopNum;     // ループ回数
                infinity      = keyParam.infinity;       // 無限ループ
                reverse       = keyParam.reverse;        // 逆再選
                pingpong      = keyParam.pingpong;       // 往復
                independent   = keyParam.independent;    // 独立動作
            }

            // タイムライン上の時間 （絶対時間）
            int time = frameNo;

            // 独立動作の場合
            if (independent)
            {
                float fdt   = cocos2d::Director::getInstance()->getAnimationInterval();
                float delta = fdt / (1.0f / _animefps);  // v1.0.8	独立動作時は親アニメのfpsを使用する
                //				float delta = fdt / (1.0f / sprite->_ssplayer->_animefps);	//v1.0.7
                // 独立動作時はソースアニメのfpsを使用する

                sprite->_liveFrame += delta;
                time = (int)sprite->_liveFrame;
            }

            // このインスタンスが配置されたキーフレーム（絶対時間）
            int selfTopKeyframe = refKeyframe;

            int reftime = (time * refSpeed) - selfTopKeyframe;  // 開始から現在の経過時間
            if (reftime < 0)
                continue;  // そもそも生存時間に存在していない

            int inst_scale = (refEndframe - refStartframe) + 1;  // インスタンスの尺

            // 尺が０もしくはマイナス（あり得ない
            if (inst_scale <= 0)
                continue;
            // changeInstanceAnime()でソースアニメの参照を変更した場合に尺が変わるので、超えてしまう場合がある。
            // 最大を超えた場合はメモリ外を参照してしまうのでアサートで止めておく
            CCASSERT(inst_scale <= sprite->_ssplayer->_currentAnimeRef->animationData->numFrames,
                     "_playingFrame It has more than the length of the InstanceAnimation");

            int nowloop = (reftime / inst_scale);  // 現在までのループ数

            int checkloopnum = refloopNum;

            // pingpongの場合では２倍にする
            if (pingpong)
                checkloopnum = checkloopnum * 2;

            // 無限ループで無い時にループ数をチェック
            if (!infinity)  // 無限フラグが有効な場合はチェックせず
            {
                if (nowloop >= checkloopnum)
                {
                    reftime = inst_scale - 1;
                    nowloop = checkloopnum - 1;
                }
            }

            int temp_frame = reftime % inst_scale;  // ループを加味しないインスタンスアニメ内のフレーム

            // 参照位置を決める
            // 現在の再生フレームの計算
            int _time = 0;
            if (pingpong && (nowloop % 2 == 1))
            {
                if (reverse)
                {
                    reverse = false;  // 反転
                }
                else
                {
                    reverse = true;  // 反転
                }
            }

            if (reverse)
            {
                // リバースの時
                _time = refEndframe - temp_frame;
            }
            else
            {
                // 通常時
                _time = temp_frame + refStartframe;
            }
            // インスタンスパラメータを設定
            sprite->_ssplayer->setAlpha(opacity);
            sprite->_ssplayer->set_InstanceRotation(rotationX, rotationY, rotationZ);
            sprite->_ssplayer->setContentScaleEneble(_isContentScaleFactorAuto);
            sprite->_ssplayer->setColor(_col_r, _col_g, _col_b);

            // インスタンス用SSPlayerに再生フレームを設定する
            sprite->_ssplayer->setFrameNo(_time);
        }
    }

    // 親に変更があるときは自分も更新するようフラグを設定する
    for (int partIndex = 1; partIndex < packData->numParts; partIndex++)
    {
        const PartData* partData = &parts[partIndex];
        Ss5PartNode* sprite      = static_cast<Ss5PartNode*>(_parts.at(partIndex));
        Ss5PartNode* parent      = static_cast<Ss5PartNode*>(_parts.at(partData->parentIndex));

        if (parent->_isStateChanged)
        {
            sprite->_isStateChanged = true;
        }
    }

    // 行列の更新
    cocos2d::Mat4 mat, t;
    for (int partIndex = 0; partIndex < packData->numParts; partIndex++)
    {
        const PartData* partData = &parts[partIndex];
        Ss5PartNode* sprite      = static_cast<Ss5PartNode*>(_parts.at(partIndex));

        if (sprite->_isStateChanged)
        {
            if (partIndex > 0)
            {
                Ss5PartNode* parent = static_cast<Ss5PartNode*>(_parts.at(partData->parentIndex));
                mat                 = parent->_mat;
            }
            else
            {
                mat = cocos2d::Mat4::identity;
                // 親がいない場合インスタンスパーツの値を初期値とする
                cocos2d::Mat4::createRotationX(AX_DEGREES_TO_RADIANS(-sprite->_state.instancerotationX), &t);
                mat = mat * t;

                cocos2d::Mat4::createRotationY(AX_DEGREES_TO_RADIANS(-sprite->_state.instancerotationY), &t);
                mat = mat * t;

                //				cocos2d::Mat4::createRotationZ(CC_DEGREES_TO_RADIANS(-sprite->_state.instancerotationZ),
                //&t); 				mat = mat * t;

                // rootパーツの場合はプレイヤーのフリップをみてスケールを反転する
                float scaleX = isFlippedX() ? -1.0f : 1.0f;
                float scaleY = isFlippedY() ? -1.0f : 1.0f;

                cocos2d::Mat4::createScale(scaleX, scaleY, 1.0f, &t);
                mat = mat * t;
            }

            cocos2d::Mat4::createTranslation(sprite->_state.x, sprite->_state.y, 0.0f, &t);
            mat = mat * t;

            cocos2d::Mat4::createRotationX(AX_DEGREES_TO_RADIANS(-sprite->_state.rotationX), &t);
            mat = mat * t;

            cocos2d::Mat4::createRotationY(AX_DEGREES_TO_RADIANS(-sprite->_state.rotationY), &t);
            mat = mat * t;

            cocos2d::Mat4::createRotationZ(AX_DEGREES_TO_RADIANS(-sprite->_state.rotationZ), &t);
            mat = mat * t;

            cocos2d::Mat4::createScale(sprite->_state.scaleX, sprite->_state.scaleY, 1.0f, &t);
            mat = mat * t;

            sprite->_mat            = mat;
            sprite->_isStateChanged = false;

            // 行列を再計算させる
            sprite->setAdditionalTransform(nullptr);
        }
    }
}

// ユーザーデータの取得
void Player::checkUserData(int frameNo)
{
    if (!_userDataCallback)
        return;

    ToPointer ptr(_currentRs->data);

    const AnimePackData* packData  = _currentAnimeRef->animePackData;
    const AnimationData* animeData = _currentAnimeRef->animationData;
    const PartData* parts          = static_cast<const PartData*>(ptr(packData->parts));

    if (!animeData->userData)
        return;
    const ss_offset* userDataIndex = static_cast<const ss_offset*>(ptr(animeData->userData));

    if (!userDataIndex[frameNo])
        return;
    const ss_u16* userDataArray = static_cast<const ss_u16*>(ptr(userDataIndex[frameNo]));

    DataArrayReader reader(userDataArray);
    int numUserData = reader.readU16();

    for (int i = 0; i < numUserData; i++)
    {
        int flags     = reader.readU16();
        int partIndex = reader.readU16();

        _userData.flags = 0;

        if (flags & UserData::FLAG_INTEGER)
        {
            _userData.flags |= UserData::FLAG_INTEGER;
            _userData.integer = reader.readS32();
        }
        else
        {
            _userData.integer = 0;
        }

        if (flags & UserData::FLAG_RECT)
        {
            _userData.flags |= UserData::FLAG_RECT;
            _userData.rect[0] = reader.readS32();
            _userData.rect[1] = reader.readS32();
            _userData.rect[2] = reader.readS32();
            _userData.rect[3] = reader.readS32();
        }
        else
        {
            _userData.rect[0] = _userData.rect[1] = _userData.rect[2] = _userData.rect[3] = 0;
        }

        if (flags & UserData::FLAG_POINT)
        {
            _userData.flags |= UserData::FLAG_POINT;
            _userData.point[0] = reader.readS32();
            _userData.point[1] = reader.readS32();
        }
        else
        {
            _userData.point[0] = _userData.point[1] = 0;
        }

        if (flags & UserData::FLAG_STRING)
        {
            _userData.flags |= UserData::FLAG_STRING;
            int size          = reader.readU16();
            ss_offset offset  = reader.readOffset();
            const char* str   = static_cast<const char*>(ptr(offset));
            _userData.str     = str;
            _userData.strSize = size;
        }
        else
        {
            _userData.str     = 0;
            _userData.strSize = 0;
        }

        _userData.partName = static_cast<const char*>(ptr(parts[partIndex].name));
        _userData.frameNo  = frameNo;

        _userDataCallback(this, &_userData);
    }
}

#define __PI__                 (3.14159265358979323846f)
#define RadianToDegree(Radian) ((double)Radian * (180.0f / __PI__))
#define DegreeToRadian(Degree) ((double)Degree * (__PI__ / 180.0f))

void Player::get_uv_rotation(float* u, float* v, float cu, float cv, float deg)
{
    float dx = *u - cu;  // 中心からの距離(X)
    float dy = *v - cv;  // 中心からの距離(Y)

    float tmpX = (dx * cosf(DegreeToRadian(deg))) - (dy * sinf(DegreeToRadian(deg)));  // 回転
    float tmpY = (dx * sinf(DegreeToRadian(deg))) + (dy * cosf(DegreeToRadian(deg)));

    *u = (cu + tmpX);  // 元の座標にオフセットする
    *v = (cv + tmpY);
}

// インスタンスパーツのアルファ値を設定
void Player::setAlpha(int alpha)
{
    _InstanceAlpha = alpha;
}

// インスタンスパーツの回転値を設定
void Player::set_InstanceRotation(float rotX, float rotY, float rotZ)
{
    _InstanceRotX = rotX;
    _InstanceRotY = rotY;
    _InstanceRotZ = rotZ;
}

/**
 * Ss5PartNode
 */

Ss5PartNode::Ss5PartNode()
    : _texture(nullptr)
    , _blendFunc(ax::BlendFunc::ALPHA_NON_PREMULTIPLIED)
    , _programState(nullptr)
    , _commandReady(false)
    , _useCustomShaderProgram(false)
    , _opacity(1.0f)
    , _hasPremultipliedAlpha(0)
    , _colorBlendFuncNo(0)
    , _flippedX(false)
    , _flippedY(false)
    , _liveFrame(0.0f)
{
    std::memset(&_quad, 0, sizeof(_quad));
}

Ss5PartNode::~Ss5PartNode()
{
    AX_SAFE_RELEASE_NULL(_programState);
}

Ss5PartNode* Ss5PartNode::create()
{
    Ss5PartNode* pNode = new Ss5PartNode();
    if (pNode && pNode->init())
    {
        pNode->initState();
        pNode->autorelease();
        return pNode;
    }
    AX_SAFE_DELETE(pNode);
    return nullptr;
}

void Ss5PartNode::changeShaderProgram(bool useCustomShaderProgram)
{
    // The SS5 colour-blend selector program belongs to increment 3 (ss5_port.md 9-10).  Until it
    // lands every part draws through the same quad emitter, so only the request is recorded - the
    // call sites and this flag are the seam the SS5 program plugs into.
    _useCustomShaderProgram = useCustomShaderProgram;
}

void Ss5PartNode::sethasPremultipliedAlpha(int PremultipliedAlpha)
{
    _hasPremultipliedAlpha = PremultipliedAlpha;
}

bool Ss5PartNode::isCustomShaderProgramEnabled() const
{
    return _useCustomShaderProgram;
}

void Ss5PartNode::setOpacity(uint8_t opacity)
{
    ax::Node::setOpacity(opacity);
    _opacity = static_cast<float>(opacity) / 255.0f;
}

void Ss5PartNode::setTexture(ax::Texture2D* texture)
{
    _texture = texture;
    updateTextureCoords();
}

void Ss5PartNode::setTextureRect(const ax::Rect& rect)
{
    // Mirrors Sprite::setTextureRect(rect, false, rect.size) for the plain (non-rotated,
    // non-sliced) cells SS5 uses: the vertex rect is (0,0,w,h), the content size follows it (so
    // anchors work), and the UVs are the cell's fractions of the atlas in PIXELS.  The
    // content-scale multiplication is Sprite's own convention, kept because Player::setFrame
    // compensates for it (_isContentScaleFactorAuto) exactly as it did on 2.x.
    _rect = rect;
    setContentSize(rect.size);
    updateTextureCoords();
    updateVertexCoords();
}

void Ss5PartNode::setFlippedX(bool flipped)
{
    _flippedX = flipped;
    updateTextureCoords();
}

void Ss5PartNode::setFlippedY(bool flipped)
{
    _flippedY = flipped;
    updateTextureCoords();
}

void Ss5PartNode::updateVertexCoords()
{
    const float w = _rect.size.width;
    const float h = _rect.size.height;
    _quad.bl.position.set(0.0f, 0.0f, 0.0f);
    _quad.br.position.set(w, 0.0f, 0.0f);
    _quad.tl.position.set(0.0f, h, 0.0f);
    _quad.tr.position.set(w, h, 0.0f);
}

void Ss5PartNode::updateTextureCoords()
{
    if (_texture == nullptr)
        return;

    const auto rectInPixels = AX_RECT_POINTS_TO_PIXELS(_rect);
    const float atlasWidth  = (float)_texture->getWidth();
    const float atlasHeight = (float)_texture->getHeight();
    const float rw          = rectInPixels.size.width;
    const float rh          = rectInPixels.size.height;

    float left   = rectInPixels.origin.x / atlasWidth;
    float right  = (rectInPixels.origin.x + rw) / atlasWidth;
    float top    = rectInPixels.origin.y / atlasHeight;
    float bottom = (rectInPixels.origin.y + rh) / atlasHeight;

    if (_flippedX)
        std::swap(left, right);
    if (_flippedY)
        std::swap(top, bottom);

    _quad.bl.texCoord.u = left;
    _quad.bl.texCoord.v = bottom;
    _quad.br.texCoord.u = right;
    _quad.br.texCoord.v = bottom;
    _quad.tl.texCoord.u = left;
    _quad.tl.texCoord.v = top;
    _quad.tr.texCoord.u = right;
    _quad.tr.texCoord.v = top;
}

const ax::Mat4& Ss5PartNode::getNodeToParentTransform() const
{
    // LOCAL DELTA (carried from the 2.x port).  Player::setFrame() recomposes each part's
    // accumulated matrix into `_mat` and calls setAdditionalTransform(nullptr) to announce it,
    // which sets `_transformUpdated`, NOT `_transformDirty`; the base gates on `_transformDirty`.
    // A part whose own S/R/T did not change but whose PARENT's `_mat` did would otherwise return a
    // stale transform.  `_transformDirty` is mutable for exactly this.
    if (_transformUpdated)
        _transformDirty = true;

    if (_transformDirty)
    {
        ax::Node::getNodeToParentTransform();
        if (_parent != nullptr)
        {
            ax::Mat4 mat = _parent->_mat;
            mat          = mat * _transform;
            _transform   = mat;
        }
    }
    return _transform;
}

void Ss5PartNode::draw(const ax::SceneRenderState& state, const ax::Mat4& transform, uint32_t flags)
{
    // The SS5 part quad is submitted as a CustomCommand + per-part ProgramState.  The quad carries
    // the per-frame colours and any UV/vertex edits (content-scale, size, vertex transform), so it
    // uploads as-is.  Increment 3 replaces the program in `_programState` with the SS5
    // colour-blend shader and sets u_selector/u_alpha/u_hasPremultipliedAlpha here - the command
    // and buffers below do not change.
    if (_texture == nullptr || !_state.isVisibled)
    {
        return;
    }

    if (_programState == nullptr)
    {
        _programState = ss5::makePartProgramState();  // per-part: the MVP below differs per part
    }

    if (!_commandReady)
    {
        static const unsigned short kQuadIndices[6] = {0, 1, 2, 3, 2, 1};  // tl,bl,tr | br,tr,bl
        _command.createVertexBuffer(sizeof(ax::V3F_T2F_C4B), 4, ax::rhi::BufferUsage::DYNAMIC);
        _command.createIndexBuffer(ax::rhi::IndexFormat::U_SHORT, 6, ax::rhi::BufferUsage::STATIC);
        _command.updateIndexBuffer(kQuadIndices, sizeof(kQuadIndices));
        _commandReady = true;
    }

    _command.init(_globalZOrder);
    ss5::setCommandState(_command, _programState, _blendFunc);

    // The quad colors already carry the part's own opacity (and premultiplied texture handling) from
    // Player::setFrame. A slot fade lives on the non-part ancestors (UiScene -> ... -> Player): walk those
    // real opacities, skipping Ss5PartNode ancestors whose alpha is already folded into instance parts via
    // _InstanceAlpha. ONE-src premultiplied, MUL and SUB quads scale RGB+alpha; SRC_ALPHA MIX/ADD scale alpha.
    ax::V3F_T2F_C4B_Quad quad = _quad;
    float fade                = 1.0f;
    for (ax::Node* parent = getParent(); parent != nullptr; parent = parent->getParent())
        if (dynamic_cast<const Ss5PartNode*>(parent) == nullptr)
            fade *= static_cast<float>(parent->getOpacity()) / 255.0f;
    fade = std::max(0.0f, std::min(1.0f, fade));
    if (fade < 0.999f)
    {
        const bool scaleRgb   = _blendFunc.src == ax::rhi::BlendFactor::ONE ||
                                _blendFunc.src == ax::rhi::BlendFactor::DST_COLOR ||
                                _blendFunc.dst == ax::rhi::BlendFactor::ONE_MINUS_SRC_COLOR;
        auto scaleRgbAndAlpha = [fade](auto& c) {
            c.r = static_cast<uint8_t>((float)c.r * fade + 0.5f);
            c.g = static_cast<uint8_t>((float)c.g * fade + 0.5f);
            c.b = static_cast<uint8_t>((float)c.b * fade + 0.5f);
            c.a = static_cast<uint8_t>((float)c.a * fade + 0.5f);
        };
        auto scaleAlpha = [fade](auto& c) { c.a = static_cast<uint8_t>((float)c.a * fade + 0.5f); };
        if (scaleRgb)
        {
            scaleRgbAndAlpha(quad.tl.color);
            scaleRgbAndAlpha(quad.tr.color);
            scaleRgbAndAlpha(quad.bl.color);
            scaleRgbAndAlpha(quad.br.color);
        }
        else
        {
            scaleAlpha(quad.tl.color);
            scaleAlpha(quad.tr.color);
            scaleAlpha(quad.bl.color);
            scaleAlpha(quad.br.color);
        }
    }

    // The node transform must be pushed here.  A CustomCommand carries no model-view of its own
    // (only TrianglesCommand/MeshCommand assign `_mv`), and RenderCommand::init()'s transform
    // argument is used ONLY to compute 3D depth - so passing it silently drops it and every part
    // draws at a fixed place while the animation runs underneath.  This is the idiom Axmol's own
    // DrawNode::updateUniforms uses.
    const ax::Mat4 mvp = state.getViewProjectionMatrix() * transform;
    _programState->setUniform(_programState->getUniformLocation("u_MVPMatrix"), mvp.m, sizeof(mvp.m));

    _programState->setTexture(_texture->getRHITexture());
    _command.updateVertexBuffer(&quad, sizeof(quad));
    state.getRenderer()->addCommand(&_command);
}

};  // namespace ss
