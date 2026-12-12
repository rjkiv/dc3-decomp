#pragma once
#include "beatmatch/HxAudio.h"
#include "obj/Data.h"
#include "obj/Object.h"
#include "synth/Faders.h"
#include "utl/Loader.h"
#include "utl/SongInfoCopy.h"
#include "utl/Symbol.h"

enum CrossfadeState {
    CFS_UNSET = 0x0000,
    CFS_READY = 0x0001,
    CFS_FADE1STHALF = 0x0002,
    CFS_FADE2NDHALF = 0x0003,
};

class HamAudio : public Hmx::Object, public HxAudio {
public:
    struct Crossfade {
        Crossfade() : state(CFS_UNSET) {}
        float fromMs; // 0x0
        float toMs; // 0x4
        float fadeMs; // 0x8
        CrossfadeState state; // 0xc
    };

    HamAudio();
    // Hmx::Object
    virtual ~HamAudio();
    virtual DataNode Handle(DataArray *, bool);
    virtual bool SyncProperty(DataNode &, DataArray *, int, PropOp);
    // HxAudio
    virtual bool IsReady();
    virtual bool Paused() const;
    virtual void SetPaused(bool);
    virtual void Poll();
    virtual float GetTime() const;
    virtual Stream *GetSongStream() { return mSongStream; }
    virtual void SetMasterVolume(float);

    void Load(SongInfo *song_info, bool stream);
    void FinishLoad();
    Stream *GetSongStream() const { return mSongStream; }
    bool Fail();
    bool IsFinished() const;
    // public: bool IsPlaying();
    void Play();
    void Jump(float ms);
    void SetCrossfadeJump(float fromMs, float toMs, float fadeMs);
    DataNode OnSetCrossfadeJump(DataArray *a);
    void SetMuteMaster(bool mute);
    void ToggleMuteMaster();
    void SetForegroundVolume(float volume);
    void SetBackgroundVolume(float volume);
    void SetStereo(bool on);
    // public: float GetMasterVolume() const;
    // public: float GetForegroundVolume() const;
    // public: float GetBackgroundVolume() const;
    void SetLoop(float startBeat, float endBeat);
    void ClearLoop();
    bool GetCurrLoopBeats(int &startBeats, int &endBeats) const;
    bool GetCurrLoopMarkers(float &startMs, float &endMs) const;
    DataNode OnGetCurrentLoopBeats(DataArray *a);

private:
    void SetLoop(float startMs, float endMs, Stream *stream);
    void Clear();
    // private: void AddPlayTrack();
    void UpdateMasterFader();
    void PrintFaders();
    void DeleteFaders();
    void PollCrossfade();

    FileLoader *mAudioLoader; // 0x30
    void *mAudioData; // 0x34
    int mAudioDataSize; // 0x38
    SongInfo *mCurrSongInfo; // 0x3c
    Stream *mSongStream; // 0x40
    Stream *mSongStreams[2]; // 0x44
    bool mStreamEnabled; // 0x4c
    Fader *mMasterFader; // 0x50
    float mMasterVolume; // 0x54
    bool mMuteMaster; // 0x58
    bool mInitSend; // 0x59
    /** See HamAudio::SetCrossfadeJump for usage details */
    Crossfade mQueuedCrossfade; // 0x5c
    /** See HamAudio::SetCrossfadeJump for usage details */
    Crossfade mActiveCrossfade; // 0x6c
    Fader *mCrossFaders[2]; // 0x7c
    std::vector<Fader *> mChannelFaders; // 0x84
    std::map<Symbol, Fader *> mTracks; // 0x90
};
