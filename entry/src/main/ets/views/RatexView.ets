// RatexView.ets — RaTeX LaTeX 排版渲染组件（五十二包）。
// 链路：线性数学串 → native ratexConvert（转 LaTeX，含未知构造返回 raw）
// → native ratexLayout（libratex_ffi.so 排版）→ DisplayList JSON →
// 本组件解析并用 Canvas 绘制。
//
// DisplayList 协议 v1（RaTeX docs/DISPLAYLIST_JSON_PROTOCOL.md）：
//   {version, width, height(ascent), depth(descent), items[]}，坐标全 em
//   （×fontSize=像素），**原点左上、y 向下、基线在 y=height**（五十四包
//   修正③：item.y 直接从盒顶量取绘制，不得再叠加基线偏移——此前把 item.y
//   加到基线上，整体下移一个 ascent，下半被画布裁掉）。item 四型：
//   GlyphPath{font 短名, char_code, x, y, scale}（KaTeX 字体字形，字体短名
//   ↔ rawfile/fonts/KaTeX_*.ttf 映射）、Line（分数线/上划线）、Rect、Path
//   （MoveTo/LineTo/CubicTo/QuadTo/Close，根号大钩形等）。
//
// 字体加载：@ohos.font.registerFont 以 $rawfile 路径注册 KaTeX 全套 TTF
//（family 名 = Katex<短名去连字符>）。五十六包②：字形绘制不再依赖字体
// 服务——Rust FFI 直接把 TrueType 轮廓内嵌进 GlyphPath.commands（em 坐标
// 相对 item.x/y，y 已翻转为盒顶起算），drawItem 见 commands 即走 Path 填充；
// 真机 registerFont 时灵时不灵（Math-Italic 斜体时有时无）且 measureText
// 探测不可用（measureText 不解析注册字体，回退设备也报"相等"），故轮廓
// 是主路径、fillText 只兜底系统回退字形（CJK 等 FFI 无字节的字体）。
//
// 异步时序：registerFont 提交后触发 repaint；首次布局在字体就绪后进行。
import { canvasDensity, mathFontScale } from './canvasUtil';
import ratexNative from 'libdreamember.so';
import font from '@ohos.font';
import type { UIContext } from '@ohos.arkui.UIContext';

// 五十八包：KaTeX 字形视觉补偿。同标称字号下 KaTeX 的 x-height/cap-height
// 比系统 sans-serif 小一档（真机 57 包反馈①「渲染出来的字体略微小了点」），
// em 坐标 ×fontSize 前统一放大。编辑行 MathField 的 RaTeX 路径同用本系数。
// 六十六包①起再乘宽窗补偿 mathFontScale（ui.isWide，PC/平板观看距离补偿）
export const RATEX_FONT_SCALE: number = 1.1;

// KaTeX 字体短名 → rawfile 文件名映射（RaTeX FontId::as_str）
const KATEX_FONTS: Map<string, string> = new Map([
  ['Main-Regular', 'KaTeX_Main-Regular.ttf'],
  ['Main-Bold', 'KaTeX_Main-Bold.ttf'],
  ['Main-Italic', 'KaTeX_Main-Italic.ttf'],
  ['Main-BoldItalic', 'KaTeX_Main-BoldItalic.ttf'],
  ['Math-Italic', 'KaTeX_Math-Italic.ttf'],
  ['Math-BoldItalic', 'KaTeX_Math-BoldItalic.ttf'],
  ['AMS-Regular', 'KaTeX_AMS-Regular.ttf'],
  ['Caligraphic-Regular', 'KaTeX_Caligraphic-Regular.ttf'],
  ['Caligraphic-Bold', 'KaTeX_Caligraphic-Bold.ttf'],
  ['Fraktur-Regular', 'KaTeX_Fraktur-Regular.ttf'],
  ['Fraktur-Bold', 'KaTeX_Fraktur-Bold.ttf'],
  ['SansSerif-Regular', 'KaTeX_SansSerif-Regular.ttf'],
  ['SansSerif-Italic', 'KaTeX_SansSerif-Italic.ttf'],
  ['SansSerif-Bold', 'KaTeX_SansSerif-Bold.ttf'],
  ['Script-Regular', 'KaTeX_Script-Regular.ttf'],
  ['Typewriter-Regular', 'KaTeX_Typewriter-Regular.ttf'],
  ['Size1-Regular', 'KaTeX_Size1-Regular.ttf'],
  ['Size2-Regular', 'KaTeX_Size2-Regular.ttf'],
  ['Size3-Regular', 'KaTeX_Size3-Regular.ttf'],
  ['Size4-Regular', 'KaTeX_Size4-Regular.ttf'],
]);

