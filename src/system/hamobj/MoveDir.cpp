#include "hamobj/MoveDir.h"
#include "FilterQueue.h"
#include "HamMaster.h"
#include "MoveDir.h"
#include "ScoreUtl.h"
#include "char/Character.h"
#include "flow/PropertyEventProvider.h"
#include "gesture/BaseSkeleton.h"
#include "gesture/GestureMgr.h"
#include "gesture/Skeleton.h"
#include "gesture/SkeletonClip.h"
#include "gesture/SkeletonDir.h"
#include "gesture/SkeletonUpdate.h"
#include "gesture/SkeletonViz.h"
#include "gesture/StubCameraInput.h"
#include "hamobj/CharFeedback.h"
#include "hamobj/DancerSequence.h"
#include "hamobj/DancerSkeleton.h"
#include "hamobj/DetectFrame.h"
#include "hamobj/Difficulty.h"
#include "hamobj/ErrorNode.h"
#include "hamobj/FilterVersion.h"
#include "hamobj/Ham.h"
#include "hamobj/HamAudio.h"
#include "hamobj/HamCharacter.h"
#include "hamobj/HamDirector.h"
#include "hamobj/HamGameData.h"
#include "hamobj/HamMove.h"
#include "hamobj/HamPhraseMeter.h"
#include "hamobj/HamPlayerData.h"
#include "hamobj/MoveDetector.h"
#include "hamobj/MoveMgr.h"
#include "hamobj/PracticeSection.h"
#include "hamobj/ScoreUtl.h"
#include "hamobj/SongCollision.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "math/Vec.h"
#include "meta/SongMetadata.h"
#include "meta/SongMgr.h"
#include "obj/Data.h"
#include "obj/DataFile.h"
#include "obj/DataFunc.h"
#include "obj/DataUtl.h"
#include "obj/Dir.h"
#include "obj/DirLoader.h"
#include "obj/Msg.h"
#include "obj/Object.h"
#include "obj/Task.h"
#include "obj/Utl.h"
#include "os/DateTime.h"
#include "os/Debug.h"
#include "os/File.h"
#include "os/System.h"
#include "rndobj/Dir.h"
#include "rndobj/Draw.h"
#include "rndobj/Font.h"
#include "rndobj/FontBase.h"
#include "rndobj/Overlay.h"
#include "rndobj/Rnd.h"
#include "rndobj/Utl.h"
#include "ui/PanelDir.h"
#include "ui/ResourceDirPtr.h"
#include "ui/UILabelDir.h"
#include "utl/BinStream.h"
#include "utl/FilePath.h"
#include "utl/Loader.h"
#include "utl/MakeString.h"
#include "utl/SongInfoCopy.h"
#include "utl/Std.h"
#include "utl/Symbol.h"
#include "utl/TimeConversion.h"
#include "world/Dir.h"
#include "xdk/XAPILIB.h"

float MoveDir::sLatencySeconds = 0;
float MoveDir::sPLFMinTimeError = 0;
bool MoveDir::sGameRecord = false;
bool MoveDir::sGameRecord2Player = false;
std::vector<FilterVersion *> MoveDir::sFilterVersions;

namespace {
    static float sOverlayLeftX = 0.05f;
    static float sOverlayRightX = 0.95f;
    static float sOverlayWidth = sOverlayRightX - sOverlayLeftX;
    static float sBarHeight = 0;
    static float sPrevMoveBeat = 0.25f;
    static float sNextMoveBeat = 0.25f;
    static Hmx::Color sLineColor(0.5, 0.5, 0.5, 1);
    static Hmx::Color sSuccessColor(0, 0.6, 0, 0.5);
    static Hmx::Color sUpcomingColor(0.3, 0.3, 0.3, 0.8);
    static Hmx::Color sTextColor(0.8, 0.8, 0.8, 1);
    static Hmx::Color sBgColor(0.3, 0.3, 0.3, 0.6);

    float DrawOverlayBar(
        float top_y, float left_x, float right_x, const Hmx::Color &c, float height
    ) {
        TheRnd.DrawRectScreen(
            Hmx::Rect(left_x, top_y, (right_x - left_x), height),
            c,
            nullptr,
            nullptr,
            nullptr
        );
        UtilDrawLine(Vector2(left_x, top_y), Vector2(left_x, top_y + height), sLineColor);
        UtilDrawLine(
            Vector2(right_x, top_y), Vector2(right_x, top_y + height), sLineColor
        );
        return height;
    }

    float DrawDetectedBar(
        float top_y,
        const char *name,
        float frac,
        float left_x,
        float right_x,
        bool dim,
        bool percentage
    ) {
        Hmx::Color gray = sUpcomingColor;
        Hmx::Color green = sSuccessColor;
        Hmx::Color lightGray = sTextColor;
        if (dim) {
            Multiply(sUpcomingColor, 0.5f, gray);
            gray.alpha = sUpcomingColor.alpha;
            Multiply(sSuccessColor, 0.5f, green);
            green.alpha = sSuccessColor.alpha;
            Multiply(sTextColor, 0.5f, lightGray);
            lightGray.alpha = sTextColor.alpha;
        }
        String str(name);
        if (percentage) {
            str += MakeString(": %.2f%%", frac * 100);
        } else {
            str += MakeString(": %.2f", frac);
        }
        float fvar5 = (right_x - left_x) * frac;
        DrawOverlayBar(top_y, left_x, (right_x - left_x) + left_x, gray, sBarHeight);
        DrawOverlayBar(top_y, left_x, fvar5 + left_x, green, sBarHeight);
        TheRnd.DrawStringScreen(str.c_str(), Vector2(left_x, top_y), lightGray, true);
        return sBarHeight + top_y;
    }

    float InterpOverlayX(float beat) {
        return Interp(
            sOverlayLeftX,
            sOverlayRightX,
            (sPrevMoveBeat + beat) / (sNextMoveBeat + sPrevMoveBeat + 4)
        );
    }

    void DrawBeatLine(float top_y, float height, float beat, const Hmx::Color &color) {
        float x = InterpOverlayX(beat);
        UtilDrawLine(Vector2(x, top_y), Vector2(x, top_y + height), color);
    }

    float DrawPlayClip(float top_y, SkeletonClip *clip, int bar) {
        MILO_ASSERT(clip, 0x762);
        String clipName = clip->Name();
        if (bar < clip->NumMoveRatings()) {
            auto &rating = clip->GetMoveRating(bar);
            clipName += MakeString(
                " (bar %i: expected=%s)",
                bar,
                rating.mExpectedRating.Null() ? "<none>" : rating.mExpectedRating
            );
        } else {
            clipName += " (no rating overrides)";
        }
        Hmx::Rect rect(0.01f, top_y, 0.9f, sBarHeight);
        TheRnd.DrawRectScreen(rect, sBgColor, nullptr, nullptr, nullptr);
        const Vector2 &stringScreen = TheRnd.DrawStringScreen(
            clipName.c_str(), Vector2(0.01f, top_y), sTextColor, true
        );
        return stringScreen.y;
    }

    namespace {
        struct DetectFrameSecondsCmp {
            bool operator()(const DetectFrame &frame, const float &f) const {
                return frame.mSeconds < f;
            }
        };
    }

}

String RecordClipName(const char *mode, int player) {
    DateTime dt;
    GetDateAndTime(dt);
    Difficulty playerDiff = TheGameData->Player(0)->GetDifficulty();
    char diff;
    if (playerDiff == kDifficultyExpert) {
        diff = 'h';
    } else {
        diff = DifficultyToSym(playerDiff).Str()[0];
    }
    const char *prefix = "";
    switch (player) {
    case 1:
        prefix = "b";
        break;
    case 2:
        prefix = "c";
        break;
    case 3:
        prefix = "d";
        break;
    default:
        break;
    }
    unsigned int dtCode = dt.ToCode();
    Symbol song = TheGameData->GetSong();
    const String &x = TheGameData->Player(0)->GetCurrentTestDancer();
    String ret(MakeString("%s%d~%s~%c~%s~%s", prefix, dtCode, song, diff, x, mode));
    if (ret.length() > 38) {
        ret.resize(38);
    }
    return ret;
}

MoveMode CurrentMoveMode() {
    MILO_ASSERT(TheHamDirector, 0x79);
    return TheHamDirector->InPracticeMode() ? kMoveSkills : kMovePerformance;
}

void SetupRecordClip(
    ObjPtr<SkeletonClip> &clip,
    int recordBuf,
    int player,
    const char *mode,
    ObjectDir *owner
) {
    clip = Hmx::Object::New<SkeletonClip>();
    clip->EnableAlternateRecord(recordBuf);
    clip->SetRecordingPlayer(player);
    String clipName = RecordClipName(mode, recordBuf);
    clipName += ".clp";
    clip->SetName(clipName.c_str(), owner);
    const char *path = MakeString("devkit:\\%s", clip->Name());
    MILO_LOG("Starting song recording: %s\n", path);
    clip->StartXboxRecording(path);
}

MoveDir::MoveDir()
    : mShowMoveOverlay(0), mDebugErrorNodes(0), mSongPlayClip(this),
      mSongRecordClip(this), mSongRecordClip2(this), mSongRecordClip3(this),
      mMoveRecordClipIdx(0), mReportMove(this), mFiltersEnabled(0), mGamePanel(0),
      mLastResultSeconds(0), mFilterQueue(0), mAsyncDetector(0), mUpdateLoader(0),
      mFinishingMoveMeasure(10000), mOverlay(RndOverlay::Find("ham_move")),
      mDancerSequence(this), mDrawDancerSkeleton(0),
      mDancerViz(Hmx::Object::New<SkeletonViz>()), mVizDetectFrame(0),
      mDebugLatencyOffset(0), mDebugLoop(0), mLastDetectPollMs(0), mDebugCollision(0),
      mDebugCollisionBeat(-1) {
    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        mMovePlayerData[i].Reset();
        mSmoothers[i].SetSmoothParameters(1, 0);
        mPrevMove[i] = nullptr;
        mCurMoveNormalizedResult[i] = 0;
        mCurMovePrevNormalizedResult[i] = 0;
        mCurMove[i] = nullptr;
        mCurMoveRating[i] = kMoveRatingOk;
        mCurMovePrevRating[i] = kMoveRatingOk;
        mDebugCollisionXfms[i].Reset();
    }
    SetFilterVersion("ham2");
}

