// geos.cpp — GeoElement 实现
#include "kernel/geos.h"
#include <cmath>
#include <cstdio>

namespace dreamember {

std::string ColorHex(const GeoColor &c)
{
    char b[8];
    snprintf(b, sizeof(b), "#%02X%02X%02X", c.r & 0xFF, c.g & 0xFF, c.b & 0xFF);
    return std::string(b);
}

std::string FormatNum(double v)
{
    if (!std::isfinite(v)) return "?";
    if (v == 0.0) return "0";   // 归一 −0（度制会话浮点尾差出负零，官方显示 0）
    if (v == floor(v) && fabs(v) < 1e15) {
        char b[40];
        snprintf(b, sizeof(b), "%.0f", v);
        return std::string(b);
    }
    char b[48];
    snprintf(b, sizeof(b), "%.6g", v);
    return std::string(b);
}

std::string LineEqText(double a, double b, double c)
{
    if (fabs(b) > 1e-15) {
        std::string s = "y = " + FormatNum(c / b);
        if (fabs(a) > 1e-15) {
            // y = c/b − (a/b)x：斜率为负时写 " + m·x"（七十三包修双负号），
            // ±1 系数省略数值（GGB 同款）
            const double k = a / b;
            const bool neg = k < 0;
            const double m = neg ? -k : k;
            s += neg ? " + " : " - ";
            s += fabs(m - 1.0) < 1e-12 ? std::string() : FormatNum(m);
            s += "x";
        }
        return s;
    }
    if (fabs(a) > 1e-15) return "x = " + FormatNum(c / a);
    return "未定义";
}

// cmdName 非空时返回 "Cmd(a, b)"
std::string GeoElement::cmdDefText() const
{
    if (cmdName.empty()) return "";
    std::string s = cmdName + "(";
    for (size_t i = 0; i < cmdArgs.size(); ++i) {
        if (i > 0) s += ", ";
        s += cmdArgs[i];
    }
    return s + ")";
}

// ---- GeoPoint ----

void GeoPoint::update()
{
    if (calc) {
        calc(this);
        return;
    }
    // 旧语义兜底：inputs 恰为两个点时按 Midpoint 取中点（1.0.8.1：任一端
    // 为三维点时出三维中点，z 同取均值）
    if (inputs.size() == 2) {
        GeoPoint *p1 = dynamic_cast<GeoPoint *>(inputs[0]);
        GeoPoint *p2 = dynamic_cast<GeoPoint *>(inputs[1]);
        if (p1 && p2) {
            x = 0.5 * (p1->x + p2->x);
            y = 0.5 * (p1->y + p2->y);
            if (p1->is3D || p2->is3D) {
                z = 0.5 * (p1->z + p2->z);
                is3D = true;
            }
        }
    }
}

std::string GeoLocus::valueText() const
{
    // 值列：采样数摘要（曲线本身无闭式方程，GGB 同为图形对象）
    const size_t n = pts.size() / 2;
    return n > 0 ? "轨迹曲线（" + std::to_string(n) + " 采样）" : "轨迹曲线（未定义）";
}

std::string GeoLocus::definitionText() const
{
    return cmdDefText();
}

// 143包 复数 a+bi 文本：b=0 → a；|b|=1 省系数；a=0 纯虚；负 b 用 -
std::string ComplexText(double re, double im)
{
    const std::string a = FormatNum(re);
    if (fabs(im) < 1e-15) return a;
    const bool neg = im < 0;
    const double ai = fabs(im);
    std::string b;
    if (fabs(ai - 1.0) < 1e-15) {
        b = "i";
    } else {
        b = FormatNum(ai) + "i";
    }
    if (fabs(re) < 1e-15) return neg ? "-" + b : b;
    return a + (neg ? "-" : "+") + b;
}

std::string GeoPoint::valueText() const
{
    if (is3D) return "(" + FormatNum(x) + ", " + FormatNum(y) + ", " + FormatNum(z) + ")";
    if (isComplex) return ComplexText(x, y);   // 143包 复数点 a+bi
    return "(" + FormatNum(x) + ", " + FormatNum(y) + ")";
}

std::string GeoPoint::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!src.empty()) return src;   // 148包 表达式复数点定义列

    if (inputs.size() == 2) {
        return "Midpoint(" + inputs[0]->label + ", " + inputs[1]->label + ")";
    }
    if (is3D) return "(" + FormatNum(x) + ", " + FormatNum(y) + ", " + FormatNum(z) + ")";
    return "(" + FormatNum(x) + ", " + FormatNum(y) + ")";
}

// ---- GeoSegment ----

std::string GeoSegment::valueText() const
{
    // 1.0.8.10 含 z：三维线段代数区显示真长（2D 段 dz=0 不变）
    double dx = ex2() - ex1(), dy = ey2() - ey1(), dz = ez2() - ez1();
    return FormatNum(sqrt(dx * dx + dy * dy + dz * dz));
}

