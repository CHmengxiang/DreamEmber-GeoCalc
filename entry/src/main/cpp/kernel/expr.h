// expr.h — N1 阶段的双精度表达式求值器（变量仅 x）
#ifndef DREAMEMBER_KERNEL_EXPR_H
#define DREAMEMBER_KERNEL_EXPR_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace dreamember {

// ---------- 矩阵算术求值（1.0.6.2） ----------
// 标量或矩阵的一次性求值结果：name=expr 赋值分支在引用含矩阵对象时经
// evalVal 定型（Expr 本体是 double 求值器，矩阵不走它）。矩阵行主序存
// vals，与内核 GeoList::values 同布局。
struct ExprVal {
    bool isMat = false;
    double num = 0.0;
    std::vector<double> vals;
    int rows = 0, cols = 0;
};
using ValResolve = std::function<bool(const std::string &, ExprVal &)>;

// 148包 复数通道（复数二期上）：复求值结果 {re,im}。resolve 按名回填
//（复数点/数值引用、i 虚数单位；查不到返回 false）
struct CxVal {
    double re = 0, im = 0;
};
using CxResolve = std::function<bool(const std::string &, CxVal &)>;

// 支持 + - * / ^、一元正负、隐式乘法（2x、2sin(x)、(1+x)(2-x)）、
// 常用一元函数与常量 pi/π/e。NaN/Inf 由 double 运算自然产生，
// 供绘图断点（渐近线/间断）检测使用。
// 轮 D：对象标签引用（表格公式 B1=A1+1）——refs 模式下，非 x/y/常量/
// 函数的标识符收进 refs()（Ref 节点），求值经 evalResolved 的查值回调。
class Expr {
public:
    struct Node;   // 表达式树节点（实现见 expr.cpp）