MoveDir::~MoveDir() {
    RELEASE(mFilterQueue);
    RELEASE(mAsyncDetector);
    mOverlay = RndOverlay::Find("ham_move", false);
    if (mOverlay && mOverlay->GetCallback() == this) {
        mOverlay->SetCallback(nullptr);
        if (TheLoadMgr.EditMode()) {
            mOverlay->SetShowing(false);
        }
    }
    delete mDancerViz;
    if (SkeletonUpdate::HasInstance()) {
        SkeletonUpdateHandle handle = SkeletonUpdate::InstanceHandle();
        if (handle.HasCallback(this)) {
            handle.RemoveCallback(this);
        }
    }
}

BEGIN_HANDLERS(MoveDir)
    HANDLE_ACTION(start_song_record, StartSongRecord())
    HANDLE_ACTION(stop_song_record, StopSongRecord())
    HANDLE_ACTION(
        simulate_song,
        SimulateSong(
            _msg->Size() > 2 ? _msg->Int(2) : 0, _msg->Size() > 3 ? _msg->Int(3) : 0
        )
    )
    HANDLE_ACTION(reload_scoring, ReloadScoring())
    HANDLE_ACTION(reset_detection, ResetDetection())
    HANDLE(stream_jump, OnStreamJump)
    HANDLE_EXPR(import_clip, ImportClip(_msg->Int(2)))
    HANDLE_ACTION(debug_rotate, mDancerViz->Rotate(_msg->Float(2)))
    // these don't appear to be inlined methods
    {
        static Symbol _s("disable_all_detectors");
        if (sym == _s) {
            MILO_ASSERT(mAsyncDetector, 0x136F);
            mAsyncDetector->DisableAllDetectors();
            return 0;
        }
    }
    {
        static Symbol _s("enable_detector");
        if (sym == _s) {
            MILO_ASSERT(mAsyncDetector, 0x1371);
            mAsyncDetector->EnableDetector(_msg->Obj<HamMove>(2));
            return 0;
        }
    }
    {
        static Symbol _s("disable_detector");
        if (sym == _s) {
            MILO_ASSERT(mAsyncDetector, 0x1373);
            mAsyncDetector->DisableDetector(_msg->Obj<HamMove>(2));
            return 0;
        }
    }
    HANDLE_EXPR(
        active_detector_result,
        mAsyncDetector->MoveRatingFrac(
            _msg->Int(2), MoveAsyncDetector::kActive, _msg->Obj<HamMove>(3)
        )
    )
    HANDLE_EXPR(
        last_detector_result,
        mAsyncDetector->MoveRatingFrac(
            _msg->Int(2), MoveAsyncDetector::kLast, _msg->Obj<HamMove>(3)
        )
    )
    HANDLE_EXPR(cur_move_normalized_result, GetCurMoveNormalizedResult(_msg->Int(2)))
    HANDLE_EXPR(
        active_detector_looped_result,
        mAsyncDetector->MoveRatingFrac(
            _msg->Int(2), MoveAsyncDetector::kLast4Beats, _msg->Obj<HamMove>(3)
        )
    )
    HANDLE_EXPR(
        cur_move_normalized_result_smoothed,
        GetCurMoveNormalizedResultSmoothed(_msg->Int(2))
    )
    HANDLE_ACTION(
        detector_clear_looped_result,
        mAsyncDetector->ClearLoopedRatingFrac(_msg->Obj<HamMove>(2))
    )
    HANDLE_EXPR(get_cur_move, GetCurMove(_msg->Int(2)))
    HANDLE_EXPR(get_cur_measure, MoveIdx())
    HANDLE_EXPR(get_cur_beat, CurMoveBeat())
    HANDLE_EXPR(get_finishing_move_measure, FinishingMoveMeasure())
    HANDLE_ACTION(clear_limb_feedback, ClearLimbFeedback(_msg->Int(2)))
    HANDLE_ACTION(beat, OnBeat())
    HANDLE_SUPERCLASS(SkeletonDir)
END_HANDLERS

BEGIN_PROPSYNCS(MoveDir)
    SYNC_PROP_SET(current_move, mMovePlayerData[0].mCurrentMove.Ptr(), )
    SYNC_PROP_SET(filters_enabled, mFiltersEnabled, SetFiltersEnabled(_val.Int()))
    SYNC_PROP_SET(move_overlay, mShowMoveOverlay, SetMoveOverlay(_val.Int()))
    SYNC_PROP(debug_latency_offset, mDebugLatencyOffset)
    SYNC_PROP_SET(
        debug_skeleton_rotation,
        mDancerViz->PhysicalCamRotation(),
        mDancerViz->SetPhysicalCamRotation(_val.Float())
    )
    SYNC_PROP(debug_collision, mDebugCollision)
    SYNC_PROP(debug_node_types, mDebugErrorNodes)
    SYNC_PROP(debug_node_joints, mDebugErrorNodes)
    SYNC_PROP_SET(
        play_clip, mSongPlayClip.Ptr(), SetSongPlayClip(_val.Obj<SkeletonClip>())
    )
    SYNC_PROP(report_move, mReportMove)
    SYNC_PROP(record_clip, mSongRecordClip)
    SYNC_PROP(import_clip_path, mImportClipPath)
    SYNC_SUPERCLASS(SkeletonDir)
END_PROPSYNCS

BEGIN_SAVES(MoveDir)
    SAVE_REVS(35, 0)
    SAVE_SUPERCLASS(SkeletonDir)
    if (IsProxy()) {
        bs << mFiltersEnabled;
    }
    bs << mShowMoveOverlay;
    bs << mDebugErrorNodes;
    if (!bs.Cached()) {
        bs << mImportClipPath;
    } else {
        bs << 0;
    }
    MILO_ASSERT(mFilterVer, 0x922);
    bs << mFilterVer->mName;
END_SAVES

BEGIN_COPYS(MoveDir)
    COPY_SUPERCLASS(SkeletonDir)
    CREATE_COPY(MoveDir)
    BEGIN_COPYING_MEMBERS
        COPY_MEMBER(mShowMoveOverlay)
        COPY_MEMBER(mDebugErrorNodes)
        COPY_MEMBER(mImportClipPath)
        COPY_MEMBER(mFiltersEnabled)
        COPY_MEMBER(mSongPlayClip)
        COPY_MEMBER(mSongRecordClip)
        COPY_MEMBER(mSongRecordClip2)
        COPY_MEMBER(mSongRecordClip3)
        COPY_MEMBER(mReportMove)
    END_COPYING_MEMBERS
END_COPYS

BEGIN_LOADS(MoveDir)
    PreLoad(bs);
    PostLoad(bs);
END_LOADS

INIT_REVS(0x23, 0)

void MoveDir::PreLoad(BinStream &bs) {
    LOAD_REVS(bs)
    ASSERT_REVS(0x23, 0)
    if (d.rev < 9) {
        RndDir::PreLoad(d);
    } else {
        SkeletonDir::PreLoad(d);
    }
    Symbol song = TheGameData->GetSong();
    if (!IsProxy() && gLoadingProxyFromDisk && !song.Null()) {
        SongMgr *songMgr = ObjectDir::Main()->Find<SongMgr>("song_mgr", false);
        if (songMgr) {
            const SongMetadata *songData =
                songMgr->Data(songMgr->GetSongIDFromShortName(song, true));
            if (songData->Version() < 11) {
                mUpdateLoader = dynamic_cast<DirLoader *>(TheLoadMgr.AddLoader(
                    FilePath(FileRoot(), songMgr->SongFilePath(song, "_update.milo", 11)),
                    kLoadFront
                ));
            }
        }
    }
    PUSH_REVS(d);
}

