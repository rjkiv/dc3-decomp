#include "hamobj/HamCharacter.h"
#include "HamCharacter.h"
#include "HamDirector.h"
#include "HamRegulate.h"
#include "char/CharBones.h"
#include "char/CharClip.h"
#include "char/CharDriver.h"
#include "char/CharEyes.h"
#include "char/CharFaceServo.h"
#include "char/CharLipSync.h"
#include "char/CharLipSyncDriver.h"
#include "char/CharServoBone.h"
#include "char/CharWeightable.h"
#include "char/Character.h"
#include "char/FileMerger.h"
#include "char/Waypoint.h"
#include "hamobj/HamDriver.h"
#include "hamobj/HamGameData.h"
#include "macros.h"
#include "math/Mtx.h"
#include "math/Rot.h"
#include "obj/Data.h"
#include "obj/DataUtl.h"
#include "obj/Dir.h"
#include "obj/DirLoader.h"
#include "obj/Msg.h"
#include "obj/Object.h"
#include "obj/Task.h"
#include "obj/Utl.h"
#include "os/Debug.h"
#include "os/File.h"
#include "os/System.h"
#include "rndobj/Anim.h"
#include "rndobj/Draw.h"
#include "rndobj/Tex.h"
#include "rndobj/TexBlender.h"
#include "rndobj/Trans.h"
#include "synth/Synth.h"
#include "utl/BinStream.h"
#include "utl/FilePath.h"
#include "utl/Loader.h"
#include "utl/Std.h"
#include "utl/Symbol.h"
#include <list>

namespace {
    const char *kCrewCardMeshName = "crew_card.mesh";
}

CharClip *HamCharacter::sSkeletonClips[kNumSkeletons];
bool HamCharacter::sLoadVO = true;

String mCampaignVO;

HamCharacter::HamCharacter()
    : mCampaignVOBankDir(0), mCampaignVODir(0), mFileMerger(0), mIsBackup(0), mShowBox(0),
      mOutfitLoaded(1), mEyes(this), mGender(kHamFemale), mUsedRestStep(0),
      mPollWhenHidden(0), mTexBlendersActive(1), mEffectors(this), mStoredSongOffset(0),
      mNeutralSkelDir(0), mSkeletonBones(0), mCrewCard(nullptr), mUseCameraSkeleton(0) {
    mWaypoint = Hmx::Object::New<Waypoint>();
    mWaypoint->SetAngRadius(0);
    mWaypoint->SetRadius(36);
    mWaypoint->SetYRadius(36);
    mWaypoint->SetStrictRadiusDelta(0.01);
    const char *path = "";
    DataArray *cfg = SystemConfig("objects", "HamCharacter");
    if (cfg->FindData("skeleton_path", path, false) && *path != '\0') {
        FilePathTracker tracker(path);
        mNeutralSkelDir =
            DirLoader::LoadObjects("neutral_skeleton.milo", nullptr, nullptr);
        MILO_ASSERT(mNeutralSkelDir, 0x7D);
        mSkeletonBones =
            mNeutralSkelDir->Find<CharServoBone>("skeleton_bones.servo", true);
        MILO_ASSERT(mSkeletonBones, 0x7F);
    }
}

HamCharacter::~HamCharacter() {
    if (TheSynth) {
        TheSynth->RemovePlayHandler(this);
    }
    delete mWaypoint;
}

