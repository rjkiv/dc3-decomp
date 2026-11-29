#include "gesture/LiveCameraInput.h"
#include "DrawUtl.h"
#include "gesture/CameraInput.h"
#include "gesture/Skeleton.h"
#include "gesture/SkeletonUpdate.h"
#include "gesture/SpeechMgr.h"
#include "macros.h"
#include "math/Mtx.h"
#include "math/Utl.h"
#include "obj/Data.h"
#include "obj/DataFunc.h"
#include "obj/Object.h"
#include "os/Debug.h"
#include "os/File.h"
#include "os/Memory.h"
#include "os/System.h"
#include "rnddx9/Rnd.h"
#include "rnddx9/Tex.h"
#include "rndobj/Bitmap.h"
#include "rndobj/Mat.h"
#include "rndobj/Tex.h"
#include "utl/FilePath.h"
#include "utl/FileStream.h"
#include "utl/Loader.h"
#include "utl/MemMgr.h"
#include "utl/MemTrack.h"
#include "utl/Std.h"
#include "utl/Symbol.h"
#include "xdk/d3d9i/d3d9.h"
#include "xdk/d3d9i/d3d9types.h"
#include "xdk/nui/nuiapi.h"
#include "xdk/nui/nuiaudio.h"
#include "xdk/nui/nuidetroit.h"
#include "xdk/nui/nuiskeleton.h"
#include "xdk/win_types.h"
#include "xdk/xapilibi/handleapi.h"
#include "xdk/xapilibi/winerror.h"
#include "xdk/xapilibi/xbox.h"
#include <cstring>

LiveCameraInput *LiveCameraInput::sInstance;
bool g_startMetering;
int g_ColorPollCnt;
int g_ColorNoFrameDataCnt;
int side;
int g_colorBufferUpdate1;
int g_colorBufferUpdate2;
int g_colorBufferUpdate3;
int g_colorBufferUpdate4;

namespace {
    bool gDebugDepth;
    const int mWidth = 320;
    const int mHeight = 240;
    const int mBpp = 16;

    unsigned short YUVtoRGB(int, int, int);

    bool GetExposureRegion(struct _NUI_CAMERA_AE_ROI &cam) {
        static Symbol kinect("kinect");
        static Symbol camera("camera");
        static Symbol ae_region("ae_region");

        DataArray *arr = SystemConfig(kinect, camera)->FindArray(ae_region, false);
        if (arr) {
            cam.Left = arr->Float(1);
            cam.Top = arr->Float(2);
            cam.Width = arr->Float(3);
            cam.Height = arr->Float(4);
        }
        return arr != nullptr;
    }

    long GetColorCameraProperty(_NUI_CAMERA_PROPERTY p) {
        LONG ret;
        HRESULT hr = NuiCameraGetProperty(NUI_CAMERA_TYPE_COLOR, p, &ret);
        if (!SUCCEEDED(hr)) {
            MILO_LOG("NuiCameraGetProperty failed.  Property 0x%x, error (0x%x)\n", p, hr);
        }

        return ret;
    }

    void SetColorCameraProperty(NUI_CAMERA_PROPERTY p, long l) {
        HRESULT hr = NuiCameraSetProperty(NUI_CAMERA_TYPE_COLOR, p, l);
        if (!SUCCEEDED(hr)) {
            MILO_LOG("NuiCameraSetProperty failed.  Property 0x%x, error (0x%x)\n", p, hr);
        }
    }

    void LoadDebugDepthBuffer(class RndTex *&tex) {
        tex = nullptr;
        FileLoader loader(
            FilePath("../../system/run/gesture/dev_depth.data"),
            "../../system/run/gesture/dev_depth.data",
            kLoadFront,
            0,
            false,
            true,
            nullptr,
            nullptr
        );
        TheLoadMgr.PollUntilLoaded(&loader, nullptr);
        int sz;
        char *buf = loader.GetBuffer(&sz);
        if (sz) {
            MILO_ASSERT(sz == mWidth * mHeight * mBpp / 8, 0x5a);
            DxTex *dtex = Hmx::Object::New<DxTex>();
            D3DTexture *d3Tex = new D3DTexture;
            DWORD header = XGSetTextureHeader(
                mWidth, mHeight, 1, 4, D3DFMT_LIN_D16, 0, 0, -1, 0, d3Tex, 0, 0
            );
            header = header + 0xfffU & 0xfffff000;
            void *ptr = PhysicalAllocTracked(header, 4, __FILE__, 0x66, "Tex(phys)");
            MILO_ASSERT(ptr, 0x67);
            XGOffsetResourceAddress(d3Tex, ptr);
            dtex->SetDeviceTex(d3Tex);
            void *texels;
            dtex->TexelsLock(texels);
            memcpy(texels, buf, sz);
            dtex->TexelsUnlock();
            tex = dtex;
        }
        MemFree(buf);
    }
}

