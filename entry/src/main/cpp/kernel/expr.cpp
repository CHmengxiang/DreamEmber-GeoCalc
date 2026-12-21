// expr.cpp — 双精度迷你表达式求值器：tokenizer + 递归下降解析
#include "kernel/expr.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cctype>
#include <cstdio>
#include <functional>
#include <random>
#include <cstdlib>
#include <vector>

namespace dreamember {

struct Expr::Node {
    enum class Kind { Num, Var, YVar, Param, Ref, Bin, Call, If, UserCall };
    Kind kind = Kind::Num;
    double num = 0.0;
    bool isBool = false;   // 布尔字面量 true/false（1.0.6.5）：仍按 1/0 求值，
                           // 顶层时 isBoolLike 为真 → 值列显示 true/false
    char op = 0;
    std::string name;   // Var/YVar/Param 无用；Ref=对象标签；Call/UserCall=函数名
    std::unique_ptr<Node> l, r;
    std::vector<std::unique_ptr<Node>> args;   // Call 的实参表（1~2 参）；
                                               // If：args[0]=条件 args[1]=则 args[2]=否则（可缺）
                                               // UserCall：args[0]=实参（单参，GeoFunction 单变量口径）
};

namespace {

// ---------- 键盘线性输入预解析（expr.h 声明） ----------

constexpr double kPi = 3.14159265358979323846;

// 引号串内（Text 的文本内容）不动
std::string StripDollar(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    bool inStr = false;
    for (char c : s) {
        if (c == '"') inStr = !inStr;
        if (!inStr && c == '$') continue;   // $A$1 → A1（绝对引用标记）
        out.push_back(c);
    }
    return out;
}

bool DigitsULL(const std::string &s, size_t from, size_t to, unsigned long long &out)
{
    if (from >= to || to - from > 15) return false;
    unsigned long long v = 0;
    for (size_t i = from; i < to; ++i) {
        if (!isdigit((unsigned char)s[i])) return false;
        v = v * 10 + (unsigned long long)(s[i] - '0');
    }
    out = v;
    return true;
}

// 循环小数：数字.数字(数字) → 精确分数表达式。
// 0.(3) → (3/9)；1.2(34) → (1+232/990)；10.2(34) → (10+234/990)。
// 函数调用/隐式乘法的括号（f(3)、2(3)）因点分隔要求不会误伤。
std::string ExpandRepeating(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    bool inStr = false;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '"') { inStr = !inStr; out.push_back(c); ++i; continue; }
        if (inStr || c != '(') { out.push_back(c); ++i; continue; }
        // '(' 前须为「数字.数字」或「.」紧随数字的小数点结构
        size_t dot = std::string::npos;
        size_t nonrepFrom = i, nonrepTo = i;
        if (i > 0 && s[i - 1] == '.') {
            dot = i - 1;                        // 0.() 空非循环位
            nonrepFrom = nonrepTo = i;
        } else if (i > 0 && isdigit((unsigned char)s[i - 1])) {
            size_t k = i;
            while (k > 0 && isdigit((unsigned char)s[k - 1])) --k;
            if (k > 0 && s[k - 1] == '.') {
                dot = k - 1;
                nonrepFrom = k;
                nonrepTo = i;
            }
        }
        size_t repEnd = (dot != std::string::npos) ? s.find(')', i + 1)
                                                   : std::string::npos;
        unsigned long long rep = 0, nonrep = 0, intPart = 0;
        // 非循环位可为空（0.(3) 形态）
        const bool nonrepOk = nonrepTo == nonrepFrom
            || DigitsULL(s, nonrepFrom, nonrepTo, nonrep);
        if (repEnd == std::string::npos
            || !DigitsULL(s, i + 1, repEnd, rep)
            || !nonrepOk) {
            out.push_back(c);
            ++i;
            continue;
        }
        size_t j = dot;
        while (j > 0 && isdigit((unsigned char)s[j - 1])) --j;
        if (j == dot || !DigitsULL(s, j, dot, intPart)) {
            out.push_back(c);
            ++i;
            continue;
        }
        const size_t nDig = nonrepTo - nonrepFrom;
        const size_t rDig = repEnd - i - 1;
        unsigned long long pow10n = 1, pow10r = 1;
        for (size_t d = 0; d < nDig; ++d) pow10n *= 10;
        for (size_t d = 0; d < rDig; ++d) pow10r *= 10;
        const unsigned long long concat = nonrep * pow10r + rep;
        // 循环部分值 = (concat - 非循环部分) / (10^|n|·(10^|r|-1))
        const unsigned long long num = concat - nonrep;
        const unsigned long long den = pow10n * (pow10r - 1);
        if (den == 0 || concat < nonrep) {   // 0 次循环或溢出守卫：不展开
            out.push_back(c);
            ++i;
            continue;
        }
        // 括号策略：默认裸写（"3/9"、"1+232/990"，优先级天然正确，且整串
        // 替换结果不会以 '(' 开头撞点语法）；乘性上下文（前缀 * / ^ 或后缀
        // ^ ! % °）或负整数部分才整体加括号
        const bool negPrefix = j > 0 && s[j - 1] == '-';
        bool needParen = j > 0
            && (s[j - 1] == '*' || s[j - 1] == '/' || s[j - 1] == '^');
        if (repEnd + 1 < s.size()) {
            const char nx = s[repEnd + 1];
            if (nx == '^' || nx == '!' || nx == '%'
                || (unsigned char)nx == 0xC2) needParen = true;
        }
        // 替换串回退：从整数段起点到 '(' 之间已逐字发出的字符
        out.resize(out.size() - (i - j));
        const std::string frac = std::to_string(num) + "/" + std::to_string(den);
        if (intPart == 0) {
            out += needParen ? "(" + frac + ")" : frac;
        } else if (negPrefix) {
            if (!out.empty() && out.back() == '-') out.pop_back();
            out += "-(" + std::to_string(intPart) + "+" + frac + ")";
        } else {
            const std::string body = std::to_string(intPart) + "+" + frac;
            out += needParen ? "(" + body + ")" : body;
        }
        i = repEnd + 1;
    }
    return out;
}

// 带分数：整数 空白+ 分子/分母 → 整数+分子/分母（须在去空白前做）
std::string ExpandMixedNumbers(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    bool inStr = false;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '"') { inStr = !inStr; out.push_back(c); ++i; continue; }
        if (inStr || !isdigit((unsigned char)c)) { out.push_back(c); ++i; continue; }
        size_t q = i;
        while (q < s.size() && isdigit((unsigned char)s[q])) ++q;   // 整数段
        size_t w = q;
        while (w < s.size() && isspace((unsigned char)s[w])) ++w;
        size_t n2 = w;
        while (n2 < s.size() && isdigit((unsigned char)s[n2])) ++n2;   // 分子段
        if (w > q && n2 > w && n2 < s.size() && s[n2] == '/'
            && n2 + 1 < s.size() && isdigit((unsigned char)s[n2 + 1])) {
            size_t d2 = n2 + 1;
            while (d2 < s.size() && isdigit((unsigned char)s[d2])) ++d2;
            // 负带分数：-1 1/2 语义为 -(1+1/2)=-1.5（上游 同款），须整体加括号，
            // 否则改写成 -1+1/2 会变成 -0.5；前导 '-' 已按普通字符发出，回退之。
            // 乘性上下文（前缀 * / ^、后缀 ^ ! % °）同样需要整体括号
            const bool neg = i > 0 && s[i - 1] == '-';
            bool needParen = i > 0
                && (s[i - 1] == '*' || s[i - 1] == '/' || s[i - 1] == '^');
            if (d2 < s.size()) {
                const char nx = s[d2];
                if (nx == '^' || nx == '!' || nx == '%'
                    || (unsigned char)nx == 0xC2) needParen = true;
            }
            if (neg && !out.empty() && out.back() == '-') out.pop_back();
            const std::string body = s.substr(i, q - i) + "+" + s.substr(w, d2 - w);
            if (neg) {
                out += "-(" + body + ")";
            } else {
                out += needParen ? "(" + body + ")" : body;
            }
            i = d2;
            continue;
        }
        out += s.substr(i, q - i);
        i = q;
    }
    return out;
}

} // namespace

std::string PreprocessInput(const std::string &in)
{
    return ExpandMixedNumbers(ExpandRepeating(StripDollar(in)));
}

// 上一答案（上游 ans）：静态存储，供 input 提交流程与 CAS 求值回填
namespace {
double g_ansValue = 0.0;
}

double GetAnsValue()
{
    return g_ansValue;
}

void SetAnsValue(double v)
{
    g_ansValue = v;
}

// 希腊字母（U+0370–U+03FF）UTF-8 双字节判定：首字节 0xCE（U+0380–03BF）
// 或 0xCF（U+03C0–03FF）+ 合法续字节；0xCF 0x80 = π 是常量，排除在外。
bool IsGreekAt(const std::string &s, size_t p)
{
    if (p + 1 >= s.size()) return false;
    const unsigned char b0 = (unsigned char)s[p];
    const unsigned char b1 = (unsigned char)s[p + 1];
    if (b0 == 0xCE) return b1 >= 0x80 && b1 <= 0xBF;
    if (b0 == 0xCF) return b1 >= 0x81 && b1 <= 0xBF;   // 0x80 = π
    return false;
}

std::string ReplaceAns(const std::string &in)
{
    static const char kKey[] = "ans";
    std::string out;
    out.reserve(in.size() + 16);
    size_t i = 0;
    bool inStr = false;
    while (i < in.size()) {
        const char c = in[i];
        if (c == '"') { inStr = !inStr; out.push_back(c); ++i; continue; }
        if (!inStr && in.compare(i, 3, kKey) == 0
            && (i == 0 || !(isalnum((unsigned char)in[i - 1]) || in[i - 1] == '_'
                || (unsigned char)in[i - 1] >= 0x80))
            && (i + 3 >= in.size()
                || !(isalnum((unsigned char)in[i + 3]) || in[i + 3] == '_'
                    || (unsigned char)in[i + 3] >= 0x80))
            // 赋值左侧的 "ans=" 不替换：留给保留名检查报错（上游 同款禁占）
            && !(i + 3 < in.size() && in[i + 3] == '=')) {
            char buf[48];
            snprintf(buf, sizeof(buf), "(%.17g)", GetAnsValue());
            out += buf;
            i += 3;
            continue;
        }
        out.push_back(c);
        ++i;
    }
    return out;
}