BEGIN_HANDLERS(HamCharacter)
    HANDLE(configure_file_merger, OnConfigureFileMerger)
    HANDLE_ACTION(start_load, StartLoad(_msg->Int(2)))
    HANDLE(cam_teleport, OnCamTeleport)
    HANDLE(post_delete, OnPostDelete)
    HANDLE_ACTION(set_lipsync_offset, SetLipsyncOffset(_msg->Float(2)))
    HANDLE(sound_play, OnSoundPlay)
    HANDLE_ACTION(
        enable_facial_animation,
        EnableFacialAnimation(_msg->Obj<CharLipSync>(2), _msg->Float(3))
    )
    HANDLE_ACTION(set_blinking, SetBlinking(_msg->Int(2)))
    HANDLE_EXPR(crew_card_found, Find<RndMesh>(kCrewCardMeshName, false))
    HANDLE_ACTION(set_campaign_vo, SetCampaignVo(_msg->Str(2)))
    HANDLE_EXPR(get_campaign_vo_bank, mCampaignVOBankDir)
    HANDLE(toggle_interests_overlay, OnToggleInterestDebugOverlay)
    HANDLE_SUPERCLASS(Character)
END_HANDLERS

BEGIN_PROPSYNCS(HamCharacter)
    SYNC_PROP(outfit, mOutfit)
    SYNC_PROP(outfit_dir, mOutfitDir)
    SYNC_PROP(show_box, mShowBox)
    SYNC_PROP(gender, (int &)mGender)
    SYNC_PROP_SET(force_blink, true, if (_val.Int()) ForceBlink())
    SYNC_PROP_SET(enable_auto_blinks, true, EnableBlinks(_val.Int(), false))
    SYNC_PROP_SET(
        force_lookat,
        mEyes->GetCurrentInterest() ? Symbol(mEyes->GetCurrentInterest()->Name())
                                    : Symbol(),
        SetFocusInterest(_val.Sym(), 0)
    )
    SYNC_PROP(poll_when_hidden, mPollWhenHidden)
    SYNC_PROP_MODIFY(
        tex_blenders_active, mTexBlendersActive, SetTexBlendersActive(mTexBlendersActive)
    )
    SYNC_PROP_SET(crew_card_showing, GetCrewCardShowing(), SetCrewCardShowing(_val.Int()))
    SYNC_PROP_SET(prop_0_showing, GetPropShowing(0), SetPropShowing(0, _val.Int()))
    SYNC_PROP_SET(prop_1_showing, GetPropShowing(1), SetPropShowing(1, _val.Int()))
    SYNC_PROP_SET(prop_2_showing, GetPropShowing(2), SetPropShowing(2, _val.Int()))
    SYNC_PROP_SET(prop_3_showing, GetPropShowing(3), SetPropShowing(3, _val.Int()))
    SYNC_SUPERCLASS(Character)
END_PROPSYNCS

BEGIN_SAVES(HamCharacter)
    SAVE_REVS(3, 0)
    SAVE_SUPERCLASS(Character)
    bs << mOutfit;
    bs << mOutfitDir;
    bs << mShowBox;
    bs << mPollWhenHidden;
    bs << mTexBlendersActive;
END_SAVES

BEGIN_COPYS(HamCharacter)
    COPY_SUPERCLASS(Character)
    CREATE_COPY(HamCharacter)
    BEGIN_COPYING_MEMBERS
        COPY_MEMBER(mOutfit)
        COPY_MEMBER(mShowBox)
        COPY_MEMBER(mOutfitDir)
        COPY_MEMBER(mGender)
        COPY_MEMBER(mPollWhenHidden)
        COPY_MEMBER(mTexBlendersActive)
    END_COPYING_MEMBERS
END_COPYS

BEGIN_LOADS(HamCharacter)
    PreLoad(bs);
    PostLoad(bs);
END_LOADS

INIT_REVS(3, 0)

void HamCharacter::PreLoad(BinStream &bs) {
    LOAD_REVS(bs)
    ASSERT_REVS(3, 0)
    Character::PreLoad(d);
    int hash = HashUsed();
    // these are oddly specific numbers
    Reserve((hash + 20) * 2, StringUsed() + 440);
    PUSH_REVS(d);
}

