#include "meta_ham/SkeletonChooser.h"
#include "flow/PropertyEventProvider.h"
#include "game/GameMode.h"
#include "gesture/BaseSkeleton.h"
#include "gesture/DirectionGestureFilter.h"
#include "gesture/GestureMgr.h"
#include "gesture/HandRaisedGestureFilter.h"
#include "gesture/HighFiveGestureFilter.h"
#include "gesture/Skeleton.h"
#include "gesture/SkeletonRecoverer.h"
#include "gesture/StandingStillGestureFilter.h"
#include "hamobj/HamGameData.h"
#include "hamobj/HamPlayerData.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "math/Vec.h"
#include "meta_ham/HamPanel.h"
#include "meta_ham/HamUI.h"
#include "meta_ham/PassiveMessenger.h"
#include "obj/Data.h"
#include "obj/Dir.h"
#include "obj/Msg.h"
#include "obj/Object.h"
#include "obj/Task.h"
#include "os/Debug.h"
#include "rndobj/Rnd.h"
#include "ui/UI.h"
#include "utl/MakeString.h"
#include "utl/Str.h"
#include "utl/Symbol.h"
#include <cstdio>

SkeletonChooser::SkeletonChooser()
    : mDrawDebug(false), mActivePlayerIndex(0), mSwitchDelay(1),
      mSkeletonUpdateAutomatic(true), mElectiveCheckTimer(0), mHandRaiseMsgTimer(0),
      mHandRaiseMsgSpamTimer(0), mHandRaiseMsgCount(0), mLastValidSkeletonCount(0),
      mLookingAtIndex(-1), mInMultiPlayerUpdateMode(false), mEnrollmentLookingAtIndex(-1),
      mEnrollmentLocked(false) {
    SetName("skeleton_chooser", ObjectDir::Main());
    mRightHandUp =
        new DirectionGestureFilterSingleUser(kSkeletonRight, kSkeletonLeft, 0, 0);
    mLeftHandUp =
        new DirectionGestureFilterSingleUser(kSkeletonLeft, kSkeletonRight, 0, 0);
    mHighFiveGestureFilter = Hmx::Object::New<HighFiveGestureFilter>();
    for (int i = 0; i < 6; i++) {
        mHandRaiseFilter[i] = Hmx::Object::New<HandRaisedGestureFilter>();
        mHandRaiseFilter[i]->SetRequiredMs(750);
        mHandRaiseFilter[i]->Clear();
        mStandingStillFilter[i] = new StandingStillGestureFilter();
        mStandingStillFilter[i]->SetRequiredMs(750);
        mSkeletonHandRaised[i] = 0;
    }
    for (int i = 0; i < 2; i++) {
        mPlayerHandRaiseFilter[i] = Hmx::Object::New<HandRaisedGestureFilter>();
        mPlayerHandRaiseFilter[i]->SetRequiredMs(750);
        mPlayerHandRaiseFilter[i]->Clear();
    }
}

SkeletonChooser::~SkeletonChooser() {
    delete mRightHandUp;
    delete mLeftHandUp;
    for (int i = 0; i < 6; i++) {
        delete mHandRaiseFilter[i];
        delete mStandingStillFilter[i];
    }
    delete mHighFiveGestureFilter;
}

BEGIN_HANDLERS(SkeletonChooser)
    HANDLE_EXPR(toggle_draw_debug, mDrawDebug = !mDrawDebug)
    HANDLE_ACTION(
        switch_active_to_player_index_immediate,
        SwitchActiveToPlayerIndexImmediate(_msg->Int(2))
    )
    HANDLE_EXPR(check_hand_raised, IsHandRaised(_msg->Int(2)))
    HANDLE(get_joint_depth_pos, OnGetJointDepthPos)
    HANDLE_EXPR(is_skeleton_valid, IsSkeletonValid(_msg->Int(2)))
    HANDLE_ACTION(lock_enrollment, mEnrollmentLocked = _msg->Int(2))
    HANDLE_EXPR(is_enrollment_locked, mEnrollmentLocked)
    HANDLE_EXPR(is_left_player_hand_raised, IsLeftPlayerHandRaised())
    HANDLE_EXPR(is_right_player_hand_raised, IsRightPlayerHandRaised())
    HANDLE_ACTION(force_swap_player_sides, ForceSwapPlayerSides())
    HANDLE_SUPERCLASS(Hmx::Object)
END_HANDLERS

int SkeletonChooser::GetAssignedPlayerSkeletonID(int player) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x7F);
    return TheGameData->Player(player)->GetSkeletonTrackingID();
}

bool SkeletonChooser::AreArmsCrossed(int id) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(id);
    MILO_ASSERT(pSkeleton, 0x55F);
    Vector2 leftHandPos, rightHandPos;
    pSkeleton->ScreenPos(kJointHandLeft, leftHandPos);
    pSkeleton->ScreenPos(kJointHandRight, rightHandPos);
    if (leftHandPos.x > rightHandPos.x) {
        return true;
    } else {
        return false;
    }
}

void SkeletonChooser::GetJointDepthPos(int i1, int i2, Vector3 &v) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(
        TheGestureMgr->GetSkeleton(i1).TrackingID()
    );
    if (pSkeleton) {
        Vector2 jointPos;
        pSkeleton->ScreenPos((SkeletonJoint)i2, jointPos);
        Vector3 jointV3 = pSkeleton->TrackedJoints()[i2].mRawCameraPos;
        v.z = jointV3.z;
        v.x = jointPos.x;
        v.y = jointPos.y;
    } else {
        v.Zero();
    }
}

bool SkeletonChooser::IsSkeletonValid(int idx) {
    return TheGestureMgr->GetSkeletonByTrackingID(
        TheGestureMgr->GetSkeleton(idx).TrackingID()
    );
}

bool SkeletonChooser::IsHandRaised(int idx) {
    if (IsSkeletonValid(idx)) {
        return mSkeletonHandRaised[idx];
    } else {
        return false;
    }
}

bool SkeletonChooser::IsPlayerHandRaised(int player) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x6DC);
    return mPlayerHandRaiseFilter[player]->HandRaised();
}

