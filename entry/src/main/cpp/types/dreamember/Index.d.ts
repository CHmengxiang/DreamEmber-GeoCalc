/**
 * dreamember 原生层类型定义
 * N0：CAS；N1：画布 kernel；N2：代数区对象列表；N3：显示开关/重置视图/新建
 */
export const casCaseval: (expr: string) => string;
export const nativeVersion: () => string;

// N1 画布内核（行协议字符串）
export const kernelInput: (expr: string) => string;
export const kernelDeleteLast: () => string;
export const kernelDeleteObj: (label: string) => string;
export const kernelAlgebra: () => string;
export const kernelRender: (width: number, height: number, uiScale?: number, dark?: boolean) => string;
// 1.0.8.1 三维视图（3D 一期）：帧协议与 2D 同一套
export const kernelRender3D: (width: number, height: number, uiScale?: number, dark?: boolean) => string;
export const kernel3DRotate: (dx: number, dy: number) => string;
// 1.6.8 子批四 SetSpinSpeed：自旋步进（按内核 spinSpeed 推进 yaw 一帧并
// 返回重绘帧；speed=0 原样返回，View3D 定时器据此停摆）
export const kernel3DSpin: () => string;
export const kernel3DZoom: (factor: number) => string;
export const kernel3DReset: () => string;
export const kernel3DPreset: (kind: number) => string;
// 1.0.8.3 3D 视图平移（双指拖动像素增量）
export const kernel3DPan: (dx: number, dy: number) => string;
export const kernel3DPick: (px: number, py: number) => string;
// 1.1.3.5 选中拾取（点优先回退非点对象；不置拖点态）
export const kernel3DPickSel: (px: number, py: number) => string;
export const kernel3DDragPoint: (dx: number, dy: number) => string;
// 1.1.3.2 三维工具状态机点按（3D 视图路由，工具名与 2D 共用 kernelTool）
export const kernelToolTap3D: (px: number, py: number) => string;
export const kernelPickPoint: (px: number, py: number) => string;
export const kernelDragPointTo: (px: number, py: number) => string;
export const kernelEndDrag: () => void;
export const kernelGestureZoom: (px: number, py: number, factor: number, fast?: boolean) => string;
export const kernelPan: (dx: number, dy: number, fast?: boolean) => string;

// N3 菜单/设置
export const kernelSetOptions: (grid: boolean, axes: boolean) => string;
export const kernelResetView: () => string;
export const kernelClearAll: () => string;

// N4 .ggb 文件读写（zip 容器 + GeoGebra 兼容 XML）
export const kernelGetGgb: () => ArrayBuffer;
export const kernelGetXmlText: () => string;
// 173包 自定义工具宏：列表协议（每行 "name|参数1,参数2|主输出定义"，
// 空表空串）；录制/删除/重命名走 kernelInput 的
// DefineTool(name, outLabel) / DeleteTool(name) / RenameTool(old, new)
export const kernelMacros: () => string;
// 1.5.4 自定义工具改名：成功返回宏列表（面板直接回灌），失败 "error: ..."
export const kernelRenameTool: (oldName: string, newName: string) => string;
// 173包 图片角柄缩放：右下角柄拖到 (px,py)（位图像素）等比缩放，
// 返回重绘帧；对象不存在 "-|"
export const kernelResizeImage: (label: string, px: number, py: number) => string;
// 173包 官方图片宽高比回灌：官方 XML 只存左右角点，解码后按像素宽高比
// 校正高度（底边不动）；仅官方载入的图片生效，返回重绘帧
export const kernelImageAspect: (label: string, iw: number, ih: number) => string;
// 158包 图片 media：字节按标签键存取（.ggb 打包随行）+ 视图信息
export const kernelSetMedia: (label: string, data: ArrayBuffer) => void;
export const kernelGetMedia: (label: string) => ArrayBuffer;
export const kernelViewInfo: () => string;
// 1.6.8 子批四 SetPerspective：内核透视切换信号（"1"=开 3D "0"=回 2D），
// CanvasView input() 后轮询比对 view3dOn
export const kernelWant3D: () => string;
// 141包 轨迹追踪：kernelSetTrace(label, on) 开关（开/关均清缓冲）；
// kernelClearTraces() 清全部缓冲（开关状态保持）
export const kernelSetTrace: (label: string, on: boolean) => void;
export const kernelClearTraces: () => void;
export const kernelLoadGgb: (data: ArrayBuffer) => string;

