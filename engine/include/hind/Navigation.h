#pragma once
// الملاحة والذكاء الاصطناعي (المرحلة 11): شبكة ملاحة A* على المستوى XZ، توجيه، وآلة حالات.
#include <cstdint>
#include <vector>

#include "hind/Math.h"

namespace hind {

class NavGrid {
public:
    NavGrid(int w, int h, float cell, float originX, float originZ);
    bool valid() const { return valid_; }
    void setBlocked(int ix, int iz, bool b);
    void blockBox(float minX, float minZ, float maxX, float maxZ);
    bool isBlockedAt(float x, float z) const;   // خارج الشبكة = محجوب
    // مسار 8 اتجاهات دون قطع الزوايا. [from, مراكز الخلايا..., to]؛ الخلية نفسها → [to].
    bool findPath(const Vec3& from, const Vec3& to, std::vector<Vec3>& path) const;
private:
    bool cellOf(float x, float z, int& ix, int& iz) const;
    bool blocked(int ix, int iz) const;
    bool valid_ = false;
    int w_ = 0, h_ = 0;
    float cell_ = 1, ox_ = 0, oz_ = 0;
    std::vector<uint8_t> blocked_;
};

Vec3 steerSeek(const Vec3& pos, const Vec3& target, float speed);                       // على المستوى XZ
Vec3 steerArrive(const Vec3& pos, const Vec3& target, float speed, float slowRadius);

enum class AiState { Idle, Chase, Attack, Return };

struct AiParams {
    float sightRange = 10, attackRange = 2, loseRange = 15, speed = 3, arriveRadius = 0.2f;
};
struct AiOutput { bool valid = false; Vec3 velocity; bool attack = false; };

class AiAgent {
public:
    AiAgent(AiParams p, Vec3 home) : p_(p), home_(home) {}
    void setNav(const NavGrid* g) { nav_ = g; }
    AiState state() const { return state_; }
    AiOutput update(float dt, const Vec3& self, bool hasTarget, const Vec3& target);
private:
    Vec3 moveToward(float dt, const Vec3& self, const Vec3& goal);
    AiParams p_; Vec3 home_; AiState state_ = AiState::Idle;
    const NavGrid* nav_ = nullptr;
    std::vector<Vec3> path_; size_t idx_ = 0; Vec3 pathGoal_; float repath_ = 0;
};

}  // namespace hind
