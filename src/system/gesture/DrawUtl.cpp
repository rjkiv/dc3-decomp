#include "DrawUtl.h"
#include "CameraInput.h"
#include "SkeletonViz.h"
#include "gesture/LiveCameraInput.h"
#include "gesture/SkeletonUpdate.h"
#include "math/Color.h"
#include "math/Geo.h"
#include "rndobj/Rnd.h"
#include "rndobj/Tex.h"
#include "rndobj/Utl.h"

SkeletonViz *TheSkeletonViz;

static float gScreenLeft = 0.5f;
static float gScreenTop = 0.05f;
static float gScreenWidth = 0.4f;
static Hmx::Rect gPixelSpaceRect;

namespace {
    void CopyDepth(
        int dstPitchGutter,
        int srcPitchGutter,
        unsigned short *__restrict dst,
        unsigned short *__restrict depthsrc
    ) {
        for (int i = 0; i < 240; i++) {
            for (int j = 0; j < 320; j++) {
                int u7 = *depthsrc >> 3;
                float f1 = (float)(u7 % 1000) / 1000;
                f1 = f1 * 0.39999998f + 0.6f;

                int u4 = u7 ? (int)(f1 * 64) : 0;
                int u5 = u7 ? (int)(f1 * 128) : 0;
                int u6 = u7 ? (int)(f1 * 64) : 0;

                int u2 = *depthsrc & 7;
                if (u2 == 1 || u2 == 4 || u2 == 5) {
                    u4 = 0;
                }
                if (u2 == 2 || u2 == 4 || u2 == 6) {
                    u5 = 0;
                }
                if (u2 == 3 || u2 == 5 || u2 == 6) {
                    u6 = 0;
                }
                *dst++ = ((u4 << 6 | u5) << 5) | u6;
                depthsrc++;
            }
            depthsrc += srcPitchGutter;
            dst += dstPitchGutter;
        }
    }

    void CopyPlayerMask(
        int pitchGutter,
        unsigned short *__restrict dst,
        const unsigned short *__restrict depthsrc,
        int activePlayer
    ) {
        int buffer[8];
        buffer[0] = 0;
        buffer[1] = activePlayer == 0 ? (unsigned short)0xffff : (unsigned short)0x3000;
        buffer[2] = (unsigned short)(activePlayer == 1 ? -1 : 0x3000);
        buffer[3] = 0x216b;
        buffer[4] = 0x216b;
        buffer[5] = 0x216b;
        buffer[6] = 0x216b;
        buffer[7] = 0x216b;
        for (int i = 0; i < 240; i++) {
            for (int j = 0; j < 320; j++) {
                *dst++ = buffer[*depthsrc++ & 7];
            }
            depthsrc += pitchGutter;
        }
    }

    void ScreenSpace(Hmx::Rect &rect) {
        float left = gScreenLeft;
        float top = gScreenTop;
        float width = gScreenWidth;
        rect.x = left;
        rect.y = top;
        rect.w = width;
        float scale = (float)TheRnd.Width() / (float)TheRnd.Height();
        if (scale > 1.3333334f) {
            rect.w = Min(width, 1.3333334f / scale);
        }
        rect.h = (scale * 0.75f) * rect.w;
    }

    void PixelSpace(Hmx::Rect &rect) {
        int width = TheRnd.Width();
        int height = TheRnd.Height();
        Hmx::Rect temp;
        ScreenSpace(temp);
        rect.x = width * temp.x;
        rect.y = height * temp.y;
        rect.w = width * temp.w;
        rect.h = height * temp.h;
    }

    unsigned short YUVtoRGB(int y, int u, int v) {
        int r = (v * 0x166e9 >> 16) + y;
        int g = (v * -0xb6d2 + u * -0x5819 >> 16) + y;
        int b = (u * 0x1c5a2 >> 16) + y;
        r = Clamp(0, 255, r);
        g = Clamp(0, 255, g);
        b = Clamp(0, 255, b);
        return (((r & 0xfff8) << 5 | g & 0xffe000ff) << 3) & 0xffe0 | (b >> 3);
    }
}

