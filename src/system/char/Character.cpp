#include "char/Character.h"
#include "CharInterest.h"
#include "Waypoint.h"
#include "char/CharEyes.h"
#include "char/CharPollable.h"
#include "char/CharServoBone.h"
#include "char/CharacterTest.h"
#include "char/CharUtl.h"
#include "char/Waypoint.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "math/Mtx.h"
#include "math/Plane.h"
#include "math/Sphere.h"
#include "math/Utl.h"
#include "obj/Data.h"
#include "obj/Dir.h"
#include "obj/Object.h"
#include "os/Debug.h"
#include "os/System.h"
#include "rndobj/Anim.h"
#include "rndobj/Cam.h"
#include "rndobj/Dir.h"
#include "rndobj/Draw.h"
#include "rndobj/Env.h"
#include "rndobj/Group.h"
#include "rndobj/Mesh.h"
#include "rndobj/Rnd.h"
#include "rndobj/Rnd_NG.h"
#include "rndobj/ShadowMap.h"
#include "rndobj/Trans.h"
#include "rndobj/Utl.h"
#include "utl/BinStream.h"
#include "utl/Loader.h"
#include "utl/MemMgr.h"
#include "utl/Std.h"
#include "utl/Symbol.h"

Character *Character::sCurrent;
Character *gCharMe;
int CharPollableSorter::sSearchID = 0;

#pragma region CharPollableSorter

bool CharPollableSorter::ChangedBy(Dep *d1, Dep *d2) {
    if (d1 == d2) {
        return false;
    } else {
        sSearchID++;
        mTarget = d1;
        return ChangedByRecurse(d2);
    }
}

bool CharPollableSorter::ChangedByRecurse(Dep *d) {
    if (!d)
        return false;
    else if (d == mTarget)
        return true;
    else if (d->searchID == sSearchID)
        return false;
    else {
        d->searchID = sSearchID;
        FOREACH (it, d->changedBy) {
            if (ChangedByRecurse(*it))
                return true;
        }
        return false;
    }
}

void CharPollableSorter::AddDeps(
    Dep *me, const std::list<Hmx::Object *> &odeps, std::list<Dep *> &toDo, bool changedBy
) {
    FOREACH (it, odeps) {
        Hmx::Object *cur = *it;
        if (cur) {
            Dep &mapDep = mDeps[cur];
            if (!mapDep.obj) {
                mapDep.obj = cur;
                toDo.push_back(&mapDep);
            }
            if (changedBy) {
                me->changedBy.push_back(&mapDep);
            } else {
                mapDep.changedBy.push_back(me);
            }
        }
    }
}

void CharPollableSorter::Sort(std::vector<RndPollable *> &polls) {
    std::vector<Dep *> deps;
    deps.reserve(polls.size());
    for (int i = polls.size() - 1, last = i; i >= 0; i--) {
        CharPollable *c = dynamic_cast<CharPollable *>(polls[i]);
        if (c) {
            Dep &dep = mDeps[c];
            dep.obj = c;
            dep.poll = c;
            deps.push_back(&dep);
        } else {
            polls[last--] = polls[i];
        }
    }
    if (deps.empty())
        return;
    else {
        std::sort(deps.begin(), deps.end(), CharPollableSorter::AlphaSort());
        std::list<Dep *> depList;
        for (int i = 0; i < deps.size(); i++)
            depList.push_back(deps[i]);
        while (!depList.empty()) {
            Dep *curDep = depList.front();
            depList.pop_front();
            CharPollable *c = dynamic_cast<CharPollable *>(curDep->obj);
            if (c) {
                std::list<Hmx::Object *> depList1;
                std::list<Hmx::Object *> depList2;
                c->PollDeps(depList1, depList2);
                AddDeps(curDep, depList1, depList, true);
                AddDeps(curDep, depList2, depList, false);
            }
            RndTransformable *t = dynamic_cast<RndTransformable *>(curDep->obj);
            if (t) {
                std::list<Hmx::Object *> tDepList;
                tDepList.push_back(t->TransParent());
                AddDeps(curDep, tDepList, depList, true);
            }
        }

        std::list<Dep *> otherDepList;
        for (int i = 0; i < deps.size(); i++) {
            Dep *curDep = deps[i];
            std::list<Dep *>::iterator it = otherDepList.begin();
            for (; it != otherDepList.end(); ++it) {
                if (ChangedBy(curDep, *it))
                    break;
            }
            otherDepList.insert(it, curDep);
        }

        int idx = 0;
        for (std::list<Dep *>::iterator it = otherDepList.begin();
             it != otherDepList.end();
             ++it) {
            polls[idx++] = (*it)->poll;
        }
    }
}

