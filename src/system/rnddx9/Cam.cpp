#include "rnddx9/Cam.h"
#include "math/Geo.h"
#include "math/Mtx.h"
#include "math/Utl.h"
#include "os/System.h"
#include "rnddx9/Rnd.h"
#include "rndobj/Cam.h"
#include "rndobj/HiResScreen.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/Stats_NG.h"
#include "rndobj/Tex.h"

DxCam::DxCam() {}

void DxCam::Select() {
    TheNgStats->mCams++;
    RndCam::Select();
    if (mTargetTex) {
        mTargetTex->MakeDrawTarget();
    } else {
        TheDxRnd.MakeDrawTarget();
    }
    Transform view;
    Hmx::Matrix4 proj;
    GetViewProjectXfms(view, proj);
    SetViewport();
    if (mTargetTex) {
        bool shadowmap = false;
        float z = 1;
        if (mTargetTex->GetType() == RndTex::kShadowMap) {
            shadowmap = true;
        } else {
            z = 0;
        }
        DWORD color = 0;
        DWORD flags = 0;
        bool check30 = mTargetTex->IsRenderTarget() && !(mTargetTex->GetType() & 0x20);
        if (check30) {
            flags |= 0x30;
        }
        if (!shadowmap) {
            flags |= 0xF;
        }
        if (mTargetTex->GetType() == RndTex::kDepthVolumeMap) {
            color |= 0xff000000;
        }

        TheDxRnd.Device()->Clear(0, nullptr, flags, color, z, 0);
    }
    if (GetGfxMode() == kNewGfx) {
        SetViewProj(view * proj);
        Transform inv = GetInvViewXfm();
        TheShaderMgr.SetVConstant(kVShader_ViewProj, mViewProj);
        TheShaderMgr.SetVConstant(kVShader_Camera, Hmx::Matrix4(inv));
        Hmx::Rect r = TheHiResScreen.ScreenRect();
        TheShaderMgr.SetVConstant(kVShader_ScreenOffset, Vector4(r.x, r.y, r.w, r.h));
        Hmx::Rect r2 = TheHiResScreen.ScreenRect();
        TheShaderMgr.SetPConstant(kPShader_ScreenOffset, Vector4(r2.x, r2.y, r2.w, r2.h));
    }
}

unsigned int DxCam::ProjectZ(float f) {
    float n = mNearPlane;
    float fvar1 =
        Interp(mZRange.x, mZRange.y, (mFarPlane / (mFarPlane - n)) * ((f - n) / f));
    if (TheDxRnd.InverseZ() != 0) {
        fvar1 = 1.0f - fvar1;
    }
    return fvar1 * 16777215.0f;
}
