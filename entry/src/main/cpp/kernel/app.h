// app.h — 原生内核控制器：构造列表 + 命令分发 + 视图状态 + 绘图指令输出
#ifndef DREAMEMBER_KERNEL_APP_H
#define DREAMEMBER_KERNEL_APP_H

#include <memory>
#include <string>
#include <vector>
#include <map>
#include <cstdint>
#include <climits>   // 1.6.8 子批四 showStep 用 INT_MAX
#include <random>
#include "kernel/geos.h"   // 150包 EncodeGif89a 用 uint8_t
#include "kernel/view.h"

namespace dreamember {

// 一条绘图指令（C++ -> ArkTS Canvas 的轻量协议，避免每帧过 NAPI 传对象树）
enum class DrawOp {
    Clear = 0,
    Polyline,    // pts[](px,py)
    Segment,     // 两点
    MultiSeg,    // 成对短划：pts 每 4 个为一段（moveTo+lineTo），不连成折线
    CirclePix,   // 圆心+半径（像素）
    FillCircle,  // 实心圆
    Text,        // 文本
    Arc,         // 圆弧（角度工具）：cx,cy,r,start,end（canvas 弧度）
    FillPoly,    // 多边形填充：pts 成对顶点
    TextHalo,    // 文本选中底衬（strokeText 描边）
    TextBg,      // 1.6.8 子批四 SetBackgroundColor：文本背景衬（text=内容，
                 // 绘制端 measureText 量宽画底矩形；随后的 Text 指令画正文）
    Image,       // 158包 图片：pts=px,py,pw,ph（像素矩形），text=标签（ETS 侧
                 // 按标签查缓存的 PixelMap 绘制——位图不进帧协议）
};

struct DrawCmd {
    DrawOp op;
    std::vector<float> pts;    // Polyline: 2n 个；Segment: 4 个；Circle/FillCircle: cx,cy,r；
                               // Arc: cx,cy,r,start,end；Text: x,y
    std::string text;          // Text 内容或颜色（Polyline/Segment/Circle 用 color 字段）
    std::string color;
    float lineWidth = 1.7f;    // 上游：lineThickness/3（真机反馈：线条略细）
    // 1.6.8 子批四：帧内关联对象（render/render3D 对象段打标；线型切虚线/
    // 线透明度后处理用。不序列化——帧协议不变）
    const GeoElement *owner = nullptr;
};

struct Geometry {
    double x = 0, y = 0, r = 0;
};

// 173包 自定义工具宏（工具宏内核三件套）：把一段构造序列录制成可复用
// 命令。params=录制时闭包里的自由输入对象（形参）；script=依构造序的
// input 行（原始标签）；created=每行录制时产出的全部标签（主输出 +
// 多输出命令 extras，重放时按序配对新标签做替换映射）；outLabel=主输出
// （宏调用的返回对象）。持久化：.ggb construction 段头部 <macroDef> 节点
struct MacroDef {
    std::string name;                     // 工具名（命令调用名，分发大小写不敏感）
    std::vector<std::string> params;      // 形参标签（录制时的自由对象标签）
    std::vector<std::string> paramTypes;  // 形参类型（重放校验：point/numeric/...）
    std::string outLabel;                 // 主输出标签（录制时）
    // 一条脚本步：line=原始 input 行；created=该行产出的录制标签（序配对）
    struct Step {
        std::string line;
        std::vector<std::string> created;
    };
    std::vector<Step> script;
};

// 代数区一行：label|type|value|definition
struct AlgebraRow {
    std::string label;
    std::string type;        // point/segment/line/ray/vector/circle/polygon/function/numeric/angle/slider
    std::string value;
    std::string definition;
    // 行级状态由 algebraRows 直填（不按 label 回查——历史重复标签时回查会
    // 错位到别的对象）：可见性 / 画布选中 / 不等式填充透明度百分比
    bool visible = true;
    bool selected = false;
    int fillAlphaPct = -1;   // -1 = 无填充（不显示透明度滑杆）
};

class Kernel {
public:
    Kernel() { geos_.reserve(64); }