std::string GeoSegment::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (p1 && p2) return std::string("Segment(") + p1->label + ", " + p2->label + ")";
    return "Segment";
}

// ---- GeoLine ----

// 从 inputs 推导 ax+by=c。base 可为直线、线段或一次函数图像（上游 允许
// PerpendicularLine(P, f)，f 为 y=kx+m 型函数；上游 里一次函数即直线）。
static bool LineDirFromBase(const GeoElement *base, double &a, double &b)
{
    if (!base) return false;
    if (base->type() == GeoType::Line) {
        const GeoLine *l = static_cast<const GeoLine *>(base);
        a = l->a;
        b = l->b;
        return fabs(a) > 1e-15 || fabs(b) > 1e-15;
    }
    if (base->type() == GeoType::Segment) {
        const GeoSegment *s = static_cast<const GeoSegment *>(base);
        // ex/ey 访问器：像线段（Segment(P, 长度)）p1/p2 为空，裸读崩溃
        a = s->ey1() - s->ey2();
        b = s->ex2() - s->ex1();
        return fabs(a) > 1e-15 || fabs(b) > 1e-15;
    }
    if (base->type() == GeoType::Function) {
        const GeoFunction *f = static_cast<const GeoFunction *>(base);
        double k = 0, m = 0;
        if (f->body.linearCoef(k, m)) {
            // y = k*x + m → -k*x + y = m（a=-k, b=1；k=0 即水平线 y=m 仍成立）
            a = -k;
            b = 1.0;
            return true;
        }
    }
    return false;
}

void GeoLine::update()
{
    if (calc) {
        calc(this);
        return;
    }
    switch (mode) {
    case Mode::TwoPoints:
        if (p1 && p2) {
            a = p1->y - p2->y;
            b = p2->x - p1->x;
            c = a * p1->x + b * p1->y;
            verticalConst = false;
        }
        break;
    case Mode::PerpThrough: {
        // 基准 ax+by=c → 垂直线 b*x - a*y = b*px - a*py
        double ba = 0, bb = 0;
        if (pt && LineDirFromBase(inputs.size() >= 2 ? inputs[1] : base, ba, bb)) {
            a = bb;
            b = -ba;
            c = a * pt->x + b * pt->y;
            verticalConst = false;
        }
        break;
    }
    case Mode::ParallelThrough: {
        // 基准 ax+by=c → 平行线 a*x + b*y = a*px + b*py
        double ba = 0, bb = 0;
        if (pt && LineDirFromBase(inputs.size() >= 2 ? inputs[1] : base, ba, bb)) {
            a = ba;
            b = bb;
            c = a * pt->x + b * pt->y;
            verticalConst = false;
        }
        break;
    }
    case Mode::PerpBisector: {
        // |X-A| = |X-B| → 2(B-A)·X = |B|² - |A|²
        if (p1 && p2) {
            a = p2->x - p1->x;
            b = p2->y - p1->y;
            c = 0.5 * (p2->x * p2->x + p2->y * p2->y - p1->x * p1->x - p1->y * p1->y);
            verticalConst = false;
        }
        break;
    }
    case Mode::AngleBisector: {
        // 内角平分线：单位向量(BA) + 单位向量(BC) 的方向，过顶点
        if (inputs.size() >= 3 && pt) {
            GeoPoint *A = dynamic_cast<GeoPoint *>(inputs[0]);
            GeoPoint *C = dynamic_cast<GeoPoint *>(inputs[2]);
            if (A && C) {
                double d1x = A->x - pt->x, d1y = A->y - pt->y;
                double d2x = C->x - pt->x, d2y = C->y - pt->y;
                double l1 = sqrt(d1x * d1x + d1y * d1y);
                double l2 = sqrt(d2x * d2x + d2y * d2y);
                if (l1 > 1e-15 && l2 > 1e-15) {
                    double ux = d1x / l1 + d2x / l2;
                    double uy = d1y / l1 + d2y / l2;
                    if (fabs(ux) < 1e-12 && fabs(uy) < 1e-12) {
                        ux = -d1y / l1;   // 平角：取垂直方向
                        uy = d1x / l1;
                    }
                    a = uy;
                    b = -ux;
                    c = a * pt->x + b * pt->y;
                    verticalConst = false;
                }
            }
        }
        break;
    }
    case Mode::Fixed:
        break;
    }
}

std::string GeoLine::valueText() const
{
    if (verticalConst) return "x = " + FormatNum(c);
    return LineEqText(a, b, c);
}

std::string GeoLine::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!src.empty()) return src;   // 1.0.8.3 坐标常量线 x=3 / y=3 原文回填
    switch (mode) {
    case Mode::TwoPoints:
        if (p1 && p2) return std::string("Line(") + p1->label + ", " + p2->label + ")";
        break;
    case Mode::PerpThrough:
        if (pt && base) return std::string("PerpendicularLine(") + pt->label + ", " + base->label + ")";
        break;
    case Mode::ParallelThrough:
        if (pt && base) return std::string("Line(") + pt->label + ", " + base->label + ")";
        break;
    default:
        break;
    }
    return valueText();
}