void MoveDir::PostLoad(BinStream &bs) {
    POP_REVS(bs);
    if (d.rev < 9) {
        RndDir::PostLoad(d);
    } else {
        SkeletonDir::PostLoad(d);
    }
    if (d.rev < 5) {
        bool b;
        d >> b;
    }
    if (d.rev > 0 && d.rev < 2) {
        String str;
        d >> str;
    }
    if (!IsProxy() || d.rev < 8) {
        if (d.rev > 3 && d.rev < 9) {
            String str;
            d >> str;
        }
        if (d.rev > 5 && d.rev < 32) {
            if (d.rev > 0x1A) {
                ObjPtrVec<HamMove> moves(this, (EraseMode)0, kObjListAllowNull);
                d >> moves;
            } else {
                ObjPtr<HamMove> move(this);
                d >> move;
            }
        }
    }
    if (IsProxy() && d.rev > 10 && d.rev < 0xD) {
        ObjPtr<Character> character(this);
        WorldDir *wDir = TheHamDirector ? TheHamDirector->GetVenueWorld() : nullptr;
        character.Load(d, true, wDir);
    }
    if (IsProxy() && d.rev > 0xC) {
        d >> mFiltersEnabled;
    }
    char buf[0x80];
    if (d.rev < 0x23) {
        if (IsProxy() && d.rev > 0xE) {
            d.ReadString(buf, 0x80);
        }
        if (IsProxy() && d.rev > 0xD) {
            d.ReadString(buf, 0x80);
        }
        if (IsProxy() && d.rev > 0x17) {
            d.ReadString(buf, 0x80);
        }
    }
    if (d.rev > 6) {
        if (d.rev > 9 && d.rev < 18) {
            int x;
            d >> x;
            mShowMoveOverlay = x;
        } else {
            d >> mShowMoveOverlay;
        }
    }
    if (d.rev > 0xF && d.rev < 0x1F) {
        bool b;
        d >> b;
    }
    if (d.rev > 0x16 && d.rev < 0x22) {
        bool b;
        d >> b;
    }
    if (d.rev > 0x14) {
        if (d.rev > 0x1B) {
            d >> mDebugErrorNodes;
        } else {
            Symbol s;
            d >> s;
        }
    } else if (d.rev > 0x11) {
        int x;
        d >> x;
    }
    if (d.rev > 0x15 && d.rev < 0x1D) {
        bool b;
        d >> b;
    }
    if (d.rev > 0x19 && d.rev < 0x21) {
        int x;
        d >> x;
        bool b;
        d >> b;
        int y, z;
        d >> y >> z;
        for (int i = 0; i < 3; i++) {
            d >> b >> b;
        }
    }
    if (d.rev > 0x13) {
        d >> mImportClipPath;
    }
    if (d.rev < 0x19) {
        if (d.rev > 0x14) {
            int x;
            d >> x;
            Symbol s;
            for (int i = 0; i < x; i++) {
                int n;
                d >> s >> n;
            }
        } else if (d.rev > 0xB) {
            int max = 5;
            if (d.rev < 0x11) {
                max = 4;
            }
            for (int i = 0; i < max; i++) {
                int x;
                d >> x;
            }
        }
    }
    Symbol filterVersion;
    static Symbol ham1("ham1");
    static Symbol ham2("ham2");
    if (d.rev < 0x1A) {
        filterVersion = ham1;
    } else if (d.rev < 0x1E) {
        filterVersion = ham2;
    } else {
        d >> filterVersion;
    }
    SetFilterVersion(filterVersion);
    if (mUpdateLoader) {
        ObjectDir *loaderDir = mUpdateLoader->GetDir();
        RELEASE(mUpdateLoader);
        if (loaderDir) {
            for (ObjDirItr<Hmx::Object> it(loaderDir, true); it != nullptr; ++it) {
                Hmx::Object *cur = it;
                if (cur != loaderDir) {
                    const char *curName = cur->Name();
                    HamMove *move = dynamic_cast<HamMove *>(cur);
                    if (move) {
                        HamMove *find = Find<HamMove>(curName, false);
                        if (find) {
                            find->Update(move);
                        }
                    } else {
                        ObjectDir *dir = dynamic_cast<ObjectDir *>(cur);
                        if (dir && !*dir->GetPathName()) {
                            continue;
                        } else {
                            Hmx::Object *find = Find<Hmx::Object>(curName, false);
                            if (find) {
                                delete find;
                            }
                            it->SetName(curName, this);
                        }
                    }
                }
            }
            delete loaderDir;
        } else {
            MILO_NOTIFY("%s has no associated update file for song", PathName(this));
        }
    }
    static Symbol DLC_UPDATE_FONTS("DLC_UPDATE_FONTS");
    DataArray *updateArray = DataGetMacro(DLC_UPDATE_FONTS);
    for (int i = 0; i < updateArray->Size(); i++) {
        char buffer[256];
        String curStr(updateArray->Str(i));
        strcpy(buffer, MakeString("%s_%s", curStr, SystemLanguage()));
        AddClassExt(buffer, RndFont::StaticClassName());
        RndFont *updateFont = Find<RndFont>(buffer, false);
        if (updateFont) {
            FilePath path;
            if (ResourceDirBase::MakeResourcePath(
                    path, "HamLabel", "UILabelDir", curStr.c_str()
                )) {
                ObjDirPtr<UILabelDir> labelDirPtr;
                labelDirPtr.LoadFile(path, false, true, kLoadFront, false);
                if (labelDirPtr.IsLoaded()) {
                    RndFontBase *font = labelDirPtr->FontObj(gNullStr);
                    MILO_ASSERT(font, 0xA52);
                    ReplaceObject(font, updateFont, false, false, true);
                    mAltFontDirs.push_back(labelDirPtr);
                }
            }
        }
    }
    if (d.rev < 3 && !IsProxy()) {
        MILO_NOTIFY(
            "%s MoveDir older than version 3, need to resave this file", PathName(this)
        );
    }
    if (TheLoadMgr.EditMode()) {
        if (mFiltersEnabled) {
            MiloInit();
        }
    } else {
        mSongRecordClip = nullptr;
    }
}

void MoveDir::DrawShowing() {
    if (IsProxy()) {
        if (mDebugCollision) {
            SongCollision *col = Find<SongCollision>("SongCollision", false);
            if (col) {
                int beat = TheTaskMgr.Beat();
                if (mDebugCollisionBeat != beat) {
                    mDebugCollisionBeat = beat;
                    MILO_ASSERT(TheHamDirector, 0xAB1);
                    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                        HamCharacter *hChar = TheHamDirector->GetCharacter(i);
                        if (hChar) {
                            mDebugCollisionXfms[i] = hChar->WorldXfm();
                        }
                    }
                }
                Difficulty diffs[MAX_NUM_PLAYERS];
                for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                    diffs[i] = TheGameData->Player(i)->GetDifficulty();
                }
                std::vector<SongCollisionOutput> songCollisionOutputs;
                col->IsCollision(
                    beat, beat + 1, diffs, mDebugCollisionXfms, &songCollisionOutputs
                );
                for (int i = 0; i < songCollisionOutputs.size(); i++) {
                    SongCollisionOutput &curOutput = songCollisionOutputs[i];
                    Hmx::Color color(0.8f, 0.8f, 0.8f);
                    Hmx::Color color20;
                    if (curOutput.mCollision) {
                        color20.Set(1, 0, 0);
                    } else {
                        color20.Set(0, 1, 0);
                    }
                    for (int j = 0; j < 2; j++) {
                        const Vector3 &v = curOutput.mPlayerXfms[j].v;
                        UtilDrawSphere(v, 1, color, nullptr);
                        UtilDrawString(MakeString("%i:%i", j, beat + i), v, color);
                        TheRnd.DrawLine(v, curOutput.mMinOffsets[j], color, false);
                        UtilDrawSphere(curOutput.mMinOffsets[j], 1, color, nullptr);
                        TheRnd.DrawLine(v, curOutput.mMaxOffsets[j], color, false);
                        UtilDrawSphere(curOutput.mMaxOffsets[j], 1, color, nullptr);
                    }
                    for (int j = 0; j < 2; j++) {
                        const Vector3 &v = curOutput.mPlayerXfms[j].v;
                        Vector3 vsub;
                        Add(v, curOutput.mCollideProjections[j], vsub);
                        TheRnd.DrawLine(v, vsub, color20, false);
                        UtilDrawSphere(vsub, 2, color20, nullptr);
                        UtilDrawString(MakeString("%i", j), vsub, color20);
                    }
                }
            }
        }
    } else if (TheLoadMgr.EditMode()) {
        if (mDancerSequence) {
            ObjDirItr<SkeletonViz> it(this, true);
            if (it) {
                StubCameraInput input;
                input.PollTracking();
                const DancerSkeleton *skel = mDancerSequence->CurSkeleton();
                if (skel) {
                    it->Visualize(input, *skel, nullptr, false);
                }
            }
        } else {
            SkeletonDir::DrawShowing();
        }
    }
}

void MoveDir::Poll() {
    SkeletonDir::Poll();
    mDancerViz->Poll();
    if (TheHamDirector) {
        int curMeasure = MoveIdx();
        for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
            HamMove *oldMove = mCurMove[i];
            mCurMove[i] = nullptr;
            mPrevMove[i] = oldMove;
            MovePlayerData &curPlayerData = mMovePlayerData[i];
            auto &keys = curPlayerData.mMoveKeys;
            if (curMeasure >= 0 && curMeasure < keys.size()) {
                mCurMove[i] = keys[curMeasure].move;
            }
            MoveRating oldRating = mCurMoveRating[i];
            mCurMoveRating[i] = kMoveRatingOk;
            mCurMovePrevRating[i] = oldRating;
            float oldRes = mCurMoveNormalizedResult[i];
            mCurMoveNormalizedResult[i] = 0;
            mCurMovePrevNormalizedResult[i] = oldRes;

            if (mCurMove[i]) {
                std::pair<DetectFrame *, DetectFrame *> frames;
                DetectRange(curPlayerData.mDetectFrames, frames, curMeasure, curMeasure);
                float frac = DetectFrac(i, mCurMove[i], frames);
                mCurMoveRating[i] =
                    DetectFracToMoveRating(frac, mCurMove[i]->RatingOverride());
                mCurMoveNormalizedResult[i] =
                    DetectFracToRatingFrac(frac, mCurMove[i]->RatingOverride());
            }
            mSmoothers[i].Smooth(
                mCurMoveNormalizedResult[i],
                TheMaster && TheMaster->Pos1().GetBeat() == 3
                    ? TheTaskMgr.DeltaUISeconds() * 4.0f
                    : TheTaskMgr.DeltaUISeconds()
            );
            if (mCurMoveRating[i] <= kMoveRatingPerfect
                && mCurMovePrevRating[i] > kMoveRatingPerfect) {
                static Symbol passed_move_p1("passed_move_p1");
                static Symbol passed_move_p2("passed_move_p2");
                TheHamProvider->Export(
                    Message(i == 0 ? passed_move_p1 : passed_move_p2, mCurMove[i]->Name()),
                    true
                );
            }
        }
        if ((mCurMoveRating[0] <= kMoveRatingPerfect
             || mCurMoveRating[1] <= kMoveRatingPerfect)
            && mCurMovePrevRating[0] > kMoveRatingPerfect
            && mCurMovePrevRating[1] > kMoveRatingPerfect) {
            static Message msg_passed_move("passed_move");
            TheHamProvider->Export(msg_passed_move, true);
        }
    }
}

void MoveDir::Enter() {
    PanelDir::Enter();
    int i13 = 0;
    if (TheHamDirector) {
        std::vector<HamMoveKey> hamMoveKeys;
        for (int i = 0; i < kNumDifficultiesDC2; i++) {
            TheHamDirector->MoveKeys((Difficulty)i, this, hamMoveKeys);
            int numKeys = hamMoveKeys.size();
            MaxEq(i13, numKeys);
            if (i == kDifficultyEasy) {
                while (--numKeys > 0) {
                    HamMoveKey &curKey = hamMoveKeys[numKeys];
                    if (curKey.move && curKey.move->IsFinalPose()) {
                        int tmp = curKey.beat / -4.0f;
                        mFinishingMoveMeasure = 1 - tmp;
                    }
                }
            }
        }
    }

    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        MovePlayerData &cur = mMovePlayerData[i];
        cur.mCurrentMove = nullptr;
        cur.mMoveKeys.reserve(i13);
        cur.mDetectFrames.reserve(i13 * 16);
    }

    if (!TheLoadMgr.EditMode()) {
        mGamePanel = ObjectDir::Main()->Find<Hmx::Object>("game_panel", false);
        mDebugErrorNodes = 0;
        SetFiltersEnabled(true);
        mLastMoveSeconds = -1;
    } else {
        mGamePanel = nullptr;
    }

    if (TheHamDirector) {
        if (TheLoadMgr.EditMode()) {
            ResetDetection();
        }
        WorldDir *wDir = TheHamDirector->GetVenueWorld();
        if (wDir) {
            for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                MovePlayerData &cur = mMovePlayerData[i];
                ObjectDir *playerDir =
                    wDir->Find<ObjectDir>(MakeString("player%i", i), false);
                if (playerDir) {
                    cur.mCharFeedback =
                        playerDir->Find<CharFeedback>("char_feedback.cf", false);
                }
                if (cur.mCharFeedback) {
                    cur.mCharFeedback->ResetErrors();
                }
                cur.mPhraseMeter =
                    wDir->Find<HamPhraseMeter>(MakeString("phrase_meter%i", i), false);
                cur.mTextFeedback =
                    wDir->Find<RndDrawable>(MakeString("text_feedback%i", i), false);
            }
        }
        delete mFilterQueue;
        mFilterQueue = new FilterQueue();
        RELEASE(mAsyncDetector);
        mAsyncDetector = new MoveAsyncDetector(this);
        mDancerViz->Init();
        if (TheMaster) {
            static Symbol stream_jump("stream_jump");
            static Symbol beat("beat");
            TheMaster->AddSink(this, stream_jump);
            TheMaster->AddSink(this, beat);
        }
    }
}

