#pragma once
#include "char/CharIKHand.h"
#include "char/Character.h"
#include "rndobj/Trans.h"
#include "utl/MemMgr.h"

/** "Remedial foot skate ik, not yet ready for prime time." */
class CharIKFoot : public CharIKHand {
public:
    enum State {
        kFootFollow = 0x0000,
        kFootFrozen = 0x0001,
        kFootCatchup = 0x0002
    };

    // Hmx::Object
    virtual ~CharIKFoot();
    OBJ_CLASSNAME(CharIKFoot);
    OBJ_SET_TYPE(CharIKFoot);
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, Hmx::Object::CopyType);
    virtual void Load(BinStream &);
    // RndHighlightable
    virtual void Highlight() {}
    // CharPollable
    virtual void Poll();
    virtual void Enter();
    virtual void PollDeps(std::list<Hmx::Object *> &, std::list<Hmx::Object *> &);

    OBJ_MEM_OVERLOAD(0x1A)
    NEW_OBJ(CharIKFoot)
    REGISTER_OBJ(CharIKFoot)

    State GetState() const { return mState; }
    RndTransformable *GetData() const { return mData; }
    int GetDataIndex() const { return mDataIndex; }
    //  public: float GetDistanceBetweenDesiredPostionAndIK();

protected:
    CharIKFoot();

    void DoFSM(Character *, Transform &);

    ObjPtr<RndTransformable> mDummy; // 0xb0
    State mState; // 0xc4
    ObjPtr<RndTransformable> mData; // 0xc8
    int mDataIndex; // 0xdc
    Vector3 mFreezePos; // 0xe0
    float mLastDist; // 0xf0
    Transform mLastTrans; // 0xf4
};
