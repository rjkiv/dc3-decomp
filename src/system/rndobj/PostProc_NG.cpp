#include "rndobj/PostProc_NG.h"

#include "HiResScreen.h"
#include "hamobj/HamDirector.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "math/Mtx.h"
#include "math/Trig.h"
#include "os/Memory.h"
#include "ShaderMgr.h"
#include "Tex.h"
#include "math/Rand.h"
#include "obj/Object.h"
#include "os/Debug.h"
#include "rndobj/BaseMaterial.h"
#include "rndobj/Overlay.h"
#include "rndobj/RenderState.h"
#include "rndobj/PostProc.h"
#include "rndobj/Rnd.h"
#include "rndobj/Rnd_NG.h"
#include "rndobj/ShaderOptions.h"
#include "rndobj/Tex.h"
#include "rndobj/Utl.h"
#include "rndobj/VelocityBuffer.h"
#include "utl/Loader.h"

NgPostProc *NgPostProc::s_BloomSetter;
Hmx::Color NgPostProc::s_prevBloomColor(-1, -1, -1, -1);
float NgPostProc::s_prevBloomIntensity = -1;
NgPostProc::BloomTextures<3> NgPostProc::sBloom;

NgPostProc::BloomTextureSet::BloomTextureSet() {
    for (int i = 0; i < 2; i++) {
        mBloomTexture[i] = nullptr;
    }
}

NgPostProc::BloomTextureSet::~BloomTextureSet() { FreeTextures(); }

void NgPostProc::BloomTextureSet::AllocateTextures(unsigned int w, unsigned int h) {
    MILO_ASSERT(mBloomTexture[0] == NULL, 0x48);
    mBloomTexture[0] = Hmx::Object::New<RndTex>();
    mBloomTexture[0]->SetBitmap(w, h, TheRnd.Bpp(), RndTex::kRenderedNoZ, false, nullptr);
    mBloomTexture[1] = mBloomTexture[0];
}

void NgPostProc::BloomTextureSet::FreeTextures() { RELEASE(mBloomTexture[0]); }

NgPostProc::NgPostProc()
    : mPhase(RandomFloat(), RandomFloat()), mRefractAccumDistance(0, 0),
      mMotionBlurObjects(this), mFirstFrame(1) {}

NgPostProc::~NgPostProc() {}

void NgPostProc::Select() {
    RndPostProc::Select();
    mPhase.x = RandomFloat();
    mPhase.y = RandomFloat();
}

void NgPostProc::OnSelect() {
    RndPostProc::OnSelect();
    mMotionBlurObjects.clear();
}

void NgPostProc::OnUnselect() {
    RndPostProc::OnUnselect();
    mMotionBlurObjects.clear();
}

void NgPostProc::Init() {
    NgPostProc::Register();
    PhysMemTypeTracker tracker("D3D(phys):NgPostProc");
    RebuildTex();
}

void NgPostProc::RebuildTex() {
    ReleaseTex();
    unsigned int w = 0x80;
    unsigned int h = 0x80;
    if (TheLoadMgr.GetPlatform() != kPlatformNone) {
        MILO_ASSERT(TheNgRnd.PreProcessTexture(), 0x3AB);
        w = TheNgRnd.PreProcessTexture()->Width();
        h = TheNgRnd.PreProcessTexture()->Height();
    }
    RndVelocityBuffer::Singleton().AllocateData(w, h, TheRnd.Bpp());
    sBloom.AllocateTextures(w, h);
}

void NgPostProc::ReleaseTex() {
    sBloom.FreeTextures();
    RndVelocityBuffer::Singleton().FreeData();
}

void NgPostProc::EndWorld() {
    // scary
    RndVelocityBuffer::Singleton().CacheCameraSettings(TheRnd.GetWorldCamCopy());
}

void NgPostProc::Terminate() { ReleaseTex(); }

void NgPostProc::SetBloomColor() {
    const float max = Max(1.0f, mBloomThreshold);
    const float inverse = 1.0f / max;
    const Vector4 bloom(0.3f * inverse, 0.59f * inverse, 0.11f * inverse, 1.0f / inverse);
    TheShaderMgr.SetPConstant(kPShader_BloomColor, bloom);
}

