// geom2d.h — 1.6.9 离散几何族算法底座（header-only，内核与宿主探针共用）
//
// 只放「与对象模型无关」的纯计算：凸包 / 点在多边形内 / 线段相交 /
// 点到线段距 / Delaunay 三角剖分 / Voronoi 单元 / 最小生成树 / 旅行商
// 近似路线。命令分发层（app.cpp）负责取实参、装配 GeoPoint/GeoList/
// GeoPolygon 产物与依随闭包。
//
// 坐标一律世界坐标（double）。退化输入（重复点/共线/点数不足）返回空
// 结果由调用方给文案，不抛异常。
#ifndef DREAMEMBER_GEOM2D_H
#define DREAMEMBER_GEOM2D_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <vector>

namespace dreamember {
namespace geom2d {

struct P2 {
    double x = 0, y = 0;
};

inline double Cross(const P2 &o, const P2 &a, const P2 &b)
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

inline double Dist2(const P2 &a, const P2 &b)
{
    const double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

inline double Dist(const P2 &a, const P2 &b)
{
    return std::sqrt(Dist2(a, b));
}

// 凸包（Andrew 单调链）：返回顶点下标，逆时针；不足 3 点返回全部下标
// （2 点 = 落在线段两端；上游 ConvexHull 对 <3 点不建多边形）。
// 共线点全部剔除（上游 hull 只留拐点）。
inline std::vector<size_t> ConvexHullIdx(const std::vector<P2> &p)
{
    std::vector<size_t> idx;
    const size_t n = p.size();
    if (n < 3) {
        for (size_t i = 0; i < n; ++i) idx.push_back(i);
        return idx;
    }
    std::vector<size_t> ord(n);
    for (size_t i = 0; i < n; ++i) ord[i] = i;
    std::sort(ord.begin(), ord.end(), [&](size_t a, size_t b) {
        if (p[a].x != p[b].x) return p[a].x < p[b].x;
        return p[a].y < p[b].y;
    });
    std::vector<size_t> h(2 * n);
    size_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        while (k >= 2 && Cross(p[h[k - 2]], p[h[k - 1]], p[ord[i]]) <= 0) --k;
        h[k++] = ord[i];
    }
    const size_t lower = k;
    for (size_t i = n - 1; i-- > 0;) {
        while (k > lower && Cross(p[h[k - 2]], p[h[k - 1]], p[ord[i]]) <= 0) --k;
        h[k++] = ord[i];
    }
    h.resize(k > 0 ? k - 1 : 0);   // 末点 = 起点重复
    return h;
}

// 点是否在多边形内部（含边界）。奇偶规则；poly 按序顶点。
inline bool PointInPolygon(const P2 &q, const std::vector<P2> &poly)
{
    const size_t n = poly.size();
    if (n < 3) return false;
    // 边界包含（上游 Inside/ClosestPointRegion 口径：边上算内）
    for (size_t i = 0; i < n; ++i) {
        const P2 &a = poly[i], &b = poly[(i + 1) % n];
        const double cr = Cross(a, b, q);
        if (std::fabs(cr) <= 1e-12
            && q.x >= std::min(a.x, b.x) - 1e-12 && q.x <= std::max(a.x, b.x) + 1e-12
            && q.y >= std::min(a.y, b.y) - 1e-12 && q.y <= std::max(a.y, b.y) + 1e-12) {
            return true;
        }
    }
    bool inside = false;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const P2 &a = poly[i], &b = poly[j];
        if ((a.y > q.y) != (b.y > q.y)) {
            const double xint = a.x + (q.y - a.y) * (b.x - a.x) / (b.y - a.y);
            if (q.x < xint) inside = !inside;
        }
    }
    return inside;
}

inline double PolygonArea(const std::vector<P2> &poly)
{
    double s = 0;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const P2 &a = poly[i], &b = poly[(i + 1) % n];
        s += a.x * b.y - b.x * a.y;
    }
    return 0.5 * s;
}