// ---- GeoCircle ----

void GeoCircle::update()
{
    if (calc) {
        calc(this);
        return;
    }
    if (through) {
        double dx = through->x - center->x;
        double dy = through->y - center->y;
        radius = sqrt(dx * dx + dy * dy);
    } else if (radiusNum) {
        radius = radiusNum->value;
    }
}

std::string GeoCircle::valueText() const
{
    return FormatNum(radius);
}

std::string GeoCircle::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (center && through) return std::string("Circle(") + center->label + ", " + through->label + ")";
    if (center && radiusNum) return std::string("Circle(") + center->label + ", " + radiusNum->label + ")";
    if (center) return std::string("Circle(") + center->label + ", " + FormatNum(radius) + ")";
    return "Circle";
}

// ---- GeoConic2（1.2.0.2）----

// 160包 GGB对齐第四批：一般二次系数分类（上游 GeoConicND.classifyConic 口径，
// matrix 序 [A0 A1 A2 A3 A4 A5]，A3/A4/A5 为半系数）。detS=A0·A1−A3²；
// detS≈0 → 抛物线支（λ/特征向量/c → 顶点/p），否则中心支（特征值/中心/β →
// 椭圆·双曲线·空·退化）。分类结果填 ctype 与渲染/属性族共用缓存
//（cx,cy,ux,vx,a,b,e,linEcc,p）；退化/空集 ok=false
void GeoConic2::classifyFromMatrix(const double m[6])
{
    const double A0 = m[0], A1 = m[1], A2 = m[2];
    const double A3 = m[3], A4 = m[4], A5 = m[5];
    kind = 0;
    ctype = -1;
    ok = false;
    cx = cy = ux = uy = vx = vy = 0;
    a = b = e = linEcc = p = 0;
    const double zeroScale = 1e-12 * (fabs(A0) + fabs(A1) + fabs(A3) + 1.0);
    auto isZero = [zeroScale](double v) { return fabs(v) < zeroScale; };
    const double detS = A0 * A1 - A3 * A3;
    if (fabs(detS) < 1e-12 * (fabs(A0 * A1) + fabs(A3 * A3) + 1.0)) {
        // ---- 抛物线支（上游 classifyParabolicConic）----
        double lambda, ex, ey, cX, cY;
        if (isZero(A3)) {
            if (isZero(A0)) {
                if (isZero(A1)) { ctype = 4; return; }   // S 全零：空/二线（上游 handleSzero 简化）
                lambda = A1;
                ex = 1; ey = 0;
                cX = A4; cY = A5;
            } else {
                lambda = A0;
                ex = 0; ey = 1;
                cX = A5; cY = -A4;
            }
        } else {
            lambda = A0 + A1;   // spurS
            const double len = sqrt(A3 * A3 + A0 * A0);
            ex = A3 / len;
            ey = -A0 / len;
            cX = A4 * ex + A5 * ey;
            cY = A5 * ex - A4 * ey;
        }
        if (fabs(cX) < 1e-12 * (fabs(cX) + fabs(cY) + fabs(A2 / (fabs(lambda) + 1e-300)) + 1.0)) {
            ctype = 4; return;   // 退化（上游 doubleLine/parallelLines/empty 简化）
        }
        // 抛物线：顶点 b、p=-c.x/λ、特征向量方向
        const double t2 = cY / lambda;
        const double t1 = (cY * t2 - A2) / (2 * cX);
        cx = ey * t2 + ex * t1;
        cy = ey * t1 - ex * t2;
        double px = -cX / lambda;
        if (px < 0) { ex = -ex; ey = -ey; px = -px; }
        p = px;
        ux = ex; uy = ey;
        vx = -uy; vy = ux;
        linEcc = p / 2;
        e = 1;
        kind = 2;
        ctype = 2;
        ok = true;
        return;
    }
    // ---- 中心支（上游 classifyMidpointConic）----
    double l0, l1, evx, evy;
    if (isZero(A3)) {
        l0 = A0; l1 = A1;
        evx = 1; evy = 0;
    } else {
        const double spurS = A0 + A1;
        const double disc = sqrt(std::max(0.0, spurS * spurS - 4 * detS));
        l0 = (spurS - disc) / 2;
        l1 = (spurS + disc) / 2;
        evx = -A3;
        evy = A0 - l0;
    }
    const double n0 = sqrt(evx * evx + evy * evy);
    if (n0 > 1e-300) { evx /= n0; evy /= n0; }
    cx = (A3 * A5 - A1 * A4) / detS;
    cy = (A3 * A4 - A0 * A5) / detS;
    const double beta = A4 * cx + A5 * cy + A2;
    if (fabs(beta) < 1e-12 * (fabs(beta) + fabs(A2) + 1.0)) {
        ctype = 4; return;   // 退化：点/相交线（上游 singlePoint/intersectingLines 简化）
    }
    double mu0 = -l0 / beta, mu1 = -l1 / beta;
    if (detS < 0) {
        // 双曲线：mu0<0 交换（上游 hyperbola）
        if (mu0 < 0) {
            std::swap(mu0, mu1);
            std::swap(evx, evy);
            evy = -evy;   // 特征向量旋转 90°（上游同款）
        }
        a = sqrt(1.0 / mu0);
        b = sqrt(-1.0 / mu1);
        e = sqrt(a * a + b * b) / a;
        linEcc = sqrt(a * a + b * b);
        kind = 1;
        ctype = 1;
    } else {
        // 椭圆/圆/空（上游 ellipse/empty）
        if (mu0 > 0 && mu1 > 0) {
            if (fabs(mu0 / mu1 - 1.0) < 1e-9) {
                a = b = sqrt(1.0 / mu0);
                e = 0; linEcc = 0;
            } else {
                if (mu0 > mu1) {   // 上游：mu0>mu1 交换让 mu0≤mu1（长轴=小 mu）
                    std::swap(mu0, mu1);
                    std::swap(evx, evy);
                    evy = -evy;
                }
                a = sqrt(1.0 / mu0);
                b = sqrt(1.0 / mu1);
                e = sqrt(a * a - b * b) / a;
                linEcc = sqrt(a * a - b * b);
            }
            kind = 0;
            ctype = 0;
        } else {
            ctype = 3; return;   // 空集（上游 empty）
        }
    }
    ux = evx; uy = evy;
    vx = -uy; vy = ux;
    ok = true;
}