void SkeletonChooser::ClearPlayerSkeletonID(int id) {
    SetPlayerSkeletonID(id, -1);
    TheGestureMgr->SetPlayerSkeletonID(id, -1);
}

SkeletonSide SkeletonChooser::GetPlayerSide(int player) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x86);
    HamPlayerData *pPlayer = TheGameData->Player(player);
    MILO_ASSERT(pPlayer, 0x89);
    Hmx::Object *pPlayerProvider = pPlayer->Provider();
    MILO_ASSERT(pPlayerProvider, 0x8B);
    static Symbol side("side");
    const DataNode *pPlayerSide = pPlayerProvider->Property(side);
    MILO_ASSERT(pPlayerSide, 0x8F);
    return (SkeletonSide)pPlayerSide->Int();
}

void SkeletonChooser::SetActivePlayer(int playerIndex) {
    MILO_ASSERT_RANGE(playerIndex, 0, 2, 0x635);
    mActivePlayerIndex = playerIndex;
    int skeletonTrackingID = TheGameData->Player(playerIndex)->GetSkeletonTrackingID();
    TheGestureMgr->SetActiveSkeletonTrackingID(skeletonTrackingID);
}

bool SkeletonChooser::IsLeftPlayerHandRaised() {
    for (int i = 0; i < 2; i++) {
        if (GetPlayerSide(i) == kSkeletonLeft) {
            return IsPlayerHandRaised(i);
        }
    }
    return false;
}

bool SkeletonChooser::IsRightPlayerHandRaised() {
    for (int i = 0; i < 2; i++) {
        if (GetPlayerSide(i) == kSkeletonRight) {
            return IsPlayerHandRaised(i);
        }
    }
    return false;
}

void SkeletonChooser::Poll() {
    if (!PotentiallyRecoverSkeletons()) {
        CheckToSwitchActivePlayer();
        if (mQueuedActivePlayerIndex >= 0) {
            mSwitchTimer += TheTaskMgr.DeltaUISeconds();
            if (mSwitchTimer > mSwitchDelay) {
                Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(
                    TheGestureMgr->GetPlayerSkeletonID(mQueuedActivePlayerIndex)
                );
                if (pSkeleton && pSkeleton->IsTracked()) {
                    SetActivePlayer(mQueuedActivePlayerIndex);
                }
                mQueuedActivePlayerIndex = -1;
                mSwitchTimer = 0;
            }
        }
        if (mQueuedActivePlayerIndex < 0) {
            UpdateTrackedSkeletonsElective();
            mHighFiveGestureFilter->Update(
                TheGestureMgr->GetSkeletonByTrackingID(
                    TheGameData->Player(0)->GetSkeletonTrackingID()
                ),
                TheGestureMgr->GetSkeletonByTrackingID(
                    TheGameData->Player(1)->GetSkeletonTrackingID()
                )
            );
            if (mHighFiveGestureFilter->CheckHighFive()) {
                static Message highFiveMsg("high_five");
                TheHamProvider->Handle(highFiveMsg, false);
            }
        }
    }
}

DataNode SkeletonChooser::OnGetJointDepthPos(const DataArray *a) {
    MILO_ASSERT(a->Size() == 7, 0x6B0);
    Vector3 v;
    GetJointDepthPos(a->Int(2), a->Int(3), v);
    *a->Var(4) = v.x;
    *a->Var(5) = v.y;
    *a->Var(6) = v.z;
    return 0;
}

bool SkeletonChooser::GetPlayerPresent(int player) {
    MILO_ASSERT_RANGE(player, 0, 2, 0xAB);
    static Symbol player_present("player_present");
    HamPlayerData *pPlayer = TheGameData->Player(player);
    MILO_ASSERT(pPlayer, 0xB0);
    Hmx::Object *pPlayerProvider = pPlayer->Provider();
    MILO_ASSERT(pPlayerProvider, 0xB2);
    const DataNode *pPlayerPresent = pPlayerProvider->Property(player_present);
    MILO_ASSERT(pPlayerPresent, 0xB4);
    return pPlayerPresent->Int();
}

void SkeletonChooser::SetPlayerPresent(int player, bool present) {
    if (TheGestureMgr->IsTrackingAllSkeletons())
        return;
    MILO_ASSERT_RANGE(player, 0, 2, 0x98);
    static Symbol player_present("player_present");
    HamPlayerData *pPlayer = TheGameData->Player(player);
    MILO_ASSERT(pPlayer, 0x9D);
    Hmx::Object *pPlayerProvider = pPlayer->Provider();
    MILO_ASSERT(pPlayerProvider, 0x9F);
    bool pPlayerPresent = GetPlayerPresent(player);
    if (pPlayerPresent != present) {
        pPlayerProvider->SetProperty(player_present, present);
    }
}

void SkeletonChooser::EnterMultiPlayerUpdateMode() {
    if (!mInMultiPlayerUpdateMode) {
        TheGestureMgr->StartTrackAllSkeletons();
        mInMultiPlayerUpdateMode = true;
        for (int i = 0; i < 6; i++) {
            mSkeletonHandRaised[i] = 0;
            mHandRaiseFilter[i]->SetRequiredMs(500);
            mHandRaiseFilter[i]->SetForwardFacingCutoff(0.82f);
            mHandRaiseFilter[i]->Clear();
        }
    }
}

void SkeletonChooser::ExitMultiPlayerUpdateMode() {
    if (mInMultiPlayerUpdateMode) {
        TheGestureMgr->CancelTrackAllSkeletons();
        mInMultiPlayerUpdateMode = false;
        for (int i = 0; i < 6; i++) {
            mSkeletonHandRaised[i] = 0;
            mHandRaiseFilter[i]->SetRequiredMs(750);
            mHandRaiseFilter[i]->RestoreDefaultForwardFacingCutoff();
            mHandRaiseFilter[i]->Clear();
        }
    }
}

void SkeletonChooser::SetPlayerSkeletonID(int player, int id) {
    MILO_ASSERT_RANGE(player, 0, 2, 0x78);
    TheGameData->AssignSkeleton(player, id);
}

