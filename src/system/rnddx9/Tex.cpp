#include "rnddx9/Tex.h"
#include "Rnd.h"
#include "Tex.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "obj/Data.h"
#include "obj/DataFunc.h"
#include "obj/Dir.h"
#include "os/Debug.h"
#include "rnddx9/Rnd.h"
#include "rnddx9/TexMgr.h"
#include "rndobj/Mat.h"
#include "rndobj/Mat_NG.h"
#include "rndobj/Rnd.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/ShaderOptions.h"
#include "rndobj/Tex.h"
#include "utl/MemMgr.h"
#include "xdk/D3D9.h"
#include "xdk/D3DX9.h"
#include "xdk/d3d9i/d3d9.h"
#include "xdk/d3d9i/d3d9types.h"
#include "xdk/d3dx9/d3dx9tex.h"
#include "xdk/xgraphics/xgraphics.h"

std::vector<DxTex *> gAllTextures;

DxTex::DxTex()
    : mFormat((D3DFORMAT)-1), mTexture(0), mMaxMipLevel(0), mRenderTarget(0),
      mDepthSurface(0), mCurrentMovie(0), mOverlapsFrameBufferEDRAM(0) {
    gAllTextures.push_back(this);
    for (int i = 0; i < 2; i++) {
        mMovieTexture[i] = 0;
    }
}

DxTex::~DxTex() {
    ResetSurfaces();
    auto it = std::find(gAllTextures.begin(), gAllTextures.end(), this);
    MILO_ASSERT(it != gAllTextures.end(), 0x2D7);
    gAllTextures.erase(it);
}

void DxTex::UnlockBitmap() {
    if (mTexture) {
        if (mLockInfo.mSurface) {
            mLockInfo.mSurface->UnlockRect();
            if (mLockInfo.mSurface) {
                mLockInfo.mSurface->Release();
                mLockInfo.mSurface = nullptr;
            }
            if ((mLockInfo.mFlags & 4) > 0) {
                HRESULT hr = D3DXFilterTexture(mTexture, nullptr, -1, -1);
                DX_ASSERT(hr, 0x618);
            }
        }
        mLockInfo.Clear();
    }
}

void DxTex::MakeDrawTarget() {
    MILO_ASSERT(mType & kRendered, 0xF0);
    if (mTexture) {
        TheDxRnd.Resume();
        TheDxRnd.Device()->SetPredication(3);
        TheDxRnd.Device()->SetRenderTarget(0, mRenderTarget);
        if (mType != kDepthVolumeMap) {
            TheDxRnd.Device()->SetDepthStencilSurface(mDepthSurface);
        } else {
            TheDxRnd.Device()->SetDepthStencilSurface(nullptr);
        }
        TheDxRnd.SetInverseZ(mType != kShadowMap);
        NgMat::SetCurrent(nullptr);
    }
}

void DxTex::FinishDrawTarget() {
    MILO_ASSERT(mType & kRendered, 0x122);
    ResolveMipChain();
    TheDxRnd.Device()->SetPredication(0);
    TheDxRnd.SetInverseZ(true);
}

void DxTex::Compress(AlphaCompress a) {
    void *v = StartCompress(a);
    DoCompress(v);
    FinishCompress(v);
}

bool DxTex::TexelsLock(void *&v) {
    if (mTexture) {
        UINT baseData;
        XGGetTextureLayout(
            mTexture,
            &baseData,
            nullptr,
            nullptr,
            nullptr,
            0,
            nullptr,
            nullptr,
            nullptr,
            nullptr,
            0
        );
        v = (void *)baseData;
        return true;
    } else {
        v = nullptr;
        return false;
    }
}

unsigned int DxTex::TexelsPitch() const {
    D3DLOCKED_RECT rect;
    mTexture->LockRect(0, &rect, nullptr, 0);
    mTexture->UnlockRect(0);
    return rect.Pitch;
}