std::string GeoConic2::valueText() const
{
    if (!ok) return "undefined";
    if (kind == 0) return "椭圆 e=" + FormatNum(e);
    if (kind == 1) return "双曲线 e=" + FormatNum(e);
    return "抛物线";
}

std::string GeoConic2::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (kind == 2) {
        std::string f = fImage
            ? "(" + FormatNum(if1x) + ", " + FormatNum(if1y) + ")"
            : (f1 ? f1->label : "?");
        if (dirLine) return "Parabola(" + f + ", " + dirLine->label + ")";
        return "Parabola";
    }
    std::string f1s = fImage
        ? "(" + FormatNum(if1x) + ", " + FormatNum(if1y) + ")"
        : (f1 ? f1->label : "?");
    std::string f2s = fImage
        ? "(" + FormatNum(if2x) + ", " + FormatNum(if2y) + ")"
        : (f2 ? f2->label : "?");
    std::string as;
    if (throughPt) as = throughPt->label;
    else if (aNum) as = aNum->label;
    else as = FormatNum(aParam);
    return std::string(kind == 0 ? "Ellipse(" : "Hyperbola(") + f1s + ", " + f2s + ", " + as + ")";
}

// ---- GeoCurve3（1.2.0.6）----

void GeoCurve3::update()
{
    // 域刷新：t 滑条 min/max 现值（滑条改范围/动画驱动重采样）
    if (tSlider) {
        t0 = tSlider->smin;
        t1 = tSlider->smax;
    }
    ok = t1 > t0 && std::isfinite(t0) && std::isfinite(t1);
    if (!ok) return;
    // 指纹：域端点 + 引用现值（表达式/滑条对象不变则不重采样）
    double fk = t0 * 1e3 + t1 * 1e-3;
    for (const auto &d : refDeps) fk += d.second->value * 7.0;
    if (fabs(fk - fkey) < 1e-12 && !sx.empty()) {
        fkey = fk;
        return;
    }
    fkey = fk;
    const int N = 192;
    sx.clear();
    sy.clear();
    sz.clear();
    sx.reserve(N + 1);
    sy.reserve(N + 1);
    sz.reserve(N + 1);
    for (int i = 0; i <= N; ++i) {
        const double t = t0 + (t1 - t0) * i / N;
        double ox = 0, oy = 0, oz = 0;
        evalT(t, ox, oy, oz);
        if (!std::isfinite(ox) || !std::isfinite(oy) || !std::isfinite(oz)) {
            ok = false;   // 未定义区：整体不渲染（上游 曲线断口语义简化）
            return;
        }
        sx.push_back(ox);
        sy.push_back(oy);
        sz.push_back(oz);
    }
}

std::string GeoCurve3::valueText() const
{
    return ok ? "空间曲线" : "undefined";
}

std::string GeoCurve3::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    return "Curve(" + srcX + ", " + srcY + ", " + srcZ + ", " + tName + ")";
}

// ---- GeoFunction ----