bool SkeletonChooser::IsFreestyleMode() const {
    bool ret = false;
    static Symbol ui_nav_mode("ui_nav_mode");
    const DataNode *pNavPlayerNode = TheHamProvider->Property(ui_nav_mode);
    MILO_ASSERT(pNavPlayerNode, 0x272);
    Symbol navModeSym = pNavPlayerNode->Sym();
    static Symbol game("game");
    if (navModeSym == game) {
        static Symbol freestyle("freestyle");
        static Symbol game_stage("game_stage");
        const DataNode *pGameStageNode = TheHamProvider->Property(game_stage);
        MILO_ASSERT(pGameStageNode, 0x27C);
        Symbol gameStageSym = pGameStageNode->Sym();
        if (gameStageSym == freestyle) {
            ret = true;
        }
    }
    return ret;
}

bool SkeletonChooser::IsSinglePlayerMode() const {
    bool ret = false;
    static Symbol ui_nav_mode("ui_nav_mode");
    const DataNode *pNavPlayerNode = TheHamProvider->Property(ui_nav_mode);
    MILO_ASSERT(pNavPlayerNode, 0x2AF);
    Symbol navModeSym = pNavPlayerNode->Sym();
    static Symbol practice("practice");
    static Symbol gameplay_mode("gameplay_mode");
    static Symbol game("game");
    static Symbol results("results");
    static Symbol loading("loading");
    static Symbol pause("pause");
    static Symbol practice_shell("practice_shell");
    static Symbol store("store");
    if (TheGameMode->Property(gameplay_mode)->Sym() == practice) {
        if (navModeSym == game || navModeSym == results || navModeSym == loading
            || navModeSym == pause || navModeSym == practice_shell) {
            ret = true;
        }
    } else if (navModeSym == store) {
        ret = true;
    }

    return ret;
}

bool SkeletonChooser::IsAutoplaying() const {
    HamPlayerData *pPlayer1 = TheGameData->Player(0);
    MILO_ASSERT(pPlayer1, 0x3EE);
    HamPlayerData *pPlayer2 = TheGameData->Player(1);
    MILO_ASSERT(pPlayer2, 0x3F0);
    return pPlayer1->IsAutoplaying() || pPlayer2->IsAutoplaying();
}

bool SkeletonChooser::DoesRequireHandRaise() const {
    static Symbol ui_nav_mode("ui_nav_mode");
    static Symbol game("game");
    static Symbol loading("loading");
    const DataNode *uiNavModeProp = TheHamProvider->Property(ui_nav_mode);
    Symbol uiNavModeSym = uiNavModeProp->Sym();
    static Symbol raise_hand_to_join("raise_hand_to_join");
    bool shouldRaiseHand = TheGameMode->Property(raise_hand_to_join)->Int();
    static Symbol is_in_campaign_work_it("is_in_campaign_work_it");
    bool b1 = TheHamProvider->Property(is_in_campaign_work_it)->Int()
        && uiNavModeSym == loading;
    static Symbol doing_stupid_kinect_trick("doing_stupid_kinect_trick");
    bool doingStupidTrickLmao =
        TheHamProvider->Property(doing_stupid_kinect_trick)->Int();
    if (!IsFreestyleMode() && shouldRaiseHand && !b1 && !doingStupidTrickLmao
        && (uiNavModeSym == game || uiNavModeSym == loading)) {
        return true;
    }
    return false;
}

int SkeletonChooser::RoundRobinForPlayer(int x) {
    if (DoesRequireHandRaise()) {
        return RoundRobinForHandRaised(x);
    } else {
        return RoundRobinForStandingStill(x);
    }
}

bool SkeletonChooser::IsCentered(int id) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(id);
    MILO_ASSERT(pSkeleton, 0x5A8);
    if (pSkeleton->IsTracked()) {
        Vector2 spinePos;
        pSkeleton->ScreenPos(kJointSpine, spinePos);
        if (0.35f < spinePos.x && spinePos.x < 0.65f)
            return true;
    }
    return false;
}

void SkeletonChooser::QueueActivePlayerSwitch(int playerIndex) {
    MILO_ASSERT_RANGE(playerIndex, 0, 2, 0x589);
    if (mQueuedActivePlayerIndex != playerIndex) {
        mQueuedActivePlayerIndex = playerIndex;
        mSwitchTimer = 0;
    }
}

bool SkeletonChooser::IsHandUp(int id) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(id);
    if (!pSkeleton)
        return false;
    return !AreArmsCrossed(id)
        && (mRightHandUp->IsHandValid(*pSkeleton)
            || mLeftHandUp->IsHandValid(*pSkeleton));
}

bool SkeletonChooser::IsAtEdge(int id) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(id);
    MILO_ASSERT(pSkeleton, 0x5BA);
    if (!pSkeleton->IsTracked()) {
        return false;
    } else {
        Vector2 spinePos;
        pSkeleton->ScreenPos(kJointSpine, spinePos);
        if (0.85f < spinePos.x || spinePos.x < 0.15f) {
            return true;
        } else {
            return false;
        }
    }
}

void SkeletonChooser::PollUiNavModeStatus() {
    static Symbol ui_nav_mode("ui_nav_mode");
    static Symbol shell_4p("shell_4p");
    bool inShell = TheHamProvider->Property(ui_nav_mode)->Sym() == shell_4p;
    if (inShell != mInMultiPlayerUpdateMode) {
        if (inShell) {
            EnterMultiPlayerUpdateMode();
        } else {
            ExitMultiPlayerUpdateMode();
        }
    }
}

bool SkeletonChooser::IsPlayerInFreestyle(int player) const {
    HamPlayerData *pPlayer = TheGameData->Player(player);
    MILO_ASSERT(pPlayer, 0x28B);
    PropertyEventProvider *pProvider = pPlayer->Provider();
    MILO_ASSERT(pProvider, 0x28E);
    static Symbol in_freestyle("in_freestyle");
    const DataNode *pNode = pProvider->Property(in_freestyle);
    MILO_ASSERT(pNode, 0x292);
    return pNode->Int();
}

void SkeletonChooser::SwapPlayerSides() {
    static Symbol is_in_party_mode("is_in_party_mode");
    if (!IsFreestyleMode() && TheHamProvider->Property(is_in_party_mode)->Int() != 1) {
        TheGameData->SwapPlayerSides();
        static Message cSwapPlayersMsg("swap_players");
        TheUI->Handle(cSwapPlayersMsg, false);
        static Message post_sides_switched("post_sides_switched");
        TheHamProvider->Export(post_sides_switched, true);
    } else {
        TheGameData->SwapPlayerSidesByIDOnly();
    }
}