#pragma endregion

// declaration goes here because of the MEM_OVERLOAD showing .cpp
class ShadowBone : public RndTransformable {
public:
    ShadowBone() : mParent(this) {}

    RndTransformable *Parent() const { return mParent; }
    void SetParent(RndTransformable *parent) { mParent = parent; }

    MEM_OVERLOAD(ShadowBone, 0x29)
private:
    ObjPtr<RndTransformable> mParent; // 0x90
};

#pragma region Hmx::Object

Character::Character()
    : mLods(this), mLastLod(0), mForceLod(kLOD0), mShadow(this), mTranslucent(this),
      mDriver(0), mSelfShadow(0), mSpotCutout(0), mFloorShadow(1),
      mSphereBase(this, this), mBounding(Vector3(0, 0, 0), 0), mPollState(kCharCreated),
      mTest(new CharacterTest(this)), mFrozen(0), mDrawMode(kCharDrawAll), mTeleported(1),
      mOpaqueEnv(this), mProps(this), mDebugDrawInterestObjects(false) {}

Character::~Character() {
    UnhookShadow();
    delete mTest;
}

bool Character::Replace(ObjRef *from, Hmx::Object *to) {
    if (from == &mSphereBase) {
        Hmx::Object *obj = mSphereBase.SetObj(to);
        if (!obj) {
            mSphereBase = this;
        }
        return true;
    } else {
        return RndDir::Replace(from, to);
    }
}

BEGIN_HANDLERS(Character)
    HANDLE_ACTION(teleport, Teleport(_msg->Obj<Waypoint>(2)))
    HANDLE(play_clip, OnPlayClip)
    HANDLE_ACTION(calc_bounding_sphere, CalcBoundingSphere())
    HANDLE(copy_bounding_sphere, OnCopyBoundingSphere)
    HANDLE_ACTION(merge_draws, MergeDraws(_msg->Obj<Character>(2)))
    HANDLE_ACTION(find_interest_objects, FindInterestObjects(_msg->Obj<ObjectDir>(2)))
    HANDLE_ACTION(force_interest, SetFocusInterest(_msg->Obj<CharInterest>(2), 0))
    HANDLE_ACTION(force_interest_named, SetFocusInterest(_msg->Sym(2), 0))
    HANDLE_ACTION_IF_ELSE(
        enable_blink,
        _msg->Size() > 3,
        EnableBlinks(_msg->Int(2), _msg->Int(3)),
        EnableBlinks(_msg->Int(2), false)
    )
    HANDLE(list_interest_objects, OnGetCurrentInterests)
    HANDLE_MEMBER_PTR(mTest)
    HANDLE_SUPERCLASS(RndDir)
END_HANDLERS

BEGIN_CUSTOM_PROPSYNC(Character::Lod)
    SYNC_PROP(screen_size, o.mScreenSize)
    SYNC_PROP(opaque, o.mOpaque)
    SYNC_PROP(translucent, o.mTranslucent)
END_CUSTOM_PROPSYNC

BEGIN_PROPSYNCS(Character)
    SYNC_PROP_SET(
        sphere_base, mSphereBase.Ptr(), SetSphereBase(_val.Obj<RndTransformable>())
    )
    SYNC_PROP(lods, mLods)
    SYNC_PROP(force_lod, (int &)mForceLod)
    SYNC_PROP(translucent, mTranslucent)
    SYNC_PROP(self_shadow, mSelfShadow)
    SYNC_PROP(bounding, mBounding)
    SYNC_PROP(frozen, mFrozen)
    SYNC_PROP(shadow, mShadow)
    SYNC_PROP_SET(driver, mDriver, )
    SYNC_PROP_MODIFY(
        interest_to_force, mInterestToForce, SetFocusInterest(mInterestToForce, 0)
    )
    SYNC_PROP(showable_props, mProps)
    SYNC_PROP(debug_draw_interest_objects, mDebugDrawInterestObjects)
    SYNC_PROP(CharacterTesting, *mTest)
    SYNC_SUPERCLASS(RndDir)