void MoveDir::Exit() {
    PanelDir::Exit();
    if (TheMaster) {
        TheMaster->RemoveSink(this);
    }
}

void MoveDir::Update(const SkeletonUpdateData &data) {
    if (mFilterQueue) {
        mFilterQueue->Poll(data);
    }
}

void MoveDir::PostUpdate(const SkeletonUpdateData *data) {
    if (data) {
        if (mSongRecordClip) {
            mSongRecordClip->PollRecording(data->mFrame);
        }
        if (mSongRecordClip2) {
            mSongRecordClip2->PollRecording(data->mFrame);
        }
        if (mSongRecordClip3) {
            mSongRecordClip3->PollRecording(data->mFrame);
        }
        if (TheLoadMgr.EditMode()) {
            MILO_ASSERT(TheGameData, 0x387);
            TheGameData->AutoAssignSkeletons(data);
        }
        if (mOverlay->Showing()) {
            if (mSongPlayClip && mDebugLatencyOffset) {
                SkeletonFrame skeletonFrame;
                if (mSongPlayClip->SkeletonFrameAt(
                        sLatencySeconds + SongSeconds(), skeletonFrame
                    )) {
                    mVizSkeleton.Poll(0, skeletonFrame);
                }
            } else {
                const Skeleton *playerSkeleton =
                    TheGameData->Player(0)->GetSkeleton(data->mAllSkeletons);
                if (playerSkeleton) {
                    mVizSkeleton = *playerSkeleton;
                }
            }
        }
    }
    PostUpdateFilters();
    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
        HamMove *curMove = mMovePlayerData[i].mCurrentMove;
        if (!mFiltersEnabled || !curMove || curMove->IsRest()) {
            if (mMovePlayerData[i].mCharFeedback) {
                mMovePlayerData[i].mCharFeedback->ResetErrors();
            }
        }
    }
    FinalPoseStateMachine();
}

void MoveDir::Draw(const BaseSkeleton &baseSkeleton, SkeletonViz &skeletonViz) {
    if (mDrawDancerSkeleton) {
        int disp_ms = mDrawDancerSkeleton->ElapsedMs();
        if (disp_ms != -1) {
            for (int i = 0; i < kNumJoints; i++) {
                Vector3 vdisp;
                int actual_ms;
                mDrawDancerSkeleton->Displacement(
                    nullptr, kCoordCamera, (SkeletonJoint)i, disp_ms, vdisp, actual_ms
                );
                MILO_ASSERT(disp_ms == actual_ms, 0x50F);
                Vector3 camJointPos = mDrawDancerSkeleton->CamJointPos((SkeletonJoint)i);
                Vector3 vdiff;
                Subtract(camJointPos, vdisp, vdiff);
                Hmx::Color color(0.3f, 0.6f, 0.3f);
                mDancerViz->DrawLine3D(vdiff, camJointPos, 0.01f, color, nullptr);
            }
        }
    } else if (mFiltersEnabled && mVizDetectFrame) {
        MILO_ASSERT(TheGestureMgr, 0x51A);
        MILO_ASSERT(TheHamDirector, 0x51B);
        MoveMode moveMode = CurrentMoveMode();
        const Skeleton *player_skel = dynamic_cast<const Skeleton *>(&baseSkeleton);
        MILO_ASSERT(player_skel, 0x51F);
        SkeletonUpdateHandle handle = SkeletonUpdate::InstanceHandle();
        float songSpeed = SongSpeed();
        ErrorFrameInput input(
            handle.History(),
            mVizDetectFrame->mDancerFrame->mSkeleton,
            *player_skel,
            songSpeed
        );
        ErrorNode **errorNodes = mFilterVer->mNodes;
        for (int i = 0; i < mFilterVer->NumNodes(); i++) {
            ErrorNode *node = errorNodes[i];
            if (node->IsTypeJointMatch(mDebugErrorNodes)) {
                ErrorNodeInput nodeInput;
                mFilterVer->NodeInput(i, mVizDetectFrame, moveMode, nodeInput);
                node->VizError(skeletonViz, input, nodeInput);
            }
        }
    }
}

