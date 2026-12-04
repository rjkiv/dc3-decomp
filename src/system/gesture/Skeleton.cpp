#include "gesture/Skeleton.h"
#include "ArchiveSkeleton.h"
#include "IdentityInfo.h"
#include "gesture/GestureMgr.h"
#include "gesture/BaseSkeleton.h"
#include "gesture/SkeletonHistory.h"
#include "gesture/JointUtl.h"
#include "hamobj/Ham.h"
#include "math/DoubleExponentialSmoother.h"
#include "math/Mtx.h"
#include "math/Vec.h"
#include "obj/Data.h"
#include "os/Debug.h"
#include "os/System.h"
#include "utl/Std.h"
#include "vectorintrinsics.h"
#include "xdk/NUI.h"
#include "xdk/XAPILIB.h"
#include "xdk/nui/nuiidentity.h"
#include "xdk/nui/nuiskeleton.h"
#include "xdk/win_types.h"
#include "xdk/xapilibi/winerror.h"
#include <cmath>
#include <cstddef>
#include <cstring>

namespace {
    struct JointMapping {
        SkeletonJoint mOurJoint; // 0x0
        NUI_SKELETON_POSITION_INDEX mNuiJoint; // 0x4
    };

    static JointMapping gJointMap[kNumJoints] = {
        { kJointHipCenter,      NUI_SKELETON_POSITION_HIP_CENTER      },
        { kJointSpine,          NUI_SKELETON_POSITION_SPINE           },
        { kJointShoulderCenter, NUI_SKELETON_POSITION_SHOULDER_CENTER },
        { kJointHead,           NUI_SKELETON_POSITION_HEAD            },
        { kJointShoulderLeft,   NUI_SKELETON_POSITION_SHOULDER_LEFT   },
        { kJointElbowLeft,      NUI_SKELETON_POSITION_ELBOW_LEFT      },
        { kJointWristLeft,      NUI_SKELETON_POSITION_WRIST_LEFT      },
        { kJointHandLeft,       NUI_SKELETON_POSITION_HAND_LEFT       },
        { kJointShoulderRight,  NUI_SKELETON_POSITION_SHOULDER_RIGHT  },
        { kJointElbowRight,     NUI_SKELETON_POSITION_ELBOW_RIGHT     },
        { kJointWristRight,     NUI_SKELETON_POSITION_WRIST_RIGHT     },
        { kJointHandRight,      NUI_SKELETON_POSITION_HAND_RIGHT      },
        { kJointHipLeft,        NUI_SKELETON_POSITION_HIP_LEFT        },
        { kJointKneeLeft,       NUI_SKELETON_POSITION_KNEE_LEFT       },
        { kJointAnkleLeft,      NUI_SKELETON_POSITION_ANKLE_LEFT      },
        { kJointHipRight,       NUI_SKELETON_POSITION_HIP_RIGHT       },
        { kJointKneeRight,      NUI_SKELETON_POSITION_KNEE_RIGHT      },
        { kJointAnkleRight,     NUI_SKELETON_POSITION_ANKLE_RIGHT     },
        { kJointFootLeft,       NUI_SKELETON_POSITION_FOOT_LEFT       },
        { kJointFootRight,      NUI_SKELETON_POSITION_FOOT_RIGHT      },
    };
}

static SkeletonTracking gTrackingMap[3] = { kSkeletonNotTracked,
                                            kSkeletonPositionOnly,
                                            kSkeletonTracked };
static JointConfidence gConfidenceMap[3] = { kConfidenceNotTracked,
                                             kConfidenceInferred,
                                             kConfidenceTracked };

Vector3DESmoother SkeletonFrame::sUpVectorSmoother;

#pragma region SkeletonFrame

float SkeletonFrame::TiltAngle() const {
    return (PI / 2) - (float)atan2(mUpVector.y, mUpVector.z);
}

void SkeletonFrame::Init() {
    static Symbol kinect("kinect");
    static Symbol up_vector_smoothing("up_vector_smoothing");
    static Symbol smoothing("smoothing");
    static Symbol trend("trend");
    DataArray *cfg = SystemConfig(kinect, up_vector_smoothing);
    sUpVectorSmoother.SetSmoothParameters(
        cfg->FindFloat(smoothing), cfg->FindFloat(trend)
    );
    sUpVectorSmoother.ForceValue(Vector3(0, 1, 0));
}

