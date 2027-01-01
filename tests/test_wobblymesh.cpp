// SPDX-License-Identifier: GPL-2.0-or-later
#include "check.h"
#include "wobblymesh.h"

using namespace kfenetre::wm;

namespace
{
constexpr Rect kStart{100, 50, 900, 650};

bool near(double a, double b, double by)
{
    return std::abs(a - b) <= by;
}

/// The largest distance between the picture and its window
double distance(const WobblyMesh &mesh, const Rect &window)
{
    double most = 0;
    for (const double u : {0.0, 0.3, 0.5, 1.0}) {
        for (const double v : {0.0, 0.5, 0.8, 1.0}) {
            const WobblyMesh::Point p = mesh.at(u, v);
            most = std::max({most, std::abs(p.x - window.left - u * window.width()), std::abs(p.y - window.top - v * window.height())});
        }
    }
    return most;
}
} // namespace

int main()
{
    for (const int level : {1, 2, 3, 4, 5}) {
        WobblyMesh mesh(level);
        mesh.reset(kStart);
        CHECK(distance(mesh, kStart) < 0.001);
        CHECK(!mesh.advance(100, kStart)); // nothing holds it and nothing moves

        // Held near its top edge and moved to the right by 400 pixels
        mesh.grab(500, 60, kStart);
        Rect window = kStart;
        double most = 0;
        for (int i = 0; i < 40; ++i) {
            window = window.movedTo(window.left + 10, window.top);
            CHECK(mesh.advance(16.7, window));
            most = std::max(most, distance(mesh, window));
        }
        CHECK(most > 5); // it bends
        CHECK(mesh.at(0.5, 1).x < mesh.at(0.5, 0).x); // the bottom comes later
        CHECK(mesh.at(0.5, 0.5).x > kStart.centerX()); // but it comes

        // Parts next to each other fit, also while it is bent
        const double width = window.width();
        const double height = window.height();
        const WobblyMesh::Affine a = mesh.part(0.4, 0.4, 0.5, 0.5, width, height);
        const WobblyMesh::Affine b = mesh.part(0.5, 0.4, 0.6, 0.5, width, height);
        for (const double v : {0.4, 0.5}) {
            const double x = 0.5 * width;
            const double y = v * height;
            CHECK(near(a.a * x + a.c * y + a.dx, b.a * x + b.c * y + b.dx, 1.5) && near(a.b * x + a.d * y + a.dy, b.b * x + b.d * y + b.dy, 1.5));
        }

        // It always comes to rest, exactly over the window
        mesh.release();
        int steps = 0;
        while (mesh.advance(16.7, window) && steps < 2000) {
            ++steps;
        }
        CHECK(steps > 5 && steps < 2000);
    }

    // What the user holds stays with the window; the rest ends where the window is, as with KWin
    WobblyMesh mesh;
    mesh.reset(kStart);
    mesh.grab(500, 60, kStart);
    const Rect moved = kStart.movedTo(300, 200);
    for (int i = 0; i < 400; ++i) {
        mesh.advance(10, moved);
    }
    CHECK(distance(mesh, moved) < 2);
    mesh.release(); // the place where it was held still pulls it to the window
    const Rect last = moved.movedTo(600, 20);
    while (mesh.advance(10, last)) {
    }
    CHECK(distance(mesh, last) < 3);

    // At rest, a part is only moved
    mesh.reset(moved);
    const WobblyMesh::Affine rest = mesh.part(0.25, 0.25, 0.5, 0.5, moved.width(), moved.height());
    CHECK(near(rest.a, 1, 1e-9) && near(rest.d, 1, 1e-9) && near(rest.b, 0, 1e-9) && near(rest.c, 0, 1e-9) && near(rest.dx, 300, 1e-6) && near(rest.dy, 200, 1e-6));

    // A long break, or a size of nothing, does no harm
    mesh.advance(1e9, moved);
    mesh.grab(0, 0, {});
    CHECK(mesh.held());
    return kfResult();
}