// 1.5.5 函数体引用求值：数值 Ref 按现值、UserCall 按现定义解析（滑条
// 随动/复合函数）。无依赖走原直评路径（含 156包 复函数 z→x 绑定）
double GeoFunction::evalAt(double x) const
{
    if (alt) return alt(x);
    if (refDeps.empty() && fnDeps.empty()) {
        return isCx ? body.eval(x, x) : body.eval(x);
    }
    auto res = [this](const std::string &nm) -> double {
        for (const auto &d : refDeps) {
            if (d.first == nm) return d.second->value;
        }
        return NAN;
    };
    auto fna = [this](const std::string &nm, double v) -> double {
        for (const auto &d : fnDeps) {
            if (d.first == nm) return d.second->evalAt(v);
        }
        return NAN;
    };
    return body.evalResolved(x, res, fna);
}

std::string GeoFunction::valueText() const
{
    if (ineqOp || !ineqChain.empty() || !ineqDNF.empty()) return src;   // 不等式：值列/定义列即原文（可回填重定义）
    if (isCx) return label + "(z) = " + src;   // 156包 复函数
    return label + "(x) = " + src;
}

std::string GeoFunction::definitionText() const
{
    if (ineqOp || !ineqChain.empty() || !ineqDNF.empty()) return src;
    if (isCx) return label + "(z) = " + src;   // 156包 复函数（可回填重定义）
    return label + "(x) = " + src;
}

// 156包 复函数复域求值：z 形参绑定实参；体内 i 在求值期固定 (0,1)
//（定义期放行的唯一引用）。求值失败或非有限返回 false
bool GeoFunction::evalCxAt(const CxVal &arg, CxVal &out) const
{
    if (!isCx || body.empty()) return false;
    // 体内 i 为定义期放行的唯一引用，求值期固定 (0,1)
    auto res = [](const std::string &nm, CxVal &o) {
        if (nm == "i") { o = CxVal{0.0, 1.0}; return true; }
        return false;
    };
    CxVal v;
    if (!body.evalCxP(res, arg, v)) return false;
    if (!std::isfinite(v.re) || !std::isfinite(v.im)) return false;
    out = v;
    return true;
}

// ---- 158包 GeoImage ----

std::string GeoImage::valueText() const
{
    return "图片 " + FormatNum(w) + "×" + FormatNum(h);
}

std::string GeoImage::definitionText() const
{
    std::string args;
    for (size_t i = 0; i < cmdArgs.size(); ++i) {
        args += (i > 0 ? ", " : "") + cmdArgs[i];
    }
    return label + "=Image(" + args + ")";
}

// ---- GeoRay ----

std::string GeoRay::valueText() const
{
    if (!image && (!p1 || !p2)) return "Ray";
    double a = ey1() - ey2(), b = ex2() - ex1();
    double c = a * ex1() + b * ey1();
    return LineEqText(a, b, c);
}

std::string GeoRay::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!image && p1 && p2) return std::string("Ray(") + p1->label + ", " + p2->label + ")";
    return "Ray";
}

// ---- GeoVector ----

std::string GeoVector::valueText() const
{
    if (!image && (!p1 || !p2)) return "Vector";
    // 1.1.3.15：3D 向量值列补 z 分量（此前只显示 (x,y)）
    if ((p1 && p1->is3D) || (p2 && p2->is3D)) {
        return "(" + FormatNum(ex2() - ex1()) + ", " + FormatNum(ey2() - ey1())
            + ", " + FormatNum(ez2() - ez1()) + ")";
    }
    return "(" + FormatNum(ex2() - ex1()) + ", " + FormatNum(ey2() - ey1()) + ")";
}

std::string GeoVector::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!image && p1 && p2) return std::string("Vector(") + p1->label + ", " + p2->label + ")";
    return "Vector";
}

// ---- GeoList ----

// 值列：{a, b, c}；超 10 个元素截断（值列只作预览，完整数据仍参与计算）
static std::string ListBraceText(const std::vector<double> &v, size_t maxShow)
{
    std::string s = "{";
    for (size_t i = 0; i < v.size() && i < maxShow; ++i) {
        if (i > 0) s += ", ";
        s += FormatNum(v[i]);
    }
    if (v.size() > maxShow) s += ", …";
    s += "}";
    return s;
}