void CameraDump(const char *c) {
    LiveCameraInput *input = LiveCameraInput::sInstance;
    if (!input->DepthBufferPolled()) {
        input->PollNewStream(LiveCameraInput::kBufferDepth);
    }
    RndTex *tex = input->GetStreamTex(LiveCameraInput::kBufferDepth);
    int size = tex->Width() * tex->Height() * tex->Bpp() / 8;
    void *buf = MemAlloc(size, "unknown", 0, "unknown");
    {
        void *texels = nullptr;
        tex->TexelsLock(texels);
        memcpy(buf, texels, size);
        tex->TexelsUnlock();
    }
    FileStream stream(c, FileStream::kWrite, true);
    if (stream.Fail()) {
        MILO_NOTIFY("Screenshot failed; could not open destination file (%s).", c);
    } else {
        stream.Write(buf, size);
    }
}

void CameraDumpUnique(const char *c) {
    String filename = UniqueFilename(c, "bmp");
    CameraDump(filename.c_str());
}

DataNode OnCameraDumpUnique(DataArray *a) {
    CameraDumpUnique("camera");
    return 0;
}

DataNode OnCameraDebugDepth(DataArray *a) {
    gDebugDepth = !gDebugDepth;
    return 0;
}

float gTempPortraitOffset = 0.125f;

void CamTexClip::StoreTextureClip(
    RndTex *pTex, float xoff, float yoff, float width, float height
) {
    float f4 = gTempPortraitOffset / 3 + yoff;
    mTex = pTex;
    mTexGen = Transform::GetIdentity();
    Scale(mTexGen.m.x, 0.20625f, mTexGen.m.x);

    mTexGen.v.x = Clamp(0.10312499850988388f, 0.8968750238418579f, xoff);
    mTexGen.v.y = Clamp(0.1666666716337204f, 0.8333333134651184f, f4);

    Scale(mTexGen.m.y, 1.0f / 3.0f, mTexGen.m.y);
    Scale(mTexGen.m.z, 1.0f, mTexGen.m.z);
}

#pragma region TextureStore

void LiveCameraInput::TextureStore::StoreTexture(RndTex *tex) {
    if (mTex) {
        RELEASE(mTex);
    }
    if (tex) {
        mTex = Hmx::Object::New<RndTex>();
        RndBitmap bitmap;
        tex->LockBitmap(bitmap, RndTex::kReadPixels);
        mTex->SetBitmap(bitmap, nullptr, true, RndTex::kRenderedNoZ);
        tex->UnlockBitmap();
    } else {
        mTex = nullptr;
    }
}

void LiveCameraInput::TextureStore::StoreColorBuffer(LiveCameraInput *cam) {
    if (mTex) {
        if (mTex->Width() == 640 && mTex->Height() == 480)
            goto update;
        RELEASE(mTex);
    }
    mTex = Hmx::Object::New<RndTex>();
    mTex->SetBitmap(640, 480, 16, RndTex::kScratch, false, nullptr);
    MILO_ASSERT(mTex, 0x53A);
    MILO_ASSERT(mTex->Bpp() == 16, 0x53B);
    MILO_ASSERT(mTex->GetType() == RndTex::kScratch, 0x53C);
update:
    UpdateFromColorBuffer(cam);
}

void LiveCameraInput::TextureStore::StoreColorBufferClip(
    LiveCameraInput *cam, float left, float top, float width, float height
) {
    if (mTex) {
        if (mTex->Width() == width && mTex->Height() == height)
            goto update;
        RELEASE(mTex);
    }
    unsigned int w = (1 - (int)(width * -640.0f)) & 0xfffe;
    unsigned int h = (1 - (int)(height * -480.0f)) & 0xfffe;
    if (640 < (int)w) {
        w = 640;
    }
    if (480 < (int)h) {
        h = 480;
    }
    mTex = Hmx::Object::New<RndTex>();
    mTex->SetBitmap(w, h, 16, RndTex::kScratch, false, nullptr);
    MILO_ASSERT(mTex, 0x595);
    MILO_ASSERT(mTex->Bpp() == 16, 0x596);
    MILO_ASSERT(mTex->GetType() == RndTex::kScratch, 0x597);
update:
    UpdateFromColorBufferClip(cam, left, top);
}

