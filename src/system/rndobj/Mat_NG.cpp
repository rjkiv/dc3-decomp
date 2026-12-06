#include "rndobj/Mat_NG.h"
#include "BaseMaterial.h"
#include "ShaderMgr.h"
#include "math/Color.h"
#include "math/Mtx.h"
#include "math/Rot.h"
#include "math/Trig.h"
#include "math/Utl.h"
#include "os/Debug.h"
#include "rndobj/Cam.h"
#include "rndobj/HiResScreen.h"
#include "rndobj/RenderState.h"
#include "rndobj/BaseMaterial.h"
#include "rndobj/Env.h"
#include "rndobj/Rnd.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/Utl.h"

NgMat *NgMat::sCurrent;

RndRenderState::ClampMode sTexWrapClampModes[6] = {
    RndRenderState::kClamp,  RndRenderState::kWrap,   RndRenderState::kBorder,
    RndRenderState::kBorder, RndRenderState::kMirror, RndRenderState::kWrap
};

void MakeTex3(const Transform &xfm, bool b2, Hmx::Matrix4 &mtx) {
    mtx.m[0].Set(xfm.m.x.x, -xfm.m.x.y, 0, 0);
    mtx.m[1].Set(-xfm.m.y.x, xfm.m.y.y, 0, 0);
    mtx.m[2].Set(0, 0, 1, 0);
    if (b2) {
        float vx = -xfm.v.x - 0.5f;
        float vy = xfm.v.y - 0.5f;
        mtx.m[3].z = 0;
        mtx.m[3].w = 1;
        mtx.m[3].y = mtx.m[0].y * vx + mtx.m[1].y * vy + 0.5f;
        mtx.m[3].x = mtx.m[1].x * vy + mtx.m[0].x * vx + 0.5f;
    } else {
        mtx.m[3].Set(xfm.v.x, xfm.v.y, 0, 1);
    }
}

NgMat::NgMat() {}

NgMat::~NgMat() {
    if (sCurrent == this)
        sCurrent = nullptr;
}

bool NgMat::AllowFog() const {
    return mBlend != kBlendDest && mBlend != kBlendAdd && mBlend != kBlendSubtract
        && mBlend != kBlendSrcAlphaAdd;
}

bool NgMat::AllowHDR() const {
    return (mBlend != kBlendSrcAlpha && mBlend != kBlendSrcAlphaAdd
            && mBlend != kPreMultAlpha)
        && !mAlphaCut && !mAlphaWrite;
}

void NgMat::SetupShader(bool b1, bool b2) {
    if (b2) {
        SetupAmbient();
    }
    if (this != sCurrent || mDirty) {
        if (mDirty & 2) {
            RefreshState();
        }
        SetBasicState();
        if (b2) {
            SetRegularShaderConst(b1);
        }
        mDirty = 0;
        sCurrent = this;
    }
}

void NgMat::SetBasicState() {
    RndRenderState::CullMode cm;
    switch (mCull) {
    case kCullNone:
        cm = RndRenderState::kNone;
        break;
    case kCullCW:
        cm = RndRenderState::kCW;
        break;
    case kCullCCW:
        cm = RndRenderState::kCCW;
        break;
    default:
        cm = RndRenderState::kCW;
        break;
    }
    TheRenderState.SetCullMode(cm);
    TheRenderState.SetBlendEnable(mBlendEnable);
    TheRenderState.SetBlendOp(mBlendOp);
    TheRenderState.SetBlend(mBlendA, mBlendB, mBlendA, mBlendB);
    TheRenderState.SetAlphaTestEnable(mAlphaCut);
    if (mAlphaCut) {
        TheRenderState.SetAlphaFunc(RndRenderState::kGreater, mAlphaThresh);
    }
    TheRenderState.SetDepthTestEnable(mDepthTestEnable);
    TheRenderState.SetDepthWriteEnable(mDepthWriteEnable);
    TheRenderState.SetDepthFunc(mDepthFunc);
    if (mStencilMode == kIgnore) {
        TheRenderState.SetStencilTestEnable(false);
    } else {
        TheRenderState.SetStencilTestEnable(true);
        TheRenderState.SetStencilFunc(mStencilFunc, 0);
        TheRenderState.SetStencilOp(
            RndRenderState::kKeep, RndRenderState::kKeep, mStencilPass
        );
    }
    RndRenderState::ClampMode cur = sTexWrapClampModes[mTexWrap];
    if (mDiffuseTex) {
        TheRenderState.SetTextureClamp(0, cur);
    }
    if (mDiffuseTex2) {
        TheRenderState.SetTextureClamp(6, cur);
    }
    if (mNormalMap) {
        TheRenderState.SetTextureClamp(1, cur);
    }
    if (mSpecularMap) {
        TheRenderState.SetTextureClamp(2, cur);
    }
    if (mEmissiveMap) {
        TheRenderState.SetTextureClamp(3, cur);
    }
    if (cur == 6) {
        bool white = mTexWrap == kBorderWhite;
        TheRenderState.SetBorderColor(0, white);
        TheRenderState.SetBorderColor(6, white);
        TheRenderState.SetBorderColor(1, white);
        TheRenderState.SetBorderColor(2, white);
        TheRenderState.SetBorderColor(3, white);
    }
}