void SkeletonChooser::ForceSwapPlayerSides() {
    TheGameData->SwapPlayerSides();
    TheGameData->SwapPlayerSidesByIDOnly();
    static Message cSwapPlayersMsg("swap_players");
    TheUI->Handle(cSwapPlayersMsg, false);
    static Message post_sides_switched("post_sides_switched");
    TheHamProvider->Export(post_sides_switched, true);
}

void SkeletonChooser::SwitchActiveToPlayerIndexImmediate(int playerIndex) {
    MILO_ASSERT_RANGE(playerIndex, 0, 2, 0x581);
    mQueuedActivePlayerIndex = -1;
    SetActivePlayer(playerIndex);
}

bool SkeletonChooser::ShouldWaitForRecovery() {
    int tracking_id = TheGameData->Player(0)->GetSkeletonTrackingID();
    int tracking_id_00 = TheGameData->Player(1)->GetSkeletonTrackingID();
    bool skel0 = true;
    if (tracking_id > 0) {
        if (TheGestureMgr->GetSkeletonByTrackingID(tracking_id) == 0) {
            skel0 = false;
        }
    }
    bool skel1 = true;
    if (tracking_id_00 > 0) {
        if (TheGestureMgr->GetSkeletonByTrackingID(tracking_id_00) == 0) {
            skel1 = false;
        }
    }
    if ((!skel0 || !skel1) && TheGestureMgr->GetSkeletonRecoverer().WaitingToRecover()) {
        return true;
    } else {
        return false;
    }
}

bool SkeletonChooser::PotentiallyRecoverSkeletons() {
    SkeletonRecoverer &recoverer = TheGestureMgr->GetSkeletonRecoverer();
    int id0 = TheGameData->Player(0)->GetSkeletonTrackingID();
    int id1 = TheGameData->Player(1)->GetSkeletonTrackingID();
    bool ret = false;
    if (id0 > 0) {
        int recoveryID = recoverer.GetTrackingIDWithRecovery(id0, id1);
        if (recoveryID > 0 && recoveryID != id0) {
            TheGameData->AssignSkeleton(0, recoveryID);
            id0 = recoveryID;
            ret = true;
        }
    }
    if (id1 > 0) {
        int recoveryID = recoverer.GetTrackingIDWithRecovery(id1, id0);
        if (recoveryID > 0 && recoveryID != id1) {
            TheGameData->AssignSkeleton(1, recoveryID);
            id1 = recoveryID;
            ret = true;
        }
    }
    if (ret) {
        mLookingAtIndex = -1;
        TheGestureMgr->SetTrackedSkeletons(id0, id1);
    }
    return ret;
}

int SkeletonChooser::NextSkeletonIndexToTrack(int i1) {
    int i = 0; // moving this here made it almost match so idk
    int curSkelIdx = (i1 + 1) % 6;
    int idxToTrack = -1;
    SkeletonRecoverer &recoverer = TheGestureMgr->GetSkeletonRecoverer();
    for (; i < 6; i++) {
        int skelID = TheGestureMgr->GetSkeleton(curSkelIdx).TrackingID();
        if (idxToTrack >= 0) {
            return idxToTrack;
        }
        if (skelID > 0) {
            idxToTrack = curSkelIdx;
            for (int j = 0; j < 2; j++) {
                int trackingID = TheGameData->Player(j)->GetSkeletonTrackingID();
                int trackingIDRecovery =
                    recoverer.GetTrackingIDWithRecovery(trackingID, -1);
                if (skelID == trackingID || skelID == trackingIDRecovery) {
                    idxToTrack = -1;
                    break;
                }
            }
        }
        if (idxToTrack >= 0) {
            return idxToTrack;
        }
        curSkelIdx = (curSkelIdx + 1) % 6;
    }
    return idxToTrack;
}

void SkeletonChooser::ResolveFreestyle() {
    int id0 = TheGameData->Player(0)->GetSkeletonTrackingID();
    int id1 = TheGameData->Player(1)->GetSkeletonTrackingID();
    if (id0 <= 0 && IsPlayerInFreestyle(0)) {
        id0 = RoundRobinForPlayer(0);
    } else if (id1 <= 0 && IsPlayerInFreestyle(1)) {
        id1 = RoundRobinForPlayer(1);
    }
    TheGestureMgr->SetTrackedSkeletons(id0, id1);
}

void SkeletonChooser::ResolveSinglePlayer() {
    int player = mActivePlayerIndex;
    int otherPlayer = !player;
    int skel = GetAssignedPlayerSkeletonID(player); // goes unused
    int otherSkel = GetAssignedPlayerSkeletonID(otherPlayer);
    static Symbol gameplay_mode("gameplay_mode");
    static Symbol practice("practice");
    if (player != 0) {
        SwapPlayerDataForPractice();
        TheGameData->SwapPlayerSidesByIDOnly();
        player = 0;
        TheHamProvider->SetProperty("ui_nav_player", 0);
        mActivePlayerIndex = 0;
        HamPlayerData *hpd = TheGameData->Player(0);
        otherPlayer = 1;
        TheGestureMgr->SetActiveSkeletonTrackingID(hpd->GetSkeletonTrackingID());
    }
    if (GetPlayerSide(player) != kSkeletonRight) {
        SwapPlayerSides();
    }
    if (otherSkel > 0) {
        SetPlayerSkeletonID(otherPlayer, -1);
    }
    int assignedID = GetAssignedPlayerSkeletonID(player);
    if (assignedID <= 0) {
        assignedID = RoundRobinForPlayer(player);
    }
    if (player == 0) {
        TheGestureMgr->SetTrackedSkeletons(assignedID, -1);
    } else {
        TheGestureMgr->SetTrackedSkeletons(-1, assignedID);
    }
}