// 已注册字体集合（进程级，重复注册会报错）
const registeredFonts: Set<string> = new Set();

interface DisplayListItem {
  type?: string;
  x?: number;
  y?: number;
  width?: number;
  height?: number;
  thickness?: number;
  scale?: number;
  font?: string;
  char_code?: number;
  commands?: DisplayPathCommand[];
  dashed?: boolean;
  color?: number[] | Record<string, number>;  // [r,g,b] 或 {r,g,b,a} 0-1
}

interface DisplayPathCommand {
  type?: string;
  x?: number;
  y?: number;
  x1?: number;
  y1?: number;
  x2?: number;
  y2?: number;
}

interface DisplayList {
  version?: number;
  width?: number;
  height?: number;
  depth?: number;
  items?: DisplayListItem[];
}

// 排版结果（em 几何原样持有，绘制时统一 ×fontSize）
export class RatexLayoutResult {
  json: string = '';
  widthEm: number = 0;
  heightEm: number = 0;
  depthEm: number = 0;
  items: DisplayListItem[] = [];
}

// 解析 DisplayList JSON（协议向前兼容：未知字段忽略、缺字段用默认值）；
// 结构异常抛错（调用方回退旧 painter）
export function parseRatexDisplayList(json: string): RatexLayoutResult {
  const raw = JSON.parse(json) as Record<string, object>;
  const out = new RatexLayoutResult();
  out.json = json;
  out.widthEm = raw['width'] !== undefined ? Number(raw['width']) : 0;
  out.heightEm = raw['height'] !== undefined ? Number(raw['height']) : 0;
  out.depthEm = raw['depth'] !== undefined ? Number(raw['depth']) : 0;
  const items = raw['items'];
  if (Array.isArray(items)) {
    out.items = items as DisplayListItem[];
  }
  if (out.items.length === 0 && out.widthEm === 0 && out.heightEm === 0) {
    throw new Error('ratex empty display list');
  }
  return out;
}

// 线性串 → LaTeX（native 转换；raw| 前缀=含未知构造，调用方回退）
export function ratexConvertLinear(linear: string): string | null {
  try {
    const r = ratexNative.ratexConvert(linear) as string;
    if (r.startsWith('ok|')) {
      return r.substring(3);
    }
    return null;
  } catch (e) {
    return null;
  }
}

// 线性串 → LaTeX，带光标探针（六十一包②，GGB CursorAtom 同源模型）：
// rest 缀于 linear 之后整体转换，native 在两段边界（=光标落点，ArkTS 已
// 按 UTF-16 切好串）插入魔色 rule（#010203）；排版后从 DisplayList 找该
// 色 Line 项即得光标 x 与上下文盒（脚本内引擎自动缩放+升降）。失败 null
export function ratexConvertCaret(linear: string, rest: string): string | null {
  try {
    const r = ratexNative.ratexConvert(linear, rest) as string;
    if (r.startsWith('ok|')) {
      return r.substring(3);
    }
    return null;
  } catch (e) {
    return null;
  }
}

// LaTeX → DisplayList（native 排版；异常/错误返回 null）。
// color 可选 '#RRGGBB'（五十四包：主题色透传 native，DisplayList 内 item
// 色即主题色；缺省黑）
export function ratexLayoutLatex(latex: string, color?: string): RatexLayoutResult | null {
  try {
    const r = ratexNative.ratexLayout(latex, 0, color) as string;
    if (!r.startsWith('ok|')) {
      return null;
    }
    return parseRatexDisplayList(r.substring(3));
  } catch (e) {
    return null;
  }
}

// 排版可用性探测（MathText 快速判定用，不保留结果）：转换+排版全通才 true
export function ratexLayoutOk(latex: string): boolean {
  return ratexLayoutLatex(latex) !== null;
}

// 注册单个 KaTeX 字体：优先 UIContext Font 注册（全局 font.registerFont
// 自 API18 起废弃），失败再落全局接口；familySrc 用 $rawfile Resource 形式。
function registerOneFont(family: string, file: string, ui?: UIContext): boolean {
  const opts: font.FontOptions = {
    familyName: family,
    familySrc: $rawfile(`fonts/${file}`)
  };
  if (ui !== undefined) {
    try {
      ui.getFont().registerFont(opts);
      return true;
    } catch (e) {
      // 落全局接口重试
    }
  }
  try {
    font.registerFont(opts);
    return true;
  } catch (e) {
    return false;
  }
}