void SkeletonFrame::Create(const NUI_SKELETON_FRAME &nui_frame, int elapsed_ms) {
    mFrameNumber = nui_frame.dwFrameNumber;
    mElapsedMs = elapsed_ms;
    sUpVectorSmoother.Smooth(
        Vector3(
            nui_frame.vNormalToGravity.x,
            nui_frame.vNormalToGravity.y,
            nui_frame.vNormalToGravity.z
        ),
        mElapsedMs / 1000.0f,
        false
    );
    mUpVector = sUpVectorSmoother.Value();
    mFloorPlane.Set(
        nui_frame.vFloorClipPlane.x,
        nui_frame.vFloorClipPlane.y,
        nui_frame.vFloorClipPlane.z,
        nui_frame.vFloorClipPlane.w
    );
    XMMATRIX matLevel =
        NuiTransformMatrixLevel(XMVectorSet(mUpVector.x, mUpVector.y, mUpVector.z, 0));

    XMVECTOR corrected[NUM_SKELETONS][kNumJoints];
    for (unsigned int i = 0; i < NUM_SKELETONS; i++) {
        if (nui_frame.SkeletonData[i].eTrackingState == NUI_SKELETON_TRACKED) {
            for (int j = 0; j < kNumJoints; j++) {
                corrected[i][j] = XMVector3Transform(
                    nui_frame.SkeletonData[i].SkeletonPositions[j], matLevel
                );
            }
        }
    }

    for (int i = 0; i < NUM_SKELETONS; i++) {
        SkeletonData &skeletonData = mSkeletonDatas[i];
        const NUI_SKELETON_DATA &nuiSkeletonData = nui_frame.SkeletonData[i];
        skeletonData.mTracking = gTrackingMap[nuiSkeletonData.eTrackingState];
        if (skeletonData.mTracking == kSkeletonTracked) {
            skeletonData.mQualityFlags = nuiSkeletonData.dwQualityFlags;
            for (int j = 0; j < kNumJoints; j++) {
                SkeletonJoint ours = gJointMap[j].mOurJoint;
                NUI_SKELETON_POSITION_INDEX nui = gJointMap[j].mNuiJoint;

                skeletonData.mRawJointPositions[ours].Set(
                    nuiSkeletonData.SkeletonPositions[nui].x,
                    nuiSkeletonData.SkeletonPositions[nui].y,
                    nuiSkeletonData.SkeletonPositions[nui].z
                );

                // skeletonData.mRawJointPositions[ours].x =
                //     nuiSkeletonData.SkeletonPositions[nui].x;
                // skeletonData.mRawJointPositions[ours].y =
                //     nuiSkeletonData.SkeletonPositions[nui].y;
                // skeletonData.mRawJointPositions[ours].z =
                //     nuiSkeletonData.SkeletonPositions[nui].z;

                // skeletonData.mJointPositions[ours].Set(
                //     corrected[i][nui].x,
                //     corrected[i][nui].y,
                //     corrected[i][nui].z
                // );
                skeletonData.mJointPositions[ours].x = corrected[i][nui].x;
                skeletonData.mJointPositions[ours].y = corrected[i][nui].y;
                skeletonData.mJointPositions[ours].z = corrected[i][nui].z;
                skeletonData.mJointConfidences[ours] =
                    gConfidenceMap[nuiSkeletonData.eSkeletonPositionTrackingState[nui]];
            }
        }
        skeletonData.mTrackingID = nuiSkeletonData.dwTrackingID;
        skeletonData.mEnrollmentIndex = nuiSkeletonData.dwEnrollmentIndex;
        XMVECTOR corrected_position =
            XMVector3Transform(nuiSkeletonData.Position, matLevel);

        skeletonData.mCenter.Set(
            corrected_position.x, corrected_position.y, corrected_position.z
        );

        // skeletonData.mCenter.x = corrected_position.x;
        // skeletonData.mCenter.y = corrected_position.y;
        // skeletonData.mCenter.z = corrected_position.z;
    }
}

#pragma endregion
#pragma region Skeleton

Skeleton::Skeleton() : mTracking(kSkeletonNotTracked), mTrackingID(-1), mPelvisHeight(0) {
    Init();
}

void Skeleton::JointPos(SkeletonCoordSys cs, SkeletonJoint joint, Vector3 &pos) const {
    MILO_ASSERT_RANGE(cs, 0, kNumCoordSys, 0xDA);
    MILO_ASSERT_RANGE(joint, 0, kNumJoints, 0xDB);
    pos = mTrackedJoints[joint].mPos[cs];
}