void NgPostProc::CheckGradientMap() {
    if (DoGradientMap()) {
        Vector4 vec(mGradMapDepthStart, mGradMapDepthEnd, mGradMapIndex, mGradMapOpacity);
        TheShaderMgr.SetPConstant(kPShader_GradientMap, mGradientMap.Ptr());
        TheShaderMgr.SetPConstant(kPShader_GradientMapParams, vec);
        TheShaderMgr.SetPostGradientMap(mGradientMap.Ptr());
    }
}

void NgPostProc::CheckVignette() {
    if (DoVignette()) {
        Vector4 vec(
            mVignetteColor.red,
            mVignetteColor.green,
            mVignetteColor.blue,
            mVignetteIntensity
        );
        TheShaderMgr.SetPConstant(kPShader_VignetteParams, vec);
        TheShaderMgr.SetPostVignette(true);
    }
}

void NgPostProc::CheckMotionBlur() {
    if (DoMotionBlur()) {
        float blend = mMotionBlurBlendAmount;
        Vector4 vec(
            mMotionBlurBlendWeight.red * blend,
            mMotionBlurBlendWeight.green * blend,
            mMotionBlurBlendWeight.blue * blend,
            mMotionBlurBlendWeight.alpha
        );
        TheShaderMgr.SetPConstant(kPShader_MotionBlurParams, vec);
        TheShaderMgr.SetPostMotionBlur(true);
    }
}

void NgPostProc::CheckBlendPrevious() {
    TheShaderMgr.SetPConstant(kPShader_PreviousSelect, mBlendVec, 0);
}

void NgPostProc::DoVelocity() {
    TheShaderMgr.SetPostVelocity(false);
    if (mMotionBlurVelocity != false && TheHiResScreen.Active() == false) {
        bool flag = RndVelocityBuffer::Singleton().Draw(
            TheRnd.GetWorldCamCopy(), mMotionBlurObjects
        );
        if (flag) {
            TheShaderMgr.SetPostVelocity(true);
            TheShaderMgr.SetPConstant(
                kPShader_VelocityIntenity, RndVelocityBuffer::Singleton().GetIntensity()
            );
        }
    }
    if (!mMotionBlurObjects.empty())
        mMotionBlurObjects.clear();
}

void NgPostProc::CheckNoise() {
    bool flag = mNoiseIntensity && mNoiseMap;
    if (flag) {
        if (!mNoiseStationary) {
            TheShaderMgr.SetPConstant(
                kPShader_NoisePhase,
                Vector4(RandomFloat(), RandomFloat(), RandomFloat(), RandomFloat())
            );
            TheShaderMgr.SetPConstant(
                kPShader_NoiseScale,
                Vector4(
                    mNoiseBaseScale.x, mNoiseBaseScale.y, mNoiseTopScale, mNoiseIntensity
                )
            );
        } else {
            TheShaderMgr.SetPConstant(
                kPShader_NoisePhase, Vector4(mPhase.x, mPhase.y, mPhase.x, mPhase.y)
            );
            TheShaderMgr.SetPConstant(
                kPShader_NoiseScale,
                Vector4(mNoiseBaseScale.x, mNoiseBaseScale.y, 1, mNoiseIntensity)
            );
        }
        TheShaderMgr.SetPConstant(kPShader_NoiseMap, mNoiseMap);
        TheRenderState.SetTextureFilter(kPShader_NoiseMap, RndRenderState::kLinear, false);
        TheRenderState.SetTextureClamp(kPShader_NoiseMap, RndRenderState::kWrap);
    }
    TheShaderMgr.SetPostNoise(flag);
    TheShaderMgr.SetPostNoiseMidtone(flag ? mNoiseMidtone : false);
}

void NgPostProc::CheckHallOfTime() {
    if (HallOfTime() && !mFirstFrame) {
        Vector4 c1(mHallOfTimeRate, mHallOfTimeMix, 0.0f, 0.0f);
        TheShaderMgr.SetPConstant(kPShader_HallOfTimeParams, c1);

        Vector4 c2(
            mHallOfTimeColor.red, mHallOfTimeColor.green, mHallOfTimeColor.blue, 1.0f
        );
        TheShaderMgr.SetPConstant(kPShader_HallOfTimeColor, c2);

        TheShaderMgr.SetPostHallOfTime(mHallOfTimeType + 1);
    }
}