namespace {

// 函数名 → 参数个数上限/下限（N6 扩充多参：mod/min/max/gcd/lcm/atan2/log(x,b)）
// 158包：函数名大小写不敏感（Mod/GCD/LCM/Mod 与 mod/gcd/lcm 同——上游
// GGB 函数名不分大小写；对象标签 refs 仍大小写敏感，仅内置函数匹配降级）
bool FnArity(const std::string &n, int &lo, int &hi)
{
    std::string low;
    low.reserve(n.size());
    for (char ch : n) low += (char)tolower((unsigned char)ch);
    if (low == "mod" || low == "gcd" || low == "lcm" || low == "atan2"
        || low == "ncr" || low == "npr") { lo = 2; hi = 2; return true; }
    if (low == "log") { lo = 1; hi = 2; return true; }
    if (low == "min" || low == "max") { lo = 2; hi = 2; return true; }
    if (low == "random") { lo = 0; hi = 0; return true; }
    // 168包 1.6.4：函数族与文本族批（上游 ParserFunctionsFactory 口径）
    // round(x,y) 双参保留 y 位小数；nroot(x,n) 任意次根；atan2d 度制双参
    if (low == "round") { lo = 1; hi = 2; return true; }
    if (low == "nroot" || low == "atan2d" || low == "arctan2d"
        || low == "arctan2") { lo = 2; hi = 2; return true; }
    lo = 1;
    hi = 1;
    static const char *kFns[] = { "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh",
                                  "tanh", "exp", "ln", "log10", "sqrt", "abs", "sign",
                                  "floor", "ceil", "round", "isprime",
                                  // 166包 GGB对齐第五批包3：内置函数差集第一批
                                  //（上游 ParserFunctionsFactory 口径；cot/cotan 同义、
                                  // cosec/csc、cosech/csch 同义、sgn=sign 别名）
                                  "cot", "cotan", "sec", "csc", "cosec", "sech", "coth",
                                  "csch", "cosech", "asinh", "acosh", "atanh", "cbrt",
                                  "sgn", "fractionalpart", "deg", "log2",
                                  // 168包 1.6.4：函数族补齐——度制反三角 8
                                  //（asind/arcsind、acosd/arccosd、atand/arctand、
                                  // atan2d/arctan2d 度制双参）+ 全名/别名 12
                                  //（arcsin/arccos/arctan、arcsinh/arccosh/arctanh、
                                  // arctan2、cotanh、ld、lg、real、imaginary）
                                  "asind", "arcsind", "acosd", "arccosd", "atand",
                                  "arctand", "atan2d", "arctan2d", "arcsin", "arccos",
                                  "arctan", "arcsinh", "arccosh", "arctanh", "arctan2",
                                  "cotanh", "ld", "lg", "real", "imaginary",
                                  // 1.6.6：特殊函数原生单参（erf/gamma/Heaviside/Dirac）
                                  // gamma(a,x) 双参走 CAS 命令不进 FnArity
                                  "erf", "gamma", "heaviside", "dirac" };
    for (const char *f : kFns) {
        if (low == f) return true;
    }
    return false;
}

} // namespace

// 命令调用名判定（六十九包②）：tryCommand 分发链全量小写名（1.6.5
// 全量同步：409 分支名 + 表达式级保留项，min/max 除外——两数形式回落表达式
// 路径，入表会让嵌套数值实参被实化拦截失败）。1.6.3 新增 17 名（统计分解
// 族 meanx/meany/sdx/sdy/samplesdx/samplesdy/sigmaxx/sigmaxy/sigmayy、
// fitlinex/fitliney/fitimplicit、zipf、inversezipf/inversepascal/
// inversehypergeometric/inversebinomialminimumtrials）；1.6.4 新增 11 名
//（文本族 latex/surdtext/scientifictext/verticaltext/rotatetext/ordinal/
// replaceall/lettertounicode/texttounicode/unicodetoletter/unicodetotext）；
// 1.6.5 新增 7 名（几何·3D affineratio/axes/planebisector/top/bottom/
// ends/height）。表达式解析遇 Name( 命中
// 此表时不再报「未知函数」，改报命令语义的专用文案（命令不可嵌入表达式/
// 作为对象引用参与运算）——「Integral(x,1,6)x 在 Integral 右边插字符」类
// 编辑破坏的报错从误导的「未知函数」改为可理解提示。
// 大小写不敏感（与命令分发 ToLower 同规）。1.0.6.3 起导出（expr.h），
// 快捷建点 "X(u,v)" 改写用同一张表排除命令名
bool IsCommandCallName(const std::string &n)
{
    static const char *kCmds[] = {
        "absc", "addc", "angle", "anglebisector", "angularbisector", "anova",
        "append", "applymatrix", "arc", "area", "arecollinear", "areconcurrent",
        "areconcyclic", "arecongruent", "areequal", "areparallel", "areperpendicular", "arg",
        "asymptote", "barchart", "barycenter", "bernoulli", "beta", "betadist",
        "beziercurve", "binomial", "binomialcoefficient", "binomialdist", "boxplot", "cauchy",
        "ceil", "center", "centroid", "chisquared", "chisquaredtest", "circle",
        "circlearc", "circlesector", "circulararc", "circularsector", "circumcircle", "circumcirclearc",
        "circumcirclesector", "circumcirculararc", "circumcircularsector", "circumference", "closestpoint", "coefficients",
        "column", "completesquare", "complex", "complexroot", "complexroots", "cone",
        "coneinfinite", "conic", "conjugate", "conjugatediameter", "contingencytable", "continuedfraction",
        "correlationcoefficient", "countif", "covariance", "cross", "csolve", "cube",
        "curvature", "curvaturevector", "curve", "curvecartesian", "cylinder", "cylinderinfinite",
        "defined", "definetool", "degree", "deletetool", "denominator", "derivative",
        "det", "determinant", "diameter", "difference", "dilate", "dimension",
        "direction", "directrix", "distance", "div", "divc", "division",
        "divisors", "divisorssum", "dodecahedron", "dot", "dotplot", "drop",
        "eccentricity", "element", "ellipse", "erlang", "excentricity", "expand",
        "exponential", "extremum", "factor", "factors", "fdistribution", "first",
        "firstaxis", "firstaxislength", "fit", "fitexp", "fitgrowth", "fitimplicit",
        "fitline", "fitlinex", "fitliney", "fitlog", "fitlogistic", "fitpoly", "fitpow", "fitsin", "flatten",
        "floor", "focus", "formulatext", "fractiontext", "frequency", "frequencypolygon",
        "frequencytable", "frombase", "function", "gamma", "geometricmean", "harmonicmean",
        "histogram", "histogramright", "hyperbola", "hypergeometric", "icosahedron", "identity",
        "if", "im", "image", "implicitcurve", "implicitderivative", "incircle",
        "indexof", "infinitecone", "infinitecylinder", "inflectionpoint", "insert", "integral",
        "integralbetween", "interiorangles", "intersect", "intersectcircle", "intersection", "intersectionpaths",
        "inversebeta", "inversebinomial", "inversebinomialminimumtrials", "inversecauchy", "inversechisquared", "inverseerlang", "inverseexponential",
        "inversefdistribution", "inversegamma", "inversehypergeometric", "inverselogistic", "inverselognormal", "inversenormal",
        "inversepascal", "inversepoisson", "inversetdistribution", "inversetriangular", "inverseuniform", "inverseweibull",
        "inversezipf", "invert", "isdefined",
        "isfactored", "isinregion", "isinteger", "iteration", "iterationlist", "join",
        "keepif", "last", "leftside", "leftsum", "length", "limit",
        "limitabove", "limitbelow", "line", "lineareccentricity", "linebisector", "linegraph",
        "locus", "logistic", "lognormal", "lowersum", "mad", "majoraxis",
        "matrixrank", "maximize", "mean", "meanx", "meany", "median", "midpoint", "minimize",
        "minoraxis", "mirror", "mode", "mulc", "nderivative", "nextprime",
        "normal", "normalquantileplot", "nthroot", "numerator", "octahedron", "ordinalrank",
        "orthocenter", "orthogonalline", "orthogonalplane", "orthogonalvector", "osculatingcircle", "parabola",
        "parallelplane", "parameter", "partialfractions", "pascal", "percentile", "perimeter",
        "perpendicularbisector", "perpendicularline", "perpendicularplane", "perpendicularvector", "piechart", "plane",
        "pmcc", "point", "pointin", "pointlist", "poisson", "polar",
        "polygon", "polyline", "polynomial", "previousprime", "primefactors", "prism",
        "product", "pyramid", "q1", "q3", "quartile", "quartile1",
        "quartile3", "radius", "random", "randombetween", "randombinomial", "randomdiscrete",
        "randomelement", "randomnormal", "randompoisson", "randompolynomial", "randomuniform", "ray",
        "re", "rectanglessum", "rectanglesum", "reducedrowechelonform", "reflect", "relation",
        "removablediscontinuity", "remove", "removeablediscontinuity", "removeundefined", "renametool", "residualplot",
        "reverse", "revolve", "rightside", "root", "rootlist", "rootmeansquare",
        "roots", "rotate", "row", "rsquare", "sample", "samplesd",
        "samplesdx", "samplesdy", "samplevariance", "scatterplot", "sd", "sdx", "sdy", "secondaxis", "secondaxislength", "sector",
        "segment", "semicircle", "semimajoraxislength", "semiminoraxislength", "sequence", "shear",
        "shuffle", "sigmadx", "sigmady", "sigmax", "sigmaxx", "sigmaxy", "sigmay", "sigmayy", "simplify",
        "slider", "slope", "slopefield", "solve", "solveode", "sort",
        "spearman", "sphere", "sphericaldistance", "spline", "split", "sqrtc",
        "startanimation", "stemplot", "stepgraph", "stickgraph", "stopanimation", "stretch",
        "subc", "sum", "sumsquarederrors", "surface", "surfacearea", "sxx",
        "sxy", "syy", "tabletext", "take", "tangent", "taylor",
        "taylorpolynomial", "taylorseries", "tdistribution", "tetrahedron", "text", "tiedrank",
        "tmean2estimate", "tmeanestimate", "tobase", "translate", "transpose", "trapezoidalsum",
        "triangular", "ttest", "ttest2", "ttestpaired", "turningpoint", "type",
        "uniform", "union", "unique", "unitorthogonalvector", "unitperpendicularvector", "unitvector",
        "uppersum", "variance", "vector", "vertex", "volume", "weibull",
        "zip", "zipf", "zmean2estimate", "zmean2test", "zmeanestimate", "zmeantest", "zproportion2estimate",
        "zproportion2test", "zproportionestimate", "zproportiontest",
        // 168包 1.6.4：文本族 11（latex/surdtext/scientifictext/verticaltext/
        // rotatetext/ordinal/replaceall/lettertounicode/texttounicode/
        // unicodetoletter/unicodetotext）
        "latex", "surdtext", "scientifictext", "verticaltext", "rotatetext",
        "ordinal", "replaceall", "lettertounicode", "texttounicode",
        "unicodetoletter", "unicodetotext",
        // 171包 1.6.5：几何·3D 体元素 7（affineratio/axes/planebisector/
        // top/bottom/ends/height）
        "affineratio", "axes", "planebisector", "top", "bottom", "ends",
        "height",
        // 171包 1.6.5b：几何·3D 曲面族 4（side/net/intersectconic/
        // implicitsurface）
        "side", "net", "intersectconic", "implicitsurface",
        // 1.6.6：微积分与特殊函数收尾批（nsolveode/zeta/psi/polygamma/
        // lambertw/cosintegral/sinintegral/expintegral/gammaregularized/
        // betaregularized/ibeta）
        "nsolveode", "zeta", "psi", "polygamma", "lambertw",
        "cosintegral", "sinintegral", "expintegral", "gammaregularized",
        "betaregularized", "ibeta",
        // 1.6.7：线代数 + CAS 符号族（第一阶段）——线代 8
        //（eigenvalues/eigenvectors/jordandiagonalization/ludecomposition/
        // qrdecomposition/svd/characteristicpolynomial/minimalpolynomial）+
        // Gröbner 3（groebnerlex/groebnerdegrevlex/groebnerlexdeg）+
        // Laplace 2（laplace/inverselaplace）
        "eigenvalues", "eigenvectors", "jordandiagonalization", "ludecomposition",
        "qrdecomposition", "svd", "characteristicpolynomial", "minimalpolynomial",
        "groebnerlex", "groebnerdegrevlex", "groebnerlexdeg",
        "laplace", "inverselaplace",
        // 1.6.7 阶段二：数值/符号求解收尾 + 三角化简——
        // 求解 4（solutions/nsolve/nsolutions/csolutions）+ 数值积分 1（nintegral）+
        // 符号积分 1（integralsymbolic）+ 三角化简 3（trigexpand/trigcombine/trigsimplify）
        "solutions", "nsolve", "nsolutions", "csolutions",
        "nintegral", "integralsymbolic",
        "trigexpand", "trigcombine", "trigsimplify",
        // 1.6.7 阶段三：曲线/求解收尾 4——PlotSolve（解点列表）+
        // NInvert（函数数值反演）+ ParametricDerivative（参数曲线导数）+
        // DataFunction（列表数据样条函数）。Cubic/Envelope/LocusEquation
        // 需隐式曲线/证明器基建，留后续阶段。
        "plotsolve", "ninvert", "parametricderivative", "datafunction",
        // 1.6.7 阶段四：Cubic（过点三次隐式曲线，GeoLocus 网格扫描口径）
        "cubic",
        // 1.6.7 阶段四：LocusEquation（轨迹隐式方程，扫掠采样+多项式拟合）+
        // Envelope（直线族包络，邻线交点法）
        "locusequation", "envelope",
        // 1.6.8 脚本/视图控制族·子批一~三：视图控制 6（showaxes/showgrid/
        // zoomin/zoomout/centerview/setaxesratio）+ 对象属性 10（setvalue/
        // setcoords/setcolor/setvisibleinview/setlinethickness/setpointsize/
        // setlayer/setfilling/settrace/setseed）+ 对象操作 6（delete/rename/
        // name/constructionstep/updateconstruction/gettime）
        "showaxes", "showgrid", "zoomin", "zoomout", "centerview", "setaxesratio",
        "setvalue", "setcoords", "setcolor", "setvisibleinview", "setlinethickness",
        "setpointsize", "setlayer", "setfilling", "settrace", "setseed",
        "delete", "rename", "name", "constructionstep", "updateconstruction", "gettime",
        // 1.6.8 子批三补：copyfreeobject/selectobjects/selectedindex/setviewdirection
        "copyfreeobject", "selectobjects", "selectedindex", "setviewdirection",
        // 1.6.8 子批四（样式/脚本族 21 名）：setfixed/setlinestyle/setpointstyle/
        // setdecoration/setlabelmode/setcaption/showlabel/showlayer/hidelayer/
        // setlineopacity/setlevelofdetail/setimage/setdynamiccolor/
        // setconditiontoshowobject/setbackgroundcolor/setperspective/
        // setconstructionstep/setactiveview/pan/setspinspeed/settooltipmode
        "setfixed", "setlinestyle", "setpointstyle", "setdecoration",
        "setlabelmode", "setcaption", "showlabel", "showlayer", "hidelayer",
        "setlineopacity", "setlevelofdetail", "setimage", "setdynamiccolor",
        "setconditiontoshowobject", "setbackgroundcolor", "setperspective",
        "setconstructionstep", "setactiveview", "pan", "setspinspeed",
        "settooltipmode",
        // 1.6.8 翻案：StartRecord（全局轨迹录制开关，0/1 参）
        "startrecord",
        // 1.6.9 离散几何族（点列表 → GeoLocus 分段折线）：convexhull/hull/
        // voronoi/delaunaytriangulation（+ delaunay、delauneytriangulation
        // 别名）/minimumspanningtree/travelingsalesman
        "convexhull", "hull", "voronoi", "delaunaytriangulation", "delaunay",
        "delauneytriangulation", "minimumspanningtree", "travelingsalesman",
        // 1.6.9 子批二：数值/列表/三心与体育场
        "crossratio", "divisorslist", "classes", "periods", "stadium",
        "trilinear", "trianglecenter",
        // 1.6.9 子批三：判定/随机点/区域最近点
        "istangent", "isvertexform", "randompointin", "closestpointregion",
        // 1.6.9 子批四：线段列表图论路径 + 区域求交
        "shortestdistance", "intersectpath", "intersectregion",
        "rigidpolygon",
        // 1.6.10 海龟绘图族（上游 TABLE_SCRIPTING 7 名）
        "turtle", "turtleforward", "turtleback", "turtleleft",
        "turtleright", "turtleup", "turtledown",
        // 1.6.10 表格/单元格族（上游 TABLE_SPREADSHEET 6 名；
        // TableToChart 依赖 embed 架构剔除）
        "cell", "cellrange", "fillcells", "fillcolumn", "fillrow",
        "columnname", "axisstepx", "axisstepy",
        // 1.6.10 交互控件族（上游 TABLE_SCRIPTING 3 名 + InputBox）
        "button", "checkbox", "textfield",
        // 1.6.10 金融族（上游 AlgoFinancial 4 名）
        "futurevalue", "presentvalue", "payment", "rate",
        // 1.6.10 其它族（Corner/CornerThreeD/DynamicCoordinates/PathParameter）
        "corner", "cornerthreed", "dynamiccoordinates", "pathparameter",
        "if"   // 表达式级 If(条件,则,否则)：防快捷建点改写劫持（If(2>1,3)）
    };
    std::string low;
    low.reserve(n.size());
    for (char ch : n) {
        low += (char)tolower((unsigned char)ch);
    }
    for (const char *c : kCmds) {
        if (low == c) return true;
    }
    return false;
}