// 注册全部 KaTeX 字体（幂等，按 family 记账；注册失败不记账、下个组件
// 实例创建时重试）。registerFont 同步返回，但部分版本底层字体装载异步
// 完成——宿主组件需延迟重绘兜底（见 RatexView.aboutToAppear）。失败打
// [ratex] 日志留证。五十六包②：注册结果只影响 fillText 兜底路径
//（CJK 等系统回退字形），KaTeX 字形全部走内嵌轮廓，不再依赖本机制。
export function registerKatexFonts(done: () => void, ui?: UIContext): void {
  KATEX_FONTS.forEach((file: string, short: string) => {
    if (registeredFonts.has(short)) {
      return;
    }
    const family = 'Katex' + short.replace(/-/g, '');
    if (registerOneFont(family, file, ui)) {
      registeredFonts.add(short);
    } else {
      console.warn(`[ratex] register FAIL: ${family} (${file})`);
    }
  });
  done();
  console.warn(`[ratex-rv] fonts registered=${registeredFonts.size}/${KATEX_FONTS.size}`);
}

// item 色（DisplayList 内嵌色优先，否则宿主主题色）；五十八包起为模块级
// 函数——编辑行 MathField 的 RaTeX 路径直接复用同一绘制实现。六十一包②
// 起导出：光标探针按魔色 #010203 精确匹配定位
export function ratexItemColor(item: DisplayListItem, fallback: string): string {
  const c = item.color;
  if (Array.isArray(c) && c.length >= 3) {
    const to255 = (v: number): number => Math.round(Math.max(0, Math.min(1, v)) * 255);
    const hex = (v: number): string => v.toString(16).padStart(2, '0');
    return '#' + hex(to255(c[0])) + hex(to255(c[1])) + hex(to255(c[2]));
  }
  if (c !== undefined && !Array.isArray(c)) {
    const r = c['r'];
    const g = c['g'];
    const b = c['b'];
    if (typeof r === 'number' && typeof g === 'number' && typeof b === 'number') {
      const to255 = (v: number): number => Math.round(Math.max(0, Math.min(1, v)) * 255);
      const hex = (v: number): string => v.toString(16).padStart(2, '0');
      return '#' + hex(to255(r)) + hex(to255(g)) + hex(to255(b));
    }
  }
  return fallback;
}

// 单 item 绘制。fs=有效字号（em→vp，调用方负责乘视觉补偿）；topPad=盒
// 顶到画布顶的偏移；padX=内容左缘水平偏移（编辑行左衬 8 用，缺省 0）
export function ratexDrawItem(ctx: CanvasRenderingContext2D,
  item: DisplayListItem, fs: number, topPad: number, fallbackColor: string,
  padX: number = 0): void {
  const color = ratexItemColor(item, fallbackColor);
  const x = padX + (item.x !== undefined ? item.x : 0) * fs;
  const y = topPad + (item.y !== undefined ? item.y : 0) * fs;
  const t = item.type;
  if (t === 'GlyphPath') {
    // 五十六包②：内嵌轮廓优先（Path 命令 schema 与 Path item 同源，
    // 坐标相对 item.x/y 的 em，y 已由 FFI 翻转为盒顶起算）——不依赖
    // 字体服务，真机/模拟器渲染一致；无轮廓再走 fillText 兜底
    if (Array.isArray(item.commands) && item.commands.length > 0) {
      ratexDrawPath(ctx, item, fs, topPad, color, padX);
      return;
    }
    const short = item.font !== undefined ? item.font : 'Main-Regular';
    const file = KATEX_FONTS.get(short);
    if (file === undefined || item.char_code === undefined) {
      return;
    }
    const family = 'Katex' + short.replace(/-/g, '');
    const scale = item.scale !== undefined ? item.scale : 1;
    ctx.font = `${Math.round(fs * scale * canvasDensity())}px ${family}`;
    ctx.fillStyle = color;
    ctx.fillText(String.fromCodePoint(item.char_code), x, y);
  } else if (t === 'Line') {
    // 分数线/上划线：y 为线中心，thickness 为线宽
    const th = Math.max(0.5, (item.thickness !== undefined ? item.thickness : 0.04) * fs);
    const w = (item.width !== undefined ? item.width : 0) * fs;
    ctx.fillStyle = color;
    ctx.fillRect(x, y - th / 2, w, th);
  } else if (t === 'Rect') {
    ctx.fillStyle = color;
    ctx.fillRect(x, y,
      (item.width !== undefined ? item.width : 0) * fs,
      (item.height !== undefined ? item.height : 0) * fs);
  } else if (t === 'Path') {
    ratexDrawPath(ctx, item, fs, topPad, color, padX);
  }
}