void NgPostProc::DoPost() {
    RndPostProc::DoPost();
    DoVelocity();
    DoBloom();
    ModulateColorXfm();
    CheckNoise();
    CheckBlendPrevious();
    CheckHallOfTime();
    CheckMotionBlur();
    CheckGradientMap();
    CheckHueConverge();
    CheckRefract();
    CheckChromaticAberration();
    CheckPosterizeAndKaleidoscope();
    CheckVignette();
    TheShaderMgr.SetPostColorXfm(ColorXfmEnabled());
    TheShaderMgr.SetPostBlendPrevious(BlendPrevious());
    mFirstFrame = false;
}

void NgPostProc::QueueMotionBlurObject(RndDrawable *drawable) {
    if (mMotionBlurObjects.find(drawable) == mMotionBlurObjects.end()) {
        mMotionBlurObjects.push_back(drawable);
    }
}

void NgPostProc::CheckPosterizeAndKaleidoscope() {
    Vector4 v30(0, 0, 0, 0);
    Vector4 v20(0, 0, 0, 0);
    if (mPosterLevels * mPosterMin > 0) {
        TheShaderMgr.SetPostPosterize(true);
        v30.x = mPosterLevels;
        v30.y = mPosterLevels * mPosterMin;
    }
    if (mKaleidoComplexity > 0) {
        TheShaderMgr.SetPostKaleidoscope(true);
        v30.z = (2 * PI) / mKaleidoComplexity;
        v30.w = mKaleidoKernelSize;
        v20.x = mKaleidoAngle * DEG2RAD;
        v20.y = mKaleidoRadius;
        if (mKaleidoFlipUVs) {
            v20.z = 2;
        } else {
            v20.z = 1;
        }
    }
    TheShaderMgr.SetPConstant(kPShader_PosterLevels, v30);
    TheShaderMgr.SetPConstant(kPShader_KaleidoscopeParams, v20);
}

void NgPostProc::CheckHueConverge() {
    if (DoHueConverge()) {
        TheShaderMgr.SetPConstant(
            kPShader_HueConvergeParams,
            Vector4(mHueTarget / 360.0f + 0.5f, mHueFocus, mBlendAmount, mBrightnessPower)
        );
        TheShaderMgr.SetPostHueConverge(mBlendAmount > 0);
    }
}

void NgPostProc::CheckRefract() {
    if (DoRefraction()) {
        float x = mRefractAngle * DEG2RAD;
        float sinx = sinf(x);
        float cosx = cosf(x);
        Vector4 v50(x, sinx, cosx, mRefractDistance);
        mRefractAccumDistance.x += mRefractVelocity.x * mDeltaSecs;
        mRefractAccumDistance.y += mRefractVelocity.y * mDeltaSecs;
        mRefractAccumDistance.x = fmodf(mRefractAccumDistance.x, 1);
        mRefractAccumDistance.y = fmodf(mRefractAccumDistance.y, 1);
        Vector4 v40(
            mRefractScale.x,
            mRefractScale.y,
            mRefractAccumDistance.x + mRefractPanning.x,
            mRefractPanning.y + mRefractAccumDistance.y
        );
        TheShaderMgr.SetPConstant(kPShader_RefractParams, v50);
        TheShaderMgr.SetPConstant(kPShader_RefractScaleOffset, v40);
        TheShaderMgr.SetPConstant(kPShader_RefractionMap, mRefractionMap);
        TheRenderState.SetTextureFilter(
            kPShader_RefractionMap, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_RefractionMap, RndRenderState::kWrap);
        TheShaderMgr.SetPostRefract(true);
    } else {
        mRefractAccumDistance.x = 0;
        mRefractAccumDistance.y = 0;
    }
}

