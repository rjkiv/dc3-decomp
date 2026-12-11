#include "char/CharCuff.h"
#include "math/Trig.h"
#include "obj/Object.h"
#include "rndobj/Rnd.h"
#include "rndobj/Trans.h"

void unusedcharcuffmeshlistlmao(std::list<RndMesh *> &meshes) {
    meshes.clear();
    meshes.push_back(nullptr);
}

CharCuff::CharCuff() : mOpenEnd(0), mIgnore(this), mBone(this), mEccentricity(1) {
    mShape[0].offset = -2.9;
    mShape[0].radius = 1.9;
    mShape[1].offset = 0;
    mShape[1].radius = 2.6;
    mShape[2].offset = 2.0;
    mShape[2].radius = 3.5;
    mOuterRadius = 3.1;
}

CharCuff::~CharCuff() {}

BEGIN_HANDLERS(CharCuff)
    HANDLE_SUPERCLASS(RndTransformable)
    HANDLE_SUPERCLASS(Hmx::Object)
END_HANDLERS

BEGIN_PROPSYNCS(CharCuff)
    SYNC_PROP(offset0, mShape[0].offset)
    SYNC_PROP(radius0, mShape[0].radius)
    SYNC_PROP(offset1, mShape[1].offset)
    SYNC_PROP(radius1, mShape[1].radius)
    SYNC_PROP(offset2, mShape[2].offset)
    SYNC_PROP(radius2, mShape[2].radius)
    SYNC_PROP(outer_radius, mOuterRadius)
    SYNC_PROP(open_end, mOpenEnd)
    SYNC_PROP(bone, mBone)
    SYNC_PROP(eccentricity, mEccentricity)
    SYNC_PROP(category, mCategory)
    SYNC_PROP(ignore, mIgnore)
    SYNC_SUPERCLASS(RndTransformable)
    SYNC_SUPERCLASS(Hmx::Object)
END_PROPSYNCS

BEGIN_SAVES(CharCuff)
    SAVE_REVS(8, 0)
    SAVE_SUPERCLASS(Hmx::Object)
    SAVE_SUPERCLASS(RndTransformable)
    for (int i = 0; i < 3; i++) {
        bs << mShape[i].radius;
        bs << mShape[i].offset;
    }
    bs << mOuterRadius;
    bs << mOpenEnd;
    bs << mBone;
    bs << mEccentricity;
    bs << mCategory;
    bs << mIgnore;
END_SAVES

BEGIN_COPYS(CharCuff)
    COPY_SUPERCLASS(Hmx::Object)
    COPY_SUPERCLASS(RndTransformable)
    CREATE_COPY(CharCuff)
    BEGIN_COPYING_MEMBERS
        memcpy(mShape, c->mShape, sizeof(mShape));
        COPY_MEMBER(mOuterRadius)
        COPY_MEMBER(mOpenEnd)
        COPY_MEMBER(mBone)
        COPY_MEMBER(mEccentricity)
        COPY_MEMBER(mCategory)
        COPY_MEMBER(mIgnore)
    END_COPYING_MEMBERS
END_COPYS

INIT_REVS(8, 0)

BEGIN_LOADS(CharCuff)
    LOAD_REVS(bs)
    ASSERT_REVS(8, 0)
    LOAD_SUPERCLASS(Hmx::Object)
    LOAD_SUPERCLASS(RndTransformable)
    for (int i = 0; i < 3; i++) {
        d >> mShape[i].radius >> mShape[i].offset;
    }
    if (d.rev > 1)
        d >> mOuterRadius;
    else
        mOuterRadius = mShape[1].radius + 0.5f;
    if (d.rev > 2)
        d >> mOpenEnd;
    else
        mOpenEnd = false;
    if (d.rev > 3)
        d >> mBone;
    else
        mBone = TransParent();
    if (d.rev > 4)
        d >> mEccentricity;
    else
        mEccentricity = 1.0f;
    if (d.rev > 5)
        d >> mCategory;
    else
        mCategory = "";
    if (d.rev > 7)
        d >> mIgnore;
    if (d.rev < 7)
        MILO_NOTIFY("%s old CharCuff, must convert, see James", PathName(this));
END_LOADS

void CharCuff::Highlight() {
    Hmx::Color white(1, 1, 1, 1);
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 32; j++) {
            float toSine = j * (2 * PI) / 32.0f;
            Vector3 la(Sine(toSine), Cosine(toSine), mShape[i].offset);
            Vector3 lb(Sine(toSine), Cosine(toSine), mShape[i + 1].offset);
            (Vector2 &)la *= mShape[i].radius * Eccentricity((Vector2 &)la);
            (Vector2 &)lb *= mShape[i + 1].radius * Eccentricity((Vector2 &)lb);
            Vector3 wa;
            Multiply(la, WorldXfm(), wa);
            Vector3 wb;
            Multiply(lb, WorldXfm(), wb);
            TheRnd.DrawLine(wa, wb, white, false);
            if (i < 2) {
                float toSinePlus1 = (j + 1) * (2 * PI);
                toSinePlus1 /= 32.0f;
                la.Set(Sine(toSinePlus1), Cosine(toSinePlus1), mShape[i].offset);
                (Vector2 &)la *= mShape[i].radius * Eccentricity((Vector2 &)la);
                Multiply(la, WorldXfm(), wb);
                TheRnd.DrawLine(wa, wb, white, false);
            }
            if (i == 1) {
                Vector3 vd8(Sine(toSine), Cosine(toSine), mShape[i].offset);
                (Vector2 &)vd8 *= mOuterRadius;
                Multiply(vd8, WorldXfm(), wa);
                float toSinePlus1 = (j + 1) * (2 * PI);
                toSinePlus1 /= 32.0f;
                lb.Set(Sine(toSinePlus1), Cosine(toSinePlus1), mShape[i].offset);
                (Vector2 &)lb *= mOuterRadius;
                Multiply(lb, WorldXfm(), wb);
                TheRnd.DrawLine(wa, wb, white, false);
            }
        }
    }
}

float CharCuff::Eccentricity(const Vector2 &v) const {
    float f1 = v.y * v.y;
    float f2 = v.x * v.x;
    return std::sqrt((f1 + f2) / (f1 * (1.0f / (mEccentricity * mEccentricity)) + f2));
}