    EuclidianView view;
    // 159包 Random 族：内核级 RNG（固定种子 → 序列确定可复现；上游
    // RandomNumberGenerator 同构，GGB 以 RandSeed 种子的随机序列口径）
    std::mt19937 rng_{ 987654321u };
    // 1.0.8.1 三维视图坐标系统（3D 一期；状态独立于 2D view，持久化不含）
    EuclidianView3D view3d;
    std::string lastError;
    // 显示开关（N3：设置面板控制；刻度/轴数字随坐标轴一起开关）
    bool showGrid = true;
    bool showAxes = true;
    // 深色画布（N3：跟随系统色深；近黑对象反白保证可读性）
    bool darkTheme = false;
    // 1.6.8 子批四 构造步协议（SetConstructionStep）：只显示构造步 ≤ n 的
    // 对象（构造步 = geos_ 下标 + 1，与 ConstructionStep 命令同口径）。
    // INT_MAX = 全显（默认）。XML <protoStep val> 往返
    int showStep = INT_MAX;
    // 1.6.8 子批四 SetActiveView：后续视图命令（ZoomIn/ZoomOut/CenterView/
    // Pan/SetAxesRatio）作用视图。1=2D（默认）2=3D（本应用无第二平面视图，
    // 上游 VIEW_EUCLIDIAN2 槽位映射 3D）
    int activeView = 1;
    // 1.6.8 子批四 SetPerspective：透视码（"G"/"3D"/"G3D"…）。want3D 供
    // ETS 轮询（kernelWant3D）切换 view3dOn——本内核无内核→UI 推送通道
    std::string perspective;
    bool want3D = false;
    // 1.6.8 翻案 StartRecord：全局轨迹录制开关（上游 TraceManager.
    // pauseAllTraces 同口径——为真时 recordTraces 不再追加任何点）。
    // 运行态不持久化（上游 StartRecord 亦为 dummy 命令，不入 XML）
    bool tracesPaused = false;
    // 1.6.5 2D 平移/捏合卡顿优化：手势期间的降级渲染开关（仅影响一帧——
    // kernelPan/kernelGestureZoom 的 fast 参数在渲染前置真、渲染后复位）。
    // 为真时 appendGrid 跳过副网格（unit/5 的 0.4px 细线，占网格线段 ~80%
    // 且亚像素抗锯齿最贵），主线/坐标轴/对象照常绘制；抬指后宿主补一次
    // 全量渲染恢复副网格。
    bool gridLOD = false;

    // 角度单位（.ggb <kernel><angleUnit val="degree|radian"> 读侧）：内核内部
    // 统一度制（Rotate/GeoAngle/动画均为度）。radian 文件重放前把保存的数值
    // 乘 180/π；本机导出恒写 degree（写侧不落此字段）
    bool angleRadian = false;

    // 输入一条代数式（用户表达式或命令）。返回是否成功创建对象。
    bool input(const std::string &src);
    // 删除末尾对象（含其全部依赖者，级联）
    void deleteLast();
    // 按 label 删除（代数区操作）；级联删除依赖者。找不到返回 false
    bool deleteByLabel(const std::string &label);
    // 重置视图到标准状态（原点居中、SCALE_STANDARD）
    void resetView() { view.reset(); }
    // 新建：清空全部对象并重置视图（上游 File->New 语义）
    void clearAll();
    // 对象是否隐藏在代数区可见（valueText 永远可得，hidden 只影响画布）
    const std::vector<std::unique_ptr<GeoElement>> &geos() const { return geos_; }

    // 代数区数据
    void algebraRows(std::vector<AlgebraRow> &out) const;
    // 代数区行协议 v2 文本（序列化收进内核，host 测试与 NAPI 共用同一实现）：
    // label|type|value|def|vis|sel[|k=v;k=v]。前六列固定语义；第 7 列起为
    // key=value 对（分号分隔），属性追加不再按对象类型漂移位置列：
    // slider → anim/min/max/step；不等式区域/多边形/角扇形 → fill（百分比）
    std::string algebraText() const;

    // 生成一帧绘制指令（世界->像素转换在本层完成）
    void render(std::vector<DrawCmd> &out);