float MoveDir::UpdateOverlay(RndOverlay *overlay, float top_y) {
    if (mFiltersEnabled) {
        HamMove *curMove = mMovePlayerData[0].mCurrentMove;
        if (curMove) {
            const FilterVersion *fv = curMove->FilterVer();
            SkeletonUpdateHandle handle = SkeletonUpdate::InstanceHandle();
            auto errorNodes = fv->mNodes;
            int numNodes = fv->NumNodes();
            MILO_ASSERT(TheGestureMgr, 0x795);
            MILO_ASSERT(mDancerViz, 0x796);
            MILO_ASSERT(TheHamDirector, 0x797);
            MoveMode moveMode = CurrentMoveMode();
            MoveMirrored mirrored =
                curMove->Mirrored() != false ? kMoveMirrored : kMoveNotMirrored;

            if (sBarHeight == 0) {
                Vector2 v = TheRnd.DrawStringScreen(
                    "W", Vector2(sOverlayLeftX, top_y), sTextColor, false
                );
                sBarHeight = (v.y - top_y) * 0.8f;
            }
            if (mSongPlayClip) {
                top_y = DrawPlayClip(top_y, mSongPlayClip, MoveIdx());
            }

            // draw the filter name - will either be ham1 or ham2
            TheRnd.DrawStringScreen(
                MakeString("%s", fv->mName),
                Vector2(sOverlayLeftX - 0.05f, top_y),
                sTextColor,
                true
            );

            // draw each of the rating names - usually bad/ok/awesome/perfect
            Symbol ratingState;
            float threshold;
            for (int i = 0; i < kNumMoveRatings; i++) {
                RatingStateThreshold(i, ratingState, threshold, curMove->RatingOverride());
                float x = Interp(InterpOverlayX(0), 0.99f, threshold);
                UtilDrawLine(
                    Vector2(x, top_y), Vector2(x, top_y + sBarHeight), sLineColor
                );
                const char *str = strstr(ratingState.Str(), "_");
                if (str) {
                    str++;
                    TheRnd.DrawStringScreen(str, Vector2(x, top_y), sTextColor, true);
                }
            }

            // draw the current measure, move name, possible mirror, and possible %
            // then draw the last poll timer right below it
            float overlayX = InterpOverlayX(0);
            float overlayY = sBarHeight + top_y;
            float overlayDiff = 0.99f - overlayX;
            float frac = curMove->IsRest() ? 0 : DetectFrac(0, -1);
            const char *mirrorText = mirrored == kMoveMirrored ? "(mirror)" : gNullStr;
            top_y = DrawDetectedBar(
                overlayY,
                MakeString("%i %s %s", MoveIdx(), curMove->Name(), mirrorText),
                frac,
                overlayX,
                0.99f,
                false,
                true
            );
            DrawOverlayBar(top_y, overlayX, 0.99f, sBgColor, sBarHeight);
            float right_x = mLastDetectPollMs * 0.0625f;
            DrawOverlayBar(
                top_y,
                overlayX,
                right_x * overlayDiff + overlayX,
                sSuccessColor,
                sBarHeight
            );
            TheRnd.DrawStringScreen(
                MakeString("timer: %.3fms\n", mLastDetectPollMs),
                Vector2(overlayX, top_y),
                sTextColor,
                true
            );

            float rectY = sBarHeight * 2 + top_y;
            float height = sBarHeight;
            if (fv->mType == kFilterVersionHam1) {
                height *= (float)numNodes + 1;
            } else if (fv->mType == kFilterVersionHam2) {
                height *= 2;
            }
            float rectW = InterpOverlayX(-sPrevMoveBeat);
            TheRnd.DrawRectScreen(
                Hmx::Rect(0, rectY, rectW, height),
                Hmx::Color(0.3f, 0.3f, 0.3f, 0.9f),
                nullptr,
                nullptr,
                nullptr
            );
            TheRnd.DrawRectScreen(
                Hmx::Rect(rectW, rectY, InterpOverlayX(sNextMoveBeat + 4), height),
                sBgColor,
                nullptr,
                nullptr,
                nullptr
            );

            if (fv->mType == kFilterVersionHam1) {
                Vector2 v2(sOverlayLeftX, sBarHeight + rectY);
                for (int n = 0; n < numNodes; n++) {
                    ErrorNode *errorNode = errorNodes[n];
                    Vector2 v1 = TheRnd.DrawStringScreen(
                        errorNode->Name().Str(), v2, sTextColor, false
                    );
                    TheRnd.DrawStringScreen(
                        errorNode->Name().Str(),
                        Vector2(v2.x - (v1.x - v2.x), v2.y),
                        sTextColor,
                        true
                    );
                    v2.y += sBarHeight;
                };
            }

            // draw the beat numbers of the current move
            for (int i = 0; i < 5; i++) {
                TheRnd.DrawStringScreen(
                    MakeString("%i", i),
                    Vector2(InterpOverlayX(i), rectY),
                    sLineColor,
                    true
                );
                DrawBeatLine(rectY, height, i, sLineColor);
            }

            float beat = CurMoveBeat();
            int measure = MoveIdx() * 4;
            float f38 = beat - (float)measure;
            float yRatio = TheRnd.YRatio() * sBarHeight * 0.5f;
            MoveFrame *closestMoveFrame = ClosestMoveFrame();
            auto &moveFrames = curMove->GetMoveFrames();
            for (int i = 0; i < moveFrames.size(); i++) {
                const MoveFrame &cur = moveFrames[i];
                const Ham2FrameWeight &wt = cur.FrameWeight(mirrored);
                if (wt.mWeight != 0) {
                    float x = InterpOverlayX(cur.Beat());
                    bool isClosest = &cur == closestMoveFrame;
                    Hmx::Color c49b0 = isClosest ? Hmx::Color(0.8f, 0.8f, 0.8f)
                                                 : Hmx::Color(0.8f, 0.8f, 0);
                    DrawBeatLine(rectY, height, cur.Beat(), c49b0);
                    TheRnd.DrawStringScreen(
                        MakeString("%.2f", cur.Beat()),
                        Vector2(x, rectY - sBarHeight),
                        c49b0,
                        true
                    );
                    if (fv->mType == kFilterVersionHam1) {
                        Vector2 v4b00(x - yRatio, sBarHeight + rectY);
                        for (int n = 0; n < numNodes; n++) {
                            Vector2 v4ad0(x + yRatio, v4b00.y + sBarHeight);
                            UtilDrawRect2D(v4b00, v4ad0, c49b0);
                            v4b00.y += sBarHeight;
                        }
                    }
                }
            }

            std::pair<DetectFrame *, DetectFrame *> range;
            DetectRange(mMovePlayerData[0].mDetectFrames, range, MoveIdx(), MoveIdx());
            if (fv->mType == kFilterVersionHam1) {
                for (DetectFrame *it = range.first; it != range.second; ++it) {
                    const MoveFrame *mf = it->mMoveFrame;
                    float f35 = sBarHeight + rectY;
                    float beatX = InterpOverlayX(mf->Beat());
                    float f45 = beatX - yRatio;
                    for (int n = 0; n < numNodes; n++) {
                        Hmx::Rect r49e0(
                            f45, f35, (beatX + yRatio) - f45, f35 + sBarHeight - f35
                        );
                        const Ham1NodeWeight &wt =
                            mf->NodeWeightHam1(n, moveMode, mirrored);
                        if (wt.mHasError) {
                            float green = 1 - it->BestNodeError(n).x;
                            Hmx::Color c4a30(green * -1 + 1, green, green * 0, 0.5f);
                            TheRnd.DrawRectScreen(r49e0, c4a30, nullptr, nullptr, nullptr);
                        }
                        f35 += sBarHeight;
                    }
                }
            }

            static Symbol merge_moves("merge_moves");
            int mergeMovesProp = TheHamProvider->Property(merge_moves)->Int();
            const DancerSkeleton *skelPtr = nullptr;
            mVizDetectFrame = nullptr;
            if (mergeMovesProp) {
                if (curMove->mDancerSeq) {
                    float f41 = f38 / 4;
                    auto &dancerFrames = curMove->mDancerSeq->GetDancerFrames();
                    int skelIdx = Round((float)(dancerFrames.size() - 1) * f41);
                    skelPtr = &dancerFrames[skelIdx].mSkeleton;
                }
            } else {
                float secs = BeatToSeconds((float)(measure)-sPrevMoveBeat);
                float nextSecs = BeatToSeconds((float)(measure + 4) + sNextMoveBeat);
                const auto &detectFrames = mMovePlayerData[0].mDetectFrames;
                auto it = std::lower_bound(
                    detectFrames.begin(), detectFrames.end(), secs, DetectFrameSecondsCmp()
                );
                float f48 = height + rectY;
                for (; it != detectFrames.end() && it->mSeconds < nextSecs; ++it) {
                    Hmx::Color time_error_color;
                    if (it >= range.first && it < range.second) {
                        time_error_color.Set(1, 1, 1);
                        if (it->mMoveFrame == closestMoveFrame) {
                            mVizDetectFrame = it;
                            skelPtr = &it->mDancerFrame->mSkeleton;
                        }
                    } else {
                        time_error_color.Set(0.6f, 0.6f, 0.6f);
                    }
                    const Ham2FrameWeight &ham2Weight =
                        it->mMoveFrame->FrameWeight(mirrored);
                    if (ham2Weight.mWeight != 0) {
                        Vector2 v48(InterpOverlayX(-sPrevMoveBeat), f48);
                        for (float fIt = secs; fIt < nextSecs; fIt += (1.0f / 30.0f)) {
                            float err = ScaleDistToError(
                                fv->mTimeErrorOp, fabsf(fIt - it->mSeconds)
                            );
                            float curBeat = SecondsToBeat(fIt);
                            float x = InterpOverlayX(curBeat - (float)measure);
                            if (err < 1) {
                                float y = err * height + rectY;
                                UtilDrawLine(v48, Vector2(x, y), time_error_color);
                                v48.y = y;
                            } else if (v48.y < f48) {
                                UtilDrawLine(v48, Vector2(x, f48), time_error_color);
                                v48.y = f48;
                            }
                            v48.x = x;
                        }
                    }

                    float curBeat = SecondsToBeat(it->mSeconds);
                    const DancerSkeleton *curSkel = &it->mDancerFrame->mSkeleton;
                    float xBeat = InterpOverlayX(curBeat - (float)measure);
                    if (curSkel->ElapsedMs() != -1) {
                        TheRnd.DrawStringScreen(
                            MakeString("%i", curSkel->ElapsedMs()),
                            Vector2(xBeat, f48),
                            sTextColor,
                            true
                        );
                    }
                }
            }

            Hmx::Color yellow(1, 1, 0);
            DrawBeatLine(rectY, height, f38, yellow);
            TheRnd.DrawStringScreen(
                MakeString("%.2f", f38), Vector2(InterpOverlayX(f38), rectY), yellow, true
            );
            DrawBeatLine(
                rectY,
                height,
                SecondsToBeat(BeatToSeconds(beat) - sLatencySeconds) - (float)measure,
                Hmx::Color(0, 0.5f, 0)
            );

            top_y = height + sBarHeight + rectY;
            if (fv->mType == kFilterVersionHam2) {
                top_y += sBarHeight;
            }

            float vizH = Max(0.2f, 1.0f - top_y);
            float vizW = TheRnd.YRatio() * vizH;
            Hmx::Rect vizRect(sOverlayLeftX, top_y, vizW, vizH);
            TheRnd.DrawRectScreen(vizRect, sBgColor, nullptr, nullptr, nullptr);

            Vector2 mfVec(sOverlayLeftX, top_y);

            if (closestMoveFrame) {
                TheRnd.DrawStringScreen(
                    MakeString("%.2f", closestMoveFrame->Beat()), mfVec, sTextColor, true
                );
                mDancerViz->SetUsePhysicalCam(true);
                mDancerViz->SetPhysicalCamScreenRect(vizRect);
                if (skelPtr) {
                    StubCameraInput input;
                    input.PollTracking();
                    std::vector<SkeletonCallback *> callbacks;
                    callbacks.push_back(this);
                    mDrawDancerSkeleton = skelPtr;
                    mDancerViz->Visualize(input, *skelPtr, &callbacks, false);
                    mDrawDancerSkeleton = nullptr;
                }
            } else {
                int numDFs = mCurDetectFrames.size();
                mfVec = TheRnd.DrawStringScreen(
                    MakeString("asyc: %d", numDFs), mfVec, sTextColor, true
                );
                if (numDFs != 0) {
                    mDancerViz->SetUsePhysicalCam(true);
                    int ceiled = ceilf(std::sqrt((float)numDFs));
                    float w = vizW / (float)ceiled;
                    float h = vizH / (float)ceiled;
                    int i = 0;
                    for (auto it = mCurDetectFrames.begin(); it != mCurDetectFrames.end();
                         ++it, ++i) {
                        DetectFrame *cur = *it;
                        int x = i % ceiled;
                        int y = i / ceiled;
                        mDancerViz->SetPhysicalCamScreenRect(
                            Hmx::Rect(
                                (float)x * w + vizRect.x, (float)y * h + vizRect.y, w, h
                            )
                        );
                        StubCameraInput input;
                        input.PollTracking();
                        const DancerSkeleton *curSkel = &cur->mDancerFrame->mSkeleton;
                        std::vector<SkeletonCallback *> callbacks;
                        callbacks.push_back(this);
                        mDrawDancerSkeleton = curSkel;
                        mDancerViz->Visualize(input, *curSkel, &callbacks, false);
                    }
                }
            }

            std::vector<SkeletonCallback *> callbacks;
            callbacks.push_back(this);
            Hmx::Rect r2 = vizRect;
            r2.x += vizRect.w + 0.01f;
            TheRnd.DrawRectScreen(r2, sBgColor, nullptr, nullptr, nullptr);
            mDancerViz->SetUsePhysicalCam(true);
            mDancerViz->SetPhysicalCamScreenRect(r2);
            mDancerViz->Visualize(
                *handle.GetCameraInput(), mVizSkeleton, &callbacks, false
            );
            const Vector2 &vret = TheRnd.DrawStringScreen(
                MakeString("latency offset: %s", mDebugLatencyOffset ? "ON" : "OFF"),
                Vector2(r2.x, r2.y),
                sTextColor,
                true
            );
            TheRnd.DrawStringScreen(
                MakeString("rotation: %.2f", mDancerViz->PhysicalCamRotation()),
                Vector2(r2.x, vret.y),
                sTextColor,
                true
            );
            top_y += vizH;
        }
    }
    return top_y;
}

DataNode OnDetectFracToRating(DataArray *a) {
    HamMove *move = a->Size() > 2 ? a->Obj<HamMove>(2) : nullptr;
    const std::vector<float> *ratings = nullptr;
    if (move) {
        ratings = move->RatingOverride();
    }
    return DetectFracToRating(a->Float(1), ratings, nullptr);
}

DataNode OnDetectFracToRatingFrac(DataArray *a) {
    HamMove *move = a->Obj<HamMove>(2);
    return DetectFracToRatingFrac(a->Float(1), move->RatingOverride());
}

DataNode OnRatingStateToIndex(DataArray *a) { return RatingStateToIndex(a->Sym(1)); }

DataNode OnGetScoreBonus(DataArray *a) {
    HamMove *move = a->Size() > 2 ? a->Obj<HamMove>(2) : nullptr;
    const std::vector<float> *ratings = nullptr;
    if (move) {
        ratings = move->RatingOverride();
    }
    return GetScoreBonus(a->Float(1), ratings);
}

void MoveDir::Init() {
    MoveDir::Register();
    DataArray *cfg = SystemConfig()->FindArray("scoring", false);
    if (cfg) {
        LoadScoring(cfg);
    }
    DataRegisterFunc("detect_frac_to_rating", OnDetectFracToRating);
    DataRegisterFunc("detect_frac_to_rating_frac", OnDetectFracToRatingFrac);
    DataRegisterFunc("rating_state_to_index", OnRatingStateToIndex);
    DataRegisterFunc("get_score_bonus", OnGetScoreBonus);
}