void SkeletonChooser::UpdateTrackedSkeletonsElective() {
    if (!ShouldWaitForRecovery()) {
        PollUiNavModeStatus();
        UpdatePlayerSkeletonNavData();
        if (IsSinglePlayerMode()) {
            ResolveSinglePlayer();
        } else if (IsFreestyleMode()) {
            ResolveFreestyle();
        } else if (mInMultiPlayerUpdateMode) {
            if (!mEnrollmentLocked) {
                ResolveMultiPlayerUpdate();
            }
        } else {
            int id0 = TheGameData->Player(0)->GetSkeletonTrackingID();
            int id1 = TheGameData->Player(1)->GetSkeletonTrackingID();
            if (id0 <= 0) {
                id0 = RoundRobinForPlayer(0);
            } else if (id1 <= 0) {
                id1 = RoundRobinForPlayer(1);
            }
            TheGestureMgr->SetTrackedSkeletons(id0, id1);
        }
    }
}

void SkeletonChooser::SetPlayerCloseWarnings(int player, int mask) {
    MILO_ASSERT_RANGE(player, 0, 2, 0xBB);
    static Symbol player_tooclose("player_tooclose");
    static Symbol player_close_top("player_close_top");
    static Symbol player_close_bottom("player_close_bottom");
    static Symbol player_close_left("player_close_left");
    static Symbol player_close_right("player_close_right");
    HamPlayerData *pPlayer = TheGameData->Player(player);
    MILO_ASSERT(pPlayer, 0xC4);
    Hmx::Object *pPlayerProvider = pPlayer->Provider();
    MILO_ASSERT(pPlayerProvider, 0xC6);
    pPlayerProvider->SetProperty(player_tooclose, (mask & 4 && mask & 8));
    pPlayerProvider->SetProperty(player_close_top, (mask & 4) > 0);
    pPlayerProvider->SetProperty(player_close_bottom, (mask & 8) > 0);
    pPlayerProvider->SetProperty(player_close_left, (mask & 2) > 0);
    pPlayerProvider->SetProperty(player_close_right, (mask & 1) > 0);
}

bool SkeletonChooser::IsBehindPlayer(int skelID, int refSkelID) {
    Skeleton *pSkeleton = TheGestureMgr->GetSkeletonByTrackingID(skelID);
    MILO_ASSERT(pSkeleton, 0x56e);
    Skeleton *pRefSkeleton = TheGestureMgr->GetSkeletonByTrackingID(refSkelID);
    MILO_ASSERT(pRefSkeleton, 0x570);
    if (pSkeleton->IsTracked() && pRefSkeleton->IsTracked()) {
        if (pSkeleton->TrackedJoints()[kJointSpine].mPos[kCoordCamera].z
            > pRefSkeleton->TrackedJoints()[kJointSpine].mPos[kCoordCamera].z + 0.3f) {
            return true;
        }
    }
    return false;
}

void SkeletonChooser::SetPlayerSkeletonWarningData(int p1ID, int p2ID) {
    static Symbol player_stepback("player_stepback");
    HamPlayerData *player1 = TheGameData->Player(0);
    HamPlayerData *player2 = TheGameData->Player(1);
    int trackingID = player2->GetSkeletonTrackingID();
    int p1flags = 0;
    int p2flags = 0;
    if (0 < p1ID) {
        Skeleton *pPlayer1Skeleton = TheGestureMgr->GetSkeletonByTrackingID(p1ID);
        MILO_ASSERT(pPlayer1Skeleton, 0x183);
        p1flags = pPlayer1Skeleton->QualityFlags();
    }
    if (0 < p2ID) {
        Skeleton *pPlayer2Skeleton = TheGestureMgr->GetSkeletonByTrackingID(p2ID);
        MILO_ASSERT(pPlayer2Skeleton, 0x18a);
        p2flags = pPlayer2Skeleton->QualityFlags();
    }
    int p1warnings = 0;
    int p2warnings = 0;
    if (p1ID > 0) {
        if (p1ID == trackingID) {
            p2warnings = p1flags;
        } else {
            p1warnings = p1flags;
        }
    }

    if (p2ID > 0) {
        if (p2ID == trackingID) {
            p2warnings = p2flags;
        } else {
            p1warnings = p2flags;
        }
    }
    SetPlayerCloseWarnings(0, p1warnings);
    SetPlayerCloseWarnings(1, p2warnings);
}

void SkeletonChooser::SwapPlayerDataForPractice() {
    bool player1PropVal =
        TheGameData->Player(0)->Provider()->Property("using_fitness")->Int();
    bool player2PropVal =
        TheGameData->Player(1)->Provider()->Property("using_fitness")->Int();
    TheGameData->Player(0)->SetUsingFitness(player2PropVal);
    TheGameData->Player(1)->SetUsingFitness(player1PropVal);

    Symbol player1Crew = TheGameData->Player(0)->Provider()->Property("crew")->Sym();
    TheGameData->Player(0)->SetCrew(
        TheGameData->Player(1)->Provider()->Property("crew")->Sym()
    );
    TheGameData->Player(1)->SetCrew(player1Crew);

    player1Crew = TheGameData->Player(0)->Crew();
    TheGameData->Player(0)->SetCrew(TheGameData->Player(1)->Crew());
    TheGameData->Player(1)->SetCrew(player1Crew);

    Symbol player1Char = TheGameData->Player(0)->Char();
    TheGameData->Player(0)->SetCharacter(TheGameData->Player(1)->Char());
    TheGameData->Player(1)->SetCharacter(player1Char);

    Symbol player1Symbol = TheGameData->Player(0)->Unk48();
    Symbol player2Symbol = TheGameData->Player(1)->Unk48();
    TheGameData->Player(0)->SetUnk48(player2Symbol);
    TheGameData->Player(1)->SetUnk48(player1Symbol);

    Symbol player1Outfit = TheGameData->Player(0)->Outfit();
    TheGameData->Player(0)->SetOutfit(TheGameData->Player(1)->Outfit());
    TheGameData->Player(1)->SetOutfit(player1Outfit);

    Symbol player1PreferredOutfit = TheGameData->Player(0)->GetPreferredOutfit();
    TheGameData->Player(0)->SetPreferredOutfit(
        TheGameData->Player(1)->GetPreferredOutfit()
    );
    TheGameData->Player(1)->SetPreferredOutfit(player1PreferredOutfit);

    int player1PadNum = TheGameData->Player(0)->PadNum();
    TheGameData->SetAssociatedPadNum(0, TheGameData->Player(1)->PadNum());
    TheGameData->SetAssociatedPadNum(1, player1PadNum);
}