    // ---- 1.0.8.1 三维视图（3D 一期） ----
    // 生成一帧 3D 绘制指令（世界 → 视轨道相机投影像素，DrawCmd 协议与 2D
    // 共用：底面网格/三轴/曲面网格（画家算法+法向光照）/球柱线框/空间线/
    // 三维点；2D 对象不出现在 3D 帧，3D 对象不出现在 2D 帧）
    void render3D(std::vector<DrawCmd> &out);
    // 3D 点拾取（投影距离最近；仅 is3D 点；outD 回写命中距离）
    GeoPoint *pickPoint3D(double px, double py, double *outD = nullptr);
    // 1.1.3.4 三维非点对象拾取（交点工具等消费）：线族投影段距/Circle3 采样/
    // Sphere 剪影盘/Plane 裁剪多边形点含/Cylinder·Cone 环采样/Surface 网格采样。
    // 点对象不在本函数域（pickPoint3D 优先级更高由调用方裁决）
    GeoElement *pickObject3D(double px, double py);
    // 3D 点拖动（屏幕位移 → 视平面内世界位移；仅自由三维点）
    void movePoint3D(GeoPoint *p, double dxPx, double dyPx);
    // 1.1.3.8 非点对象可拖判定：球=自由心或字面量心；面/实体=inputs 存在
    // 自由三维点（隐式方程平面/字面量实体 calc 闭包静态 → 不可拖，GGB
    // 依赖对象口径）。其他类型一律 false
    bool canDragObject3D(GeoElement *g);
    // 1.1.3.8 非点对象拖动拾取：pickObject3D 命中且实际可拖（球/面/实体），
    // 否则 nullptr（Down 探测回落旋转态）
    GeoElement *pickDrag3D(double px, double py);
    // 1.1.3.8 拖动非点对象（视平面内位移）：球拖心（字面量心平移 image
    // 缓存）/面与实体平移其 inputs 中的自由三维点（多边形输入下钻顶点，
    // GGB 拖多边形语义：只挪自由点，形状随闭包重算跟随）
    void moveObject3D(GeoElement *g, double dxPx, double dyPx);
    void resetView3D() { view3d.reset(); }

    // 141包 轨迹追踪：label 点开/关（开=清缓冲重启记录；关=清缓冲）；
    // clearTraces 清全部缓冲（开关状态保持）。记录钩子 recomputeAll 尾
    // ——拖动/重定义/滑条/动画全路重算汇于此，≈1px 世界距离去重
    void setTrace(const std::string &label, bool on);
    void clearTraces();
    void recordTraces();
    // 1.6.8 子批四：条件显隐/动态颜色重算尾部求值（recomputeAll 调用）
    void evalScriptedProps();
    // 141包 自由点重定义（删旧建新）轨迹态暂存：input() 删旧前置，add()
    // 消费（一次配对；input 入口清陈留态防失败路径残留串位）
    bool traceCarryOn_ = false;
    std::vector<double> traceCarryBuf_;

    // 142包 Locus：Q 路径参数扫掠域（按路径类型取口径）与重采样引擎。
    // 147包 嵌套命令作参深度：0=顶层输入，>0=正在实化嵌套实参
    int inputDepth_ = 0;
    // 147包 最近一次 add() 落地的标签（嵌套实化取 helper 用——递归一次
    // 可能建多对象，按下标取首会错）
    std::string lastAddedLabel_;
    // sweeping_ 挡住采样中嵌套触发的 Locus update（防重入）
    bool locusDomain(GeoElement *path, double &a, double &b);
    void updateLocus(GeoLocus *L);
    // 1.6.7 阶段四 LocusEquation/Envelope 公用扫掠：与 updateLocus 同机制
    //（sweeping_ 防重入、复位后跳过 owner 重算），但采样结果回传调用方
    //（拟合 / 包络交点）而非直接填折线。owner=发起本次扫掠的对象
    bool sweepSamples(GeoElement *owner, GeoPoint *p, GeoPoint *q,
                      std::vector<std::pair<double, double>> &out);
    bool sweeping_ = false;