std::string GeoList::valueText() const
{
    // 1.0.6.3 图表列表：值列给形态摘要（数据本体画在画布上，行列出条数）
    if (!chart.empty()) {
        const size_t n = chart == "box" ? 5 : values.size();
        const char *cn = chart == "bar"     ? "柱状图"
                       : chart == "hist"    ? "直方图"
                       : chart == "line"    ? "折线图"
                       : chart == "scatter" ? "散点图"
                       : chart == "box"     ? "箱线图"
                       : chart == "pie"     ? "饼图"
                       : chart == "step"    ? "阶梯图"
                       : chart == "stick"   ? "竖线图"
                                           : "茎叶图";
        return std::string(cn) + "（" + std::to_string(n)
             + (chart == "hist" ? " 组）" : chart == "box" ? " 数概括）" : " 条）");
    }
    // 1.0.7.3 点列表：{(1, 2), (3, 4)}（最多 10 项，余略）
    if (!points.empty()) {
        std::string s = "{";
        for (size_t i = 0; i < points.size() && i < 10; ++i) {
            if (i > 0) s += ", ";
            s += "(" + FormatNum(points[i].first) + ", " + FormatNum(points[i].second) + ")";
        }
        if (points.size() > 10) s += ", …";
        return s + "}";
    }
    // 1.6.9 子批四：线段标签列表 {s1, s2, …}（先于 values.empty()）
    if (!segRefs.empty()) {
        std::string s = "{";
        for (size_t i = 0; i < segRefs.size() && i < 10; ++i) {
            if (i > 0) s += ", ";
            s += segRefs[i];
        }
        if (segRefs.size() > 10) s += ", …";
        return s + "}";
    }
    // 1.5.10 修复包 Split 文本列表：{"a", "b", "c"}（GGB 文本列表口径；
    // 必须先于 values.empty()——文本列表 values 恒空）
    if (!textParts.empty()) {
        std::string s = "{";
        for (size_t i = 0; i < textParts.size() && i < 10; ++i) {
            if (i > 0) s += ", ";
            s += "\"" + textParts[i] + "\"";
        }
        if (textParts.size() > 10) s += ", …";
        return s + "}";
    }
    if (values.empty()) return "{}";
    // 1.5.7 Solve 符号解：{x=−2, x=2}（GGB 官方口径；solveVar 由 Solve
    // 命令写入，重定义/深拷随迁）
    if (!solveVar.empty()) {
        std::string s = "{";
        for (size_t i = 0; i < values.size() && i < 10; ++i) {
            if (i > 0) s += ", ";
            s += solveVar + "=" + FormatNum(values[i]);
        }
        if (values.size() > 10) s += ", …";
        return s + "}";
    }
    // 1.5.5 嵌套列表：按元素序渲染——values 是「自身数值元素 + 子列表扁平
    // 值」按 subPos 位次的拼接，游标 walk 逐段还原元素序；子列表递归本函数
    //（矩阵子呈 {{…},{…}} 行串），数值子呈 {a, b}
    if (!subs.empty()) {
        std::string s = "{";
        size_t vi = 0;            // values 游标（跳过子列表扁平段）
        size_t ownOut = 0;        // 已输出的自身数值元素数（对齐 subPos）
        int emitted = 0;          // 已输出元素数（>10 截断，GGB 口径）
        bool trunc = false;
        auto emitSep = [&]() {
            if (emitted > 0) s += ", ";
            ++emitted;
        };
        for (size_t k = 0; k < subs.size() && !trunc; ++k) {
            while (ownOut < subPos[k] && vi < values.size()) {
                if (emitted >= 10) { trunc = true; break; }
                emitSep();
                s += FormatNum(values[vi++]);
                ++ownOut;
            }
            if (trunc) break;
            if (emitted >= 10) { trunc = true; break; }
            emitSep();
            s += subs[k]->valueText();
            vi += subs[k]->values.size();   // 跳过该子的扁平段
        }
        while (!trunc && vi < values.size()) {
            if (emitted >= 10) { trunc = true; break; }
            emitSep();
            s += FormatNum(values[vi++]);
        }
        if (trunc) s += ", …";
        return s + "}";
    }
    if (isMatrix) {
        // 矩阵按行拆行显示（{{1,2},{3,4}} → 两行花括号串）；GGB 用 LaTeX
        // 矩阵排版，文本代数区用行串等价呈现
        std::string s = "{";
        for (int r = 0; r < mrows; ++r) {
            if (r > 0) s += ", ";
            s += "{";
            for (int c = 0; c < mcols; ++c) {
                if (c > 0) s += ", ";
                s += FormatNum(values[(size_t)r * mcols + c]);
            }
            s += "}";
        }
        return s + "}";
    }
    return ListBraceText(values, 10);
}

std::string GeoList::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    // 七十三包：依随表达式矩阵（C=A+B）定义列带标签，重定义输入框可直达
    //（GeoNumeric 依随式同款）；自由列表仍回原花括号文本
    if (calc && !src.empty()) return label + " = " + src;
    if (!src.empty()) return src;
    return valueText();
}

// ---- GeoPolygon ----

std::string GeoPolygon::valueText() const
{
    // 1.0.8.2 三维多边形：Newell 叉积和面积（|Σ p_i × p_{i+1}| / 2），
    // 顶点全 z=0 时与鞋带公式同值
    if (is3D) {
        double ax = 0, ay = 0, az = 0;
        const size_t n = n3();
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            const double pxv = v3x(i), pyv = v3y(i), pzv = v3z(i);
            ax += pyv * v3z(j) - pzv * v3y(j);
            ay += pzv * v3x(j) - pxv * v3z(j);
            az += pxv * v3y(j) - pyv * v3x(j);
        }
        return FormatNum(sqrt(ax * ax + ay * ay + az * az) / 2.0);
    }
    // 鞋带公式面积（绝对值）
    double area = 0;
    if (image) {
        for (size_t i = 0; i < ivx.size(); ++i) {
            size_t j = (i + 1) % ivx.size();
            area += ivx[i] * ivy[j] - ivx[j] * ivy[i];
        }
    } else {
        for (size_t i = 0; i < verts.size(); ++i) {
            size_t j = (i + 1) % verts.size();
            area += verts[i]->x * verts[j]->y - verts[j]->x * verts[i]->y;
        }
    }
    return FormatNum(fabs(area) / 2.0);
}