void MoveDir::ClearLimbFeedback(int player) {
    MILO_LOG("MoveDir::ClearLimbFeedback(int player = %d)\n", player);
    CharFeedback *feedback = mMovePlayerData[player].mCharFeedback;
    HamPlayerData *hpd = TheGameData->Player(player);
    if (feedback && hpd) {
        feedback->ResetErrors();
        for (int i = 0; i < 4; i++) {
            feedback->UpdateLimb(i, false);
        }
    }
}

void MoveDir::SetFiltersEnabled(bool enabled) {
    mFiltersEnabled = enabled;
    if (mFiltersEnabled && TheLoadMgr.EditMode()) {
        MiloInit();
    }
}

void MoveDir::SetFilterVersion(Symbol version) {
    for (int i = 0; i < sFilterVersions.size(); i++) {
        if (sFilterVersions[i]->mName == version) {
            mFilterVer = sFilterVersions[i];
            return;
        }
    }
    MILO_FAIL("Could not find filter version %s", version);
}

const FilterVersion *MoveDir::FindFilterVersion(FilterVersionType fvt) {
    for (std::vector<FilterVersion *>::iterator it = sFilterVersions.begin();
         it != sFilterVersions.end();
         ++it) {
        if ((*it)->mType == fvt)
            return *it;
    }
    return nullptr;
}

HamMove *MoveDir::CurrentMove(int player) const {
    MILO_ASSERT((0) <= (player) && (player) < (2), 0x164);
    return mMovePlayerData[player].mCurrentMove;
}

int MoveDir::MoveIdx() const { return TheTaskMgr.GetSongPos().mMeasure; }
int MoveDir::MoveBeat() const { return TheTaskMgr.GetSongPos().mBeat; }
float MoveDir::CurMoveBeat() { return TheTaskMgr.GetSongPos().mTotalBeat; }

void MoveDir::SetMoveOverlay(bool overlay) {
    if (!mFiltersEnabled && TheLoadMgr.EditMode()) {
        SetFiltersEnabled(true);
    }
    mShowMoveOverlay = overlay;
    mOverlay->SetShowing(overlay);
}

SkeletonClip *MoveDir::ImportClip(bool prompt) {
    if (mImportClipPath.empty()) {
        MILO_NOTIFY("Set import_clip_path first");
        return nullptr;
    } else {
        const char *filename = FileGetName(mImportClipPath.c_str());
        SkeletonClip *clip = Find<SkeletonClip>(filename, false);
        if (clip) {
            MILO_LOG("%s already exists, not importing\n", filename);
        } else {
            clip = Hmx::Object::New<SkeletonClip>();
            clip->SetName(filename, this);
            clip->SetPath(mImportClipPath.c_str());
        }
        return clip;
    }
}

void MoveDir::StopSongRecord() {
    if (mSongRecordClip && mSongRecordClip->IsRecording()) {
        mSongRecordClip->StopRecording();
        if (mSongRecordClip2)
            mSongRecordClip2->StopRecording();
    } else {
        MILO_NOTIFY("Start recording first");
    }
}

void MoveDir::FlushMoveRecord() {
    SkeletonClip *clip = mSongRecordClip3;
    if (clip) {
        String clipName = RecordClipName("ktb", -1);
        clip->FlushMoveRecord(clipName.c_str());
    } else {
        MILO_NOTIFY("skeleton recording not yet active");
    }
}

void MoveDir::SwapMoveRecord() {
    SkeletonClip *clip = mSongRecordClip3;
    if (clip) {
        clip->SwapMoveRecord();
    } else {
        MILO_NOTIFY("skeleton recording not yet active");
    }
}

HamMove *MoveDir::GetMoveAtMeasure(int player, int measure) {
    static Symbol move("move");
    HamPlayerData *hpd = TheGameData->Player(player);
    Keys<Symbol, Symbol> *keys =
        TheHamDirector->GetPropKeys(hpd->GetDifficulty(), move)->AsSymbolKeys();
    return Find<HamMove>((*keys)[measure].value.Str(), false);
}

DancerSequence *MoveDir::PerformanceSequence(Difficulty diff) {
    MILO_ASSERT((0) <= (diff) && (diff) < (kNumDifficulties), 0x207);
    Symbol diffSym = DifficultyToSym(diff);
    const char *seqName = MakeString("performance_%s.seq", diffSym);
    return Find<DancerSequence>(seqName, false);
}

void MoveDir::FinishGameRecord() {
    MILO_ASSERT(!TheLoadMgr.EditMode(), 0x604);
    if (mSongRecordClip) {
        MILO_LOG("Finishing song recording: %s\n", mSongRecordClip->Path());
        mSongRecordClip->StopRecording();
        RELEASE(mSongRecordClip);
    }
    if (mSongRecordClip2) {
        MILO_LOG("Finishing song recording: %s\n", mSongRecordClip2->Path());
        mSongRecordClip2->StopRecording();
        RELEASE(mSongRecordClip2);
    }
    RELEASE(mSongRecordClip3);
}

void MoveDir::SetupSongRecordClip() {
    static Symbol rhythm_battle("rhythm_battle");
    bool b1 = mGamePanel && mGamePanel->Type() == rhythm_battle;
    bool b7 = false;
    if (mGamePanel) {
        static Message msg("is_game_over");
        b7 = mGamePanel->Handle(msg, true).Int();
    }
    if (!b7) {
        const char *modeStr;
        if (b1) {
            modeStr = "ktb";
        } else if (TheHamDirector->InPracticeMode()) {
            modeStr = "bid";
        } else
            modeStr = "pi";
        if (sGameRecord && !mSongRecordClip) {
            unsigned int x = sGameRecord2Player;
            if (x) {
                SetupRecordClip(mSongRecordClip, 0, 0, modeStr, this);
                SetupRecordClip(mSongRecordClip2, 1, 1, modeStr, this);
            } else {
                SetupRecordClip(mSongRecordClip, x, -1, modeStr, this);
            }
        }
        if (b1 && !mSongRecordClip3) {
            SetupRecordClip(mSongRecordClip3, 2, 0, modeStr, this);
        }
    }
}

void MoveDir::SetDancerSequence(DancerSequence *seq) { mDancerSequence = seq; }

void MoveDir::LoadScoring(const DataArray *cfg) {
    static Symbol min_frame_dist_beats("min_frame_dist_beats");
    cfg->FindData(min_frame_dist_beats, HamMove::sMinFrameDistBeats);
    static Symbol latency_offset("latency_offset");
    cfg->FindData(latency_offset, sLatencySeconds);
    sLatencySeconds /= 1000;
    static Symbol plf_min_time_error("plf_min_time_error");
    sPLFMinTimeError = cfg->FindFloat(plf_min_time_error);
    ScoreUtlInit(cfg);
    DeleteAll(sFilterVersions);
    DataArray *versionsArr = cfg->FindArray("versions");
    for (int i = 1; i < versionsArr->Size(); i++) {
        sFilterVersions.push_back(FilterVersion::Create(versionsArr->Array(i)));
    }
    MILO_ASSERT(!sFilterVersions.empty(), 0x2E2);
}

void MoveDir::ReloadScoring() {
    MILO_ASSERT(TheLoadMgr.EditMode(), 0x1268);
    DataArray *cfg = SystemConfig("scoring");
    DataArray *file = DataReadFile(cfg->Array(1)->File(), true);
    LoadScoring(file);
    ScoreUtlInit(file);
    Enter();
    file->Release();
}

void MoveDir::ResetDetection() {
    if (TheHamDirector) {
        if (SkeletonUpdate::HasInstance()) {
            SkeletonUpdateHandle handle = SkeletonUpdate::InstanceHandle();
            if (!handle.HasCallback(this)) {
                handle.AddCallback(this);
            }
        }
        MILO_ASSERT(TheGameData, 0x642);
        for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
            HamPlayerData *player_data = TheGameData->Player(i);
            MILO_ASSERT(player_data, 0x646);
            if (player_data->IsPlaying()) {
                ResetDetectFrames(i, player_data->GetDifficulty());
            }
        }
        SetupSongRecordClip();
    }
}

void MoveDir::SetSongPlayClip(SkeletonClip *clip) {
    if (!mFiltersEnabled && clip) {
        SetFiltersEnabled(true);
    }
    if (mSongRecordClip && mSongRecordClip->IsRecording()) {
        MILO_NOTIFY("Can't set play clip while recording");
    } else {
        mSongPlayClip = clip;
        SetSkeletonClip(clip);
        ResetDetection();
        TheGameData->UnassignSkeletons();
    }
}

void MoveDir::MiloUpdate() {
    SkeletonDir::MiloUpdate();
    MILO_ASSERT(TheGestureMgr, 0xB14);
    SetCurrentMove(0, mMovePlayerData[0].mCurrentMove);
    SetMoveOverlay(mShowMoveOverlay);
    SetSongPlayClip(mSongPlayClip);
}

DataNode MoveDir::OnStreamJump(const DataArray *) {
    if (mDebugLoop) {
        ResetDetection();
        mLastMoveSeconds = -1;
    }
    return 0;
}

void MoveDir::OnBeat() {
    if (TheMaster && (int)TheMaster->TotalBeat2() % 4 == 3
        && (int)TheMaster->TotalBeat1() % 4 == 0) {
        for (int i = 0; i < 2; i++) {
            mSmoothers[i].ForceValue(0);
        }
    }
}

void MoveDir::SetDebugLoop(bool loop) { mDebugLoop = loop; }

PracticeSection *MoveDir::GetPracticeSection(Difficulty diff) {
    for (ObjDirItr<PracticeSection> it(this, true); it != nullptr; ++it) {
        if (it->GetDifficulty() == diff) {
            return it;
        }
    }
    return nullptr;
}

DancerSequence *MoveDir::SkillsSequence(Difficulty diff, Symbol s1, Symbol s2) {
    PracticeSection *section = GetPracticeSection(diff);
    if (section) {
        return section->SequenceForDetection(s1, s2);
    } else {
        return nullptr;
    }
}

