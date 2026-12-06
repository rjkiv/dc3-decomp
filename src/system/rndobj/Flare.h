#pragma once
#include "math/Geo.h"
#include "math/Vec.h"
#include "obj/Object.h"
#include "rndobj/Draw.h"
#include "rndobj/Mat.h"
#include "rndobj/Trans.h"
#include "utl/MemMgr.h"

class RndFlare : public RndTransformable, public RndDrawable {
public:
    // Hmx::Object
    virtual ~RndFlare();
    OBJ_CLASSNAME(Flare);
    OBJ_SET_TYPE(Flare);
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, CopyType);
    virtual void Load(BinStream &);
    virtual void Print();
    // RndDrawable
    virtual void Mats(std::list<class RndMat *> &, bool);
    virtual void DrawShowing();
    virtual void Highlight() { RndDrawable::Highlight(); }

    OBJ_MEM_OVERLOAD(0x18);
    NEW_OBJ(RndFlare)
    REGISTER_OBJ(RndFlare)

    void SetVisible(bool v) {
        SetTestDone();
        mVisible = v;
    }
    bool Visible() const { return mVisible; }
    void SetSizes(float x, float y) { mSizes.Set(x, y); }
    Vector2 &Sizes() { return mSizes; }
    const Vector2 &Sizes() const { return mSizes; }
    void SetMat(RndMat *mat);
    RndMat *Mat() const { return mMat; }
    void SetRange(float x, float y) { mRange.Set(x, y); }
    Vector2 &Range() { return mRange; }
    const Vector2 &Range() const { return mRange; }
    void SetSteps(int steps);
    int Steps() { return mSteps; }
    void SetPointTest(bool);
    bool PointTest() const { return mPointTest; }
    //  public: void SetAreaTest(bool);
    bool AreaTest() const { return mAreaTest; }
    void SetAreaVisible(int area) {
        mAreaVisible = area;
        SetTestDone();
    }
    void SetTestDone() { mTestDone = true; }
    const Hmx::Rect &Area() const { return mArea; }

protected:
    RndFlare();

    void CalcScale();
    Hmx::Rect &CalcRect(Vector2 &, float &);
    bool RectOffscreen(const Hmx::Rect &) const;

    bool mPointTest; // 0x100
    bool mAreaTest; // 0x101
    bool mVisible; // 0x102
    /** "Size of the flare" */
    Vector2 mSizes; // 0x104
    /** "Material to use for the flare" */
    ObjPtr<RndMat> mMat; // 0x10C
    /** "Range of the flare" */
    Vector2 mRange; // 0x120
    float mOffset; // 0x128
    /** "Steps for the flare". Ranges from 1 to 10000. */
    int mSteps; // 0x12c
    int mStep; // 0x130
    Hmx::Rect mArea; // 0x134
    float mAreaVisible; // 0x144
    bool mTestDone; // 0x148
    bool mLastDone; // 0x149
    Hmx::Matrix3 mCacheRot; // 0x14c
    Vector2 mCacheScale; // 0x17c
};