// 线段相交：返回交点（含端点相接/共线重叠取首个端点）；无交返回 false
inline bool SegIntersect(const P2 &a, const P2 &b, const P2 &c, const P2 &d, P2 &out)
{
    const double d1 = Cross(c, d, a), d2 = Cross(c, d, b);
    const double d3 = Cross(a, b, c), d4 = Cross(a, b, d);
    if (((d1 > 1e-12 && d2 < -1e-12) || (d1 < -1e-12 && d2 > 1e-12))
        && ((d3 > 1e-12 && d4 < -1e-12) || (d3 < -1e-12 && d4 > 1e-12))) {
        const double t = d1 / (d1 - d2);
        out.x = a.x + t * (b.x - a.x);
        out.y = a.y + t * (b.y - a.y);
        return true;
    }
    // 端点相接 / 共线重叠
    auto onSeg = [](const P2 &p, const P2 &u, const P2 &v) {
        return std::fabs(Cross(u, v, p)) <= 1e-12
            && p.x >= std::min(u.x, v.x) - 1e-12 && p.x <= std::max(u.x, v.x) + 1e-12
            && p.y >= std::min(u.y, v.y) - 1e-12 && p.y <= std::max(u.y, v.y) + 1e-12;
    };
    if (onSeg(a, c, d)) { out = a; return true; }
    if (onSeg(b, c, d)) { out = b; return true; }
    if (onSeg(c, a, b)) { out = c; return true; }
    if (onSeg(d, a, b)) { out = d; return true; }
    return false;
}

// 点到线段最短距离（ClosestPointRegion/ShortestDistance 底座）
inline double DistPointSeg(const P2 &q, const P2 &a, const P2 &b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double l2 = dx * dx + dy * dy;
    if (!(l2 > 0)) return Dist(q, a);
    double t = ((q.x - a.x) * dx + (q.y - a.y) * dy) / l2;
    t = std::max(0.0, std::min(1.0, t));
    P2 c{a.x + t * dx, a.y + t * dy};
    return Dist(q, c);
}

// 点到多边形边界最近点（返回最近点坐标）
inline P2 ClosestPointOnPolygon(const P2 &q, const std::vector<P2> &poly)
{
    P2 best = poly.empty() ? q : poly[0];
    double bd = std::numeric_limits<double>::infinity();
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const P2 &a = poly[i], &b = poly[(i + 1) % n];
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double l2 = dx * dx + dy * dy;
        double t = l2 > 0 ? ((q.x - a.x) * dx + (q.y - a.y) * dy) / l2 : 0.0;
        t = std::max(0.0, std::min(1.0, t));
        const P2 c{a.x + t * dx, a.y + t * dy};
        const double d = Dist2(q, c);
        if (d < bd) { bd = d; best = c; }
    }
    return best;
}

// ---- Delaunay（Bowyer-Watson）----
// 三点外心（共线返回 false）
inline bool Circumcenter(const P2 &a, const P2 &b, const P2 &c, P2 &o)
{
    const double d = 2.0 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::fabs(d) < 1e-18) return false;
    const double a2 = a.x * a.x + a.y * a.y;
    const double b2 = b.x * b.x + b.y * b.y;
    const double c2 = c.x * c.x + c.y * c.y;
    o.x = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
    o.y = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
    return true;
}

// 全部点是否共线（<3 点视为共线；上游 allCollinear 口径）
inline bool AllCollinear(const std::vector<P2> &p)
{
    if (p.size() < 3) return true;
    size_t a = 0, b = SIZE_MAX;
    for (size_t i = 1; i < p.size(); ++i) {
        if (Dist2(p[0], p[i]) > 1e-18) { b = i; break; }
    }
    if (b == SIZE_MAX) return true;
    for (size_t i = 1; i < p.size(); ++i) {
        if (std::fabs(Cross(p[a], p[b], p[i])) > 1e-12) return false;
    }
    return true;
}

// Delaunay 边集（去重，线段对）——上游 AlgoDelauneyTriangulation 产物
inline std::vector<std::vector<size_t>> DelaunayTriangles(const std::vector<P2> &raw);

inline std::vector<std::pair<P2, P2>> DelaunaySegments(const std::vector<P2> &p)
{
    std::vector<std::pair<P2, P2>> out;
    auto tris = DelaunayTriangles(p);
    auto same = [](const P2 &u, const P2 &v) { return Dist2(u, v) <= 1e-18; };
    for (const auto &t : tris) {
        const size_t ids[3][2] = {{t[0], t[1]}, {t[1], t[2]}, {t[2], t[0]}};
        for (const auto &e : ids) {
            const P2 &u = p[e[0]], &v = p[e[1]];
            bool dup = false;
            for (const auto &s : out) {
                if ((same(s.first, u) && same(s.second, v))
                    || (same(s.first, v) && same(s.second, u))) { dup = true; break; }
            }
            if (!dup) out.push_back({u, v});
        }
    }
    return out;
}