namespace {

long long GcdLL(long long a, long long b)
{
    a = a < 0 ? -a : a;
    b = b < 0 ? -b : b;
    while (b != 0) {
        long long t = a % b;
        a = b;
        b = t;
    }
    return a;
}

double CallFnN(const std::string &n, const double *v, int argc)
{
    if (argc == 0) {
        // 166包：random() 无参 [0,1)（上游 random 函数式；expr.cpp 静态
        // rng 固定种子——表达式路径无 Kernel 上下文，同会话序列确定）
        if (n == "random") {
            static std::mt19937 rng{ 123456789u };
            std::uniform_real_distribution<double> uni(0.0, 1.0);
            return uni(rng);
        }
        return NAN;
    }
    if (argc == 1) {
        double x = v[0];
        if (n == "sin") return sin(x);
        if (n == "cos") return cos(x);
        if (n == "tan") return tan(x);
        if (n == "asin") return asin(x);
        if (n == "acos") return acos(x);
        if (n == "atan") return atan(x);
        if (n == "sinh") return sinh(x);
        if (n == "cosh") return cosh(x);
        if (n == "tanh") return tanh(x);
        if (n == "exp") return exp(x);
        if (n == "ln") return log(x);
        if (n == "log") return log10(x);   // 上游：log 为常用对数（ln 自然）
        if (n == "log10") return log10(x);
        if (n == "sqrt") return sqrt(x);
        if (n == "abs") return fabs(x);
        if (n == "sign") return x > 0 ? 1.0 : (x < 0 ? -1.0 : 0.0);
        if (n == "floor") return floor(x);
        if (n == "ceil") return ceil(x);
        if (n == "round") return x >= 0 ? floor(x + 0.5) : ceil(x - 0.5);
        if (n == "isprime") {
            // 158包：仅正整数（≤2^53 精确整数域）判定；非整数/负数/非有限 → NaN
            if (!std::isfinite(x)) return NAN;
            const double t = x < 0 ? -x : x;
            if (t != floor(t) || t > 9.007199254740992e15) return NAN;
            unsigned long long v = (unsigned long long)t;
            if (v < 2) return 0.0;
            if (v < 4) return 1.0;
            if (v % 2 == 0) return 0.0;
            for (unsigned long long d = 3; d * d <= v; d += 2) {
                if (v % d == 0) return 0.0;
            }
            return 1.0;
        }
        // 166包 GGB对齐第五批包3：三角/双曲补齐与工具函数（上游
        // ParserFunctionsFactory 口径；cot/cotan、csc/cosec、csch/cosech
        // 同义；sgn=sign 别名；deg 弧度→度；fractionalPart=x−⌊x⌋）
        if (n == "cot" || n == "cotan") {
            if (std::fabs(sin(x)) < 1e-15) return NAN;
            return cos(x) / sin(x);
        }
        if (n == "sec") {
            if (std::fabs(cos(x)) < 1e-15) return NAN;
            return 1.0 / cos(x);
        }
        if (n == "csc" || n == "cosec") {
            if (std::fabs(sin(x)) < 1e-15) return NAN;
            return 1.0 / sin(x);
        }
        if (n == "sech") {
            const double c = cosh(x);
            if (c < 1e-15) return NAN;
            return 1.0 / c;
        }
        if (n == "coth") {
            const double t = tanh(x);
            if (std::fabs(t) < 1e-15) return NAN;
            return 1.0 / t;
        }
        if (n == "csch" || n == "cosech") {
            const double s = sinh(x);
            if (std::fabs(s) < 1e-15) return NAN;
            return 1.0 / s;
        }
        if (n == "asinh") return asinh(x);
        if (n == "acosh") {
            if (x < 1) return NAN;
            return acosh(x);
        }
        if (n == "atanh") {
            if (std::fabs(x) >= 1) return NAN;
            return atanh(x);
        }
        if (n == "cbrt") return cbrt(x);
        if (n == "sgn") return x > 0 ? 1.0 : (x < 0 ? -1.0 : 0.0);
        if (n == "fractionalpart") {
            if (!std::isfinite(x)) return NAN;
            return x - std::floor(x);
        }
        if (n == "deg") return x * 180.0 / M_PI;
        if (n == "log2") {
            if (x <= 0) return NAN;
            return std::log2(x);
        }
        // 168包 1.6.4：函数族补齐（上游 ParserFunctionsFactory 口径）
        // 度制反三角：结果按度输出（输入弧度——调用者传弧度值，同上游
        // ARCSIND=asin(x)*180/π 口径）；全名/别名同义；real/imaginary 对
        // 实数输入分别恒等/0（上游 RealValue/ImaginaryValue 复数拆解，
        // 本求值器实数域：real(x)=x、imaginary(x)=0）
        if (n == "asind" || n == "arcsind") {
            if (std::fabs(x) > 1) return NAN;
            return asin(x) * 180.0 / M_PI;
        }
        if (n == "acosd" || n == "arccosd") {
            if (std::fabs(x) > 1) return NAN;
            return acos(x) * 180.0 / M_PI;
        }
        if (n == "atand" || n == "arctand") return atan(x) * 180.0 / M_PI;
        if (n == "arcsin") return asin(x);
        if (n == "arccos") return acos(x);
        if (n == "arctan") return atan(x);
        if (n == "arcsinh") return asinh(x);
        if (n == "arccosh") return x < 1 ? NAN : acosh(x);
        if (n == "arctanh") return std::fabs(x) >= 1 ? NAN : atanh(x);
        if (n == "cotanh") {
            const double t = tanh(x);
            if (std::fabs(t) < 1e-15) return NAN;
            return 1.0 / t;
        }
        if (n == "ld") {
            if (x <= 0) return NAN;
            return std::log2(x);
        }
        if (n == "lg") {
            if (x <= 0) return NAN;
            return log10(x);
        }
        if (n == "real") return x;
        if (n == "imaginary") return 0.0;
        // 1.6.6：特殊函数原生实现（erf=C99 erf()、gamma=C99 tgamma()、
        // Heaviside=阶跃、Dirac=δ（x≠0 返 0，x=0 返 INF——教学场景用 0 兜底）
        if (n == "erf") return erf(x);
        if (n == "gamma") return tgamma(x);
        if (n == "heaviside") return x >= 0 ? 1.0 : 0.0;
        if (n == "dirac") return (x == 0.0) ? INFINITY : 0.0;
        return NAN;
    }
    // 双参（N6）
    double a = v[0], b = v[1];
    // 168包 1.6.4：round(x,y) 保留 y 位小数（上游 ROUND2）；nroot(x,n)
    // 任意次根（上游 NROOT）；atan2d/arctan2d 度制反正切（结果按度）
    if (n == "round" && argc == 2) {
        if (!std::isfinite(b) || b < 0 || b > 15) return NAN;
        const double sc = std::pow(10.0, b);
        // 远离零舍入（上游口径）：正数 floor(x+0.5)，负数 ceil(x−0.5)
        return (a >= 0 ? std::floor(a * sc + 0.5) : std::ceil(a * sc - 0.5)) / sc;
    }
    if (n == "nroot") {
        if (a < 0 && std::fmod(b, 1.0) != 0) return NAN;   // 负底非整数次根无实解
        if (b == 0) return 1.0;
        if (a < 0) {   // 负底奇数整数次根：−∛|a|（pow 对负底非整指数返 NaN）
            const double ib = std::round(b);
            if (std::fabs(b - ib) > 1e-9 || ((long long)ib % 2 == 0)) return NAN;
            return -std::pow(-a, 1.0 / b);
        }
        return std::pow(a, 1.0 / b);
    }
    if (n == "atan2d" || n == "arctan2d") return atan2(a, b) * 180.0 / M_PI;
    if (n == "mod") {
        // 上游/欧几里得语义：结果与除数同号（fmod 与被除数同号需校正）
        if (b == 0) return NAN;
        double m = fmod(a, b);
        if (m != 0 && ((m < 0) != (b < 0))) m += b;
        return m;
    }
    if (n == "min") return a < b ? a : b;
    if (n == "max") return a > b ? a : b;
    if (n == "atan2" || n == "arctan2") return atan2(a, b);
    if (n == "gcd" || n == "lcm") {
        long long ia = llround(a), ib = llround(b);
        if (fabs(a - ia) > 1e-9 || fabs(b - ib) > 1e-9) return NAN;
        if (n == "gcd") return (double)GcdLL(ia, ib);
        if (ia == 0 || ib == 0) return 0;
        long long g = GcdLL(ia, ib);
        return (double)(llabs(ia / g * ib));
    }
    if (n == "log") {
        // 上游 Log(base, value)：底数在前（Log(2, 8) = 3）
        if (a <= 0 || a == 1 || b <= 0) return NAN;
        return log(b) / log(a);
    }
    // 166包：ncr/npr（组合/排列；非整数/负数 → NaN）
    if (n == "ncr" || n == "npr") {
        long long ia = llround(a), ib = llround(b);
        if (fabs(a - ia) > 1e-9 || fabs(b - ib) > 1e-9) return NAN;
        if (ia < 0 || ib < 0 || ib > ia) return NAN;
        double acc = 1.0;
        for (long long i = 0; i < ib; ++i) {
            acc *= (double)(ia - i);
        }
        if (n == "npr") return acc;
        for (long long i = 0; i < ib; ++i) {
            acc /= (double)(i + 1);
        }
        return acc;
    }
    return NAN;
}

double EvalNode(const Expr::Node *n, double x, double y, double param,
                const std::function<double(const std::string &)> *resolve,
                const std::function<double(const std::string &, double)> *fnApply = nullptr)
{
    switch (n->kind) {
    case Expr::Node::Kind::Num: return n->num;
    case Expr::Node::Kind::Var: return x;
    case Expr::Node::Kind::YVar: return y;
    case Expr::Node::Kind::Param: return param;
    case Expr::Node::Kind::Ref:
        // 对象标签引用（轮 D 表格公式）：无 resolver 或查不到一律 NaN
        return resolve != nullptr ? (*resolve)(n->name) : NAN;
    case Expr::Node::Kind::UserCall: {
        // 1.5.5 用户函数调用 f(expr)：实参先求值，函数应用走 fnApply
        //（无 fnApply 时 NaN——旧路径对含 UserCall 的树透明降级）
        const double av = EvalNode(n->args[0].get(), x, y, param, resolve,
                                   fnApply);
        if (!std::isfinite(av) || fnApply == nullptr) return NAN;
        return (*fnApply)(n->name, av);
    }
    case Expr::Node::Kind::Call: {
        double v[2] = { 0, 0 };
        int argc = 0;
        for (auto &arg : n->args) {
            if (argc < 2) v[argc] = EvalNode(arg.get(), x, y, param, resolve, fnApply);
            ++argc;
        }
        return CallFnN(n->name, v, argc);
    }
    case Expr::Node::Kind::If: {
        // If(条件, 则[, 否则])（1.0.6.4 条件层）：条件真（非零有限）取则，
        // 假/非有限取否则；两参形式假时 NaN（画函数即断点洞）
        const double c = EvalNode(n->args[0].get(), x, y, param, resolve, fnApply);
        if (std::isfinite(c) && c != 0.0) {
            return EvalNode(n->args[1].get(), x, y, param, resolve, fnApply);
        }
        return n->args.size() > 2
            ? EvalNode(n->args[2].get(), x, y, param, resolve, fnApply) : NAN;
    }
    case Expr::Node::Kind::Bin: {
        double a = EvalNode(n->l.get(), x, y, param, resolve, fnApply);
        // 后缀一元算符（! % °）与逻辑非（~，r 为空）：先于二元求值分支处理
        switch (n->op) {
        case '!': {   // 阶乘：仅非负整数（≤170 防溢出）
            const long long v = llround(a);
            if (std::fabs(a - (double)v) > 1e-9 || v < 0 || v > 170) return NAN;
            double fact = 1.0;
            for (long long i2 = 2; i2 <= v; ++i2) fact *= (double)i2;
            return fact;
        }
        case '%':
            return a / 100.0;
        case (char)0xB0:   // 度 → 弧度
            return a * kPi / 180.0;
        case '~':   // ¬ 逻辑非（单目）：非零有限为真
            return (std::isfinite(a) && a == 0.0) ? 1.0 : 0.0;
        default:
            break;
        }
        double b = EvalNode(n->r.get(), x, y, param, resolve, fnApply);
        switch (n->op) {
        case '+': return a + b;
        case '-': return a - b;
        case '*': return a * b;
        case '/': return a / b;
        case '^': return pow(a, b);
        // 1.0.6.4 比较/逻辑层：结果 1/0（NaN 比较恒假，与 C++ 同规）
        case '<': return a < b ? 1.0 : 0.0;
        case 'L': return a <= b ? 1.0 : 0.0;   // <= / ≤
        case '>': return a > b ? 1.0 : 0.0;
        case 'G': return a >= b ? 1.0 : 0.0;   // >= / ≥
        case '=': return a == b ? 1.0 : 0.0;   // ==
        case 'N': return a != b ? 1.0 : 0.0;   // != / ≠
        case '&': return (std::isfinite(a) && a != 0.0
                          && std::isfinite(b) && b != 0.0) ? 1.0 : 0.0;
        case '|': return (std::isfinite(a) && a != 0.0)
                      || (std::isfinite(b) && b != 0.0) ? 1.0 : 0.0;
        }
        break;
    }
    }
    return NAN;
}

struct Tok {
    enum class K { Num, Name, Op, Cmp, End };
    K k = K::End;
    double num = 0.0;
    std::string name;
    char op = 0;
    int cmp = 0;   // K::Cmp：1=< 2=<= 3=> 4=>= 5=== 6=!= 7=∧ 8=∨ 9=¬
};

bool Tokenize(const std::string &s, std::vector<Tok> &out, std::string &err)
{
    size_t i = 0;
    while (i < s.size()) {
        char c = s[i];
        if (isdigit((unsigned char)c) || (c == '.' && i + 1 < s.size() && isdigit((unsigned char)s[i + 1]))) {
            size_t j = i;
            while (j < s.size() && (isdigit((unsigned char)s[j]) || s[j] == '.')) ++j;
            // 指数部分：仅当 e/E 后跟数字或符号+数字，否则 e 按常量名处理（如 2e = 2*e）
            if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
                size_t k2 = j + 1;
                if (k2 < s.size() && (s[k2] == '+' || s[k2] == '-')) ++k2;
                if (k2 < s.size() && isdigit((unsigned char)s[k2])) {
                    ++k2;
                    while (k2 < s.size() && isdigit((unsigned char)s[k2])) ++k2;
                    j = k2;
                }
            }
            Tok t;
            t.k = Tok::K::Num;
            t.num = strtod(s.substr(i, j - i).c_str(), nullptr);
            out.push_back(std::move(t));
            i = j;
            continue;
        }
        // 标识符：ASCII 字母或希腊字母开头，后接字母/数字/下划线/希腊字母
        //（第八包：α β γ 等作对象名/变量名，上游 希腊键盘同款）
        if (isalpha((unsigned char)c) || IsGreekAt(s, i)) {
            size_t j = isalpha((unsigned char)c) ? i + 1 : i + 2;
            while (j < s.size()) {
                if (isalnum((unsigned char)s[j]) || s[j] == '_') {
                    ++j;
                    continue;
                }
                if (IsGreekAt(s, j)) {
                    j += 2;
                    continue;
                }
                break;
            }
            Tok t;
            t.k = Tok::K::Name;
            t.name = s.substr(i, j - i);
            out.push_back(std::move(t));
            i = j;
            continue;
        }
        // π（UTF-8: 0xCF 0x80）
        if ((unsigned char)c == 0xCF && i + 1 < s.size() && (unsigned char)s[i + 1] == 0x80) {
            Tok t;
            t.k = Tok::K::Name;
            t.name = "pi";
            out.push_back(std::move(t));
            i += 2;
            continue;
        }
        // °（UTF-8: 0xC2 0xB0）→ 度数后缀算符
        if ((unsigned char)c == 0xC2 && i + 1 < s.size() && (unsigned char)s[i + 1] == 0xB0) {
            Tok t;
            t.k = Tok::K::Op;
            t.op = (char)0xB0;
            out.push_back(std::move(t));
            i += 2;
            continue;
        }
        // , ! % 为后缀/分隔算符（逗号用于多参函数 log(b,x) 等；!'% 为后缀）
        // 1.0.6.4 比较/逻辑层：< <= > >= == != && & || 与 Unicode ≤ ≥ ≠ ∧ ∨ ¬
        //（键盘 #&¬ 页同款字符；单 '&' 同 ∧、'||' 同 ∨；单 '|' 仍不识别——
        // 绝对值走 abs() 模板；'!' 后跟 '=' 是不等号，单独是阶乘后缀）
        {
            auto cmpTok = [&out](int c) {
                Tok t;
                t.k = Tok::K::Cmp;
                t.cmp = c;
                out.push_back(std::move(t));
            };
            if (c == '<') {
                if (i + 1 < s.size() && s[i + 1] == '=') { cmpTok(2); i += 2; }
                else { cmpTok(1); ++i; }
                continue;
            }
            if (c == '>') {
                if (i + 1 < s.size() && s[i + 1] == '=') { cmpTok(4); i += 2; }
                else { cmpTok(3); ++i; }
                continue;
            }
            if (c == '=') {
                if (i + 1 < s.size() && s[i + 1] == '=') { cmpTok(5); i += 2; }
                else {
                    // 裸 '='：赋值分割后不应出现在表达式里
                    err = "表达式里不能有单个 =（相等用 ==）";
                    return false;
                }
                continue;
            }
            if (c == '!') {
                if (i + 1 < s.size() && s[i + 1] == '=') { cmpTok(6); i += 2; continue; }
                // 阶乘后缀走下方单字符 fallback
            }
            if (c == '&') {
                if (i + 1 < s.size() && s[i + 1] == '&') { cmpTok(7); i += 2; }
                else { cmpTok(7); ++i; }   // 键盘 & 键插单字符，同 ∧
                continue;
            }
            if (c == '|') {
                if (i + 1 < s.size() && s[i + 1] == '|') { cmpTok(8); i += 2; continue; }
                err = "无法识别的字符 |（或用 ||）";
                return false;
            }
            // Unicode 双/三字节算符
            if ((unsigned char)c == 0xE2 && i + 2 < s.size()
                && (unsigned char)s[i + 1] == 0x89) {
                const unsigned char tl = (unsigned char)s[i + 2];
                if (tl == 0xA4) { cmpTok(2); i += 3; continue; }   // ≤
                if (tl == 0xA5) { cmpTok(4); i += 3; continue; }   // ≥
                if (tl == 0xA0) { cmpTok(6); i += 3; continue; }   // ≠
            }
            if ((unsigned char)c == 0xE2 && i + 2 < s.size()
                && (unsigned char)s[i + 1] == 0x88
                && ((unsigned char)s[i + 2] == 0xA7 || (unsigned char)s[i + 2] == 0xA8)) {
                cmpTok((unsigned char)s[i + 2] == 0xA7 ? 7 : 8);   // ∧ ∨
                i += 3;
                continue;
            }
            if ((unsigned char)c == 0xC2 && i + 1 < s.size()
                && (unsigned char)s[i + 1] == 0xAC) {
                cmpTok(9);   // ¬
                i += 2;
                continue;
            }
            // ∞（1.0.6.6：无穷常量，按 Name 令牌进 parsePrimary）
            if ((unsigned char)c == 0xE2 && i + 2 < s.size()
                && (unsigned char)s[i + 1] == 0x88
                && (unsigned char)s[i + 2] == 0x9E) {
                Tok t;
                t.k = Tok::K::Name;
                t.name = "∞";
                out.push_back(std::move(t));
                i += 3;
                continue;
            }
            // √（U+221A）/ ∛（U+221B）字面根号 → 专用 Name 令牌，parsePrimary
            // 特判贴 sqrt()/cbrt() 语义（1.5.9；上游线性美化形态 √(x)、输入
            // 框 √ 键建 sqrt 模板同义——系统键盘/粘贴输入的字面根号可求值）
            if ((unsigned char)c == 0xE2 && i + 2 < s.size()
                && (unsigned char)s[i + 1] == 0x88
                && ((unsigned char)s[i + 2] == 0x9A
                    || (unsigned char)s[i + 2] == 0x9B)) {
                Tok t;
                t.k = Tok::K::Name;
                t.name = (unsigned char)s[i + 2] == 0x9A ? "√" : "∛";
                out.push_back(std::move(t));
                i += 3;
                continue;
            }
        }
        if (strchr("+-*/^(),!%", c) != nullptr) {
            Tok t;
            t.k = Tok::K::Op;
            t.op = c;
            out.push_back(std::move(t));
            ++i;
            continue;
        }
        err = "无法识别的字符";
        return false;
    }
    Tok end;
    out.push_back(end);
    return true;
}