END_PROPSYNCS

BinStream &operator<<(BinStream &bs, const Character::Lod &lod) {
    bs << lod.mScreenSize;
    bs << lod.mOpaque;
    bs << lod.mTranslucent;
    return bs;
}

BEGIN_SAVES(Character)
    SAVE_REVS(0x15, 0)
    SAVE_SUPERCLASS(RndDir)
    if (!IsProxy()) {
        bs << mLods;
        bs << mShadow;
        bs << mSelfShadow;
        ObjPtr<RndTransformable> ptr(this);
        ptr = mSphereBase;
        bs << ptr;
        bs << mBounding;
        bs << mFrozen;
        bs << mForceLod;
        bs << mTranslucent;
        bs << mProps;
    }
    mTest->Save(bs);
END_SAVES

BEGIN_COPYS(Character)
    COPY_SUPERCLASS(RndDir)
    CREATE_COPY(Character)
    BEGIN_COPYING_MEMBERS
        if (ty != kCopyFromMax) {
            COPY_MEMBER(mLastLod)
            COPY_MEMBER(mForceLod)
            COPY_MEMBER(mDriver)
            COPY_MEMBER(mSelfShadow)
            SetSphereBase(c->mSphereBase);
            COPY_MEMBER(mFrozen)
            COPY_MEMBER(mForceLod)
            COPY_MEMBER(mLods)
            COPY_MEMBER(mTranslucent)
            COPY_MEMBER(mShadow)
            COPY_MEMBER(mProps)
        }
    END_COPYING_MEMBERS
END_COPYS

INIT_REVS(0x15, 0)

void Character::PreLoad(BinStream &bs) {
    LOAD_REVS(bs)
    ASSERT_REVS(0x15, 0)
    if (d.rev > 1) {
        RndDir::PreLoad(bs);
        if (d.rev < 7) {
            SetRate(k1_fpb);
        }
    } else {
        int revToPush;
        d >> revToPush;
        if (revToPush > 3) {
            RndTransformable::Load(bs);
            RndDrawable::Load(bs);
        }
        ObjectDir::PreLoad(bs);
        bs.PushRev(revToPush, this);
    }
    PUSH_REVS(d);
}

void OldGroupLoad(DrawPtrVec &vec, BinStream &bs) {
    vec.clear();
    ObjPtr<RndGroup> group(vec.Owner());
    bs >> group;
    if (group) {
        vec.push_back(group);
    }
}

BinStreamRev &operator>>(BinStreamRev &d, Character::Lod &lod) {
    d >> lod.mScreenSize;
    if (d.rev < 6) {
        lod.mScreenSize *= (4.0f / 3.0f);
    }
    if (gCharMe) {
        d >> lod.mOpaque;
    } else if (d.rev < 0x12) {
        OldGroupLoad(lod.mOpaque, d);
        if (d.rev > 0xD) {
            OldGroupLoad(lod.mTranslucent, d);
        }
    } else {
        d >> lod.mOpaque;
        d >> lod.mTranslucent;
    }
    return d;
}

