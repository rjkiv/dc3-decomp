#pragma once
#include "obj/Object.h"
#include "rnddx9/Object.h"
#include "rndobj/Tex.h"
#include "xdk/D3D9.h"
#include "xdk/d3d9i/d3d9.h"
#include "xdk/d3d9i/d3d9types.h"

class DxTex : public RndTex, public DxObject {
public:
    struct LockInfo {
        D3DLOCKED_RECT mRect; // 0x0
        D3DSurface *mSurface; // 0x8
        int mFlags; // 0xc

        LockInfo() : mRect(), mSurface(nullptr), mFlags(0) {}
        void Clear() {
            memset(&mRect, 0, sizeof(D3DLOCKED_RECT));
            mSurface = nullptr;
            mFlags = 0;
        }
    };

    virtual ~DxTex();
    OBJ_CLASSNAME(Tex)
    OBJ_SET_TYPE(Tex)
    virtual void LockBitmap(RndBitmap &, int);
    virtual void UnlockBitmap();
    virtual void MakeDrawTarget();
    virtual void FinishDrawTarget();
    virtual void Compress(AlphaCompress);
    virtual bool TexelsLock(void *&);
    virtual unsigned int TexelsPitch() const;
    virtual void Select(int);
    virtual void PreDeviceReset();
    virtual void PostDeviceReset();

    static void Init();
    NEW_OBJ(DxTex)
    REGISTER_OBJ(DxTex)
    static void SetEDRamChecksEnabled(bool enabled) { sEDRamChecksEnabled = enabled; }

    void *StartCompress(AlphaCompress);
    void DoCompress(void *);
    void FinishCompress(void *);
    void SetDeviceTex(D3DTexture *);
    D3DSurface *GetRT();
    D3DSurface *GetDepthRT();
    D3DSurface *GetMovieSurface();
    void SwapMovieSurface();
    D3DTexture *Tex() const { return mTexture; }

private:
    static bool sEDRamChecksEnabled;

    void ResetSurfaces();
    void ResolveMipChain();
    D3DSurface *GetSurfaceLevel(int);

protected:
    DxTex();

    virtual void PresyncBitmap() { ResetSurfaces(); }
    virtual void SyncBitmap();

private:
    D3DFORMAT mFormat; // 0x7c
    D3DTexture *mTexture; // 0x80
    int mMaxMipLevel; // 0x84
    D3DSurface *mRenderTarget; // 0x88
    D3DSurface *mDepthSurface; // 0x8c
    int mCurrentMovie; // 0x90
    D3DTexture *mMovieTexture[2]; // 0x94
    LockInfo mLockInfo; // 0x9c
    bool mOverlapsFrameBufferEDRAM; // 0xac
};