// Voronoi 边集（线段对）：内部边 = 相邻三角形外心连线；凸包边 = 自外心沿
// 垂直方向外延 rayLen（上游 DelaunayTriangulation.calcVoronoiCell 半平面
// 分支的 500.0 口径）
inline std::vector<std::pair<P2, P2>> VoronoiSegments(const std::vector<P2> &raw,
                                                     double rayLen = 500.0)
{
    std::vector<std::pair<P2, P2>> out;
    // 去重（上游 TreeSet<GPoint2D> 同口径）
    std::vector<P2> p;
    for (const P2 &q : raw) {
        bool dup = false;
        for (const P2 &r : p) if (Dist2(q, r) <= 1e-18) { dup = true; break; }
        if (!dup) p.push_back(q);
    }
    if (p.size() < 3 || AllCollinear(p)) return out;
    auto tris = DelaunayTriangles(p);
    if (tris.empty()) return out;
    std::vector<P2> cc(tris.size());
    for (size_t i = 0; i < tris.size(); ++i) Circumcenter(p[tris[i][0]], p[tris[i][1]], p[tris[i][2]], cc[i]);
    // 有向边 → 所属三角形（按无向键归并）
    struct EdgeRec { size_t a, b; int t1 = -1, t2 = -1; };
    std::vector<EdgeRec> es;
    auto key = [&](size_t u, size_t v, size_t &lo, size_t &hi) {
        lo = std::min(u, v); hi = std::max(u, v);
    };
    for (size_t ti = 0; ti < tris.size(); ++ti) {
        for (int k = 0; k < 3; ++k) {
            size_t lo, hi;
            key(tris[ti][k], tris[ti][(k + 1) % 3], lo, hi);
            bool hit = false;
            for (auto &e : es) {
                if (e.a == lo && e.b == hi) {
                    if (e.t1 < 0) e.t1 = (int)ti; else e.t2 = (int)ti;
                    hit = true;
                    break;
                }
            }
            if (!hit) {
                EdgeRec e;
                e.a = lo; e.b = hi; e.t1 = (int)ti;
                es.push_back(e);
            }
        }
    }
    auto push = [&](const P2 &u, const P2 &v) {
        if (Dist2(u, v) <= 1e-18) return;
        for (const auto &s : out) {
            if ((Dist2(s.first, u) <= 1e-18 && Dist2(s.second, v) <= 1e-18)
                || (Dist2(s.first, v) <= 1e-18 && Dist2(s.second, u) <= 1e-18)) return;
        }
        out.push_back({u, v});
    };
    for (const auto &e : es) {
        if (e.t1 >= 0 && e.t2 >= 0) {
            push(cc[e.t1], cc[e.t2]);
            continue;
        }
        if (e.t1 < 0) continue;
        // 凸包边：外心向「背离第三点」的方向外延
        const auto &t = tris[e.t1];
        size_t third = SIZE_MAX;
        for (int k = 0; k < 3; ++k) {
            if (t[k] != e.a && t[k] != e.b) { third = t[k]; break; }
        }
        if (third == SIZE_MAX) continue;
        const P2 &u = p[e.a], &v = p[e.b];
        double nx = -(v.y - u.y), ny = v.x - u.x;   // 边的法向
        const double nl = std::sqrt(nx * nx + ny * ny);
        if (!(nl > 1e-18)) continue;
        nx /= nl; ny /= nl;
        // 方向判据：外心 + 法向 应背离第三点（与第三点分居中垂线两侧）
        const double dot = (p[third].x - cc[e.t1].x) * nx + (p[third].y - cc[e.t1].y) * ny;
        const double sx = dot > 0 ? -nx : nx, sy = dot > 0 ? -ny : ny;
        push(cc[e.t1], P2{cc[e.t1].x + sx * rayLen, cc[e.t1].y + sy * rayLen});
    }
    return out;
}

