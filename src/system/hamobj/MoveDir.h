#pragma once
#include "DetectFrame.h"
#include "FilterQueue.h"
#include "gesture/Skeleton.h"
#include "gesture/SkeletonClip.h"
#include "gesture/SkeletonDir.h"
#include "gesture/SkeletonViz.h"
#include "hamobj/CharFeedback.h"
#include "hamobj/DancerSequence.h"
#include "hamobj/DancerSkeleton.h"
#include "hamobj/DetectFrame.h"
#include "hamobj/Difficulty.h"
#include "hamobj/FilterVersion.h"
#include "hamobj/Ham.h"
#include "hamobj/HamMove.h"
#include "hamobj/HamPhraseMeter.h"
#include "hamobj/MoveDetector.h"
#include "hamobj/PracticeSection.h"
#include "math/DoubleExponentialSmoother.h"
#include "obj/Data.h"
#include "obj/DirLoader.h"
#include "obj/Object.h"
#include "rndobj/Draw.h"
#include "rndobj/Overlay.h"
#include "ui/UILabelDir.h"
#include "utl/MemMgr.h"
#include "utl/Str.h"
#include <set>

/** "Dir for HamMoves, contains debugging functionality" */
class MoveDir : public SkeletonDir, public RndOverlay::Callback {
public:
    enum FinalPoseState {
        kFinalPoseInit = 0x0000,
        kFinalPosePhotoTaken = 0x0001,
        kFinalPoseScored = 0x0002,
    };
    // size 0x3c
    class MovePlayerData {
    public:
        MovePlayerData() : mCurrentMove(nullptr) {}
        void Reset() {
            mCurrentMove = nullptr;
            mPhraseMeter = nullptr;
            mCharFeedback = nullptr;
            mTextFeedback = nullptr;
            mFinalPoseState = kFinalPoseInit;
        }
        ObjPtr<HamMove> mCurrentMove; // 0x0
        std::vector<DetectFrame> mDetectFrames; // 0x14
        std::vector<HamMoveKey> mMoveKeys; // 0x20
        FinalPoseState mFinalPoseState; // 0x2c
        HamPhraseMeter *mPhraseMeter; // 0x30
        CharFeedback *mCharFeedback; // 0x34
        RndDrawable *mTextFeedback; // 0x38
    };
    // Hmx::Object
    virtual ~MoveDir();
    OBJ_CLASSNAME(MoveDir)
    OBJ_SET_TYPE(MoveDir)
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    virtual void Save(BinStream &);
    virtual void Copy(const Hmx::Object *, CopyType);
    virtual void Load(BinStream &);
    virtual void PreLoad(BinStream &);
    virtual void PostLoad(BinStream &);
    // RndDrawable
    virtual void DrawShowing();
    // RndPollable
    virtual void Poll();
    virtual void Enter();
    virtual void Exit();
    // SkeletonCallback
    virtual void Update(const struct SkeletonUpdateData &);
    virtual void PostUpdate(const struct SkeletonUpdateData *);
    virtual void Draw(const BaseSkeleton &, class SkeletonViz &);
    // RndOverlay::Callback
    virtual float UpdateOverlay(RndOverlay *, float);

    OBJ_MEM_OVERLOAD(0x2F)
    NEW_OBJ(MoveDir)
    REGISTER_OBJ(MoveDir)

    HamMove *CurrentMove(int player) const;
    float DetectFrac(
        int player,
        const HamMove *move,
        const std::pair<DetectFrame *, DetectFrame *> &range
    );
    float DetectFrac(int player, int bar);
    //  public: float DetectPSNR(int32_t, int32_t, const FilterVersion*);
    //  public: void PlayerDetectRange(std::pair<DetectFrame *,DetectFrame *>&, int, int,
    //  int); public: float TimeError(float, float, const FilterVersion*) const;
    DancerSequence *PerformanceSequence(Difficulty diff);
    PracticeSection *GetPracticeSection(Difficulty diff);
    DancerSequence *
    SkillsSequence(Difficulty diff, Symbol start_section, Symbol end_section);
    bool FiltersEnabled() const { return mFiltersEnabled; }
    //  public: bool RespectMoveThresholds() const;
    MoveAsyncDetector *GetAsyncDetector() const { return mAsyncDetector; }
    bool InGracePeriod(int playerIndex);
    void ResetDetection();
    void SetupSongRecordClip();
    void ResetDetectFrames(int player, Difficulty diff);
    void EnqueueDetectFrames(
        float seconds,
        int player,
        std::vector<DetectFrame> &detect_frames,
        const FilterVersion *fv
    );
    void SetCurrentMove(int player, HamMove *move);
    void SetFiltersEnabled(bool e);
    void SetSongPlayClip(SkeletonClip *clip);
    void SetDebugLoop(bool loop);
    void OnBeat();
    void FinalPoseStateMachine();
    int MoveIdx() const;
    int MoveBeat() const;
    HamMove *GetMoveAtMeasure(int player, int measure);
    HamMove *GetCurMove(int i) { return mCurMove[i]; }
    HamMove *GetPrevMove(int i) { return mPrevMove[i]; }
    float GetCurMoveNormalizedResult(int i) { return mCurMoveNormalizedResult[i]; }
    //  public: float GetMoveLoopedResult(int32_t, HamMove*);
    //  public: void ClearMoveLoopedResult(HamMove*);
    float GetCurMovePrevNormalizedResult(int i) {
        return mCurMovePrevNormalizedResult[i];
    }
    float GetCurMoveNormalizedResultSmoothed(int i) { return mSmoothers[i].Value(); }
    MoveRating GetCurMoveRating(int i) { return mCurMoveRating[i]; }
    MoveRating GetCurMovePrevRating(int i) { return mCurMovePrevRating[i]; }
    int FinishingMoveMeasure() const { return mFinishingMoveMeasure; }
    void ClearLimbFeedback(int player);
    void SetMoveOverlay(bool state);
    void SetDancerSequence(DancerSequence *seq);
    void StartSongRecord() {}
    void StopSongRecord();
    void SimulateSong(bool, bool) {}
    void FinishGameRecord();
    void SwapMoveRecord();
    void FlushMoveRecord();