void LiveCameraInput::TextureStore::StoreDepthBuffer(LiveCameraInput *cam) {
    if (mTex) {
        if (mTex->Width() == 640 && mTex->Height() == 480)
            goto update;
        RELEASE(mTex);
    }
    mTex = Hmx::Object::New<RndTex>();
    mTex->SetBitmap(640, 480, 16, RndTex::kScratch, false, nullptr);
    MILO_ASSERT(mTex, 0x602);
    MILO_ASSERT(mTex->Bpp() == 16, 0x603);
    MILO_ASSERT(mTex->GetType() == RndTex::kScratch, 0x604);
update:
    UpdateFromDepthBuffer(cam);
}

void LiveCameraInput::TextureStore::StoreDepthBufferClip(
    LiveCameraInput *cam, float left, float top, float width, float height
) {
    if (mTex) {
        if (mTex->Width() == width && mTex->Height() == height)
            goto update;
        RELEASE(mTex);
    }
    unsigned int w = (1 - (int)(width * -640.0f)) & 0xfffe;
    unsigned int h = (1 - (int)(height * -480.0f)) & 0xfffe;
    if (640 < (int)w) {
        w = 640;
    }
    if (480 < (int)h) {
        h = 480;
    }
    mTex = Hmx::Object::New<RndTex>();
    mTex->SetBitmap(w, h, 16, RndTex::kScratch, false, nullptr);
    MILO_ASSERT(mTex, 0x660);
    MILO_ASSERT(mTex->Bpp() == 16, 0x661);
    MILO_ASSERT(mTex->GetType() == RndTex::kScratch, 0x662);
update:
    UpdateFromDepthBufferClip(cam, left, top);
}

void LiveCameraInput::TextureStore::UpdateFromColorBuffer(LiveCameraInput *pCam) {
    void *output = nullptr;
    mTex->TexelsLock(output);
    unsigned short *pOutput = (unsigned short *)output;
    g_colorBufferUpdate1++;
    D3DLineTexture *pTexture = (D3DLineTexture *)pCam->StreamBufferData(kBufferColor);
    if (pTexture) {
        LockedRect texels;
        pCam->LockStream(pTexture, texels);
        g_colorBufferUpdate2++;
        unsigned int *pPitch = (unsigned int *)texels.mBits - 1;
        unsigned int u7 = (mTex->TexelsPitch() / 2) - 640;
        unsigned int u6 = ((unsigned int)texels.mPitch / 4) - 320;
        for (int i = 0; i < 480; i++) {
            for (int j = 0; j < 320; j++) {
                unsigned int curPitch = *++pPitch;
                int u = ((curPitch >> 24) & 0xFF) - 128;
                int v = ((curPitch >> 8) & 0xFF) - 128;
                *pOutput++ = YUVtoRGB((curPitch >> 16) & 0xFF, u, v);
                *pOutput++ = YUVtoRGB(curPitch & 0xFF, u, v);
            }
            pOutput += u7;
            pPitch += u6;
        }
        pTexture->UnlockRect(0);
    }
}

#pragma endregion
#pragma region LiveCameraInput