class Parser {
public:
    explicit Parser(const std::vector<Tok> &t) : toks_(t) {}
    std::string err;
    bool hasX = false;
    bool hasY = false;
    std::string param;   // 非空时该标识符解析为参数节点（Sequence 循环变量等）
    bool hasParam = false;
    // refs 模式（轮 D）：未知标识符收进 refs（Ref 节点）而非报错
    bool allowRefs = false;
    std::vector<std::string> refs;
    std::vector<std::string> fnCalls;   // 1.5.5 UserCall 函数名（去重）

    std::unique_ptr<Expr::Node> run()
    {
        if (toks_.empty() || toks_[0].k == Tok::K::End) {
            err = "表达式为空";
            return nullptr;
        }
        auto n = parseExpr();
        if (!n) return nullptr;
        if (toks_[pos_].k != Tok::K::End) {
            err = "表达式末尾有多余内容";
            return nullptr;
        }
        return n;
    }

private:
    const std::vector<Tok> &toks_;
    size_t pos_ = 0;

    const Tok &peek() const { return toks_[pos_]; }
    bool eatOp(char c)
    {
        if (peek().k == Tok::K::Op && peek().op == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::unique_ptr<Expr::Node> mkNum(double v)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Num;
        n->num = v;
        return n;
    }
    std::unique_ptr<Expr::Node> mkBool(double v)
    {
        auto n = mkNum(v);
        n->isBool = true;
        return n;
    }
    std::unique_ptr<Expr::Node> mkVar()
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Var;
        return n;
    }
    std::unique_ptr<Expr::Node> mkYVar()
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::YVar;
        return n;
    }
    std::unique_ptr<Expr::Node> mkParam()
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Param;
        return n;
    }
    std::unique_ptr<Expr::Node> mkRef(const std::string &name)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Ref;
        n->name = name;
        return n;
    }
    // 1.5.5 用户函数调用节点（单参；函数名由调用方校验）
    std::unique_ptr<Expr::Node> mkUserCall(const std::string &name,
                                           std::unique_ptr<Expr::Node> arg)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::UserCall;
        n->name = name;
        n->args.push_back(std::move(arg));
        return n;
    }
    std::unique_ptr<Expr::Node> mkBin(char op, std::unique_ptr<Expr::Node> l, std::unique_ptr<Expr::Node> r)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Bin;
        n->op = op;
        n->l = std::move(l);
        n->r = std::move(r);
        return n;
    }
    // 比较/逻辑节点复用 Bin：op 映射 1..9 → < L > G = N & | ~（'~'=¬ 单目）
    std::unique_ptr<Expr::Node> mkCmp(int c, std::unique_ptr<Expr::Node> l, std::unique_ptr<Expr::Node> r)
    {
        static const char kOps[] = { 0, '<', 'L', '>', 'G', '=', 'N', '&', '|', '~' };
        return mkBin(kOps[c], std::move(l), std::move(r));
    }
    // 1.0.6.6 链式比较重构：中段操作数在两个比较里各用一次，节点为独占
    // 所有制，递归深拷贝（Call 实参表一并带走）
    static std::unique_ptr<Expr::Node> CloneNode(const Expr::Node *n)
    {
        auto c = std::make_unique<Expr::Node>();
        c->kind = n->kind;
        c->num = n->num;
        c->isBool = n->isBool;
        c->op = n->op;
        c->name = n->name;
        for (const auto &a : n->args) {
            c->args.push_back(CloneNode(a.get()));
        }
        if (n->l) c->l = CloneNode(n->l.get());
        if (n->r) c->r = CloneNode(n->r.get());
        return c;
    }
    std::unique_ptr<Expr::Node> mkIf(std::vector<std::unique_ptr<Expr::Node>> args)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::If;
        n->args = std::move(args);
        return n;
    }
    std::unique_ptr<Expr::Node> mkCall(const std::string &name, std::vector<std::unique_ptr<Expr::Node>> args)
    {
        auto n = std::make_unique<Expr::Node>();
        n->kind = Expr::Node::Kind::Call;
        n->name = name;
        n->args = std::move(args);
        return n;
    }

    // 逻辑层（最低优先级）：a>1∧a<3 = (a>1)∧(a<3)——∧∨ 低于比较，
    // 若并入比较链会左结合成 ((a>1)∧a)<3，语义错（1.0.6.4 测试轮修复）
    std::unique_ptr<Expr::Node> parseExpr()
    {
        auto l = parseCmp();
        if (!l) return nullptr;
        while (peek().k == Tok::K::Cmp && (peek().cmp == 7 || peek().cmp == 8)) {
            const int c = peek().cmp;
            ++pos_;
            auto r = parseCmp();
            if (!r) return nullptr;
            l = mkCmp(c, std::move(l), std::move(r));
        }
        return l;
    }

    // 比较层（1.0.6.4）：两侧为算术子式。1.0.6.6 链式：a<b<c 官方语义 =
    // (a<b)∧(b<c)——左结合的 (a<b)<c 对 0/1 结果恒真。收集比较段后重构为
    // 合取，中段操作数克隆复用；单段（绝大多数）零开销直返
    std::unique_ptr<Expr::Node> parseCmp()
    {
        auto l = parseArith();
        if (!l) return nullptr;
        if (!(peek().k == Tok::K::Cmp && peek().cmp <= 6)) return l;
        struct Seg {
            int cmp;
            std::unique_ptr<Expr::Node> operand;   // v_{k+1}（右操作数）
        };
        std::vector<Seg> tail;
        while (peek().k == Tok::K::Cmp && peek().cmp <= 6) {   // 7=∧ 8=∨ 归逻辑层，9=¬ 是前缀
            const int c = peek().cmp;
            ++pos_;
            auto r = parseArith();
            if (!r) return nullptr;
            tail.push_back({c, std::move(r)});
        }
        if (tail.size() == 1) {
            return mkCmp(tail[0].cmp, std::move(l), std::move(tail[0].operand));
        }
        // seg_k = cmp(op_k, v_k, v_{k+1})：v_k 来自上一段右操作数（move），
        // 还要当本段左操作数——上一段先克隆它；末段右操作数唯一用 move
        auto result = mkCmp(tail[0].cmp, std::move(l), CloneNode(tail[0].operand.get()));
        for (size_t k = 1; k < tail.size(); ++k) {
            const bool last = k + 1 == tail.size();
            auto right = last ? std::move(tail[k].operand)
                              : CloneNode(tail[k].operand.get());
            auto seg = mkCmp(tail[k].cmp, std::move(tail[k - 1].operand), std::move(right));
            result = mkBin('&', std::move(result), std::move(seg));
        }
        return result;
    }

    std::unique_ptr<Expr::Node> parseArith()   // + -
    {
        auto l = parseTerm();
        if (!l) return nullptr;
        while (peek().k == Tok::K::Op && (peek().op == '+' || peek().op == '-')) {
            char op = peek().op;
            ++pos_;
            auto r = parseTerm();
            if (!r) return nullptr;
            l = mkBin(op, std::move(l), std::move(r));
        }
        return l;
    }

    std::unique_ptr<Expr::Node> parseTerm()   // * / 与隐式乘法
    {
        auto l = parseUnary();
        if (!l) return nullptr;
        for (;;) {
            char op = 0;
            if (peek().k == Tok::K::Op && (peek().op == '*' || peek().op == '/')) {
                op = peek().op;
                ++pos_;
            } else if (peek().k == Tok::K::Num || peek().k == Tok::K::Name ||
                       (peek().k == Tok::K::Op && peek().op == '(')) {
                op = '*';   // 隐式乘法：2x、2sin(x)、(1+x)(2-x)
            } else {
                break;
            }
            auto r = parseUnary();
            if (!r) return nullptr;
            l = mkBin(op, std::move(l), std::move(r));
        }
        return l;
    }

    std::unique_ptr<Expr::Node> parseUnary()
    {
        // ¬ 逻辑非前缀（1.0.6.4）
        if (peek().k == Tok::K::Cmp && peek().cmp == 9) {
            ++pos_;
            auto r = parseUnary();
            if (!r) return nullptr;
            return mkCmp(9, std::move(r), nullptr);
        }
        if (peek().k == Tok::K::Op && (peek().op == '-' || peek().op == '+')) {
            char op = peek().op;
            ++pos_;
            auto r = parseUnary();
            if (!r) return nullptr;
            if (op == '-') return mkBin('-', mkNum(0.0), std::move(r));
            return r;
        }
        return parsePower();
    }

    std::unique_ptr<Expr::Node> parsePower()   // ^ 右结合，允许 2^-3
    {
        auto base = parsePrimary();
        if (!base) return nullptr;
        // 后缀 ! % ° 紧绑底数（阶乘优先级高于 ^：2^3! 的阶乘属于指数）
        for (;;) {
            if (peek().k == Tok::K::Op && peek().op == '!') {
                ++pos_;
                base = mkBin('!', std::move(base), nullptr);
                continue;
            }
            if (peek().k == Tok::K::Op && peek().op == '%') {
                ++pos_;
                base = mkBin('%', std::move(base), nullptr);
                continue;
            }
            if (peek().k == Tok::K::Op && peek().op == (char)0xB0) {
                ++pos_;
                base = mkBin((char)0xB0, std::move(base), nullptr);
                continue;
            }
            break;
        }
        if (peek().k == Tok::K::Op && peek().op == '^') {
            ++pos_;
            auto ex = parseUnary();
            if (!ex) return nullptr;
            return mkBin('^', std::move(base), std::move(ex));
        }
        return base;
    }

    std::unique_ptr<Expr::Node> parsePrimary()
    {
        const Tok &t = peek();
        if (t.k == Tok::K::Num) {
            ++pos_;
            return mkNum(t.num);
        }
        if (t.k == Tok::K::Name) {
            std::string name = t.name;
            ++pos_;
            // 1.5.9 √/∛ 字面根号（贴 sqrt()/cbrt() 语义）：√(expr) 括号组整体
            // 为被开方数；√2/√x 紧随单个原子（数字/标识符/π/函数调用/嵌套
            // 根号）为被开方数——√2x=(√2)x、√x^2=(√x)²，与 GGB 输入框根号
            // 模板「括号显式界定」口径一致；无操作数报错
            if (name == "√" || name == "∛") {
                const char *rfn = name == "√" ? "sqrt" : "cbrt";
                std::vector<std::unique_ptr<Expr::Node>> rargs;
                if (peek().k == Tok::K::Op && peek().op == '(') {
                    ++pos_;
                    auto rn = parseExpr();
                    if (!rn) return nullptr;
                    if (!eatOp(')')) {
                        err = "缺少右括号";
                        return nullptr;
                    }
                    rargs.push_back(std::move(rn));
                } else if (peek().k == Tok::K::Num || peek().k == Tok::K::Name) {
                    auto ra = parsePrimary();
                    if (!ra) return nullptr;
                    rargs.push_back(std::move(ra));
                } else {
                    err = name + " 后缺少被开方数（如 " + name + "(x+1) 或 " + name + "2）";
                    return nullptr;
                }
                return mkCall(rfn, std::move(rargs));
            }
            if (peek().k == Tok::K::Op && peek().op == '(') {
                ++pos_;
                // If(条件, 则[, 否则])（1.0.6.4 条件层）：表达式级三元，置于
                // 函数名判定之前——If 不是 CallFnN 函数，条件/分支可为任意
                // 子式（含比较/引用/参数 x，f(x)=If(x>0,x,-x) 分段函数即此）
                if (name.size() == 2 && tolower((unsigned char)name[0]) == 'i'
                    && tolower((unsigned char)name[1]) == 'f') {
                    std::vector<std::unique_ptr<Expr::Node>> iargs;
                    auto cond = parseExpr();
                    if (!cond) return nullptr;
                    iargs.push_back(std::move(cond));
                    while (peek().k == Tok::K::Op && peek().op == ',') {
                        ++pos_;
                        auto br = parseExpr();
                        if (!br) return nullptr;
                        iargs.push_back(std::move(br));
                    }
                    if (!eatOp(')')) {
                        err = "If 缺少右括号";
                        return nullptr;
                    }
                    if (iargs.size() < 2 || iargs.size() > 3) {
                        err = "If 需要两或三个参数 If(条件, 则[, 否则])";
                        return nullptr;
                    }
                    return mkIf(std::move(iargs));
                }
                // 实参表：逗号分隔（N6 多参函数；单参仍是常见形）
                std::vector<std::unique_ptr<Expr::Node>> args;
                auto first = parseExpr();
                if (!first) return nullptr;
                args.push_back(std::move(first));
                while (peek().k == Tok::K::Op && peek().op == ',') {
                    ++pos_;
                    auto next = parseExpr();
                    if (!next) return nullptr;
                    args.push_back(std::move(next));
                }
                if (!eatOp(')')) {
                    err = "缺少右括号";
                    return nullptr;
                }
                int lo = 0, hi = 0;
                // 158包：内置函数名小写化匹配（Mod/mod 同——上游不分大小写）；
                // UserCall 路径（函数名进 refs 查对象标签）仍用原名
                std::string fnLow;
                fnLow.reserve(name.size());
                for (char ch : name) fnLow += (char)tolower((unsigned char)ch);
                if (!FnArity(fnLow, lo, hi)) {
                    // 六十九包②：命令名（Integral 等）不是函数——独立出现
                    // 在表达式里=命令串被编辑破坏或嵌进运算（GGB 亦不允许
                    // 命令结果直接参与表达式），给语义明确的文案替代
                    // 「未知函数」误导
                    if (IsCommandCallName(fnLow)) {
                        err = name + " 是指令，只能单独使用，不能嵌在表达式中";
                        return nullptr;
                    }
                    // 1.5.5 用户函数调用（refs 模式）：非内置/命令的 Name(expr)
                    // 单参形式记 UserCall 节点，函数名进 refs/fnCalls 由调用方
                    // 校验存在与类型（GeoFunction）。保留名（坐标变量/常量/
                    // 布尔字面量/参数名/虚数单位）与多参形式不在此列，维持
                    // 「未知函数」文案
                    const bool reserved =
                        name == "x" || name == "X" || name == "y" || name == "Y"
                        || name == "i" || name == "pi" || name == "PI"
                        || name == "Pi" || name == "e" || name == "∞"
                        || name == "true" || name == "True" || name == "TRUE"
                        || name == "false" || name == "False" || name == "FALSE"
                        || (!param.empty() && name == param);
                    if (allowRefs && !reserved && args.size() == 1) {
                        if (std::find(refs.begin(), refs.end(), name) == refs.end()) {
                            refs.push_back(name);
                        }
                        if (std::find(fnCalls.begin(), fnCalls.end(), name)
                            == fnCalls.end()) {
                            fnCalls.push_back(name);
                        }
                        return mkUserCall(name, std::move(args[0]));
                    }
                    err = "未知函数 " + name;
                    return nullptr;
                }
                if ((int)args.size() < lo || (int)args.size() > hi) {
                    err = name + " 的参数个数不符";
                    return nullptr;
                }
                return mkCall(fnLow, std::move(args));
            }
            if (name == "x" || name == "X") {
                hasX = true;
                return mkVar();
            }
            // 批次⑥：y 为第二变量（两变量不等式区域用；含 y 的表达式进
            // 单变量函数路径由调用方拒绝）
            if (name == "y" || name == "Y") {
                hasY = true;
                return mkYVar();
            }
            if (name == "pi" || name == "PI" || name == "Pi") return mkNum(3.14159265358979323846);
            if (name == "e") return mkNum(2.71828182845904523536);
            // 1.0.6.6 ∞ 无穷常量：IEEE 算术自然传递（1/0 已是 inf、∞+1=∞），
            // 值列由 GeoNumeric::valueText 显示 ∞；±∞ 同理（一元负号作用）
            if (name == "∞") return mkNum(HUGE_VAL);
            // 1.0.6.5 布尔字面量：官方 .ggb <value val="true|false"> 重放与
            // 键盘直输；在 refs 之前截住，防止被当对象标签
            if (name == "true" || name == "True" || name == "TRUE") return mkBool(1.0);
            if (name == "false" || name == "False" || name == "FALSE") return mkBool(0.0);
            if (!param.empty() && name == param) {
                hasParam = true;
                return mkParam();
            }
            // refs 模式（轮 D 表格公式）：未知标识符 → 对象引用节点，
            // 存在性/类型由调用方校验；按首次出现序去重记录
            if (allowRefs) {
                if (std::find(refs.begin(), refs.end(), name) == refs.end()) {
                    refs.push_back(name);
                }
                return mkRef(name);
            }
            err = "未知符号 " + name;
            return nullptr;
        }
        if (t.k == Tok::K::Op && t.op == '(') {
            ++pos_;
            auto n = parseExpr();
            if (!n) return nullptr;
            if (!eatOp(')')) {
                err = "缺少右括号";
                return nullptr;
            }
            return n;
        }
        err = "表达式不完整";
        return nullptr;
    }
};

} // namespace

