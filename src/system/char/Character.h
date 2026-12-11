#pragma once
#include "char/CharDriver.h"
#include "char/CharServoBone.h"
#include "math/Sphere.h"
#include "obj/Data.h"
#include "obj/Dir.h"
#include "obj/Object.h"
#include "rndobj/Dir.h"
#include "rndobj/Draw.h"
#include "rndobj/Env.h"
#include "rndobj/Trans.h"
#include "utl/MemMgr.h"

class Waypoint;
class CharEyes;
class CharInterest;
class CharacterTest;
class ShadowBone;

enum LODType {
    kLODPerFrame = -1,
    kLOD0 = 0,
    kLOD1 = 1,
    kLOD2 = 2,
    kNumLods = 3
};

class Character : public RndDir {
public:
    struct Lod {
        Lod(Hmx::Object *owner) : mScreenSize(0), mOpaque(owner), mTranslucent(owner) {}
        float ScreenSize() const { return mScreenSize; }
        void SetScreenSize(float size) { mScreenSize = size; }

        /** "when the unit sphere centered on the bounding sphere
            is smaller than this screen height fraction,
            it will draw the next lod". Ranges from 0 to 10000. */
        float mScreenSize; // 0x0
        /** "Opaque drawables to show at this LOD.
            Drawables not in any lod group will be drawn at every LOD" */
        DrawPtrVec mOpaque; // 0x4
        /** "Translucent drawables to show at this LOD.
            Drawables in it are guaranteed to be drawn last." */
        DrawPtrVec mTranslucent; // 0x20
    };

    enum DrawMode {
        kCharDrawNone = 0,
        kCharDrawOpaque = 1,
        kCharDrawTranslucent = 2,
        kCharDrawAll = 3,
        kCharDrawShadow = 4,
        kCharDrawOpaqueOrShadow = 5,
    };
    enum PollState {
        kCharCreated = 0,
        kCharSyncObject = 1,
        kCharEntered = 2,
        kCharPolled = 3,
        kCharExited = 4,
        kCharDrawn = 5
    };

    Character();
    // Hmx::Object
    virtual ~Character();
    virtual bool Replace(ObjRef *, Hmx::Object *);
    OBJ_CLASSNAME(Character);
    OBJ_SET_TYPE(Character);
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, CopyType);
    virtual void PreSave(BinStream &) { UnhookShadow(); }
    virtual void PreLoad(BinStream &);
    virtual void PostLoad(BinStream &);
    // RndDrawable
    virtual void UpdateSphere();
    virtual bool MakeWorldSphere(Sphere &, bool);
    virtual void DrawShowing();
    virtual void DrawShadow(const Transform &, float);
    virtual RndDrawable *CollideShowing(const Segment &, float &, Plane &);
    // RndPollable
    virtual void Poll();
    virtual void Enter();
    virtual void Exit();
    // ObjectDir
    virtual void SyncObjects();
    virtual void
    CollideListSubParts(const Segment &, std::list<RndDrawable::Collision> &);

    virtual void Teleport(Waypoint *w);
    /** "Calculates a new bounding sphere" */
    virtual void CalcBoundingSphere();
    virtual float ComputeScreenSize(RndCam *cam);
    virtual void DrawOpaque();
    virtual void DrawTranslucent();
    virtual CharEyes *GetEyes();
    virtual bool ValidateInterest(CharInterest *interest, ObjectDir *containingDir) {
        return true;
    }
    virtual bool SetFocusInterest(CharInterest *interest, int priorityClass);
    virtual void SetInterestFilterFlags(int flags);
    virtual void ClearInterestFilterFlags();

    OBJ_MEM_OVERLOAD(0x57)
    NEW_OBJ(Character)
    REGISTER_OBJ(Character)

    PollState GetPollState() const { return mPollState; }
    void DrawLod(int lod);
    void SetDrawMode(DrawMode m) { mDrawMode = m; }
    void SetSphereBase(RndTransformable *t);
    //  public: void RepointSphereBase(ObjectDir*);
    void SetForceLod(int lod) { mForceLod = lod; }
    int GetForceLod() const { return mForceLod; }
    int GetLod() const { return mLastLod; }
    void SetSelfShadow(bool selfshadow) { mSelfShadow = selfshadow; }
    bool SelfShadow() const { return mSelfShadow; }
    void SetSpotCutout(bool cutout) { mSpotCutout = cutout; }
    bool SpotCutout() const { return mSpotCutout; }
    void SetFloorShadow(bool shadow) { mFloorShadow = shadow; }
    bool FloorShadow() const { return mFloorShadow; }
    ObjVector<Lod> &Lods() { return mLods; }
    CharDriver *Driver() const { return mDriver; }
    CharServoBone *BoneServo();
    bool Teleported() const { return mTeleported; }
    void SetTeleport(bool t) { mTeleported = t; }
    void SetFreeze(bool freeze) { mFrozen = freeze; }
    const Sphere &Bounding() const { return mBounding; }
    void DrawLodOrShadow(int lod, DrawMode mode);
    void FindInterestObjects(ObjectDir *dir);
    void SetInterestObjects(
        const ObjPtrList<CharInterest> &interests, ObjectDir *containingDir
    );
    //  public: void AddInterestObjects(const ObjPtrList<CharInterest>&, ObjectDir*);
    void SetDebugDrawInterestObjects(bool b);
    bool GetDebugDrawInterestObjects() const { return mDebugDrawInterestObjects; }
    bool SetFocusInterest(Symbol interestName, int priorityClass);
    void ForceBlink();
    void EnableBlinks(bool enable, bool interrupt);
    //  public: void RemoveFromPoll(RndPollable*);
    void CopyBoundingSphere(Character *c);
    void MergeDraws(const Character *c);

    static void Init();
    static void Terminate();
    static Character *Current() { return sCurrent; }
    static void SetCurrent(Character *c) { sCurrent = c; }