LiveCameraInput::LiveCameraInput()
    : mCameraConnected(true), mColorBufferPolled(0), mDepthBufferPolled(0),
      mNewColorBuffer(0), mNewDepthBuffer(0) {
    mSpeechMgr = nullptr;
    mColorStreamTexture = 0;
    mDepthStreamTexture = 0;
    mDepthDebugTexture = 0;
    mNumSnapshots = 0;
    mSnapshotBatches.clear();
    mNumSnapshots = 0;
    SkeletonUpdate::Init();
    DataArray *kinectArr = SystemConfig()->FindArray("kinect", false);
    bool b17 = false;
    DataArray *speechArr;
    if (kinectArr) {
        speechArr = kinectArr->FindArray("speech");
        b17 = speechArr->FindArray("enabled")->Int(1);
    }
    for (int i = 0; i < kBufferNum; i++) {
        StreamData &cur = mStreams[i];
        cur.mStreamHandle = nullptr;
        for (int j = 0; j < 2; j++) {
            cur.mImageFrames[j] = nullptr;
        }
        cur.mCurrentPing = 0;
        cur.mCurrentPong = 1;
        cur.mMat = nullptr;
    }
    int initFlags = 0x4049;
    if (!UsingCD()) {
        initFlags = 0x40004049;
    }
    BeginMemTrackObjectName("NuiInitialize");
    HRESULT initRes = NuiInitialize(initFlags, -1);
    EndMemTrackObjectName();
    if (initRes == E_NUI_DATABASE_NOT_FOUND) {
        MILO_NOTIFY(
            "Could not find NUI database.  Do you have Map DVD Drive enabled in Visual Studio?"
        );
    }
    MILO_ASSERT_FMT(SUCCEEDED(initRes), "NuiInitialize failed (0x%x)", initRes);
    if (b17) {
        mSpeechMgr = new SpeechMgr(speechArr);
    }
    m_bNuiAudioInitialized = 0;
    if (SUCCEEDED(NuiAudioCreate(5, NuiAudioErrorCallback, 1, m_hNuiAudio, nullptr))) {
        NuiAudioRegisterCallbacks(m_hNuiAudio, 1, NuiAudioDataCallback);
        m_bNuiAudioInitialized = 1;
    }
    bool i6 = kinectArr->FindArray("title_tracked_skeletons")->Int(1);
    HANDLE new_skeleton_event = SkeletonUpdate::NewSkeletonEvent();
    MILO_ASSERT(new_skeleton_event, 0x14D);
    MILO_ASSERT_FMT(
        SUCCEEDED(NuiSkeletonTrackingEnable(new_skeleton_event, i6 ? 2 : 0)),
        "NuiSkeletonTrackingEnable failed"
    );
    BeginMemTrackObjectName("NuiImageStreamOpen:color");
    MILO_ASSERT_FMT(
        SUCCEEDED(NuiImageStreamOpen(
            NUI_IMAGE_TYPE_COLOR_YUV,
            NUI_IMAGE_RESOLUTION_640x480,
            0,
            2,
            nullptr,
            &mStreams[kBufferColor].mStreamHandle
        )),
        "NuiImageStreamOpen color failed"
    );
    EndMemTrackObjectName();
    mStreams[kBufferColor].mMat = CreateCameraBufferMat(640, 480, RndTex::kScratch);
    BeginMemTrackObjectName("NuiImageStreamOpen:depth");
    MILO_ASSERT_FMT(
        SUCCEEDED(NuiImageStreamOpen(
            NUI_IMAGE_TYPE_DEPTH_AND_PLAYER_INDEX_IN_COLOR_SPACE,
            NUI_IMAGE_RESOLUTION_320x240,
            0,
            2,
            0,
            &mStreams[kBufferDepth].mStreamHandle
        )),
        "NuiImageStreamOpen depth failed"
    );
    EndMemTrackObjectName();
    mStreams[kBufferDepth].mMat = CreateCameraBufferMat(320, 240, RndTex::kScratch);
    mStreams[kBufferPlayer].mMat = CreateCameraBufferMat(320, 240, RndTex::kScratch);
    mStreams[kBufferPlayerColor].mMat = CreateCameraBufferMat(640, 480, RndTex::kScratch);
    RELEASE(mColorStreamTexture);
    mColorStreamTexture = Hmx::Object::New<DxTex>();
    RELEASE(mDepthStreamTexture);
    mDepthStreamTexture = Hmx::Object::New<DxTex>();
    DataArray *maxArr = kinectArr->FindArray("camera")->FindArray("max_snapshots", false);
    if (maxArr) {
        mMaxSnapshots = maxArr->Int(1);
    } else {
        MILO_NOTIFY("Could not find max_snapshots in SystemConfig");
        mMaxSnapshots = 1;
    }
    mSnapshotBatches.reserve(6);
    SetColorCameraProperty(NUI_CAMERA_PROPERTY_AE_AWB_MODE, 1);
}

LiveCameraInput::~LiveCameraInput() {
    SkeletonUpdate::Terminate();
    for (int i = 0; i < 4; i++) {
        RndMat *curMat = mStreams[i].mMat;
        RndTex *diffuseTex = curMat ? curMat->DiffuseTex() : nullptr;
        delete diffuseTex;
        delete curMat;
        if (mStreams[i].mStreamHandle) {
            CloseHandle(mStreams[i].mStreamHandle);
        }
    }
    ClearSnapshots();
    if (m_bNuiAudioInitialized) {
        NuiAudioUnregisterCallbacks(m_hNuiAudio, NuiAudioDataCallback);
        NuiAudioRelease(m_hNuiAudio);
    }
    delete mSpeechMgr;
    NuiShutdown();
}

void LiveCameraInput::PollTracking() {
    mColorBufferPolled = false;
    mDepthBufferPolled = false;
    mNewColorBuffer = false;
    mNewDepthBuffer = false;
    PollNewStream(kBufferColor);
    CameraInput::PollTracking();
}

DataNode OnCameraDumpUnique(DataArray *);
DataNode OnCameraDebugDepth(DataArray *);