void Character::PostLoad(BinStream &bs) {
    POP_REVS(bs);
    if (d.rev > 1) {
        RndDir::PostLoad(d);
        if (d.rev < 4 || !IsProxy()) {
            if (d.rev < 9) {
                ObjVector<ObjVector<Lod> > lods(this);
                d >> lods;
                if (lods.size() != 0) {
                    mLods = lods[0];
                } else {
                    mLods.clear();
                }
            } else {
                d >> mLods;
            }
            if (d.rev < 0x12) {
                OldGroupLoad(mShadow, d);
            } else {
                d >> mShadow;
            }
            if (d.rev > 2) {
                d >> mSelfShadow;
            } else {
                mSelfShadow = false;
            }
            if (d.rev > 4) {
                ObjPtr<RndTransformable> t(this);
                d >> t;
                if (t) {
                    mSphereBase = t;
                } else {
                    mSphereBase = this;
                }
            } else {
                mSphereBase = this;
            }
            if (d.rev > 0xA) {
                d >> mBounding;
            } else {
                mBounding.Zero();
            }
            if (d.rev < 0xC) {
                if (mSphereBase == this) {
                    if (mBounding.radius == 0) {
                        if (GetSphere().radius != 0) {
                            Multiply(GetSphere(), mSphereBase->WorldXfm(), mBounding);
                        }
                    }
                }
            }
            if (d.rev > 0xC) {
                d >> mFrozen;
            }
            if (d.rev > 0xE) {
                d >> (int &)mForceLod;
            }
            if (d.rev > 0x10) {
                if (d.rev < 0x12) {
                    OldGroupLoad(mTranslucent, d);
                } else {
                    d >> mTranslucent;
                }
            }
            if (d.rev == 0x13 || d.rev == 0x14) {
                ObjPtrVec<RndGroup> vec(this);
                d >> vec;
            } else if (d.rev > 0x14) {
                d >> mProps;
            }
            if (d.rev > 9) {
                mTest->Load(d);
            }
        } else if (d.rev > 0xF) {
            mTest->Load(d);
        }
    } else {
        int otherRev = d.PopRev(this);
        ObjectDir::PostLoad(d);
        if (otherRev > 4) {
            d >> mEnv;
        }
        if (otherRev > 3) {
            gCharMe = otherRev < 6 ? this : nullptr;
            ObjVector<ObjVector<Character::Lod> > lods(this);
            d >> lods;
            if (lods.size() != 0) {
                mLods = lods[0];
            } else {
                mLods.clear();
            }
        } else {
            mLods.clear();
        }
        if (otherRev > 6) {
            if (d.rev < 0x12) {
                OldGroupLoad(mShadow, d);
            } else {
                d >> mShadow;
            }
        }
    }
    if (d.rev < 8) {
        float rad = GetSphere().radius;
        for (int i = 0; i < mLods.size(); i++) {
            Lod &lod = mLods[i];
            lod.mScreenSize /= rad;
        }
    }
}

#pragma endregion
#pragma region RndDrawable

void Character::UpdateSphere() {
    Sphere s78 = mBounding;
    Transform tf38;
    FastInvert(WorldXfm(), tf38);
    Transform tf68;
    Multiply(mSphereBase->WorldXfm(), tf38, tf68);
    FastInvert(tf68, tf68);
    Multiply(s78, tf68, s78);
    SetSphere(s78);
}

void Character::DrawShowing() {
    START_AUTO_TIMER("char_draw");
    if (mDebugDrawInterestObjects) {
        CharEyes *eyes = GetEyes();
        if (eyes) {
            eyes->Highlight();
        }
    }
    float screenSize = ComputeScreenSize(RndCam::Current());
    int lod;
    if (mForceLod < 0) {
        for (lod = 0; lod < (int)mLods.size() - 1; lod++) {
            float f1;
            if (lod < mLastLod) {
                f1 = 0.09f;
            } else {
                f1 = -0.09f;
            }
            if (screenSize >= (f1 + 1.0f) * mLods[lod].mScreenSize) {
                break;
            }
        }
    } else {
        lod = Clamp<int>(0, mLods.size() - 1, mForceLod);
    }
    bool shadows = mSelfShadow && TheRnd.DrawMode() == Rnd::kDrawNormal && lod <= 1
        && mDrawMode & kCharDrawOpaque;
    shadows = shadows && GetGfxMode() == kNewGfx && !TheNgRnd.Offscreen();
    if (shadows) {
        int lastMinLod = mForceLod;
        mForceLod = lod;
        RndShadowMap::PrepShadow(this, mEnv);
        mForceLod = lastMinLod;
    }
    DrawLod(lod);
    if (shadows) {
        RndShadowMap::EndShadow();
    }

    if (TheLoadMgr.EditMode() && TheRnd.DrawMode() == Rnd::kDrawNormal) {
        mTest->Draw();
    }
    static DataNode &n = DataVariable("character.show_name");
    if (n.Int()) {
        static Symbol crowd("crowd");
        if (Type() == crowd) {
            return;
        }
        RndTransformable *headTrans = CharUtlFindBoneTrans("bone_head", this);
        if (headTrans) {
            Vector3 v = headTrans->WorldXfm().v;
            static float offset = 6;
            v.z += offset;
            Hmx::Color white(1, 1, 1);
            Vector2 pos;
            RndCam::Current()->WorldToScreen(v, pos);
            pos.x *= TheRnd.Width();
            pos.y *= TheRnd.Height();
            Vector2 &drawPos = TheRnd.DrawString(Name(), pos, white, false);
            pos.x = pos.x - (drawPos.x - pos.x) / 2;
            TheRnd.DrawString(Name(), pos, white, true);
        }
    }
}

