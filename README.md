# 梦烬几何 DreamEmber GeoCalc

> 原生 OpenHarmony 交互式数学工具：动态几何、函数图像、CAS 符号计算、离散几何、海龟绘图、表格与控件，全离线。

**梦烬几何**是一款面向学生、教师和数学爱好者的交互式数学工具，采用纯原生 ArkTS + NAPI C++ 内核开发（核心功能零 Web 组件），全部功能离线可用，不申请任何权限、不收集任何数据，图形文件仅保存在设备本地。

## 功能特性

- **动态几何**：点、线段、直线、射线、圆、多边形、角、切线、中点、交点、垂线、垂直平分线、角平分线、向量等对象，旋转、位似、平移等几何变换；随时度量长度、距离、面积、周长、斜率与角度；
- **3D 立体视图**：点、线、面、球、曲面（参数/隐式），空间直线与平面的交点、截面与投影，支持 3D 自旋与透视切换；
- **函数与微积分**：函数图像、滑块联动、逐点求值；求导、积分、极限、泰勒展开、微分方程数值解、特殊函数（伽马、贝塔、黎曼 zeta、Lambert W 等）由本地计算机代数引擎精确计算；
- **求解与 CAS**：方程/方程组求解、因式分解、展开、化简、三角化简、线性代数（特征值、特征向量、LU/QR/SVD、Jordan 标准形）、Gröbner 基、Laplace 变换等符号计算；
- **离散几何**：凸包、Voronoi 图、Delaunay 三角剖分、最小生成树、旅行商路线、三角形中心（内心/重心/外心/垂心/九点圆心等）、最短路径、区域交线、刚体多边形；
- **海龟绘图**：建龟、前进、后退、左右转、抬笔/落笔，笔色分段轨迹与龟形标志；
- **表格与单元格**：单元格取值、区域列表、列/行填充、列名，表格区与数据视图联动；
- **交互控件**：按钮、复选框（控制对象显隐）、输入框（绑定对象值）；
- **金融函数**：终值、现值、每期支付额、利率求解（Excel 口径）；
- **代数区**：所有对象集中列出，行内改名、改值、改定义，改一步图就变；自带数学符号键盘与 LaTeX 公式排版，命令逐字补全；
- **双形态布局**：手机竖屏单手操作；平板与 2in1 宽屏自动切换三栏停靠布局；**2in1 / PC 设备首次启动为最大化窗口（非全屏）**，任务栏保持可见；
- **深浅色自适应**：跟随系统外观；
- **纯离线**：无广告、无账号、不联网、不收集任何数据。

## 系统要求

- OpenHarmony 6.1+ （API23+）
- 设备类型：`phone`、`tablet`与 `2in1`

## 从源码构建

1. 克隆本仓库：

   ```bash
   git clone https://gitee.com/CH_mengxiang/DreamEmber-GeoCalc.git
   ```

2. 用 **DevEco Studio** 打开工程根目录，等待 SDK 与依赖自动就绪（会自动生成本机文件 `local.properties`，该文件不入库）。

3. 配置签名：`File > Project Structure > Signing Configs`。**仓库不含任何签名材料**（根 `build-profile.json5` 的 `signingConfigs` 已清空），请使用自己的调试/发布证书。

4. 构建（DevEco 菜单 `Build > Build Hap(s)/APP(s)`，或命令行）：

   ```bash
   # Windows 示例：使用 DevEco Studio 自带 hvigor
   node "C:\Program Files\Huawei\DevEco Studio\tools\hvigor\bin\hvigorw.js" \
     --mode module -p module=dreamEmberGeoCalc@default -p product=default \
     -p buildMode=release assembleHap --no-daemon
   ```

   若命令行报找不到 SDK，设置环境变量 `OHOS_BASE_SDK_HOME` 指向 OpenHarmony SDK 目录。

5. 产物位于 `entry/build/default/outputs/default/`（`assembleApp` 的 `.app` 产物在工程根 `build/outputs/default/`）。

C++ 内核（`cpp/kernel/`、`cpp/cas/`）与静态链接的 giac CAS 源码（`cpp/giac/`）由 hvigor 经 CMake 自动编译，首次构建耗时较长，请耐心等待。

## 工程结构

```
DreamEmber-GeoCalc/
├── AppScope/                    # 应用级配置（app.json5、应用图标与名称）
├── entry/                       # entry 模块 dreamEmberGeoCalc
│   └── src/main/
│       ├── ets/                 # ArkTS UI（页面、组件、内核交互编排、数学键盘）
│       ├── cpp/
│       │   ├── kernel/          # 几何内核 C++（对象模型、表达式求值、视图、文件读写、几何算法底座）
│       │   ├── ratex/           # LaTeX 排版桥（RaTeX 引擎预编译 libratex_ffi.so + 自研转换器 ratex_napi.cpp）
│       │   ├── cas/             # CAS 薄封装（对接 giac）
│       │   ├── giac/            # 第三方 CAS 库 giac（GPL-3.0+，静态链接）
│       │   ├── kernel_napi.cpp  # NAPI 导出层
│       │   ├── napi_init.cpp
│       │   └── types/           # ArkTS 侧 .d.ts 声明
│       ├── resources/           # 图标、字符串等资源
│       └── module.json5         # 模块配置（零权限声明）
├── host-tests/                  # 内核宿主端单元测试（test16–test25、LaTeX 转换器测试）
├── build-profile.json5          # 工程构建配置（签名段已清空）
├── hvigorfile.ts / hvigor/      # hvigor 构建系统
└── oh-package.json5             # 依赖管理
```

## 宿主端测试

`host-tests/` 内含 10 套内核宿主端单元测试（`test16.cpp`–`test25.cpp`），无需设备，直接用 g++ 在 PC 上编译运行（在 `entry/src/main/cpp/` 目录下执行，以 test16 为例）：

```bash
g++ -std=c++17 -D_USE_MATH_DEFINES -include cmath -include cstring -I . \
  ../../../host-tests/test16.cpp kernel/app.cpp kernel/expr.cpp \
  kernel/geos.cpp kernel/view.cpp kernel/ggbfile.cpp cas/cas_wrapper.cpp \
  -lz -o test16.exe
```

各套件的覆盖范围见文件头部注释；全部通过（0 FAIL）即内核回归绿。

## 许可证

本项目以 **GPL-3.0-or-later** 协议开源，详见 [LICENSE](LICENSE)。

本应用使用以下第三方开源组件（完整声明见 [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)）：

- **giac**（© Bernard Parisse / Institut Fourier，GPL-3.0-or-later）——计算机代数系统，静态链接进内核，源码随本仓库发布于 `entry/src/main/cpp/giac/`；依据 GPL 条款，本项目整体以 GNU GPL-3.0-or-later 发布；
- **[RaTeX](https://github.com/erweixin/RaTeX)**（© erweixin，MIT）——KaTeX 兼容的纯 Rust LaTeX 数学排版引擎，以预编译 `libratex_ffi.so` 随包分发；
- **KaTeX 数学字体**（© The KaTeX Authors，SIL Open Font License 1.1）——公式字形，20 个 TTF 随包 rawfile 分发（包内含 `OFL.txt`）。

## 声明

- 本项目为独立开源项目，与 GeoGebra 官方（GeoGebra GmbH）无任何关联；未使用其商标、图形资源或源代码（开发过程中参考了其公开源码与交互设计）。
- 应用全离线运行，不申请任何系统权限，不收集任何数据。