void LiveCameraInput::PreInit() {
    if (!sInstance) {
        sInstance = new LiveCameraInput();
        SkeletonUpdate::CreateInstance();
        TheDebug.AddExitCallback(LiveCameraInput::Terminate);
        DataRegisterFunc("camera_dump", OnCameraDumpUnique);
        DataRegisterFunc("camera_debug_depth", OnCameraDebugDepth);
        LoadDebugDepthBuffer(sInstance->mDepthDebugTexture);
    }
}

void LiveCameraInput::Init() {
    PreInit();
    if (sInstance) {
        DataArray *cfg = SystemConfig()->FindArray("kinect", false);
        DataArray *a;
        if (cfg) {
            DataArray *speechArr = cfg->FindArray("speech");
            cfg = speechArr;
            a = cfg;
            speechArr->FindInt("enabled");
        }
        if (sInstance->mSpeechMgr) {
            sInstance->mSpeechMgr->InitGrammars(a);
        }
    }
}

void LiveCameraInput::Terminate() {
    if (!sInstance) {
        MILO_ASSERT(sInstance, 0xE2);
    }
    RELEASE(sInstance);
}

RndMat *LiveCameraInput::GetSnapshot(int idx) const {
    if ((idx < 0 || idx >= mNumSnapshots) && mNumSnapshots > 0) {
        MILO_LOG("Snapshot index %d out of bounds [0-%d].", idx, mNumSnapshots);
    } else if (idx < mSnapshots.size()) {
        return mSnapshots[idx];
    }
    return nullptr;
}

int LiveCameraInput::GetSnapshotBatchStartingIndex(int idx) const {
    return idx >= mSnapshotBatches.size() ? mNumSnapshots : mSnapshotBatches[idx];
}

RndTex *LiveCameraInput::GetStoredTexture(int idx) const {
    if (idx >= 0 && idx < mTextureStore.size()) {
        return mTextureStore[idx].mTex;
    } else {
        // lol did they forget the other %d
        MILO_LOG(
            "LiveCameraInput::GetStoredTexture: index %d out of bounds [max=%d]\n",
            mTextureStore.size() - 1
        );
        return nullptr;
    }
}

void LiveCameraInput::InitSnapshots(int numSnapshots) {
    ClearSnapshots();
    if (numSnapshots > 0) {
        MILO_ASSERT(numSnapshots <= mMaxSnapshots, 0x193);
        if (mSnapshots.size() != numSnapshots) {
            mSnapshots.resize(numSnapshots);
            for (int i = 0; i < numSnapshots; i++) {
                mSnapshots[i] = CreateCameraBufferMat(640, 480, RndTex::kRendered);
            }
        }
    }
}

void LiveCameraInput::InitTextureStore(int max) {
    mMaxStoredTextures = max;
    ClearTextureStore();
}

void LiveCameraInput::ClearTextureStore() {
    for (int i = 0; i < mTextureStore.size(); i++) {
        TextureStore &cur = mTextureStore[i];
        if (cur.mTex) {
            RELEASE(cur.mTex);
        }
        cur.mTex = nullptr;
    }

    mTextureStore.clear();
    mTextureStore.resize(mMaxStoredTextures);
    mNumStoredTextures = 0;
}

void LiveCameraInput::StartSnapshotBatch() { mSnapshotBatches.push_back(mNumSnapshots); }