void NgMat::SetupAmbient() {
    Hmx::Color color;
    if (mUseEnviron) {
        color = RndEnviron::Current()->AmbientColor();
    } else {
        color.Set(1, 1, 1, 1);
    }
    TheShaderMgr.SetVConstant(kVShader_AmbientCol, color);
    TheShaderMgr.SetPConstant(kPShader_AmbientCol, color);
}

void NgMat::SetRegularShaderConst(bool b1) {
    if (mEmissiveMap || mIntensify || AllowHDR()) {
        TheShaderMgr.SetPConstant(
            kPShader_Multipliers,
            Vector4(mEmissiveMultiplier, (float)(mIntensify + 1), mBloomMultiplier, 0)
        );
    }
    if (mNormalMap) {
        TheShaderMgr.SetPConstant(kPShader_NormalMap, mNormalMap);
        TheShaderMgr.SetPConstant(kPShader_DeNormal, 1 - mDeNormal);
        TheRenderState.SetTextureFilter(
            kPShader_NormalMap, RndRenderState::kLinear, false
        );
    }
    if (mNormDetail) {
        TheShaderMgr.SetPConstant(kPShader_NormDetail, mNormDetail);
        TheRenderState.SetTextureFilter(
            kPShader_NormDetail, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_NormDetail, RndRenderState::kWrap);
        TheShaderMgr.SetPConstant(
            kPShader_Normal2Parm, Vector4(mNormDetailStrength, mNormDetailTile, 1, 1)
        );
    }
    if (mEmissiveMap) {
        TheShaderMgr.SetPConstant(kPShader_GlowMap, mEmissiveMap);
    }
    Hmx::Color color = mColor;
    if (mBlend == kPreMultAlpha) {
        PreMultiplyAlpha(color);
    }
    TheShaderMgr.SetVConstant(kVShader_DiffuseCol, color);
    TheShaderMgr.SetPConstant(kPShader_DiffuseCol, color);
    TheShaderMgr.SetPConstant(kPShader_DiffuseMap, mDiffuseTex);
    TheShaderMgr.SetPConstant(kPShader_DiffuseMap2, mDiffuseTex2);
    TheRenderState.SetTextureFilter(
        kPShader_DiffuseMap, RndRenderState::kLinear, mPerfSettings.GetPS3ForceTrilinear()
    );
    TheRenderState.SetTextureFilter(
        kPShader_DiffuseMap2,
        RndRenderState::kLinear,
        mPerfSettings.GetPS3ForceTrilinear()
    );
    TheShaderMgr.SetPConstant(kPShader_TexelOffset, mTexelOffsets);

    Hmx::Color specularColor = mSpecular;
    Hmx::Color specularColor2 = mSpecularSecondary;
    MaxEq(specularColor.alpha, 0.5f);
    MaxEq(specularColor2.alpha, 0.5f);

    if (!b1 && mPerPixelLit && mSpecularMap) {
        Multiply(specularColor, 0.4f, specularColor);
        Multiply(specularColor2, 0.4f, specularColor2);
    }

    TheShaderMgr.SetVConstant(kVShader_SpecularCol, specularColor);
    TheShaderMgr.SetPConstant(kPShader_SpecularCol, specularColor);
    if (mSpecularMap) {
        TheShaderMgr.SetPConstant(kPShader_SpecularMap, mSpecularMap);
        TheRenderState.SetTextureFilter(
            kPShader_SpecularMap, RndRenderState::kLinear, false
        );
    }
    Hmx::Color rimColor = mRimColor;
    MaxEq(rimColor.alpha, 0.5f);
    TheShaderMgr.SetVConstant(kVShader_RimCol, rimColor);
    TheShaderMgr.SetPConstant(kPShader_RimCol, rimColor);
    if (mRimMap) {
        TheShaderMgr.SetPConstant(kPShader_RimMap, mRimMap);
        TheRenderState.SetTextureFilter(kPShader_RimMap, RndRenderState::kLinear, false);
    }
    if (mFlags != kColorModNone) {
        // regswap here
        for (int i = 0; i < kColorModNum; i++) {
            TheShaderMgr.SetPConstant(
                (PShaderConstant)(kPShader_ColorMod + i), mColorMod[i]
            );
        }
    }
    if (mEnvironMap) {
        TheShaderMgr.SetPConstant(kPShader_EnvironMap, mEnvironMap);
        TheRenderState.SetTextureFilter(
            kPShader_EnvironMap, RndRenderState::kLinear, false
        );
    }
    if (mShaderVariation != kShaderVariation_None) {
        TheShaderMgr.SetVConstant(kVShader_SpecularColor2, specularColor2);
        TheShaderMgr.SetPConstant(kPShader_SpecularColor2, specularColor2);
        float y = 1 / (mWorldProjectionEndBlend - mWorldProjectionStartBlend);
        TheShaderMgr.SetPConstant(
            kPShader_WorldProjection,
            Vector4(mWorldProjectionTile, y, -(mWorldProjectionStartBlend * y), 0)
        );
    }
    TheShaderMgr.SetVConstant(kVShader_TexCoord, mCachedXfm);
    if (mAnisotropy > 0) {
        TheShaderMgr.SetPConstant(kPShader_Anisotropy, Vector4(mAnisotropy, 0, 0, 1));
    }
    if (GetRefractEnabled(false)) {
        RndTex *refractMap = GetRefractNormalMap();
        RndTex *frameTex = TheRnd.GetCurrentFrameTex(TheHiResScreen.Active());
        if (refractMap && frameTex) {
            TheShaderMgr.SetPConstant(kPShader_RefractionMap, refractMap);
            TheRenderState.SetTextureFilter(
                kPShader_RefractionMap, RndRenderState::kLinear, false
            );
            TheRenderState.SetTextureClamp(
                kPShader_RefractionMap, sTexWrapClampModes[mTexWrap]
            );
            TheShaderMgr.SetPConstant(kPShader_FocalBlurHiRes, frameTex);
            TheRenderState.SetTextureFilter(
                kPShader_FocalBlurHiRes, RndRenderState::kLinear, false
            );
            TheRenderState.SetTextureClamp(
                kPShader_FocalBlurHiRes, RndRenderState::kClamp
            );
            TheShaderMgr.SetPConstant(kPShader_RefractParams, GetRefractStrength());
        }
    }
}