bool Expr::parse(const std::string &src, std::string &err)
{
    return parse(src, err, std::string(), false);
}

bool Expr::parse(const std::string &src, std::string &err, const std::string &param)
{
    return parse(src, err, param, false);
}

bool Expr::parse(const std::string &src, std::string &err, const std::string &param,
                 bool allowRefs)
{
    root_ = nullptr;
    hasX_ = false;
    hasY_ = false;
    text_.clear();
    refs_.clear();
    std::string t;
    t.reserve(src.size());
    for (char c : src) {
        if (!isspace((unsigned char)c)) t.push_back(c);
    }
    if (t.empty()) {
        err = "表达式为空";
        return false;
    }
    std::vector<Tok> toks;
    if (!Tokenize(t, toks, err)) return false;
    Parser p(toks);
    p.param = param;
    p.allowRefs = allowRefs;
    auto n = p.run();
    if (!n) {
        err = p.err;
        return false;
    }
    root_ = std::move(n);
    hasX_ = p.hasX;
    hasY_ = p.hasY;
    refs_ = p.refs;
    fnCalls_ = p.fnCalls;
    text_ = t;
    return true;
}

double Expr::eval(double x) const
{
    if (!root_) return NAN;
    return EvalNode(root_.get(), x, 0.0, 0.0, nullptr);
}