// Path/GlyphPath.commands 轮廓绘制（em 命令坐标相对 item.x/y，padX 平移）。
// 五十九包：命令坐标须乘 item.scale——FFI 不把缩放烘进轮廓（宿主 dump
// 实证：x^{2} 上标 scale=0.7、\sqrt[3] 根次 scale=0.5，命令坐标为全尺寸
// 字形），旧码漏乘致上标与 base 同大、且上探出布局盒顶部被裁（真机 58
// 包反馈②③同根因）；Path 型（根号钩形）无 scale 字段缺省 1 不受影响
function ratexDrawPath(ctx: CanvasRenderingContext2D, item: DisplayListItem,
  fs: number, topPad: number, color: string, padX: number = 0): void {
  const cmds = item.commands;
  if (!Array.isArray(cmds) || cmds.length === 0) {
    return;
  }
  const sc = item.scale !== undefined ? item.scale : 1;
  const ox = padX + (item.x !== undefined ? item.x : 0) * fs;
  const oy = topPad + (item.y !== undefined ? item.y : 0) * fs;
  ctx.beginPath();
  let open = false;
  for (let i = 0; i < cmds.length; i++) {
    const c = cmds[i];
    const t = c.type;
    if (t === 'MoveTo' && c.x !== undefined && c.y !== undefined) {
      ctx.moveTo(ox + c.x * fs * sc, oy + c.y * fs * sc);
      open = true;
    } else if (t === 'LineTo' && c.x !== undefined && c.y !== undefined) {
      ctx.lineTo(ox + c.x * fs * sc, oy + c.y * fs * sc);
    } else if (t === 'CubicTo' && c.x1 !== undefined && c.x2 !== undefined
      && c.x !== undefined) {
      ctx.bezierCurveTo(ox + c.x1 * fs * sc, oy + (c.y1 as number) * fs * sc,
        ox + c.x2 * fs * sc, oy + (c.y2 as number) * fs * sc,
        ox + c.x * fs * sc, oy + (c.y as number) * fs * sc);
    } else if (t === 'QuadTo' && c.x1 !== undefined && c.x !== undefined) {
      ctx.quadraticCurveTo(ox + c.x1 * fs * sc, oy + (c.y1 as number) * fs * sc,
        ox + c.x * fs * sc, oy + (c.y as number) * fs * sc);
    } else if (t === 'Close') {
      ctx.closePath();
    }
  }
  if (!open) {
    return;
  }
  if (item.dashed === true) {
    ctx.setLineDash([3, 2]);
  }
  ctx.fillStyle = color;
  ctx.fill();
  ctx.setLineDash([]);
}

