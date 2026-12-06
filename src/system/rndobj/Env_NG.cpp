#include "rndobj/Env_NG.h"
#include "math/Color.h"
#include "math/Mtx.h"
#include "os/Debug.h"
#include "rndobj/BoxMap.h"
#include "rndobj/Env.h"
#include "rndobj/Lit.h"
#include "rndobj/Lit_NG.h"
#include "rndobj/Mat_NG.h"
#include "rndobj/RenderState.h"
#include "rndobj/Rnd.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/Stats_NG.h"

namespace {
    Hmx::Matrix4 sIdentityXfm(
        Vector4(1, 0, 0, 0), Vector4(0, 1, 0, 0), Vector4(0, 0, 1, 0), Vector4(0, 0, 0, 1)
    );

    void ClearLightTransforms() {
        TheShaderMgr.SetVConstant4x3((VShaderConstant)0xDD, sIdentityXfm);
        TheShaderMgr.SetPConstant4x3(kPShader_LightTransform0, sIdentityXfm);
    }

    void ClearPointCubeTex() {
        TheShaderMgr.SetPConstant(kPShader_CubeMap, TheRnd.GetCubeTexWhite());
        TheRenderState.SetTextureClamp(kPShader_CubeMap, RndRenderState::kMirror);
        TheRenderState.SetTextureFilter(kPShader_CubeMap, RndRenderState::kLinear, false);
    }

    void ClearLightRegisters(int i) {
        static Hmx::Color black(0, 0, 0, 1);
        static Vector4 dirPos(0, 0, 0, 0);
        TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_Light0 + i), dirPos);
        TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_Light0 + i), dirPos);
        TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_LightCol0 + i), black);
        TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_LightCol0 + i), black);
    }

    bool CheckPointLight(NgLight &light) {
        if (!light.Showing()) {
            return false;
        } else {
            Hmx::Color color = light.GetColor();
            return color.PackRgb();
        }
    }

    bool CheckProjLight(NgLight &light) {
        if (!light.Showing()) {
            return false;
        }
        if (light.GetProjectedBlend() == 0 && !light.ProjectedTex()) {
            return false;
        }
        if (light.GetProjectedBlend() == 1) {
            bool hasShadowOverrides =
                light.GetShadowOverride() && !light.GetShadowOverride()->empty();
            if (!hasShadowOverrides && light.GetShadowObjects().empty()) {
                return false;
            }
        }
        Hmx::Color color = light.GetColor();
        if (color.PackRgb()) {
            light.CheckShadowMap();
            return true;
        } else {
            return false;
        }
    }

    bool SetPointLightRegisters(int i, RndLight &light, bool &hasPointCubeTex) {
        hasPointCubeTex = false;
        if (!light.Showing()) {
            return false;
        }
        Hmx::Color color = light.GetColor();
        if (!color.PackRgb()) {
            return false;
        }
        const Transform &worldXfm = light.WorldXfm();
        Vector4 ve0;
        ve0.x = worldXfm.v.x;
        ve0.y = worldXfm.v.y;
        ve0.z = worldXfm.v.z;
        if (light.FalloffStart() < light.Range()) {
            ve0.w = 1 / (light.FalloffStart() - light.Range());
            color.alpha = -(light.Range() * ve0.w);
        } else {
            ve0.w = 0;
            color.alpha = 1;
        }
        TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_Light0 + i), ve0);
        TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_Light0 + i), ve0);
        TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_LightCol0 + i), color);
        TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_LightCol0 + i), color);
        if (light.CubeTex() && i == 0) {
            TheShaderMgr.SetPConstant(kPShader_CubeMap, light.CubeTex());
            TheRenderState.SetTextureClamp(kPShader_CubeMap, RndRenderState::kMirror);
            TheRenderState.SetTextureFilter(
                kPShader_CubeMap, RndRenderState::kLinear, false
            );
            Transform tfd0 = light.WorldXfm();
            TheShaderMgr.SetVConstant4x3(kVShader_TransformEndSlot, tfd0);
            TheShaderMgr.SetPConstant4x3(kPShader_LightTransform0, tfd0);
            hasPointCubeTex = true;
        }
        return true;
    }

    bool SetProjLightRegisters(int i, int iProj, NgLight &light) {
        if (!light.Showing()) {
            return false;
        }
        if (light.ProjectedTex() || light.GetProjectedBlend()) {
            Hmx::Color color = light.GetColor();
            if (!color.PackRgb()) {
                return false;
            }
            Vector3 neg;
            Negate(light.WorldXfm().m.y, neg);
            TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_Light0 + i), neg, 0);
            TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_Light0 + i), neg, 0);
            color.alpha = 1;
            TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_LightCol0 + i), color);
            TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_LightCol0 + i), color);
            Transform projection = light.Projection();
            TheShaderMgr.SetPConstant4x3(
                (PShaderConstant)(kPShader_ProjXfm + iProj * 3), projection
            );
            TheShaderMgr.SetPConstant(
                (PShaderConstant)(kPShader_ShadowMap + iProj), light.GetShadowMap()
            );
            TheRenderState.SetTextureFilter(
                kPShader_ShadowMap + iProj, RndRenderState::kLinear, false
            );
            if (light.GetProjectedBlend() == RndLight::kAdd) {
                TheShaderMgr.SetPConstant(
                    (PShaderConstant)(kPShader_FloorSpot + iProj), light.ProjectedTex()
                );
                TheRenderState.SetTextureClamp(
                    kPShader_FloorSpot + iProj, RndRenderState::kBorder
                );
                TheRenderState.SetBorderColor(kPShader_FloorSpot + iProj, false);
                TheRenderState.SetTextureFilter(
                    kPShader_FloorSpot + iProj, RndRenderState::kLinear, false
                );
                TheRenderState.SetTextureClamp(
                    kPShader_ShadowMap + iProj, RndRenderState::kBorder
                );
                TheRenderState.SetBorderColor(kPShader_ShadowMap + iProj, true);
            } else if (light.GetProjectedBlend() == RndLight::kMultiply) {
                TheShaderMgr.SetPConstant(
                    (PShaderConstant)(kPShader_FloorSpot + iProj),
                    TheRnd.GetDefaultTex(Rnd::kDefaultTex_White)
                );
                TheRenderState.SetTextureClamp(
                    kPShader_ShadowMap + iProj, RndRenderState::kBorder
                );
                TheRenderState.SetBorderColor(kPShader_ShadowMap + iProj, false);
            }
            return true;
        }
        return false;
    }

}

