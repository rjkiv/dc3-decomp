#include "Rot.h"
#include "math/Mtx.h"
#include "math/Trig.h"
#include "math/Vec.h"
#include "os/Debug.h"
#include <cmath>

TextStream &operator<<(TextStream &ts, const Hmx::Quat &v) {
    ts << "(x:" << v.x << " y:" << v.y << " z:" << v.z << " w:" << v.w << ")";
    return ts;
}

TextStream &operator<<(TextStream &ts, const Vector3 &v) {
    ts << "(x:" << v.x << " y:" << v.y << " z:" << v.z << ")";
    return ts;
}

TextStream &operator<<(TextStream &ts, const Vector2 &v) {
    ts << "(x:" << v.x << " y:" << v.y << ")";
    return ts;
}

TextStream &operator<<(TextStream &ts, const Hmx::Matrix3 &m) {
    ts << "\n\t" << m.x << "\n\t" << m.y << "\n\t" << m.z;
    return ts;
}

TextStream &operator<<(TextStream &ts, const Transform &t) {
    ts << t.m << "\n\t" << t.v;
    return ts;
}

Hmx::Matrix4 &Hmx::Matrix4::Zero() {
    memset(this, 0, sizeof(*this));
    return *this;
}

void Hmx::Quat::Set(const Vector3 &v, float f) {
    float scale = Sine(f / 2);
    w = Cosine(f / 2);
    x = v.x * scale;
    y = v.y * scale;
    z = v.z * scale;
}

float GetXAngle(const Hmx::Matrix3 &m) { return atan2(m.y.z, m.y.y); }
float GetYAngle(const Hmx::Matrix3 &m) { return atan2(-m.x.z, m.z.z); }
float GetZAngle(const Hmx::Matrix3 &m) {
    float res = atan2(m.y.x, m.y.y);
    return -res;
}

void MakeEuler(const Hmx::Matrix3 &m, Vector3 &v) {
    if (fabsf(m.y.z) > 0.99999988f) {
        v.x = m.y.z > 0 ? PI / 2 : -PI / 2;
        v.z = std::atan2(m.x.y, m.x.x);
        v.y = 0;
    } else {
        v.z = std::atan2(-m.y.x, m.y.y);
        v.x = std::asin(m.y.z);
        v.y = GetYAngle(m);
    }
}

void MakeScale(const Hmx::Matrix3 &m, Vector3 &v) {
    float zlen = Length(m.z);
    Vector3 cross;
    Cross(m.x, m.y, cross);
    if (Dot(cross, m.z) <= 0) {
        zlen = -zlen;
    }
    v.Set(Length(m.x), Length(m.y), zlen);
}

void MakeEulerScale(const Hmx::Matrix3 &m1, Vector3 &v2, Vector3 &v3) {
    MakeScale(m1, v3);
    Hmx::Matrix3 m38;
    float zero = 0.0f;
    m38.z.z = zero;
    m38.x.z = v3.x ? 1.0f / v3.x : zero;
    Scale(m1.x, m38.x.z, m38.x);
    m38.y.z = v3.y ? 1.0f / v3.y : zero;
    Scale(m1.y, m38.y.z, m38.y);
    m38.z.z = v3.z ? 1.0f / v3.z : zero;
    Scale(m1.z, m38.z.z, m38.z);
    MakeEuler(m38, v2);
}

void Normalize(const Hmx::Quat &qin, Hmx::Quat &qout) {
    float res = qin * qin;
    if (res == 0) {
        MILO_NOTIFY_ONCE("trying to normalize zero quat, probable error");
        qout.Set(0, 0, 1, 0);
    } else {
        res = 1 / sqrtf(res);
        qout.Set(qin.x * res, qin.y * res, qin.z * res, qin.w * res);
    }
}

void Interp(const Hmx::Quat &q1, const Hmx::Quat &q2, float r, Hmx::Quat &qres) {
    Nlerp(q1, q2, r, qres);
}

void Interp(const Hmx::Matrix3 &m1, const Hmx::Matrix3 &m2, float r, Hmx::Matrix3 &res) {
    Hmx::Quat q40(m1);
    Hmx::Quat q50(m2);
    Hmx::Quat q60;
    Nlerp(q40, q50, r, q60);
    MakeRotMatrix(q60, res);
}

void MakeEuler(const Hmx::Quat &q, Vector3 &v) {
    Hmx::Matrix3 m;
    MakeRotMatrix(q, m);
    MakeEuler(m, v);
}

void MakeRotMatrix(const Hmx::Quat &q, Hmx::Matrix3 &mtx) {
    float qxx = q.x * q.x * 2.0f;
    float qxy = q.x * q.y * 2.0f;
    float qxz = q.x * q.z * 2.0f;
    float qxw = q.x * q.w * 2.0f;
    float qyy = q.y * q.y * 2.0f;
    float qyz = q.y * q.z * 2.0f;
    float qyw = q.y * q.w * 2.0f;
    float qzz = q.z * q.z * 2.0f;
    float qzw = q.z * q.w * 2.0f;
    mtx.x.x = (1.0f - qyy) - qzz;
    mtx.x.y = qzw + qxy;
    mtx.x.z = qxz - qyw;
    mtx.y.x = qxy - qzw;
    mtx.y.y = (1.0f - qzz) - qxx;
    mtx.y.z = qyz + qxw;
    mtx.z.x = qyw + qxz;
    mtx.z.y = qyz - qxw;
    mtx.z.z = (1.0f - qxx) - qyy;
}