protected:
    virtual void AddedObject(Hmx::Object *);
    virtual void RemovingObject(Hmx::Object *);

    static Character *sCurrent;

    // protected: void DrawShadowBuffer();
    ShadowBone *AddShadowBone(RndTransformable *b);
    void SyncShadow();
    void UnhookShadow();
    void RemoveFromDraws(DrawPtrVec &l);
    DataNode OnPlayClip(DataArray *);
    DataNode OnCopyBoundingSphere(DataArray *);
    DataNode OnGetCurrentInterests(DataArray *);

    ObjVector<Lod> mLods; // 0x1fc
    int mLastLod; // 0x20c
    /** "Forces LOD, kLODPerFrame is normal behavior of picking per frame,
        the others force the lod (0 is highest res lod, 2 is lowest res lod)" */
    int mForceLod; // 0x210
    /** "Group containing shadow geometry" */
    DrawPtrVec mShadow; // 0x214
    /** "translucent objects to show independent of lod.
        Drawables in it are guaranteed to be drawn last." */
    DrawPtrVec mTranslucent; // 0x230
    CharDriver *mDriver; // 0x24c
    /** "Whether this character should be self-shadowed." */
    bool mSelfShadow; // 0x250
    bool mSpotCutout; // 0x251
    bool mFloorShadow; // 0x252
    /** "Base for bounding sphere, such as bone_pelvis.mesh" */
    ObjOwnerPtr<RndTransformable> mSphereBase; // 0x254
    /** "bounding sphere for the character, fixed" */
    Sphere mBounding; // 0x268
    std::vector<ShadowBone *> mShadowBones; // 0x27c
    PollState mPollState; // 0x288
    /** "Test Character by animating it" */
    CharacterTest *mTest; // 0x28c
    /** "if true, is frozen in place, no polling happens" */
    bool mFrozen; // 0x290
    DrawMode mDrawMode; // 0x294
    bool mTeleported; // 0x298
    /** "select an interest object here and select 'force_interest' below
        to force the character to look at it." */
    Symbol mInterestToForce; // 0x29c
    ObjPtr<RndEnviron> mOpaqueEnv; // 0x2a0
    const Vector3 *mOpaquePos; // 0x2b4
    /** "Props to show and hide for cut scenes" */
    DrawPtrVec mProps; // 0x2b8
    bool mDebugDrawInterestObjects; // 0x2d4
};

struct AutoSetCurrentCharacter {
    AutoSetCurrentCharacter(Character *c) : mOld(Character::Current()) {
        Character::SetCurrent(c);
    }

    ~AutoSetCurrentCharacter() { Character::SetCurrent(mOld); }

    Character *mOld;
};