    bool parse(const std::string &src, std::string &err);
    // 带"参数"的解析：src 里出现的标识符 param（如 Sequence 的循环变量 k）
    // 被绑定为参数节点，求值时由 eval 的第二实参提供
    bool parse(const std::string &src, std::string &err, const std::string &param);
    // refs 模式：未知标识符不再报错，记入 refs() 并解析为 Ref 节点
    //（调用方负责校验标签存在与类型）。param 与 allowRefs 可同用
    bool parse(const std::string &src, std::string &err, const std::string &param,
               bool allowRefs);
    double eval(double x) const;
    double eval(double x, double param) const;
    // 两变量求值（批次⑥：含 y 的不等式区域，如 x^2+y^2<r^2）
    double evalXY(double x, double y) const;
    // 带 Ref 求值：resolve(名字) 返回对象当前值；解析失败/无 resolver 时 Ref=NaN
    double evalResolved(double x,
                        const std::function<double(const std::string &)> &resolve) const;
    // 1.5.5 用户函数调用求值：同上，另以 fnApply(函数名, 实参值) 解析
    // UserCall 节点（f(2) → 调用方回填 GeoFunction 求值）；无 fnApply 时
    // UserCall=NaN（旧路径对含 UserCall 的树透明降级）
    double evalResolved(double x,
                        const std::function<double(const std::string &)> &resolve,
                        const std::function<double(const std::string &, double)> &fnApply) const;
    // 两变量 + Ref 求值（1.0.7.1 链式不等式区域的滑条引用条件）
    double evalXYResolved(double x, double y,
                          const std::function<double(const std::string &)> &resolve) const;
    // 矩阵算术求值：resolve 按名回填标量/矩阵（查不到返回 false）。支持
    // 同型矩阵 + -、矩阵×矩阵（内维相符）、矩阵×标量（两侧）、矩阵÷标量、
    // 一元负、方阵非负整数次幂；函数实参遇矩阵或其余组合返回 false
    //（调用方给文案）。表达式须不含 x/y（调用侧 containsX/Y 把关）
    bool evalVal(const ValResolve &resolve, ExprVal &out) const;
    // 148包 复数通道求值：镜像 evalVal 走树，复域 + − × ÷ ^；函数调用/
    // 比较/If/含 x/y/Param 一律 false（调用方给专用文案）。^ 整数指数走
    // 复乘平方快速幂（精确），其余极坐标主值；除零口径与 DivC 一致 (0,0)
    bool evalCx(const CxResolve &resolve, CxVal &out) const;
    // 156包 复函数求值：同 evalCx 但 Param 节点取 pv（f(z)=… 体内 z
    // 形参绑定实参值）
    bool evalCxP(const CxResolve &resolve, const CxVal &pv, CxVal &out) const;
    // 157包 复域采样：同 evalCx 但 Var（x）节点取 xv（实变量表达式在
    // 复样本点上求值，配合体内 i 引用固定 (0,1)）
    bool evalCxX(const CxResolve &resolve, const CxVal &xv, CxVal &out) const;
    bool containsX() const { return hasX_; }
    bool containsY() const { return hasY_; }
    bool empty() const { return !root_; }
    const std::string &text() const { return text_; }
    // refs 模式解析出的对象标签（按首次出现序、去重；非 refs 模式为空）。
    // 1.5.5 UserCall 的函数名一并记入 refs（调用方据此校验函数存在）
    const std::vector<std::string> &refs() const { return refs_; }
    // 1.5.5 refs 模式解析出的用户函数调用名（f(2) 的 f；按首次出现序去重）
    const std::vector<std::string> &fnCalls() const { return fnCalls_; }
    // 1.5.5 树根是否为单参用户函数调用（裸 f(2) 建图上点判定）；命中填
    // 函数名，并把实参子树深拷进 argOut 供独立求值
    bool rootUserCall(std::string &name, Expr &argOut) const;
    // 表达式是否为一次式 k*x+m（常数式 k=0 也算）；成功填 k/m
    bool linearCoef(double &k, double &m) const;
    // 顶层是否为比较/逻辑节点（1.0.6.4 布尔对象标记：代数区显示 true/false）
    bool isBoolLike() const;
    // 1.6.9 IsVertexForm：语法判定是否为「顶点式」a(x+c)²+d（上游
    // AlgoIsVertexForm 口径：剥常数项/常数因子后须为 (x+C)² 或 (C−x)²）
    bool isVertexForm() const;
    // 同上，仅判定（不含常数式的歧义时也返回 true，k=0 表示水平线）
    bool linearCoef() const
    {
        double k = 0, m = 0;
        return linearCoef(k, m);
    }

private:
    std::shared_ptr<const Node> root_;
    bool hasX_ = false;
    bool hasY_ = false;
    std::string text_;
    std::vector<std::string> refs_;
    std::vector<std::string> fnCalls_;
};

// 命令调用名判定（expr.cpp 内 tryCommand 全集小写表）：表达式解析用它
// 报命令专用文案；1.0.6.3 起快捷建点 "X(u,v)" 改写也用它排除命令名
bool IsCommandCallName(const std::string &n);

// ---------- 键盘线性输入的预解析（第七包，上游 模板键的文本形式） ----------
// 引号串内（Text 文本）一律不动。三条规则：
//   $A$1 → A1          单元格绝对引用标记（本内核无复制语义，纯去标记）
//   0.(3) → (3/9)      循环小数 → 精确分数（1.2(34) → (1+232/990)）
//   1 3/4 → 1+3/4      带分数（整数 空白 分数 → 加法；须在去空白前做）
std::string PreprocessInput(const std::string &in);

// 把独立标识符 "ans" 替换为上一答案的字面量（上游 ans 变量；初值 0）。
// 由提交流程与 CAS 求值回填 SetAnsValue。
std::string ReplaceAns(const std::string &in);
double GetAnsValue();
void SetAnsValue(double v);

// s[p] 起是否希腊字母（U+0370–U+03FF）的 UTF-8 双字节序列。
// π（0xCF 0x80）除外——它是常量，由 tokenizer 单独处理。
// 希腊键盘（第八包）：α β γ 等作标识符（对象名/变量名）参与求值。
bool IsGreekAt(const std::string &s, size_t p);

} // namespace dreamember
#endif // DREAMEMBER_KERNEL_EXPR_H
