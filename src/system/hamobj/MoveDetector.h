#pragma once
#include "hamobj/DetectFrame.h"
#include "hamobj/DancerSequence.h"
#include "hamobj/FilterVersion.h"
#include "hamobj/Ham.h"
#include "hamobj/HamMove.h"
#include <set>

class MoveDir;

// size 0x5c
class MoveDetector {
public:
    MoveDetector(
        const FilterVersion *fv, const HamMove *move, const DancerFrame *&dancer_frame
    );
    ~MoveDetector();

    bool IsActive() const { return mActive; }
    std::vector<DetectFrame> &PlayerDetectFrames(int player);
    float ActiveDetectFrac(int player, MoveDir *md);
    float LastDetectFrac(int player) const;
    float Last4BeatsDetectFrac(int player) const;
    void SetActive(bool active);
    void Poll(int bar, int beat, MoveDir *md);
    void ClearPrevBeatDetectFrac();

    const HamMove *mMove; // 0x0
private:
    bool mActive; // 0x4
    int mActiveBar; // 0x8
    int mActiveBeat; // 0xc
    std::vector<DancerFrame> mDancerFrames; // 0x10
    std::vector<DetectFrame> mDetectFrames[MAX_NUM_PLAYERS]; // 0x1c
    float mLastDetectFrac[MAX_NUM_PLAYERS]; // 0x34
    float maPrevBeatDetectFrac[MAX_NUM_PLAYERS][4]; // 0x3c
};

// size 0x28
class MoveAsyncDetector {
public:
    enum RatingBar {
        kActive = 0x0000,
        kLast = 0x0001,
        kLast4Beats = 0x0002,
    };
    MoveAsyncDetector(MoveDir *md);
    ~MoveAsyncDetector();

    void EnqueueDetectFrames(int bar, int beat, float seconds, int player);
    void DisableAllDetectors();
    void EnableDetector(HamMove *move);
    void DisableDetector(HamMove *move);
    void ClearLoopedRatingFrac(const HamMove *move);
    float MoveRatingFrac(int player, RatingBar rating_bar, const HamMove *move);

private:
    MoveDetector *FindDetector(const HamMove *move);

    MoveDir *mMoveDir; // 0x0
    std::vector<MoveDetector *> mMoveDetectors; // 0x4
    std::set<MoveDetector *> mActiveDetectors; // 0x10
};

struct MoveDetectorCmp {
    bool operator()(MoveDetector *md1, MoveDetector *md2) const {
        return md1->mMove < md2->mMove;
    }
    bool operator()(MoveDetector *md, const HamMove *move) const {
        return md->mMove < move;
    }
    bool operator()(const HamMove *move, MoveDetector *md) const {
        return move < md->mMove;
    }
};
