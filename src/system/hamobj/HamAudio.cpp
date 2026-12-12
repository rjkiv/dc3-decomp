#include "hamobj/HamAudio.h"
#include "math/Utl.h"
#include "obj/Data.h"
#include "obj/Object.h"
#include "os/Debug.h"
#include "os/System.h"
#include "synth/Faders.h"
#include "synth/FxSend.h"
#include "synth/Stream.h"
#include "synth/Synth.h"
#include "utl/Loader.h"
#include "utl/MemMgr.h"
#include "utl/SongInfoAudioType.h"
#include "utl/SongInfoCopy.h"
#include "utl/TimeConversion.h"
#include <cmath>

HamAudio::HamAudio()
    : mAudioLoader(0), mAudioData(0), mCurrSongInfo(0), mSongStream(0), mStreamEnabled(0),
      mMasterFader(Hmx::Object::New<Fader>()), mMuteMaster(0), mInitSend(0) {
    mSongStreams[0] = nullptr;
    mSongStreams[1] = nullptr;
    mCrossFaders[0] = Hmx::Object::New<Fader>();
    mCrossFaders[1] = Hmx::Object::New<Fader>();
}

HamAudio::~HamAudio() {
    Clear();
    RELEASE(mMasterFader);
    RELEASE(mCrossFaders[0]);
    RELEASE(mCrossFaders[1]);
}

BEGIN_HANDLERS(HamAudio)
    HANDLE_ACTION(toggle_mute_master, ToggleMuteMaster())
    HANDLE_ACTION(set_mute_master, SetMuteMaster(_msg->Int(2)))
    HANDLE_ACTION(print_faders, PrintFaders())
    HANDLE_EXPR(num_channels, (int)mChannelFaders.size())
    HANDLE_ACTION(
        set_channel_volume, mChannelFaders[_msg->Int(2)]->SetVolume(_msg->Float(3))
    )
    HANDLE_ACTION_IF(
        set_track_volume,
        mTracks[_msg->Sym(2)],
        mTracks[_msg->Sym(2)]->SetVolume(_msg->Float(3))
    )
    HANDLE_ACTION(set_loop, SetLoop(_msg->Float(2), _msg->Float(3)))
    HANDLE_ACTION(clear_loop, ClearLoop())
    HANDLE(get_loop_beats, OnGetCurrentLoopBeats)
    HANDLE_ACTION(jump, Jump(_msg->Float(2)))
    HANDLE(set_crossfade_jump, OnSetCrossfadeJump)
    HANDLE_SUPERCLASS(Hmx::Object)
END_HANDLERS

BEGIN_PROPSYNCS(HamAudio)
    if (GetSongStream()) {
        SYNC_PROP_SET(
            speed, GetSongStream()->GetSpeed(), GetSongStream()->SetSpeed(_val.Float())
        )
    } else {
        SYNC_PROP_SET(speed, 1.0f, )
    }
    SYNC_SUPERCLASS(Hmx::Object)
END_PROPSYNCS

bool HamAudio::IsReady() {
    if (!mSongStream && !mAudioData) {
        if (mAudioLoader && mAudioLoader->IsLoaded()) {
            FinishLoad();
        } else
            return false;
    }
    mStreamEnabled = mSongStream && mSongStream->IsReady();
    return mStreamEnabled;
}

bool HamAudio::Paused() const { return !(mSongStream && mSongStream->IsPlaying()); }

void HamAudio::SetPaused(bool pause) {
    if (mSongStream) {
        if (pause) {
            mSongStream->Stop();
        } else if (!mSongStream->IsPlaying()) {
            mSongStream->Play();
        }
    }
}

void HamAudio::Poll() {
    if (gMiloTool && mAudioLoader && !mAudioLoader->IsLoaded()) {
        mAudioLoader->PollLoading();
    }
    PollCrossfade();
}

float HamAudio::GetTime() const {
    if (mSongStream) {
        return mSongStream->GetTime();
    }
    return 0;
}

