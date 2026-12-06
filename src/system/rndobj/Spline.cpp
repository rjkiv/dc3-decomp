#include "rndobj/Spline.h"
#include "obj/Data.h"
#include "obj/Object.h"
#include "math/Rot.h"
#include "os/Debug.h"
#include "rndobj/Poll.h"
#include "rndobj/ShaderMgr.h"
#include "utl/BinStream.h"

#pragma region CtrlPoint

RndSpline::CtrlPoint::CtrlPoint()
    : mPos(Vector3::GetZero()), mRoll(0), mNew(1), mDirtyConstants(1),
      mA(Vector4::GetZero()), mB(Vector4::GetZero()), mC(Vector4::GetZero()),
      mD(Vector4::GetZero()) {}

void RndSpline::CtrlPoint::Save(BinStream &bs) const {
    bs << mPos;
    bs << mRoll;
}

void RndSpline::CtrlPoint::Load(BinStreamRev &d) {
    d >> mPos;
    d >> mRoll;
    mNew = false;
}

void RndSpline::CtrlPoint::Interp(const CtrlPoint &p1, const CtrlPoint &p2, float r) {
    ::Interp(p1.mPos, p2.mPos, r, mPos);
    ::Interp(p1.mRoll, p2.mRoll, r, mRoll);
}

#pragma endregion
#pragma region RndSpline

static const float kDefaultCtrlPointSpacing = 10;
static const float kDefaultPulseLength = 10;
static const float kDefaultPulseAmplitude = 10;
static const float kPulseMaxNormDist = 4;
static const float kTestPulseTPerFrame = 0.033333335f;

RndSpline::RndSpline()
    : mManual(false), mPulseLength(kDefaultPulseLength),
      mPulseAmplitude(kDefaultPulseAmplitude), mStartCtrlPoint(-1), mEndCtrlPoint(-1),
      mYOffset(0), mYPerCtrlPoint(kDefaultCtrlPointSpacing),
      mDeformedCtrlPointsDirtyStart(0), mDeformedCtrlPointsDirtyEnd(0), mPulse(0),
      mPulseT(-1000), mTestPulse(0) {}

BEGIN_HANDLERS(RndSpline)
    HANDLE(test_pulse, OnTestPulse)
    HANDLE(set_global_default, OnSetGlobalDefaultSpline)
    HANDLE(clear_global_default, OnClearGlobalDefaultSpline)
    HANDLE_SUPERCLASS(Hmx::Object)
END_HANDLERS

BEGIN_CUSTOM_PROPSYNC(RndSpline::CtrlPoint)
    SYNC_PROP(pos, o.mPos)
    SYNC_PROP_SET(roll, o.mRoll * RAD2DEG, o.mRoll = _val.Float() * DEG2RAD)
END_CUSTOM_PROPSYNC

BEGIN_PROPSYNCS(RndSpline)
    SYNC_PROP_MODIFY(ctrl_points, mPristineCtrlPoints, SyncPristineCtrlPoints())
    SYNC_PROP(manual, mManual)
    SYNC_PROP(pulse_length, mPulseLength)
    SYNC_PROP(pulse_amplitude, mPulseAmplitude)
    SYNC_PROP_SET(start_ctrl_point, mStartCtrlPoint, SetStartCtrlPoint(_val.Int()))
    SYNC_PROP_SET(end_ctrl_point, mEndCtrlPoint, SetEndCtrlPoint(_val.Int()))
    SYNC_PROP_SET(y_offset, mYOffset, mYOffset = _val.Float())
    SYNC_PROP_SET(
        y_per_ctrl_point, mYPerCtrlPoint, mYPerCtrlPoint = Max(_val.Float(), 0.1f)
    )
    SYNC_SUPERCLASS(Hmx::Object)
END_PROPSYNCS

BinStream &operator<<(BinStream &bs, const RndSpline::CtrlPoint &pt) {
    pt.Save(bs);
    return bs;
}

BEGIN_SAVES(RndSpline)
    SAVE_REVS(1, 0)
    SAVE_SUPERCLASS(RndPollable)
    bs << mPristineCtrlPoints;
    bs << mManual;
    bs << mPulseLength;
    bs << mPulseAmplitude;
    bs << mStartCtrlPoint;
    bs << mEndCtrlPoint;
    bs << mYOffset;
    bs << mYPerCtrlPoint;
    bs << (this == sGlobalDefaultSpline);
END_SAVES