std::string GeoPolygon::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!verts.empty()) {
        std::string s = "Polygon(";
        for (size_t i = 0; i < verts.size(); ++i) {
            if (i > 0) s += ", ";
            s += verts[i]->label;
        }
        return s + ")";
    }
    return "Polygon";
}

// ---- 1.0.8.1 三维对象族 ----

std::string GeoSurface::valueText() const
{
    if (parametric) {
        // 参数曲面值列：分量原文（GGB 代数区同位显示分量式）
        return "(" + ex.text() + ", " + ey.text() + ", " + ez.text() + ")";
    }
    return "z = " + src;
}

std::string GeoSurface::definitionText() const
{
    if (!cmdName.empty()) return cmdDefText();
    if (parametric) return label + " = Surface(" + ex.text() + ", " + ey.text()
        + ", " + ez.text() + ", " + uName + ", " + vName + ")";
    return label + "(x, y) = " + src;
}

// ax+by+cz=d 展示（1.0.8.2；零系数跳过、±1 省略数值，全零写 "0 = d"）
std::string PlaneEqText(double a, double b, double c, double d)
{
    const char *names[3] = { "x", "y", "z" };
    const double co[3] = { a, b, c };
    std::string lhs;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(co[i]) < 1e-12) continue;
        const double ab = std::fabs(co[i]);
        const bool unit = ab - 1.0 < 1e-12;
        if (lhs.empty()) {
            lhs = (co[i] < 0 ? std::string("-") : std::string())
                + (unit ? std::string(names[i]) : FormatNum(ab) + names[i]);
        } else {
            lhs += co[i] > 0 ? " + " : " - ";
            lhs += unit ? std::string(names[i]) : FormatNum(ab) + names[i];
        }
    }
    if (lhs.empty()) lhs = "0";
    return lhs + " = " + FormatNum(d);
}

std::string GeoPlane::valueText() const
{
    if (std::fabs(a) < 1e-12 && std::fabs(b) < 1e-12 && std::fabs(c) < 1e-12) {
        return "未定义";
    }
    return PlaneEqText(a, b, c, d);
}

std::string GeoPlane::definitionText() const
{
    std::string dc = cmdDefText();
    if (!dc.empty()) return dc;
    return src.empty() ? "Plane" : src;
}

std::string GeoCircle3::valueText() const
{
    if (!defined()) return "未定义";
    return "圆心 (" + FormatNum(cx) + ", " + FormatNum(cy) + ", "
         + FormatNum(cz) + ")，半径 " + FormatNum(r);
}

std::string GeoCircle3::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Circle3" : d;
}

std::string GeoConic3::valueText() const
{
    // 1.1.0.1 圆=Circle3 口径；椭圆=中心+长短半轴（参数化奇异值，闭式
    // 长轴 R/|cos∠(法,轴)| 短轴 R）；平行直线=条数口径
    if (!defined()) return "未定义";
    if (kind == 2) return tangent ? "一条直线（切线）" : "两条平行直线";
    if (kind == 3) return "抛物线";
    if (kind == 4) return "双曲线";
    if (kind == 5) {
        // 1.1.0.7① 过顶点退化：方向零向量 → 仅顶点单点；否则按条数口径
        const double un = sqrt(ux * ux + uy * uy + uz * uz);
        const double vn = sqrt(vx * vx + vy * vy + vz * vz);
        if (!(un > 1e-12) && !(vn > 1e-12)) return "顶点（单点）";
        return tangent ? "一条直线（切线）" : "两条相交直线（过顶点）";
    }
    const double gu = ux * ux + uy * uy + uz * uz;
    const double gv = vx * vx + vy * vy + vz * vz;
    const double guv = ux * vx + uy * vy + uz * vz;
    const double tr = gu + gv;
    const double disc = sqrt(std::max(0.0, tr * tr / 4.0
                                        - (gu * gv - guv * guv)));
    const double sa = sqrt(tr / 2.0 + disc), sb = sqrt(tr / 2.0 - disc);
    if (kind == 0) {
        return "圆心 (" + FormatNum(cx) + ", " + FormatNum(cy) + ", "
             + FormatNum(cz) + ")，半径 " + FormatNum(sa);
    }
    return "中心 (" + FormatNum(cx) + ", " + FormatNum(cy) + ", "
         + FormatNum(cz) + ")，长半轴 " + FormatNum(sa) + "，短半轴 "
         + FormatNum(sb);
}