void Character::DrawShadow(const Transform &light, float zOffset) {
    if (Showing() && !mShadow.empty()) {
        Vector3 myWorldVec = WorldXfm().v;
        Plane shadowPlane;
        shadowPlane.Set(myWorldVec, Vector3(0, 0, 1));
        shadowPlane.d += zOffset;
        // shadowPlane.a = 0;
        // shadowPlane.b = 0;
        // shadowPlane.c = 1;
        // shadowPlane.d = shadowPlane.Dot(myWorldVec);
        // shadowPlane.d = -shadowPlane.d;
        MILO_ASSERT(GetGfxMode() == kOldGfx, 0x2E7);
        Transform invLight;
        Transpose(light, invLight);
        Plane p;
        Multiply(shadowPlane, invLight, p);
        Transform planeLight;
        planeLight.m.Set(1, -p.a / p.b, 0, 0, 0, 0, 0, -p.c / p.b, 1);
        planeLight.v.Set(0, -p.d / p.b, 0);
        Transform worldToShadow;
        Multiply(invLight, planeLight, worldToShadow);
        Multiply(worldToShadow, light, worldToShadow);
        for (int i = 0; i < mShadowBones.size(); i++) {
            ShadowBone *cur = mShadowBones[i];
            Multiply(cur->Parent()->WorldXfm(), worldToShadow, cur->DirtyLocalXfm());
        }
        mShadow.Draw();
    }
}

RndDrawable *Character::CollideShowing(const Segment &s, float &fl, Plane &pl) {
    Vector3 v70;
    RndDrawable *ret = nullptr;
    Segment mySegment = s;
    fl = 1;
    if (mLastLod >= 0 && mLastLod < mLods.size()) {
        RndDrawable *lodShowing = mLods[mLastLod].mOpaque.CollideShowing(s, v70.x, pl);
        if (lodShowing) {
            if (IsProxy()) {
                fl = v70.x;
                return this;
            }
            ret = lodShowing;
            float oldX = v70.x;
            Interp(mySegment.start, mySegment.end, v70.x, mySegment.end);
            fl *= oldX;
        }
    }
    RndDrawable *rndDirShowing = RndDir::CollideShowing(mySegment, v70.x, pl);
    if (rndDirShowing) {
        fl *= v70.x;
        ret = rndDirShowing;
    }
    return ret;
}

#pragma endregion
#pragma region RndPollable

void Character::Poll() {
    START_AUTO_TIMER("char_poll");
    AutoSetCurrentCharacter scope(this);
    if (mFrozen)
        return;
    else {
        if (TheLoadMgr.EditMode()) {
            mTest->Poll();
        }
        RndDir::Poll();
        if (Showing()) {
            mTeleported = false;
        }
        mPollState = kCharPolled;
    }
}

void Character::Enter() {
    AutoSetCurrentCharacter scope(this);
    mFrozen = false;
    mPollState = kCharEntered;
    mForceLod = kLODPerFrame;
    mLastLod = 0;
    mTeleported = true;
    mInterestToForce = Symbol();
    RndDir::Enter();
}

void Character::Exit() {
    AutoSetCurrentCharacter scope(this);
    mPollState = kCharExited;
    RndDir::Exit();
}

#pragma endregion
#pragma region ObjectDir

void Character::SyncObjects() {
    mPollState = kCharSyncObject;
    RndMesh *mesh = Find<RndMesh>("bone_pelvis.mesh", false);
    if (mesh) {
        ConvertBonesToTranses(this, false);
    }
    RndDir::SyncObjects();
    if (!IsSubDir()) {
        RemoveFromDraws(mTranslucent);
        for (int i = 0; i < mLods.size(); i++) {
            RemoveFromDraws(mLods[i].mOpaque);
            RemoveFromDraws(mLods[i].mTranslucent);
        }
        SyncShadow();
        CharPollableSorter sorter;
        sorter.Sort(mPolls);
    }
}

void Character::AddedObject(Hmx::Object *o) {
    if (dynamic_cast<CharPollable *>(o)) {
        CharDriver *driver = dynamic_cast<CharDriver *>(o);
        if (driver) {
            if (streq(driver->Name(), "main.drv")) {
                mDriver = driver;
            }
        }
    }
    ObjectDir::AddedObject(o);
}