NgEnviron::NgEnviron()
    : mProjectedBlend(), mNumLights_Real(0), mNumLights_Approx(0), mNumLights_Point(0),
      mNumLights_Proj(0), mHasPointCubeTex(0) {}

void NgEnviron::Select(const Vector3 *vptr) {
    mNumLights_Real = 0;
    mNumLights_Approx = 0;
    mNumLights_Point = 0;
    mNumLights_Proj = 0;
    mHasPointCubeTex = false;
    mProjectedBlend = (RndLight::ProjectedBlend)0;
    if (TheRnd.DrawMode() != Rnd::kDrawShadowColor
        && TheRnd.DrawMode() != Rnd::kDrawShadowDepth
        && TheRnd.DrawMode() != Rnd::kDrawVelocity
        && TheRnd.DrawMode() != Rnd::kDrawExtrude) {
        ReclassifyLights();
        int pointLightCount = 0;
        int projLightCount = 0;
        NgLight *pointLights[3];
        NgLight *projLights[1];
        FOREACH (it, mLights_Real) {
            NgLight *cur = static_cast<NgLight *>(*it);
            switch (cur->LightType()) {
            case RndLight::kPoint:
                if (pointLightCount < 3 && CheckPointLight(*cur)) {
                    pointLights[pointLightCount] = cur;
                    pointLightCount++;
                }
                break;
            case RndLight::kFakeSpot:
                if (projLightCount < 1 && CheckProjLight(*cur)) {
                    if (projLightCount == 0) {
                        mProjectedBlend =
                            (RndLight::ProjectedBlend)cur->GetProjectedBlend();
                    } else if (mProjectedBlend != cur->GetProjectedBlend()) {
                        MILO_NOTIFY(
                            "%s: projected light has different blend mode than another light already in the environment (%s)",
                            cur->Name(),
                            PathName(this)
                        );
                    }
                    projLights[projLightCount] = cur;
                    projLightCount++;
                }
                break;
            default:
                MILO_NOTIFY_ONCE("%s: Invalid real light", PathName(cur));
                break;
            }
        }
        RndEnviron::Select(vptr);
        ClearPointCubeTex();
        ClearLightTransforms();
        for (unsigned int i = 0; i < 4; i++) {
            ClearLightRegisters(i);
        }
        for (int i = 0; i < projLightCount; i++) {
            if (SetProjLightRegisters(3 - i, i, *projLights[i])) {
                mNumLights_Proj++;
                mNumLights_Real++;
            }
        }
        for (int i = 0; i < pointLightCount; i++) {
            bool b3;
            if (SetPointLightRegisters(mNumLights_Point, *pointLights[i], b3)) {
                mNumLights_Point++;
                mNumLights_Real++;
                if (b3) {
                    mHasPointCubeTex = true;
                }
            }
        }
        UpdateApproxLighting(vptr);
        NgMat::SetCurrent(nullptr);
        TheNgStats->mLightsReal += mNumLights_Real;
        TheNgStats->mLightsApprox += mNumLights_Approx;
        if (FogEnable()) {
            float fogEnd = GetFogEnd();
            TheShaderMgr.SetVConstant(
                kVShader_FogRange, Vector4(fogEnd, 1 / (fogEnd - GetFogStart()), 0, 1)
            );
            TheShaderMgr.SetPConstant(kPShader_FogColor, FogColor());
        } else {
            TheShaderMgr.SetVConstant(kVShader_FogRange, Vector4(0, 0, 0, 1));
            TheShaderMgr.SetPConstant(kPShader_FogColor, Vector4(0, 0, 0, 0));
        }

        bool b10 = mFadeOut && mFadeEnd != mFadeStart;
        if (b10) {
            Vector4 v130;
            v130.x = mFadeEnd;
            float fadeRange = (mFadeEnd - mFadeStart);
            if (0.001f <= fadeRange || fadeRange <= -0.001f) {
                v130.y = 1 / fadeRange;
            } else {
                v130.y = fadeRange < 0 ? -999.99994f : 999.99994f;
            }
            v130.z = mFadeMax;
            v130.w = 0;
            TheShaderMgr.SetVConstant(kVShader_FadeRange, v130);
            TheShaderMgr.SetPConstant(kPShader_FadeRange, v130);
            Vector4 curFade = mLRFade;
            Transform fadeRef = LRFadeRef();
            Vector3 v160 = fadeRef.m.x;
            Normalize(v160, v160);
            Vector4 v170(0, 0, 0, 1);
            float dot = Dot(v160, fadeRef.v);
            if (curFade.x != curFade.y) {
                float scalar = 1 / (curFade.y - curFade.x);
                v170.x = v160.x * scalar;
                v170.y = v160.y * scalar;
                v170.z = v160.z * scalar;
                v170.w = -((curFade.x + dot) * scalar);
            }
            Vector4 v180(0, 0, 0, 1);
            if (curFade.z != curFade.w) {
                float scalar = 1 / (curFade.z - curFade.w);
                v180.x = v160.x * scalar;
                v180.y = v160.y * scalar;
                v180.z = v160.z * scalar;
                v180.w = -((curFade.w + dot) * scalar);
            }
            TheShaderMgr.SetVConstant(kVShader_FadeLeft, v170);
            TheShaderMgr.SetVConstant(kVShader_FadeRight, v180);
            TheShaderMgr.SetPConstant(kPShader_FadeLeft, v170);
            TheShaderMgr.SetPConstant(kPShader_FadeRight, v180);
        }
        if (mUseColorXfm) {
            TheShaderMgr.SetPConstant4x3(kPShader_ColorXfmEnv, ColorXfm());
        }
        if (mAOEnabled) {
            TheShaderMgr.SetVConstant(kVShader_AOStrength, mAOStrength);
        }
        if (mUseToneMapping) {
            TheShaderMgr.SetPConstant(
                kPShader_ToneMapParams,
                Vector4(mIntensityAverage, mExposure, mWhitePoint, 0)
            );
        }
    } else {
        RndEnviron::Select(vptr);
        NgMat::SetCurrent(nullptr);
        TheNgStats->mLightsReal += mNumLights_Real;
        TheNgStats->mLightsApprox += mNumLights_Approx;
    }
}