BEGIN_COPYS(RndSpline)
    if (this != o) {
        COPY_SUPERCLASS(RndPollable)
        CREATE_COPY(RndSpline)
        BEGIN_COPYING_MEMBERS
            COPY_MEMBER(mPristineCtrlPoints)
            COPY_MEMBER(mManual)
            COPY_MEMBER(mPulseLength)
            COPY_MEMBER(mPulseAmplitude)
            COPY_MEMBER(mStartCtrlPoint)
            COPY_MEMBER(mEndCtrlPoint)
            COPY_MEMBER(mYOffset)
            COPY_MEMBER(mYPerCtrlPoint)
            SyncPristineCtrlPoints();
        END_COPYING_MEMBERS
    }
END_COPYS

BinStreamRev &operator>>(BinStreamRev &d, RndSpline::CtrlPoint &pt) {
    pt.Load(d);
    return d;
}

INIT_REVS(1, 0)

BEGIN_LOADS(RndSpline)
    LOAD_REVS(bs)
    ASSERT_REVS(1, 0)
    LOAD_SUPERCLASS(RndPollable)
    d >> mPristineCtrlPoints;
    d >> mManual;
    if (d.rev >= 1) {
        d >> mPulseLength;
        d >> mPulseAmplitude;
    }
    d >> mStartCtrlPoint;
    d >> mEndCtrlPoint;
    d >> mYOffset;
    d >> mYPerCtrlPoint;
    bool sync;
    d >> sync;
    if (sync) {
        sGlobalDefaultSpline = this;
    }
    SyncPristineCtrlPoints();
END_LOADS

void RndSpline::Poll() {
    if (mTestPulse && mPulse) {
        mPulseT += kTestPulseTPerFrame;
        if (mPulseT > (float)mPristineCtrlPoints.size()) {
            mTestPulse = false;
            mPulse = false;
            mPulseT = -1000;
        }
    }
}

void RndSpline::SetStartCtrlPoint(int idx) {
    if (idx != -1) {
        idx = Clamp(0, (int)mPristineCtrlPoints.size() - 2, idx);
    }
    if (idx != mStartCtrlPoint) {
        mStartCtrlPoint = idx;
        if (mStartCtrlPoint != -1) {
            if (mEndCtrlPoint != -1) {
                if (mEndCtrlPoint <= mStartCtrlPoint) {
                    mEndCtrlPoint = mStartCtrlPoint + 1;
                }
            }
        }
    }
}

void RndSpline::SetEndCtrlPoint(int idx) {
    if (idx != -1) {
        idx = Clamp(1, (int)mPristineCtrlPoints.size() - 1, idx);
    }
    if (idx != mEndCtrlPoint) {
        mEndCtrlPoint = idx;
        if (mEndCtrlPoint != -1) {
            if (mEndCtrlPoint <= mStartCtrlPoint) {
                mStartCtrlPoint = mEndCtrlPoint - 1;
            }
        }
    }
}

const RndSpline::CtrlPoint &RndSpline::GetDeformedCtrlPoint(int iIndex) const {
    MILO_ASSERT_RANGE(iIndex, 0, (int)mDeformedCtrlPoints.size(), 0x56);
    return mDeformedCtrlPoints[iIndex];
}

const RndSpline::CtrlPoint &RndSpline::GetDeformedCtrlPointOrDummy(int iIndex) const {
    MILO_ASSERT_RANGE_EQ(iIndex, -1, (int)(mDeformedCtrlPoints.size()) + 1, 0x2F7);
    if (iIndex == -1) {
        return mDummyStart;
    } else if (iIndex == (int)mDeformedCtrlPoints.size()) {
        return mDummyEnd1;
    } else if (iIndex == (int)mDeformedCtrlPoints.size() + 1) {
        return mDummyEnd2;
    } else {
        return mDeformedCtrlPoints[iIndex];
    }
}

