#include "hamobj/HamRegulate.h"
#include "char/CharIKFoot.h"
#include "char/Character.h"
#include "char/Waypoint.h"
#include "math/Rot.h"
#include "math/Vec.inl"
#include "obj/Dir.h"
#include "obj/Object.h"
#include "obj/Task.h"
#include "rndobj/Poll.h"
#include "utl/Loader.h"

static const float kMaxSpeed = 4;
static const float kMaxTravel = 4;

HamRegulate::HamRegulate()
    : mWay(this), mMode(kModeNormal), mBeats(0), mPos(0, 0, 0), mAccumulator(0, 0, 0),
      mLastFrozenFeet(0), mMaxSpeed(kMaxSpeed), mLeftFoot(this), mRightFoot(this) {}

HamRegulate::~HamRegulate() {}

BEGIN_HANDLERS(HamRegulate)
    HANDLE_SUPERCLASS(RndPollable)
    HANDLE_SUPERCLASS(Hmx::Object)
END_HANDLERS

BEGIN_PROPSYNCS(HamRegulate)
    SYNC_PROP(left_foot, mLeftFoot)
    SYNC_PROP(right_foot, mRightFoot)
    SYNC_SUPERCLASS(Hmx::Object)
END_PROPSYNCS

BEGIN_SAVES(HamRegulate)
    SAVE_REVS(2, 0)
    SAVE_SUPERCLASS(Hmx::Object)
    bs << mLeftFoot;
    bs << mRightFoot;
END_SAVES

BEGIN_COPYS(HamRegulate)
    COPY_SUPERCLASS(Hmx::Object)
    CREATE_COPY(HamRegulate)
    BEGIN_COPYING_MEMBERS
        COPY_MEMBER(mLeftFoot)
        COPY_MEMBER(mRightFoot)
    END_COPYING_MEMBERS
END_COPYS

INIT_REVS(2, 0)

BEGIN_LOADS(HamRegulate)
    LOAD_REVS(bs)
    ASSERT_REVS(2, 0)
    LOAD_SUPERCLASS(Hmx::Object)
    if (d.rev > 1) {
        d >> mLeftFoot;
        d >> mRightFoot;
    }
END_LOADS

void HamRegulate::SetName(const char *name, ObjectDir *dir) {
    Hmx::Object::SetName(name, dir);
    mMe = dynamic_cast<Character *>(Dir());
}

void HamRegulate::Poll() {
    if (mWay && mMe && mMe->BoneServo()) {
        Vector3 pos(0, 0, 0);
        float ang = 0;
        Regulate(pos, ang);
        float f6 = Max(0.0f, TheTaskMgr.DeltaSeconds());
        Vector3 pos2(pos.x, pos.y, 0);
        int u4 = 0;
        float f5;
        if (!mMe->Teleported()) {
            f5 = Length(pos2);
            float mult = mMaxSpeed * f6;
            if (f5 > 0 && f5 > mult) {
                f5 = mult / f5;
                Scale(pos2, f5, pos2);
                f5 *= ang;
            } else {
                f5 = ang;
            }
            if (mLeftFoot && mRightFoot) {
                int right = mRightFoot->GetState() == CharIKFoot::kFootFrozen ? 2 : 0;
                int left = mLeftFoot->GetState() == CharIKFoot::kFootFrozen ? 1 : 0;
                u4 = right | left;
                if (u4 == 3) {
                    mAccumulator.Zero();
                    f5 = 0;
                    pos2.Zero();
                } else {
                    if ((mLastFrozenFeet ^ u4) & u4) {
                        mAccumulator.Zero();
                    }
                    Add(mAccumulator, pos2, pos);
                    if (LengthSquared(pos) > 16) {
                        f5 = 0;
                        pos2.Zero();
                    }
                    mAccumulator = pos;
                }
            }
        } else {
            f5 = ang;
        }
        mLastFrozenFeet = u4;
        Transform &xfm = mMe->DirtyLocalXfm();
        if (!TheLoadMgr.EditMode() || mMe->Teleported() || f6 != 0) {
            RotateAboutZ(xfm.m, f5, xfm.m);
            Add(xfm.v, pos2, xfm.v);
            mWay->Constrain(xfm);
        }
    }
}

void HamRegulate::Enter() {
    RegulateWay(nullptr, 0);
    mAccumulator.Zero();
    mLastFrozenFeet = 0;
}

void HamRegulate::PollDeps(
    std::list<Hmx::Object *> &changedBy, std::list<Hmx::Object *> &change
) {
    changedBy.push_back(mMe->BoneServo());
    change.push_back(mMe);
}

void HamRegulate::RegulateWay(Waypoint *way, float beats) {
    mWay = way;
    mBeats = beats;
    mPos.Zero();
    mMode = kModeNormal;
}

void HamRegulate::Regulate(Vector3 &dPos, float &dAng) {
    float f7;
    if (mBeats < 0) {
        if (mLeftFoot) {
            f7 = mLeftFoot->GetData()->LocalXfm().v.z;
        } else {
            f7 = 0;
        }
    } else {
        f7 = mBeats;
    }
    MaxEq(f7, 0.01f);
    f7 = 1 / f7;
    float f8 = Max(0.0f, TheTaskMgr.DeltaBeat());
    const Transform &myLocal = mMe->LocalXfm();
    if (mMode == kModePos) {
        if (mMe->Teleported()) {
            Subtract(mWay->WorldXfm().v, myLocal.v, dPos);
        } else {
            Subtract(mWay->WorldXfm().v, mPos, dPos);
            Scale(dPos, Min(1.0f, f8 * f7 * 1.1f), dPos);
        }
    } else {
        Transform ident;
        ident.Reset();
        mMe->BoneServo()->MoveToFacing(ident);
        FastInvert(ident, ident);
        Multiply(ident, myLocal, ident);
        float f10 = Clamp(0.0f, 1.0f, f7 * f8);
        dAng =
            -(mWay->LocalXfm().m.x.x * ident.m.x.y
              - mWay->LocalXfm().m.x.y * ident.m.x.x);
        Subtract(mWay->LocalXfm().v, ident.v, dPos);
        dAng *= f10;
        dPos *= f10;
    }
}