bool Skeleton::Displacement(
    const SkeletonHistory *history,
    SkeletonCoordSys cs,
    SkeletonJoint joint,
    int i4,
    Vector3 &disp,
    int &iref
) const {
    ArchiveSkeleton archiveSkeleton;
    if (PrevTrackedSkeleton(history, i4, iref, archiveSkeleton)) {
        Vector3 v3;
        archiveSkeleton.JointPos(cs, joint, v3);
        Subtract(mTrackedJoints[joint].mPos[cs], v3, disp);
        return true;
    } else {
        disp.Zero();
        return false;
    }
}

JointConfidence Skeleton::JointConf(SkeletonJoint joint) const {
    MILO_ASSERT_RANGE(joint, 0, kNumJoints, 0xE1);
    return mTrackedJoints[joint].mConfidence;
}

bool Skeleton::IsTracked() const { return mTracking == kSkeletonTracked; }
int Skeleton::QualityFlags() const { return mQualityFlags; }
int Skeleton::ElapsedMs() const { return mElapsedMs; }

void Skeleton::CameraToPlayerXfm(SkeletonCoordSys cs, Transform &playerXfm) const {
    MILO_ASSERT_RANGE(cs, kCoordLeftArm, kNumCoordSys, 0x127);
    playerXfm = mCameraToPlayer[cs - 1];
}

void Skeleton::CamJointPositions(Vector3 *positions) const {
    for (int i = 0; i < kNumJoints; i++) {
        *positions++ = mTrackedJoints[i].mPos[kCoordCamera];
    }
}

void Skeleton::CamBoneLengths(float *lens) const {
    memcpy(lens, mCameraBoneLengths, sizeof(mCameraBoneLengths));
}

float Skeleton::BoneLength(SkeletonBone bone, SkeletonCoordSys cs) const {
    if (cs == kCoordCamera) {
        MILO_ASSERT_RANGE(bone, 0, kNumBones, 0x12F);
        return mCameraBoneLengths[bone];
    } else
        return BaseSkeleton::BoneLength(bone, cs);
}

bool Skeleton::IsValid() const {
    if (mSkeletonIndex >= 0) {
        return TheGestureMgr->IsSkeletonValid(mSkeletonIndex);
    } else
        return false;
}

bool Skeleton::IsSitting() const {
    if (mSkeletonIndex >= 0) {
        return TheGestureMgr->IsSkeletonSitting(mSkeletonIndex);
    } else
        return false;
}

bool Skeleton::IsSideways() const {
    if (mSkeletonIndex >= 0) {
        return TheGestureMgr->IsSkeletonSideways(mSkeletonIndex);
    } else
        return false;
}

const TrackedJoint &Skeleton::HandJoint(SkeletonSide side) const {
    return mTrackedJoints[side == kSkeletonLeft ? kJointHandLeft : kJointHandRight];
}

const TrackedJoint &Skeleton::ElbowJoint(SkeletonSide side) const {
    return mTrackedJoints[side == kSkeletonLeft ? kJointElbowLeft : kJointElbowRight];
}

const TrackedJoint &Skeleton::ShoulderJoint(SkeletonSide side) const {
    return mTrackedJoints[side == kSkeletonLeft ? kJointShoulderLeft : kJointShoulderRight];
}

const TrackedJoint &Skeleton::HipJoint(SkeletonSide side) const {
    return mTrackedJoints[side == kSkeletonLeft ? kJointHipLeft : kJointHipRight];
}

const TrackedJoint &Skeleton::KneeJoint(SkeletonSide side) const {
    return mTrackedJoints[side == kSkeletonLeft ? kJointKneeLeft : kJointKneeRight];
}

void Skeleton::ScreenPos(SkeletonJoint joint, Vector2 &pos) const {
    if (mTracking == kSkeletonTracked) {
        JointScreenPos(mTrackedJoints[joint], pos);
    } else
        pos.Zero();
}

bool Skeleton::PrevTrackedSkeleton(
    const SkeletonHistory *history, int i2, int &iref, ArchiveSkeleton &archiveSkeleton
) const {
    MILO_ASSERT(history, 0x169);
    if (mTracking == kSkeletonTracked
        && history->PrevSkeleton(*this, i2, archiveSkeleton, iref)) {
        return archiveSkeleton.IsTracked();
    } else
        return false;
}