    // 命中测试：找像素 (px,py) 附近的可拖动自由点；返回 nullptr 表示无。
    // outD 非空时回写命中距离（无命中 1e9）——工具层点/对象就近比较用
    GeoPoint *pickPoint(double px, double py, double *outD = nullptr);
    // N5 对象拾取（长按菜单/工具用）：点以外的最近对象（线段/直线/射线/向量/
    // 圆/多边形/函数）；不在线上返回 nullptr
    GeoElement *pickObject(double px, double py);
    // 158包 图片拾取（单指拖动）：命中矩形内返回最上层图片对象
    GeoImage *pickImage(double px, double py);
    // 158包 图片拖动：中心随手指（抓取偏移由绑定层记存）
    void moveImage(GeoImage *im, double wx, double wy);
    // 173包 图片角柄缩放：右下角柄拖到 (px,py)（位图像素），等比缩放
    //（宽为基准保持当前宽高比），最小 0.1 世界单位。非自由图片不动
    void resizeImagePx(GeoImage *im, double px, double py);
    // 158包 media 库：图片字节按标签键存取；.ggb 打包随行。
    // 173包 官方互通：入字节时若该标签已是图片对象且没有条目名，按字节
    // 魔数补扩展名记到 im->mediaName（官方 <file name> 需要可解码的名字）
    void setMedia(const std::string &key, std::vector<unsigned char> bytes);
    bool getMedia(const std::string &key, std::vector<unsigned char> &out) const;
    const std::map<std::string, std::vector<unsigned char>> &mediaMap() const
    {
        return media_;
    }
    // 打开 .ggb 时 ParseGgbMedia 的原样条目表（条目名 → 字节）：<file name>
    // 按名取字节，xmlElement 消费后搬进 media_ 标签键。不直接进 media_，
    // 免得"条目名"与"标签"两套键混在一张表里（官方 image1.png 与自产标签
    // p 语义不同）
    void setMediaMap(std::map<std::string, std::vector<unsigned char>> m)
    {
        pendingMedia_ = std::move(m);
    }
    // 173包 官方互通写侧：zip 条目表（条目名 → 字节）。图片取其
    // im->mediaName（缺扩展名按字节补），其余键按 dreamember_media_<键>；
    // 与标签键同字节的官方原始名条目不再重复写
    std::map<std::string, std::vector<unsigned char>> mediaEntries() const;
    // 173包 官方图片宽高比回灌（ETS 解码后调）：XML 只存左右角点，高度
    // 按像素宽高比校正，底边保持不动。aspectAuto 未置位的图片忽略
    void fitImageAspect(GeoImage *im, double iw, double ih);
    // 置顶/置底（层序语义：比同层对象更高/更低一层；越界时整体压缩）
    void raiseLayer(GeoElement *g);
    void lowerLayer(GeoElement *g);
    // N5 滑动条手柄拾取（拖动改值）
    GeoNumeric *pickSliderHandle(double px, double py);
    void dragSliderTo(GeoNumeric *n, double px);
    // 拾取的游离状态（kernelPickPoint / kernelDragPointTo 成对使用）
    GeoPoint *pickedPoint() const { return picked_; }
    void clearPicked() { picked_ = nullptr; }
    // 拖动点后重算依随对象（四十五包：路径依附点按投影落轨）
    void movePoint(GeoPoint *p, double wx, double wy);

    // 四十五包 附着/脱离点：p 附到 path 上（参数=指针位置投影）或脱离回
    // 自由点（保留当前坐标）。重算在内部完成，撤销快照由调用点打
    bool attachPoint(GeoPoint *p, GeoElement *path, double wx, double wy);
    bool detachPoint(GeoPoint *p);

    // N5 点选式工具（上游 工具栏模式）：工具 id 见 toolTap；"" = 选择/移动。
    // 换工具即复位待选状态并清除工具拾取的选中特效。二十六包：参数待输入
    // 态（askKind_/askObj_/askPts_）一并复位——弹窗取消=重入同工具复位
    void setTool(const std::string &tool)
    {
        tool_ = tool;
        toolPts_.clear();
        toolObj_ = nullptr;
        toolMacroArgs_.clear();
        askKind_.clear();
        askObj_ = nullptr;
        askPts_.clear();
        for (auto &g : geos_) g->selected = false;
    }
    std::string tool() const { return tool_; }
    // 画布点按一次（已换算世界/像素坐标）。返回 "done|标签,.." / "need|提示" /
    // "err|原因" / "ask|提示"（二十六包：拾取齐了差一个参数——宿主弹参数
    // 框，确认后调 toolParam(v) 完成构造；工具保持激活（上游 行为），换工具
    // 时 setTool 复位。中间拾取的对象点亮 selected 特效，done/err/取消时
    // 统一清除，ask 态保持点亮
    std::string toolTap(double wx, double wy, double px, double py);
    // 1.1.3.2 三维工具状态机（3D 交互一期）：3D 视图点按路由，工具名与 2D
    // 共用 tool_（point3D/segment3D/line3D/ray3D/plane3D，setTool 复位共用）。
    // 点拾取走 pickPoint3D（吸附已有三维点）；空白点按先建三维点——屏幕反解
    // 视射线 ∩ z=0（仰角≈0 射线平行 xy 面时退化取过原点视平面点）。返回协议
    // 同 toolTap（done|/need|/err|）
    std::string toolTap3D(double px, double py);
    // 二十六包 工具第二批：toolTap 返回 "ask|" 后由宿主把用户输入的参数
    // （数字或对象引用，原样进命令表达式）送回这里完成构造。返回协议同
    // toolTap 的 "done|" / "err|"；失败保留 ask 态（弹窗不关、可改再确认），
    // 成功清 ask 态并清点亮。无待输入态返回 "err|"
    std::string toolParam(const std::string &v);