void MakeRotMatrix(const Vector3 &v, Hmx::Matrix3 &mtx, bool lookup) {
    float xsin, xcos, ysin, ycos, zsin, zcos;
    if (lookup) {
        zsin = Sine(v.z);
        zcos = Cosine(v.z);
        ysin = Sine(v.y);
        ycos = Cosine(v.y);
        xsin = Sine(v.x);
        xcos = Cosine(v.x);
    } else {
        zsin = sinf(v.z);
        zcos = cosf(v.z);
        ysin = sinf(v.y);
        ycos = cosf(v.y);
        xsin = sinf(v.x);
        xcos = cosf(v.x);
    }

    mtx.y.z = xsin;
    mtx.y.y = xcos * zcos;
    mtx.x.x = ycos * zcos - (ysin * zsin) * xsin;
    mtx.z.z = xcos * ycos;
    mtx.z.y = ysin * zsin - (ycos * zcos) * xsin;
    mtx.z.x = ysin * zcos + (ycos * zsin) * xsin;
    mtx.x.z = -(xcos * ysin);
    mtx.y.x = -(xcos * zsin);
    mtx.x.y = ycos * zsin + (ysin * zcos) * xsin;
}

void MakeRotMatrix(const Vector3 &v1, const Vector3 &v2, Hmx::Matrix3 &mtx) {
    mtx.y = v1;
    Normalize(mtx.y, mtx.y);
    Cross(mtx.y, v2, mtx.x);
    Normalize(mtx.x, mtx.x);
    Cross(mtx.x, mtx.y, mtx.z);
}

void RotateAboutX(const Hmx::Matrix3 &min, float f, Hmx::Matrix3 &mout) {
    float fcos = Cosine(f);
    float fsin = Sine(f);
    mout.Set(
        min.x.x,
        min.x.y * fcos - min.x.z * fsin,
        min.x.y * fsin + min.x.z * fcos,
        min.y.x,
        min.y.y * fcos - min.y.z * fsin,
        min.y.y * fsin + min.y.z * fcos,
        min.z.x,
        min.z.y * fcos - min.z.z * fsin,
        min.z.y * fsin + min.z.z * fcos
    );
}

void RotateAboutZ(const Hmx::Matrix3 &min, float f, Hmx::Matrix3 &mout) {
    float fcos = Cosine(f);
    float fsin = Sine(f);
    mout.Set(
        min.x.x * fcos - min.x.y * fsin,
        min.x.x * fsin + min.x.y * fcos,
        min.x.z,
        min.y.x * fcos - min.y.y * fsin,
        min.y.x * fsin + min.y.y * fcos,
        min.y.z,
        min.z.x * fcos - min.z.y * fsin,
        min.z.x * fsin + min.z.y * fcos,
        min.z.z
    );
}

void MakeRotQuat(const Vector3 &v1, const Vector3 &v2, Hmx::Quat &q) {
    Vector3 vec;
    Cross(v1, v2, vec);
    float sq = std::sqrt(LengthSquared(v1) * LengthSquared(v2));
    float dot = (v1.x * v2.x + v1.y * v2.y) + v1.z * v2.z;
    float sq2 = std::sqrt((dot / sq + 1.0f) * 0.5f);
    if (sq2 > 1e-7f) {
        float f1 = 0.5f / (sq * sq2);
        q.Set(vec.x * f1, vec.y * f1, vec.z * f1, sq2);
    } else {
        q.Set(0, 0, 1, 0);
    }
}

void MakeRotQuatUnitX(const Vector3 &vec, Hmx::Quat &q) {
    float sq = std::sqrt(vec.x / 2.0f + 0.5f);
    if (sq > 1e-7f) {
        q.Set(0, vec.z * (0.5f / sq), -vec.y * (0.5f / sq), sq);
    } else {
        q.Set(0, 0, 1, 0);
    }
}

void Multiply(const Vector3 &vin, const Hmx::Quat &q, Vector3 &vout) {
    float qw = q.w;
    float qx = q.x;
    float qy = q.y;
    float qz = q.z;
    float yw = qy * qw;
    float xz = qx * qz;
    float xw = qx * qw;
    float zw = qz * qw;
    float xy = qx * qy;
    float yz = qz * qy;
    float xx = -qx * qx;
    float yy = -qy * qy;
    float zz = -qz * qz;
    vout.Set(
        (vin.z * (yw + xz) + vin.x * (yy + zz) + vin.y * (xy - zw)) * 2.0f + vin.x,
        (vin.z * (yz - xw) + vin.x * (zw + xy) + vin.y * (xx + zz)) * 2.0f + vin.y,
        (vin.z * (xx + yy) + vin.x * (xz - yw) + vin.y * (xw + yz)) * 2.0f + vin.z
    );
}

