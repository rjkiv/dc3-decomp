#pragma once
#include "rndobj/ShaderMgr.h"
#include "rndobj/ShaderProgram.h"
#include "xdk/D3D9.h"

// An DX9 node in a RndShaderMgr::ShaderTree.
// Contains vertex and pixel shaders.
class DxShader : public RndShaderProgram {
public:
    DxShader() : mVShader(0), mPShader(0), mCostMin(-1), mCostMax(-1), mPreCreated(0) {}
    virtual ~DxShader();
    virtual void Select(bool vertexOnly);
    virtual void Copy(const RndShaderProgram &src);
    virtual void EstimatedCost(float &min, float &max);
    virtual void SetShaders(D3DVertexShader *vsh, D3DPixelShader *psh);

    static void *operator new(unsigned int) { return TheShaderMgr.AllocShader(); }
    static void operator delete(void *) {}

protected:
    virtual RndShaderBuffer *NewBuffer(unsigned int numBufferBytes);
    virtual bool Compile(
        ShaderType shader,
        const ShaderOptions &opts,
        RndShaderBuffer *&vshBuff,
        RndShaderBuffer *&pshBuff
    );
    virtual void CreateVertexShader(RndShaderBuffer &vshBuff);
    virtual void CreatePixelShader(RndShaderBuffer &pshBuff, ShaderType shader);

    D3DVertexShader *mVShader; // 0x20
    D3DPixelShader *mPShader; // 0x24
    float mCostMin; // 0x28
    float mCostMax; // 0x2c
    bool mPreCreated; // 0x30
};