std::string GeoConic3::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Conic3" : d;
}

double GeoSolid::volume() const
{
    const size_t n = vx.size();
    if (n == 0 || faces.empty() || !defined()) return NAN;
    // 实体质心（外向定向参考）
    double gx = 0, gy = 0, gz = 0;
    for (size_t i = 0; i < n; ++i) {
        gx += vx[i];
        gy += vy[i];
        gz += vz[i];
    }
    gx /= n;
    gy /= n;
    gz /= n;
    // 散度定理：逐面扇形三角 (1/6)·v0·(v1×v2) 求和；Newell 法向与
    // 「面质心−实体质心」反向时整面取负（凸体逐面外向定向，环绕自纠）
    double vol = 0;
    for (const auto &f : faces) {
        const size_t m = f.size();
        if (m < 3) return NAN;
        double ax = 0, ay = 0, az = 0, cx = 0, cy = 0, cz = 0;
        for (size_t i = 0; i < m; ++i) {
            const int a = f[i], b = f[(i + 1) % m];
            ax += vy[a] * vz[b] - vz[a] * vy[b];
            ay += vz[a] * vx[b] - vx[a] * vz[b];
            az += vx[a] * vy[b] - vy[a] * vx[b];
            cx += vx[a];
            cy += vy[a];
            cz += vz[a];
        }
        cx /= m;
        cy /= m;
        cz /= m;
        const double sgn = (ax * (cx - gx) + ay * (cy - gy)
                            + az * (cz - gz)) >= 0.0 ? 1.0 : -1.0;
        for (size_t i = 1; i + 1 < m; ++i) {
            const int p = f[0], q = f[i], r = f[i + 1];
            vol += sgn * (vx[p] * (vy[q] * vz[r] - vz[q] * vy[r])
                          + vy[p] * (vz[q] * vx[r] - vx[q] * vz[r])
                          + vz[p] * (vx[q] * vy[r] - vy[q] * vx[r]));
        }
    }
    return fabs(vol) / 6.0;
}

std::string GeoSolid::valueText() const
{
    if (!defined()) return "未定义";
    if (openSurface) return "旋转面";
    return "体积 " + FormatNum(volume());
}

std::string GeoSolid::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Solid" : d;
}

std::string GeoCone::valueText() const
{
    // 与圆柱同口径：r=底半径，h=顶点到底心现值
    double r = radiusNum ? radiusNum->value : radius;
    double h = sqrt(pow(bcx() - avx(), 2.0) + pow(bcy() - avy(), 2.0)
                    + pow(bcz() - avz(), 2.0));
    return "r=" + FormatNum(r) + "，h=" + FormatNum(h);
}

std::string GeoCone::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Cone" : d;
}

std::string GeoSphere::valueText() const
{
    double r = radius;
    if (radiusNum) r = radiusNum->value;
    else if (through) {
        const double dx = through->x - ccx();
        const double dy = through->y - ccy();
        const double dz = through->z - ccz();
        r = sqrt(dx * dx + dy * dy + dz * dz);
    }
    return "x² + y² + z² = " + FormatNum(r * r)
         + "（半径 " + FormatNum(r) + "）";
}

std::string GeoSphere::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Sphere" : d;
}

std::string GeoCylinder::valueText() const
{
    double r = radiusNum ? radiusNum->value : radius;
    // 1.1.0.2 h 随顶底心现值（字面量顶心形式的 height 字段不更新——
    // 1.0.8.6 起；访问器口径与渲染一致，各形式 tcz() 回退均自洽）
    double h = heightNum
                   ? heightNum->value
                   : sqrt(pow(tcx() - bcx(), 2.0) + pow(tcy() - bcy(), 2.0)
                          + pow(tcz() - bcz(), 2.0));
    return "r=" + FormatNum(r) + "，h=" + FormatNum(h);
}

std::string GeoCylinder::definitionText() const
{
    std::string d = cmdDefText();
    return d.empty() ? "Cylinder" : d;
}

std::string GeoLine3::valueText() const
{
    if (!image && (!p1 || !p2)) return "直线";
    if (image && (!std::isfinite(ix1) || !std::isfinite(ix2))) return "未定义";
    const double dx = ex2() - ex1(), dy = ey2() - ey1(), dz = ez2() - ez1();
    return "X = (" + FormatNum(ex1()) + ", " + FormatNum(ey1()) + ", "
         + FormatNum(ez1()) + ") + t·(" + FormatNum(dx) + ", "
         + FormatNum(dy) + ", " + FormatNum(dz) + ")";
}

std::string GeoLine3::definitionText() const
{
    std::string d = cmdDefText();
    if (!d.empty()) return d;
    if (!image && p1 && p2) return std::string("Line(") + p1->label + ", " + p2->label + ")";
    return "Line";
}

} // namespace dreamember