void HamAudio::SetMasterVolume(float vol) {
    mMasterVolume = vol;
    UpdateMasterFader();
}

void HamAudio::SetMuteMaster(bool mute) {
    mMuteMaster = mute;
    UpdateMasterFader();
}

void HamAudio::ToggleMuteMaster() {
    mMuteMaster = !mMuteMaster;
    UpdateMasterFader();
}

void HamAudio::UpdateMasterFader() {
    float masterVolume;
    if (mMuteMaster != 0) {
        masterVolume = kDbSilence;
    } else {
        masterVolume = mMasterVolume;
    }
    mMasterFader->SetVolume(masterVolume);
}

bool HamAudio::Fail() { return mSongStream && mSongStream->Fail(); }
bool HamAudio::IsFinished() const { return mSongStream && mSongStream->IsFinished(); }

void HamAudio::Jump(float f1) {
    if (mSongStream) {
        mSongStream->Stop();
        mCrossFaders[0]->SetVolume(0);
        mCrossFaders[1]->SetVolume(kDbSilence);
        mActiveCrossfade.state = CFS_UNSET;
        if (mSongStreams[1]) {
            mSongStreams[1]->Stop();
        }
        mStreamEnabled = false;
        mSongStream->Resync(f1);
    }
}

void HamAudio::ClearLoop() {
    if (GetSongStream()) {
        GetSongStream()->ClearJump();
    }
    mQueuedCrossfade.state = CFS_UNSET;
}

void HamAudio::DeleteFaders() {
    DeleteAll(mChannelFaders);
    FOREACH (it, mTracks) {
        RELEASE(it->second);
    }
    mTracks.clear();
}

void HamAudio::Clear() {
    if (mSongStream) {
        for (int i = 0; i < 2; i++) {
            mSongStream->SetFX(i, false);
        }
    }
    RELEASE(mSongStreams[0]);
    RELEASE(mSongStreams[1]);
    mSongStream = nullptr;
    RELEASE(mAudioLoader);
    if (mAudioData) {
        MemFree(mAudioData);
        mAudioData = nullptr;
        mAudioDataSize = 0;
    }
    mCurrSongInfo = nullptr;
    DeleteFaders();
    mQueuedCrossfade.state = CFS_UNSET;
    mActiveCrossfade.state = CFS_UNSET;
}

void HamAudio::Load(SongInfo *song_info, bool stream) {
    Clear();
    mCurrSongInfo = song_info;
    String str(song_info->GetBaseFileName());
    if (stream) {
        Stream *stream = TheSynth->NewStream(str.c_str(), 0, 0, false);
        mSongStream = stream;
        mSongStreams[0] = stream;
        FinishLoad();
    } else {
        String moggStr(MakeString("%s.mogg", str.c_str()));
        mAudioLoader = new FileLoader(
            moggStr.c_str(), moggStr.c_str(), kLoadFront, 0, false, true, 0, "main"
        );
    }
}

void HamAudio::Play() {
    MILO_ASSERT(mSongStream, 0x11B);
    mSongStream->Play();
    if (!mInitSend) {
        if (TheSynth->CheckCommonBank(false)) {
            FxSend *send = TheSynth->Find<FxSend>("song.send", false);
            if (send) {
                for (int i = 0; i < 2; i++) {
                    if (mSongStreams[i]) {
                        for (int j = 0; j < mSongStreams[i]->GetNumChannels(); j++) {
                            mSongStreams[i]->SetFXSend(j, send);
                        }
                    }
                }
                mInitSend = true;
            }
        }
    }
}

void HamAudio::PrintFaders() {
    MILO_LOG("MasterFader %.2f\n", mMasterFader->DuckedValue());
    MILO_LOG("CrossFaders[0] %.2f\n", mCrossFaders[0]->DuckedValue());
    MILO_LOG("CrossFaders[1] %.2f\n", mCrossFaders[1]->DuckedValue());
}