void RndSpline::SyncDeformedDummyCtrlPoints(int iStartIndex, int iEndIndex) const {
    MILO_ASSERT_RANGE(iStartIndex, 0, (int)mDeformedCtrlPoints.size(), 0x2C5);
    MILO_ASSERT_RANGE(iEndIndex, 0, (int)mDeformedCtrlPoints.size(), 0x2C6);
    MILO_ASSERT(iStartIndex <= iEndIndex, 0x2C7);
    if (mDeformedCtrlPoints.size() >= 2) {
        if (mDeformedCtrlPointsDirtyStart && iStartIndex == 0) {
            CtrlPoint &cur = const_cast<RndSpline *>(this)->mDeformedCtrlPoints[0];
            CtrlPoint &next = const_cast<RndSpline *>(this)->mDeformedCtrlPoints[1];
            const_cast<RndSpline *>(this)->mDeformedCtrlPointsDirtyStart = false;
            Vector3 posDiff;
            Subtract(cur.mPos, next.mPos, posDiff);
            Add(cur.mPos, posDiff, const_cast<RndSpline *>(this)->mDummyStart.mPos);
            const_cast<RndSpline *>(this)->mDummyStart.mRoll = cur.mRoll;
            const_cast<RndSpline *>(this)->mDeformedCtrlPoints[0].mDirtyConstants = true;
        }
        int back = mDeformedCtrlPoints.size() - 1;
        if (mDeformedCtrlPointsDirtyEnd && iEndIndex >= back - 1) {
            CtrlPoint &last = const_cast<RndSpline *>(this)->mDeformedCtrlPoints[back];
            CtrlPoint &prev =
                const_cast<RndSpline *>(this)->mDeformedCtrlPoints[back - 1];
            const_cast<RndSpline *>(this)->mDeformedCtrlPointsDirtyEnd = false;
            Vector3 posDiff;
            Subtract(last.mPos, prev.mPos, posDiff);
            Add(last.mPos, posDiff, const_cast<RndSpline *>(this)->mDummyEnd1.mPos);
            const_cast<RndSpline *>(this)->mDummyEnd1.mRoll = last.mRoll;
            Subtract(mDummyEnd1.mPos, last.mPos, posDiff);
            Add(mDummyEnd1.mPos, posDiff, const_cast<RndSpline *>(this)->mDummyEnd2.mPos);
            const_cast<RndSpline *>(this)->mDummyEnd2.mRoll = mDummyEnd1.mRoll;
            const_cast<RndSpline *>(this)->mDeformedCtrlPoints[back - 1].mDirtyConstants =
                true;
            const_cast<RndSpline *>(this)->mDeformedCtrlPoints[back].mDirtyConstants =
                true;
        }
    }
}

void RndSpline::PrepareShader(float iYOffset, float iYPerCtrlPt) const {
    if (mDeformedCtrlPoints.size() >= 2) {
        int startCtrlPt = mStartCtrlPoint == -1 ? 0 : mStartCtrlPoint;
        int endCtrlPt =
            mEndCtrlPoint == -1 ? mPristineCtrlPoints.size() - 1 : mEndCtrlPoint;
        SyncDeformedCtrlPoints(startCtrlPt, endCtrlPt);
        MILO_ASSERT(((endCtrlPt - startCtrlPt) + 1) < kVShader_SplineMaxCtrlPoints, 0x1C1);
        int shaderConstant = kVShader_SplineCtrlPointStart;
        for (int i = startCtrlPt; i <= endCtrlPt; i++, shaderConstant += 4) {
            const CtrlPoint &pt = GetDeformedCtrlPoint(i);
            MILO_ASSERT(!pt.mDirtyConstants, 0x1CF);
            TheShaderMgr.SetVConstant((VShaderConstant)(shaderConstant), pt.mA);
            TheShaderMgr.SetVConstant((VShaderConstant)(shaderConstant + 1), pt.mB);
            TheShaderMgr.SetVConstant((VShaderConstant)(shaderConstant + 2), pt.mC);
            TheShaderMgr.SetVConstant((VShaderConstant)(shaderConstant + 3), pt.mD);
        }
        TheShaderMgr.SetVConstant(
            kVShader_SplineParams,
            Vector4(endCtrlPt - startCtrlPt, iYOffset, 1.0f / iYPerCtrlPt, 0)
        );
        if (mPulse) {
            TheShaderMgr.SetVConstant(
                kVShader_SplinePulseParams,
                Vector4(
                    mPulseT - startCtrlPt,
                    (mYPerCtrlPoint / mPulseLength) * 2.0f,
                    mPulseAmplitude,
                    0
                )
            );
        }
    }
}

DataNode RndSpline::OnTestPulse(DataArray *) {
    if (!mTestPulse) {
        mTestPulse = true;
        mPulse = true;
        mPulseT = -1;
    }
    return 0;
}

DataNode RndSpline::OnSetGlobalDefaultSpline(DataArray *) {
    sGlobalDefaultSpline = this;
    return 0;
}

DataNode RndSpline::OnClearGlobalDefaultSpline(DataArray *) {
    sGlobalDefaultSpline = nullptr;
    return 0;
}

#pragma endregion