bool Skeleton::Velocity(
    const SkeletonHistory &history,
    SkeletonCoordSys cs,
    SkeletonJoint joint,
    int i4,
    Vector3 &velocity,
    int &iref
) const {
    if (Displacement(&history, cs, joint, i4, velocity, iref)) {
        velocity /= (iref * 0.001f);
        return true;
    } else {
        velocity.Zero();
        return false;
    }
}

void Skeleton::Init() {
    mTracking = kSkeletonNotTracked;
    mSkeletonIndex = -1;
    mQualityFlags = 0;
    mCenter.Zero();
    for (int i = 0; i < 5; i++) {
        mCameraToPlayer[i].Reset();
    }
    for (int i = 0; i < kNumJoints; i++) {
        for (int j = 0; j < kNumCoordSys; j++) {
            mTrackedJoints[i].mPos[j].Zero();
        }
        mTrackedJoints[i].mConfidence = kConfidenceNotTracked;
        mTrackedJoints[i].mRawCameraPos.Zero();
    }
    memset(mCameraBoneLengths, 0, sizeof(mCameraBoneLengths));
    mCachedCameraDisplacements.clear();
}

bool Skeleton::ProfileMatched() const {
    IdentityInfo *info = TheGestureMgr->GetIdentityInfo(mSkeletonIndex);
    return info ? info->mProfileMatched : false;
}

int Skeleton::GetEnrollmentIndex() const {
    IdentityInfo *info = TheGestureMgr->GetIdentityInfo(mSkeletonIndex);
    return info ? info->mEnrollmentIndex : -1;
}

bool Skeleton::NeedIdentify() const {
    return GetEnrollmentIndex() == -1 || GetEnrollmentIndex() == -5;
}

void Skeleton::PostUpdate() {}

bool Skeleton::RequestIdentity() {
    MILO_ASSERT(!GestureMgr::sIdentityOpInProgress, 0x2A9);
    IdentityInfo *info = TheGestureMgr->GetIdentityInfo(mSkeletonIndex);
    if (info) {
        HRESULT hr = NuiIdentityIdentify(mTrackingID, 0, IdentityCallback, info);
        MILO_ASSERT(hr != E_INVALIDARG, 0x2B1);
        if (hr < 0) {
            if (hr != (HRESULT)0x8000000A) {
                return false;
            }
        }

        if (hr == 0) {
            info->mJustIdentified = true;
        } else {
            GestureMgr::sIdentityOpInProgress = true;
        }
        return true;
    } else {
        return false;
    }
}

bool Skeleton::EnrollIdentity(int i) {
    MILO_ASSERT(!GestureMgr::sIdentityOpInProgress, 0x25d);
    IdentityInfo *info = TheGestureMgr->GetIdentityInfo(mSkeletonIndex);
    if (!info) {
        return false;
    }

    DWORD flags = 1;
    if (i != -1) {
        flags = 0x21;
    }
    if (i == -3) {
        i = -2;
    }

    HRESULT hr = NuiIdentityEnroll(mTrackingID, i, flags, IdentityCallback, info);
    MILO_ASSERT(hr != E_INVALIDARG, 0x26e);

    if (hr < 0) {
        if (hr != (HRESULT)0x8000000A) {
            return false;
        }
    }

    if (hr == 0) {
        info->mJustIdentified = true;
    } else {
        GestureMgr::sIdentityOpInProgress = true;
    }
    return true;
}

int Skeleton::IdentityCallback(void *pvContext, NUI_IDENTITY_MESSAGE *pMessage) {
    IdentityInfo *info = static_cast<IdentityInfo *>(pvContext);
    MILO_ASSERT(pvContext != NULL, 0x280);
    MILO_ASSERT(pMessage != NULL, 0x281);
    switch (pMessage->MessageId) {
    case NUI_IDENTITY_MESSAGE_ID_FRAME_PROCESSED:
        break;
    case NUI_IDENTITY_MESSAGE_ID_COMPLETE:
        info->mJustIdentified = true;
        info->mProfileMatched = pMessage->Data.Complete.bProfileMatched != 0;
        if (info->mEnrollmentIndex != pMessage->Data.Complete.dwEnrollmentIndex) {
            info->mEnrollmentIndex = pMessage->Data.Complete.dwEnrollmentIndex;
            info->mEnrollmentUpdated = true;
        }
        break;
    default:
        MILO_ASSERT(false, 0x297);
        break;
    }

    if (!TheGestureMgr->IDEnabled()) {
        MILO_LOG("An identification operation that was in progress was canceled.\n");
        GestureMgr::sIdentityOpInProgress = false;
        return 0;
    }
    return 1;
}