void DxTex::Select(int stage) {
    D3DTexture *tex = mTexture;
    if (!tex) {
        tex = static_cast<DxTex *>(TheRnd.GetNullTexture())->mTexture;
    }
    if (mType & kBackBuffer) {
        if (mType == kFrontBuffer) {
            tex = TheDxRnd.FrontBuffer();
        } else {
            TheDxRnd.Device()->Resolve(
                0, nullptr, mTexture, nullptr, 0, 0, nullptr, 1, 0, nullptr
            );
        }
    }
    TheDxRnd.Device()->SetTexture(stage, tex);
}

void DxTex::PreDeviceReset() {
    if (IsBackBuffer() || IsRenderTarget()) {
        ResetSurfaces();
    }
}

void DxTex::PostDeviceReset() {
    if (IsBackBuffer()) {
        SetBitmap(TheRnd.Width(), TheRnd.Height(), TheRnd.Bpp(), mType, false, nullptr);
    }
    if (IsRenderTarget()) {
        SyncBitmap();
    }
}

void DxTex::SetDeviceTex(D3DTexture *tex) {
    mTexture = tex;
    mType = kDeviceTexture;
    if (tex) {
        D3DSURFACE_DESC desc;
        tex->GetLevelDesc(0, &desc);
        mNumMips = 0;
        mFormat = desc.Format;
        mWidth = desc.Width;
        mHeight = desc.Height;
        mBpp = D3DFORMAT_BitsPerPixel(desc.Format);
    }
}

D3DSurface *DxTex::GetRT() {
    if (!IsRenderTarget()) {
        return nullptr;
    } else {
        mRenderTarget->AddRef();
        return mRenderTarget;
    }
}

D3DSurface *DxTex::GetDepthRT() { return mDepthSurface; }

D3DSurface *DxTex::GetSurfaceLevel(int level) {
    D3DSurface *ret;
    HRESULT hr = mTexture->GetSurfaceLevel(level, &ret);
    DX_ASSERT(hr, 0xE6);
    return ret;
}

D3DSurface *DxTex::GetMovieSurface() {
    if (!(mType & kMovie)) {
        return nullptr;
    } else {
        mTexture = mMovieTexture[mCurrentMovie];
        return GetSurfaceLevel(0);
    }
}

void DxTex::SwapMovieSurface() {
    MILO_ASSERT((mType & kMovie) > 0, 0x2F5);
    mCurrentMovie = (mCurrentMovie + 1) % 2;
    mTexture = mMovieTexture[mCurrentMovie];
}

void DxTex::ResetSurfaces() {
    for (int i = 0; i < 2; i++) {
        if (mTexture == mMovieTexture[i]) {
            mTexture = nullptr;
        }
        DX_RELEASE(mMovieTexture[i]);
    }
    if ((IsRenderTarget() && mNumMips != 0) || (IsMovieTexture() && mType & 0x20)
        || (mType & kScratch || mType & kRegularLinear)) {
        DX_DELETE(mTexture);
    }
    if (mType & (kDeviceTexture | kScratch | kMovie)) {
        mTexture = nullptr;
    }
    if (!TheDxTexMgr.ReleaseRes(mBitmapName)) {
        DX_RELEASE(mTexture);
    } else {
        mTexture = nullptr;
    }
    DX_RELEASE(mRenderTarget);
    DX_RELEASE(mDepthSurface);
}

struct MipCompress { /* Size=0x58 */
    /* 0x0000 */ D3DSurface *srcSurface;
    /* 0x0004 */ D3DLOCKED_RECT srcRect;
    /* 0x000c */ D3DSURFACE_DESC srcDesc;
    /* 0x002c */ D3DSurface *dstSurface;
    /* 0x0030 */ D3DLOCKED_RECT dstRect;
    /* 0x0038 */ D3DSURFACE_DESC dstDesc;
};

class CompressDesc { /* Size=0x594 */
public:
    /* 0x0000 */ D3DTexture *dstTexture;
    /* 0x0004 */ RndTex::AlphaCompress alphaCompress;
    /* 0x0008 */ int mipLevel;
    /* 0x000c */ D3DFORMAT dstFormat;
    /* 0x0010 */ char *midBits;
    /* 0x0014 */ MipCompress mips[16];
};