// intentionally unimplemented
void HamAudio::SetBackgroundVolume(float) {}
void HamAudio::SetForegroundVolume(float) {}
void HamAudio::SetStereo(bool) {}

bool HamAudio::GetCurrLoopMarkers(float &f1, float &f2) const {
    Marker m1(String(), 0, 0);
    Marker m2(String(), 0, 0);
    Stream *s = mSongStream;
    if (!s || !s->CurrentJumpPoints(m2, m1)) {
        return false;
    }
    f1 = m1.posMS;
    f2 = m2.posMS;
    return true;
}

bool HamAudio::GetCurrLoopBeats(int &startBeats, int &endBeats) const {
    float f1, f2;
    if (!GetCurrLoopMarkers(f1, f2)) {
        return false;
    } else {
        startBeats = SecondsToBeat(f1 / 1000.0f) + 0.5f;
        endBeats = SecondsToBeat(f2 / 1000.0f) + 0.5f;
        return true;
    }
}

void HamAudio::SetLoop(float startBeat, float endBeat) {
    SetLoop(BeatToMs(startBeat), BeatToMs(endBeat), GetSongStream());
}

void HamAudio::SetCrossfadeJump(float fromMs, float toMs, float fadeMs) {
    MILO_ASSERT_FMT(
        mSongStreams[0] && mSongStreams[1], "Crossfade requires 2 song streams"
    );
    if (mQueuedCrossfade.state != CFS_UNSET) {
        MILO_NOTIFY("Stomping on current queued crossfade");
    }
    Crossfade &fade = mQueuedCrossfade;
    mQueuedCrossfade.fadeMs = fadeMs;
    mQueuedCrossfade.toMs = toMs;
    mQueuedCrossfade.fromMs = fromMs;
    mQueuedCrossfade.state = CFS_READY;
    bool skip = false;
    if (fade.fromMs - fade.fadeMs / 2 <= 0) {
        MILO_NOTIFY(
            "Crossfade begins before start of song. Setting up hard jump instead of crossfade."
        );
        skip = true;
    }
    if (mActiveCrossfade.state > CFS_READY
        && fade.fromMs - fade.fadeMs / 2
            <= mActiveCrossfade.fadeMs / 2 + mActiveCrossfade.toMs) {
        MILO_NOTIFY(
            "Crossfade begins before existing crossfade ends. Setting up hard jump instead of crossfade."
        );
        skip = true;
    }
    if (skip) {
        mQueuedCrossfade.state = CFS_UNSET;
    }
    SetLoop(toMs, fromMs, mSongStreams[0]);
}

void HamAudio::SetLoop(float startMs, float endMs, Stream *stream) {
    Marker m1(String(), 0, 0);
    Marker m2(String(), 0, 0);
    if (stream->CurrentJumpPoints(m2, m1) && m1.posMS == startMs && m2.posMS == endMs) {
        return;
    } else {
        stream->ClearJump();
        stream->ClearMarkerList();
        String start = "start";
        String end = "end";
        m1.name = start;
        m1.posMS = startMs;
        m2.name = end;
        m2.posMS = endMs;
        stream->AddMarker(m1);
        stream->AddMarker(m2);
        stream->SetJump(end, start);
    }
}