void NgEnviron::UpdateApproxLighting(const Vector3 *vptr) {
    mNumLights_Approx = 0;
    bool b2 = mLights_Real.size() || mLights_Approx.size();
    bool b1 = mUseApprox_Local || mUseApprox_Global;

    if (b1 && b2) {
        static BoxMapLighting boxLight;
        static Hmx::Color boxResults[6];
        for (int i = 0; i < 6; i++) {
            boxResults[i].red = 0;
            boxResults[i].green = 0;
            boxResults[i].blue = 0;
        }
        if (mUseApprox_Local) {
            boxLight.Clear();
            FOREACH (it, mLights_Approx) {
                if (boxLight.QueueLight(*it, 1)) {
                    mNumLights_Approx++;
                }
            }
            boxLight.ApplyQueuedLights(boxResults, vptr);
        }
        if (mUseApprox_Global) {
            int numInQueue = RndEnviron::GetGlobalBoxMap().NumQueuedLights();
            if (numInQueue != 0) {
                mNumLights_Approx += numInQueue;
                RndEnviron::GetGlobalBoxMap().ApplyQueuedLights(boxResults, vptr);
            }
        }
        for (int i = 0; i < 6; i++) {
            const Hmx::Color &cur = boxResults[i];
            TheShaderMgr.SetVConstant((VShaderConstant)(kVShader_BoxLightApprox + i), cur);
            TheShaderMgr.SetPConstant((PShaderConstant)(kPShader_BoxLightApprox + i), cur);
        }
    } else {
        static Hmx::Color sBlank(0, 0, 0, 0);
        for (int i = 0; i < 6; i++) {
            TheShaderMgr.SetVConstant(
                (VShaderConstant)(kVShader_BoxLightApprox + i), sBlank
            );
            TheShaderMgr.SetPConstant(
                (PShaderConstant)(kPShader_BoxLightApprox + i), sBlank
            );
        }
    }
    if (mNumLights_Real > 0) {
        mNumLights_Approx = Max(1, mNumLights_Approx);
    }
}