double Expr::eval(double x, double param) const
{
    if (!root_) return NAN;
    return EvalNode(root_.get(), x, 0.0, param, nullptr);
}

double Expr::evalXY(double x, double y) const
{
    if (!root_) return NAN;
    return EvalNode(root_.get(), x, y, 0.0, nullptr);
}

double Expr::evalResolved(double x,
                          const std::function<double(const std::string &)> &resolve) const
{
    if (!root_) return NAN;
    // param 复用 x 槽位：refs 模式表达式不含 Var 节点（调用侧 containsX/Y 把关），
    // param 命名节点直接取 x 求值
    return EvalNode(root_.get(), x, 0.0, x, &resolve);
}

// 1.5.5 用户函数调用求值（fnApply：函数名+实参值 → 函数值）
double Expr::evalResolved(double x,
                          const std::function<double(const std::string &)> &resolve,
                          const std::function<double(const std::string &, double)> &fnApply) const
{
    if (!root_) return NAN;
    return EvalNode(root_.get(), x, 0.0, x, &resolve, &fnApply);
}

double Expr::evalXYResolved(double x, double y,
                            const std::function<double(const std::string &)> &resolve) const
{
    if (!root_) return NAN;
    return EvalNode(root_.get(), x, y, 0.0, &resolve);
}