    static void Init();
    static void LoadScoring(const DataArray *);
    static const FilterVersion *FindFilterVersion(FilterVersionType);
    static float SongSeconds();
    static bool sGameRecord;
    static bool sGameRecord2Player;

protected:
    MoveDir();

    virtual void MiloUpdate();

private:
    void ReloadScoring();
    MoveFrame *ClosestMoveFrame();
    DataNode OnStreamJump(const DataArray *args);
    SkeletonClip *ImportClip(bool prompt);
    void PostUpdateFilters();
    void SetFilterVersion(Symbol name);
    float DetectRangeFrac(
        const std::pair<DetectFrame *, DetectFrame *> &range, const FilterVersion *fv
    ) const;
    float DetectRangePSNR(
        const std::pair<const DetectFrame *, const DetectFrame *> &range,
        const FilterVersion *fv
    ) const;
    float CurMoveBeat();
    float SongSpeed() const;
    void DetectRange(
        std::vector<DetectFrame> &detect_frames,
        std::pair<DetectFrame *, DetectFrame *> &range,
        int start_move_idx,
        int end_move_idx
    );
    //   private: bool IsValidProcessMove(HamMove*) const;
    //   private: String RecordClipName(const char*) const;

    static std::vector<FilterVersion *> sFilterVersions;
    static float sLatencySeconds;
    static float sPLFMinTimeError;

    /** Ham1 (DC1) or Ham2 (DC2/DC3) filters */
    FilterVersion *mFilterVer; // 0x288
    /** "Show debugging overlay for the current HamMove" */
    bool mShowMoveOverlay; // 0x28c
    /** "Types of error nodes to show" */
    /** "Specific joints to display debug viz for" */
    /** A bitmask of ErrorNodeType enums */
    int mDebugErrorNodes; // 0x290
    /** "Clip to play back in sync with the song" */
    ObjPtr<SkeletonClip> mSongPlayClip; // 0x294
    /** "Clip to use for song recording" */
    ObjPtr<SkeletonClip> mSongRecordClip; // 0x2a8
    ObjPtr<SkeletonClip> mSongRecordClip2; // 0x2bc
    ObjPtr<SkeletonClip> mSongRecordClip3; // 0x2d0
    int mMoveRecordClipIdx; // 0x2e4
    /** "If set, report will be limited to this move" */
    ObjPtr<HamMove> mReportMove; // 0x2e8
    /** "The pre-recorded .clp file to import" */
    String mImportClipPath; // 0x2fc
    bool mFiltersEnabled; // 0x304
    Hmx::Object *mGamePanel; // 0x308
    float mLastResultSeconds; // 0x30c
    float mLastMoveSeconds; // 0x310
    FilterQueue *mFilterQueue; // 0x314
    MovePlayerData mMovePlayerData[MAX_NUM_PLAYERS]; // 0x318
    MoveAsyncDetector *mAsyncDetector; // 0x390
    DirLoader *mUpdateLoader; // 0x394
    std::list<ObjDirPtr<UILabelDir> > mAltFontDirs; // 0x398
    /** Smoothed normalized results of the current move. */
    DoubleExponentialSmoother mSmoothers[2]; // 0x3a0
    HamMove *mPrevMove[MAX_NUM_PLAYERS]; // 0x3c8
    HamMove *mCurMove[MAX_NUM_PLAYERS]; // 0x3d0
    float mCurMoveNormalizedResult[MAX_NUM_PLAYERS]; // 0x3d8
    float mCurMovePrevNormalizedResult[MAX_NUM_PLAYERS]; // 0x3e8
    MoveRating mCurMoveRating[MAX_NUM_PLAYERS]; // 0x3e0
    MoveRating mCurMovePrevRating[MAX_NUM_PLAYERS]; // 0x3f0
    int mFinishingMoveMeasure; // 0x3f8
    RndOverlay *mOverlay; // 0x3fc
    /** Before DC3 MoveGraph-based songs, you had one DancerSequence per song, per
     * difficulty - this probably holds expert. */
    ObjPtr<DancerSequence> mDancerSequence; // 0x400
    const DancerSkeleton *mDrawDancerSkeleton; // 0x414
    SkeletonViz *mDancerViz; // 0x418
    const DetectFrame *mVizDetectFrame; // 0x41c
    /** "Offset debug skeleton by latency offset" */
    bool mDebugLatencyOffset; // 0x420
    Skeleton mVizSkeleton; // 0x424
    bool mDebugLoop; // 0xef8
    float mLastDetectPollMs; // 0xefc
    /** "Show collision debug" */
    bool mDebugCollision; // 0xf00
    Transform mDebugCollisionXfms[MAX_NUM_PLAYERS]; // 0xf04
    int mDebugCollisionBeat; // 0xf84
    std::set<DetectFrame *> mCurDetectFrames; // 0xf88
};