void Skeleton::Poll(int skel_idx, SkeletonFrame const &skeletonFrame) {
    MILO_ASSERT_RANGE(skel_idx, 0, 6, 0x1f8);
    if (mSkeletonIndex != skel_idx && TheGestureMgr) {
        IdentityInfo *identityInfo = TheGestureMgr->GetIdentityInfo(skel_idx);
        MILO_ASSERT(identityInfo, 0x1fc);
        identityInfo->mProfileMatched = false;
        identityInfo->mEnrollmentIndex = -1;
    }

    mSkeletonIndex = skel_idx;
    mElapsedMs = skeletonFrame.mElapsedMs;
    const SkeletonData &data = skeletonFrame.mSkeletonDatas[skel_idx];
    mTrackingID = data.mTrackingID;
    mCenter = data.mCenter;
    mTracking = data.mTracking;
    if (mTracking != kSkeletonNotTracked) {
        if (mTracking == kSkeletonTracked) {
            mQualityFlags = data.mQualityFlags;
            if (TheGestureMgr) {
                IdentityInfo *identityInfo = TheGestureMgr->GetIdentityInfo(skel_idx);
                MILO_ASSERT(identityInfo, 0x211);
                if (identityInfo->mEnrollmentIndex != data.mEnrollmentIndex) {
                    identityInfo->mEnrollmentIndex = data.mEnrollmentIndex;
                    identityInfo->mEnrollmentUpdated = true;
                }
            }

            for (int i = 1; i < 6; i++) {
                BaseSkeleton::MakeCameraToPlayerXfm(
                    (SkeletonCoordSys)i,
                    mCameraToPlayer[i - 1],
                    data.mJointPositions,
                    skeletonFrame.mUpVector
                );
            }

            // somethin wrong in here but im fixing this later
            for (int i = 0; i < kNumJoints; i++) {
                TrackedJoint &joint = mTrackedJoints[i];
                for (int j = 0; j < kNumCoordSys; j++) {
                    if (j == 0) {
                        joint.mPos[0] = data.mJointPositions[i];
                    } else {
                        MultiplyTranspose(
                            data.mJointPositions[i], mCameraToPlayer[j - 1], joint.mPos[j]
                        );
                    }
                }
                joint.mConfidence = data.mJointConfidences[i];
                joint.mRawCameraPos = data.mJointPositions[i];
            }

            for (int i = 0; i < kNumBones; i++) {
                mCameraBoneLengths[i] =
                    BaseSkeleton::BoneLength((SkeletonBone)i, kCoordCamera);
            }

            mCachedCameraDisplacements.clear();

            Plane vec4 = skeletonFrame.mFloorPlane;
            mPelvisHeight = (mTrackedJoints[kJointHipRight].mPos[kCoordCamera].y
                             + mTrackedJoints[kJointHipLeft].mPos[kCoordCamera].y)
                    * 0.5f
                + vec4.d;
        }

    } else {
        Init();
    }
}

bool Skeleton::Displacements(
    const SkeletonHistory *history, SkeletonCoordSys sys, int i1, Vector3 *vec, int &i2
) const {
    FOREACH (it, mCachedCameraDisplacements) {
        if (it->mCachedMs == i1) {
            memcpy(vec, it->mCameraDisplacements, sizeof(it->mCameraDisplacements));
            i2 = it->mActualMs;
            return it->mActualMs + 1 != 0;
        }
    }

    CameraDisplacement displacement;
    displacement.mCachedMs = i1;
    ArchiveSkeleton skeleton;
    bool check = PrevTrackedSkeleton(history, i1, i2, skeleton);
    if (check) {
        for (int i = 0; i < kNumJoints; i++) {
            Vector3 v;
            skeleton.JointPos(sys, (SkeletonJoint)i, v);
            Subtract(mTrackedJoints[i].mPos[sys], v, vec[i]);
        }
    } else {
        memset(vec, 0, 0x140);
    }

    displacement.mActualMs = i2;
    memcpy(
        displacement.mCameraDisplacements, vec, sizeof(displacement.mCameraDisplacements)
    );
    const_cast<Skeleton *>(this)->mCachedCameraDisplacements.push_back(displacement);
    return check;
}