void *DxTex::StartCompress(AlphaCompress ac) {
    MILO_ASSERT(mTexture, 0x15A);
    for (int i = 0; i < 16; i++) {
        TheShaderMgr.SetPConstant((PShaderConstant)i, (RndTex *)nullptr);
    }
    CompressDesc *desc;
    {
        MemDoTempAllocations tmp;
        // no operator new overload
        desc = (CompressDesc *)MemAlloc(
            sizeof(CompressDesc), __FILE__, 0x14B, "CompressDesc"
        );
    }
    desc->alphaCompress = ac;
    desc->dstFormat = ac == kBetterQualityAlpha ? D3DFMT_LIN_DXT5 : D3DFMT_LIN_DXT1;
    desc->mipLevel = 0;
    int numLevels = mTexture->GetLevelCount();
    HRESULT hr = TheDxRnd.Device()->CreateTexture(
        mWidth, mHeight, numLevels, 0, desc->dstFormat, 0, &desc->dstTexture, nullptr
    );
    DX_ASSERT(hr, 0x16C);
    MILO_ASSERT(numLevels < 16, 0x16F);
    for (int i = 0; i < numLevels; i++) {
        auto &mip = desc->mips[i];
        HRESULT hr = mTexture->GetSurfaceLevel(i, &mip.srcSurface);
        DX_ASSERT(hr, 0x174);
        mip.srcSurface->LockRect(&mip.srcRect, nullptr, 0x10);
        mip.srcSurface->GetDesc(&mip.srcDesc);
        hr = desc->dstTexture->GetSurfaceLevel(i, &mip.dstSurface);
        DX_ASSERT(hr, 0x179);
        mip.dstSurface->LockRect(&mip.dstRect, nullptr, 0);
        mip.dstSurface->GetDesc(&mip.dstDesc);
    }
    {
        MemDoTempAllocations tmp;
        int w = desc->mips[0].srcDesc.Width * 4;
        int h = desc->mips[0].srcDesc.Height;
        desc->midBits = (char *)MemAlloc(h * w, __FILE__, 0x183, "compress");
    }
    return desc;
}

void DxTex::DoCompress(void *p) {
    CompressDesc *desc = (CompressDesc *)p;
    int numLevels = mTexture->GetLevelCount();
    for (int i = 0; i < numLevels; i++) {
        auto &mip = desc->mips[i];
        int rowPitch = mip.srcDesc.Width * 4;
        XGUntileTextureLevel(
            mip.srcDesc.Width,
            mip.srcDesc.Height,
            desc->mipLevel,
            mFormat & 0x3F,
            1,
            desc->midBits,
            rowPitch,
            nullptr,
            mip.srcRect.pBits,
            nullptr
        );
        if (desc->alphaCompress == kNoAlpha) {
            unsigned int *bits = (unsigned int *)desc->midBits;
            unsigned int *bitsEnd = bits + mip.srcDesc.Width * mip.srcDesc.Height;
            for (; bits < bitsEnd; bits++) {
                *bits |= 0xFF000000;
            }
        }
        XGCompressSurface(
            mip.dstRect.pBits,
            mip.dstRect.Pitch,
            mip.dstDesc.Width,
            mip.dstDesc.Height,
            desc->dstFormat,
            nullptr,
            desc->midBits,
            rowPitch,
            D3DFMT_LIN_A8R8G8B8,
            nullptr,
            0,
            0.5f
        );
    }
}

void DxTex::FinishCompress(void *handle) {
    CompressDesc *desc = (CompressDesc *)handle;
    MemFree(desc->midBits);
    int numLevels = mTexture->GetLevelCount();
    for (int i = 0; i < numLevels; i++) {
        auto &mip = desc->mips[i];
        mip.srcSurface->UnlockRect();
        mip.dstSurface->UnlockRect();
        if (mip.dstSurface) {
            mip.dstSurface->Release();
            mip.dstSurface = nullptr;
        }
        if (mip.srcSurface) {
            mip.srcSurface->Release();
            mip.srcSurface = nullptr;
        }
    }
    if (mTexture) {
        mTexture->Release();
        mTexture = nullptr;
    }
    mFormat = desc->dstFormat;
    mTexture = desc->dstTexture;
    if (mRenderTarget) {
        mRenderTarget->Release();
        mRenderTarget = nullptr;
    }
    if (mDepthSurface) {
        mDepthSurface->Release();
        mDepthSurface = nullptr;
    }
    mType = kRegular;
    mBpp = desc->alphaCompress == kBetterQualityAlpha ? 8 : 4;
    MemFree(desc, __FILE__, 0x14B, "CompressDesc");
}