void HamCharacter::PostLoad(BinStream &bs) {
    POP_REVS(bs);
    Character::PostLoad(bs);
    if (gLoadingProxyFromDisk) {
        Symbol s;
        d >> s;
    } else {
        d >> mOutfit;
    }
    if (d.rev > 0) {
        d >> mOutfitDir;
    }
    if (d.rev > 1) {
        d >> mShowBox;
    }
    if (d.rev > 2) {
        d >> mPollWhenHidden;
        bool active;
        d >> active;
        SetTexBlendersActive(active);
    }
}

inline bool IsServoBlinking(const CharFaceServo *servo) {
    return !servo->BlinkClipLeftName().Null() || servo->BlinkClipRightName().Null();
}

void HamCharacter::SyncObjects() {
    const char *meshes[2] = { "bone_pelvis.mesh", "spot_neck.mesh" };
    for (int i = 0; i < DIM(meshes); i++) {
        RndTransformable *t = Find<RndTransformable>(meshes[i], false);
        if (t) {
            t->SetTransParent(this, false);
        }
    }
    if (mOutfitLoaded && BoneServo()) {
        mOutfitLoaded = false;
        BoneServo()->AcquirePose();
    }
    SetTexBlendersActive(mTexBlendersActive);
    Character::SyncObjects();
    if (Find<CharLipSyncDriver>("face.lipdrv", false)) {
        CharFaceServo *servo = Find<CharFaceServo>("face.faceservo", false);
        CharLipSyncDriver *lipDrv = Find<CharLipSyncDriver>("face.lipdrv", false);
        EnableFacialAnimation(lipDrv->GetLipSync(), 0);
        SetBlinking(servo && IsServoBlinking(servo));
    }
    mCrewCard = Find<RndMesh>(kCrewCardMeshName, false);
}

void HamCharacter::Draw() {
    if (!Showing() && !mTexBlendersActive) {
        for (ObjDirItr<RndTexBlender> it(this, true); it != nullptr; ++it) {
            it->DrawShowing();
        }
    }
    RndDrawable::Draw();
}

void HamCharacter::DrawShowing() {
    Character::DrawShowing();
    if (mShowBox) {
        mWaypoint->Highlight();
    }
}

void HamCharacter::Poll() {
    float f19;
    if (SongAnimation() == -1 || InClipTest()) {
        if (mDriver) {
            mDriver->SetWeight(1);
        }
    } else {
        if (mDriver) {
            mDriver->SetWeight(0);
        }
    }
    bool oldShowing = Showing();
    if (!oldShowing && mPollWhenHidden) {
        SetShowing(true);
    }
    Character::Poll();
    SetShowing(oldShowing);
    RndTransformable *boneMesh = Find<RndTransformable>("bone_prop0.mesh", false);
    if (boneMesh) {
        RndTransformable *spotMesh = Find<RndTransformable>("spot_prop0.mesh", false);
        if (spotMesh) {
            if (SongAnimation() != -1) {
                f19 = 0;
            } else if (mDriver->First()) {
                f19 = mDriver->EvaluateFlags(2);
            } else {
                f19 = 1;
            }
            QuatXfm q1c0(boneMesh->WorldXfm());
            QuatXfm q1a0(spotMesh->WorldXfm());
            QuatXfm q14;
            Interp(q1a0.v, q1c0.v, f19, q14.v);
            Interp(q1a0.q, q1c0.q, f19, q14.q);
            Transform tf180;
            tf180.v = q14.v;
            MakeRotMatrix(q14.q, tf180.m);
            boneMesh->SetWorldXfm(tf180);
        }
    }

    RndMat *robotFaceMat = Find<RndMat>("robot_face.mat", false);
    if (robotFaceMat) {
        CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
        CharLipSync::PlayBack *playback = driver->GetSongPlayer();
        const char *name = "base";
        if (playback) {
            float val = 0;
            for (int i = 0; i < playback->mWeights.size(); i++) {
                CharLipSync::PlayBack::Weight &cur = playback->mWeights[i];
                if (cur.clip) {
                    if (MaxEq(val, cur.current)) {
                        name = cur.clip->Name();
                    }
                }
            }
        }
        char buf[256];
        strcpy(buf, name);
        strlwr(buf);
        strcat(buf, ".tex");
        RndTex *tex = Find<RndTex>(buf, false);
        if (tex) {
            robotFaceMat->SetDiffuseTex(tex);
        } else {
            tex = Find<RndTex>("base.tex", false);
            if (tex) {
                robotFaceMat->SetDiffuseTex(tex);
            } else {
                MILO_NOTIFY_ONCE(
                    "%s could not find viseme texture %s", PathName(this), buf
                );
            }
        }
    }
}