void SkeletonChooser::UpdatePlayerSkeletonNavData() {
    static Symbol ui_nav_mode("ui_nav_mode");
    const DataNode *pNavPlayerNode = TheHamProvider->Property(ui_nav_mode, true);
    MILO_ASSERT(pNavPlayerNode, 0x328);
    Symbol nodeSym = pNavPlayerNode->Sym();
    static Symbol game("game");
    int trackingID = -1;
    bool notGame = nodeSym != game;
    if (0 <= mLookingAtIndex) {
        trackingID = TheGestureMgr->GetSkeleton(mLookingAtIndex).TrackingID();
    }

    int player1ID = TheGestureMgr->GetPlayerFilteredSkeletonID(0, notGame);
    if (player1ID == trackingID) {
        player1ID = -1;
    }
    int player2ID = TheGestureMgr->GetPlayerFilteredSkeletonID(1, notGame);
    if (player2ID == trackingID) {
        player2ID = -1;
    }

    SetPlayerSkeletonNavData(player1ID, player2ID);
    SetPlayerSkeletonWarningData(player1ID, player2ID);
    TheGameData->SetPlayerSidesLocked(false);
    if (TheGameData->GetPlayerSidesLocked() == false) {
        ChoosePlayerSides();
    }

    for (int i = 0; i < 2; i++) {
        int assignedID = GetAssignedPlayerSkeletonID(i);
        mPlayerHandRaiseFilter[i]->Update(
            assignedID, TheTaskMgr.DeltaUISeconds() * 1000.0f
        );
    }
}

void SkeletonChooser::ResolveMultiPlayerUpdate() {
    MILO_ASSERT(TheGestureMgr->IsTrackingAllSkeletons(), 0x680);

    for (int i = 0; i < 6; i++) {
        mSkeletonHandRaised[i] = 0;
        TheGestureMgr->SetSkeletonStatus(i, 0);
    }

    for (int i = 0; i < 6; i++) {
        Skeleton &skel = TheGestureMgr->GetSkeleton(i);
        if ((0 <= skel.SkeletonIndex()) && (0 < skel.TrackingID())) {
            mHandRaiseFilter[i]->Update(skel, TheTaskMgr.DeltaUISeconds() * 1000.0f);
            if (mHandRaiseFilter[i]->HandRaised()) {
                mSkeletonHandRaised[i] = 1;
            }
        }
    }
}

int SkeletonChooser::GetNumValidSkeletonChoices() {
    int numValidSkeletonChoices = 0;
    SkeletonRecoverer &recoverer = TheGestureMgr->GetSkeletonRecoverer();
    for (int i = 0; i < 6; i++) {
        Skeleton &skel = TheGestureMgr->GetSkeleton(i);
        int trackingID = skel.TrackingID();
        bool b = false;
        for (int j = 0; j < 2; j++) {
            HamPlayerData *pPlayer = TheGameData->Player(j);
            int playerSkeletonTrackingID = pPlayer->GetSkeletonTrackingID();
            int trackingIDWithRecovery =
                recoverer.GetTrackingIDWithRecovery(playerSkeletonTrackingID, -1);
            if (trackingID == playerSkeletonTrackingID
                || trackingID == trackingIDWithRecovery) {
                b = true;
                break;
            }
        }
        if (!b) {
            numValidSkeletonChoices++;
        }
    }
    return numValidSkeletonChoices;
}

int SkeletonChooser::RoundRobinForStandingStill(int i) {
    int id = -1;
    if (mLookingAtIndex < 0 || mElectiveCheckTimer <= 0.0f) {
        mLookingAtIndex = NextSkeletonIndexToTrack(mLookingAtIndex);
        mElectiveCheckTimer = 0.08f;
        mStandingStillFilter[0]->Clear();
    }

    if (mLookingAtIndex >= 0) {
        Skeleton &skel = TheGestureMgr->GetSkeleton(mLookingAtIndex);
        id = skel.TrackingID();
        mStandingStillFilter[0]->Update(
            skel.TrackingID(), TheTaskMgr.DeltaUISeconds() * 1000.0f
        );
        if (mStandingStillFilter[0]->Satisfied()) {
            mLookingAtIndex = -1;
        } else {
            if (StandingStillRaisedEnough()) {
                mElectiveCheckTimer = 0.08f;
            } else {
                mElectiveCheckTimer -= TheTaskMgr.DeltaUISeconds();
            }
        }
    }
    return id;
}

int SkeletonChooser::RoundRobinForHandRaised(int i) {
    int id = -1;
    int numValidSkeletonChoices = GetNumValidSkeletonChoices();
    if (numValidSkeletonChoices > mLastValidSkeletonCount) {
        mHandRaiseMsgTimer = 2.0f;
        mHandRaiseMsgSpamTimer = 0.0f;
        mHandRaiseMsgCount = 0;
    }
    mLastValidSkeletonCount = numValidSkeletonChoices;
    if (mLookingAtIndex < 0 || mElectiveCheckTimer <= 0.0f) {
        mLookingAtIndex = NextSkeletonIndexToTrack(mLookingAtIndex);
        mElectiveCheckTimer = 0.08f;
        mHandRaiseFilter[0]->Clear();
    }

    if (mLookingAtIndex >= 0) {
        Skeleton &skel = TheGestureMgr->GetSkeleton(mLookingAtIndex);
        int tracking_id = skel.TrackingID();
        id = tracking_id;
        mHandRaiseFilter[0]->Update(tracking_id, TheTaskMgr.DeltaUISeconds() * 1000.0f);
        if (mHandRaiseFilter[0]->HandRaised()) {
            static Symbol join_in_progress_complete("join_in_progress_complete");
            static Symbol none("none");
            ThePassiveMessenger->TriggerGenericMsg(
                join_in_progress_complete, none, kPassiveMessageGeneral, gNullStr, -1
            );
            mLookingAtIndex = -1;
        } else {
            if (HandRaisedRaisedEnough()) {
                mElectiveCheckTimer = 0.08f;
            } else {
                mElectiveCheckTimer -= TheTaskMgr.DeltaUISeconds();
                if (0 <= id && mHandRaiseMsgCount < 2) {
                    mHandRaiseMsgTimer -= TheTaskMgr.DeltaUISeconds();
                    mHandRaiseMsgSpamTimer -= TheTaskMgr.DeltaUISeconds();
                    if (mHandRaiseMsgTimer <= 0.0f && mHandRaiseMsgSpamTimer <= 0.0f
                        && mHandRaiseFilter[0]->IsStandingStill()) {
                        mElectiveCheckTimer = 0.08f;
                        mHandRaiseMsgCount++;
                        mHandRaiseMsgSpamTimer = 13.0f;
                        static Symbol doing_stupid_kinect_trick(
                            "doing_stupid_kinect_trick"
                        );
                        if (!IsAutoplaying()) {
                            const DataNode *prop =
                                TheHamProvider->Property(doing_stupid_kinect_trick, true);
                            if (prop->Int() == 0) {
                                static Symbol join_in_progress("join_in_progress");
                                static Symbol none("none");
                                ThePassiveMessenger->TriggerGenericMsg(
                                    join_in_progress,
                                    none,
                                    kPassiveMessageGeneral,
                                    gNullStr,
                                    -1
                                );
                            }
                        }
                    }
                }
            }
        }
    } else {
        mHandRaiseMsgTimer = 2.0f;
        mHandRaiseMsgSpamTimer = 0.0f;
    }
    return id;
}

