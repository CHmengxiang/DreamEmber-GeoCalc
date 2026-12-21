// geos.h — GeoElement 基础类族（点/线段/直线/射线/向量/圆/多边形/函数/数值/角）
#ifndef DREAMEMBER_KERNEL_GEOS_H
#define DREAMEMBER_KERNEL_GEOS_H

#include <cmath>
#include <functional>
#include <string>
#include <vector>
#include "kernel/expr.h"
#include "kernel/view.h"

namespace dreamember {

enum class GeoType { Point, Segment, Line, Ray, Vector, Circle, Conic2, Polygon, Function, Numeric, Angle, List, Text,
                     Surface, Sphere, Cylinder, Line3, Plane, Circle3, Conic3, Cone, Solid, Curve3, Locus, Image,
                     Sector, Spline, BezierCurve, Boolean, Button, InputBox };

struct GeoColor {
    int r = 0, g = 0, b = 0;
};

// Integral 填充状态（GeoNumeric 持有 shared_ptr：calc 重算与渲染读同一份，
// redefine 后新旧对象经拷贝共享，滑动条驱动的边界变化两边同步）
class GeoNumeric;
class GeoFunction;
struct GeoFillState {
    GeoFunction *fn = nullptr;
    double a = 0, b = 0;
    bool on = false;
};

std::string ColorHex(const GeoColor &c);
std::string FormatNum(double v);
// 143包 复数显示 a+bi：b=0 → a；b=±1 省系数；a=0 纯虚；负 b 用 -
std::string ComplexText(double re, double im);
// ax+by=c 的展示文本（y = ... 优先；b≈0 时 x = ...）
std::string LineEqText(double a, double b, double c);
// ax+by+cz=d 的展示文本（1.0.8.2 平面：零系数跳过、±1 省略数值，全零写 "0 = d"）
std::string PlaneEqText(double a, double b, double c, double d);

// 基类：标签/可见性/颜色/线宽 + 依赖重算接口。
// inputs：依赖的前置对象（创建时填写；构造序即拓扑序，重算按构造序单遍 update，
// 级联删除也以它为依据——上游 construction list 的最小等价物）。
// 线宽：实际渲染宽度 = lineThickness / 3（真机反馈调细），默认 5。
// N5：cmdName/cmdArgs/cmdIndex 记录创建命令原文，供 .ggb 保存重放与代数区定义列。
class GeoElement {
public:
    explicit GeoElement(GeoType t) : type_(t) {}
    virtual ~GeoElement() = default;

    GeoType type() const { return type_; }
    std::string label;
    bool visible = true;
    bool selected = false;   // 画布选中特效（代数区点行/长按菜单联动；不入 .ggb）
    GeoColor color{0, 0, 0};
    int lineThickness = 5;
    std::vector<GeoElement *> inputs;

    std::string cmdName;               // 创建命令名（"Midpoint"/"Intersect"/...；自由对象为空）
    std::vector<std::string> cmdArgs;  // 命令参数（label 或字面量）
    int cmdIndex = 0;                  // 多输出命令中的序号（Intersect/Tangent 第 n 个，0 起）
    // 173包 层序：渲染按 layer 稳定排序（同层保持构造序），大者后画在上
    // 层。默认 0；图片长按菜单置顶/置底走 setProp("layer")。XML <layer> 往返
    int layer = 0;
    // 1.1.3.11 三维变换像标记（image 线段/射线/向量端点为空，is3D 探测
    // 失效——2D 渲染/拾取按此跳绘，避免 3D 像投影进 2D 视图）
    bool lives3D = false;
    // 1.6.8 子批四 样式/脚本族（上游 GeoElement 同名属性子集）
    bool fixed = false;          // SetFixed：拖动/滑动条拒绝（XML <fixed val>）
    bool labelVisible = true;    // ShowLabel（XML <show label="…">）
    int labelMode = 0;           // SetLabelMode：0 名称 1 名称+值 2 值 3 标题
    std::string caption;         // SetCaption（labelMode=3 时显示；XML <caption val>）
    int lineStyleType = 0;       // SetLineStyle 索引：0 实线 1 长虚 2 短虚 3 点线
                                 // 4 点划（XML <lineStyle type>；渲染走内核几何
                                 // 切段 MultiSeg，帧协议不变）
    int lineOpacity = 100;       // SetLineOpacity 0..100（<100 时描边色转 rgba）
    int deco = 0;                // SetDecoration：角/线段装饰形（0..4；本内核渲染
                                 // 暂无装饰形，仅存档往返）
    int tooltipMode = 0;          // SetTooltipMode（本内核无悬浮提示 UI，仅存档）
    std::string fillImage;       // SetImage：可填充对象的填充图片 mediaName
                                 //（本内核填充仍为平色，仅存档往返）
    // SetDynamicColor 分量表达式（0..255；空=无。recomputeAll 尾部经 Expr
    // 求值回写 color——引用按 label 现查，无悬垂）。dynA（0..1）回写
    // lineOpacity 百分比
    std::string dynR, dynG, dynB, dynA;
    std::string condShow;        // SetConditionToShowObject：布尔对象 label
                                 //（recomputeAll 尾部按其值控 visible）

    virtual void update() {}
    // 代数区"值"列：点坐标/线方程/长度/表达式等
    virtual std::string valueText() const = 0;
    // 代数区"定义"列：可直接回填输入框再创建的原文
    virtual std::string definitionText() const = 0;
    // cmdName 非空时返回 "Cmd(a, b)"，否则空串
    std::string cmdDefText() const;

private:
    GeoType type_;
};

// 141包 轨迹追踪缓冲上限（点数；平铺 [x0,y0,x1,y1,...]（三维含 z），
// 满则丢最旧——环形语义，erase 头部一次 stride 个 double）
inline constexpr size_t kTraceMaxPts = 600;

// 自由点（或 Midpoint/Intersect/变换像等依随点）。默认色 = 上游 自由点 (77,77,255)。
// 1.0.8.1：z + is3D 扩展三维点（(x,y,z) 元组/3D 命令产物）；is3D=false 时
// z 恒 0，2D 渲染/命中不受影响，3D 视图按 z 绘制
class GeoPoint : public GeoElement {
public:
    GeoPoint() : GeoElement(GeoType::Point) { color = {77, 77, 255}; }
    double x = 0, y = 0;
    double z = 0;                   // 1.0.8.1 三维 z（is3D=false 恒 0）
    bool is3D = false;              // 三维点标记（(x,y,z) 解析/Sphere 等命令置位）
    int pointSize = 5;              // 上游 DEFAULT_POINT_SIZE
    // 1.6.8 子批四 SetPointStyle（上游 EuclidianStyleConstants 口径）：
    // 0 实心点 1 叉× 2 空心圆 3 加号+ 4 实心菱 5 空心菱 6..9 三角(北/南/
    // 东/西) 10 无描边(同实心点)。渲染在 render()/render3D 点分支按此分发
    int pointStyle = 0;
    bool isFree = true;
    // 依随点重算闭包（Intersect/变换像等；calc 为空时退回 Midpoint 语义）
    std::function<void(GeoPoint *)> calc;
    // 四十五包 路径依附点（附着/脱离点工具；Point(path[, param]) 命令）。
    // path 非空时 isFree=false、calc 由内核按路径参数化装配，位置 =
    // PathPointAt(path, pathParam)。参数语义随路径：线段/向量 t∈[0,1]，
    // 直线/射线=自锚点的有向距离（ℝ / [0,∞)），圆=弧度角 θ，函数=x，
    // 多边形=边序号+t（整数部分为边序号）。path 进 inputs（级联删除/重算）。
    GeoElement *path = nullptr;
    double pathParam = 0;
    // 141包 轨迹追踪：开启后每次重算位置移动 ≥1px（世界距离，按 view.xscale
    // 换算）即记录进 traceBuf；渲染在 render()/render3D() 对象层之下发射细
    // 折线（相邻记录点像素距 >40px 视为跳变断段不连线）。缓冲随重定义迁移
    //（CopyGeoState）、随对象删除消失；XML <trace val="true"/> 往返
    bool trace = false;
    std::vector<double> traceBuf;
    // 143包 复数标记：true 时值列 a+bi 显示（几何仍为 2D 点；拖动/附着
    // 不变）。Complex 命令建自由复数点，复运算命令产物 calc 依赖置位
    bool isComplex = false;
    // 148包 表达式复数点定义原文（w=z1*z2 全式；exp="…" 重放复通道重建，
    // 自由复数点为空走 coords+complex attr 往返）
    std::string src;