// 返回三角形顶点下标（逆时针）。重复点先剔除（保留首个），退化结果空。
inline std::vector<std::vector<size_t>> DelaunayTriangles(const std::vector<P2> &raw)
{
    std::vector<std::vector<size_t>> tris;
    // 去重 + 建映射（重复点共用首个下标）
    std::vector<size_t> map(raw.size());
    std::vector<P2> p;
    for (size_t i = 0; i < raw.size(); ++i) {
        size_t hit = SIZE_MAX;
        for (size_t j = 0; j < p.size(); ++j) {
            if (Dist2(p[j], raw[i]) <= 1e-18) { hit = j; break; }
        }
        if (hit == SIZE_MAX) { p.push_back(raw[i]); map[i] = p.size() - 1; }
        else map[i] = hit;
    }
    const size_t n = p.size();
    if (n < 3) return tris;

    // 超级三角形
    double minx = p[0].x, maxx = p[0].x, miny = p[0].y, maxy = p[0].y;
    for (const P2 &q : p) {
        minx = std::min(minx, q.x); maxx = std::max(maxx, q.x);
        miny = std::min(miny, q.y); maxy = std::max(maxy, q.y);
    }
    const double dx = std::max(maxx - minx, 1e-6), dy = std::max(maxy - miny, 1e-6);
    const double dmax = std::max(dx, dy) * 20.0;
    const P2 mid{(minx + maxx) / 2, (miny + maxy) / 2};
    std::vector<P2> pts = p;
    pts.push_back(P2{mid.x - dmax, mid.y - dmax});
    pts.push_back(P2{mid.x + dmax, mid.y - dmax});
    pts.push_back(P2{mid.x, mid.y + dmax});
    const size_t i0 = n, i1 = n + 1, i2 = n + 2;

    struct Tri { size_t a, b, c; };
    std::vector<Tri> ts{{i0, i1, i2}};

    // 圆的「幂」：>0 在圆外，<0 在圆内（相对 b,c,d 的外接圆）
    auto inCircum = [&](const Tri &t, const P2 &q) {
        const P2 &a = pts[t.a], &b = pts[t.b], &c = pts[t.c];
        const double ax = a.x - q.x, ay = a.y - q.y;
        const double bx = b.x - q.x, by = b.y - q.y;
        const double cx = c.x - q.x, cy = c.y - q.y;
        const double det = (ax * ax + ay * ay) * (bx * cy - cx * by)
                         - (bx * bx + by * by) * (ax * cy - cx * ay)
                         + (cx * cx + cy * cy) * (ax * by - bx * ay);
        const double orient = Cross(a, b, c);
        return orient > 0 ? det > 1e-12 : det < -1e-12;
    };

    for (size_t vi = 0; vi < n; ++vi) {
        std::vector<std::pair<size_t, size_t>> edges;
        std::vector<Tri> keep;
        for (const Tri &t : ts) {
            if (inCircum(t, pts[vi])) {
                edges.push_back({t.a, t.b});
                edges.push_back({t.b, t.c});
                edges.push_back({t.c, t.a});
            } else {
                keep.push_back(t);
            }
        }
        // 只保留出现一次的有向边（出现两次 = 内部边，洞内）
        std::vector<std::pair<size_t, size_t>> boundary;
        for (size_t i = 0; i < edges.size(); ++i) {
            bool shared = false;
            for (size_t j = 0; j < edges.size(); ++j) {
                if (i == j) continue;
                if ((edges[i].first == edges[j].second && edges[i].second == edges[j].first)
                    || (edges[i].first == edges[j].first && edges[i].second == edges[j].second)) {
                    shared = true;
                    break;
                }
            }
            if (!shared) boundary.push_back(edges[i]);
        }
        for (const auto &e : boundary) {
            Tri t{e.first, e.second, vi};
            // 逆时针化
            if (Cross(pts[t.a], pts[t.b], pts[t.c]) < 0) std::swap(t.b, t.c);
            keep.push_back(t);
        }
        ts.swap(keep);
        if (ts.size() > 200000) return {};   // 防御：规模失控直接放弃
    }
    for (const Tri &t : ts) {
        if (t.a >= n || t.b >= n || t.c >= n) continue;
        tris.push_back({t.a, t.b, t.c});
    }
    return tris;
}

