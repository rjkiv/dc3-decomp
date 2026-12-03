#include "MoveDir.h"
#include "hamobj/DancerSequence.h"
#include "hamobj/Difficulty.h"
#include "hamobj/FilterVersion.h"
#include "hamobj/HamDirector.h"
#include "hamobj/HamGameData.h"
#include "hamobj/HamMove.h"
#include "hamobj/MoveDetector.h"
#include "os/Debug.h"
#include "utl/TimeConversion.h"

MoveDetector::MoveDetector(
    const FilterVersion *fv, const HamMove *move, const DancerFrame *&dancer_frame
)
    : mMove(move), mActive(false), mActiveBar(-1), mActiveBeat(-1) {
    MILO_ASSERT(mMove, 0x18);
    MoveMirrored mirrored = move->Mirrored();
    const std::vector<MoveFrame> &moveFrames = mMove->GetMoveFrames();
    mDancerFrames.resize(moveFrames.size());
    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        mLastDetectFrac[i] = 0;
        mDetectFrames[i].resize(moveFrames.size());
    }
    for (int mf = 0; mf < moveFrames.size(); mf++, dancer_frame++) {
        if (dancer_frame->mMoveFrameIdx != mf) {
            MILO_FAIL(
                "HamMove '%s': dancer_frame->mMoveFrameIdx != mf",
                move ? PathName(move) : "NULL"
            );
        }
        DancerFrame &cur = mDancerFrames[mf];
        cur.mMoveIdx = -1;
        cur.mMoveFrameIdx = mf;
        cur.mSkeleton = dancer_frame->mSkeleton;
        for (int i = 0; i < 2; i++) {
            DetectFrame &curDetectFrame = mDetectFrames[i][mf];
            curDetectFrame.Reset(fv, -1, &moveFrames[mf], &cur, mirrored);
        }
    }
    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        for (int j = 0; j < 4; j++) {
            maPrevBeatDetectFrac[i][j] = 0;
        }
    }
}

MoveDetector::~MoveDetector() {}

float MoveDetector::ActiveDetectFrac(int player, MoveDir *dir) {
    MILO_ASSERT(mActive, 0x42);
    MILO_ASSERT_RANGE(player, 0, 2, 0x43);
    auto &frames = mDetectFrames[player];
    return dir->DetectFrac(player, mMove, std::make_pair(frames.begin(), frames.end()));
}

float MoveDetector::LastDetectFrac(int player) const {
    MILO_ASSERT(mActive, 0x4D);
    MILO_ASSERT_RANGE(player, 0, 2, 0x4E);
    return mLastDetectFrac[player];
}

std::vector<DetectFrame> &MoveDetector::PlayerDetectFrames(int player) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x3C);
    return mDetectFrames[player];
}

float MoveDetector::Last4BeatsDetectFrac(int player) const {
    MILO_ASSERT(mActive, 0x54);
    MILO_ASSERT_RANGE(player, 0, 2, 0x55);

    int i8 = 0;
    float f3 = 0;
    for (int i = 0; i < 4; i++) {
        f3 += maPrevBeatDetectFrac[player][i];
        if (maPrevBeatDetectFrac[player][i] < 0.13f) {
            i8++;
        }
    }
    if (i8 <= 1) {
        float f2 = (f3 / 4) * 1.15f;
        f3 = 0;
        for (int i = 0; i < 4; i++) {
            f3 += Clamp(0.0f, f2, maPrevBeatDetectFrac[player][i]);
        }
        return Clamp(0.0f, 1.0f, f3);
    } else {
        return 0;
    }
}

void MoveDetector::SetActive(bool active) {
    if (mActive != active) {
        for (int i = 0; i < 2; i++) {
            mLastDetectFrac[i] = 0;
        }
        mActiveBar = -1;
        mActiveBeat = -1;
        mActive = active;
    }
}

void MoveDetector::Poll(int bar, int beat, MoveDir *moveDir) {
    if (mActive) {
        if (beat != mActiveBeat) {
            if (mActiveBeat != -1) {
                for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                    float f12 = ActiveDetectFrac(i, moveDir);
                    if (maPrevBeatDetectFrac[i][3] < f12) {
                        f12 -= maPrevBeatDetectFrac[i][3];
                    }
                    for (int j = 1; j < 4; j++) {
                        maPrevBeatDetectFrac[i][j - 1] = maPrevBeatDetectFrac[i][j];
                    }
                    maPrevBeatDetectFrac[i][3] = f12;
                }
            }
            mActiveBeat = beat;
        }
        if (bar != mActiveBar) {
            if (mActiveBar != -1) {
                for (int i = 0; i < 2; i++) {
                    mLastDetectFrac[i] = ActiveDetectFrac(i, moveDir);
                }
            }
            mActiveBar = bar;
            float f11 = (float)bar * 4.0f;
            FOREACH (it, mDancerFrames) {
                it->mMoveIdx = bar;
            }
            int numFrames = mDetectFrames[0].size();
            for (int i = 0; i < numFrames; i++) {
                float f12 = BeatToSeconds(mDetectFrames[0][i].mMoveFrame->Beat() + f11);
                for (int j = 0; j < 2; j++) {
                    mDetectFrames[j][i].SetSecondsAndReset(f12);
                }
            }
        }
    }
}

void MoveDetector::ClearPrevBeatDetectFrac() {
    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        for (int j = 0; j < 4; j++) {
            maPrevBeatDetectFrac[i][j] = 0;
        }
    }
}