void NgMat::RefreshState() {
    if (mDiffuseTex && mDiffuseTex->Width() && mDiffuseTex->Height()) {
        mTexelOffsets.Set(
            0.5f / mDiffuseTex->Width(),
            0.5f / mDiffuseTex->Height(),
            -0.5f / mDiffuseTex->Width(),
            -0.5f / mDiffuseTex->Height()
        );
    } else {
        mTexelOffsets.Set(0, 0, 0, 0);
    }
    switch (mBlend) {
    case kBlendDest:
        mBlendA = RndRenderState::kZero;
        mBlendOp = RndRenderState::kAdd;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kBlendSrc:
        mBlendA = RndRenderState::kOne;
        mBlendB = RndRenderState::kZero;
        mBlendOp = RndRenderState::kAdd;
        mBlendEnable = false;
        break;
    case kBlendAdd:
        mBlendOp = RndRenderState::kAdd;
        mBlendA = RndRenderState::kOne;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kBlendSrcAlpha:
        mBlendOp = RndRenderState::kAdd;
        mBlendA = RndRenderState::kSrcAlpha;
        mBlendB = RndRenderState::kInvSrcAlpha;
        mBlendEnable = true;
        break;
    case kBlendSrcAlphaAdd:
        mBlendOp = RndRenderState::kAdd;
        mBlendA = RndRenderState::kSrcAlpha;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kBlendSubtract:
        mBlendOp = RndRenderState::kReverseSub;
        mBlendA = RndRenderState::kOne;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kBlendMultiply:
        mBlendA = RndRenderState::kZero;
        mBlendB = RndRenderState::kSrcColor;
        mBlendOp = RndRenderState::kAdd;
        mBlendEnable = true;
        break;
    case kPreMultAlpha:
        mBlendA = RndRenderState::kOne;
        mBlendOp = RndRenderState::kAdd;
        mBlendB = RndRenderState::kInvSrcAlpha;
        mBlendEnable = true;
        break;
    case kScreen:
        mBlendOp = RndRenderState::kAdd;
        mBlendA = RndRenderState::kInvDestColor;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kLighten:
        mBlendOp = RndRenderState::kMax;
        mBlendA = RndRenderState::kOne;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    case kDarken:
        mBlendOp = RndRenderState::kMin;
        mBlendA = RndRenderState::kOne;
        mBlendB = RndRenderState::kOne;
        mBlendEnable = true;
        break;
    default:
        break;
    }
    switch (mZMode) {
    case kDisable:
        mDepthTestEnable = false;
        mDepthFunc = RndRenderState::kLess;
        mDepthWriteEnable = false;
        break;
    case kNormal:
        mDepthTestEnable = true;
        mDepthWriteEnable = true;
        mDepthFunc = RndRenderState::kLess;
        break;
    case kTransparent:
        mDepthTestEnable = true;
        mDepthFunc = RndRenderState::kLessEq;
        mDepthWriteEnable = false;
        break;
    case kForce:
        mDepthTestEnable = true;
        mDepthWriteEnable = true;
        mDepthFunc = RndRenderState::kAlways;
        break;
    case kDecal:
        mDepthTestEnable = true;
        mDepthWriteEnable = true;
        mDepthFunc = RndRenderState::kLessEq;
        break;
    default:
        break;
    }
    if (mStencilMode == kWrite) {
        mStencilFunc = RndRenderState::kAlways;
        mStencilPass = RndRenderState::kIncSat;
    } else {
        mStencilFunc = RndRenderState::kNotEqual;
        mStencilPass = RndRenderState::kKeep;
    }
    static Transform sStateXfm(Hmx::Matrix3(1, 0, 0, 0, 0, 1, 0, 1, 0), Vector3(0, 0, 0));
    mCachedXfmNorm.Identity();
    Transform tf160;
    switch (mTexGen) {
    case kNone:
        mCachedXfm.Identity();
        break;
    case kXfm:
    case kXfmOrigin: {
        MakeTex3(mTexXfm, mTexGen == kXfm, mCachedXfm);
        tf160.v.Zero();
        Normalize(mTexXfm.m, tf160.m);
        MakeTex3(tf160, mTexGen == kXfm, mCachedXfmNorm);
        break;
    }
    case kSphere:
    case kEnviron: {
        Transpose(mTexXfm.m, tf160.m);
        Multiply(RndCam::Current()->WorldXfm().m, tf160.m, tf160.m);
        if (mTexGen == kSphere) {
            Vector3 v1a0;
            MakeEuler(tf160.m, v1a0);
            v1a0.x = LimitAng(v1a0.x) / 2;
            v1a0.z = LimitAng(v1a0.z) / 2;
            MakeRotMatrix(v1a0, tf160.m, true);
        }
        Hmx::Matrix3 m190;
        Transpose(RndCam::Current()->WorldXfm().m, m190);
        Multiply(m190, tf160.m, tf160.m);
        m190.Set(0.5f, 0, 0, 0, 0, 1, 0, -0.5f, 0);
        Multiply(tf160.m, m190, tf160.m);
        tf160.v.Set(0.5f, 0.5f, 0);
        mCachedXfm = Hmx::Matrix4(tf160);
        break;
    }
    case kProjected: {
        FastInvert(mTexXfm, tf160);
        Transform tf120 = sStateXfm;
        tf120.m.z.y = -1;
        Multiply(tf160, tf120, tf160);
        mCachedXfm = Hmx::Matrix4(tf160);
        break;
    }
    default:
        break;
    }

    switch (mBlend) {
    case kBlendDest:
        break;
    case kBlendSrc:
        mFadeType = kFade_None;
        break;
    case kBlendSrcAlpha:
    case kPreMultAlpha:
        mFadeColor.Set(0, 0, 0, 0);
        mFadeType = kFade_Alpha;
        break;
    case kBlendAdd:
    case kBlendSrcAlphaAdd:
    case kBlendSubtract:
    case kScreen:
    case kLighten:
        mFadeColor.Set(0, 0, 0, 0);
        mFadeType = kFade_Color;
        break;
    case kBlendMultiply:
    case kDarken:
        mFadeColor.Set(1, 1, 1, 1);
        mFadeType = kFade_Color;
        break;
    default:
        MILO_ASSERT(false, 0x139);
        break;
    }
}