void Character::RemovingObject(Hmx::Object *o) {
    if (o == mDriver) {
        mDriver = nullptr;
    }
    RndDir::RemovingObject(o);
}

#pragma endregion
#pragma region Character Virtual Methods

void Character::CollideListSubParts(
    const Segment &s, std::list<RndDrawable::Collision> &c
) {
    if (mLastLod >= 0 && mLastLod < mLods.size()) {
        mLods[mLastLod].mOpaque.CollideList(s, c);
    }
    RndDir::CollideListSubParts(s, c);
}

void Character::Teleport(Waypoint *wp) {
    if (wp) {
        Transform worldXfm = wp->WorldXfm();
        Normalize(worldXfm.m, worldXfm.m);
        SetLocalXfm(worldXfm);
    }
    if (BoneServo()) {
        BoneServo()->Regulate(wp);
    }
    mTeleported = true;
}

void Character::CalcBoundingSphere() {
    Transform tf50(LocalXfm());
    DirtyLocalXfm().Reset();
    mBounding.Zero();
    static const char *boneNames[5] = { "bone_head.mesh",
                                        "bone_R-ankle.mesh",
                                        "bone_L-ankle.mesh",
                                        "bone_R-toe.mesh",
                                        "bone_L-toe.mesh" };
    for (int i = 0; i < 5; i++) {
        RndTransformable *t = Find<RndTransformable>(boneNames[i], false);
        if (t) {
            mBounding.GrowToContain(Sphere(t->WorldXfm().v, 0.1f));
        }
    }

    RndTransformable *transLClavicle = CharUtlFindBoneTrans("bone_L-clavicle", this);
    if (transLClavicle) {
        RndTransformable *transLHand = CharUtlFindBoneTrans("bone_L-hand", this);
        if (transLHand) {
            Vector3 vClavicle = transLClavicle->WorldXfm().v;
            float dist = Distance(vClavicle, transLHand->WorldXfm().v);
            vClavicle.z += dist;
            mBounding.GrowToContain(Sphere(vClavicle, dist / 2.0f));
        }
    }
    RndTransformable *transRClavicle = CharUtlFindBoneTrans("bone_R-clavicle", this);
    if (transRClavicle) {
        RndTransformable *transRHand = CharUtlFindBoneTrans("bone_R-hand", this);
        if (transRHand) {
            Vector3 vClavicle = transRClavicle->WorldXfm().v;
            float dist = Distance(vClavicle, transRHand->WorldXfm().v);
            vClavicle.z += dist;
            mBounding.GrowToContain(Sphere(vClavicle, dist / 2.0f));
        }
    }
    if (mBounding.radius == 0) {
        for (ObjDirItr<RndTransformable> it(this, true); it != nullptr; ++it) {
            if (strneq(it->Name(), "bone_", 5) || strneq(it->Name(), "spot_", 5)) {
                mBounding.GrowToContain(Sphere(it->WorldXfm().v, 0.1f));
            }
            RndMesh *mesh = dynamic_cast<RndMesh *>(&*it);
            if (mesh && mesh->Showing()) {
                for (int i = 0; i < mesh->Verts().size(); i++) {
                    Vector3 vec = mesh->SkinVertex(mesh->Verts(i), nullptr);
                    mBounding.GrowToContain(Sphere(vec, 0.001f));
                }
            }
        }
    }
    UpdateSphere();
    DirtyLocalXfm() = tf50;
}

bool Character::MakeWorldSphere(Sphere &s, bool b) {
    if (GetSphere().radius) {
        Multiply(GetSphere(), mSphereBase->WorldXfm(), s);
        return true;
    } else
        return false;
}

float Character::ComputeScreenSize(RndCam *cam) {
    Sphere sphere;
    MakeWorldSphere(sphere, false);
    if (cam && sphere > cam->WorldFrustum()) {
        return 0;
    } else {
        sphere.radius = 1.0f;
        if (cam)
            return cam->CalcScreenHeight(sphere);
        else
            return 1;
    }
}

void Character::DrawOpaque() {
    FOREACH (it, mDraws) {
        (*it)->Draw();
    }
    Lod *lod = mLods.size() != 0 ? &mLods[mLastLod] : nullptr;
    if (lod) {
        lod->mOpaque.Draw();
    }
}