void SkeletonChooser::CheckToSwitchActivePlayer() {
    int altPlayerID = mActivePlayerIndex == 0;
    int player1ID = GetAssignedPlayerSkeletonID(mActivePlayerIndex);
    int player2ID = GetAssignedPlayerSkeletonID(altPlayerID);
    if (0 <= player2ID) {
        Skeleton *skel1 = nullptr;
        if (player1ID >= 0) {
            skel1 = TheGestureMgr->GetSkeletonByTrackingID(player1ID);
        }
        if (skel1) {
            Skeleton *skel2 = TheGestureMgr->GetSkeletonByTrackingID(player2ID);
            if (skel2 && skel2->IsValid()) {
                HamPanel *pPanel = dynamic_cast<HamPanel *>(TheHamUI.FocusPanel());
                if (!pPanel || !pPanel->HasNavList()) {
                    return;
                }
                bool p2HandUp = IsHandUp(player2ID);
                bool p1HandUp = IsHandUp(player1ID);
                if (!skel1->IsValid() && p2HandUp) {
                    SwitchActiveToPlayerIndexImmediate(altPlayerID);
                    return;
                }
                if (!p1HandUp && p2HandUp) {
                    QueueActivePlayerSwitch(altPlayerID);
                    return;
                }
            }
        } else {
            SwitchActiveToPlayerIndexImmediate(altPlayerID);
            return;
        }
    }
    mQueuedActivePlayerIndex = -1;
}

void SkeletonChooser::SetPlayerSkeletonNavData(int p1ID, int p2ID) {
    bool inMode;
    static Symbol player_present("player_present");
    static Symbol ui_nav_player("ui_nav_player");

    int p1TrackingID = TheGameData->Player(0)->GetSkeletonTrackingID();
    int p2TrackingID = TheGameData->Player(1)->GetSkeletonTrackingID();
    if (p1TrackingID != p1ID && p1TrackingID != p2ID) {
        TheGameData->AssignSkeleton(0, -1);
        p1TrackingID = -1;
    }
    if (p2TrackingID != p1ID && p2TrackingID != p2ID) {
        TheGameData->AssignSkeleton(1, -1);
        p2TrackingID = -1;
    }

    static Symbol sided_colors_locked("sided_colors_locked");
    static Symbol bustamove("bustamove");
    bool sideEqual = true;
    const DataNode *sidedColorsProp = TheHamProvider->Property(sided_colors_locked);
    if (sidedColorsProp->Int() != 0 && !TheGameMode->InMode(bustamove)) {
        inMode = true;
    } else {
        inMode = false;
    }

    if (inMode) {
        Skeleton *p1Skel = TheGestureMgr->GetSkeletonByTrackingID(p1ID);
        Skeleton *p2Skel = TheGestureMgr->GetSkeletonByTrackingID(p2ID);

        SkeletonSide p1side = GetPlayerSide(0);
        int side1 = 2;
        if (p1Skel) {
            if (p1side == kSkeletonRight) {
                if (p1Skel->Center().x < 0.15f) {
                    side1 = 0;
                } else {
                    side1 = 1;
                }
            } else {
                if (p1Skel->Center().x > -0.15f) {
                    side1 = 1;
                } else {
                    side1 = 0;
                }
            }
        }

        SkeletonSide p2side = GetPlayerSide(1);
        int side2 = 2;
        if (p2Skel) {
            if (p2side == kSkeletonRight) {
                if (p2Skel->Center().x < -0.15f) {
                    side2 = 0;
                } else {
                    side2 = 1;
                }
            } else {
                if (0.15f < p2Skel->Center().x) {
                    side2 = 1;
                } else {
                    side2 = 0;
                }
            }
        }
        sideEqual = (side1 != side2);
    }

    if (p1ID > 0 && p1ID != p1TrackingID && p1ID != p2TrackingID) {
        if (p2ID <= 0 || p2ID != p1TrackingID) {
            if (sideEqual) {
                TheGameData->AssignSkeleton(0, p1ID);
                p1TrackingID = p1ID;
            } else {
                TheGameData->AssignSkeleton(0, -1);
                p1TrackingID = -1;
            }
        } else {
            if (sideEqual) {
                TheGameData->AssignSkeleton(1, p1ID);
                p2TrackingID = p1ID;
            } else {
                TheGameData->AssignSkeleton(1, -1);
                p2TrackingID = -1;
            }
        }
    }

    if (p2ID > 0 && p2ID != p1TrackingID && p2ID != p2TrackingID) {
        if (p1ID <= 0 || p1ID != p2TrackingID) {
            if (sideEqual) {
                TheGameData->AssignSkeleton(1, p2ID);
                p2TrackingID = p2ID;
            } else {
                TheGameData->AssignSkeleton(1, -1);
                p2TrackingID = -1;
            }
        } else {
            if (sideEqual) {
                TheGameData->AssignSkeleton(0, p2ID);
                p1TrackingID = p2ID;
            } else {
                TheGameData->AssignSkeleton(0, -1);
                p1TrackingID = -1;
            }
        }
    }

    // probably should be written with an INT_MAX somewhere, like p1TrackingID == INT_MAX
    bool presentP1 = (-p1TrackingID & ~p1TrackingID) < 0;
    bool presentP2 = (-p2TrackingID & ~p2TrackingID) < 0;

    if (TheGameData->Player(0)->IsAutoplaying()) {
        presentP1 = true;
    }
    if (TheGameData->Player(1)->IsAutoplaying()) {
        presentP2 = true;
    }
    SetPlayerPresent(0, presentP1);
    SetPlayerPresent(1, presentP2);
    int val = mActivePlayerIndex;
    if (!TheGestureMgr->IsTrackingAllSkeletons()) {
        TheHamProvider->SetProperty(ui_nav_player, val);
    }

    static float sFloat = 0.0f;
    if (p1ID > 0 || p2ID > 0 || IsFreestyleMode() || TheGestureMgr->InControllerMode()) {
        sFloat = 0.0f;
    } else {
        sFloat += TheTaskMgr.DeltaUISeconds();
        if (sFloat > 5.0f) {
            TheHamProvider->SetProperty(ui_nav_player, 0);
            mActivePlayerIndex = 0;
            HamPlayerData *pPlayer = TheGameData->Player(0);
            TheGestureMgr->SetActiveSkeletonTrackingID(pPlayer->GetSkeletonTrackingID());
            if (GetPlayerSide(0) != kSkeletonRight) {
                SwapPlayerSides();
            }
        }
    }

    HamPlayerData *pPlayer = TheGameData->Player(mActivePlayerIndex);
    TheGestureMgr->SetActiveSkeletonTrackingID(pPlayer->GetSkeletonTrackingID());
}