void FastInterp(const Hmx::Quat &q1, const Hmx::Quat &q2, float f, Hmx::Quat &qout) {
    if (f == 0) {
        qout = q1;
        return;
    } else if (f == 1) {
        qout = q2;
        return;
    } else {
        float px = q1.x * q2.x;
        float py = q1.y * q2.y;
        float pz = q1.z * q2.z;
        float pw = q1.w * q2.w;
        if (px + py + pz + pw < 0) {
            qout.x = -(f * (q2.x + q1.x) - q1.x);
            qout.y = -(f * (q2.y + q1.y) - q1.y);
            qout.z = -(f * (q2.z + q1.z) - q1.z);
            qout.w = -(f * (q2.w + q1.w) - q1.w);
        } else {
            qout.x = f * (q2.x - q1.x) + q1.x;
            qout.y = f * (q2.y - q1.y) + q1.y;
            qout.z = f * (q2.z - q1.z) + q1.z;
            qout.w = f * (q2.w - q1.w) + q1.w;
        }
    }
    Normalize(qout, qout);
}

void IdentityInterp(const Hmx::Quat &qin, float f, Hmx::Quat &qout) {
    if (f == 0) {
        qout = qin;
    } else if (f == 1) {
        qout.Set(0, 0, 0, 1);
    } else {
        float diff = 1.0f - f;
        qout.x = qin.x * diff;
        qout.y = qin.y * diff;
        qout.z = qin.z * diff;
        if (qin.w < 0) {
            qout.w = qin.w * diff - f;
        } else {
            qout.w = qin.w * diff + f;
        }
        Normalize(qout, qout);
    }
}

void Nlerp(const Hmx::Quat &q1, const Hmx::Quat &q2, float f, Hmx::Quat &qout) {
    if (f == 0) {
        qout = q1;
        return;
    } else if (f == 1) {
        qout = q2;
        return;
    } else {
        float px = q1.x * q2.x;
        float py = q1.y * q2.y;
        float pz = q1.z * q2.z;
        float pw = q1.w * q2.w;
        if (px + py + pz + pw < 0) {
            qout.x = -((q1.x + q2.x) * f - q1.x);
            qout.y = -((q1.y + q2.y) * f - q1.y);
            qout.z = -((q1.z + q2.z) * f - q1.z);
            qout.w = -((q1.w + q2.w) * f - q1.w);
        } else {
            qout.x = -((q1.x - q2.x) * f - q1.x);
            qout.y = -((q1.y - q2.y) * f - q1.y);
            qout.z = -((q1.z - q2.z) * f - q1.z);
            qout.w = -((q1.w - q2.w) * f - q1.w);
        }
    }
    Normalize(qout, qout);
}

void Hmx::Quat::Set(const Matrix3 &m) {
    float fTrace = m.x.x + m.y.y + m.z.z;
    if (fTrace > 0.0f) {
        float fRoot = sqrtf(fTrace + 1.0f);
        w = fRoot * 0.5f;
        fRoot = 0.5f / fRoot;
        x = (m.y.z - m.z.y) * fRoot;
        y = (m.z.x - m.x.z) * fRoot;
        z = (m.x.y - m.y.x) * fRoot;
    } else {
        const Vector3 *prows = &m.x;
        int i = 0;
        int an[3] = { 1, 2, 0 };
        if (m.y.y > m.x.x)
            i = 1;
        if (m.z.z > prows[i][i])
            i = 2;
        int j = an[i];
        int k = an[j];
        float fRoot = sqrtf(1.0f + (prows[i][i] - prows[j][j] - prows[k][k]));
        (*this)[i] = fRoot * 0.5f;
        float fInv = 0.0f;
        if (fRoot != 0.0f)
            fInv = 0.5f / fRoot;
        w = (prows[j][k] - prows[k][j]) * fInv;
        (*this)[j] = (prows[j][i] + prows[i][j]) * fInv;
        (*this)[k] = (prows[i][k] + prows[k][i]) * fInv;
    }
}

void Hmx::Quat::Set(const Vector3 &v) {
    float halfX = v.x / 2;
    float halfY = v.y / 2;
    float halfZ = v.z / 2;
    float sinX = Sine(halfX);
    float cosX = Cosine(halfX);
    float sinY = Sine(halfY);
    float cosY = Cosine(halfY);
    y = sinY * cosX;
    z = sinY * sinX;
    x = cosY * sinX;
    w = cosY * cosX;
    float sinZ = Sine(halfZ);
    float cosZ = Cosine(halfZ);
    float oz = z;
    float oy = y;
    float ow = w;
    float ox = x;
    float nw = ow * cosZ - oz * sinZ;
    float nx = ox * cosZ - oy * sinZ;
    float ny = ox * sinZ + oy * cosZ;
    float nz = ow * sinZ + oz * cosZ;
    w = nw;
    x = nx;
    y = ny;
    z = nz;
}