#include "rnddx9/Rnd.h"
#include "Tex.h"
#include "math/Mtx.h"
#include "math/Vec.h"
#include "obj/Object.h"
#include "os/Debug.h"
#include "os/System.h"
#include "rnddx9/Object.h"
#include "rndobj/Bitmap.h"
#include "rndobj/Cam.h"
#include "rndobj/Mat.h"
#include "rndobj/Mat_NG.h"
#include "rndobj/Rnd_NG.h"
#include "rndobj/Shader.h"
#include "rndobj/ShaderMgr.h"
#include "rndobj/Tex.h"
#include "rndobj/Trans.h"
#include "rndobj/Utl.h"
#include "utl/MemTrack.h"
#include "xdk/D3D9.h"
#include "xdk/d3d9i/d3d9.h"
#include "xdk/d3d9i/d3d9types.h"

DxRnd TheDxRnd;
Rnd &TheRnd = TheDxRnd;
NgRnd &TheNgRnd = TheDxRnd;

DWORD MakeColor(const Hmx::Color &c) {
    return D3DCOLOR_COLORVALUE(c.red, c.green, c.blue, c.alpha);
}

BEGIN_HANDLERS(DxRnd)
    HANDLE_ACTION(suspend, Suspend())
    HANDLE_SUPERCLASS(Rnd)
END_HANDLERS

void DxRnd::Clear(unsigned int ui, const Hmx::Color &c) {
    float z;
    if (mInverseZ) {
        z = 0;
    } else {
        z = 1;
    }
    int mask = 0;
    if (ui & 1) {
        mask = 0xF;
    }
    if (ui & 2) {
        mask |= 0x30;
    }
    mD3DDevice->Clear(0, nullptr, mask, MakeColor(c), z, 0);
}

void DxRnd::DrawRect(
    const Hmx::Rect &rect,
    const Hmx::Color &colorRef,
    RndMat *mat,
    const Hmx::Color *colorPtr1,
    const Hmx::Color *colorPtr2
) {
    DrawRect(rect, mat, kDrawRectShader, colorRef, colorPtr1, colorPtr2);
}

struct LineVert {
    D3DVECTOR p; // 0x0
    DWORD c; // 0xc
};

void DxRnd::DrawLine(const Vector3 &v1, const Vector3 &v2, const Hmx::Color &c, bool b4) {
    LineVert verts[2];
    verts[0].p.x = v1.x;
    verts[0].p.y = v1.y;
    verts[0].p.z = v1.z;
    verts[0].c = MakeColor(c);
    verts[1].p.x = v2.x;
    verts[1].p.y = v2.y;
    verts[1].p.z = v2.z;
    verts[1].c = verts[0].c;
    Transform xfm;
    xfm.Reset();
    TheShaderMgr.SetTransform(xfm);
    RndShader::SelectConfig(nullptr, b4 ? kLineShader : kLineNozShader, false);
    mD3DDevice->SetFVF(D3DFVF_DIFFUSE | D3DFVF_XYZ);
    mD3DDevice->DrawVerticesUP(D3DPT_LINELIST, DIM(verts), verts, sizeof(LineVert));
}

void DxRnd::MakeDrawTarget() {
    if (mWorldEnded) {
        mD3DDevice->SetRenderTarget(0, mBackBuffer_UI);
        mD3DDevice->SetDepthStencilSurface(mDepthBuffer_UI);
    } else {
        mD3DDevice->SetRenderTarget(0, mBackBuffer_World);
        mD3DDevice->SetDepthStencilSurface(mDepthBuffer_World);
    }
    NgMat::SetCurrent(nullptr);
}

void DxRnd::PushClipPlanesInternal(ObjPtrVec<RndTransformable> &planes) {
    int mask = 0;
    for (int i = 0; i < mNumClipPlanes; i++) {
        mask |= (1 << i);
    }
    for (int i = 0; i < planes.size() && i < 6; i++) {
        RndTransformable *cur = planes[i];
        if (cur) {
            const Transform &worldXfm = cur->WorldXfm();

            Vector3 tmp;
            Scale(worldXfm.m.z, -1, tmp);
            const Vector3 &v = tmp;
            Plane p70(worldXfm.v, v);
            Vector4 v70(p70.a, p70.b, p70.c, p70.d);
            Multiply(v70, RndCam::Current()->InverseTransposeViewProj(), v70);
            p70.Set(v70.x, v70.y, v70.z, v70.w);
            mD3DDevice->SetClipPlane(mNumClipPlanes, (float *)&p70);
            mask |= (1 << mNumClipPlanes++);
        }
    }
    TheDxRnd.Device()->SetRenderState(D3DRS_CLIPPLANEENABLE, mask);
}