void HamCharacter::Enter() {
    Character::Enter();
    if (BoneServo()) {
        BoneServo()->Regulate(nullptr);
    }
    if (Regulator()) {
        Regulator()->Clear();
    }
    mUsedRestStep = nullptr;
    TheSynth->AddPlayHandler(this);
}

void HamCharacter::Exit() {
    if (TheSynth) {
        TheSynth->RemovePlayHandler(this);
    }
    Character::Exit();
}

void HamCharacter::AddedObject(Hmx::Object *obj) {
    Character::AddedObject(obj);
    static Symbol HamIKEffector("HamIKEffector");
    Symbol className = obj->ClassName();
    if (streq(obj->Name(), "char.fm")) {
        mFileMerger = dynamic_cast<FileMerger *>(obj);
    } else if (streq(obj->Name(), "CharEyes.eyes")) {
        mEyes = dynamic_cast<CharEyes *>(obj);
    } else if (className == HamIKEffector) {
        mEffectors.push_back(dynamic_cast<CharWeightable *>(obj));
    }
}

void HamCharacter::RemovingObject(Hmx::Object *obj) {
    Character::RemovingObject(obj);
    if (obj == mFileMerger) {
        mFileMerger = nullptr;
    }
}

void HamCharacter::Init() {
    HamCharacter::Register();
    TheDebug.AddExitCallback(HamCharacter::Terminate);
    const char *path = "";
    DataArray *cfg = SystemConfig("objects", "HamCharacter");
    static Symbol CHARCLIP_SKELETONS("CHARCLIP_SKELETONS");
    DataArray *macro = DataGetMacro(CHARCLIP_SKELETONS);
    if (macro) {
        if (cfg->FindData("skeleton_path", path, false) && *path != '\0') {
            FilePathTracker tracker(path);
            int numSkels = macro->Size();
            MILO_ASSERT(numSkels == kNumSkeletons, 0x42);
            ObjectDir *clips =
                DirLoader::LoadObjects("skeleton_clips.milo", nullptr, nullptr);
            MILO_ASSERT(clips, 0x45);
            for (int i = 0; i < numSkels; i++) {
                Symbol s = macro->Sym(i);
                sSkeletonClips[i] =
                    clips->Find<CharClip>(MakeString("%s_skeleton", s), true);
                MILO_ASSERT(sSkeletonClips[i], 0x4C);
            }
        }
    }
}

void HamCharacter::Terminate() {
    for (int i = 0; i < kNumSkeletons; i++) {
        delete sSkeletonClips[i];
    }
}

String HamCharacter::GetCampaignVo() { return mCampaignVO; }

void HamCharacter::StartLoad(bool async) {
    if (!mFileMerger->StartLoad(async)) {
        SyncObjects();
    }
}

void HamCharacter::SetOutfit(Symbol outfit) { mOutfit = outfit; }
void HamCharacter::SetOutfitDir(Symbol outfitDir) { mOutfitDir = outfitDir; }

void HamCharacter::UnloadAll() {
    if (mFileMerger)
        mFileMerger->Clear();
}

String HamCharacter::GetCampaignVoMilo() {
    return MakeString("sfx/loc/eng/campaign/%s.milo", mCampaignVO);
}

void HamCharacter::SetTexBlendersActive(bool active) {
    mTexBlendersActive = active;
    for (ObjDirItr<RndTexBlender> it(this, true); it != nullptr; ++it) {
        it->SetShowing(active);
    }
}