// ---------- 矩阵算术求值（1.0.6.2） ----------

bool MatSameDims(const ExprVal &a, const ExprVal &b)
{
    return a.rows == b.rows && a.cols == b.cols;
}

// (r×k)·(k×c) 行主序矩阵乘
bool MatMulVal(const ExprVal &a, const ExprVal &b, ExprVal &o)
{
    if (a.cols != b.rows) return false;
    o.isMat = true;
    o.rows = a.rows;
    o.cols = b.cols;
    o.vals.assign((size_t)a.rows * b.cols, 0.0);
    for (int i = 0; i < a.rows; ++i) {
        for (int k = 0; k < a.cols; ++k) {
            const double piv = a.vals[(size_t)i * a.cols + k];
            if (piv == 0.0) continue;
            for (int j = 0; j < b.cols; ++j)
                o.vals[(size_t)i * b.cols + j] += piv * b.vals[(size_t)k * b.cols + j];
        }
    }
    return true;
}

// 标量 × 矩阵（数乘，两侧同形）
void MatScaleVal(const ExprVal &m, double s, ExprVal &o)
{
    o.isMat = true;
    o.rows = m.rows;
    o.cols = m.cols;
    o.vals.resize(m.vals.size());
    for (size_t i = 0; i < m.vals.size(); ++i) o.vals[i] = m.vals[i] * s;
}

// 依 ValResolve 的树求值。矩阵组合之外的算符/函数返回 false（报错文案
// 由调用方统一给）；一元负沿用解析器的 0-X 树形判定。
bool EvalNodeVal(const Expr::Node *n, const ValResolve *resolve, ExprVal &out)
{
    switch (n->kind) {
    case Expr::Node::Kind::Num:
        out.isMat = false;
        out.num = n->num;
        return true;
    case Expr::Node::Kind::Var:
    case Expr::Node::Kind::YVar:
    case Expr::Node::Kind::Param:
        // 矩阵算术只用于不含 x/y 的赋值式（调用侧 containsX/Y 把关）；防御 NaN
        out.isMat = false;
        out.num = NAN;
        return true;
    case Expr::Node::Kind::Ref:
        return resolve != nullptr && (*resolve)(n->name, out);
    case Expr::Node::Kind::UserCall:
        // 矩阵算术不支持用户函数应用（调用方给运算规则文案）
        return false;
    case Expr::Node::Kind::Call: {
        ExprVal a[2];
        int argc = 0;
        for (auto &arg : n->args) {
            if (argc < 2 && !EvalNodeVal(arg.get(), resolve, a[argc])) return false;
            ++argc;
        }
        double v[2] = { 0, 0 };
        for (int i = 0; i < argc && i < 2; ++i) {
            if (a[i].isMat) return false;   // 函数不接受矩阵实参
            v[i] = a[i].num;
        }
        out.isMat = false;
        out.num = CallFnN(n->name, v, argc);
        return true;
    }
    case Expr::Node::Kind::Bin: {
        ExprVal a;
        if (!EvalNodeVal(n->l.get(), resolve, a)) return false;
        // 后缀一元（! % °）：r 为空，矩阵一律不支持
        if (n->op == '!' || n->op == '%' || n->op == (char)0xB0) {
            if (a.isMat) return false;
            out.isMat = false;
            if (n->op == '!') {
                const long long v = llround(a.num);
                if (std::fabs(a.num - (double)v) > 1e-9 || v < 0 || v > 170) {
                    out.num = NAN;
                    return true;
                }
                double fact = 1.0;
                for (long long i2 = 2; i2 <= v; ++i2) fact *= (double)i2;
                out.num = fact;
            } else if (n->op == '%') {
                out.num = a.num / 100.0;
            } else {
                out.num = a.num * kPi / 180.0;
            }
            return true;
        }
        if (!n->r) return false;
        ExprVal b;
        if (!EvalNodeVal(n->r.get(), resolve, b)) return false;
        out.isMat = false;
        out.num = NAN;
        if (!a.isMat && !b.isMat) {
            switch (n->op) {
            case '+': out.num = a.num + b.num; return true;
            case '-': out.num = a.num - b.num; return true;
            case '*': out.num = a.num * b.num; return true;
            case '/': out.num = a.num / b.num; return true;
            case '^': out.num = pow(a.num, b.num); return true;
            }
            return false;
        }
        // 一元负（解析器将 -X 建为 0-X）：矩阵取逐元素负
        if (n->op == '-' && n->l->kind == Expr::Node::Kind::Num && n->l->num == 0.0) {
            const ExprVal &m = a.isMat ? a : b;
            MatScaleVal(m, -1.0, out);
            return true;
        }
        if (a.isMat && b.isMat) {
            // 同型矩阵 + -；矩阵×矩阵走内维校验的乘
            if (n->op == '*') return MatMulVal(a, b, out);
            if ((n->op != '+' && n->op != '-') || !MatSameDims(a, b)) return false;
            out.isMat = true;
            out.rows = a.rows;
            out.cols = a.cols;
            out.vals.resize(a.vals.size());
            for (size_t i = 0; i < a.vals.size(); ++i)
                out.vals[i] = n->op == '+' ? a.vals[i] + b.vals[i]
                                           : a.vals[i] - b.vals[i];
            return true;
        }
        // 混合标量/矩阵：数乘（两侧）、矩阵÷标量、方阵非负整数次幂
        const ExprVal &m = a.isMat ? a : b;
        const double s = a.isMat ? b.num : a.num;
        if (n->op == '*') {
            MatScaleVal(m, s, out);
            return true;
        }
        if (n->op == '/' && a.isMat) {
            MatScaleVal(m, 1.0 / s, out);
            return true;
        }
        if (n->op == '^' && a.isMat) {
            const long long e = llround(s);
            if (m.rows != m.cols || fabs(s - (double)e) > 1e-9 || e < 0 || e > 64)
                return false;
            if (e == 0) {
                out.isMat = true;
                out.rows = m.rows;
                out.cols = m.cols;
                out.vals.assign((size_t)m.rows * m.cols, 0.0);
                for (int i = 0; i < m.rows; ++i)
                    out.vals[(size_t)i * m.cols + i] = 1.0;
                return true;
            }
            ExprVal acc = m;
            for (long long q = 1; q < e; ++q) {
                ExprVal nxt;
                if (!MatMulVal(acc, m, nxt)) return false;
                acc = std::move(nxt);
            }
            out = std::move(acc);
            return true;
        }
        return false;
    }
    }
    return false;
}

bool Expr::evalVal(const ValResolve &resolve, ExprVal &out) const
{
    if (!root_) return false;
    ExprVal v;
    if (!EvalNodeVal(root_.get(), &resolve, v)) return false;
    out = std::move(v);
    return true;
}

