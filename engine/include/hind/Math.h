#pragma once
#include <cmath>

namespace hind {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;
constexpr float kRad2Deg = 180.0f / kPi;

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Vec3& o) const { return !(*this == o); }
    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    float length() const { return std::sqrt(dot(*this)); }
    Vec3 normalized() const { float l = length(); return l > 1e-12f ? *this * (1.0f / l) : Vec3(); }
};
inline Vec3 operator*(float s, const Vec3& v) { return v * s; }

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
    Quat() = default;
    constexpr Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}

    static Quat fromAxisAngle(const Vec3& axis, float rad) {
        Vec3 a = axis.normalized();
        float s = std::sin(rad * 0.5f);
        return {a.x * s, a.y * s, a.z * s, std::cos(rad * 0.5f)};
    }
    // ترتيب الدوران: Z ثم X ثم Y (مثل Unity)
    static Quat fromEulerDeg(const Vec3& e) {
        Quat qx = fromAxisAngle({1, 0, 0}, e.x * kDeg2Rad);
        Quat qy = fromAxisAngle({0, 1, 0}, e.y * kDeg2Rad);
        Quat qz = fromAxisAngle({0, 0, 1}, e.z * kDeg2Rad);
        return qy * qx * qz;
    }
    Quat operator*(const Quat& b) const {
        return {w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x,
                w * b.z + x * b.y - y * b.x + z * b.w,
                w * b.w - x * b.x - y * b.y - z * b.z};
    }
    Quat normalized() const {
        float l = std::sqrt(x * x + y * y + z * z + w * w);
        if (l < 1e-12f) return {};
        return {x / l, y / l, z / l, w / l};
    }
    Quat inverse() const { return {-x, -y, -z, w}; }  // للوحدة فقط
    Vec3 rotate(const Vec3& v) const {
        Vec3 q(x, y, z);
        Vec3 t = q.cross(v) * 2.0f;
        return v + t * w + q.cross(t);
    }
    bool operator==(const Quat& o) const { return x == o.x && y == o.y && z == o.z && w == o.w; }

    // عكس fromEulerDeg (ترتيب Z ثم X ثم Y)، بالدرجات
    Vec3 toEulerDeg() const {
        Quat q = normalized();
        float r12 = 2 * (q.y * q.z - q.w * q.x);
        float r10 = 2 * (q.x * q.y + q.w * q.z);
        float r11 = 1 - 2 * (q.x * q.x + q.z * q.z);
        float r02 = 2 * (q.x * q.z + q.w * q.y);
        float r22 = 1 - 2 * (q.x * q.x + q.y * q.y);
        float sx = -r12;
        sx = sx > 1 ? 1 : (sx < -1 ? -1 : sx);
        float x = std::asin(sx), y, z;
        if (std::fabs(sx) < 0.999999f) {
            y = std::atan2(r02, r22);
            z = std::atan2(r10, r11);
        } else {  // قفل الجمبل
            float r20 = 2 * (q.x * q.z - q.w * q.y);
            float r00 = 1 - 2 * (q.y * q.y + q.z * q.z);
            y = std::atan2(-r20, r00);
            z = 0;
        }
        return {x * kRad2Deg, y * kRad2Deg, z * kRad2Deg};
    }
};

// مصفوفة 4x4 بترتيب الأعمدة (column-major): m[col*4+row]
struct Mat4 {
    float m[16];
    Mat4() { for (int i = 0; i < 16; ++i) m[i] = (i % 5 == 0) ? 1.0f : 0.0f; }

    static Mat4 identity() { return Mat4(); }