void SkeletonChooser::DrawDebug() {
    if (mDrawDebug) {
        static float sSpaceY = 0.03f;
        static float sSpaceX = 0.37f;
        static float sLeft = 0.2f;
        static float sRectWidth = 0.6f;
        static float sTop = 0.1f;
        static float sRectHeight = 0.25f;

        char string[50];
        int firstSkel = -1;
        int secondSkel = -1;
        int firstSkelID = -1;
        int secondSkelID = -1;

        for (int i = 0; i < 6; i++) {
            Skeleton &skeleton = TheGestureMgr->GetSkeleton(i);
            if (skeleton.IsTracked()) {
                if (firstSkel == -1) {
                    firstSkelID = skeleton.TrackingID();
                    firstSkel = i;
                } else if (secondSkel == -1) {
                    secondSkelID = skeleton.TrackingID();
                    secondSkel = i;
                } else {
                    MILO_ASSERT(false, 0x5e3);
                }
            }
        }

        static Hmx::Color sRectColor(0.2f, 0.2f, 0.2f, 0.7f);
        static Hmx::Color sTextColor(1.0f, 1.0f, 1.0f, 1.0f);

        TheRnd.DrawRectScreen(
            Hmx::Rect(sLeft, sTop - 0.05f, sRectWidth, sRectHeight + 0.05f),
            sRectColor,
            nullptr,
            nullptr,
            nullptr
        );

        for (int idx = 0; idx < 2; idx++) {
            int skel = (idx == 0) ? firstSkel : secondSkel;
            int id = (idx == 0) ? firstSkelID : secondSkelID;

            if (skel >= 0) {
                for (int i = 0; i < 7; i++) {
                    sprintf_s<50>(string, "");
                    switch (i) {
                    case 0: {
                        int activeIdx = TheGestureMgr->GetActiveSkeletonIndex();
                        sprintf_s<50>(
                            string,
                            "Skeleton %d %s",
                            skel,
                            (activeIdx == skel) ? "(active)" : ""
                        );
                    } break;
                    case 1: {
                        Skeleton &skeleton = TheGestureMgr->GetSkeleton(skel);
                        sprintf_s<50>(string, "Valid: %d", skeleton.IsValid());
                    } break;
                    case 2:
                        sprintf_s<50>(string, "Arms crossed: %d", AreArmsCrossed(id));
                        break;
                    case 3:
                        sprintf_s<50>(string, "Hand up: %d", IsHandUp(id));
                        break;
                    case 4: {
                        if (0 <= firstSkel && 0 <= secondSkel) {
                            if (idx == 0) {
                                sprintf_s<50>(
                                    string,
                                    "Is behind: %d",
                                    IsBehindPlayer(firstSkelID, secondSkelID)
                                );
                            } else {
                                sprintf_s<50>(
                                    string,
                                    "Is behind: %d",
                                    IsBehindPlayer(secondSkelID, firstSkelID)
                                );
                            }
                        }
                    } break;
                    case 5:
                        sprintf_s<50>(string, "Centered: %d", IsCentered(id));
                        break;
                    case 6:
                        sprintf_s<50>(string, "At edge: %d", IsAtEdge(id));
                        break;
                    }

                    TheRnd.DrawStringScreen(
                        string,
                        Vector2(idx * sSpaceX + sLeft, i * sSpaceY + sTop),
                        sTextColor,
                        true
                    );
                }
            }
        }

        if (0 <= mQueuedActivePlayerIndex) {
            sprintf_s<50>(
                string,
                "Switching to %d in %f seconds",
                mQueuedActivePlayerIndex,
                mSwitchDelay - mSwitchTimer
            );

            TheRnd.DrawStringScreen(
                string, Vector2(sLeft + 0.1f, sSpaceY * 7.0f + sTop), sTextColor, true
            );
        }
    }
}

void SkeletonChooser::ChoosePlayerSides() {
    unsigned int tracking_id_00 = TheGameData->Player(0)->GetSkeletonTrackingID();
    unsigned int tracking_id = TheGameData->Player(1)->GetSkeletonTrackingID();
    static Symbol ui_nav_mode("ui_nav_mode");
    static Symbol game("game");
    static Symbol sided_colors_locked("sided_colors_locked");
}