// 148包 复数通道走树：镜像 EvalNodeVal。仅 Num/Ref/Bin(+ − * / ^) 放行；
// 函数调用/比较逻辑/If/含 x/y/Param/后缀算符一律 false（调用方给专用
// 文案）。一元负沿用解析器 0−X 树形自然命中。^ 整数指数（|k|≤32）走
// 复乘平方快速幂（精确），其余极坐标主值；除零口径与 DivC 一致 (0,0)
static bool EvalNodeCx(const Expr::Node *n, const CxResolve *resolve,
                       CxVal &out, const CxVal *pv = nullptr,
                       const CxVal *xv = nullptr)
{
    switch (n->kind) {
    case Expr::Node::Kind::Num:
        out.re = n->num;
        out.im = 0.0;
        return true;
    case Expr::Node::Kind::Var:
        // 157包 复域采样：Var（x）绑定复样本点；无绑定时维持旧口径
        if (xv == nullptr) return false;
        out = *xv;
        return true;
    case Expr::Node::Kind::YVar:
        return false;
    case Expr::Node::Kind::Param:
        // 156包 复函数体：Param（z 形参）绑定实参值；无绑定时维持旧口径
        if (pv == nullptr) return false;
        out = *pv;
        return true;
    case Expr::Node::Kind::Ref:
        return resolve != nullptr && (*resolve)(n->name, out);
    case Expr::Node::Kind::Call: {
        // 157包 复域初等函数（std::complex 主值）：CSolve 超越方程牛顿
        // 求值用。两参/离散函数（mod/min/floor/…）不支持维持 false
        if (n->args.size() != 1) return false;
        CxVal a;
        if (!EvalNodeCx(n->args[0].get(), resolve, a, pv, xv)) return false;
        const std::complex<double> z(a.re, a.im);
        std::complex<double> r2;
        const std::string &nm = n->name;
        if (nm == "sin") r2 = std::sin(z);
        else if (nm == "cos") r2 = std::cos(z);
        else if (nm == "tan") r2 = std::tan(z);
        else if (nm == "asin") r2 = std::asin(z);
        else if (nm == "acos") r2 = std::acos(z);
        else if (nm == "atan") r2 = std::atan(z);
        else if (nm == "sinh") r2 = std::sinh(z);
        else if (nm == "cosh") r2 = std::cosh(z);
        else if (nm == "tanh") r2 = std::tanh(z);
        else if (nm == "exp") r2 = std::exp(z);
        else if (nm == "ln") r2 = std::log(z);
        else if (nm == "log" || nm == "log10") r2 = std::log10(z);
        else if (nm == "sqrt") r2 = std::sqrt(z);
        else if (nm == "abs") r2 = std::complex<double>(std::abs(z), 0.0);
        else return false;
        if (!std::isfinite(r2.real()) || !std::isfinite(r2.imag())) {
            return false;
        }
        out = CxVal{r2.real(), r2.imag()};
        return true;
    }
    case Expr::Node::Kind::If:
        return false;
    case Expr::Node::Kind::UserCall:
        // 复域不支持用户函数应用（复函数体内引用定义期已拒）
        return false;
    case Expr::Node::Kind::Bin: {
        if (n->op == '!' || n->op == '%' || n->op == (char)0xB0 || !n->r) {
            return false;
        }
        CxVal a;
        if (!EvalNodeCx(n->l.get(), resolve, a, pv, xv)) return false;
        CxVal b;
        if (!EvalNodeCx(n->r.get(), resolve, b, pv, xv)) return false;
        switch (n->op) {
        case '+':
            out.re = a.re + b.re;
            out.im = a.im + b.im;
            return true;
        case '-':
            out.re = a.re - b.re;
            out.im = a.im - b.im;
            return true;
        case '*':
            out.re = a.re * b.re - a.im * b.im;
            out.im = a.re * b.im + a.im * b.re;
            return true;
        case '/': {
            const double dd = b.re * b.re + b.im * b.im;
            if (dd < 1e-15) { out.re = 0; out.im = 0; return true; }
            out.re = (a.re * b.re + a.im * b.im) / dd;
            out.im = (a.im * b.re - a.re * b.im) / dd;
            return true;
        }
        case '^': {
            const bool intExp = std::fabs(b.im) < 1e-12
                && std::fabs(b.re - llround(b.re)) < 1e-12
                && std::fabs(b.re) <= 32;
            if (intExp) {
                long long k = llround(b.re);
                CxVal base = a;
                if (k < 0) {
                    const double dd = a.re * a.re + a.im * a.im;
                    if (dd < 1e-15) { out.re = 0; out.im = 0; return true; }
                    base = CxVal{a.re / dd, -a.im / dd};
                    k = -k;
                }
                CxVal r2{1.0, 0.0};
                while (k > 0) {
                    if (k & 1) {
                        r2 = CxVal{r2.re * base.re - r2.im * base.im,
                                   r2.re * base.im + r2.im * base.re};
                    }
                    k >>= 1;
                    if (k > 0) {
                        base = CxVal{base.re * base.re - base.im * base.im,
                                     2 * base.re * base.im};
                    }
                }
                out = r2;
                return true;
            }
            const double r = std::hypot(a.re, a.im);
            if (r < 1e-300) { out.re = 0; out.im = 0; return true; }
            const double th = std::atan2(a.im, a.re);
            const double m = std::pow(r, b.re) * std::exp(-b.im * th);
            const double ang = b.re * th + b.im * std::log(r);
            out.re = m * std::cos(ang);
            out.im = m * std::sin(ang);
            return true;
        }
        default:
            return false;
        }
    }
    }
    return false;
}

bool Expr::evalCx(const CxResolve &resolve, CxVal &out) const
{
    if (!root_) return false;
    CxVal v;
    if (!EvalNodeCx(root_.get(), &resolve, v)) return false;
    out = v;
    return true;
}

bool Expr::evalCxP(const CxResolve &resolve, const CxVal &pv, CxVal &out) const
{
    if (!root_) return false;
    CxVal v;
    if (!EvalNodeCx(root_.get(), &resolve, v, &pv)) return false;
    out = v;
    return true;
}

bool Expr::evalCxX(const CxResolve &resolve, const CxVal &xv, CxVal &out) const
{
    if (!root_) return false;
    CxVal v;
    if (!EvalNodeCx(root_.get(), &resolve, v, nullptr, &xv)) return false;
    out = v;
    return true;
}

// 递归判定子树是否为一次式 k*x+m；常数式 k=0 也算。
// 仅放行 Num / Var / 加减 / 数乘 / 除常数——含任何函数调用、x^2、x*x 等直接判否。
static bool LinearCoefNode(const Expr::Node *n, double &k, double &m)
{
    if (!n) return false;
    if (n->kind == Expr::Node::Kind::Num) { k = 0.0; m = n->num; return true; }
    if (n->kind == Expr::Node::Kind::Var) { k = 1.0; m = 0.0; return true; }
    if (n->kind != Expr::Node::Kind::Bin) return false;
    double aK = 0, aM = 0, bK = 0, bM = 0;
    bool aLin = false, bLin = false;
    switch (n->op) {
    case '+':
        aLin = LinearCoefNode(n->l.get(), aK, aM);
        bLin = LinearCoefNode(n->r.get(), bK, bM);
        if (aLin && bLin) { k = aK + bK; m = aM + bM; return true; }
        return false;
    case '-':
        aLin = LinearCoefNode(n->l.get(), aK, aM);
        bLin = LinearCoefNode(n->r.get(), bK, bM);
        if (aLin && bLin) { k = aK - bK; m = aM - bM; return true; }
        return false;
    case '*':
        aLin = LinearCoefNode(n->l.get(), aK, aM);
        bLin = LinearCoefNode(n->r.get(), bK, bM);
        // 数乘：一侧纯常数 × 另一侧一次式（k=0 表示该侧无 x）
        if (aLin && aK == 0.0 && bLin) { k = aM * bK; m = aM * bM; return true; }
        if (bLin && bK == 0.0 && aLin) { k = bM * aK; m = bM * aM; return true; }
        return false;
    case '/':
        aLin = LinearCoefNode(n->l.get(), aK, aM);
        bLin = LinearCoefNode(n->r.get(), bK, bM);
        // 除以常数（分母无 x 且非零）
        if (aLin && bLin && bK == 0.0 && bM != 0.0) { k = aK / bM; m = aM / bM; return true; }
        return false;
    default:
        return false;
    }
}

bool Expr::linearCoef(double &k, double &m) const
{
    k = 0.0;
    m = 0.0;
    return LinearCoefNode(root_.get(), k, m);
}

// 1.6.9 IsVertexForm：语法口径（上游 AlgoIsVertexForm.isVertexForm）
// （1）剥加减常数项 →（2）剥乘常数 →（3）须为 (…)² 且底数为
// x+C / C−x / x 的规范化一次式。纯语法判定，不做展开/因式分解。
bool Expr::isVertexForm() const
{
    if (!root_) return false;
    using Kind = Node::Kind;
    std::function<bool(const Node *)> isConst = [&](const Node *n) {
        if (!n) return true;
        if (n->kind == Kind::Var || n->kind == Kind::YVar || n->kind == Kind::Param
            || n->kind == Kind::Ref || n->kind == Kind::UserCall) {
            return false;
        }
        if (!isConst(n->l.get()) || !isConst(n->r.get())) return false;
        for (const auto &a : n->args) {
            if (!isConst(a.get())) return false;
        }
        return true;
    };
    std::function<const Node *(const Node *)> stripAdd = [&](const Node *n) -> const Node * {
        while (n && n->kind == Kind::Bin && (n->op == '+' || n->op == '-')) {
            if (isConst(n->r.get())) { n = n->l.get(); continue; }
            if (isConst(n->l.get())) { n = n->r.get(); continue; }
            break;
        }
        return n;
    };
    std::function<const Node *(const Node *)> stripMul = [&](const Node *n) -> const Node * {
        while (n && n->kind == Kind::Bin && n->op == '*') {
            if (isConst(n->r.get())) { n = n->l.get(); continue; }
            if (isConst(n->l.get())) { n = n->r.get(); continue; }
            break;
        }
        return n;
    };
    // 规范化一次式：x / x+C / C−x / x−C
    auto isNormLinear = [&](const Node *n) {
        if (!n) return false;
        if (n->kind == Kind::Var) return true;
        if (n->kind != Kind::Bin || (n->op != '+' && n->op != '-')) return false;
        if (n->op == '+') {
            return (n->l->kind == Kind::Var && isConst(n->r.get()))
                || (n->r->kind == Kind::Var && isConst(n->l.get()));
        }
        if (n->r->kind == Kind::Var && isConst(n->l.get())) return true;   // C−x
        return n->l->kind == Kind::Var && isConst(n->r.get());             // x−C
    };
    const Node *e = stripMul(stripAdd(root_.get()));
    if (!e || e->kind != Kind::Bin || e->op != '^') return false;
    if (!e->r || e->r->kind != Kind::Num || std::fabs(e->r->num - 2.0) > 1e-12) return false;
    return isNormLinear(stripAdd(e->l.get()));
}

// 顶层比较/逻辑（< L > G = N & | ~）→ 布尔对象（1.0.6.4）
// 1.5.5 树根 UserCall 判定 + 实参子树深拷（裸 f(2) 建图上点用）
namespace {
std::unique_ptr<Expr::Node> CloneNodeDeep(const Expr::Node *n)
{
    auto c = std::make_unique<Expr::Node>();
    c->kind = n->kind;
    c->num = n->num;
    c->isBool = n->isBool;
    c->op = n->op;
    c->name = n->name;
    for (const auto &a : n->args) c->args.push_back(CloneNodeDeep(a.get()));
    if (n->l) c->l = CloneNodeDeep(n->l.get());
    if (n->r) c->r = CloneNodeDeep(n->r.get());
    return c;
}
}

bool Expr::rootUserCall(std::string &name, Expr &argOut) const
{
    if (!root_ || root_->kind != Node::Kind::UserCall) return false;
    name = root_->name;
    argOut.root_ =
        std::shared_ptr<const Node>(CloneNodeDeep(root_->args[0].get()));
    argOut.hasX_ = false;
    argOut.hasY_ = false;
    argOut.text_.clear();
    argOut.refs_.clear();
    argOut.fnCalls_.clear();
    return true;
}

bool Expr::isBoolLike() const
{
    if (!root_) return false;
    if (root_->isBool) return true;   // 布尔字面量（1.0.6.5）
    if (root_->kind != Node::Kind::Bin) return false;
    switch (root_->op) {
    case '<': case 'L': case '>': case 'G':
    case '=': case 'N': case '&': case '|': case '~':
        return true;
    }
    return false;
}

} // namespace dreamember