void TerminateDrawUtl() {
    if (TheSkeletonViz) {
        delete TheSkeletonViz;
    }
    TheSkeletonViz = nullptr;
}

bool ToggleDrawSkeletons() {
    MILO_ASSERT(TheSkeletonViz, 0xe2);
    TheSkeletonViz->SetShowing(!TheSkeletonViz->Showing());
    return TheSkeletonViz->Showing();
}

RndMat *CreateCameraBufferMat(int width, int height, RndTex::Type type) {
    auto tex = Hmx::Object::New<RndTex>();
    tex->SetBitmap(width, height, 16, type, false, nullptr);
    auto newMat = Hmx::Object::New<RndMat>();
    newMat->SetUseEnv(false);
    newMat->SetPreLit(true);
    newMat->SetBlend(BaseMaterial::kBlendSrc);
    newMat->SetZMode(BaseMaterial::kDisable);
    newMat->SetDiffuseTex(tex);
    CreateAndSetMetaMat(newMat);
    return newMat;
}

void DrawSnapshot(const GestureMgr &gm, int index) {
    MILO_ASSERT(index >= 0 && index < gm.GetLiveCameraInput()->NumSnapshots(), 0xfb);
    auto cam = gm.GetLiveCameraInput();
    auto snap = cam->GetSnapshot(index);
    DrawBufferMat(snap, gPixelSpaceRect);
}

void InitDrawUtl(const GestureMgr &gm) {
    TheSkeletonViz = Hmx::Object::New<SkeletonViz>();
    TheSkeletonViz->Init();
    TheSkeletonViz->SetUsePhysicalCam(true);
    TheSkeletonViz->SetAxesCoordSys(kCoordCamera);
    TheSkeletonViz->SetShowing(false);
    Hmx::Rect temp;
    PixelSpace(temp);
    gPixelSpaceRect = temp;
}

void SetDrawSpace(float x, float y, float z) {
    gScreenLeft = x;
    gScreenTop = y;
    gScreenWidth = z;
}

bool UpdateBufferTex(
    LiveCameraInput *cam, RndTex *tex, LiveCameraInput::BufferType bufType, GestureMgr *gm
) {
    START_AUTO_TIMER("draw_natal_buffer");
    MILO_ASSERT(bufType < LiveCameraInput::kBufferNum, 0x12b);
    if (cam == nullptr) {
        return false;
    }
    MILO_ASSERT(tex, 0x130);
    MILO_ASSERT(tex->Bpp() == 16, 0x131);
    MILO_ASSERT(tex->GetType() == RndTex::kScratch, 0x132);
    // tex->TexelsLock(); seemingly pulls param out of nowehere
    if (bufType == LiveCameraInput::kBufferColor) {
        auto bufStream = cam->StreamBufferData(LiveCameraInput::kBufferColor);
        if (bufStream != nullptr) {
        }
    }
    return false;
}

void DrawBufferMat(RndMat *mat, Hmx::Rect &rect) {
    const Hmx::Color color(1, 1, 1, 1);
    TheRnd.DrawRect(rect, color, mat, nullptr, nullptr);
}

void DrawGestureMgr(GestureMgr &gm, LiveCameraInput::BufferType type, float f) {
    TheRnd.EndWorld();
    if (type != LiveCameraInput::kBufferNum && type != LiveCameraInput::kBufferPlayer
        && type != LiveCameraInput::kBufferDepth) {
        LiveCameraInput *input = gm.GetLiveCameraInput();
        if (UpdateBufferTex(input, input->DisplayTex(type), type, &gm)) {
            DrawBufferMat(input->DisplayMat(type), gPixelSpaceRect);
        }
    }

    if (TheSkeletonViz->Showing()) {
        Hmx::Rect screen;
        ScreenSpace(screen);
        TheSkeletonViz->SetPhysicalCamScreenRect(screen);

        SkeletonUpdateHandle handle = SkeletonUpdate::InstanceHandle();
        CameraInput *input = handle.GetCameraInput();
        for (int i = 0; i < 6; i++) {
            TheSkeletonViz->Visualize(
                *input, gm.GetSkeleton(i), &handle.Callbacks(), false
            );
        }
        gm.DrawSkeletonKinectData();
    }
}
