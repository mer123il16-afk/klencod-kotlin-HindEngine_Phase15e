#include "hind/Navigation.h"

#include <algorithm>
#include <cmath>
#include <queue>

namespace hind {

NavGrid::NavGrid(int w, int h, float cell, float ox, float oz) : w_(w), h_(h), cell_(cell), ox_(ox), oz_(oz) {
    valid_ = w >= 1 && h >= 1 && w <= 2048 && h <= 2048 && std::isfinite(cell) && cell > 0 && std::isfinite(ox) && std::isfinite(oz);
    if (valid_) blocked_.assign(static_cast<size_t>(w) * h, 0); else { w_ = h_ = 0; }
}
bool NavGrid::cellOf(float x, float z, int& ix, int& iz) const {
    if (!valid_ || !std::isfinite(x) || !std::isfinite(z)) return false;
    float fx = std::floor((x - ox_) / cell_), fz = std::floor((z - oz_) / cell_);
    if (fx < 0 || fz < 0 || fx >= w_ || fz >= h_) return false;
    ix = static_cast<int>(fx); iz = static_cast<int>(fz); return true;
}
bool NavGrid::blocked(int ix, int iz) const { return ix < 0 || iz < 0 || ix >= w_ || iz >= h_ || blocked_[static_cast<size_t>(iz) * w_ + ix]; }
void NavGrid::setBlocked(int ix, int iz, bool b) { if (valid_ && ix >= 0 && iz >= 0 && ix < w_ && iz < h_) blocked_[static_cast<size_t>(iz) * w_ + ix] = b ? 1 : 0; }
bool NavGrid::isBlockedAt(float x, float z) const { int ix, iz; return !cellOf(x, z, ix, iz) || blocked(ix, iz); }
void NavGrid::blockBox(float minX, float minZ, float maxX, float maxZ) {
    if (!valid_ || !std::isfinite(minX) || !std::isfinite(minZ) || !std::isfinite(maxX) || !std::isfinite(maxZ)) return;
    if (maxX < minX) std::swap(minX, maxX); if (maxZ < minZ) std::swap(minZ, maxZ);
    int x0 = std::max(0, static_cast<int>(std::floor((minX - ox_) / cell_))), x1 = std::min(w_ - 1, static_cast<int>(std::floor((maxX - ox_) / cell_)));
    int z0 = std::max(0, static_cast<int>(std::floor((minZ - oz_) / cell_))), z1 = std::min(h_ - 1, static_cast<int>(std::floor((maxZ - oz_) / cell_)));
    for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) blocked_[static_cast<size_t>(z) * w_ + x] = 1;
}

bool NavGrid::findPath(const Vec3& from, const Vec3& to, std::vector<Vec3>& path) const {
    int sx, sz, tx, tz;
    if (!cellOf(from.x, from.z, sx, sz) || !cellOf(to.x, to.z, tx, tz)) return false;
    if (blocked(sx, sz) || blocked(tx, tz)) return false;
    if (sx == tx && sz == tz) { path.assign(1, to); return true; }
    const size_t N = static_cast<size_t>(w_) * h_;
    std::vector<float> g(N, 1e30f); std::vector<int> prev(N, -1); std::vector<uint8_t> closed(N, 0);
    auto id = [&](int x, int z) { return static_cast<size_t>(z) * w_ + x; };
    auto hfn = [&](int x, int z) { float dx = std::abs(static_cast<float>(x - tx)), dz = std::abs(static_cast<float>(z - tz)); return (dx + dz) + (1.41421356f - 2) * std::min(dx, dz); };
    using QE = std::pair<float, size_t>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> open;
    g[id(sx, sz)] = 0; open.push({hfn(sx, sz), id(sx, sz)});
    bool found = false;
    while (!open.empty()) {
        size_t cur = open.top().second; open.pop();
        if (closed[cur]) continue; closed[cur] = 1;
        int cx = static_cast<int>(cur % w_), cz = static_cast<int>(cur / w_);
        if (cx == tx && cz == tz) { found = true; break; }
        for (int dz = -1; dz <= 1; ++dz) for (int dx = -1; dx <= 1; ++dx) {
            if (!dx && !dz) continue;
            int nx = cx + dx, nz = cz + dz; if (blocked(nx, nz)) continue;
            if (dx && dz && (blocked(cx + dx, cz) || blocked(cx, cz + dz))) continue;   // لا قطع للزوايا
            size_t ni = id(nx, nz); if (closed[ni]) continue;
            float ng = g[cur] + ((dx && dz) ? 1.41421356f : 1.0f);
            if (ng < g[ni]) { g[ni] = ng; prev[ni] = static_cast<int>(cur); open.push({ng + hfn(nx, nz), ni}); }
        }
    }
    if (!found) return false;
    std::vector<Vec3> rev;
    for (int c = static_cast<int>(id(tx, tz)); c != -1; c = prev[static_cast<size_t>(c)]) {
        int cx = c % w_, cz = c / w_; rev.push_back(Vec3(ox_ + (cx + 0.5f) * cell_, 0, oz_ + (cz + 0.5f) * cell_));
    }
    std::reverse(rev.begin(), rev.end());
    rev.front() = from; rev.back() = to; path = std::move(rev); return true;
}