bool HamCharacter::InClipTest() {
    if (TheLoadMgr.EditMode() && streq(Dir()->Name(), "clip_test")) {
        return true;
    } else
        return false;
}

void HamCharacter::SetIKEffectorWeights(float weight) {
    FOREACH (it, mEffectors) {
        auto w = *it;
        if (w) {
            w->SetWeight(weight);
        }
    }
}

void HamCharacter::ResyncLipSync(CharLipSync *sync) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        if (sync) {
            driver->SetLipSync(sync);
        }
        driver->Sync();
    }
}

void HamCharacter::PlayBaseViseme() {
    ObjectDir *visemeDir = Find<ObjectDir>("viseme", false);
    if (visemeDir) {
        CharFaceServo *servo = Find<CharFaceServo>("face.faceservo", false);
        if (servo) {
            servo->SetClips(visemeDir);
            CharClip *clip = servo->BaseClip();
            if (clip) {
                clip->PoseMeshes(this, clip->StartBeat());
            }
        }
    }
}

void HamCharacter::EnableFacialAnimation(CharLipSync *sync, float f2) {
    MILO_LOG(
        "HamCharacter::EnableFacialAnimation Name:%s lipsync name:%s\n",
        Name(),
        SafeName(sync)
    );
    ObjectDir *visemeDir = Find<ObjectDir>("viseme", false);
    if (visemeDir && !visemeDir->Find<CharClip>("Base", false)) {
        return;
    }
    mStoredSongOffset = f2;
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (sync && driver) {
        if (!driver->SetLipSync(sync)) {
            driver->Sync();
        }
        driver->SetSongOffset(f2);
        String str(FileGetBase(sync->Name()));
        str += ".anim";
        RndAnimatable *anim = sync->Dir()->Find<RndAnimatable>(str.c_str(), false);
        if (anim) {
            static Symbol animate("animate");
            anim->Handle(Message(animate), true);
        }
    }
}

void HamCharacter::DisableFacialAnimation() {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->SetLipSync(nullptr);
        driver->Sync();
    }
}

void HamCharacter::ResetFacialAnimation() {
    MILO_LOG("HamCharacter::ResetFacialAnimation() Name:%s\n", Name());
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->ClearLipSync();
    }
}

void HamCharacter::SetBlinking(bool blinking) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    ObjectDir *visemeDir = Find<ObjectDir>("viseme", false);
    if (visemeDir) {
        CharFaceServo *servo = Find<CharFaceServo>("face.faceservo", false);
        if (servo) {
            servo->SetBlinkClipLeft(blinking ? "Blink" : "");
            servo->SetBlinkClipRight(blinking ? "Blink" : "");
            servo->SetClips(visemeDir);
        }
        if (driver && visemeDir->Find<CharClip>("Base", false)) {
            driver->SetClips(visemeDir);
        }
    }
}

void HamCharacter::BlendInFaceOverrides(float f1) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->BlendInOverrides(f1);
    }
}

void HamCharacter::BlendOutFaceOverrides(float f1) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->BlendOutOverrides(f1);
    }
}

void HamCharacter::SetLipsyncOffset(float offset) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->SetSongOffset(mStoredSongOffset + offset);
    }
}

void HamCharacter::SetFaceOverrideWeight(float weight) {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->SetOverrideClipWeight(weight);
    }
}

float HamCharacter::GetFaceOverrideWeight() {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    return driver ? driver->GetOverrideClipWeight() : 0;
}

void HamCharacter::SetUseCameraSkeleton(bool use) {
    mUseCameraSkeleton = use;
    if (mUseCameraSkeleton) {
        SetIKEffectorWeights(0);
    } else {
        SetIKEffectorWeights(1);
    }
}

Symbol HamCharacter::GetFaceOverrideClip() {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        CharClip *clip = driver->GetOverrideClip();
        if (clip) {
            return clip->Name();
        }
    }
    return Symbol();
}

