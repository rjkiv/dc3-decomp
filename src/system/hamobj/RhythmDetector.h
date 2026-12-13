#pragma once
#include "MoveMgr.h"
#include "gesture/BaseSkeleton.h"
#include "gesture/Skeleton.h"
#include "math/Vec.h"
#include "obj/Object.h"
#include "rndobj/Poll.h"
#include "utl/MemMgr.h"
#include "utl/DebugGraph.h"
#include "gesture/GestureMgr.h"
#include <vector>

// size 0xc44
/** "An object that performs rhythmic analysis on Kinect input." */
class RhythmDetector : public RndPollable, public SkeletonCallback {
public:
    struct Frame {
        float mBeat; // 0x0
        std::vector<Vector3> mJointVelocities; // 0x4
    };

    struct RecordData {
        float mStartBeat; // 0x0 - window start
        float mEndBeat; // 0x4 - window end
        float mStartSeconds; // 0x8
        float mEndSeconds; // 0xc
        float mRating; // 0x10
        float unk14; // 0x14
        bool mFinalized; // 0x18
        std::vector<Frame> mFrameData; // 0x1c
    };

    // Hmx::Object
    virtual ~RhythmDetector();
    OBJ_CLASSNAME(RhythmDetector);
    OBJ_SET_TYPE(RhythmDetector);
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, Hmx::Object::CopyType);
    virtual void Load(BinStream &);
    // RndPollable
    virtual void Poll();
    virtual void Enter();
    virtual void Exit() { RndPollable::Exit(); }

    OBJ_MEM_OVERLOAD(0x14)
    NEW_OBJ(RhythmDetector)
    REGISTER_OBJ(RhythmDetector)

    /** "Start looking at Kinect data" */
    void StartRecording();
    /** "Stop looking at Kinect data" */
    void StopRecording();
    bool IsRecording() const { return mRecording; }
    // public: float Groove(int32_t) const;
    float Groove() const;
    // public: float Freshness(int32_t) const;
    float Freshness() const;
    // public: float Move(int32_t) const;
    void ClearData();
    void SetSkeletonIndex(int idx) { mUseSkeletonIndex = idx; }
    void AddDebugGraph(float x, float y, float width, float height, Hmx::Color color);
    void AddFullDebugGraphs();
    void RemoveDebugGraphs();
    // public: float AnalyzeClip(SkeletonClip*, DataArray*, TextStream&);
    Vector4 Data1(int joint) const;
    Vector4 Data2(int joint) const;
    const RecordData &GetRecord(
        float startBeat, float endBeat, bool finalize, Symbol target, TextStream *log
    );

protected:
    RhythmDetector();

    // SkeletonCallback
    virtual void Clear() {}
    virtual void Update(const struct SkeletonUpdateData &) {}
    virtual void PostUpdate(const struct SkeletonUpdateData *);
    virtual void Draw(const BaseSkeleton &, class SkeletonViz &) {}

    bool mHasSkeleton; // 0xc
    char mRecording; // 0xd
    int mUseSkeletonIndex; // 0x10
    std::list<Frame> mFrames; // 0x14
    Frame mLastFrame; // 0x1c
    std::vector<Frame> mFrameData; // 0x2c
    std::vector<Frame> unk38; // 0x38
    float mNumBeatsToCover; // 0x44
    float mRhythmRating; // 0x48
    float mRhythmDecay; // 0x4c
    int mBeatFold; // 0x50
    float mToleranceFactor; // 0x54
    Vector3 mDir; // 0x58
    float mThreadTotalSkelBeat; // 0x68
    DebugGraph *mGraphVelX; // 0x6c
    DebugGraph *mGraphFolded; // 0x70
    DebugGraph *mGraphStdDev; // 0x74
    DebugGraph *mGraphStdDevBeat; // 0x78
    DebugGraph *mGraphRating; // 0x7c
    int mSmoothCount; // 0x80
    Vector3 mCamJointPos[8][kNumJoints]; // 0x84
    float mSkelBeat[8]; // 0xa84
    int mCurrIdx; // 0xaa4
    float mPrevSkelBeat; // 0xaa8
    Vector3 mScreenJointPos[kNumJoints]; // 0xaac
    RecordData mRecords; // 0xbec

private:
    void AddFrame(const BaseSkeleton &skel);
    void ProcessFrames();
};