void HamAudio::FinishLoad() {
    if (mAudioLoader) {
        mAudioData = mAudioLoader->GetBuffer(&mAudioDataSize);
        RELEASE(mAudioLoader);
        mSongStreams[0] =
            TheSynth->NewBufStream(mAudioData, mAudioDataSize, "mogg", 0.25f, true);
        mSongStreams[1] =
            TheSynth->NewBufStream(mAudioData, mAudioDataSize, "mogg", 0.25f, true);
        mSongStream = mSongStreams[0];
    }

    for (int i = 0; i < 2; i++) {
        if (mSongStreams[i]) {
            mSongStreams[i]->Faders().Add(mMasterFader);
            mSongStreams[i]->Faders().Add(mCrossFaders[i]);
            mCrossFaders[i]->SetVolume(0);
            const auto &vols = mCurrSongInfo->GetVols();
            const auto &pans = mCurrSongInfo->GetPans();
            int numChannels = vols.size();
            MILO_ASSERT(pans.size() == numChannels, 0x9D);
            for (int c = 0; c < numChannels; c++) {
                Fader *curFader;
                if (c >= mChannelFaders.size()) {
                    curFader = Hmx::Object::New<Fader>();
                    curFader->SetVolume(vols[c]);
                    mChannelFaders.push_back(curFader);
                } else {
                    curFader = mChannelFaders[c];
                }
                mSongStreams[i]->ChannelFaders(c).Add(curFader);
                mSongStreams[i]->SetPan(c, pans[c]);
            }
            const auto &trackChannels = mCurrSongInfo->GetTracks();
            for (int tc = 0; tc < trackChannels.size(); tc++) {
                SongInfoAudioType audioType = trackChannels[tc].mAudioType;
                Symbol audioSym = SongInfoAudioTypeToSym(audioType);
                Fader *trackFader;
                if (mTracks.find(audioSym) == mTracks.end()) {
                    trackFader = Hmx::Object::New<Fader>();
                    mTracks[audioSym] = trackFader;
                } else {
                    trackFader = mTracks[audioSym];
                }
                auto &channels = trackChannels[tc].mChannels;
                for (int c = 0; c < channels.size(); c++) {
                    mSongStreams[i]->ChannelFaders(channels[c]).Add(trackFader);
                }
                if (TheSynth->CheckCommonBank(false)) {
                    Fader *vocalFader = TheSynth->Find<Fader>("vocals_level.fade", false);
                    if (vocalFader && audioType == kAudioTypeVocals) {
                        for (int c = 0; c < channels.size(); c++) {
                            mSongStreams[i]->ChannelFaders(channels[c]).Add(vocalFader);
                        }
                    }
                    Fader *multiFader = TheSynth->Find<Fader>("multi_level.fade", false);
                    if (multiFader && audioType == kAudioTypeMulti) {
                        for (int c = 0; c < channels.size(); c++) {
                            mSongStreams[i]->ChannelFaders(channels[c]).Add(multiFader);
                        }
                    }
                    FxSend *songSend = TheSynth->Find<FxSend>("song.send", false);
                    if (songSend) {
                        for (int c = 0; c < numChannels; c++) {
                            mSongStreams[i]->SetFXSend(c, songSend);
                        }
                        mInitSend = true;
                    }
                }
            }
        }
    }
    if (mSongStreams[1]) {
        if (mSongStreams[1]->IsReady()) {
            mSongStreams[1]->Resync(10000);
        } else {
            MILO_NOTIFY(
                "HamAudio::FinishLoad() - almost tried to resync stream before it was ready"
            );
        }
    }
}