MoveAsyncDetector::MoveAsyncDetector(MoveDir *md) : mMoveDir(md) {
    if (!TheGameData->GetSong().Null()) {
        MILO_ASSERT(md, 0xE9);
        DancerSequence *perfSeq = md->PerformanceSequence(kDifficultyExpert);
        if (!perfSeq) {
            MILO_NOTIFY("MoveAsyncDetector could not find expert performance sequence");
        } else {
            const std::vector<DancerFrame> &frames = perfSeq->GetDancerFrames();
            MILO_ASSERT(TheHamDirector, 0xF5);
            std::vector<HamMoveKey> keys;
            TheHamDirector->MoveKeys(kDifficultyExpert, md, keys);
            for (ObjDirItr<HamMove> it(md, true); it != nullptr; ++it) {
                if (it->Scored()) {
                    int keyIdx = -1;
                    for (int i = 0; i < keys.size(); i++) {
                        if (keys[i].move == it) {
                            keyIdx = i;
                            break;
                        }
                    };
                    if (keyIdx == -1) {
                        if (it->mDancerSeq) {
                            const DancerFrame *curFrame =
                                it->mDancerSeq->GetDancerFrames().begin();
                            const FilterVersion *curFv = it->FilterVer();
                            mMoveDetectors.push_back(
                                new MoveDetector(curFv, it, curFrame)
                            );
                        } else {
                            MILO_NOTIFY("Could not find %s in expert keys", PathName(it));
                        }
                    } else {
                        auto frameIt = frames.begin();
                        for (; frameIt != frames.end() && frameIt->mMoveIdx != keyIdx;
                             ++frameIt)
                            ;
                        if (frameIt != frames.end()) {
                            const FilterVersion *curFv = it->FilterVer();
                            mMoveDetectors.push_back(new MoveDetector(curFv, it, frameIt));
                        }
                    }
                }
            }
            std::sort(mMoveDetectors.begin(), mMoveDetectors.end(), MoveDetectorCmp());
        }
    }
}

MoveAsyncDetector::~MoveAsyncDetector() {
    mActiveDetectors.clear();
    DeleteAll(mMoveDetectors);
}

void MoveAsyncDetector::EnqueueDetectFrames(int bar, int beat, float seconds, int player) {
    FOREACH (it, mActiveDetectors) {
        MoveDetector *cur = *it;
        cur->Poll(bar, beat, mMoveDir);
        auto &frames = cur->PlayerDetectFrames(player);
        mMoveDir->EnqueueDetectFrames(seconds, player, frames, cur->mMove->FilterVer());
    }
}

void MoveAsyncDetector::DisableAllDetectors() {
    mActiveDetectors.clear();
    FOREACH (it, mMoveDetectors) {
        (*it)->SetActive(false);
    }
}

MoveDetector *MoveAsyncDetector::FindDetector(const HamMove *move) {
    auto range = std::equal_range(
        mMoveDetectors.begin(), mMoveDetectors.end(), move, MoveDetectorCmp()
    );
    if (range.first == range.second) {
        if (move->mDancerSeq) {
            auto it = move->mDancerSeq->GetDancerFrames().begin();
            MoveDetector *md = new MoveDetector(move->FilterVer(), move, it);
            mMoveDetectors.push_back(md);
            std::sort(mMoveDetectors.begin(), mMoveDetectors.end(), MoveDetectorCmp());
            return md;
        } else {
            return nullptr;
        }
    } else {
        return *(range.first);
    }
}

void MoveAsyncDetector::EnableDetector(HamMove *move) {
    if (move) {
        MoveDetector *md = FindDetector(move);
        if (md) {
            md->SetActive(true);
            mActiveDetectors.insert(md);
        } else {
            MILO_NOTIFY("Could not enable detector for %s", move->Name());
        }
    }
}

void MoveAsyncDetector::DisableDetector(HamMove *move) {
    if (move) {
        MoveDetector *md = FindDetector(move);
        if (md) {
            md->SetActive(false);
            mActiveDetectors.erase(md);
        } else {
            MILO_NOTIFY("Could not disable detector for %s", move->Name());
        }
    }
}

void MoveAsyncDetector::ClearLoopedRatingFrac(const HamMove *move) {
    MoveDetector *md = FindDetector(move);
    if (md) {
        md->ClearPrevBeatDetectFrac();
    }
}

float MoveAsyncDetector::MoveRatingFrac(
    int player, RatingBar rating, const HamMove *move
) {
    if (move && move->Scored()) {
        MILO_ASSERT_RANGE(player, 0, 2, 0x144);
        MoveDetector *md = FindDetector(move);
        if (md) {
            if (!md->IsActive()) {
                MILO_NOTIFY_ONCE(
                    "MoveRatingFrac for %s called, but it's disabled", move->Name()
                );
            } else {
                md->Poll(mMoveDir->MoveIdx(), mMoveDir->MoveBeat(), mMoveDir);
                if (rating == kActive) {
                    return md->ActiveDetectFrac(player, mMoveDir);
                } else if (rating == kLast4Beats) {
                    return md->Last4BeatsDetectFrac(player);
                } else {
                    return md->LastDetectFrac(player);
                }
            }
        } else {
            MILO_NOTIFY("Could not find rating for %s", move->Name());
        }
    }
    return 0;
}
