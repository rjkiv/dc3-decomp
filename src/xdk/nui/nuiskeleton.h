#pragma once
#include "../win_types.h"
#include "vectorintrinsics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum _NUI_SKELETON_POSITION_TRACKING_STATE {
    NUI_SKELETON_POSITION_NOT_TRACKED = 0x0000,
    NUI_SKELETON_POSITION_INFERRED = 0x0001,
    NUI_SKELETON_POSITION_TRACKED = 0x0002,
} NUI_SKELETON_POSITION_TRACKING_STATE;

typedef enum _NUI_SKELETON_TRACKING_STATE {
    NUI_SKELETON_NOT_TRACKED = 0x0000,
    NUI_SKELETON_POSITION_ONLY = 0x0001,
    NUI_SKELETON_TRACKED = 0x0002,
} NUI_SKELETON_TRACKING_STATE;

typedef enum _NUI_SKELETON_POSITION_INDEX {
    NUI_SKELETON_POSITION_HIP_CENTER = 0x0000,
    NUI_SKELETON_POSITION_SPINE = 0x0001,
    NUI_SKELETON_POSITION_SHOULDER_CENTER = 0x0002,
    NUI_SKELETON_POSITION_HEAD = 0x0003,
    NUI_SKELETON_POSITION_SHOULDER_LEFT = 0x0004,
    NUI_SKELETON_POSITION_ELBOW_LEFT = 0x0005,
    NUI_SKELETON_POSITION_WRIST_LEFT = 0x0006,
    NUI_SKELETON_POSITION_HAND_LEFT = 0x0007,
    NUI_SKELETON_POSITION_SHOULDER_RIGHT = 0x0008,
    NUI_SKELETON_POSITION_ELBOW_RIGHT = 0x0009,
    NUI_SKELETON_POSITION_WRIST_RIGHT = 0x000a,
    NUI_SKELETON_POSITION_HAND_RIGHT = 0x000b,
    NUI_SKELETON_POSITION_HIP_LEFT = 0x000c,
    NUI_SKELETON_POSITION_KNEE_LEFT = 0x000d,
    NUI_SKELETON_POSITION_ANKLE_LEFT = 0x000e,
    NUI_SKELETON_POSITION_FOOT_LEFT = 0x000f,
    NUI_SKELETON_POSITION_HIP_RIGHT = 0x0010,
    NUI_SKELETON_POSITION_KNEE_RIGHT = 0x0011,
    NUI_SKELETON_POSITION_ANKLE_RIGHT = 0x0012,
    NUI_SKELETON_POSITION_FOOT_RIGHT = 0x0013,
    NUI_SKELETON_POSITION_COUNT = 0x0014,
} NUI_SKELETON_POSITION_INDEX;

typedef struct _NUI_SKELETON_DATA { /* Size=0x1c0 */
    /* 0x0000 */ NUI_SKELETON_TRACKING_STATE eTrackingState;
    /* 0x0004 */ DWORD dwTrackingID;
    /* 0x0008 */ DWORD dwEnrollmentIndex;
    /* 0x000c */ DWORD dwUserIndex;
    /* 0x0010 */ XMVECTOR Position;
    /* 0x0020 */ XMVECTOR SkeletonPositions[20];
    /* 0x0160 */ NUI_SKELETON_POSITION_TRACKING_STATE eSkeletonPositionTrackingState[20];
    /* 0x01b0 */ DWORD dwQualityFlags;
} NUI_SKELETON_DATA;

typedef struct _NUI_SKELETON_FRAME { /* Size=0xab0 */
    /* 0x0000 */ LARGE_INTEGER liTimeStamp;
    /* 0x0008 */ DWORD dwFrameNumber;
    /* 0x000c */ DWORD dwFlags;
    /* 0x0010 */ XMVECTOR vFloorClipPlane;
    /* 0x0020 */ XMVECTOR vNormalToGravity;
    /* 0x0030 */ NUI_SKELETON_DATA SkeletonData[6];
} NUI_SKELETON_FRAME;

HRESULT NuiSkeletonTrackingEnable(HANDLE hNextFrameEvent, DWORD dwFlags);
HRESULT NuiSkeletonTrackingDisable();
HRESULT
NuiSkeletonGetNextFrame(DWORD dwMillisecondsToWait, NUI_SKELETON_FRAME *pSkeletonFrame);
HRESULT NuiSkeletonSetTrackedSkeletons(DWORD TrackingIDs[2]);

#ifdef __cplusplus
}
#endif

// these have C++ definitions
XMMATRIX NuiTransformMatrixLevel(XMVECTOR vNormalToGravity);

inline void NuiTransformSkeletonToDepthImage(
    XMVECTOR vPoint, LONG *plDepthX, LONG *plDepthY, USHORT *pusDepthValue
) {
    if (plDepthX && plDepthY && pusDepthValue) {
        if (vPoint.z > 1.1920929e-07f) {
            *plDepthX = (1 / vPoint.z) * vPoint.x * 285.63f + 160.0f;
            *plDepthY = -(1 / vPoint.z) * vPoint.y * 285.63f + 120.0f;
            *pusDepthValue = (USHORT)(vPoint.z * 1000) << 3;
        } else {
            *plDepthX = 0;
            *plDepthY = 0;
            *pusDepthValue = 0;
        }
    }
}

inline void
NuiTransformSkeletonToDepthImage(XMVECTOR vPoint, FLOAT *pfDepthX, FLOAT *pfDepthY) {
    if (pfDepthX && pfDepthY) {
        if (vPoint.z > 1.1920929e-07f) {
            *pfDepthX = (1 / vPoint.z) * vPoint.x * 285.63f + 160.0f;
            *pfDepthY = -(1 / vPoint.z) * vPoint.y * 285.63f + 120.0f;
        } else {
            *pfDepthX = 0;
            *pfDepthY = 0;
        }
    }
}