    void update() override;
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 142包 轨迹（Locus(P, Q)）：Q 沿路径参数全域扫掠时 P 的轨迹折线。
// 采样在内核 updateLocus（逐采样全构造序 update，级联 P 的上游链），
// pts 平铺 [x0,y0,x1,y1,...] 世界坐标；采样后 q->pathParam 复位。
// 命令 Locus(P, Q) 创建；XML 经 command 重放自动重建
class GeoLocus : public GeoElement {
public:
    GeoLocus() : GeoElement(GeoType::Locus) { color = {42, 108, 212}; }
    GeoPoint *p = nullptr;   // 轨迹点（依赖 q 运动）
    GeoPoint *q = nullptr;   // 路径点（q->path 非空）
    std::vector<double> pts; // 平铺采样 [x,y,...]
    // 1.6.9 离散几何族：pts 按「每 4 个数一段」解释为互不相连的线段对
    //（Voronoi/Delaunay/最小生成树/旅行商/凸包均返上游 GeoLocus，内部
    // 以 MOVE_TO/LINE_TO 分段；本内核渲染走 MultiSeg 帧指令）
    bool segPairs = false;
    // 内核重采样闭包（捕获 kernel；CopyGeoState 随重定义迁移）
    std::function<void(GeoLocus *)> locusCalc;
    void update() override { if (locusCalc) locusCalc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 1.6.10 海龟绘图（上游 GeoTurtle extends GeoPoint + DrawTurtle 分段绘制）：
// 内核复刻 = GeoPoint 子类（位置即当前坐标）+ 命令序列驱动的线段缓冲。
// 上游命令序列（FORWARD/TURN/SET_PEN/SET_COLOR/SET_THICKNESS）按序执行，
// DrawState 按「颜色/粗细变化即分段」生成 PartialPath；本内核在 forward/
// turn 时直接记录段（penDown 时），渲染按 (颜色, 粗细) 分组发 MultiSeg。
// 命令序列不落盘（上游同款：GeoTurtle XML 仅存坐标形态，轨迹不随文件
// 往返——记档口径）。代数区行类型按点（上游 GeoClass.TURTLE 无独立行
// 类型，值列同点坐标）。
class GeoTurtle : public GeoPoint {
public:
    GeoTurtle() {
        color = {0x80, 0x80, 0x80};   // 上游 GeoGebraColorConstants.GRAY 口径
        isTurtle = true;
    }
    bool isTurtle = true;             // 类型标记（派发/渲染/代数区分流）
    // 海龟状态（上游 GeoTurtle 同名字段）
    double turnAngle = 0.0;           // 当前朝向（弧度，相对 +x 轴）
    bool penDown = true;              // 落笔
    GeoColor penColor{0x19, 0x19, 0x19};  // 上游 NEUTRAL_900 近似
    int penThickness = 1;             // 线宽（px，DrawTurtle stroke 口径）
    // 已绘轨迹段（世界坐标）：x1,y1,x2,y2,r,g,b,thickness（上游 PartialPath
    // 的颜色/粗细分段口径——颜色或粗细变化即开新段）
    std::vector<std::array<double, 8>> segs;

    void forward(double d)
    {
        const double nx = x + d * std::cos(turnAngle);
        const double ny = y + d * std::sin(turnAngle);
        if (penDown) {
            segs.push_back({ x, y, nx, ny,
                             (double)penColor.r, (double)penColor.g,
                             (double)penColor.b, (double)penThickness });
        }
        x = nx;
        y = ny;
    }
    void turn(double rad) { turnAngle += rad; }

    void update() override { }
    std::string valueText() const override
    {
        return "(" + FormatNum(x) + ", " + FormatNum(y) + ")";
    }
    std::string definitionText() const override
    {
        return "Turtle()";
    }
};

// 159包 GGB 对齐第三批：样条/贝塞尔曲线（Spline(点列表[, degree])、
// BezierCurve(P1,P2,P3,P4)）。几何 = 控制点序列（世界坐标随动），采样
// 折线存 pts（渲染/拾取同 GeoLocus 口径）；采样闭包按现值重算。
// XML 经 command 重放（cmdName/cmdArgs）自动重建，element 行类型
// "spline"/"beziercurve"
class GeoSpline : public GeoElement {
public:
    explicit GeoSpline(bool bezierKind = false)
        : GeoElement(bezierKind ? GeoType::BezierCurve : GeoType::Spline)
    {
        color = {0x1F, 0x6F, 0xB5};
    }
    bool bezier = false;      // BezierCurve 四控制点模式（Spline 自然样条）
    std::vector<GeoPoint *> cps;   // 控制点（按序）
    std::vector<double> pts;   // 平铺采样 [x,y,...]
    std::function<void(GeoSpline *)> splineCalc;
    void update() override { if (splineCalc) splineCalc(this); }
    std::string valueText() const override { return cmdDefText(); }
    std::string definitionText() const override { return cmdDefText(); }
};

// 1.6.10 交互控件族（上游 GeoButton / GeoInputBox，TABLE_SCRIPTING）：
// 屏幕绝对坐标的「家具」控件（上游 AbsoluteScreenLocateable+furniture：
// 不随视图缩放/平移，坐标=画布像素）。上游 Button=40×30 像素矩形+caption，
// 点击跑 click 脚本（我方无脚本引擎——交互层限制，对象与渲染先落地）；
// InputBox=GeoButton 子类 + linkedGeo（绑定对象，值列显示其值文本）。
// 堆叠口径同上游 CmdButton：y = 56 + 48×同族既有数量（insets 我方取 0）。
class GeoButton : public GeoElement {
public:
    explicit GeoButton(GeoType t = GeoType::Button) : GeoElement(t) {
        color = {0x1C, 0x1C, 0x1F};
        width = 40.0;
        height = 30.0;
    }
    double screenX = 12, screenY = 56;   // 屏幕绝对坐标（px）
    double width = 40, height = 30;      // 上游默认 40×30
    std::string caption;                 // Button[caption] / 空

    void update() override {}
    std::string valueText() const override { return ""; }   // 上游 toValueString=""
    std::string definitionText() const override
    {
        if (caption.empty()) return "Button()";
        std::string d = "Button(\"";
        for (char c : caption) {
            if (c == 34 || c == 92) d += (char)92;   // 转义引号/反斜杠
            d += c;
        }
        return d + "\")";
    }
};

// 上游 GeoInputBox extends GeoButton：linkedGeo 非空时绑定对象（上游
// InputBoxProcessor 同款——输入回写 linkedGeo，值列显示其值文本）。上游
// isGeoLinkable 拒图片/按钮/布尔与命令产物——我方 linkedGeo 由命令实参
// 给定，不重复校验（记档）。画布内编辑（上游 DrawInputBox/SymbolicEditor）
// 为交互层能力，我方先落对象与渲染（记档）。
class GeoInputBox : public GeoButton {
public:
    GeoInputBox() : GeoButton(GeoType::InputBox) {}
    std::string linkedGeo;   // 绑定对象标签（空=自由文本框，上游空=GeoText""）

    void update() override {}
    // 值列=绑定对象现值（app.cpp algebraRows 对 InputBox 行现查 linkedGeo）
    std::string valueText() const override { return ""; }
    std::string definitionText() const override
    {
        if (!linkedGeo.empty()) return "Textfield(" + linkedGeo + ")";
        return "Textfield()";
    }
};

// 158包 GGB 对齐：扇形/弧/半圆（Sector(圆心, 点1, 点2[, filled])、
// Arc 同形不填充、Semicircle((A),(B)) 直径半圆）。几何 = 圆心 c +
// 两半径端点 p1/p2（世界坐标随动），扇形角 = p1→p2 逆时针扫角；渲染走
// DrawOp::FillPoly（填充）+ DrawOp::Arc（弧线）。XML 经 command 重放
//（cmdName/cmdArgs）自动重建，element 行类型 "sector"/"arc"/"semicircle"
class GeoSector : public GeoElement {
public:
    GeoSector() : GeoElement(GeoType::Sector) { color = {77, 77, 255}; }
    GeoPoint *c = nullptr, *p1 = nullptr, *p2 = nullptr;   // 圆心 + 两半径端点
    bool diamMode = false;      // 158包 Semicircle(A,B)：无圆心对象，
                               // p1/p2 为直径端点，渲染/代数区现算中点
    // 163包 CircumcircularArc(Sector)：外接圆派生圆心缓存（无圆心对象，
    // calc 解外心填 cx/cy/r；渲染优先走此缓存）
    double cx = 0, cy = 0, r = 0;
    bool derivedCenter = false;   // 163包：圆心为派生缓存（Circumcircular）
    bool filled = true;        // Sector 默认填充；Arc 恒 false
    double fillAlpha = 0.12;   // 扇形填充不透明度（同 GeoAngle 口径）
    std::function<void(GeoSector *)> scalc;
    void update() override { if (scalc) scalc(this); }
    std::string valueText() const override { return cmdDefText(); }
    std::string definitionText() const override { return cmdDefText(); }
};

// 158包 图片对象：画布位图（字节存内核 media 库、以标签为键；位置/尺寸
// 世界坐标，中心定位）。不进实通道运算；拖动经 pickImage/moveImage；
// .ggb 随行 dreamember_media_<标签> 条目往返（官方图片文件读取留二期）
class GeoImage : public GeoElement {
public:
    GeoImage() : GeoElement(GeoType::Image) {}
    double x = 0, y = 0;   // 中心（世界坐标）
    double w = 4, h = 3;   // 世界尺寸
    bool isFree = true;    // 自由图片可拖动（口径同 GeoPoint/GeoNumeric）
    // 173包 官方互通：zip 条目名（如 dreamember_media_p.png / 官方 image1.png）。
    // 写侧 <file name> 直接引用这个名字；空 = 尚无字节
    std::string mediaName;
    // 官方图片高度由像素宽高比决定（XML 只存两角点）——载入时置 true，
    // ETS 回灌像素尺寸后按比例校正高度并清位
    bool aspectAuto = false;
    std::string valueText() const override;
    std::string definitionText() const override;
};

class GeoSegment : public GeoElement {
public:
    GeoSegment() : GeoElement(GeoType::Segment) {}
    GeoPoint *p1 = nullptr, *p2 = nullptr;
    // 变换像：端点缓存（image=true 时几何取缓存而非 p1/p2）。
    // 1.0.8.3 字面量/混合端点线段同走缓存，iz1/iz2 补三维 z 分量
    bool image = false;
    double ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0;
    double iz1 = 0, iz2 = 0;
    std::function<void(GeoSegment *)> calc;

    double ex1() const { return image ? ix1 : p1->x; }
    double ey1() const { return image ? iy1 : p1->y; }
    double ez1() const { return image ? iz1 : (p1 ? p1->z : 0.0); }
    double ex2() const { return image ? ix2 : p2->x; }
    double ey2() const { return image ? iy2 : p2->y; }
    double ez2() const { return image ? iz2 : (p2 ? p2->z : 0.0); }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 直线 ax + by = c（世界坐标）。来源：两点式 / 过点垂直 / 过点平行 / 中垂线 /
// 角平分线 / 切线与变换像（calc）。
class GeoLine : public GeoElement {
public:
    enum class Mode { Fixed, TwoPoints, PerpThrough, ParallelThrough, PerpBisector, AngleBisector };
    GeoLine() : GeoElement(GeoType::Line) {}
    double a = 0, b = 0, c = 0;
    bool verticalConst = false;
    // 1.0.8.3 坐标常量线（x=3 / y=3，GGB 口径竖直/水平直线）的定义原文
    //（"x=3"；右部可含数值引用）——定义列回填与 .ggb 表达式重放用
    std::string src;
    Mode mode = Mode::Fixed;
    GeoPoint *p1 = nullptr, *p2 = nullptr;   // TwoPoints / PerpBisector(A,B)
    GeoPoint *pt = nullptr;                  // Perp/ParallelThrough 的过点；AngleBisector 顶点
    GeoElement *base = nullptr;              // Perp/ParallelThrough 的基准（直线/线段/一次函数图像）
    std::function<void(GeoLine *)> calc;     // 切线/变换像等依随直线重算 a,b,c
    void update() override;
    std::string valueText() const override;
    std::string definitionText() const override;
};

class GeoCircle : public GeoElement {
public:
    GeoCircle() : GeoElement(GeoType::Circle) {}
    GeoPoint *center = nullptr;
    GeoPoint *through = nullptr;     // 与 radius / radiusNum 三选一
    GeoNumeric *radiusNum = nullptr; // 半径引用数值对象（随其重算）
    double radius = 0;
    // 变换像：圆心缓存（image=true 时圆心取 icx/icy）
    bool image = false;
    double icx = 0, icy = 0;
    std::function<void(GeoCircle *)> calc;

    double ccx() const { return image ? icx : center->x; }
    double ccy() const { return image ? icy : center->y; }
    void update() override;
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 圆锥曲线 2D（1.2.0.2）：kind 0=椭圆 | 1=双曲线 | 2=抛物线。椭圆/双曲线
// 两焦点（点引用或字面量 image 缓存）+ 半长轴 a（数值引用/字面量/过点形式
// ——过点闭包 a=(|PF1|+|PF2|)/2 随 P 现值）；抛物线焦点 + 准线（GeoLine
// 引用）。现值缓存 + calc 闭包（焦点/准线/滑条现值随动，GGB 同语义）。
// 采样渲染/拾取走现值字段；未定义（椭圆 a≤c、双曲线 a≥c、抛物线 F 在准线上）
// → ok=false 渲染跳过
class GeoConic2 : public GeoElement {
public:
    GeoConic2() : GeoElement(GeoType::Conic2) { color = {0, 0, 0}; }
    int kind = 0;                    // 0=椭圆 1=双曲线 2=抛物线
    // 椭圆/双曲线焦点：点引用（f1/f2）或字面量 image 缓存（fImage）
    GeoPoint *f1 = nullptr, *f2 = nullptr;
    bool fImage = false;
    double if1x = 0, if1y = 0, if2x = 0, if2y = 0;
    // 半长轴 a：数值引用（aNum）或字面量（aParam）；过点形式存 throughPt
    GeoNumeric *aNum = nullptr;
    double aParam = 0;
    GeoPoint *throughPt = nullptr;   // 过点形式（椭圆）：a=(|PF1|+|PF2|)/2 随现值
    // 抛物线：焦点（同上 f1/字面量缓存）+ 准线（GeoLine 引用）
    GeoLine *dirLine = nullptr;
    std::function<void(GeoConic2 *)> calc;
    // ---- 现值缓存（calc/update 填）----
    bool ok = false;                 // 未定义 false（渲染跳过、值列「未定义」）
    double cx = 0, cy = 0;           // 中心（抛物线=顶点）
    double ux = 0, uy = 0;           // 主轴单位向量（椭圆/双曲线=F1→F2；抛物线=对称轴向焦点）
    double vx = 0, vy = 0;           // 共轭方向单位向量（⊥主轴）
    double a = 0, b = 0;             // 半轴（双曲线 b²=c²−a²）；抛物线 a 未用
    double p = 0;                    // 抛物线焦准距（焦点到顶点 = 到准线一半）
    double e = 0;                    // 离心率 c/a（抛物线恒 1）
    double linEcc = 0;               // 1.5.8 线性离心率（焦点到中心；抛物线=p/2）
    // ---- 160包 GGB对齐第四批：一般二次系数底座（上游 GeoConic matrix 口径）----
    // genMode 0=焦点定义式（Ellipse/Hyperbola/Parabola 命令旧口径）；
    //         1=一般系数（Conic 命令：ax²+bxy+cy²+dx+ey=f）
    // q[6] 上游 matrix 序：[A0(x²) A1(y²) A2(常数) A3(xy/2) A4(x/2) A5(y/2)]
    // 方程 A0x²+2A3xy+A1y²+2A4x+2A5y+A2=0；显示口径 a=q0,b=q1,c=q3·2,d=q4·2,e=q5·2,f=−q2
    int genMode = 0;
    double q[6] = {0, 0, 0, 0, 0, 0};
    int ctype = -1;                  // classify 结果：0=椭圆(含圆) 1=双曲线
                                    // 2=抛物线 3=空集 4=退化（点/二线）
    double fx1() const { return fImage ? if1x : (f1 ? f1->x : 0); }
    double fy1() const { return fImage ? if1y : (f1 ? f1->y : 0); }
    double fx2() const { return fImage ? if2x : (f2 ? f2->x : 0); }
    double fy2() const { return fImage ? if2y : (f2 ? f2->y : 0); }
    bool defined() const { return ok; }
    void update() override { if (calc) calc(this); }
    // 160包：一般系数 → 上游 classifyConic 口径分类并填中心/主轴/半轴/
    // 离心率/焦准距（渲染与属性族共用）；退化/空集 ok=false
    void classifyFromMatrix(const double m[6]);
    std::string valueText() const override;
    std::string definitionText() const override;
};

class GeoFunction : public GeoElement {
public:
    GeoFunction() : GeoElement(GeoType::Function) { color = {0x1C, 0x1C, 0x1F}; }
    std::string src;   // 规范化后的表达式原文
    Expr body;
    // N6：非表达式定义的函数（Derivative 数值导数等）——置 alt 后所有求值走
    // 闭包（捕获源函数指针，源重定义后求值仍取最新定义），body 保持空
    std::function<double(double)> alt;
    // 1.5.5 函数体引用（refs 模式定义）：数值对象（滑条随动，f(x)=a*x²）
    // 与用户函数（复合，f(x)=2*g(x)）。evalAt 按现值/现定义解析；inputs
    // 注册依赖指针（级联删除保护，与 GeoSurface::refDeps 同口径）
    std::vector<std::pair<std::string, GeoNumeric *>> refDeps;
    std::vector<std::pair<std::string, GeoFunction *>> fnDeps;

    // N6 批次⑤ 不等式（ineqOp≠0 时本对象是区域而非曲线）：
    // 1='<' 2='<=' 3='>' 4='>='（y op 表达式，区域在 op 指向侧）；
    // ineqVertical 为 x 线性式解出的竖直半平面（x ? ineqX），此时 body 为空
    int ineqOp = 0;
    bool ineqVertical = false;
    double ineqX = 0;
    // 批次⑥ 两变量区域（x^2+y^2<r^2 类）：区域 = ineqL op ineqR，
    // L/R 为含 x、y 的表达式，body/ineqVertical 均不使用
    bool ineqTwoVar = false;
    Expr ineqL, ineqR;
    // 1.0.7.1 链式不等式（a<x<b 官方语义 = 各段条件的 AND 区域）：每段
    // v_k op v_{k+1} 归一化为 s = L−R 的符号条件，lt=true 区域在 s<0 侧；
    // 渲染 g = max(各段归一化值) < 0（连续，复用两变量列扫描机制）。非空时
    // ineqOp/ineqVertical/ineqTwoVar 均不使用
    struct IneqCond {
        Expr l, r;
        bool lt = true;      // true: s<0 在区域内（op 为 < / ≤）
        bool strict = true;  // 严格不等（< / >）：边界虚线
    };
    std::vector<IneqCond> ineqChain;
    // 1.0.7.2 ∧/∨ 组合区域：DNF 句列表——句内条件 AND（与链式同构）、句间
    // OR（并集）。渲染 g=min(句内 max(归一化值))<0 复用两变量列扫描；非空时
    // ineqChain/ineqOp/ineqVertical/ineqTwoVar 均不使用
    std::vector<std::vector<IneqCond>> ineqDNF;
    // 链式/组合区域判据（ineqOp 之外）：1.0.7.1 链式 + 1.0.7.2 ∧/∨ 组合
    bool ineqCombo() const { return !ineqChain.empty() || !ineqDNF.empty(); }
    // 区域填充透明度（0-1，代数区选中行滑杆可调；真机反馈默认太实 0.18 → 0.10）。
    // 持久化复用 上游 <objColor alpha>（仅不等式元素写入；载入 alpha=0 视为旧版占位回默认）
    double fillAlpha = 0.10;

    // 1.5.5 实现移 geos.cpp（依赖 GeoNumeric 完型）
    double evalAt(double x) const;
    bool definable() const { return alt != nullptr || !body.empty(); }
    // 156包 复函数标记：f(z)=… 定义（body 以 param=z 解析）。不绘图、
    // 不走实通道绘图/拾取；evalAt 经 Param→x 槽位仍可实采样（实系数
    // 多项式供 ComplexRoots 采样），复域求值走 evalCxAt
    bool isCx = false;
    // 复域求值：体内 z 绑定 arg（i 落 Ref 由解析期放行、求值期固定
    // (0,1)；其余引用不支持——定义期已拒）。失败（不支持写法/非有限）
    // 返回 false
    bool evalCxAt(const CxVal &arg, CxVal &out) const;
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 数值对象（a=5、Distance(A,B)、Slider）。不直接绘制（Slider 除外），仅进代数区。
class GeoNumeric : public GeoElement {
public:
    GeoNumeric() : GeoElement(GeoType::Numeric) { visible = false; }
    // 子类携带自身类型（GeoAngle 复用数值存储但需命中 Angle 渲染/协议分支）
    explicit GeoNumeric(GeoType t) : GeoElement(t) { visible = false; }
    double value = 0;
    bool isFree = true;
    // 1.0.6.4 布尔对象：定义式顶层为比较/逻辑（a>2、b∧c）的依随数值，
    // 值列显示 true/false（内部仍 1/0 存储，参与运算同数值）
    bool boolLike = false;
    // 1.0.6.6 角度值标记：官方 radian 文件重放时表达式层的角值引用出
    // 弧度（×π/180）而非内部度数。自由角从文件重建为普通数值对象
    //（1.0.6.5），类型信息丢失，靠此标记补回角语义；GeoAngle 恒真
    bool isAngleVal = false;
    std::function<double()> calc;   // 依随数值的重算闭包（级联删除保证不悬垂）
    std::string cmd;                // 依随时记录的命令原文（"Distance(A, B)"）

    // N5 Slider：画布内滑动条（上游 同款：轨道 + 手柄 + 标签，绝对屏幕坐标 px）
    bool isSlider = false;
    double smin = 0, smax = 5, sstep = 0.1, speed = 1.0;
    double sx = 40, sy = 40;        // 轨道左端位置（画布位图 px）
    bool animating = false;
    int animDir = 1;                // 动画方向（到端点折返）
    // 1.0.6.6 滑条范围对象引用（官方 <slider min="b">）：读取期存原文，
    // setXml 构造重放完成后统一解析为数值对象当前值（静态快照）并重钳位；
    // 保存时原文回写。非空时对应数值侧不写死
    std::string sminRef, smaxRef;

    // N6 积分填充（Integral(f,a,b) 产物）：渲染时在 [a,b] 画曲线与 x 轴之间
    // 的填充多边形；calc 重算时同步刷新 a/b（滑动条边界）
    std::shared_ptr<GeoFillState> fill;

    void update() override
    {
        if (calc) value = calc();
    }
    std::string valueText() const override
    {
        // 1.0.6.6 ∞：IEEE 除零/溢出与 ∞ 常量按官方显示（NAN 维持 "?"）
        if (std::isinf(value)) return value > 0 ? "∞" : "-∞";
        if (boolLike) return value != 0.0 ? "true" : "false";
        // 1.0.8.10 角度值数值带 °（GGB 口径；GeoAngle 同款）
        return isAngleVal ? FormatNum(value) + "°" : FormatNum(value);
    }
    std::string definitionText() const override
    {
        if (!cmdName.empty()) return cmdDefText();
        if (!calc && !cmd.empty()) return label + " = " + cmd;
        return cmd.empty() ? FormatNum(value) : label + " = " + cmd;
    }
};

// 160包 GGB对齐第四批：布尔对象（上游 GeoBoolean 最小口径）。自由布尔
// 字面量赋值（b=true / b=false）落独立对象：代数区 boolean 行分组、值列
// true/false、XML <element type="boolean"><value val="true|false"> 往返。
// 依随布尔表达式（b=a>2）仍走 GeoNumeric(boolLike) 旧路径（回归口径）。
// 继承 GeoNumeric：表达式层 refs/依赖解析（¬p、p∧q、If(p,…)）零改动按
// 数值 1/0 识别（上游 getDouble 同款）；type() 供代数行/XML 区分
class GeoBoolean : public GeoNumeric {
public:
    GeoBoolean() : GeoNumeric(GeoType::Boolean) { boolLike = true; }
    // value 存 1/0（GeoNumeric 数值口径）；true ⇔ value != 0
    std::string valueText() const override { return value != 0.0 ? "true" : "false"; }
    std::string definitionText() const override { return value != 0.0 ? "true" : "false"; }
};

// 角（度数 0..360，从 BA 逆时针到 BC；画布上画弧）。上游 Angle(A,B,C)。
class GeoAngle : public GeoNumeric {
public:
    GeoAngle() : GeoNumeric(GeoType::Angle)
    {
        isFree = false;
        isAngleVal = true;   // 角对象恒为角度值（1.0.6.6 弧度会话缩放判定）
        visible = true;   // 需要在画布画弧（数值类默认隐藏）
    }
    GeoPoint *va = nullptr, *vb = nullptr, *vc = nullptr;   // 顶点 vb
    // 角扇形填充不透明度 0-1（0 = 不画扇形填充，上游 角默认带浅填充）
    double fillAlpha = 0.12;
    std::function<void(GeoAngle *)> acalc;
    void update() override { if (acalc) acalc(this); }
    std::string valueText() const override { return FormatNum(value) + "°"; }
    std::string definitionText() const override
    {
        std::string d = cmdDefText();
        return d.empty() ? GeoNumeric::definitionText() : d;
    }
};

// 射线（A 出发经 B）。绘制时沿方向延伸出画布，由画布裁剪。
class GeoRay : public GeoElement {
public:
    GeoRay() : GeoElement(GeoType::Ray) {}
    GeoPoint *p1 = nullptr, *p2 = nullptr;
    // 1.0.8.3 字面量/混合端点（Ray(A, (a,b)) 等）：image 缓存（同 GeoSegment
    // 变换像模式）+ calc 闭包随标签端重算；image=true 时几何取缓存。
    // iz1/iz2 补三维 z 分量（射线 3D 渲染一期未做，仅用于 2D 跳绘判定）
    bool image = false;
    double ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0;
    double iz1 = 0, iz2 = 0;
    std::function<void(GeoRay *)> calc;
    double ex1() const { return image ? ix1 : p1->x; }
    double ey1() const { return image ? iy1 : p1->y; }
    double ez1() const { return image ? iz1 : (p1 ? p1->z : 0.0); }
    double ex2() const { return image ? ix2 : p2->x; }
    double ey2() const { return image ? iy2 : p2->y; }
    double ez2() const { return image ? iz2 : (p2 ? p2->z : 0.0); }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// N6 数值列表（{1,2,3} 字面量或 Sequence/Sort 等命令产物）。不绘制，进代数区，
// 是统计命令（Mean/Median/...）的输入。元素为双精度数。
class GeoList : public GeoElement {
public:
    GeoList() : GeoElement(GeoType::List) { visible = false; }
    std::vector<double> values;
    // 1.0.6.1 矩阵（GGB 的「矩阵 = 列表的列表」，{{1,2},{3,4}} 字面量）：
    // 行主序扁平存 values，isMatrix 标记 + 维度。Transpose/Invert/Row 等
    // 矩阵命令与元素寻址按此解释；普通统计/排序命令对矩阵拒绝
    bool isMatrix = false;
    int mrows = 0, mcols = 0;
    std::string src;   // 自由列表的原始花括号文本（定义列回填用）
    std::function<void(GeoList *)> calc;   // 依随列表（Sort/Unique/Transpose 等）重算

    // 1.0.6.3 图表列表（BarChart/Histogram/LineGraph/ScatterPlot/BoxPlot/
    // StemPlot 产物）：chart 标记绘制形态（空 = 普通列表，不绘制）。
    // chartX = 横坐标/组界（bar 两列表形式与 hist 的组界、line/scatter 的
    // x 坐标；空时 bar 按 1..n 定位）；chartA/chartB = BoxPlot 的中心 y 与
    // 箱高（StemPlot 复用 chartA 存 adjustment）。box 的 values 存五数概括
    // {min,Q1,中位数,Q3,max}，stem 的 values 存调整后的排序数据
    std::string chart;
    std::vector<double> chartX;
    double chartA = 0, chartB = 1;

    // 1.0.7.3 点列表第一期：元素为点。points/pointRefs 一一对应（pointRefs
    // 空串 = 字面坐标 (a,b)，静态；非空 = 引用点标签，calc 按点现值刷坐标，
    // inputs 挂引用点级联重算）。values 保持空；数值/统计命令对点列表拒绝
    std::vector<std::pair<double, double>> points;
    std::vector<std::string> pointRefs;
    bool isPointList() const { return !points.empty(); }

    // 1.5.5 嵌套列表：元素可为列表/矩阵（{M1, M2}、{1, {2,3}}，GGB 语义）。
    // subs[k] 按元素序持子列表指针：标签子列表直引外部对象（inputs 注册
    // 随动），字面子列表（{1,{2,3}} 的 {2,3}）在 ownSubs 持有（静态值，
    // 不进构造列表）。subPos[k] = 第 k 个子列表之前已落入 values 的元素个
    // 数（结构静态，构建期定型）；values = 自身数值元素 + 各子列表扁平值
    // 按 subPos 位次拼接（统计/排序命令按扁平口径消费，GGB 同款摊平）。
    // 点元素与子列表混排拒绝（GeoList 单容器口径）
    std::vector<std::unique_ptr<GeoList>> ownSubs;
    std::vector<GeoList *> subs;
    std::vector<size_t> subPos;
    bool isNested() const { return !subs.empty(); }

    // 1.5.7 Solve 符号解：solveVar 非空 = Solve 命令产物，值列按
    // {x=−2, x=2} 符号解形态渲染（GGB 官方口径；保存重放走命令重放
    // 自动重建，cmdArgs 存原命令）
    std::string solveVar;

    // 1.5.10 修复包 Split 文本列表（上游 AlgoSplit 口径：Split(text, sep)
    // 返回单个 GeoList，元素是拆分出的文本串）。普通数值列表 values 空，
    // 渲染 {"a", "b", "c"}；命令重放经 cmdArgs 重建
    std::vector<std::string> textParts;

    // 1.6.9 子批四：线段标签列表（ShortestDistance 图论输入）。
    // 元素为既有 GeoSegment 的标签；与 values/points/textParts 互斥。
    // 自由列表经 <expression L={s1,s2}> 重放重建，依赖经 inputs 级联
    std::vector<std::string> segRefs;
    bool isSegList() const { return !segRefs.empty(); }

    // 嵌套/矩阵/依随列表的深拷贝（CopyState 重定义保位用；calc 闭包可拷，
    // 捕获的外部依赖指针由 inputs 注册保证不悬垂；ownSubs 递归深拷，
    // subs 指针按 ownSubs 位次重建——字面子指向拷贝后的新对象）
    void deepCopyFrom(const GeoList &s)
    {
        values = s.values;
        src = s.src;
        calc = s.calc;
        points = s.points;
        pointRefs = s.pointRefs;
        isMatrix = s.isMatrix;
        mrows = s.mrows;
        mcols = s.mcols;
        ownSubs.clear();
        for (const auto &o : s.ownSubs) {
            ownSubs.push_back(std::make_unique<GeoList>());
            ownSubs.back()->deepCopyFrom(*o);
        }
        subs.clear();
        for (GeoList *sp : s.subs) {
            bool matched = false;
            for (size_t j = 0; j < s.ownSubs.size(); ++j) {
                if (sp == s.ownSubs[j].get()) {
                    subs.push_back(ownSubs[j].get());
                    matched = true;
                    break;
                }
            }
            if (!matched) subs.push_back(sp);   // 外部标签子（inputs 保护）
        }
        subPos = s.subPos;
        solveVar = s.solveVar;   // 1.5.7 Solve 符号解变量随深拷
        textParts = s.textParts; // 1.5.10 Split 文本列表随深拷
        segRefs = s.segRefs;     // 1.6.9 线段标签列表随深拷
    }

    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// N6 文本对象：Text("...", P) 在画布给定位置显示字符串。anchor 依附点存在
// 时跟随点移动，否则为静态文本（默认落点 (1,1)）。
// 批次⑤ 动态文本：Text("a="+a) / Text(b)——segs 为 (字面量?, 内容) 分段，
// refs 与非字面段一一对应；update() 时用被引对象当前 valueText 重拼 text，
// 滑动条/拖点驱动重算即自动刷新。
class GeoText : public GeoElement {
public:
    GeoText() : GeoElement(GeoType::Text) { color = {0x1C, 0x1C, 0x1F}; lineThickness = 3; }
    double x = 1, y = 1;             // 世界坐标
    double z = 0;                    // 1.2.0.10 3D 标注 z（is3D 时有效）
    bool is3D = false;               // 1.2.0.10 三维标注（(x,y,z) 字面量/三维锚点）
    std::string text;                 // 显示内容
    GeoPoint *anchor = nullptr;       // 依附点（可空）
    std::vector<std::pair<bool, std::string>> segs;
    std::vector<GeoElement *> refs;
    // 167包：依随文本（FractionText 列表形式等）——update 末尾重拼
    std::function<void(GeoText *)> calc;
    // 1.5.9 富文本（上游 GeoText.isLaTeX/font，§104 未实现清单 7「富文本/
    // LaTeX 文本对象」收尾）：isLaTeX=整串按 LaTeX 排版（官方
    // <isLaTeX val="true"/>，正文无 $…$ 定界——$…$ 混排是本应用的输入语法，
    // 两路并存）；fontScale=字号倍率（<font sizeM>）；fontStyle=1 粗体
    // 2 斜体 3 粗斜体（<font style>，作用于纯文本段）。XML 往返见 getXml/
    // xmlApplyStyle，帧协议 Text 指令尾随 style 位（kernel_napi AppendCmd）
    bool isLaTeX = false;
    double fontScale = 1.0;
    int fontStyle = 0;
    // 1.6.8 子批四 SetBackgroundColor（上游 CmdSetBackgroundColor=文本背景
    // 色）：hasBg 时渲染在文本下先发 TextBg 指令（帧协议 'b'，绘制端
    // measureText 量宽画底衬矩形）
    bool hasBg = false;
    GeoColor bg{255, 255, 255};

    void update() override
    {
        if (anchor) {
            x = anchor->x;
            y = anchor->y;
            if (anchor->is3D) {   // 1.2.0.10 三维锚点：标注随 z
                z = anchor->z;
                is3D = true;
            }
        }
        if (!segs.empty()) {
            std::string s;
            size_t k = 0;
            for (const auto &seg : segs) {
                if (seg.first) s += seg.second;
                else if (k < refs.size()) s += refs[k++]->valueText();
            }
            text = s;
        }
        if (calc) calc(this);
    }
    std::string valueText() const override { return text; }
    std::string definitionText() const override
    {
        std::string d = cmdDefText();
        return d.empty() ? text : d;
    }
};

// 向量（A→B，画箭头）。Vector(点, 向量)（相等向量）走 image 缓存（同
// GeoSegment 变换像模式）：终点不是构造对象，几何取缓存。
class GeoVector : public GeoElement {
public:
    GeoVector() : GeoElement(GeoType::Vector) { color = {51, 51, 204}; }
    GeoPoint *p1 = nullptr, *p2 = nullptr;
    // 相等向量：起/终点缓存（image=true 时几何取缓存而非 p1/p2）。
    // 1.0.8.3 字面量/混合端点向量同走缓存，iz1/iz2 补三维 z 分量
    bool image = false;
    double ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0;
    double iz1 = 0, iz2 = 0;
    std::function<void(GeoVector *)> calc;

    double ex1() const { return image ? ix1 : p1->x; }
    double ey1() const { return image ? iy1 : p1->y; }
    double ez1() const { return image ? iz1 : (p1 ? p1->z : 0.0); }
    double ex2() const { return image ? ix2 : p2->x; }
    double ey2() const { return image ? iy2 : p2->y; }
    double ez2() const { return image ? iz2 : (p2 ? p2->z : 0.0); }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// ---------- 1.0.8.1 三维对象族（3D 视图一期） ----------
// 曲面 z = f(x,y)（f(x,y)=expr / z=expr 定义）。y 是表达式层原生第二变量
//（批次⑥ 已支持 evalXY），曲面求值直接走 evalXY。网格分辨率在渲染端。
class GeoSurface : public GeoElement {
public:
    GeoSurface() : GeoElement(GeoType::Surface) { color = {0x2C, 0x6B, 0xD4}; }
    std::string src;            // 规范化后的表达式原文（定义列回填用）
    Expr body;
    // 1.6.8 子批四 SetLevelOfDetail（上游 SurfaceEvaluable.setLevelOfDetail）：
    // false=SPEED（渲染采样密度减半），true=QUALITY（默认）
    bool lodQuality = true;
    // 填充不透明度（曲面网格四边形填充；上游 3D 曲面默认较淡）
    double fillAlpha = 0.45;
    // 滑条/数值引用（refs 模式解析；inputs 同步注册保证级联删除与重算，
    // 渲染/求值按现值随动——1.0.7.1 滑条动态联动同机制）
    std::vector<std::pair<std::string, GeoNumeric *>> refDeps;
    // 1.0.8.2 参数曲面（Surface(X,Y,Z,u,u1,u2,v,v1,v2)）：分量表达式 refs
    // 模式解析，uName/vName 与滑条引用统一走 resolver 查值回调（复用
    // evalXYResolved，无 Expr API 改动；分量含原生 x/y 直接拒绝）
    bool parametric = false;
    bool implicit = false;               // 1.6.5 ImplicitSurface：body=f(x,y,z)，marching cubes
    std::string uName = "u", vName = "v";
    Expr ex, ey, ez;                    // x/y/z 分量（parametric 时有效）
    double u0 = 0, u1 = 1, v0 = 0, v1 = 1;   // 参数范围（缓存值，update 刷新）
    // 1.0.8.3 范围引用：范围参数可为数值对象（滑条）——范围式 refs 模式
    // 解析（引用并入 refDeps），update 时按现值重解刷新缓存（滑条驱动
    // 重采样）；无引用时缓存即字面量，update 空转
    bool rangeRefs = false;
    Expr rU0, rU1, rV0, rV1;
    double rEval(const Expr &e) const
    {
        return e.evalXYResolved(0.0, 0.0,
            [this](const std::string &nm) -> double {
                for (const auto &d : refDeps) {
                    if (d.first == nm) return d.second->value;
                }
                return NAN;
            });
    }
    double evalAt(double x, double y) const
    {
        if (refDeps.empty()) return body.evalXY(x, y);
        return body.evalXYResolved(x, y,
            [this](const std::string &nm) -> double {
                for (const auto &d : refDeps) {
                    if (d.first == nm) return d.second->value;
                }
                return NAN;
            });
    }
    // 参数曲面分量求值：u/v/滑条引用按名回填（滑条现值随动）
    void evalUV(double u, double v, double &ox, double &oy, double &oz) const
    {
        auto res = [this, u, v](const std::string &nm) -> double {
            if (nm == uName) return u;
            if (nm == vName) return v;
            for (const auto &d : refDeps) {
                if (d.first == nm) return d.second->value;
            }
            return NAN;
        };
        ox = ex.evalXYResolved(0.0, 0.0, res);
        oy = ey.evalXYResolved(0.0, 0.0, res);
        oz = ez.evalXYResolved(0.0, 0.0, res);
    }
    bool definable() const { return parametric || !body.empty(); }
    // 1.6.0 曲面网格缓存（render3D 用）：首帧全量采样（21×21 世界坐标，
    // 表达式求值 441 次），之后指纹（表达式原文 + 参数范围 + 引用值）不变
    // 即复用——旋转/缩放每帧只做投影与 LOD 抽稀，不再全量重求值。
    // 网格存世界坐标（相机无关）；投影每帧重做（廉价）。
    bool meshValid = false;
    size_t meshFingerprint = 0;             // 指纹（原文+参数域+引用值哈希）
    int meshN = 0;                     // 采样分辨率 N（W=N+1 网格）
    std::vector<double> meshWx, meshWy, meshWz;   // 世界坐标采样（NaN=无效）
    void update() override
    {
        if (rangeRefs) {
            u0 = rEval(rU0);
            u1 = rEval(rU1);
            v0 = rEval(rV0);
            v1 = rEval(rV1);
        }
    }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 球面（Sphere(M, r) / Sphere(M, A)）：M 为三维中心点（引用），半径取
// 数值/数值引用或过第二点距离。渲染 lat/long 线框。
class GeoSphere : public GeoElement {
public:
    GeoSphere() : GeoElement(GeoType::Sphere) { color = {0x2C, 0x6B, 0xD4}; }
    GeoPoint *center = nullptr;         // 三维中心（inputs 注册，级联删除保护）
    // 1.0.8.6 字面量中心 Sphere((x,y,z), …)：image 缓存（center 空时生效）；
    // 读取一律走 ccx/ccy/ccz
    bool cImage = false;
    double icx = 0, icy = 0, icz = 0;
    GeoPoint *through = nullptr;        // 过点形式（与 radius/radiusNum 三选一）
    double fillAlpha = 1.0;             // 1.1.0.3 实心填充透明度（遮挡因子联动）
    GeoNumeric *radiusNum = nullptr;    // 半径引用数值对象（随其重算）
    double radius = 0;
    std::function<void(GeoSphere *)> calc;   // 依随重算（中心/过点/半径引用变动）
    double ccx() const { return cImage ? icx : (center ? center->x : 0.0); }
    double ccy() const { return cImage ? icy : (center ? center->y : 0.0); }
    double ccz() const { return cImage ? icz : (center ? center->z : 0.0); }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 圆柱（Cylinder(M, r, h)：底面中心 M、半径 r、沿 z 高 h；Cylinder(A, B, r)：
// 轴线 A→B 半径 r）。渲染 = 底/顶圆线框 + 母线。top 缓存依随重算。
class GeoCylinder : public GeoElement {
public:
    GeoCylinder() : GeoElement(GeoType::Cylinder) { color = {0x2C, 0x6B, 0xD4}; }
    GeoPoint *base = nullptr;           // 底面中心（三维点）
    // 1.0.8.6 字面量底心/顶心（Cylinder((x,y,z), …)）：image 缓存（指针空时
    // 生效）；读取一律走 bcx/bcy/bcz、tcx/tty/tcz
    bool bImage = false;
    double ibx = 0, iby = 0, ibz = 0;
    bool tImage = false;
    double itx = 0, ity = 0, itz = 0;
    GeoPoint *topPt = nullptr;          // 轴线形式顶心（可空）
    GeoNumeric *radiusNum = nullptr;    // 半径引用（可空）
    GeoNumeric *heightNum = nullptr;    // 高引用（可空）
    double radius = 0, height = 0;      // 静态值（顶心形式下 height=|AB|）
    double fillAlpha = 1.0;             // 1.1.0.3 实心填充透明度（遮挡因子联动）
    double bcx() const { return bImage ? ibx : (base ? base->x : 0.0); }
    double bcy() const { return bImage ? iby : (base ? base->y : 0.0); }
    double bcz() const { return bImage ? ibz : (base ? base->z : 0.0); }
    double tcx() const { return tImage ? itx : (topPt ? topPt->x : bcx()); }
    double tcy() const { return tImage ? ity : (topPt ? topPt->y : bcy()); }
    double tcz() const
    {
        return tImage ? itz
                      : (topPt ? topPt->z
                               : bcz() + (heightNum ? heightNum->value : height));
    }
    std::function<void(GeoCylinder *)> calc;
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 圆锥面（Cone(V, B, r)：顶点 V、底心 B、底半径 r；代数上无限双锥——
// GGB 二次曲面口径，渲染裁剪到顶点→底面）。1.1.0.5
class GeoCone : public GeoElement {
public:
    GeoCone() : GeoElement(GeoType::Cone) { color = {0x2C, 0x6B, 0xD4}; }
    GeoPoint *apexPt = nullptr;         // 顶点（三维点）
    bool aImage = false;
    double iax = 0, iay = 0, iaz = 0;
    GeoPoint *basePt = nullptr;         // 底心（三维点）
    bool bImage = false;
    double ibx = 0, iby = 0, ibz = 0;
    GeoNumeric *radiusNum = nullptr;    // 底半径引用（可空）
    double radius = 0;
    double fillAlpha = 1.0;             // 实心填充透明度（遮挡因子联动）
    std::function<void(GeoCone *)> calc;
    double avx() const { return aImage ? iax : (apexPt ? apexPt->x : 0.0); }
    double avy() const { return aImage ? iay : (apexPt ? apexPt->y : 0.0); }
    double avz() const { return aImage ? iaz : (apexPt ? apexPt->z : 0.0); }
    double bcx() const { return bImage ? ibx : (basePt ? basePt->x : 0.0); }
    double bcy() const { return bImage ? iby : (basePt ? basePt->y : 0.0); }
    double bcz() const { return bImage ? ibz : (basePt ? basePt->z : 0.0); }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 空间直线（Line(A,B) 两端为三维点时产物）：参数式 P = p0 + t·d，渲染按
// 屏幕范围裁剪（t 端点由投影反向解出）。与 2D GeoLine 方程式并存互不影响。
class GeoLine3 : public GeoElement {
public:
    GeoLine3() : GeoElement(GeoType::Line3) { color = {0, 0, 0}; }
    GeoPoint *p1 = nullptr, *p2 = nullptr;
    // 1.0.8.3 交线产物（Intersect(平面, 平面)）：image 缓存 + calc 闭包（同
    // GeoSegment 变换像模式）；两平面平行/共面 → 六值 NaN，值列 "未定义"
    bool image = false;
    double ix1 = 0, iy1 = 0, iz1 = 0, ix2 = 0, iy2 = 0, iz2 = 0;
    std::function<void(GeoLine3 *)> calc;
    double ex1() const { return image ? ix1 : p1->x; }
    double ey1() const { return image ? iy1 : p1->y; }
    double ez1() const { return image ? iz1 : p1->z; }
    double ex2() const { return image ? ix2 : p2->x; }
    double ey2() const { return image ? iy2 : p2->y; }
    double ez2() const { return image ? iz2 : p2->z; }
    bool defined() const
    {
        if (image) return std::isfinite(ix1) && std::isfinite(ix2);
        return p1 != nullptr && p2 != nullptr;
    }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 平面一般式 a·x+b·y+c·z=d（1.0.8.2）。来源：Plane 三点式（pa/pb/pc 引用
// 随点重算）、Plane(点, 法向量)（calc 闭包重解）、隐式线性方程 x+y+z=d
//（裸输入或 Plane(lhs,rhs) 命令式，采样提取系数，滑条引用随动）、常值曲面
// f(x,y)=k / z=k（GGB 口径为平面，a=b=0, c=1）。渲染按视图立方体裁剪。
class GeoPlane : public GeoElement {
public:
    GeoPlane() : GeoElement(GeoType::Plane) { color = {0x2C, 0x6B, 0xD4}; }
    double a = 0, b = 0, c = 0, d = 0;   // 一般式系数（法向未归一化）
    double fillAlpha = 0.25;             // 半透明面填充（样式条透明度滑杆）
    std::string src;                     // 隐式/常数式定义原文（定义列回填用）
    GeoPoint *pa = nullptr, *pb = nullptr, *pc = nullptr;   // 三点式
    std::function<void(GeoPlane *)> calc;  // 依随重算（点/向量/滑条变动）
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 多面体实体（1.1.3.7 Pyramid/Prism）：顶点表 + 面索引环。calc 闭包随基准
// 多边形顶点/点参数现值重建顶点与面（构造序即拓扑序，引用随动）。渲染逐面
// FillPoly（画家算法质心深度 + Newell 法向光照）+ 面缘描边；遮挡收面片
//（kind5 平面判据）。值列体积：散度定理逐面扇形三角 signed volume 和，
// 逐面按「Newell 法向 vs 面质心−实体质心」同向定向（环绕自纠）
class GeoSolid : public GeoElement {
public:
    GeoSolid() : GeoElement(GeoType::Solid) { color = {0x2C, 0x6B, 0xD4}; lineThickness = 3; }
    std::vector<double> vx, vy, vz;       // 顶点现值表
    std::vector<std::vector<int>> faces;  // 面索引环（凸多面体，无孔）
    double fillAlpha = 0.25;              // 面填充不透明度（遮挡因子联动）
    bool openSurface = false;             // 1.1.3.20 扫掠面（开放曲面，无体积义）
    std::function<void(GeoSolid *)> calc;
    bool defined() const
    {
        if (vx.empty() || faces.empty() || vx.size() != vy.size()
            || vx.size() != vz.size()) return false;
        for (size_t i = 0; i < vx.size(); ++i) {
            if (!std::isfinite(vx[i]) || !std::isfinite(vy[i])
                || !std::isfinite(vz[i])) return false;
        }
        return true;
    }
    double volume() const;
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 3D 圆（1.0.8.5）：Intersect(平面, 球)→圆（圆心=球心在平面投影，半径
// √(R²−dist²)）与 Intersect(球, 球)→圆（根轴圆）产物；calc 闭包依随球半径
// 滑条/平面/球心重算。无实交（dist>R / 两球相离或内含）→ 各分量 NaN，值列
// 「未定义」。渲染仅 3D（参数采样折线，遮挡拆段口径与线一致）。
class GeoCircle3 : public GeoElement {
public:
    GeoCircle3() : GeoElement(GeoType::Circle3) { color = {0, 0, 0}; }
    double cx = 0, cy = 0, cz = 0;   // 圆心
    double r = 0;                    // 半径
    double nx = 0, ny = 0, nz = 1;   // 单位法向（所在平面/根轴方向）
    std::function<void(GeoCircle3 *)> calc;
    bool defined() const
    {
        return std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz)
            && std::isfinite(r) && r > 0.0;
    }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 圆锥曲线 3D（1.1.0.1 Intersect(平面, 圆柱)：GGB 无限二次曲面口径——柱面
// 代数上无限，截线不裁高度）。kind 0=圆（面⊥轴）| 1=椭圆（斜交，整周参数
// X = C + cos t·U + sin t·V，U/V 非正交但张成截面）| 2=两条平行直线（面∥轴，
// ∥柱轴，相切合一）| 5=过顶点退化（1.1.0.7①：两相交直线过公共点 p1=锥顶，
// 方向 u/v；tangent→重合单线；u/v≈0→仅顶点单点）。未定义 → 全 NaN（相离）
class GeoConic3 : public GeoElement {
public:
    GeoConic3() : GeoElement(GeoType::Conic3) { color = {0, 0, 0}; }
    int kind = 0;
    double cx = 0, cy = 0, cz = 0;   // 中心（圆心）
    double ux = 0, uy = 0, uz = 0;   // U（t=0 向；kind 5=直线 1 方向）
    double vx = 0, vy = 0, vz = 0;   // V（kind 5=直线 2 方向）
    // kind 2：两直线过点 + 公共方向（∥柱轴）；kind 5：两线过公共点 p1
    double p1x = 0, p1y = 0, p1z = 0;
    double p2x = 0, p2y = 0, p2z = 0;
    double wx = 0, wy = 0, wz = 0;
    bool tangent = false;            // 相切 → 单直线
    std::function<void(GeoConic3 *)> calc;
    bool defined() const
    {
        if (kind == 2) {
            return std::isfinite(p1x) && std::isfinite(p1y) && std::isfinite(p1z)
                && std::isfinite(p2x) && std::isfinite(p2y) && std::isfinite(p2z)
                && std::isfinite(wx) && std::isfinite(wy) && std::isfinite(wz);
        }
        if (kind == 5) {
            return std::isfinite(p1x) && std::isfinite(p1y) && std::isfinite(p1z)
                && std::isfinite(ux) && std::isfinite(uy) && std::isfinite(uz)
                && std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz);
        }
        return std::isfinite(cx) && std::isfinite(cy) && std::isfinite(cz)
            && std::isfinite(ux) && std::isfinite(uy) && std::isfinite(uz)
            && std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz);
    }
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 空间参数曲线（1.2.0.6 Curve(x,y,z,t)：t 取同名滑条定义域，GGB 口径）。
// 三分量表达式 refs 模式解析（GeoSurface 参数式同机制），t/滑条引用经
// resolver 求值；采样缓存表（域/表达式/引用现值指纹不变不重采样——
// 1.1.3.21 性能口径），渲染逐段 drawSplitSeg 遮挡拆段，拾取采样最近邻
class GeoCurve3 : public GeoElement {
public:
    GeoCurve3() : GeoElement(GeoType::Curve3) { color = { 0x2C, 0x6B, 0xD4 }; lineThickness = 3; }
    std::string srcX, srcY, srcZ;    // 分量表达式原文（定义列回填）
    Expr ex, ey, ez;
    std::string tName = "t";
    GeoNumeric *tSlider = nullptr;   // 定义域滑条（min/max 现值即参数域）
    std::vector<std::pair<std::string, GeoNumeric *>> refDeps;  // 其余数值引用
    double t0 = 0, t1 = 1;           // 域缓存（update 刷新自滑条现值）
    // 采样缓存（update 按指纹重采样；N=192 段）
    std::vector<double> sx, sy, sz;
    double fkey = -1e18;             // 域+引用现值指纹
    bool ok = false;
    // 单参数求值：t/滑条引用按名回填（GeoSurface::evalUV 同机制）
    // 1.6.7 阶段三：altT 非空时走自定义求值闭包（ParametricDerivative
    // 数值导数曲线等派生曲线——分量无 Expr，按源曲线数值微分生成），
    // 优先于 Expr 分量求值；update 采样与绘制均经 evalT，故一处生效。
    std::function<void(double, double &, double &, double &)> altT;
    void evalT(double t, double &ox, double &oy, double &oz) const
    {
        if (altT) { altT(t, ox, oy, oz); return; }
        auto res = [this, t](const std::string &nm) -> double {
            if (nm == tName) return t;
            for (const auto &d : refDeps) {
                if (d.first == nm) return d.second->value;
            }
            return NAN;
        };
        ox = ex.evalXYResolved(0.0, 0.0, res);
        oy = ey.evalXYResolved(0.0, 0.0, res);
        oz = ez.evalXYResolved(0.0, 0.0, res);
    }
    void update() override;
    std::string valueText() const override;
    std::string definitionText() const override;
};

// 多边形（顶点序即边序；值 = 面积）。变换像走 ivx/ivy 缓存。
class GeoPolygon : public GeoElement {
public:
    GeoPolygon() : GeoElement(GeoType::Polygon) { color = {0x2C, 0x6B, 0xD4}; lineThickness = 3; }
    std::vector<GeoPoint *> verts;
    // 163包 GGB对齐第四批：Polyline 开链标记（渲染不闭合、无填充）
    bool polyOpen = false;
    bool image = false;
    std::vector<double> ivx, ivy;
    // 1.0.8.2 三维多边形（Polygon 收到任一 is3D 顶点）：2D 视图跳绘，
    // render3D 按顶点现值投影填充（Newell 法向光照），面积走叉积和
    bool is3D = false;
    // 1.1.3.10 三维 image 顶点缓存（实体∩平面截面等命令产物——截面顶点
    // 不是独立点对象，verts 保持空）；读取一律走 n3()/v3x/v3y/v3z
    bool image3D = false;
    std::vector<double> ix3, iy3, iz3;
    size_t n3() const { return image3D ? ix3.size() : verts.size(); }
    double v3x(size_t i) const { return image3D ? ix3[i] : verts[i]->x; }
    double v3y(size_t i) const { return image3D ? iy3[i] : verts[i]->y; }
    double v3z(size_t i) const { return image3D ? iz3[i] : verts[i]->z; }
    // 区域填充不透明度 0-1（上游 多边形默认 ~15%）。代数区选中行滑杆以
    // "透明度 = 100×(1−fillAlpha)" 呈现：透明度 100 = 填充消失，0 = 最深
    double fillAlpha = 0.15;
    std::function<void(GeoPolygon *)> calc;
    void update() override { if (calc) calc(this); }
    std::string valueText() const override;
    std::string definitionText() const override;
};

} // namespace dreamember
#endif // DREAMEMBER_KERNEL_GEOS_H