void Character::DrawTranslucent() {
    mTranslucent.Draw();
    Lod *lod = mLods.size() != 0 ? &mLods[mLastLod] : nullptr;
    if (lod) {
        lod->mTranslucent.Draw();
    }
}

CharEyes *Character::GetEyes() { return Find<CharEyes>("CharEyes.eyes", false); }

bool Character::SetFocusInterest(CharInterest *interest, int i) {
    CharEyes *eyes = GetEyes();
    return eyes ? eyes->SetFocusInterest(interest, i) : false;
}

void Character::SetInterestFilterFlags(int i) {
    CharEyes *eyes = GetEyes();
    if (eyes) {
        eyes->SetInterestFilterFlags(i);
    }
}

void Character::ClearInterestFilterFlags() {
    CharEyes *eyes = GetEyes();
    if (eyes) {
        eyes->ClearInterestFilterFlags();
    }
}

#pragma endregion
#pragma region Character Methods

void Character::Init() { Character::Register(); }
void Character::Terminate() {}

ShadowBone *Character::AddShadowBone(RndTransformable *trans) {
    if (!trans)
        return 0;
    else {
        for (int i = 0; i < mShadowBones.size(); i++) {
            if (mShadowBones[i]->Parent() == trans)
                return mShadowBones[i];
        }
        mShadowBones.push_back(new ShadowBone());
        mShadowBones.back()->SetParent(trans);
        return mShadowBones.back();
    }
}

void Character::ForceBlink() {
    CharEyes *eyes = GetEyes();
    if (eyes)
        eyes->ForceBlink();
}

void Character::EnableBlinks(bool b1, bool b2) {
    CharEyes *eyes = GetEyes();
    if (eyes)
        eyes->SetEnableBlinks(b1, b2);
}

void Character::SetDebugDrawInterestObjects(bool b) { mDebugDrawInterestObjects = b; }

CharServoBone *Character::BoneServo() {
    if (mDriver)
        return dynamic_cast<CharServoBone *>(mDriver->Bones());
    else
        return nullptr;
}

DataNode Character::OnCopyBoundingSphere(DataArray *da) {
    Character *c = da->Obj<Character>(2);
    if (c)
        CopyBoundingSphere(c);
    return 0;
}

void Character::MergeDraws(const Character *c) {
    MILO_ASSERT(c, 0x57D);
    int numLods = Max<int>(c->mLods.size(), mLods.size());
    mLods.resize(numLods);
    for (int i = 0; i < c->mLods.size(); i++) {
        mLods[i].mOpaque.merge(c->mLods[i].mOpaque);
        mLods[i].mTranslucent.merge(c->mLods[i].mTranslucent);
    }
    mTranslucent.merge(c->mTranslucent);
    mShadow.merge(c->mShadow);
    mProps.merge(c->mProps);
}

void Character::SetInterestObjects(
    const ObjPtrList<CharInterest> &interests, ObjectDir *dir
) {
    CharEyes *eyes = GetEyes();
    if (eyes) {
        eyes->ClearAllInterestObjects();
        FOREACH (it, interests) {
            if (ValidateInterest(*it, dir ? dir : (*it)->Dir()))
                eyes->AddInterestObject(*it);
        }
    }
}

bool Character::SetFocusInterest(Symbol s, int iii) {
    CharEyes *eyes = GetEyes();
    if (eyes) {
        CharInterest *interest = nullptr;
        for (int i = 0; i < eyes->NumInterests(); i++) {
            if (s == eyes->GetInterest(i)->Name()) {
                interest = eyes->GetInterest(i);
                break;
            }
        }
        if (!s.Null() && !interest) {
            MILO_NOTIFY("Couldn't find interest named %s to force on %s", s.Str(), Name());
        }
        return SetFocusInterest(interest, iii);
    } else
        return false;
}

void Character::SetSphereBase(RndTransformable *trans) {
    if (!trans)
        trans = this;
    Sphere s18;
    MakeWorldSphere(s18, false);
    MultiplyTranspose(s18.center, trans->WorldXfm(), s18.center);
    SetSphere(s18);
    mSphereBase = trans;
}

void Character::CopyBoundingSphere(Character *c) {
    MILO_ASSERT(c, 0x46D);
    SetSphere(c->GetSphere());
    mBounding = c->mBounding;
    SetSphereBase(c->mSphereBase);
}