    // 重命名：改标签并同步所有命令参数引用。返回空串=成功，否则错误信息
    std::string rename(const std::string &oldLabel, const std::string &newLabel);
    // 重定义：保持标签与指针身份，用新表达式替换对象定义（上游 redefine）
    bool redefine(const std::string &label, const std::string &expr);
    // 设置滑动条值（步长吸附+钳位，级联重算）
    void setSliderValue(GeoNumeric *n, double v);
    // 二十八包⑤：滑动条四参数原子应用（范围/步长落位后值钳位+吸附+重算）。
    // 逐键 setProp 有自动纠偏（min 抬 max 等），两项同改会互相矛盾；此处
    // 一次校验 max>min 后整体落位。失败返回 false（lastError 已填）
    bool setSliderParams(GeoNumeric *n, double smin, double smax, double sstep,
        double v);

    // N5 显隐 / 动画 / 选中
    bool setVisible(const std::string &label, bool vis);
    bool animateToggle(const std::string &label);   // 返回 toggle 后是否在动画
    bool animTick(double dt);                       // 有 slider 推进返回 true
    // 150包 动画导出 GIF：RGBA 帧序列（w*h*4 连续 * frameCount）→ GIF89a
    // 字节流（256 色中位切量化 + LZW，NETSCAPE2.0 循环）。主机探针含解码
    // 回环校验
    std::string EncodeGif89a(const std::vector<uint8_t> &rgba, int w, int h,
                             int frameCount, int delayMs);
    bool anyAnimating() const;
    // 画布选中特效（单选；label 空串清除）。渲染时对选中对象加亮色加宽描边
    void setSelected(const std::string &label);

    // 通用属性 API（轮 A 防乱重构：之后新增对象属性不再各开一条 NAPI 导出/
    // 协议列，UI 属性面板统一走这两个入口）
    // 对象属性快照 "k=v;k=v"（type/vis/sel/color + fill/min/max/step/anim 按
    // 对象提供）。不含 value/definition：文本可能含 '=' 或 ';'，会破坏
    // key=value 结构。找不到对象返回空串
    std::string propsOf(const std::string &label) const;
    // 写属性。key ∈ {vis, fill, value, min, max, step, anim, color}，val 统一
    // 字符串（数值/布尔由本层解析）。未知对象/键返回 false，lastError 已填
    bool setProp(const std::string &label, const std::string &key, const std::string &val);

    // ---- 173包 自定义工具宏 ----
    // 录制：name=工具名（标识符），outLabel=主输出对象标签。沿 inputs 闭包
    // 回溯，自由对象成为形参，依随对象生成构造脚本。成功 true（lastError
    // 空）；失败 false（lastError 已填：不可录制的对象/非法名/重名等）
    bool defineTool(const std::string &name, const std::string &outLabel);
    // 删除工具（不影响已构造的对象）。失败 false
    bool deleteTool(const std::string &name);
    // 工具重命名（同步引用它的调用只按名分发，无需改对象）。失败 false
    bool renameTool(const std::string &oldName, const std::string &newName);
    // 工具面板列表协议：每行 "name|参数1,参数2|输出说明"；空表返回空串。
    // 输出说明 = 主输出的定义文本（代数区口径）
    std::string macroText() const;
    // 工具名查询（大小写不敏感；快捷建点改写与嵌套实参防劫持共用）
    bool isMacroName(const std::string &name) const;