void HamAudio::PollCrossfade() {
    float time = mSongStream->GetInSongTime();
    if (mQueuedCrossfade.state == CFS_READY && mActiveCrossfade.state <= CFS_READY) {
        MILO_ASSERT_FMT(mSongStreams[1], "Crossfade requires 2 song streams");
        const Crossfade &curXFade = mQueuedCrossfade;
        float f13 = curXFade.toMs
            - (mQueuedCrossfade.fromMs - -(curXFade.fadeMs / 2 - curXFade.fromMs));
        float f8 = mSongStreams[1]->GetTime();
        if (f8 != f13) {
            if (mSongStreams[1]->IsReady()) {
                mSongStreams[1]->Resync(f13);
                SetLoop(curXFade.fromMs, mQueuedCrossfade.toMs, mSongStreams[1]);
            } else {
                MILO_NOTIFY(
                    "HamAudio::PollCrossFade() - almost tried to resync stream before it was ready"
                );
            }
        }
        bool b6 = time > (-(curXFade.fadeMs / 2 - curXFade.fromMs) - (1.0f / 120.0f));
        bool b7 = curXFade.fromMs < curXFade.toMs;
        if (b7) {
            b6 = b6 & (time < mQueuedCrossfade.toMs);
        }
        if (b6) {
            mActiveCrossfade = mQueuedCrossfade;
        }
    }
    switch (mActiveCrossfade.state) {
    case CFS_UNSET:
        break;
    case CFS_READY:
        mSongStreams[1]->Play();
        mActiveCrossfade.state = CFS_FADE1STHALF;
        break;
    case CFS_FADE1STHALF: {
        const auto &xfade = mActiveCrossfade;
        bool b6 = time >= xfade.toMs;
        bool b7 = mActiveCrossfade.fromMs < mActiveCrossfade.toMs;
        if (!b7) {
            b6 = b6
                & (time
                   < (-(mActiveCrossfade.fadeMs / 2 - mActiveCrossfade.fromMs)
                      - (1.0f / 120.0f)));
        }
        if (b6) {
            mActiveCrossfade.state = CFS_FADE2NDHALF;
        }
        break;
    }
    case CFS_FADE2NDHALF: {
        bool b6 = time > (mActiveCrossfade.toMs + (mActiveCrossfade.fadeMs / 2));
        bool b7 = mActiveCrossfade.fromMs < mActiveCrossfade.toMs;
        if (!b7) {
            b6 = b6
                & (time
                   < ((mActiveCrossfade.fromMs - (mActiveCrossfade.fadeMs / 2))
                      - (1.0f / 120.0f)));
        }
        if (b6) {
            mCrossFaders[0]->SetVolume(0);
            mSongStreams[1]->Stop();
            mSongStreams[1]->ClearJump();
            mActiveCrossfade.state = CFS_UNSET;
        }
        break;
    }
    default:
        MILO_ASSERT(0, 0x18E);
        break;
    }

    if (mActiveCrossfade.state > CFS_READY) {
        float vol;
        if (mActiveCrossfade.state == CFS_FADE1STHALF) {
            float f13 = -(mActiveCrossfade.fadeMs / 2 - mActiveCrossfade.fromMs);
            float f12;
            if (mActiveCrossfade.fromMs != f13) {
                f12 = (time - f13) / (mActiveCrossfade.fromMs - f13);
            } else {
                f12 = 1;
            }
            ClampEq(f12, 0.0f, 1.0f);
            vol = f12 / -2;
            vol += 1;
        } else {
            float f10 = mActiveCrossfade.fadeMs / 2 + mActiveCrossfade.toMs;
            float f13;
            if (f10 != mActiveCrossfade.toMs) {
                f13 = (time - mActiveCrossfade.toMs) / (f10 - mActiveCrossfade.toMs);
            } else {
                f13 = 1;
            }
            ClampEq(f13, 0.0f, 1.0f);
            vol = f13 / 2;
            vol += 0.5f;
        }
        mCrossFaders[0]->SetVolume(log10f(vol) * 10);
        mCrossFaders[1]->SetVolume(log10f(1 - vol) * 10);
    }
}

DataNode HamAudio::OnSetCrossfadeJump(DataArray *a) {
    float a2 = a->Float(2);
    float f6 = BeatToMs(a2);
    float f7 = BeatToMs(a->Float(3));
    float f8;
    if (a->Size() > 4) {
        f8 = a->Float(4);
    } else {
        f8 = SystemConfig("synth", "crossfade_beats")->Float(1);
    }
    f8 = BeatToMs(f8 + a2) - f6;
    SetCrossfadeJump(f6, f7, f8);
    return 0;
}

DataNode HamAudio::OnGetCurrentLoopBeats(DataArray *a) {
    int i40, i3c;
    if (!GetCurrLoopBeats(i40, i3c)) {
        return 0;
    } else {
        *a->Var(2) = i40;
        *a->Var(3) = i3c;
        return 1;
    }
}