void NgPostProc::CheckChromaticAberration() {
    if (DoChromaticAberration()) {
        Vector4 v30(
            mChromaticAberrationOffset / (float)TheRnd.Width(),
            mChromaticAberrationOffset / (float)TheRnd.Height(),
            0,
            0
        );
        TheShaderMgr.SetPConstant(kPShader_ChromaticAberration, v30);
        if (mChromaticSharpen) {
            TheShaderMgr.SetPostChromaticSharpen(true);
        } else {
            TheShaderMgr.SetPostChromaticAberration(true);
        }
    }
}

void NgPostProc::ModulateColorXfm() {
    float scale = mColorModulation;
    Transform colorXfm = mColorXfm.mColorXfm;
    if (scale != 1) {
        Scale(colorXfm.m.x, scale, colorXfm.m.x);
        Scale(colorXfm.m.y, scale, colorXfm.m.y);
        Scale(colorXfm.m.z, scale, colorXfm.m.z);
    }
    TheShaderMgr.SetPConstant4x3(kPShader_ColorXfm, colorXfm);
}

void Bloom_Downsample(ShaderType shader, RndTex *texSrc, RndTex *texDst) {
    MILO_ASSERT((shader == kBloomShader) || (shader == kDownsample4xShader), 0x17B);
    MILO_ASSERT(texDst->Width() > 0, 0x17C);
    MILO_ASSERT(texDst->Height() > 0, 0x17D);
    MILO_ASSERT(texDst->Width() < texSrc->Width(), 0x17E);
    MILO_ASSERT(texDst->Height() < texSrc->Height(), 0x17F);

    RndMat *work = TheShaderMgr.GetWork();
    work->SetBlend(BaseMaterial::kBlendSrc);
    work->SetZMode(BaseMaterial::kDisable);
    work->SetTexWrap(BaseMaterial::kClamp);
    texDst->MakeDrawTarget();
    TheShaderMgr.SetPConstant(kPShader_BloomSource, texSrc);
    work->SetDiffuseTex(texSrc);

    Hmx::Rect r(0, 0, texDst->Width(), texDst->Height());
    Hmx::Color c;
    TheNgRnd.DrawRect(r, work, shader, c, nullptr, nullptr);

    texDst->FinishDrawTarget();
}

void Bloom_Blur(
    RndTex *texSrc,
    RndTex *texDst,
    BloomBlurStyle bloomStyle,
    BloomBlurDirection bloomDirection,
    unsigned int ui5,
    float f6,
    float f7
) {
    MILO_ASSERT(texDst->Width() > 0, 0x1B2);
    MILO_ASSERT(texDst->Height() > 0, 0x1B3);
    MILO_ASSERT(texDst->Width() == texSrc->Width(), 0x1B4);
    MILO_ASSERT(texDst->Height() == texSrc->Height(), 0x1B5);
    MILO_ASSERT(TheShaderMgr.NumTaps() == 1, 0x1B6);

    RndMat *work = TheShaderMgr.GetWork();
    work->SetZMode(BaseMaterial::kDisable);
    work->SetTexWrap(BaseMaterial::kClamp);
    work->SetBlend(BaseMaterial::kBlendSrc);
    texDst->MakeDrawTarget();
    work->SetDiffuseTex(texSrc);
    ShaderType shader = kBlurShader;
    bool b1 = bloomDirection == 0;
    float w = texDst->Width();
    float h = texDst->Height();
    switch (bloomStyle) {
    case kBloomBlurStyle_Gaussian:
        SetBloomBlurWeights(b1, w, h);
        break;
    case kBloomBlurStyle_Streak:
        SetBloomBlurWeightsStreak(b1, w, h, f6, ui5, f7);
        break;
    case kBloomBlurStyle_Glare:
        shader = kBloomGlareShader;
        break;
    }
    Hmx::Rect r(0, 0, texDst->Width(), texDst->Height());
    Hmx::Color c;
    TheNgRnd.DrawRect(r, work, shader, c, nullptr, nullptr);
    TheShaderMgr.SetNumTaps(1);
    texDst->FinishDrawTarget();
}