    // 二十三包 表格视图批量求值（上游 TableValuesView：行=x 取值、列=函数/
    // 非水平直线 f(x)）。labels/xs 均逗号分隔；返回行协议：行间 ';'、格间
    // ','。不可求值列（不等式/竖直线/未知对象）与非有限值一律输出空格串
    std::string tableEval(const std::string &labelsCsv, const std::string &xsCsv);

    // 1.0.7.1 函数值表「显示点」叠加层：spec = "f:0,1,2;g:0,1"（列标签:x
    // 取值序列），空串清空。视图层状态——不入 XML、不进构造、不可拾取；
    // 渲染时按对象当前定义求 y（重定义/拖动随动），非函数/直线列与非有限
    // y 跳过。setXml/clearAll 重建构造时一并清空
    void setTablePoints(const std::string &spec);

    // label → 元素查找（找不到 nullptr）
    GeoElement *lookup(const std::string &label) const;
    GeoPoint *lookupPoint(const std::string &label) const;

    // 六十八包④：命令函数实参解析——先查函数对象（label），查不到且形如
    // 含 x 的表达式时构造匿名函数（GGB 语义：Integral(x^2, 1, 6) 直接
    // 以表达式作函数）。失败置 lastError 返回 nullptr
    GeoFunction *resolveFunctionArg(const std::string &arg);

    // 1.5.5 命令点实参解析（resolveFunctionArg 同构）：标签命中即回；未
    // 命中且实参为 (x,y) 点元组字面量时实化为匿名点（自动命名进构造列表，
    // GGB 同款）再取，arg 槽位回写标签（cmdArgs/XML 重放按标签平铺）。
    // 仅接入无自有元组语义的点参命令（needPts 与圆/三点族）；
    // line/segment/ray/vector 等带字面量端点分支的命令维持
    // lookupPoint 原语义（probe_1083/1087 契约）
    GeoPoint *resolvePointArg(std::string &arg);

    // N4 .ggb 读写：构造列表 ⇄ GeoGebra 兼容 XML（子集；N5 起含射线/向量/
    // 多边形/角/滑动条/交点/变换像，命令经 cmdName/cmdArgs 通用重放）
    std::string getXml() const;
    // 从 XML 重建（先清空）。支持的命令照常重放；不支持的命令及其依赖对象跳过，
    // 跳过数经 skippedOut 返回（可为 nullptr）。返回 false 时 lastError 已填
    bool setXml(const std::string &xml, int *skippedOut);

    // 轮 B 撤销/重做：XML 快照栈（容量 50，快照 = 变更前 getXml()）。
    // 离散变更（输入/重定义/删除/改名/显隐/清空/工具作图）由内核在变更点
    // 自动打点，且只有变更成功才入栈（失败输入不留步）；连续变更（拖点/
    // 滑杆拖动/透明度拖动）内核无法分辨手势边界，由宿主在首次变更前调
    // pushUndo() 打点。.ggb 打开经 clearUndoHistory() 清栈（上游 语义）
    void pushUndo();               // 宿主手动打点（清空重做栈）
    bool undoStep();               // 回退一步；空栈返回 false
    bool redoStep();               // 前进一步；空栈返回 false
    void clearUndoHistory();
    int undoDepth() const { return static_cast<int>(undoStack_.size()); }
    int redoDepth() const { return static_cast<int>(redoStack_.size()); }

private:
    std::vector<std::unique_ptr<GeoElement>> geos_;
    // 173包 自定义工具宏表（名大小写不敏感唯一；随 .ggb <macroDef> 往返，
    // clearAll 一并清空）
    std::vector<MacroDef> macros_;
    const MacroDef *findMacro(const std::string &nameLower) const;
    // 宏重放：args=实参（标签或数值字面量），outName=调用行左部标签（裸
    // 调用为空，主输出用自动名）。产物是真对象（依赖随动天然成立）。
    // 成功 true 且 lastAddedLabel_=主输出标签；失败 false（已建产物回滚）
    bool macroReplay(const MacroDef &m, const std::vector<std::string> &args,
                     const std::string &outName);
    // 重放失败回滚：删 baseline 之外本轮新建对象（倒序级联）
    void macroRollback(const std::vector<std::string> &baseline);
    // 158包 图片 media 库（键=图片对象标签；.ggb 打包条目名取
    // im->mediaName，缺省 dreamember_media_<键>）
    std::map<std::string, std::vector<unsigned char>> media_;
    // 173包 打开 .ggb 时待消费的原样条目表（条目名 → 字节）
    std::map<std::string, std::vector<unsigned char>> pendingMedia_;
    GeoPoint *picked_ = nullptr;