void DxRnd::PopClipPlanesInternal(ObjPtrVec<RndTransformable> &planes) {
    for (int i = 0; i < planes.size() && i < 6; i++) {
        RndTransformable *cur = planes[i];
        if (cur) {
            mNumClipPlanes--;
        }
    }
    int mask = 0;
    for (int i = 0; i < mNumClipPlanes; i++) {
        mask |= (1 << i);
    }
    TheDxRnd.Device()->SetRenderState(D3DRS_CLIPPLANEENABLE, mask);
}

void DxRnd::SetViewport(const Viewport &v) {
    if (GetGfxMode() == kNewGfx) {
        NgRnd::SetViewport(v);
    }
    D3DVIEWPORT9 dxViewport;
    dxViewport.X = v.mX;
    dxViewport.Y = v.mY;
    dxViewport.Width = v.mWidth;
    dxViewport.Height = v.mHeight;
    if (mInverseZ) {
        dxViewport.MinZ = 1.0f - v.mMinZ;
        dxViewport.MaxZ = 1.0f - v.mMaxZ;
    } else {
        dxViewport.MinZ = v.mMinZ;
        dxViewport.MaxZ = v.mMaxZ;
    }
    mD3DDevice->SetViewport(&dxViewport);
}

// DrawRect

// size 0x30
struct DepthRectVert {
    D3DVECTOR pos; // 0x0
    D3DVECTOR uv; // 0xc
    D3DVECTOR camPos; // 0x18
    D3DVECTOR camDelta; // 0x24
};