void HamCharacter::ResetFaceOverrideBlending() {
    CharLipSyncDriver *driver = Find<CharLipSyncDriver>("face.lipdrv", false);
    if (driver) {
        driver->ResetOverrideBlend();
    }
}

void HamCharacter::SetCampaignVo(const char *cc) {
    mCampaignVO = cc;
    if (mCampaignVOBankDir) {
        RELEASE(mCampaignVOBankDir);
    }
    if (!mCampaignVO.empty()) {
        String milo = GetCampaignVoMilo();
        mCampaignVODir = DirLoader::LoadObjects(FilePath(milo.c_str()), nullptr, nullptr);
        for (ObjDirItr<Hmx::Object> it(mCampaignVODir, false); it != nullptr; ++it) {
            if (it->Type() == "character_vo") {
                mCampaignVOBankDir = it;
                return;
            }
        }
    }
}

bool HamCharacter::IsLoading() {
    if (mFileMerger) {
        return mFileMerger->HasPendingFiles();
    } else
        return false;
}

HamRegulate *HamCharacter::Regulator() { return Find<HamRegulate>("song.hreg", false); }
HamDriver *HamCharacter::SongDriver() { return Find<HamDriver>("song.hdrv", false); }

int HamCharacter::SongAnimation() {
    CharDriver *d = Driver();
    CharClip *c = nullptr;
    if (d) {
        c = d->FirstClip();
        if (c) {
            if (!(c->Type() == "main")) {
                TheDebugFailer
                    << MakeString(kAssertStr, __FILE__, 0x3AB, "c->Type() == \"main\"");
            }
        }
    }
    if (InClipTest()) {
        if (c && c->Dir()->Dir() != this) {
            return c->Property("clip_skeleton_index", false)->Int();
        } else {
            return -1;
        }
    } else if (mUseCameraSkeleton) {
        return -1;
    } else if (c) {
        return -1;
    } else {
        if (SongDriver()) {
            c = SongDriver()->FirstClip();
            if (c) {
                MILO_ASSERT(c->Type() == "main", 0x3C8);
                return c->Property("clip_skeleton_index", false)->Int();
            }
        }
        return 0;
    }
}

bool HamCharacter::GetPropShowing(int prop) {
    return mProps.size() > prop && mProps[prop] && mProps[prop]->Showing();
}

void HamCharacter::SetPropShowing(int prop, bool show) {
    if (mProps.size() > prop) {
        if (mProps[prop]) {
            mProps[prop]->SetShowing(show);
        }
    }
}

void HamCharacter::ApplyBlendedSkeletons(HamDriver *driver, CharClip *clip, float f) {
    if (clip->NumSamples() != 0) {
        auto &layers = driver->Layers();
        FOREACH (it, layers.layers) {
            HamDriver::LayerClip *layerClip;
            if ((*it)->FirstClip() == clip && (*it)->usedWeight == f) {
                layerClip = dynamic_cast<HamDriver::LayerClip *>(*it);
                if (layerClip) {
                    float val =
                        TheTaskMgr.Beat() - layerClip->startBeat + clip->StartBeat();
                    clip->ApplyBlendedSkeletons(sSkeletonClips, *mSkeletonBones, val, f);
                    return;
                }
            }
        }
    }

    int skeletonIndex = clip->Property("clip_skeleton_index", false)->Int();
    sSkeletonClips[skeletonIndex]->ScaleAdd(*mSkeletonBones, f, 0, 0);
}