    // 撤销/重做快照栈（存变更前的完整 XML）
    std::vector<std::string> undoStack_;
    std::vector<std::string> redoStack_;
    int undoSuspend_ = 0;   // >0 = setXml 重放/redefine 内部 input 期间不自动打点
    // 轮D 反馈③：inputImpl refs 分支自动物化的空单元格数（redefine 的
    // "恰好一个对象"校验与 made 定位需计入；inputImpl 入口清零）
    int autoCells_ = 0;
    void commitUndoSnapshot(const std::string &pre);
    bool inputImpl(const std::string &srcRaw);   // input 的解析主体（打点在包装层）

    // N5 点选式工具状态
    std::string tool_;
    std::vector<GeoPoint *> toolPts_;
    GeoElement *toolObj_ = nullptr;
    // 173包 宏放置流实参（tool_ = "macro:工具名" 时逐个点选对象累积）
    std::vector<std::string> toolMacroArgs_;

    // 二十六包 工具第二批参数待输入态：kind=工具名（rotate/dilate/
    // circleRadius/segLength/angleSize，空=无）；askObj_=变换对象（可空），
    // askPts_=已拾取点（旋转/位似=中心，定角=边点+顶点，圆半径/定长=锚点）。
    // 弹窗期间 canvas 点按被宿主 scrim 挡住，这里仍防御悬空（toolParam 前
    // 经 toolListed 校验）
    std::string askKind_;
    GeoElement *askObj_ = nullptr;
    std::vector<GeoPoint *> askPts_;

    // 多输出命令（Intersect/Tangent 无名创建）的额外对象，add 后统一入列
    std::vector<std::unique_ptr<GeoElement>> extras_;

    std::string nextLabelFor(GeoType t);
    void recomputeAll();
    // 1.0.7.1 滑条范围对象引用动态联动：重算后按 sminRef/smaxRef 引用对象
    // 当前值刷新范围并钳位；值有变时依赖者再跑一遍级联（封顶 4 防互引震荡）
    void refreshSliderRefBounds();
    // 函数值表叠加点列（列标签 → x 取值序列，世界坐标）
    std::vector<std::pair<std::string, std::vector<double>>> tablePtCols_;
    void appendTablePoints(std::vector<DrawCmd> &out) const;
    // 级联删除：把引用 dead 的依赖者一并移除（循环直到无人引用）
    void cascadeErase(GeoElement *dead);
    // 添加对象并重算
    GeoElement *add(std::unique_ptr<GeoElement> made, const std::string &name);
    // extras_ 自动命名并入构造列表（多输出命令收尾）
    void flushExtras();
    // 工具点按时空白处先建自由点（上游 行为）
    GeoElement *makeFreePoint(double wx, double wy);
    std::string toolTapImpl(double wx, double wy, double px, double py);
    // ask 态防御：指针仍在构造列表（未被级联删除）
    bool toolListed(GeoElement *e) const;
    void eraseGeo(GeoElement *e);
    // 两对象求交：全部交点（≤cap 个）按序输出；成功返回 true
    bool intersectAll(GeoElement *o1, GeoElement *o2,
                      std::vector<std::pair<double, double>> &pts, int cap = 16);
    // 第 nth 个交点（0 起）
    bool intersectAt(GeoElement *o1, GeoElement *o2, int nth, double &ox, double &oy);
    // 变换像构造：obj 的像对象（点/线段/直线/圆/多边形），不支持时返回空。
    // map=点映射；rmul=半径倍率（Dilate 用，缺省恒 1）；extraDep/extraDep2=额外依赖
    // （中心点/向量/动态数值——进 inputs 保证级联删除与重算）
    using MapFn = std::function<std::pair<double, double>(double, double)>;
    std::unique_ptr<GeoElement> makeImage(GeoElement *obj, const std::string &cmd,
                                          const std::vector<std::string> &args, const MapFn &map,
                                          const std::function<double(double)> &rmul = std::function<double(double)>(),
                                          GeoElement *extraDep = nullptr,
                                          GeoElement *extraDep2 = nullptr);
    // 1.1.3.11 三维变换像（makeImage 3D 版）：Point3D/Segment/Ray/Vector/
    // Line3/Polygon3D/Solid/Sphere/Circle3；map3=(x,y,z)→出参 (x',y',z')。
    // 线段/射线/向量像置 lives3D（2D 视图跳绘），其余类型本就 3D 专属或
    // is3D 标记；不支持类型返回空。1.1.3.16 Dilate 3D：extraDep2（第二
    // 依赖，如因子数值对象）+ rmul3（半径类长度缩放，空=等距）
    using MapFn3 = std::function<void(double, double, double, double &,
                                      double &, double &)>;
    using RmulFn3 = std::function<double(double)>;
    std::unique_ptr<GeoElement> makeImage3D(GeoElement *obj, const std::string &cmd,
                                            const std::vector<std::string> &args,
                                            const MapFn3 &map3,
                                            GeoElement *extraDep = nullptr,
                                            GeoElement *extraDep2 = nullptr,
                                            const RmulFn3 &rmul3
                                                = RmulFn3());
    // 滑动条落位：按已有 slider 数堆叠（画布左上区域）
    void placeSlider(GeoNumeric *n);