    static Mat4 trs(const Vec3& p, const Quat& qin, const Vec3& s) {
        Quat q = qin.normalized();
        float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        Mat4 r;
        r.m[0] = (1 - 2 * (yy + zz)) * s.x; r.m[1] = (2 * (xy + wz)) * s.x;     r.m[2] = (2 * (xz - wy)) * s.x;     r.m[3] = 0;
        r.m[4] = (2 * (xy - wz)) * s.y;     r.m[5] = (1 - 2 * (xx + zz)) * s.y; r.m[6] = (2 * (yz + wx)) * s.y;     r.m[7] = 0;
        r.m[8] = (2 * (xz + wy)) * s.z;     r.m[9] = (2 * (yz - wx)) * s.z;     r.m[10] = (1 - 2 * (xx + yy)) * s.z; r.m[11] = 0;
        r.m[12] = p.x; r.m[13] = p.y; r.m[14] = p.z; r.m[15] = 1;
        return r;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row) {
                float sum = 0;
                for (int k = 0; k < 4; ++k) sum += m[k * 4 + row] * b.m[c * 4 + k];
                r.m[c * 4 + row] = sum;
            }
        return r;
    }

    Vec3 transformVector(const Vec3& v) const {
        return {m[0] * v.x + m[4] * v.y + m[8] * v.z,
                m[1] * v.x + m[5] * v.y + m[9] * v.z,
                m[2] * v.x + m[6] * v.y + m[10] * v.z};
    }

    Vec3 transformPoint(const Vec3& v) const {
        return {m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12],
                m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13],
                m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]};
    }

    // يعيد false إذا كانت المصفوفة غير قابلة للقلب
    bool inverse(Mat4& out) const {
        double inv[16], det;
        const float* a = m;
        inv[0] = a[5]*a[10]*a[15] - a[5]*a[11]*a[14] - a[9]*a[6]*a[15] + a[9]*a[7]*a[14] + a[13]*a[6]*a[11] - a[13]*a[7]*a[10];
        inv[4] = -a[4]*a[10]*a[15] + a[4]*a[11]*a[14] + a[8]*a[6]*a[15] - a[8]*a[7]*a[14] - a[12]*a[6]*a[11] + a[12]*a[7]*a[10];
        inv[8] = a[4]*a[9]*a[15] - a[4]*a[11]*a[13] - a[8]*a[5]*a[15] + a[8]*a[7]*a[13] + a[12]*a[5]*a[11] - a[12]*a[7]*a[9];
        inv[12] = -a[4]*a[9]*a[14] + a[4]*a[10]*a[13] + a[8]*a[5]*a[14] - a[8]*a[6]*a[13] - a[12]*a[5]*a[10] + a[12]*a[6]*a[9];
        inv[1] = -a[1]*a[10]*a[15] + a[1]*a[11]*a[14] + a[9]*a[2]*a[15] - a[9]*a[3]*a[14] - a[13]*a[2]*a[11] + a[13]*a[3]*a[10];
        inv[5] = a[0]*a[10]*a[15] - a[0]*a[11]*a[14] - a[8]*a[2]*a[15] + a[8]*a[3]*a[14] + a[12]*a[2]*a[11] - a[12]*a[3]*a[10];
        inv[9] = -a[0]*a[9]*a[15] + a[0]*a[11]*a[13] + a[8]*a[1]*a[15] - a[8]*a[3]*a[13] - a[12]*a[1]*a[11] + a[12]*a[3]*a[9];
        inv[13] = a[0]*a[9]*a[14] - a[0]*a[10]*a[13] - a[8]*a[1]*a[14] + a[8]*a[2]*a[13] + a[12]*a[1]*a[10] - a[12]*a[2]*a[9];
        inv[2] = a[1]*a[6]*a[15] - a[1]*a[7]*a[14] - a[5]*a[2]*a[15] + a[5]*a[3]*a[14] + a[13]*a[2]*a[7] - a[13]*a[3]*a[6];
        inv[6] = -a[0]*a[6]*a[15] + a[0]*a[7]*a[14] + a[4]*a[2]*a[15] - a[4]*a[3]*a[14] - a[12]*a[2]*a[7] + a[12]*a[3]*a[6];
        inv[10] = a[0]*a[5]*a[15] - a[0]*a[7]*a[13] - a[4]*a[1]*a[15] + a[4]*a[3]*a[13] + a[12]*a[1]*a[7] - a[12]*a[3]*a[5];
        inv[14] = -a[0]*a[5]*a[14] + a[0]*a[6]*a[13] + a[4]*a[1]*a[14] - a[4]*a[2]*a[13] - a[12]*a[1]*a[6] + a[12]*a[2]*a[5];
        inv[3] = -a[1]*a[6]*a[11] + a[1]*a[7]*a[10] + a[5]*a[2]*a[11] - a[5]*a[3]*a[10] - a[9]*a[2]*a[7] + a[9]*a[3]*a[6];
        inv[7] = a[0]*a[6]*a[11] - a[0]*a[7]*a[10] - a[4]*a[2]*a[11] + a[4]*a[3]*a[10] + a[8]*a[2]*a[7] - a[8]*a[3]*a[6];
        inv[11] = -a[0]*a[5]*a[11] + a[0]*a[7]*a[9] + a[4]*a[1]*a[11] - a[4]*a[3]*a[9] - a[8]*a[1]*a[7] + a[8]*a[3]*a[5];
        inv[15] = a[0]*a[5]*a[10] - a[0]*a[6]*a[9] - a[4]*a[1]*a[10] + a[4]*a[2]*a[9] + a[8]*a[1]*a[6] - a[8]*a[2]*a[5];
        det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (std::fabs(det) < 1e-18) return false;
        det = 1.0 / det;
        for (int i = 0; i < 16; ++i) out.m[i] = static_cast<float>(inv[i] * det);
        return true;
    }

    // تفكيك مصفوفة TRS (بدون shear وبمقياس موجب)
    void decompose(Vec3& pos, Quat& rot, Vec3& scale) const {
        pos = {m[12], m[13], m[14]};
        Vec3 c0(m[0], m[1], m[2]), c1(m[4], m[5], m[6]), c2(m[8], m[9], m[10]);
        scale = {c0.length(), c1.length(), c2.length()};
        float sx = scale.x > 1e-12f ? scale.x : 1.0f;
        float sy = scale.y > 1e-12f ? scale.y : 1.0f;
        float sz = scale.z > 1e-12f ? scale.z : 1.0f;
        float r00 = m[0] / sx, r10 = m[1] / sx, r20 = m[2] / sx;
        float r01 = m[4] / sy, r11 = m[5] / sy, r21 = m[6] / sy;
        float r02 = m[8] / sz, r12 = m[9] / sz, r22 = m[10] / sz;
        float tr = r00 + r11 + r22;
        Quat q;
        if (tr > 0) {
            float s = std::sqrt(tr + 1.0f) * 2;
            q = {(r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, s / 4};
        } else if (r00 > r11 && r00 > r22) {
            float s = std::sqrt(1.0f + r00 - r11 - r22) * 2;
            q = {s / 4, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s};
        } else if (r11 > r22) {
            float s = std::sqrt(1.0f + r11 - r00 - r22) * 2;
            q = {(r01 + r10) / s, s / 4, (r12 + r21) / s, (r02 - r20) / s};
        } else {
            float s = std::sqrt(1.0f + r22 - r00 - r11) * 2;
            q = {(r02 + r20) / s, (r12 + r21) / s, s / 4, (r10 - r01) / s};
        }
        rot = q.normalized();
    }
};

}  // namespace hind