void Character::RemoveFromDraws(DrawPtrVec &vec) {
    FOREACH (it, vec) {
        RndDrawable *cur = *it;
        VectorRemove(mDraws, cur);
    }
}

DataNode Character::OnPlayClip(DataArray *msg) {
    if (mDriver) {
        int playint = msg->Size() > 3 ? msg->Int(3) : 4;
        MILO_ASSERT(msg->Size()<=4, 0x5CF);
        return mDriver->Play(msg->Node(2), playint, -1, kHugeFloat, 0) != nullptr;
    } else
        return 0;
}

DataNode Character::OnGetCurrentInterests(DataArray *da) {
    int size = 0;
    CharEyes *eyes = GetEyes();
    if (eyes)
        size = eyes->NumInterests();
    DataArrayPtr ptr;
    ptr->Resize(size + 1);
    ptr->Node(0) = Symbol();
    for (int i = 0; i < size; i++) {
        ptr->Node(i + 1) = Symbol(eyes->GetInterest(i)->Name());
    }
    return ptr;
}

void Character::DrawLodOrShadow(int lod, DrawMode drawMode) {
    mPollState = (PollState)5;
    mLastLod = Clamp<int>(0, mLods.size() - 1, lod);
    if (drawMode == 4) {
        if (mShadow.size() != 0) {
            mShadow.Draw();
        } else {
            DrawOpaque();
        }
    } else {
        if (drawMode & 1) {
            RndEnvironTracker tracker(mEnv, &WorldXfm().v);
            DrawOpaque();
            if (drawMode == 1) {
                mOpaqueEnv = RndEnviron::Current();
                mOpaquePos = RndEnviron::CurrentPos();
            }
        }
        if (drawMode & 2) {
            if (drawMode == 2) {
                RndEnvironTracker tracker(mOpaqueEnv, mOpaquePos);
                DrawTranslucent();
            } else {
                DrawTranslucent();
            }
        }
    }
}

void Character::DrawLod(int lod) {
    unsigned char drawMode = mDrawMode & 1;
    if (TheRnd.DrawMode() != Rnd::kDrawOcclusion
        && (TheRnd.DrawMode() != Rnd::kDrawExtrude || (mSpotCutout && drawMode))
        && (TheRnd.DrawMode() != Rnd::kDrawShadowColor || mFloorShadow && drawMode)) {
        bool cond = TheRnd.DrawMode() == Rnd::kDrawExtrude
            || TheRnd.DrawMode() == Rnd::kDrawShadowColor
            || TheRnd.DrawMode() == Rnd::kDrawShadowDepth;
        DrawLodOrShadow(lod, cond ? (DrawMode)4 : mDrawMode);
    }
}

void Character::FindInterestObjects(ObjectDir *dir) {
    if (dir) {
        Timer timer;
        timer.Restart();
        CharEyes *eyes = GetEyes();
        if (eyes) {
            eyes->ClearAllInterestObjects();
            for (ObjDirItr<CharInterest> it(dir, true); it != nullptr; ++it) {
                if (ValidateInterest(it, dir)) {
                    eyes->AddInterestObject(it);
                }
            }
            for (ObjDirItr<Character> it(dir, true); it != nullptr; ++it) {
                if (!streq(it->Name(), Name())) {
                    for (ObjDirItr<CharInterest> it2(it, true); it2 != nullptr; ++it2) {
                        if (ValidateInterest(it2, it)) {
                            eyes->AddInterestObject(it2);
                        }
                    }
                }
            }
        }
    }
}

void Character::UnhookShadow() {
    for (int i = 0; i < mShadowBones.size(); i++) {
        ShadowBone *cur = mShadowBones[i];
        cur->ReplaceRefs(cur->Parent());
    }
    DeleteAll(mShadowBones);
}

void Character::SyncShadow() {
    UnhookShadow();
    if (!mShadow.empty() && GetGfxMode() == kOldGfx) {
        FOREACH (it, mShadow) {
            RndDrawable *cur = *it;
            RndMesh *mesh = dynamic_cast<RndMesh *>(cur);
            if (mesh) {
                if (mesh->NumBones() != 0) {
                    for (int i = 0; i < mesh->NumBones(); i++) {
                        mesh->SetBone(i, AddShadowBone(mesh->Bone(i)), false);
                    }
                } else {
                    mesh->SetTransParent(AddShadowBone(mesh->TransParent()), false);
                }
            }
        }
    }
}
