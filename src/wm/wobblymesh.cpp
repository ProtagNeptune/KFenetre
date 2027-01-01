// SPDX-FileCopyrightText: 2008 Cédric Borgese <cedric.borgese@gmail.com>
// SPDX-License-Identifier: GPL-2.0-or-later
#include "wobblymesh.h"

namespace kfenetre::wm
{

namespace
{
constexpr double kStep = 10; // milliseconds
constexpr double kMaximum = 1000;
constexpr double kStop = 0.5;

struct Level {
    double stiffness;
    double drag;
    double moveFactor;
};
constexpr Level kLevels[] = {{0.15, 0.80, 0.10}, {0.10, 0.85, 0.10}, {0.06, 0.90, 0.10}, {0.03, 0.92, 0.20}, {0.01, 0.97, 0.25}};

double limited(double value)
{
    return std::clamp(value, -kMaximum, kMaximum);
}
} // namespace

WobblyMesh::WobblyMesh(int level)
{
    const Level &l = kLevels[std::clamp(level, 1, 5) - 1];
    m_stiffness = l.stiffness;
    m_drag = l.drag;
    m_moveFactor = l.moveFactor;
}

WobblyMesh::Points WobblyMesh::grid(const Rect &window)
{
    Points points;
    for (int j = 0; j < kSide; ++j) {
        for (int i = 0; i < kSide; ++i) {
            points[std::size_t(j * kSide + i)] = {window.left + window.width() * i / (kSide - 1), window.top + window.height() * j / (kSide - 1)};
        }
    }
    return points;
}

void WobblyMesh::reset(const Rect &window)
{
    m_position = m_before = grid(window);
    m_velocity = {};
    m_time = 0;
    m_held = -1;
    m_holding = false;
    m_moving = false;
}

void WobblyMesh::grab(double x, double y, const Rect &window)
{
    const auto index = [](double part) {
        return std::clamp(int(part * (kSide - 1) + 0.5), 0, kSide - 1);
    };
    const int i = window.width() > 0 ? index((x - window.left) / window.width()) : 0;
    const int j = window.height() > 0 ? index((y - window.top) / window.height()) : 0;
    m_held = j * kSide + i;
    m_holding = true;
}

void WobblyMesh::release()
{
    m_holding = false;
}

bool WobblyMesh::advance(double milliseconds, const Rect &window)
{
    // After a long break there is nothing to catch up with
    m_time += std::clamp(milliseconds, 0.0, 100.0);
    while (m_time >= kStep) {
        m_time -= kStep;
        m_moving = step(window);
    }
    return m_moving || held();
}

bool WobblyMesh::step(const Rect &window)
{
    m_before = m_position;
    const Points origin = grid(window);
    const double width = window.width() / (kSide - 1);
    const double height = window.height() / (kSide - 1);

    Points acceleration;
    for (int j = 0; j < kSide; ++j) {
        for (int i = 0; i < kSide; ++i) {
            const int index = j * kSide + i;
            const Point p = m_position[std::size_t(index)];
            Point sum;
            int count = 0;
            if (index == m_held) {
                sum = {origin[std::size_t(index)].x - p.x, origin[std::size_t(index)].y - p.y};
                count = 1;
            } else {
                // Each spring wants the distance that its two weights have at rest
                const auto spring = [&](int di, int dj) {
                    if (i + di < 0 || i + di >= kSide || j + dj < 0 || j + dj >= kSide) {
                        return;
                    }
                    const Point &n = m_position[std::size_t((j + dj) * kSide + i + di)];
                    sum.x += n.x - p.x - di * width;
                    sum.y += n.y - p.y - dj * height;
                    ++count;
                };
                spring(-1, 0);
                spring(1, 0);
                spring(0, -1);
                spring(0, 1);
            }
            acceleration[std::size_t(index)] = {sum.x * m_stiffness / count, sum.y * m_stiffness / count};
        }
    }
    smooth(acceleration);

    double accelerations = 0;
    for (std::size_t i = 0; i < kCount; ++i) {
        const Point a{limited(acceleration[i].x), limited(acceleration[i].y)};
        m_velocity[i] = {a.x * kStep + m_velocity[i].x * m_drag, a.y * kStep + m_velocity[i].y * m_drag};
        accelerations += std::abs(a.x) + std::abs(a.y);
    }
    smooth(m_velocity);

    double velocities = 0;
    for (std::size_t i = 0; i < kCount; ++i) {
        Point &v = m_velocity[i];
        v = {limited(v.x), limited(v.y)};
        m_position[i].x += v.x * kStep * m_moveFactor;
        m_position[i].y += v.y * kStep * m_moveFactor;
        velocities += std::abs(v.x) + std::abs(v.y);
    }
    return accelerations >= kStop || velocities >= kStop;
}

void WobblyMesh::smooth(Points &points)
{
    Points result;
    for (int j = 0; j < kSide; ++j) {
        for (int i = 0; i < kSide; ++i) {
            Point sum;
            int count = 0;
            for (int y = std::max(0, j - 1); y <= std::min(kSide - 1, j + 1); ++y) {
                for (int x = std::max(0, i - 1); x <= std::min(kSide - 1, i + 1); ++x) {
                    if (x != i || y != j) {
                        sum.x += points[std::size_t(y * kSide + x)].x;
                        sum.y += points[std::size_t(y * kSide + x)].y;
                        ++count;
                    }
                }
            }
            const Point &own = points[std::size_t(j * kSide + i)];
            result[std::size_t(j * kSide + i)] = {(sum.x + count * own.x) / (2 * count), (sum.y + count * own.y) / (2 * count)};
        }
    }
    points = result;
}

WobblyMesh::Point WobblyMesh::at(double u, double v) const
{
    const auto weights = [](double t) {
        return std::array<double, 4>{(1 - t) * (1 - t) * (1 - t), 3 * (1 - t) * (1 - t) * t, 3 * (1 - t) * t * t, t * t * t};
    };
    const std::array<double, 4> wx = weights(u);
    const std::array<double, 4> wy = weights(v);
    const double now = m_time / kStep;
    Point result;
    for (std::size_t j = 0; j < kSide; ++j) {
        for (std::size_t i = 0; i < kSide; ++i) {
            const Point &a = m_before[j * kSide + i];
            const Point &b = m_position[j * kSide + i];
            result.x += wx[i] * wy[j] * (a.x + (b.x - a.x) * now);
            result.y += wx[i] * wy[j] * (a.y + (b.y - a.y) * now);
        }
    }
    return result;
}

WobblyMesh::Affine WobblyMesh::part(double u0, double v0, double u1, double v1, double width, double height) const
{
    const Point p00 = at(u0, v0);
    const Point p10 = at(u1, v0);
    const Point p01 = at(u0, v1);
    const Point p11 = at(u1, v1);
    const double w = (u1 - u0) * width;
    const double h = (v1 - v0) * height;
    Affine r;
    if (w <= 0 || h <= 0) {
        return r;
    }
    // The parallelogram closest to the four corners
    r.a = (p10.x + p11.x - p00.x - p01.x) / (2 * w);
    r.b = (p10.y + p11.y - p00.y - p01.y) / (2 * w);
    r.c = (p01.x + p11.x - p00.x - p10.x) / (2 * h);
    r.d = (p01.y + p11.y - p00.y - p10.y) / (2 * h);
    const double x = (u0 + u1) / 2 * width;
    const double y = (v0 + v1) / 2 * height;
    r.dx = (p00.x + p10.x + p01.x + p11.x) / 4 - r.a * x - r.c * y;
    r.dy = (p00.y + p10.y + p01.y + p11.y) / 4 - r.b * x - r.d * y;
    return r;
}

} // namespace kfenetre::wm
