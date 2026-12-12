#pragma once
#include "FreestyleMove.h"
#include "gesture/BaseSkeleton.h"
#include "gesture/Skeleton.h"
#include "gesture/SkeletonViz.h"
#include "hamobj/Ham.h"
#include "obj/Data.h"
#include "os/Debug.h"
#include "rndobj/Tex.h"
#include "utl/MemMgr.h"
#include "utl/Str.h"
#include "utl/Symbol.h"

// size 0x110
class FreestyleMoveRecorder : public SkeletonCallback {
public:
    struct JointAngle {
        JointAngle(SkeletonJoint joint) : mJoint(joint) {}
        // float CalcError(const BaseSkeleton*, const BaseSkeleton*) const;

        SkeletonJoint mJoint; // 0x0
    };
    struct JointPos {
        JointPos(SkeletonJoint joint, SkeletonCoordSys cs)
            : mJoint(joint), mCoordSys(cs) {}

        SkeletonJoint mJoint; // 0x0
        SkeletonCoordSys mCoordSys; // 0x4
    };

    FreestyleMoveRecorder();
    virtual ~FreestyleMoveRecorder();
    virtual void Clear() {}
    virtual void Update(const struct SkeletonUpdateData &) {}
    virtual void PostUpdate(const struct SkeletonUpdateData *) {}
    virtual void Draw(const BaseSkeleton &, class SkeletonViz &) {}

    MEM_OVERLOAD(FreestyleMoveRecorder, 0x2E);

    void Poll();
    void StartRecording();
    void StartRecordingDancerTake();
    void StopRecording();
    void StartPlayback(bool usePreviousRecording);
    void StopPlayback();
    void ClearRecording();
    void ClearDancerTake();
    void Free();
    int GetMaxFrames() { return mMaxFrames; }
    void SetSongName(Symbol s) { mSongName = s; }
    void SetPlaybackRep(int rep) { mPlaybackRep = rep; }
    void PlaybackComplete();
    void DrawDebug();
    float GetScore(
        const BaseSkeleton *liveSkel,
        int historySlot,
        float overrideTime,
        bool compareDancerFrames
    );
    float GetScore(
        int skeletonIndex, int historySlot, float overrideTime, bool compareDancerFrames
    );
    void CalcFrameScore(
        FreestyleFrameScores &scores,
        const FreestyleMoveFrame *frames,
        int numFrames,
        const BaseSkeleton *liveSkel,
        float ms
    ) const;
    float CompareSkeletonPositions(
        const BaseSkeleton *skel1, const BaseSkeleton *skel2, float errorWeight
    ) const;
    void ClearFrameScores();
    RndTex *GetOutputTex() const { return mOutputTex; }
    int GetFrameCount() { return mFreestyleMove[mCurrentMove].mFrameCount; }
    int GetDancerTakeFrameCount() const { return mDancerTakeFrameCount; }
    //  public: int32_t GetRecordedSkeletonIndex();
    void SetFreestyleMove(int index) {
        MILO_ASSERT(index >= 0 && index < MAX_FREESTYLE_MOVES, 0x50);
        mCurrentMove = index;
    }
    BaseSkeleton *GetLiveSkeleton();
    void ReadFreestyleMoveClip(String name, int &frameCount, FreestyleMoveFrame *frames);
    void AssignStaticInstance();

    void SetSkeletonIndex(int idx) { mSkeletonIndex = idx; }
    int GetFreestyleMove() const { return mCurrentMove; }

private:
    void RecordMoveAttempt(String name);
    void UpdateRecordingAttempt(const BaseSkeleton *liveSkel, float ms);
    void WriteRecordedMoveAttempt();
    void WriteFreestyleMoveClip(String name, int frameCount, FreestyleMoveFrame *frames);
    void ClearFreestyleMoveClip();
    void UpdateFakeSkeleton();
    float CompareSkeletonJointDisplacement(
        const FreestyleMoveFrame *frames,
        int frameIndex,
        const BaseSkeleton *liveSkel,
        float &dispImportance
    ) const;
    void CompareDisplacementVectors(
        const Vector3 &v1, int ms1, const Vector3 &v2, int ms2, float &score, float &weight
    ) const;

    static DataNode OnRecordAttempt(DataArray *);
    static DataNode OnWriteCreated(DataArray *);
    static DataNode OnReadCreated(DataArray *);
    static DataNode OnReadAttempt(DataArray *);
    static DataNode OnClearAttempt(DataArray *);

    float mFakeSkeletonTime; // 0x4
    FreestyleMoveFrame *mFakeSkeletonFrames; // 0x8
    int mFakeSkeletonFrameCount; // 0xc
    String mRecordingName; // 0x10
    FreestyleMoveFrame *mRecordedAttemptFrames; // 0x18
    int mRecordedAttemptFrameCount; // 0x1c
    int mDebugAlreadyLoadedMoveFor; // 0x20
    int mMaxFrames; // 0x24
    float mRecordTime; // 0x28
    float mPlayTime; // 0x2c
    float mFrameRate; // 0x30
    int mStopRecordingAt; // 0x34
    bool mRecordingDancerTake; // 0x38
    bool mPlayPreviousRecording; // 0x39
    Symbol mSongName; // 0x3c
    int mPlaybackRep; // 0x40
    int mSkeletonIndex; // 0x44
    FreestyleMove mFreestyleMove[4]; // 0x48
    int mCurrentMove; // 0xb8
    RndTex *mOutputTex; // 0xbc
    FreestyleMoveFrame *mDancerTakeFrames; // 0xc0
    int mDancerTakeFrameCount; // 0xc4
    int mRecordedFramesThisMove; // 0xc8
    std::vector<JointAngle> mJointAngles; // 0xcc
    std::vector<SkeletonJoint> mDispJoints; // 0xd8
    FreestyleFrameScores mFrameScoreSlots[2]; // 0xe4
    std::vector<JointPos> mJointPos; // 0x104
};
