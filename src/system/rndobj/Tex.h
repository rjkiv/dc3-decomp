#pragma once
#include "obj/Object.h"
#include "rndobj/Bitmap.h"
#include "utl/BinStream.h"
#include "utl/FilePath.h"
#include "utl/Loader.h"
#include "utl/MemMgr.h"

/**
 * @brief A texture.
 * Original _objects description:
 * "Tex objects represent bitmaps used by materials. These
 * can be created automatically with 'import tex' on the file menu."
 */
class RndTex : public Hmx::Object {
public:
    enum Type {
        kRegular = 0x0001,
        kRendered = 0x0002,
        kMovie = 0x0004,
        kBackBuffer = 0x0008,
        kFrontBuffer = 0x0010 | kBackBuffer,
        kRenderedNoZ = 0x0020 | kRendered,
        kShadowMap = 0x0040 | kRendered,
        kDepthVolumeMap = 0x0080 | kRenderedNoZ,
        kDensityMap = 0x0100 | kRenderedNoZ,
        kScratch = 0x0200,
        kDeviceTexture = 0x1000,
        kRegularLinear = 0x2000,
    };
    enum AlphaCompress {
        kNoAlpha = 0x0000,
        kLowQualityAlpha = 0x0001,
        kBetterQualityAlpha = 0x0002,
    };
    enum LockFlags {
        kNone = 0x0000,
        kReadPixels = 0x0001,
        kReadPalette = 0x0002,
        kWritePixels = 0x0004,
        kWritePalette = 0x0008,
    };
    enum MipMapKValue {
        kMipMapKDefault = 0xf8,
        kMipMapKPS3Linear = 0x029a,
    };

    virtual ~RndTex();
    OBJ_CLASSNAME(Tex)
    OBJ_SET_TYPE(Tex)
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, CopyType);
    virtual void Load(BinStream &);
    virtual void Print();
    virtual void PreLoad(BinStream &);
    virtual void PostLoad(BinStream &);
    virtual void SetMipMapK(float k) { mMipMapK = k; }
    virtual void LockBitmap(RndBitmap &bm, int flags);
    virtual void UnlockBitmap() {}
    virtual void MakeDrawTarget() {}
    virtual void FinishDrawTarget() {}
    virtual void Compress(AlphaCompress alphaCompress) {}
    virtual bool TexelsLock(void *&texels) { return false; }
    virtual void TexelsUnlock() {}
    virtual unsigned int TexelsPitch() const { return 0; }
    virtual void Select(int sampler) {}

    OBJ_MEM_OVERLOAD(0x1C)
    NEW_OBJ(RndTex)
    REGISTER_OBJ(RndTex)

    void SetOptimizeForPS3(bool b) { mOptimizeForPS3 = b; }
    /** Set this texture's bitmap using the supplied parameters.
     * @param [in] bm The bitmap to assign to this texture.
     * @param [in] path The path to the texture.
     * @param [in] bUseBMPFormat TODO
     */
    void SetBitmap(const RndBitmap &bm, const char *path, bool bUseBMPFormat, Type type);
    void SetBitmap(const FilePath &file);
    void SetBitmap(FileLoader *l);
    /** Set this texture's bitmap using the supplied parameters.
     * @param [in] w The texture's width.
     * @param [in] h The texture's height.
     * @param [in] bpp The texture's bpp.
     * @param [in] ty The texture's type.
     * @param [in] useMips If true, generate a mipmap with this texture's bitmap.
     * @param [in] path The path to the texture.
     */
    void SetBitmap(int w, int h, int bpp, Type ty, bool useMips, const char *path);

    float MipMapK() const { return mMipMapK; }
    const FilePath &File() const { return mFile; }
    Type GetType() const { return mType; }
    int Width() const { return mWidth; }
    int Height() const { return mHeight; }
    int Bpp() const { return mBpp; }
    int NumMips() const { return mNumMips; }
    int SizeKb() const { return ((mWidth * mHeight * mBpp) / 8 / 1024); }
    bool OptimizeForPS3() const { return mOptimizeForPS3; }
    bool IsRenderTarget() const { return mType & kRendered; }
    bool IsScreenTexture() const { return mType & (kBackBuffer | kFrontBuffer); }
    bool IsMovieTexture() const { return mType & kMovie; }
    bool IsRenderedZ() const { return !(mType & kRenderedNoZ); }
    bool PowerOf2();
    /** Saves the bitmap of this texture to a supplied filename. */
    void SaveBitmap(const char *path);
    // public: void SavePng(const char*);

    /** Validate the texture based on the supplied properties.
     * @param [in] width The texture's width.
     * @param [in] height The texture's height.
     * @param [in] bpp The texture's bpp.
     * @param [in] numMips The number of mips this texture has.
     * @param [in] ty The texture's type.
     * @param [in] file Param name is from RB2 DWARF, unknown what this is for.
     * @returns An error message if there were issues found.
     */
    static const char *
    CheckSize(int width, int height, int bpp, int numMips, Type ty, bool file);
    /** Get the appropriate texture bpp and order for this platform.
     * @param [in] path The path to the texture.
     * @param [out] bpp The bpp a texture on this platform should have.
     * @param [out] order The order a texture on this platform should have.
     * @param [in] hasAlpha If true, factor alpha into the resulting order.
     */
    static void PlatformBppOrder(const char *path, int &bpp, int &order, bool hasAlpha);

    bool IsBackBuffer() const { return mType & kBackBuffer; }

protected:
    RndTex();

    virtual void PresyncBitmap() {}
    virtual void SyncBitmap() {}

    /** Handler to set this texture's bitmap.
     * @param [in] arr The supplied DataArray.
     * Expected DataArray contents:
     *     Node 2: A string containing the path to the texture.
     * Example usage: {$this set_bitmap texture.tex}
     * OR
     * Expected DataArray contents:
     *     Node 2: The texture width.
     *     Node 3: The texture height.
     *     Node 4: The texture bpp.
     *     Node 5: The texture type.
     *     Node 6: Whether or not to set a mipmap.
     * Example usage: {$this set_bitmap 512 512 24 kRendered TRUE}
     */
    DataNode OnSetBitmap(const DataArray *arr);

    /** Handler to set this texture's type to rendered.
     * Example usage: {$this set_rendered}
     */
    DataNode OnSetRendered(const DataArray *);
    DataNode OnSetSize(int width, int height);

    Hmx::CRC mBitmapName; // 0x2c
    /** The bitmap associated with this texture. */
    RndBitmap mBitmap; // 0x30
    float mMipMapK; // 0x50
    /** The texture's type. */
    Type mType; // 0x54
    /** The texture's width, in pixels. */
    int mWidth; // 0x58
    /** The texture's height, in pixels. */
    int mHeight; // 0x5c
    /** The texture's bits per pixel. */
    int mBpp; // 0x60
    /** The texture's file. */
    FilePath mFile; // 0x64
    /** The number of mips in this texture's mipmap. */
    int mNumMips; // 0x6c
    /** Unused. Presumably, whether to use specialized computations for the PS3. */
    bool mOptimizeForPS3; // 0x70
    FileLoader *mLoader; // 0x74
};

TextStream &operator<<(TextStream &, RndTex::Type);