void LiveCameraInput::StoreTextureClipAt(
    float f1, float f2, float f3, float f4, int idx1, int idx2
) {
    if (idx1 >= 0 && idx1 < mTextureStore.size()) {
        mTextureClips[idx2].StoreTextureClip(mTextureStore[idx1].mTex, f1, f2, f3, f4);
    } else {
        MILO_LOG(
            "LiveCameraInput::StoreColorBufferClip: index %d out of bounds [max=%d]\n",
            idx1,
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::ResetSnapshots() {
    mNumSnapshots = 0;
    mSnapshotBatches.clear();
}

void LiveCameraInput::SetNewFrame(const SkeletonFrame *frame) {
    mNewFrame = frame;
    mCachedFrame = *frame;
}

int LiveCameraInput::NumSnapshots() const { return mNumSnapshots; }
int LiveCameraInput::NumStoredTextures() const { return mNumStoredTextures; }

void LiveCameraInput::PollNewStream(BufferType buf) {
    MILO_ASSERT(kBufferColor == buf || kBufferDepth == buf, 0x227);
    MILO_ASSERT_RANGE(buf, 0, DIM(mStreams), 0x22C);
    StreamData &curBuf = mStreams[buf];
    if (curBuf.mStreamHandle) {
        HRESULT hr = NuiImageStreamGetNextFrame(
            curBuf.mStreamHandle, 0, &curBuf.mImageFrames[curBuf.mCurrentPing]
        );
        if (buf == kBufferColor) {
            g_ColorPollCnt++;
            mColorBufferPolled = true;
        } else {
            mDepthBufferPolled = true;
        }
        if (SUCCEEDED(hr)) {
            if (buf == kBufferColor) {
                mNewColorBuffer = true;
            } else {
                mNewDepthBuffer = true;
            }
            mCameraConnected = true;
            mColorStreamTexture->SetDeviceTex(nullptr);
            mDepthStreamTexture->SetDeviceTex(nullptr);
            if (curBuf.mImageFrames[curBuf.mCurrentPong]) {
                HRESULT hr = NuiImageStreamReleaseFrame(
                    curBuf.mStreamHandle, curBuf.mImageFrames[curBuf.mCurrentPong]
                );
                MILO_ASSERT(SUCCEEDED(hr), 0x24E);
                curBuf.mImageFrames[curBuf.mCurrentPong] = 0;
            }
            curBuf.mCurrentPing = curBuf.mCurrentPing - 1U & 1;
            curBuf.mCurrentPong = curBuf.mCurrentPong - 1U & 1;
        } else if (hr == E_NUI_DEVICE_NOT_CONNECTED) {
            mCameraConnected = false;
        } else if (hr == (HRESULT)0x83010001 && buf == kBufferColor) {
            g_ColorNoFrameDataCnt++;
        }
    }
}

void *LiveCameraInput::StreamBufferData(BufferType type) const {
    MILO_ASSERT(type < kBufferNum, 0x1FC);
    int i3;
    if (type == kBufferPlayer) {
        i3 = 1;
    } else {
        i3 = type == kBufferPlayerColor ? 0 : type;
    }
    auto &stream = mStreams[i3];
    const NUI_IMAGE_FRAME *frame = stream.mImageFrames[stream.mCurrentPong];
    if (frame) {
        return frame->pFrameTexture;
    } else {
        return nullptr;
    }
}

RndMat *LiveCameraInput::DisplayMat(BufferType type) const {
    MILO_ASSERT(type < kBufferNum, 0x20F);
    return mStreams[type].mMat;
}

RndTex *LiveCameraInput::DisplayTex(BufferType type) const {
    RndMat *mat = DisplayMat(type);
    if (mat) {
        return mat->DiffuseTex();
    } else {
        return nullptr;
    }
}

void LiveCameraInput::DumpProperties() {
    MILO_LOG("NUI CAMERA PROPERTIES ****************************************\n");
    union {
        LONG lValue;
        FLOAT fValue;
    };
    NuiCameraGetProperty(NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTY_AE_AWB_MODE, &lValue);
    MILO_LOG("%s:\n", "NUI_CAMERA_PROPERTY_AE_AWB_MODE");
    if (lValue == NUI_CAMERA_PROPERTY_AE_AWB_MODE_STANDARD) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_AWB_MODE_STANDARD");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_AWB_MODE_FACEBASED) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_AWB_MODE_FACEBASED");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_AWB_MODE_OFF) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_AWB_MODE_OFF");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_AWB_MODE_DEFAULT) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_AWB_MODE_DEFAULT");
    }
    NuiCameraGetProperty(
        NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTY_FRAME_RATE_MAX, &lValue
    );
    MILO_LOG("%s:\n", "NUI_CAMERA_PROPERTY_FRAME_RATE_MAX");
    if (lValue == NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_30FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_30FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_15FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_15FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_10FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_FRAME_RATE_MAX_10FPS");
    }
    NuiCameraGetProperty(
        NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN, &lValue
    );
    MILO_LOG("%s:\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN");
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_30FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_30FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_15FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_15FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_10FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_10FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_LOWEST) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN_LOWEST");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MODE_MIN_15FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MODE_MIN_15FPS");
    }
    if (lValue == NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MODE_MIN_10FPS) {
        MILO_LOG("      %s\n", "NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MODE_MIN_10FPS");
    }
    NuiCameraGetPropertyF(
        NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTYF_EXPOSURE_TIME, &fValue
    );
    MILO_LOG("%s:\t\t%.4f\n", "NUI_CAMERA_PROPERTYF_EXPOSURE_TIME", fValue);
    NuiCameraGetPropertyF(
        NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTYF_AE_EXPOSURE_COMPENSATION, &fValue
    );
    MILO_LOG("%s:\t\t%.4f\n", "NUI_CAMERA_PROPERTYF_AE_EXPOSURE_COMPENSATION", fValue);
    NuiCameraGetPropertyF(NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTYF_COLOR_GAIN, &fValue);
    MILO_LOG("%s:\t\t%.4f\n", "NUI_CAMERA_PROPERTYF_COLOR_GAIN", fValue);
    NuiCameraGetPropertyF(
        NUI_CAMERA_TYPE_COLOR, NUI_CAMERA_PROPERTYF_AE_FACEBASED_MAX_GAIN, &fValue
    );
    MILO_LOG("%s:\t\t%.4f\n", "NUI_CAMERA_PROPERTYF_AE_FACEBASED_MAX_GAIN", fValue);
    NUI_CAMERA_AE_ROI region;
    HRESULT hr = NuiCameraGetExposureRegionOfInterest(NUI_CAMERA_TYPE_COLOR, &region);
    if (hr != ERROR_SUCCESS) {
        MILO_LOG("NuiCameraGetExposureRegionOfInterest returned bad result.\n");
    } else {
        MILO_LOG(
            "Region of Interest: left(%.3f) top(%.3f) width(%.3f) height(%.3f)\n",
            region.Left,
            region.Top,
            region.Width,
            region.Height
        );
    }
    MILO_LOG("**************************************************************\n");
}