void HamCharacter::BlendInFaceOverrideClip(Symbol s, float f1, float f2) {
    CharLipSyncDriver *faceDriver = Find<CharLipSyncDriver>("face.lipdrv", false);
    bool found = false;
    if (faceDriver) {
        if (s.Null()) {
            found = true;
            faceDriver->SetOverrideClip(nullptr);
        } else {
            for (ObjDirItr<CharClip> it(
                     faceDriver->GetOverrideOptions() ? faceDriver->GetOverrideOptions()
                                                      : faceDriver->GetClips(),
                     false
                 );
                 it != nullptr;
                 ++it) {
                if (s == it->Name()) {
                    found = true;
                    faceDriver->BlendInOverrideClip(it, f1, f2);
                }
            }

            if (!found) {
                MILO_NOTIFY(
                    "HamCharacter::SetFaceOverrideClip couldn\'t find clip named %s for %s",
                    s.Str(),
                    Name()
                );
                return;
            }
        }
    }
    if (!found) {
        // they really copied and pasted this from SetFaceOverrideClip
        MILO_NOTIFY(
            "HamCharacter::SetFaceOverrideClip couldn\'t find  lip sync driver for %s",
            Name()
        );
    }
}

void HamCharacter::SetFaceOverrideClip(Symbol s, bool notify) {
    CharLipSyncDriver *faceDriver = Find<CharLipSyncDriver>("face.lipdrv", false);
    bool found = false;
    if (faceDriver) {
        if (s.Null()) {
            found = true;
            faceDriver->SetOverrideClip(nullptr);
        } else {
            for (ObjDirItr<CharClip> it(
                     faceDriver->GetOverrideOptions() ? faceDriver->GetOverrideOptions()
                                                      : faceDriver->GetClips(),
                     false
                 );
                 it != nullptr;
                 ++it) {
                if (s == it->Name()) {
                    found = true;
                    faceDriver->SetOverrideClip(it);
                }
            }
            if (!found && notify) {
                MILO_NOTIFY(
                    "HamCharacter::SetFaceOverrideClip couldn\'t find clip named %s for %s",
                    s.Str(),
                    Name()
                );
                return;
            }
        }
    }
    if (!found && notify) {
        MILO_NOTIFY(
            "HamCharacter::SetFaceOverrideClip couldn\'t find  lip sync driver for %s",
            Name()
        );
    }
}

ObjectDir *HamCharacter::GetNeutralSkeleton() {
    if (SongAnimation() != -1) {
        HamDriver *driver = Find<HamDriver>("song.hdrv", false);
        if (driver && driver->FirstClip()) {
            driver->SetClipWeightMap();
            auto weights = driver->ClipWeights();
            if (weights.empty()) {
                return this;
            }
            mSkeletonBones->Zero();
            FOREACH (it, weights) {
                CharClip *first = it->first;
                float second = it->second;
                if (first) {
                    ApplyBlendedSkeletons(driver, first, second);
                }
            }
            mSkeletonBones->Poll();
        } else {
            CharClip *firstPlayingClip = mDriver->FirstPlayingClip();
            if (firstPlayingClip) {
                mSkeletonBones->Zero();
                mDriver->SetClipWeightMap();
                auto weights = mDriver->ClipMap();
                FOREACH (it, weights) {
                    CharClip *first = it->first;
                    float second = it->second;
                    if (first && second > 0) {
                        int idx = first->Property("clip_skeleton_index", false)->Int();
                        sSkeletonClips[idx]->ScaleAdd(*mSkeletonBones, second, 0, 0);
                    }
                }
                mSkeletonBones->Poll();
            } else {
                mSkeletonBones->Zero();
                sSkeletonClips[mGender == kHamFemale ? 1 : 0]->ScaleAdd(
                    *mSkeletonBones, 1, 0, 0
                );
                mSkeletonBones->Poll();
            }
        }
    } else {
        CharClip *firstClip = mDriver->FirstClip();
        if (firstClip && (firstClip->Flags() & 1U) == 0) {
            mSkeletonBones->Zero();
            sSkeletonClips[mGender == kHamFemale ? 1 : 0]->ScaleAdd(
                *mSkeletonBones, 1, 0, 0
            );
            mSkeletonBones->Poll();
        } else {
            return this;
        }
    }
    return mNeutralSkelDir;
}

