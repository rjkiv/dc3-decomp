#include "Fur_NG.h"
#include "math/Color.h"
#include "math/Vec.h"
#include "rndobj/Mat_NG.h"
#include "rndobj/RenderState.h"
#include "rndobj/Shader.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/ShaderOptions.h"

NgFur::NgFur() {}

bool NgFur::Prep(RndMesh *, RndMat *) const {
    TheShaderMgr.SetPConstant(kPShader_FurDetail, mFurDetail);
    TheRenderState.SetTextureFilter(kPShader_FurDetail, RndRenderState::kLinear, false);
    return true;
}

bool NgFur::Shell(int i1, RndMesh *mesh, RndMat *mat) const {
    float f3;
    float f4;

    if (i1 != 0) {
        f4 = (float)i1 / (float)(mNumPasses - 1);
    } else {
        f4 = 0;
    }
    if (i1 != 0) {
        f3 = powf(f4, mCurvature);
    } else {
        f3 = 0;
    }
    TheShaderMgr.SetVConstant(
        kVShader_Stretch,
        Vector4(
            mStretch * f4, mSlide * f3, mGravity * mStretch * f4, mGravity * mSlide * f3
        )
    );

    Hmx::Color c80;
    Subtract(mEndTint, mBaseTint, c80);
    Multiply(c80, f4, c80);
    Add(mBaseTint, c80, c80);
    TheShaderMgr.SetPConstant(kPShader_FurTint, c80);

    float exp = -(mShellOut * 0.7f - 1.0f);
    float x;
    if (i1 != 0) {
        x = mThickness * powf(f4, exp);
    } else {
        x = mThickness / (float)mNumPasses;
    }
    int bones = mesh->NumBones();
    if (bones > 1) {
        f4 = bones;
    } else {
        f4 = 1;
    }
    TheShaderMgr.SetVConstant(kVShader_Shell, Vector4(x, f4, 0, 0));

    exp = mAlphaFalloff * 2 + 1;
    float f2;
    if (i1 != 0) {
        f2 = powf((float)i1 / (float)mNumPasses, exp);
    } else {
        f2 = 0;
    }
    float x2 = 1 / (1 - f2);
    TheShaderMgr.SetPConstant(kPShader_FurRemap, Vector4(x2, -(x2 * f2), mFurTiling, 0));
    RndShader::SelectConfig(mat, kFurShader, false);
    if (i1 == 0) {
        TheRenderState.SetBlend(
            RndRenderState::kOne,
            RndRenderState::kZero,
            RndRenderState::kOne,
            RndRenderState::kOne
        );
        TheRenderState.SetDepthTestEnable(true);
        TheRenderState.SetDepthWriteEnable(true);
        TheRenderState.SetDepthFunc(RndRenderState::kLess);
        NgMat::SetCurrent(nullptr);
    }
    return true;
}