void DxRnd::DrawRectDepth(
    const Vector3 &camPos,
    const Vector3 (&camCorner)[4],
    const Vector4 &depthRange,
    RndMat *mat,
    ShaderType shader
) {
    TheShaderMgr.SetPConstant(kPShader_ZRange, depthRange);

    static D3DVertexDeclaration *sVertexDecl = nullptr;
    static D3DVERTEXELEMENT9 sVertexElements[] = {
        { 0,
         offsetof(DepthRectVert, pos),
         D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT,
         D3DDECLUSAGE_POSITION, 0 },
        { 0,
         offsetof(DepthRectVert, uv),
         D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT,
         D3DDECLUSAGE_TEXCOORD, 0 },
        { 0,
         offsetof(DepthRectVert, camPos),
         D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT,
         D3DDECLUSAGE_TEXCOORD, 1 },
        { 0,
         offsetof(DepthRectVert, camDelta),
         D3DDECLTYPE_FLOAT3, D3DDECLMETHOD_DEFAULT,
         D3DDECLUSAGE_TEXCOORD, 2 },
        D3DDECL_END()
    };
    static DepthRectVert verts[] = {
        { -1, 1,  1, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
        { -1, -1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0 },
        { 1,  1,  1, 1, 0, 0, 0, 0, 0, 0, 0, 0 },
        { 1,  -1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 },
    };

    for (int i = 0; i < DIM(verts); i++) {
        verts[i].camPos.x = camPos.x;
        verts[i].camPos.y = camPos.y;
        verts[i].camPos.z = camPos.z;
        verts[i].camDelta.x = camCorner[i].x;
        verts[i].camDelta.y = camCorner[i].y;
        verts[i].camDelta.z = camCorner[i].z;
    }
    RndShader::SelectConfig(mat, shader, false);
    if (!sVertexDecl) {
        HRESULT hr = mD3DDevice->CreateVertexDeclaration(sVertexElements, &sVertexDecl);
        DX_ASSERT(hr, 0x2C3);
    }
    TheDxRnd.Device()->SetRenderState(D3DRS_HALFPIXELOFFSET, 1);
    mD3DDevice->SetVertexDeclaration(sVertexDecl);
    mD3DDevice->DrawVerticesUP(
        D3DPT_TRIANGLESTRIP, DIM(verts), verts, sizeof(DepthRectVert)
    );
    TheDxRnd.Device()->SetRenderState(D3DRS_HALFPIXELOFFSET, 0);
}

bool DxRnd::Offscreen() const {
    D3DSurface *back = BackBuffer();
    D3DSurface *target;
    mD3DDevice->GetRenderTarget(0, &target);
    bool ret = target != back;
    if (target) {
        target->Release();
    }
    if (back) {
        back->Release();
    }
    return ret;
}

void DxRnd::CreateLargeQuad(int width, int height, LargeQuadRenderData &quadData) {
    int wsub = width - 1;
    int hsub = height - 1;
    D3DIndexBuffer *pIndexBuffer;

    BeginMemTrackObjectName(__FUNCTION__);
    HRESULT hr = mD3DDevice->CreateIndexBuffer(
        hsub * wsub * (sizeof(int) * 4), 0, D3DFMT_INDEX32, 0, &pIndexBuffer, nullptr
    );
    DX_ASSERT(hr, 0x2E3);
    EndMemTrackObjectName();

    // int[hsub][wsub][4] - 3D array?
    int ***iData;
    pIndexBuffer->Lock(0, 0, (void **)&iData, 0);
    for (uint i = 0; i < hsub; i++) {
        for (uint j = 0; j < wsub; j++) {
            int *cur = iData[i][j];
            cur[0] = i * width + j;
            cur[1] = i * width + j + 1;
            cur[2] = (i + 1) * width + j + 1;
            cur[3] = (i + 1) * width + j;
        }
    }
    pIndexBuffer->Unlock();

    D3DVertexBuffer *pVertexBuffer;
    BeginMemTrackObjectName(__FUNCTION__);
    UINT vLen = height * width * (sizeof(float) * 5);
    hr = mD3DDevice->CreateVertexBuffer(vLen, 0, 0, 0, &pVertexBuffer, nullptr);
    DX_ASSERT(hr, 0x2FB);
    EndMemTrackObjectName();

    // float[height][width][5] - 3D array?
    float ***vData;
    pVertexBuffer->Lock(0, vLen, (void **)&vData, 0);
    float invw = 1 / (float)width;
    float invh = 1 / (float)height;
    for (uint i = 0; i < height; i++) {
        for (uint j = 0; j < width; j++) {
            float *cur = vData[i][j];
            cur[0] = j;
            cur[1] = i;
            cur[2] = 0;
            cur[3] = (float)j * invh;
            cur[4] = (float)i * invw;
        }
    }
    pVertexBuffer->Unlock();

    quadData.mIndexBuffer = pIndexBuffer;
    quadData.mVertBuffer = pVertexBuffer;
    quadData.mWidth = width;
    quadData.mHeight = height;
}

void DxRnd::DrawLargeQuad(
    const LargeQuadRenderData &data, const Transform &tf, RndMat *mat, ShaderType s
) {
    RndMat *next = mat ? mat->NextPass() : nullptr;
    for (RndMat *it = mat; it != nullptr;) {
        RndShader::SelectConfig(it, s, false);
        mD3DDevice->SetIndices(static_cast<D3DIndexBuffer *>(data.mIndexBuffer));
        mD3DDevice->SetStreamSource(
            0, static_cast<D3DVertexBuffer *>(data.mVertBuffer), 0, 20
        );
        mD3DDevice->SetFVF(D3DFVF_TEX1 | D3DFVF_XYZ);
        TheShaderMgr.SetVConstant(kVShader_TransformList0, Hmx::Matrix4(tf));
        DxTex *tex = static_cast<DxTex *>(mat->DiffuseTex());
        mD3DDevice->SetTexture(16, tex->Tex());
        mD3DDevice->SetTexture(0, tex->Tex());
        mD3DDevice->DrawIndexedVertices(
            D3DPT_QUADLIST, 0, 0, (data.mHeight - 1) * (data.mWidth - 1) * 4
        );
        it = next;
        next = next ? next->NextPass() : nullptr;
    }
    mD3DDevice->SetIndices(nullptr);
    mD3DDevice->SetStreamSource(0, nullptr, 0, 0);
    mD3DDevice->SetTexture(16, nullptr);
}

void DxRnd::SetVertShaderTex(RndTex *tex, int i2) {
    DxTex *dxTex = static_cast<DxTex *>(tex);
    mD3DDevice->SetTexture(i2 + 0x10, dxTex ? dxTex->Tex() : nullptr);
}

void DxRnd::PreDeviceReset() {
    if (mQueryManager) {
        mQueryManager->ReleaseQueries();
    }
    FOREACH (it, mObjects) {
        (*it)->PreDeviceReset();
    }
    ReleaseAutoRelease();
}

void DxRnd::PostDeviceReset() {
    FOREACH (it, mObjects) {
        (*it)->PostDeviceReset();
    }
    MakeDrawTarget();
    InitRenderState();
}

D3DFORMAT DxRnd::D3DFormatForBitmap(const RndBitmap &bitmap) {
    D3DFORMAT fmt = D3DFMT_UNKNOWN;
    int order = bitmap.Order() & RndBitmap::kDXT_MASK;
    int bpp = bitmap.Bpp();

    switch (order) {
    case RndBitmap::kARGB: {
        switch (bpp) {
        case 4:
        case 8:
            fmt = D3DFMT_A8R8G8B8;
            break;
        case 0x10:
            fmt = D3DFMT_A1R5G5B5;
            break;
        case 0x18:
            fmt = D3DFMT_X8R8G8B8;
            break;
        case 0x20:
            fmt = D3DFMT_A8R8G8B8;
            break;
        default:
            MILO_FAIL("Invalid bpp: %d", bpp);
            break;
        }
    } break;
    case RndBitmap::kDXT1:
        fmt = D3DFMT_DXT1;
        break;
    case RndBitmap::kDXT3:
        fmt = D3DFMT_DXT3;
        break;
    case RndBitmap::kDXT5:
        fmt = D3DFMT_DXT5;
        break;
    case RndBitmap::kDXN:
        fmt = D3DFMT_DXN;
        break;
    default:
        MILO_FAIL("Invalid dxt format: %d", order);
        break;
    }
    MILO_ASSERT(fmt != D3DFMT_UNKNOWN, 999);
    return fmt;
}

int DxRnd::BitmapOrderForD3DFormat(D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_DXT1:
    case D3DFMT_LIN_DXT1:
        return RndBitmap::kDXT1;
    case D3DFMT_DXT3:
    case D3DFMT_LIN_DXT3:
        return RndBitmap::kDXT3;
    case D3DFMT_DXT5:
    case D3DFMT_LIN_DXT5:
        return RndBitmap::kDXT5;
    case D3DFMT_DXN:
    case D3DFMT_LIN_DXN:
        return RndBitmap::kDXN;
    default:
        return RndBitmap::kARGB;
    }
}