void DxTex::ResolveMipChain() {
    if (mType != kShadowMap) {
        TheDxRnd.Device()->Resolve(
            0, nullptr, mTexture, nullptr, 0, 0, nullptr, 1, 0, nullptr
        );
        TheDxRnd.Device()->SetRenderTarget(0, mRenderTarget);
        TheDxRnd.Device()->SetDepthStencilSurface(nullptr);
    } else {
        TheDxRnd.Device()->Resolve(
            4, nullptr, mTexture, nullptr, 0, 0, nullptr, 1, 0, nullptr
        );
        MILO_ASSERT(!mRenderTarget, 0x237);
        TheDxRnd.Device()->SetRenderTarget(0, nullptr);
        TheDxRnd.Device()->SetDepthStencilSurface(mDepthSurface);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MINFILTER, 1);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MAGFILTER, 1);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MIPFILTER, 1);
    }
    if (mNumMips != 0) {
        UINT levelCount = mTexture->GetLevelCount();
        for (UINT i = 1; i < levelCount; i++) {
            TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MINMIPLEVEL, i - 1);
            TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, i - 1);
            D3DSURFACE_DESC desc;
            mTexture->GetLevelDesc(i, &desc);
            D3DRECT dRect;
            dRect.x1 = dRect.y1 = 0;
            dRect.x2 = desc.Width;
            dRect.y2 = desc.Height;
            RndMat *workMat = TheShaderMgr.GetWork();
            workMat->SetDiffuseTex(this);
            workMat->SetTexWrap(BaseMaterial::kClamp);
            workMat->SetBlend(RndMat::kBlendSrc);
            if (mType == kShadowMap) {
                workMat->SetZMode(BaseMaterial::kForce);
            } else {
                workMat->SetZMode(BaseMaterial::kDisable);
            }
            Hmx::Rect rect(0, 0, desc.Width, desc.Height);
            if (mType != kShadowMap) {
                Hmx::Color color;
                TheDxRnd.DrawRect(
                    rect, workMat, kDownsampleShader, color, nullptr, nullptr
                );
                TheDxRnd.Device()->Resolve(
                    0, &dRect, mTexture, nullptr, i, 0, nullptr, 1, 0, nullptr
                );
            } else {
                Hmx::Color color;
                TheDxRnd.DrawRect(
                    rect, workMat, kDownsampleDepthShader, color, nullptr, nullptr
                );
                TheDxRnd.Device()->Resolve(
                    4, &dRect, mTexture, nullptr, i, 0, nullptr, 1, 0, nullptr
                );
            }
        }
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MINMIPLEVEL, 13);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MAXMIPLEVEL, 0);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MINFILTER, 1);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MAGFILTER, 1);
        TheDxRnd.Device()->SetSamplerState(0, D3DSAMP_MIPFILTER, 1);
    }
}

DataNode DebugPrintAllTextures(DataArray *) {
    static int gTexDumpCalls = 0;
    MILO_LOG("tex_dump_%d: %s\n", gTexDumpCalls);
    MILO_LOG("ObjName, dir, mTexture, size, width, height, bpp, mips, type, file\n");
    int numTextures = 0;
    FOREACH (it, gAllTextures) {
        DxTex *cur = *it;
        const char *name = cur->Name();
        if (name && *name) {
            const char *dirName = cur->Dir() ? cur->Dir()->Name() : "";
            MILO_LOG(
                "%s, %s, %x, %d, %d, %d, %d, %d, %d, %s\n",
                name,
                dirName,
                cur->Tex(),
                cur->SizeKb() * 1024, // size in bytes
                cur->Width(),
                cur->Height(),
                cur->Bpp(),
                cur->NumMips(),
                cur->GetType(),
                cur->File().c_str()
            );
            numTextures++;
        }
    }
    gTexDumpCalls++;
    return numTextures;
}

void DxTex::Init() { DataRegisterFunc("dump_tex", DebugPrintAllTextures); }