Vec3 steerSeek(const Vec3& pos, const Vec3& target, float speed) {
    Vec3 d(target.x - pos.x, 0, target.z - pos.z); float l = d.length();
    if (!(l > 1e-6f) || !std::isfinite(speed)) return Vec3();
    return d * (speed / l);
}
Vec3 steerArrive(const Vec3& pos, const Vec3& target, float speed, float slow) {
    Vec3 d(target.x - pos.x, 0, target.z - pos.z); float l = d.length();
    if (!(l > 1e-4f) || !std::isfinite(speed)) return Vec3();
    float f = (slow > 0) ? std::min(1.0f, l / slow) : 1.0f;
    return d * (speed * f / l);
}

static float dist2d(const Vec3& a, const Vec3& b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.z - b.z) * (a.z - b.z)); }

Vec3 AiAgent::moveToward(float dt, const Vec3& self, const Vec3& goal) {
    if (!nav_) return steerSeek(self, goal, p_.speed);
    repath_ -= dt;
    bool need = path_.empty() || dist2d(pathGoal_, goal) > 1.0f || repath_ <= 0;
    if (need) {
        std::vector<Vec3> np;
        if (nav_->findPath(self, goal, np)) { path_ = np; idx_ = np.size() > 1 ? 1 : 0; pathGoal_ = goal; }
        else { path_.clear(); return Vec3(); }
        repath_ = 0.5f;
    }
    while (idx_ + 1 < path_.size() && dist2d(self, path_[idx_]) < 0.3f) ++idx_;
    return steerSeek(self, path_[idx_], p_.speed);
}

AiOutput AiAgent::update(float dt, const Vec3& self, bool hasTarget, const Vec3& target) {
    AiOutput o; if (!std::isfinite(dt) || dt < 0 || dt > 10) return o;
    o.valid = true;
    float dT = hasTarget ? dist2d(self, target) : 0;
    switch (state_) {
        case AiState::Idle: if (hasTarget && dT <= p_.sightRange) { state_ = AiState::Chase; path_.clear(); } break;
        case AiState::Chase: case AiState::Attack:
            if (!hasTarget || dT > p_.loseRange) { state_ = AiState::Return; path_.clear(); }
            else state_ = (dT <= p_.attackRange) ? AiState::Attack : AiState::Chase;
            break;
        case AiState::Return:
            if (hasTarget && dT <= p_.sightRange) { state_ = AiState::Chase; path_.clear(); }
            else if (dist2d(self, home_) <= p_.arriveRadius) state_ = AiState::Idle;
            break;
    }
    switch (state_) {
        case AiState::Idle: break;
        case AiState::Chase: o.velocity = moveToward(dt, self, target); break;
        case AiState::Attack: o.attack = true; break;
        case AiState::Return: o.velocity = moveToward(dt, self, home_); break;
    }
    return o;
}

}  // namespace hind