// N5 点选式工具栏 / 对象拾取 / 滑动条与动画
export const kernelTool: (name: string) => void;
export const kernelToolTap: (px: number, py: number) => string;
// 二十六包 工具第二批：工具参数弹窗确认（toolTap 返回 ask| 后调用）
export const kernelToolParam: (value: string) => string;
export const kernelPickObj: (px: number, py: number) => string;
export const kernelSetVisible: (label: string, vis: boolean) => string;
export const kernelSelect: (label: string) => void;
export const kernelRename: (oldLabel: string, newLabel: string) => string;
export const kernelRedefine: (label: string, expr: string) => string;
export const kernelSetSlider: (label: string, value: number) => string;
// 二十八包⑤：滑动条四参数原子应用（max>min 校验，值钳位+吸附+级联重算）
export const kernelSetSliderParams: (label: string, min: number, max: number,
  step: number, value: number) => string;
export const kernelSetFillAlpha: (label: string, alpha: number) => string;
export const kernelAnimateToggle: (label: string) => string;
export const kernelAnyAnimating: () => string;
export const kernelAnimTick: (dt: number) => string;

// 轮 A 通用属性 API：新增对象属性不再各开一条导出；value/definition 文本
// 可能含 '=' 或 ';'，故不在属性快照内
export const kernelGetProps: (label: string) => string;
export const kernelSetProp: (label: string, key: string, value: string) => string;

// 二十三包 表格视图批量求值（GGB TableValuesView）：labels/xs 逗号分隔，
// 返回行 ';' 分隔、格 ',' 分隔；不可求值（不等式/竖直线/未知对象）与非
// 有限值输出空格串
export const kernelTableEval: (labels: string, xs: string) => string;

// 1.0.7.1 数值对象原始双精度取值（回归分析读单元格真值）；非数值类返回 NaN
export const kernelObjValue: (label: string) => number;
// 1.0.7.1 函数值表「显示点」叠加层：spec = "f:0,1,2;g:0,1"（列标签:x 序列），
// 空串清空；渲染按对象当前定义求 y，重定义/拖动随动
export const kernelSetTablePoints: (spec: string) => string;

// 轮 B 撤销/重做：内核 XML 快照栈（容量 50）。离散变更（输入/重定义/删除/
// 改名/显隐/清空/工具作图）内核自动打点；连续手势（拖点/滑杆拖动/透明度
// 拖动）由宿主在首次变更前调 kernelPushUndo
export const kernelPushUndo: () => string;        // "ok"
export const kernelUndo: () => string;            // "ok" | "no"
export const kernelRedo: () => string;            // "ok" | "no"
export const kernelUndoState: () => string;       // "撤销深度,重做深度"

// 五十二包 RaTeX（libratex_ffi.so NAPI 桥）：LaTeX 排版显示层
// ratexLayout(latex, displayMode, color?): "ok|<DisplayList JSON>" | "error:<msg>"
// displayMode 0=inline 1=display；color 可选 '#RRGGBB'（五十四包：主题色透传，
// 缺省黑。协议见 Ratex docs/DISPLAYLIST_JSON_PROTOCOL.md）
export const ratexLayout: (latex: string, displayMode: number, color?: string) => string;
// ratexConvert(linear, rest?): "ok|<latex>"（完整转换）| "raw|<原文>"（含未知构造）
// 六十一包②：rest=光标后剩余串时，在 linear/rest 边界（光标落点）插入
// 魔色 rule 探针 {\color{#010203}\rule{0.05em}{0.8em}}，供光标定位
export const ratexConvert: (linear: string, rest?: string) => string;
// 150包 动画导出 GIF：frames=连续 RGBA 帧缓冲，w/h/帧数/帧延时ms
// → GIF89a 字节 ArrayBuffer（编码失败为空 buffer）
export const kernelExportGif: (frames: ArrayBuffer, w: number, h: number,
  frameCount: number, delayMs: number) => ArrayBuffer;