    // 命令处理：cmd=命令名（保留大小写前的形式），args=逗号分隔参数
    // 命中返回 true（成功与否看 lastError 与返回对象）
    bool tryCommand(const std::string &cmdLower, const std::string &args,
                    const std::string &name, std::unique_ptr<GeoElement> &made);

    // 1.0.8.2 隐式线性平面方程提取（x+y+z=d 裸输入与 Plane(lhs,rhs) 命令
    // 共用）：lhs/rhs refs 模式解析，refs 须含 z 且除 z 外全为数值对象
    //（滑条随动），一次式系数采样提取并校验线性。返回 1=成功（out 已填，
    // src 为定义原文）；0=不是平面方程（err 未动，调用方回落既有分支）；
    // -1=识别为平面方程但非法（err 已填文案）。1.1.3.1 allowXY：命令分支
    // 传 true 放行 x/y 原生变量（竖直面 Plane(x,1)——x/y 是原生变量不进
    // refs，旧 hasZ 门误拒）；裸方程路径不传（维持旧拒绝口径）
    int tryPlaneLinear(const std::string &lhsS, const std::string &rhsS,
                       const std::string &src, std::unique_ptr<GeoElement> &out,
                       std::string &err, bool allowXY = false);

    // N4 .ggb XML 重放辅助
    void xmlApplyStyle(GeoElement *e, const std::string &inner);
    // headTag = <command ...> 开标签属性文本；body = 开标签之后的内部内容
    void xmlCommand(const std::string &headTag, const std::string &body, int *skipped);
    void xmlElement(const std::string &type, const std::string &label,
                    const std::string &inner, int *skipped);
    // 173包 官方互通：把 <file name> 指向的待消费条目搬进 media_ 标签键，
    // 并记下条目名（旧版命令重放创建的图片也要搬——element 那时只刷样式）
    void imageTakeMedia(const std::string &label, const std::string &inner,
                        GeoImage *im);

    static Geometry CircleGeom(const GeoCircle &c, const EuclidianView &v);
    void appendFunctionPlot(const GeoFunction &f, std::vector<DrawCmd> &out,
                            bool sel = false) const;
    // 1.2.0.2 圆锥曲线 2D 采样绘制（椭圆/双曲线/抛物线参数折线）
    void appendConic2Plot(const GeoConic2 &cn, std::vector<DrawCmd> &out,
                          bool sel = false) const;
    // 1.0.6.3 图表列表绘制（bar/hist/line/scatter/box/stem；普通列表不画）
    void appendChartPlot(const GeoList &L, std::vector<DrawCmd> &out,
                         const std::string &selHalo) const;
    // N6 批次⑤：不等式区域（填充 + 虚线/实线边界，含竖直半平面）
    void appendInequalityPlot(const GeoFunction &f, std::vector<DrawCmd> &out) const;
    void appendGrid(std::vector<DrawCmd> &out) const;
    void appendTickMarks(std::vector<DrawCmd> &out) const;
};

} // namespace dreamember
#endif // DREAMEMBER_KERNEL_APP_H