void MoveDir::SetCurrentMove(int player, HamMove *move) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x563);
    MovePlayerData &mpd = mMovePlayerData[player];
    HamPhraseMeter *hpm = mpd.mPhraseMeter;
    if (hpm) {
        hpm->SetRatingFrac(0, -1);
        hpm->SetShowing(
            move && move->Scored() && TheGameData->Player(player)->IsPlaying()
            && !InGracePeriod(player)
        );
    }
    if (mpd.mTextFeedback) {
        mpd.mTextFeedback->SetShowing(mpd.mFinalPoseState == 0);
    }
    mpd.mCurrentMove = move;
    if (move) {
        float f8 = CurMoveBeat() - MoveIdx() * 4;
        float f9 = BeatToSeconds(f8);
        f9 = (BeatToSeconds(f8 + 4.0f) - f9) * 1000.0f;
        if (TheMaster && TheMaster->GetAudio()
            && TheMaster->GetAudio()->GetSongStream()) {
            f9 = f9 / TheMaster->GetAudio()->GetSongStream()->GetSpeed();
        }
        if (move->SuppressGuideGesture()) {
            XNuiDelayUI((int)f9);
        }
        if (move->SuppressPracticeOptions()) {
            static Message suppressMsg("begin_suppress_practice_options", 0);
            suppressMsg[0] = f9 / 1000.0f;
            TheHamProvider->Handle(suppressMsg, false);
        }
    }
    mOverlay->SetCallback(this);
}

float MoveDir::SongSeconds() {
    float secs = TheTaskMgr.Seconds(TaskMgr::kTaskTRVideo);
    if (TheMaster && TheMaster->GetAudio() && TheMaster->GetAudio()->GetSongStream()) {
        float time =
            TheMaster->GetAudio()->GetSongStream()->GetJumpBackTotalTime(secs * 1000.f);
        secs += time / 1000.0f;
    }
    return secs;
}

float MoveDir::SongSpeed() const {
    if (TheMaster) {
        return TheMaster->GetAudio()->GetSongStream()->GetSpeed();
    } else {
        return 1;
    }
}

float MoveDir::DetectRangePSNR(
    const std::pair<const DetectFrame *, const DetectFrame *> &detectFrames,
    const FilterVersion *fv
) const {
    MILO_ASSERT(fv->mType == kFilterVersionHam2, 0x1E8);
    float ret = 0;
    MoveMode moveMode = CurrentMoveMode();
    for (const DetectFrame *it = detectFrames.first; it != detectFrames.second; ++it) {
        const Ham2FrameWeight &wt = it->mMoveFrame->FrameWeight(it->mMirrored);
        float cmp = wt.mWeight;
        if (cmp > 0 && it->HasScore()) {
            ret += it->Score(fv, moveMode) * cmp;
        }
    }
    return ret;
}

float MoveDir::DetectRangeFrac(
    const std::pair<DetectFrame *, DetectFrame *> &detectFrames, const FilterVersion *fv
) const {
    MILO_ASSERT(fv->mType == kFilterVersionHam1, 0x1D5);
    int idx = 0;
    float ret = 0;
    MoveMode moveMode = CurrentMoveMode();
    for (DetectFrame *it = detectFrames.first; it != detectFrames.second; ++it, ++idx) {
        ret += it->Score(fv, moveMode);
    }
    if (idx > 0) {
        return Clamp(0.0f, 1.0f, ret / (float)idx);
    } else {
        return 0;
    }
}

bool MoveDir::InGracePeriod(int player) {
    Hmx::Object *provider = TheGameData->Player(player)->Provider();
    if (!provider) {
        return false;
    }
    static Symbol start_score_move_index("start_score_move_index");
    const DataNode *prop = provider->Property(start_score_move_index, false);
    if (!prop) {
        return false;
    } else {
        return MoveIdx() < prop->Int();
    }
}

MoveFrame *MoveDir::ClosestMoveFrame() {
    struct FilterFrameDist {
        FilterFrameDist(float beat) : kBeat(beat) {}
        bool operator()(const MoveFrame &frame1, const MoveFrame &frame2) const {
            return fabsf(frame1.Beat() - kBeat) < fabsf(frame2.Beat() - kBeat);
        }

        const float kBeat; // 0x0
    };
    HamMove *move = mMovePlayerData[0].mCurrentMove;
    if (!move)
        return nullptr;

    int measure = MoveIdx();
    float beat = CurMoveBeat();
    int measureBeats = measure * 4;
    std::vector<MoveFrame> &frames = move->GetMoveFrames();
    MoveFrame *ret = std::min_element(
        frames.begin(), frames.end(), FilterFrameDist(beat - (float)measureBeats)
    );
    return ret != frames.end() ? ret : nullptr;
}

float MoveDir::DetectFrac(
    int player, const HamMove *move, const std::pair<DetectFrame *, DetectFrame *> &range
) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x187);
    MILO_ASSERT(TheGameData, 0x188);
    MILO_ASSERT(move, 0x189);
    const FilterVersion *fv = move->FilterVer();
    float frac;
    if (fv->mType == kFilterVersionHam2) {
        frac = move->PSNRToDetectFrac(DetectRangePSNR(range, fv));
    } else {
        frac = DetectRangeFrac(range, fv);
    }
    Symbol autoplay = TheGameData->Player(player)->Autoplay();
    if (!autoplay.Null()) {
        static Symbol maximum("maximum");
        if (autoplay == maximum) {
            frac = 1;
        } else {
            frac = RatingToDetectFrac(autoplay, move->RatingOverride());
        }
        if (range.first != range.second) {
            int i8 = 0;
            int i7 = 0;
            for (DetectFrame *it = range.first; it != range.second; ++it) {
                const Ham2FrameWeight &wt = it->mMoveFrame->FrameWeight(it->mMirrored);
                if (wt.mWeight != 0) {
                    i8++;
                    if (it->HasScore()) {
                        i7++;
                    }
                }
            }
            if (i8 != 0) {
                frac *= (float)i7 / (float)i8;
            }
        }
    }
    return frac;
}

void MoveDir::DetectRange(
    std::vector<DetectFrame> &frames,
    std::pair<DetectFrame *, DetectFrame *> &range,
    int start_move_idx,
    int end_move_idx
) {
    range.first = std::lower_bound(
        frames.begin(), frames.end(), start_move_idx, DetectFrameMoveIdxCmp()
    );
    range.second = std::upper_bound(
        frames.begin(), frames.end(), end_move_idx, DetectFrameMoveIdxCmp()
    );
}

float MoveDir::DetectFrac(int player, int bar) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x16A);
    int u2 = MoveIdx();
    if (bar == -1) {
        bar = u2;
    }

    MovePlayerData &mpd = mMovePlayerData[player];
    auto &keys = mpd.mMoveKeys;
    HamMove *move = nullptr;
    if (bar >= 0 && bar < keys.size()) {
        move = keys[bar].move;
    }

    if (!move) {
        return 0;
    } else {
        std::pair<DetectFrame *, DetectFrame *> range;
        DetectRange(mpd.mDetectFrames, range, bar, bar);
        if (range.first == range.second) {
            return mAsyncDetector->MoveRatingFrac(
                player, (MoveAsyncDetector::RatingBar)(u2 != bar), move
            );
        } else {
            return DetectFrac(player, move, range);
        }
    }
}

void MoveDir::EnqueueDetectFrames(
    float seconds,
    int player,
    std::vector<DetectFrame> &detect_frames,
    const FilterVersion *fv
) {
    MILO_ASSERT(mFilterQueue, 0x536);
    MILO_ASSERT_RANGE(player, 0, 2, 0x537);
    MILO_ASSERT(TheHamDirector, 0x538);

    std::pair<DetectFrame *, DetectFrame *> range;
    int measure = MoveIdx();
    DetectRange(detect_frames, range, measure - 1, measure + 1);
    CurrentMoveMode();
    DetectFrame *toInsert = nullptr;
    for (DetectFrame *it = range.first; it != range.second; ++it) {
        float f12 = ScaleDistToError(fv->mTimeErrorOp, fabsf(it->mSeconds - seconds));
        if (f12 < 1) {
            mFilterQueue->EnqueueFrame(player, f12, seconds - it->mSeconds, it, fv);
            if (f12 <= 1000) {
                toInsert = it;
            }
        }
    }
    if (toInsert) {
        mCurDetectFrames.insert(toInsert);
    }
}

void MoveDir::ResetDetectFrames(int player, Difficulty diff) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x678);
    MILO_ASSERT_RANGE(diff, 0, kNumDifficulties, 0x679);
    MILO_ASSERT(TheHamDirector, 0x67A);
    SetupSongRecordClip();
    if (mFilterQueue) {
        mFilterQueue->CancelJob();
    }
    auto &mpd = mMovePlayerData[player];
    mLastMoveSeconds = -1;
    mpd.mFinalPoseState = kFinalPoseInit;
    mpd.mDetectFrames.clear();
    if (diff != kDifficultyBeginner) {
        DancerSequence *seq;
        if (TheHamDirector->InPracticeMode()) {
            Symbol start = TheHamDirector->PracticeStart();
            Symbol end = TheHamDirector->PracticeEnd();
            seq = SkillsSequence(diff, start, end);
        } else {
            seq = PerformanceSequence(diff);
        }
        if (!seq) {
            MILO_NOTIFY(
                "%s: could not find %s DancerSequence (%s)",
                PathName(this),
                DifficultyToSym(diff),
                TheHamDirector->InPracticeMode() ? "skills" : "perform"
            );
        } else {
            auto &dancerFrames = seq->GetDancerFrames();
            if (dancerFrames.empty()) {
                MILO_LOG(
                    "%s %s: could not reset detect frames, no DancerFrames\n",
                    PathName(this),
                    DifficultyToSym(diff)
                );
            } else {
                auto dancerFrameIt = dancerFrames.begin();
                auto &moveKeys = mpd.mMoveKeys;
                int moveKeysCap = moveKeys.capacity();
                TheHamDirector->MoveKeys(diff, this, moveKeys);
                if (moveKeys.size() > moveKeysCap) {
                    unsigned int moveKeysSize = moveKeys.size();
                    MILO_NOTIFY(
                        "%s move keys size (%i) above capacity (%i)",
                        PathName(this),
                        moveKeysSize,
                        moveKeysCap
                    );
                }
                int detectFramesCap = mpd.mDetectFrames.capacity();
                for (int i = 0; i < moveKeys.size(); i++) {
                    if (dancerFrameIt->mMoveIdx == i) {
                        auto &curMoveKey = moveKeys[i];
                        HamMove *move = curMoveKey.move;
                        auto &moveFrames = move->GetMoveFrames();
                        MoveMirrored mirrored =
                            move->Mirrored() ? kMoveMirrored : kMoveNotMirrored;
                        for (int j = 0; j < moveFrames.size(); j++) {
                            if (dancerFrameIt->mMoveFrameIdx == j) {
                                DetectFrame detectFrame;
                                auto &curMoveFrame = moveFrames[j];
                                float secs =
                                    curMoveFrame.QuantizedSeconds(curMoveKey.beat);
                                detectFrame.Reset(
                                    mFilterVer,
                                    secs,
                                    &curMoveFrame,
                                    dancerFrameIt,
                                    mirrored
                                );
                                mpd.mDetectFrames.push_back(detectFrame);
                                ++dancerFrameIt;
                                if (dancerFrameIt == dancerFrames.end()) {
                                    if (mpd.mDetectFrames.size() > detectFramesCap) {
                                        unsigned int detectFramesSize =
                                            mpd.mDetectFrames.size();
                                        MILO_NOTIFY(
                                            "%s detect frames size (%i) above capacity (%i)",
                                            PathName(this),
                                            detectFramesSize,
                                            detectFramesCap
                                        );
                                    }
                                    return;
                                }
                            } else {
                                MILO_LOG(
                                    "%s %s: invalid DancerFrame at move %i frame %i\n",
                                    PathName(this),
                                    DifficultyToSym(diff),
                                    i,
                                    dancerFrameIt->mMoveFrameIdx
                                );
                            }
                        }
                    }
                }
            }
        }
    }
}