@Component
export struct RatexView {
  @Prop @Watch('repaint') raw: string = '';
  @Prop @Watch('repaint') dark: boolean = false;
  @Prop @Watch('repaint') fontSize: number = 13;
  @Prop @Watch('repaint') color: string = '#333333';
  // 代数区 LaTeX 文本直排：raw 已是 LaTeX（含反斜杠命令，如 SurdText /
  // ScientificText 的 isLaTeX 文本）时跳过线性转换，直接 ratexLayoutLatex。
  @Prop latexMode: boolean = false;
  // 六十六包①：宽窗公式字号补偿（ui.isWide ≥640vp 断点，CanvasView 发
  // 布）——PC/平板观看距离远，同 vp 公式显小；宽窄切换即重绘
  @StorageProp('ui.isWide') @Watch('repaint') private isWide: boolean = false;
  onResult: (ok: boolean) => void = (_ok: boolean) => {};
  @State private contentW: number = 40;
  @State private contentH: number = 22;
  private settings: RenderingContextSettings = new RenderingContextSettings(true);
  private ctx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.settings);
  private ready: boolean = false;
  private fontsReady: boolean = false;
  private lay: RatexLayoutResult | null = null;
  private den: number = canvasDensity();
  // 1.2.0.7 风暴治理：排版缓存键（raw+色+字号+字体就绪位）——键命中复用
  // 缓存 DisplayList，免重复原生 convert+layout+JSON 解析；lastEvW/H 记
  // 最近一次 area 事件尺寸，同尺寸连续事件=滚动位移型，跳过整帧重绘
  private layKey: string = '\u0000';
  private lastEvW: number = -1;
  private lastEvH: number = -1;

  aboutToAppear(): void {
    registerKatexFonts(() => {
      this.fontsReady = true;
      this.repaint();
    }, this.getUIContext());
    // 兜底重绘：部分版本底层字体装载异步完成，晚到的重绘避免首帧
    // （乃至常驻）回退系统字体
    setTimeout(() => this.repaint(), 150);
    setTimeout(() => this.repaint(), 600);
  }

  repaint(): void {
    if (this.ready) {
      this.paint();
    }
  }

  // 1.2.0.7 风暴治理：同尺寸连续 area 事件（代数区滚动位移、同帧重复
  // 派发）且排版键未变 → 跳过整帧重绘。尺寸变化的首个事件仍全量重绘
  //（缓冲重分配后内容需重建）。§92 APP_INPUT_BLOCK 根因即每个位移事件
  // 都做原生排版+JSON 解析+全量字形绘制
  private repaintOnArea(w: number, h: number): void {
    const same = w === this.lastEvW && h === this.lastEvH;
    this.lastEvW = w;
    this.lastEvH = h;
    const fs = this.fontSize * RATEX_FONT_SCALE * mathFontScale(this.isWide);
    const key = this.raw + '\u0002' + this.color + '\u0002' + fs.toFixed(3)
      + (this.fontsReady ? 'F' : '') + (this.latexMode ? 'L' : '');
    if (same && key === this.layKey && this.lay !== null) {
      this.onResult(true);
      return;
    }
    this.repaint();
  }

  // 线性串 → LaTeX → 排版 → 几何就绪；任一步失败返回 false（宿主回退）
  private layout(): boolean {
    const latex = this.latexMode ? this.raw : ratexConvertLinear(this.raw);
    if (latex === null) {
      console.warn(`[ratex-rv] convert FAIL raw=${JSON.stringify(this.raw)}`);
      return false;
    }
    const lay = ratexLayoutLatex(latex, this.color);
    if (lay === null) {
      console.warn(`[ratex-rv] layout FAIL latex=${latex}`);
      return false;
    }
    this.lay = lay;
    return true;
  }

  private paint(): void {
    // 五十八包①：字号视觉补偿（KaTeX 同标称字号偏小一档）；六十六包①：
    // 宽窗再乘 1.35（PC/平板观看距离补偿，窄窗恒 1 与手机一致）
    const fs = this.fontSize * RATEX_FONT_SCALE * mathFontScale(this.isWide);
    // 1.2.0.7 风暴治理：排版键未变时复用缓存 DisplayList（只重绘不重排）
    const key = this.raw + '\u0002' + this.color + '\u0002' + fs.toFixed(3)
      + (this.fontsReady ? 'F' : '') + (this.latexMode ? 'L' : '');
    if (key !== this.layKey || this.lay === null) {
      if (!this.layout()) {
        this.onResult(false);
        return;
      }
      this.layKey = key;
    }
    const lay = this.lay as RatexLayoutResult;
    // em → vp：坐标全 em × fontSize；Canvas 坐标 vp 口径（第十五包③终案）。
    // 五十四包③修正：item.y 为盒顶起算（基线在 y=height），直接绘制，
    // 只加 pad 顶边距——不再叠加基线偏移（旧码整体下移一个 ascent 被裁）
    const pad = 2;
    const w = Math.max(12, Math.ceil(lay.widthEm * fs) + pad * 2);
    const h = Math.max(fs + 6, Math.ceil((lay.heightEm + lay.depthEm) * fs) + pad * 2);
    if (Math.abs(w - this.contentW) > 0.5 || Math.abs(h - this.contentH) > 0.5) {
      this.contentW = w;
      this.contentH = h;
    }
    const color = this.color;
    this.ctx.clearRect(0, 0, this.contentW + 8, this.contentH + 8);
    this.ctx.fillStyle = color;
    this.ctx.strokeStyle = color;
    this.ctx.textBaseline = 'alphabetic';
    let nCmd = 0;
    for (let i = 0; i < lay.items.length; i++) {
      const it = lay.items[i];
      if (Array.isArray(it.commands) && it.commands.length > 0) {
        nCmd++;
      }
      this.drawItem(it, fs, pad, color);
    }
    if (nCmd === 0 && lay.items.length > 0) {
      console.warn(`[ratex-rv] paint NO-CMDS fs=${fs} items=${lay.items.length} ` +
        `fonts=${registeredFonts.size}`);
    }
    this.onResult(true);
  }

  private drawItem(item: DisplayListItem, fs: number, topPad: number,
    fallbackColor: string): void {
    ratexDrawItem(this.ctx, item, fs, topPad, fallbackColor);
  }

  build() {
    Canvas(this.ctx)
      .width(this.contentW)
      .height(this.contentH)
      .constraintSize({ maxWidth: '78%' })
      .clip(true)
      .onReady(() => {
        this.ready = true;
        this.paint();
      })
      .onAreaChange((_o: Area, n: Area) => this.repaintOnArea(
        Number(n.width), Number(n.height)))
  }
}