void LiveCameraInput::IncrementSnapshotCount() {
    if (mNumSnapshots < mSnapshots.size()) {
        mNumSnapshots++;
    } else {
        MILO_NOTIFY("Max snapshots already taken.");
    }
}

int LiveCameraInput::NumSnapshotBatches() const { return mSnapshotBatches.size(); }

void LiveCameraInput::NuiAudioErrorCallback(HRESULT hr) {
    if (hr != ERROR_SUCCESS) {
        MILO_NOTIFY("NuiAudioErrorCallback reached (0x%x)", hr);
    }
}

int LiveCameraInput::StoreTexture(RndTex *tex) {
    if (mNumStoredTextures >= mMaxStoredTextures) {
        MILO_ASSERT(mNumStoredTextures==mTextureStore.size(), 799);
        MILO_LOG(
            "LiveCameraInput::AddTextureToStore: No room available. Max textures=\n",
            mMaxStoredTextures
        );
        return 0;
    } else {
        for (int i = 0; i < mTextureStore.size(); i++) {
            if (!mTextureStore[i].mTex) {
                mTextureStore[i].mTex = tex;
                return i;
            }
        }
        mTextureStore[mNumStoredTextures++].StoreTexture(tex);
        return mNumStoredTextures - 1;
    }
}

void LiveCameraInput::StoreTextureAt(RndTex *tex, int idx) {
    if (idx >= 0 && idx < mMaxStoredTextures) {
        mTextureStore[idx].StoreTexture(tex);
    } else {
        // i think they forgot the second %d
        MILO_LOG(
            "LiveCameraInput::StoreTextureAt: index %d out of bounds [max=%d]\n",
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::ApplyTextureClip(RndMat *mat, int idx) const {
    if (!(idx >= 0 && idx < 8)) {
        MILO_LOG(
            "LiveCameraInput::GetStoredTexture: index %d out of bounds [max=%d]\n", 7
        );
    }
    mat->SetTexGen(BaseMaterial::kXfmOrigin);
    mat->SetTexXfm(mTextureClips[idx].mTexGen);
    mat->SetDiffuseTex(mTextureClips[idx].mTex);
}

void LiveCameraInput::StoreColorBuffer(int idx) {
    if (idx >= 0 && idx < mTextureStore.size()) {
        mTextureStore[idx].StoreColorBuffer(this);
    } else {
        MILO_LOG(
            "LiveCameraInput::StoreColorBuffer: index %d out of bounds [max=%d]\n",
            idx,
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::StoreColorBufferClip(
    float f1, float f2, float f3, float f4, int idx
) {
    if (idx >= 0 && idx < mTextureStore.size()) {
        mTextureStore[idx].StoreColorBufferClip(this, f1, f2, f3, f4);
    } else {
        MILO_LOG(
            "LiveCameraInput::StoreColorBufferClip: index %d out of bounds [max=%d]\n",
            idx,
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::StoreDepthBuffer(int idx) {
    if (idx >= 0 && idx < mTextureStore.size()) {
        mTextureStore[idx].StoreDepthBuffer(this);
    } else {
        MILO_LOG(
            "LiveCameraInput::StoreDepthBufferAt: index %d out of bounds [max=%d]\n",
            idx,
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::StoreDepthBufferClip(
    float f1, float f2, float f3, float f4, int idx
) {
    if (idx >= 0 && idx < mTextureStore.size()) {
        mTextureStore[idx].StoreDepthBufferClip(this, f1, f2, f3, f4);
    } else {
        MILO_LOG(
            "LiveCameraInput::StoreDepthBufferClip: index %d out of bounds [max=%d]\n",
            idx,
            mTextureStore.size() - 1
        );
    }
}

void LiveCameraInput::LockStream(const void *v, LockedRect &rect) {
    D3DLOCKED_RECT dRect;
    if (v) {
        D3DLineTexture_LockRect((D3DLineTexture *)v, 0, &dRect, nullptr, 0x10);
        rect.mBits = dRect.pBits;
    } else {
        dRect.Pitch = 0;
        rect.mBits = nullptr;
    }
    rect.mPitch = dRect.Pitch;
}

void LiveCameraInput::UnlockStream(const void *v) {
    if (v) {
        D3DLineTexture_UnlockRect((D3DLineTexture *)v, 0);
    }
}

bool LiveCameraInput::SetAutoexposure(bool b) {
    SetColorCameraProperty(NUI_CAMERA_PROPERTY_AE_AWB_MODE, b != 0);
    return b;
}

bool LiveCameraInput::GetAutoexposure() const {
    return GetColorCameraProperty(NUI_CAMERA_PROPERTY_AE_AWB_MODE) == 1;
}

void LiveCameraInput::SetExposureRegion(float left, float top, float width, float height) {
    MILO_ASSERT(width >= NUI_CAMERA_AE_ROI_MINIMUM_WIDTH, 0x41f);
    MILO_ASSERT(height >= NUI_CAMERA_AE_ROI_MINIMUM_HEIGHT, 0x420);
    MILO_ASSERT(left >= 0 && top >= 0 && width >= 0 && height >= 0, 0x421);
    MILO_ASSERT(left + width <= 1.0f, 0x422);
    MILO_ASSERT(top + height <= 1.0f, 0x423);
    NUI_CAMERA_AE_ROI ae_region;
    ae_region.Left = left;
    ae_region.Top = top;
    ae_region.Width = width;
    ae_region.Height = height;
    HRESULT hr = NuiCameraSetExposureRegionOfInterest(NUI_CAMERA_TYPE_COLOR, &ae_region);
    if (!SUCCEEDED(hr)) {
        MILO_NOTIFY(
            "Autoexposure region not set. NuiCameraSetExposureRegionOfInterest failed (0x%x)",
            hr
        );
    }
}

bool LiveCameraInput::SetTweakedAutoexposure(bool b) {
    SetColorCameraProperty(NUI_CAMERA_PROPERTY_AE_FRAME_RATE_MIN, b ? 2 : 0);
    NUI_CAMERA_AE_ROI ae_region;
    ae_region.Left = 0;
    ae_region.Top = 0;
    ae_region.Width = 1.0f;
    ae_region.Height = 1.0f;
    if (b && !GetExposureRegion(ae_region)) {
        MILO_NOTIFY("Could not find ae_region in SystemConfig");
    }
    HRESULT hr = NuiCameraSetExposureRegionOfInterest(NUI_CAMERA_TYPE_COLOR, &ae_region);
    if (!SUCCEEDED(hr)) {
        MILO_LOG(
            "Autoexposure region not set. NuiCameraSetExposureRegionOfInterest failed (0x%x)\n",
            hr
        );
    }
    return b;
}

void LiveCameraInput::ClearSnapshots() {
    for (int i = 0; i < mSnapshots.size(); i++) {
        RndMat *snapshot = mSnapshots[i];
        RndTex *diffTex = snapshot ? snapshot->DiffuseTex() : nullptr;
        RELEASE(diffTex);
        RELEASE(snapshot);
    }
    mSnapshots.clear();
    mNumSnapshots = 0;
    mSnapshotBatches.clear();
    TheDxRnd.ReleaseAutoRelease();
}

void LiveCameraInput::SetTrackedSkeletons(int p1ID, int p2ID) const {
    DWORD ids[2] = { p1ID, p2ID };
    NuiSkeletonSetTrackedSkeletons(ids);
}

RndTex *LiveCameraInput::GetStreamTex(LiveCameraInput::BufferType type) const {
    MILO_ASSERT(type == kBufferColor || type == kBufferDepth, 0x1ea);
    void *buf = StreamBufferData(type);
    DxTex *tex;
    if (type == kBufferColor) {
        tex = mColorStreamTexture;
    } else {
        tex = mDepthStreamTexture;
    }
    tex->SetDeviceTex((D3DTexture *)buf);
    RndTex *ret = tex;
    if ((type == kBufferDepth && mDepthDebugTexture) && (!buf || gDebugDepth)) {
        ret = mDepthDebugTexture;
    }
    return ret;
}