void NgPostProc::DoBloom() {
    bool b1, b2;

    if (BloomIntensity() > 0 || mBloomColor.alpha > 0) {
        b2 = true;
    } else {
        b2 = false;
    }
    if (mBloomGlare && !TheHiResScreen.Active()) {
        b1 = true;
    } else {
        b1 = false;
    }

    if (!b2 && s_BloomSetter) {
        RndOverlay *ppOverlay = RndOverlay::Find("postproc");
        if (ppOverlay->Showing()) {
            TextStream *r = TheDebug.SetReflect(ppOverlay);
            MILO_LOG("BLOOM : NONE\n");
            TheDebug.SetReflect(r);
        }
        s_BloomSetter = nullptr;
    }

    if (b2) {
        float intensity = BloomIntensity();
        float scalar = intensity * sBloomLocFactor;
        Vector4 vc0(
            mBloomColor.red * scalar,
            mBloomColor.green * scalar,
            mBloomColor.blue * scalar,
            0
        );
        if (mBloomColor != s_prevBloomColor || BloomIntensity() != s_prevBloomIntensity
            || s_BloomSetter != this) {
            s_prevBloomColor = mBloomColor;
            s_prevBloomIntensity = BloomIntensity();
            s_BloomSetter = this;
            RndOverlay *ppOverlay = RndOverlay::Find("postproc");
            if (ppOverlay->Showing()) {
                RndPostProc *path = TheHamDirector->GetUnk18c();
                TextStream *r = TheDebug.SetReflect(ppOverlay);
                static int s8a30;
                MILO_LOG(
                    "%03d:BLOOM: C=<%3d,%3d,%3d> I=%5.2f : %s\n",
                    s8a30++ % 100,
                    (int)(mBloomColor.red * 256.0),
                    (int)(mBloomColor.green * 256.0),
                    (int)(mBloomColor.blue * 256.0),
                    BloomIntensity(),
                    PathName(path)
                );
                TheDebug.SetReflect(r);
            }
        }
        TheShaderMgr.SetPConstant(kPShader_BloomIntensity, vc0);
        TheShaderMgr.SetPConstant(
            kPShader_BloomMap0, TheRnd.GetDefaultTex(Rnd::kDefaultTex_Black)
        );
        TheShaderMgr.SetPConstant(
            kPShader_BloomMap1, TheRnd.GetDefaultTex(Rnd::kDefaultTex_Black)
        );
        TheShaderMgr.SetPConstant(
            kPShader_BloomMap2, TheRnd.GetDefaultTex(Rnd::kDefaultTex_Black)
        );
        TheRenderState.SetTextureFilter(
            kPShader_BloomMap0, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_BloomMap0, RndRenderState::kClamp);
        TheRenderState.SetTextureFilter(
            kPShader_BloomMap0, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_BloomMap0, RndRenderState::kClamp);
        TheRenderState.SetTextureFilter(
            kPShader_BloomMap1, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_BloomMap1, RndRenderState::kClamp);
        TheRenderState.SetTextureFilter(
            kPShader_BloomMap2, RndRenderState::kLinear, false
        );
        TheRenderState.SetTextureClamp(kPShader_BloomMap2, RndRenderState::kClamp);
        RndTex *preProcessTex = TheNgRnd.PreProcessTexture();
        if (preProcessTex) {
            if (b1) {
                Bloom_Downsample(kBloomShader, preProcessTex, sBloom.GetTex(0, 1));
                // clang-format off
                Bloom_Blur(sBloom.GetTex(0, 1), sBloom.GetTex(0, 0), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Horizontal, 0, 0, 0);
                Bloom_Blur(sBloom.GetTex(0, 0), sBloom.GetTex(0, 1), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Vertical, 0, 0, 0);
                Bloom_Blur(sBloom.GetTex(0, 1), sBloom.GetTex(0, 0), kBloomBlurStyle_Glare, kBloomBlurDirection_Horizontal, 0, 0, 0);
                // clang-format on
                TheShaderMgr.SetPConstant(kPShader_BloomMap0, sBloom.GetTex(0, 0));
            } else if (mBloomStreak && !mBloomGlare) {
                Bloom_Downsample(kBloomShader, preProcessTex, sBloom.GetTex(0, 1));
                // clang-format off
                Bloom_Blur(sBloom.GetTex(0, 1), sBloom.GetTex(0, 0), kBloomBlurStyle_Streak, kBloomBlurDirection_Horizontal, 0, mBloomStreakAtten, mBloomStreakAngle);
                Bloom_Blur(sBloom.GetTex(0, 0), sBloom.GetTex(0, 1), kBloomBlurStyle_Streak, kBloomBlurDirection_Horizontal, 1, mBloomStreakAtten, mBloomStreakAngle);
                Bloom_Blur(sBloom.GetTex(0, 1), sBloom.GetTex(0, 0), kBloomBlurStyle_Streak, kBloomBlurDirection_Horizontal, 2, mBloomStreakAtten, mBloomStreakAngle);
                Bloom_Downsample(kBloomShader, preProcessTex, sBloom.GetTex(1, 1));
                Bloom_Blur(sBloom.GetTex(1, 1), sBloom.GetTex(1, 0), kBloomBlurStyle_Streak, kBloomBlurDirection_Vertical, 0, mBloomStreakAtten, mBloomStreakAngle);
                Bloom_Blur(sBloom.GetTex(1, 0), sBloom.GetTex(1, 1), kBloomBlurStyle_Streak, kBloomBlurDirection_Vertical, 1, mBloomStreakAtten, mBloomStreakAngle);
                Bloom_Blur(sBloom.GetTex(1, 1), sBloom.GetTex(1, 0), kBloomBlurStyle_Streak, kBloomBlurDirection_Vertical, 2, mBloomStreakAtten, mBloomStreakAngle);
                // clang-format on
                TheShaderMgr.SetPConstant(kPShader_BloomMap0, sBloom.GetTex(0, 0));
                TheShaderMgr.SetPConstant(kPShader_BloomMap1, sBloom.GetTex(1, 0));
            } else {
                Bloom_Downsample(kBloomShader, preProcessTex, sBloom.GetTex(0, 0));
                // clang-format off
                Bloom_Blur(sBloom.GetTex(0, 0), sBloom.GetTex(0, 1), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Horizontal, 0, 0, 0);
                Bloom_Blur(sBloom.GetTex(0, 1), sBloom.GetTex(0, 0), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Vertical, 0, 0, 0);
                Bloom_Downsample(kDownsample4xShader, sBloom.GetTex(0, 0), sBloom.GetTex(1, 0));
                Bloom_Blur(sBloom.GetTex(1, 0), sBloom.GetTex(1, 1), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Horizontal, 0, 0, 0);
                Bloom_Blur(sBloom.GetTex(1, 1), sBloom.GetTex(1, 0), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Vertical, 0, 0, 0);
                Bloom_Downsample(kDownsample4xShader, sBloom.GetTex(1, 0), sBloom.GetTex(2, 0));
                Bloom_Blur(sBloom.GetTex(2, 0), sBloom.GetTex(2, 1), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Horizontal, 0, 0, 0);
                Bloom_Blur(sBloom.GetTex(2, 1), sBloom.GetTex(2, 0), kBloomBlurStyle_Gaussian, kBloomBlurDirection_Vertical, 0, 0, 0);
                // clang-format on
                TheShaderMgr.SetPConstant(kPShader_BloomMap0, sBloom.GetTex(0, 0));
                TheShaderMgr.SetPConstant(kPShader_BloomMap1, sBloom.GetTex(1, 0));
                TheShaderMgr.SetPConstant(kPShader_BloomMap2, sBloom.GetTex(2, 0));
            }
        }
    } else {
        s_BloomSetter = nullptr;
        s_prevBloomIntensity = -1;
        s_prevBloomColor = Hmx::Color(-1, -1, -1, -1);
    }

    if (b2 && b1) {
        TheShaderMgr.SetPostGlare(true);
        TheShaderMgr.SetPostBloom(false);
    } else if (b2) {
        TheShaderMgr.SetPostGlare(false);
        TheShaderMgr.SetPostBloom(true);
    } else {
        TheShaderMgr.SetPostBloom(false);
        TheShaderMgr.SetPostGlare(false);
    }
}