DataNode HamCharacter::OnConfigureFileMerger(DataArray *a) {
    FilePathTracker tracker(FileRoot());
    if (!mFileMerger) {
        return 0;
    } else {
        mOutfitLoaded = true;
        FilePath outfitPath = "";
        FilePath visemePath = "";
        FilePath voPath = "";
        mIsBackup = !strstr(mOutfitDir.Str(), "dancer");
        if (!mOutfit.Null()) {
            const char *model = GetOutfitModel(mOutfit);
            outfitPath.Set(FilePath::Root().c_str(), model);
            Symbol charSym = GetOutfitCharacter(mOutfit);
            const char *viseme = GetCharacterViseme(charSym);
            visemePath.Set(FilePath::Root().c_str(), viseme);
            if (!mIsBackup) {
                String vo = GetCampaignVo();
                if (!vo.empty()) {
                    voPath.Set(FilePath::Root().c_str(), GetCampaignVoMilo().c_str());
                } else {
                    voPath.Set(FilePath::Root().c_str(), "sfx/lipsynchelper.milo");
                }
                const char *localized = FileLocalize(voPath.c_str(), nullptr);
                voPath.Set(FilePath::Root().c_str(), localized);
            }
        }
        mFileMerger->Select("outfit", outfitPath, false);
        FileMerger::Merger *merger = mFileMerger->FindMerger("vo_bank", false);
        if (merger) {
            if (sLoadVO) {
                merger->Select(voPath, false);
            } else {
                merger->Select(gNullStr, false);
            }
        }
        FileMerger::Merger *visemeMerger = mFileMerger->FindMerger("viseme", false);
        if (visemeMerger) {
            visemeMerger->Select(visemePath, false);
        }
        return 0;
    }
}

DataNode HamCharacter::OnPostDelete(DataArray *a) {
    Symbol s = a->Sym(2);
    if (s == "outfit") {
        ObjectDir *clipDir = Find<ObjectDir>("clips", false);
        if (clipDir) {
            mDriver->SetClips(clipDir);
        }
    }
    return 0;
}

DataNode HamCharacter::OnToggleInterestDebugOverlay(DataArray *a) {
    if (mEyes) {
        mEyes->ToggleInterestsDebugOverlay();
    }
    return 0;
}

DataNode HamCharacter::OnCamTeleport(DataArray *a) {
    // actually dumb, it marks dirty before setting the xfm
    Transform &localXfm = mWaypoint->DirtyLocalXfm();
    localXfm = LocalXfm();
    if (Regulator()) {
        Regulator()->Clear();
    }
    return 0;
}

DataNode HamCharacter::OnSoundPlay(const DataArray *a) {
    const DataNode &val = a->Node(2).Evaluate();
    if (val.Type() == kDataObject) {
        Hmx::Object *obj = val.ObjectValue();
        if (!obj) {
            return 0;
        }

        Sound *sound = dynamic_cast<Sound *>(obj);
        if (sound) {
            if (mOutfit.Str()[0] == '\0') {
                MILO_NOTIFY(
                    "HamCharacter::OnSoundPlay: No outfit specified for character %s. Not going to play lipsync\n",
                    Name()
                );
                return 0;
            }
            Symbol outfitCharacter = GetOutfitCharacter(mOutfit);
            StackString<128> soundname = sound->Name();
            if (soundname.find(outfitCharacter.Str()) != -1) {
                CharLipSync *lipSync = CharLipSync::FindLipSyncForSound(sound);
                if (lipSync) {
                    MILO_LOG(
                        "HamCharacter: found lipsync [%s] to play for sound [%s]\n",
                        lipSync->Name(),
                        sound->Name()
                    );
                    EnableFacialAnimation(
                        lipSync, -TheTaskMgr.Seconds(TaskMgr::kTaskTRVideo)
                    );
                }
            }
        }
    }
    return 0;
}