void MoveDir::FinalPoseStateMachine() {
    int other_player = 1;
    float f13 = CurMoveBeat() - (float)(MoveIdx() * 4);
    for (int player = 0; other_player > -1; player++, other_player--) {
        HamMove *curMove = mMovePlayerData[player].mCurrentMove;
        if (TheGameData->Player(player)->IsPlaying() && !InGracePeriod(player) && curMove
            && curMove->IsFinalPose()) {
            const FilterVersion *fv = curMove->FilterVer();
            if (curMove->IsFinalPose() && mMovePlayerData[player].mFinalPoseState != 2) {
                float frac;
                if (TheMoveMgr->HasRoutine()) {
                    frac = mAsyncDetector->MoveRatingFrac(
                        player, (MoveAsyncDetector::RatingBar)0, curMove
                    );
                } else {
                    frac = DetectFrac(player, -1);
                }
                auto &moveFrames = curMove->GetMoveFrames();
                if (!moveFrames.empty()) {
                    float backBeat = moveFrames.back().Beat();
                    if (mMovePlayerData[player].mFinalPoseState == kFinalPoseInit
                        && backBeat <= f13) {
                        MILO_ASSERT_RANGE(other_player, 0, 2, 0x4CE);
                        if (mMovePlayerData[other_player].mFinalPoseState
                            == kFinalPoseInit) {
                            static Message msg("final_pose_photo");
                            TheHamProvider->Export(msg, true);
                        }
                        mMovePlayerData[player].mFinalPoseState = kFinalPosePhotoTaken;
                    }
                    if (mMovePlayerData[player].mFinalPoseState == kFinalPosePhotoTaken) {
                        float measure = MoveIdx() * 4;
                        float secs = BeatToSeconds(measure + backBeat);
                        float dist =
                            ScaleFullErrorDist(fv->mTimeErrorOp) + sLatencySeconds + secs;
                        float beat = SecondsToBeat(dist);
                        if (4 <= beat - measure) {
                            MILO_NOTIFY_ONCE(
                                "%s last frame is too late, end pose won't be scored correctly",
                                curMove->Name()
                            );
                        }
                        if (dist <= mLastResultSeconds
                            || f13 >= 4 - HamMove::sMinFrameDistBeats) {
                            static Symbol final_pose_rating("final_pose_rating");
                            TheGameData->Player(player)->Provider()->SetProperty(
                                final_pose_rating,
                                DetectFracToRating(
                                    frac, curMove->RatingOverride(), nullptr
                                )
                            );
                            mMovePlayerData[player].mFinalPoseState = kFinalPoseScored;
                        }
                    }
                }
            }
        }
    }
}

void MoveDir::PostUpdateFilters() {
    if (mFilterQueue) {
        if (!mFilterQueue->HasJob()) {
            mCurDetectFrames.clear();
            bool b15 = false;
            for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                if (mMovePlayerData[i].mCurrentMove) {
                    b15 = true;
                    break;
                }
            }
            if (mFiltersEnabled && b15 && TheMaster && TheMaster->GetAudio()
                && TheMaster->GetAudio()->IsReady()) {
                MILO_ASSERT(TheGameData, 0x3D9);
                float f32 = SongSeconds() - sLatencySeconds;
                bool cmp = f32 > mLastMoveSeconds;
                if (cmp || TheLoadMgr.EditMode()) {
                    if (cmp) {
                        mLastMoveSeconds = f32;
                    }
                    mFilterQueue->EnqueueNewJob(f32, SongSpeed(), CurrentMoveMode());
                    for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                        if (TheGameData->Player(i)->IsPlaying() && !InGracePeriod(i)) {
                            MovePlayerData &mpd = mMovePlayerData[i];
                            if (mpd.mCurrentMove && mpd.mCurrentMove->Scored()) {
                                EnqueueDetectFrames(
                                    f32,
                                    i,
                                    mpd.mDetectFrames,
                                    mpd.mCurrentMove->FilterVer()
                                );
                            }
                        }
                        if (mAsyncDetector) {
                            mAsyncDetector->EnqueueDetectFrames(
                                MoveIdx(), MoveBeat(), f32, i
                            );
                        }
                    }
                    mFilterQueue->StartJob();
                }
            }
        } else if (mFilterQueue->IsJobFinished()) {
            mLastDetectPollMs = mFilterQueue->LastPollMs();
            MoveMode moveMode = CurrentMoveMode();
            float fracs[2];
            for (int i = 0; i < 2; i++) {
                if (TheMoveMgr->HasRoutine()) {
                    fracs[i] = mAsyncDetector->MoveRatingFrac(
                        i,
                        (MoveAsyncDetector::RatingBar)0,
                        mMovePlayerData[i].mCurrentMove
                    );
                } else {
                    fracs[i] = DetectFrac(i, -1);
                }
            }

            DetectFrame *frames[2];
            if (mFilterQueue->GetResults(mLastResultSeconds, frames, sPLFMinTimeError)) {
                static Symbol flip_camshot_targets("flip_camshot_targets");
                const DataNode *prop = TheHamProvider->Property(flip_camshot_targets);
                bool b15 = prop ? prop->Int() != 0 : false;
                for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                    CharFeedback *charFeedback = b15
                        ? mMovePlayerData[i == 0].mCharFeedback
                        : mMovePlayerData[i].mCharFeedback;
                    HamPlayerData *hpd = TheGameData->Player(i);
                    bool cmp = charFeedback && hpd && hpd->IsPlaying();
                    if (!cmp) {
                        charFeedback->ResetErrors();
                    } else {
                        HamMove *curMove = mMovePlayerData[i].mCurrentMove;
                        DetectFrame *curFrame = frames[i];
                        if (curMove && curFrame) {
                            const FilterVersion *fv = curMove->FilterVer();
                            auto *errorNodes = fv->mNodes;
                            if (curMove->Version() == kFilterVersionHam1) {
                                float float_arr[kNumLimbFeedbacks];
                                memset(float_arr, 0, sizeof(float_arr));
                                for (int n = 0; n < MoveFrame::kNumHam1Nodes; n++) {
                                    const Ham1NodeWeight &wt =
                                        curFrame->mMoveFrame->NodeWeightHam1(
                                            n, moveMode, curFrame->mMirrored
                                        );
                                    if (wt.mHasError) {
                                        ErrorNode *node = errorNodes[n];
                                        float f34 = curFrame->BestNodeError(n).x;
                                        int limbs = node->GetFeedbackLimbs();
                                        for (int k = 0; k < kNumLimbFeedbacks; k++) {
                                            if ((1 << k) & limbs) {
                                                float_arr[k] += f34;
                                            }
                                        }
                                    }
                                }
                                for (int k = 0; k < kNumLimbFeedbacks; k++) {
                                    float frac = Clamp(0.0f, 1.0f, 1.0f - float_arr[k]);
                                    int move_rating;
                                    DetectFracToRating(
                                        frac, curMove->RatingOverride(), &move_rating
                                    );
                                    if (move_rating == kMoveRatingOk) {
                                        charFeedback->UpdateLimb(k, true);
                                    } else if (move_rating <= kMoveRatingPerfect) {
                                        charFeedback->UpdateLimb(k, false);
                                    }
                                }
                            } else {
                                MILO_ASSERT(fv->mType == kFilterVersionHam2, 0x460);
                                const MoveFrame *mf = curFrame->mMoveFrame;
                                const Ham2FrameWeight &wt =
                                    mf->FrameWeight(curFrame->mMirrored);
                                if (wt.mWeight > 0.5f) {
                                    for (int k = 0; k < kNumLimbFeedbacks; k++) {
                                        float f35 = curFrame->LimbPSNR(fv, 1 << k);
                                        if (wt.mMinFeedbackOffPSNRs[k]
                                            > wt.mMaxFeedbackOnPSNRs[k]) {
                                            if (f35 > wt.mMinFeedbackOffPSNRs[k]) {
                                                charFeedback->UpdateLimb(k, false);
                                            } else if (f35 < wt.mMaxFeedbackOnPSNRs[k]) {
                                                charFeedback->UpdateLimb(k, true);
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                float f32 = CurMoveBeat() - (float)(MoveIdx() * 4);
                for (int i = 0; i < MAX_NUM_PLAYERS; i++) {
                    auto &mpd = mMovePlayerData[i];
                    HamMove *curMove = mpd.mCurrentMove;
                    if (TheGameData->Player(i)->IsPlaying() && !InGracePeriod(i)
                        && curMove && curMove->Scored()) {
                        float frac;
                        if (TheMoveMgr->HasRoutine()) {
                            frac = mAsyncDetector->MoveRatingFrac(
                                i, (MoveAsyncDetector::RatingBar)0, curMove
                            );
                        } else {
                            frac = DetectFrac(i, -1);
                        }
                        Symbol autoplay = TheGameData->Player(i)->Autoplay();
                        if (frac > fracs[i] || !autoplay.Null()) {
                            frac =
                                DetectFracToRatingFrac(frac, curMove->RatingOverride());
                            MILO_ASSERT(mpd.mPhraseMeter, 0x49A);
                            mpd.mPhraseMeter->SetRatingFrac(frac, 4 - f32);
                            static Symbol rating_frac("rating_frac");
                            TheGameData->Player(i)->Provider()->SetProperty(
                                rating_frac, frac
                            );
                        }
                    }
                }
            }
        }
    }
}