int D3DFORMAT_BitsPerPixel(D3DFORMAT fmt) {
    switch (fmt) {
    case D3DFMT_LIN_DXT1:
    case D3DFMT_DXT1:
        return 4;
    case D3DFMT_LIN_DXT3:
    case D3DFMT_LIN_DXT5:
    case D3DFMT_DXT3:
    case D3DFMT_DXT5:
    case D3DFMT_L8:
        return 8;
    case D3DFMT_LIN_A1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_LE_LIN_UYVY:
    case D3DFMT_LIN_D16:
    case D3DFMT_D16:
    case D3DFMT_LIN_X1R5G5B5:
    case D3DFMT_LIN_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_R5G6B5:
        return 16;
    case D3DFMT_LIN_A8R8G8B8:
    case D3DFMT_A8R8G8B8:
    case D3DFMT_A2R10G10B10:
    case D3DFMT_D24FS8:
    case D3DFMT_LIN_X8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case 0x28287EB2: // what is this?
    case D3DFMT_LIN_D24S8:
    case D3DFMT_D24S8:
        return 32;
    default:
        MILO_FAIL("Currently unsupported D3DFORMAT: %d", fmt);
        return 0;
    }
}

void DxRnd::ResetDevice() {
    PreDeviceReset();
    HRESULT res = mD3DDevice->Reset(&mPresentParams);
    DX_ASSERT(res, 0xD6);
    PostDeviceReset();
}

HRESULT DxRnd::GetDeviceCaps(D3DCAPS9 *cap) {
    return Direct3D::GetDeviceCaps(0, mDevType, cap);
}

void DxRnd::DrawSafeArea(float percent, bool widescreen, const Hmx::Color &color) {
    if (mShrinkToSafeArea) {
        percent *= 1.0526316f;
    }

    float realAspect = (float)mScreenHeight / (float)mScreenWidth;
    float targetAspect = widescreen ? 16.0f / 9.0f : 4.0f / 3.0f;
    float mult = targetAspect * realAspect;
    float set = (1.0f - percent) / 2.0f;

    Vector2 vec1(set + (1.0f - mult) / 2.0f, set);
    Vector2 vec2(1.0f - vec1.x, 1.0f - vec1.y);
    UtilDrawRect2D(vec1, vec2, color);
}