// Voronoi：用「矩形域对每条中垂线做半平面裁剪」求每站点单元（O(n²)，
// 上游 Voronoi 亦为逐单元构造；站点数 ≤ 上限时足够快）。
// 单元可能为空（域外站点），由调用方跳过。
inline std::vector<std::vector<P2>> VoronoiCells(const std::vector<P2> &sites,
                                                double minx, double miny,
                                                double maxx, double maxy)
{
    std::vector<std::vector<P2>> cells(sites.size());
    for (size_t i = 0; i < sites.size(); ++i) {
        std::vector<P2> poly{{minx, miny}, {maxx, miny}, {maxx, maxy}, {minx, maxy}};
        for (size_t j = 0; j < sites.size() && !poly.empty(); ++j) {
            if (i == j) continue;
            // |p−si|² ≤ |p−sj|²  →  2(sj−si)·p ≤ |sj|²−|si|²
            const double ax = 2 * (sites[j].x - sites[i].x);
            const double ay = 2 * (sites[j].y - sites[i].y);
            const double b = (sites[j].x * sites[j].x + sites[j].y * sites[j].y)
                           - (sites[i].x * sites[i].x + sites[i].y * sites[i].y);
            const double norm = std::sqrt(ax * ax + ay * ay);
            if (!(norm > 1e-18)) continue;
            // Sutherland-Hodgman 裁剪 a·p ≤ b
            std::vector<P2> out;
            const size_t n = poly.size();
            for (size_t k = 0; k < n; ++k) {
                const P2 &cur = poly[k], &nxt = poly[(k + 1) % n];
                const double fc = ax * cur.x + ay * cur.y - b;
                const double fn = ax * nxt.x + ay * nxt.y - b;
                const bool inc = fc <= 1e-12, inn = fn <= 1e-12;
                if (inc) out.push_back(cur);
                if (inc != inn) {
                    const double t = fc / (fc - fn);
                    out.push_back(P2{cur.x + t * (nxt.x - cur.x), cur.y + t * (nxt.y - cur.y)});
                }
            }
            poly.swap(out);
        }
        cells[i] = poly;
    }
    return cells;
}

// 最小生成树（Kruskal，完全图边按长度升序）：返回端点下标对
inline std::vector<std::pair<size_t, size_t>> MinimumSpanningTree(const std::vector<P2> &p)
{
    std::vector<std::pair<size_t, size_t>> out;
    const size_t n = p.size();
    if (n < 2) return out;
    struct E { size_t a, b; double w; };
    std::vector<E> es;
    es.reserve(n * (n - 1) / 2);
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) es.push_back({i, j, Dist(p[i], p[j])});
    }
    std::sort(es.begin(), es.end(), [](const E &x, const E &y) { return x.w < y.w; });
    std::vector<size_t> dsu(n);
    for (size_t i = 0; i < n; ++i) dsu[i] = i;
    std::function<size_t(size_t)> find = [&](size_t x) {
        while (dsu[x] != x) { dsu[x] = dsu[dsu[x]]; x = dsu[x]; }
        return x;
    };
    for (const E &e : es) {
        const size_t ra = find(e.a), rb = find(e.b);
        if (ra == rb) continue;
        dsu[ra] = rb;
        out.push_back({e.a, e.b});
        if (out.size() + 1 == n) break;
    }
    return out;
}

// 旅行商近似：按输入顺序起手 + 2-opt 改良至局部最优，返回访问顺序下标
// （闭环，不回起点）。上游 TSPSolver 为 FLS（输入顺序起手 + 2-opt + don't
// look bits），此处取同一「输入序 + 2-opt」口径，不引入最近邻重构。
inline std::vector<size_t> TspOrder(const std::vector<P2> &p)
{
    const size_t n = p.size();
    std::vector<size_t> order;
    if (n < 3) return order;
    for (size_t i = 0; i < n; ++i) order.push_back(i);
    // 2-opt（闭环）：反转区间若缩短总长则接受，迭代至稳定（上限防御）
    auto len = [&](size_t a, size_t b) { return Dist(p[a], p[b]); };
    for (int iter = 0; iter < 200; ++iter) {
        bool improved = false;
        for (size_t i = 0; i + 1 < order.size(); ++i) {
            for (size_t j = i + 2; j < order.size(); ++j) {
                const size_t a = order[i], b = order[i + 1];
                const size_t c = order[j], d = order[(j + 1) % order.size()];
                if (i + 1 == j) continue;
                const double before = len(a, b) + len(c, d);
                const double after = len(a, c) + len(b, d);
                if (after + 1e-12 < before) {
                    std::reverse(order.begin() + i + 1, order.begin() + j + 1);
                    improved = true;
                }
            }
        }
        if (!improved) break;
    }
    return order;
}

} // namespace geom2d
} // namespace dreamember
#endif // DREAMEMBER_GEOM2D_H
