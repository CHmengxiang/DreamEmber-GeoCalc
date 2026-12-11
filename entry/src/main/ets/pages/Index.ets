import { BusinessError } from '@kit.BasicServicesKit';
import { ConfigurationConstant } from '@kit.AbilityKit';
import { common } from '@kit.AbilityKit';
import { preferences } from '@kit.ArkData';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { router } from '@kit.ArkUI';
import dreamember from 'libdreamember.so';
import { CanvasView } from '../views/CanvasView';

/**
 * 梦烬几何 — 原生主界面
 * N3 第一轮：汉堡菜单抽屉（新建/重置视图/设置/关于）+ 设置底部面板
 * （网格/坐标轴开关，经 AppStorage 同步到 CanvasView 再下发内核）
 * + 返回键栈（菜单 → 设置 → 系统默认退后台）。
 * N3 第三轮：深色模式 + 断点双布局（≥640vp 宽屏，菜单加宽）+ 数学键盘弹出时
 * 底部垫高（自绘键盘是浮层，需手动避让）。
 * 本轮：外观三选项改为"深色模式 + 浅色/深色/跟随系统"按钮行（经
 * ApplicationContext.setColorMode 全局生效并持久化）；N4：菜单新增
 * 打开/保存 .ggb（事件打点，CanvasView 经文件选择器 + fs 完成）。
 * 第五包（2026-09-30）：底部"CAS 求值"冒烟面板删除（上游 无此栏，系早期
 * Giac 集成的测试残留）；菜单加"视图"分组，新增 CAS 视图行（上游经典版
 * 的 CAS 入口同位），经 evt.openCas 打开 CanvasView 底部抽屉 CasPanel。
 */
const DOMAIN: number = 0x0001;
const TAG: string = 'DreamEmber';
// 七十一包④：隐私政策版本号（日期式）——政策内容有任何变更时同步改这里，
// 全量用户下次启动重弹确认弹窗；确认记录（privacyPolicyVersion）存本地
// preferences，与包内版本一致才免弹
const PRIVACY_POLICY_VERSION: string = '20261014';

@Entry
@Component
struct Index {
  private nativeLogged: boolean = false;          // 原生库启动日志只打一次
  @State private menuOpen: boolean = false;       // 汉堡菜单抽屉
  @State private settingsOpen: boolean = false;   // 设置底部面板
  @State private isWide: boolean = false;         // 断点：≥640vp
  // 七十包⑤（华为审核）：首次启动隐私政策告知——底部弹窗，同意后本地
  // 持久化不再弹出；不同意即退出（华为应用市场「首次启动需明确提示阅读
  // 隐私政策」审核项，注册登录界面本应用没有、无需处理）
  @State private privacyOpen: boolean = false;
  // 设置开关（与 CanvasView 共享 AppStorage 键，改动即时同步到内核）
  @StorageLink('opt.showGrid') private setGrid: boolean = true;
  @StorageLink('opt.showAxes') private setAxes: boolean = true;
  // 自绘数学键盘可见 → 页面底部垫高（CanvasView 写入）。第十三包②：
  // 垫高只保留给宽屏（窄屏垫高移入 CanvasView 底栏上方——底栏不动、
  // 键盘盖底栏，避让对齐系统键盘）
  // 第十七包②：ui.mathKbVisible / ui.isWide 页面级垫高门控删除——键盘
  // 垫高（宽/窄屏）整体收进 CanvasView 运行时实测，Index 不再掺和键盘几何
  // 深色模式：跟随系统（EntryAbility 同步）
  @StorageProp('ui.dark') private dark: boolean = false;
  // 1.0.8.1 3D 视图开关（CanvasView 同键 @StorageProp 监听切换画布）
  @StorageProp('view3dOn') private view3dOn: boolean = false;
  // 外观模式：0=跟随系统 1=浅色 2=深色（持久化，Ability 启动时恢复）
  @StorageLink('ui.themeMode') private themeMode: number = 0;
  // 默认输入方式：0=系统键盘 1=自带键盘（持久化，Ability 启动时恢复；
  // 第十五包②：默认改 1=自带键盘）
  @StorageLink('opt.inputMethod') private inputMethodOpt: number = 1;
  // 1.5.4：窗口全屏铺展（EntryAbility）——菜单抽屉顶入状态栏区需顶栏下移，
  // 底部面板（设置/隐私告知）沉入导航条区需底部内边距延色
  @StorageProp('ui.statusTopVp') private statusTopVp: number = 0;
  @StorageProp('ui.navPadVp') private navPadVp: number = 0;
  // 1.5.9 底部避让下限（手机/平板 28；2in1/PC 桌面 0，EntryAbility 维护）
  @StorageProp('ui.avoidFloorVp') private avoidFloorVp: number = 28;
  // 反馈②：页面顶栏删除，☰ ↶ ↷ 移至 CanvasStage 画布右上浮层；撤销状态
  // 真源在 CanvasView（@Prop 直传），菜单请求经 CanvasView.onMenuRequest 回调
  // 打开本页抽屉（打开时顺带打点 evt.dismissKb 收键盘）

  // ---- 深浅两套配色 ----
  private cPage(): string {
    return this.dark ? '#17181A' : '#F0F2F5';
  }

  private cSurface(): string {
    return this.dark ? '#232529' : '#FFFFFF';
  }

  private cText(): string {
    return this.dark ? '#E8EAED' : '#333333';
  }

  private cTitle(): string {
    return this.dark ? '#F2F3F5' : '#1C1C1F';
  }

  private cSub(): string {
    return this.dark ? '#9AA0A6' : '#666666';
  }

  private cFaint(): string {
    return this.dark ? '#6E747D' : '#888888';
  }

  private cAccent(): string {
    return this.dark ? '#8FB6FF' : '#007DFF';
  }

  private cDivider(): string {
    return this.dark ? '#3A3D42' : '#EEEEEE';
  }

  private cScrim(): string {
    return this.dark ? 'rgba(0,0,0,0.55)' : 'rgba(0,0,0,0.40)';
  }

  onPageShow(): void {
    if (this.nativeLogged) {
      return;
    }
    this.nativeLogged = true;
    try {
      const v = dreamember.nativeVersion();
      hilog.info(DOMAIN, TAG, 'native layer: %{public}s', v);
    } catch (err) {
      const e = err as BusinessError;
      hilog.error(DOMAIN, TAG, 'native lib load failed: %{public}s', e.message ?? '');
    }
    this.checkPrivacyConsent();
  }

  // 七十包⑤（华为审核②）：首次启动隐私告知——持久化无同意记录时弹底部
  // 面板；「同意并继续」写本地 preferences（dreamember_settings/privacyOk）
  // 此后永不弹；「不同意」退出应用（审核要求用户有明确拒绝出口）
  // 七十一包④：版本化重弹——本地记录「已确认的政策版本号」，与包内
  // PRIVACY_POLICY_VERSION 不一致（含老版本只有 privacyOk 布尔的存量用户
  // 首次迁移）即重弹；同意后更新记录版本号
  private checkPrivacyConsent(): void {
    try {
      const pref = preferences.getPreferencesSync(
        getContext(this).getApplicationContext(), { name: 'dreamember_settings' });
      const confirmed = pref.getSync('privacyPolicyVersion', '') as string;
      if (confirmed === PRIVACY_POLICY_VERSION) {
        return;
      }
      // 存量迁移：老版本只写过 privacyOk 布尔且政策未变更——视为已确认
      // 当前版本，补写版本号记录、不弹（新装用户无此键、照常弹）
      if (confirmed === '' && pref.getSync('privacyOk', false) === true) {
        pref.putSync('privacyPolicyVersion', PRIVACY_POLICY_VERSION);
        pref.flush();
        return;
      }
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'read privacyOk failed: %{public}s', JSON.stringify(err));
    }
    this.privacyOpen = true;
  }

  private acceptPrivacy(): void {
    this.privacyOpen = false;
    try {
      const pref = preferences.getPreferencesSync(
        getContext(this).getApplicationContext(), { name: 'dreamember_settings' });
      pref.putSync('privacyOk', true);
      pref.putSync('privacyPolicyVersion', PRIVACY_POLICY_VERSION);
      pref.flush();
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'save privacyOk failed: %{public}s', JSON.stringify(err));
    }
  }

  private declinePrivacy(): void {
    // 拒绝即退出（华为审核惯例：不同意隐私政策无法使用应用）
    try {
      (getContext(this) as common.UIAbilityContext).terminateSelf();
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'decline exit failed: %{public}s', JSON.stringify(err));
    }
  }

  // 返回键栈：隐私弹窗（不可返回跳过）→ 指令面板 → 菜单 → 设置 → 无浮层走
  // 系统默认（退后台）。六十八包④（真机反馈⑤）：面板浮层期间系统右滑返回
  // 只关面板（键盘原样），不再穿透收键盘/退桌面——AppStorage 键作
  // CanvasView → Index 信号
  onBackPress(): boolean {
    if (this.privacyOpen) {
      return true;   // 隐私弹窗必须显式选择，返回键不关闭
    }
    if (AppStorage.get<boolean>('ui.cmdOverlayUp') === true) {
      AppStorage.setOrCreate('evt.cmdOverlayBack', Date.now());
      return true;
    }
    if (this.menuOpen) {
      this.menuOpen = false;
      return true;
    }
    if (this.settingsOpen) {
      this.settingsOpen = false;
      return true;
    }
    return false;
  }

  // 一次性事件打点：CanvasView 里 @StorageProp + @Watch 接收
  private fireEvt(key: string): void {
    AppStorage.setOrCreate(key, Date.now());
  }

  private confirmNew(): void {
    this.menuOpen = false;
    AlertDialog.show({
      title: '新建',
      message: '清空全部对象并重置视图？',
      autoCancel: true,
      alignment: DialogAlignment.Center,
      primaryButton: {
        value: '取消',
        action: () => {}
      },
      secondaryButton: {
        value: '清空',
        fontColor: '#F44336',
        action: () => {
          this.fireEvt('evt.clearAll');
        }
      }
    });
  }

  // 外观切换：ApplicationContext.setColorMode 全局生效（Ability
  // onConfigurationUpdate 随之把有效深浅同步到 'ui.dark'），并持久化
  private applyThemeMode(mode: number): void {
    this.themeMode = mode;
    const cm = mode === 2 ? ConfigurationConstant.ColorMode.COLOR_MODE_DARK
      : mode === 1 ? ConfigurationConstant.ColorMode.COLOR_MODE_LIGHT
        : ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET;
    try {
      getContext(this).getApplicationContext().setColorMode(cm);
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'setColorMode failed: %{public}s', JSON.stringify(err));
    }
    try {
      const pref = preferences.getPreferencesSync(
        getContext(this).getApplicationContext(), { name: 'dreamember_settings' });
      pref.putSync('themeMode', mode);
      pref.flush();
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'save themeMode failed: %{public}s', JSON.stringify(err));
    }
  }

  // 默认输入方式切换（CanvasView @Watch 联动切换键盘），并持久化
  private applyInputMethod(mode: number): void {
    if (this.inputMethodOpt === mode) {
      return;
    }
    this.inputMethodOpt = mode;
    try {
      const pref = preferences.getPreferencesSync(
        getContext(this).getApplicationContext(), { name: 'dreamember_settings' });
      pref.putSync('inputMethod', mode);
      pref.flush();
    } catch (err) {
      hilog.warn(DOMAIN, TAG, 'save inputMethod failed: %{public}s', JSON.stringify(err));
    }
  }

  @Builder
  private MenuRow(title: string, sub: string, onTap: () => void) {
    Row() {
      Column() {
        Text(title)
          .fontSize(16)
          .fontColor(this.cText())
        if (sub.length > 0) {
          Text(sub)
            .fontSize(11)
            .fontColor(this.cFaint())
            .margin({ top: 2 })
        }
      }
      .alignItems(HorizontalAlign.Start)
      .layoutWeight(1)
    }
    .width('100%')
    .height(52)
    .padding({ left: 20, right: 16 })
    .onClick(() => onTap())
  }

  // 外观选项按钮（选中高亮胶囊）
  @Builder
  private themeChip(label: string, mode: number) {
    Text(label)
      .fontSize(13)
      .fontColor(this.themeMode === mode ? '#FFFFFF' : this.cText())
      .backgroundColor(this.themeMode === mode ? this.cAccent() : (this.dark ? '#33363B' : '#E9EBF2'))
      .padding({ left: 12, right: 12, top: 6, bottom: 6 })
      .borderRadius(15)
      .stateStyles({
        pressed: {
          .backgroundColor(this.themeMode === mode ? this.cAccent() : (this.dark ? '#3E424A' : '#DDE1EA'))
        }
      })
      .margin({ left: 8 })
      .onClick(() => {
        if (this.themeMode !== mode) {
          this.applyThemeMode(mode);
        }
      })
  }

  // 外观一行：标签 + 三个选项按钮同行
  @Builder
  private themeRow() {
    Row() {
      Text('深色模式')
        .fontSize(15)
        .fontColor(this.cText())
        .layoutWeight(1)
      this.themeChip('浅色', 1)
      this.themeChip('深色', 2)
      this.themeChip('跟随系统', 0)
    }
    .width('100%')
    .height(44)
  }

  // 默认输入方式一行：标签 + 两个选项按钮同行
  @Builder
  private inputMethodRow() {
    Row() {
      Column() {
        Text('默认键盘')
          .fontSize(15)
          .fontColor(this.cText())
        Text('点输入框时优先弹出的键盘，⌨ 仍可临时切换')
          .fontSize(11)
          .fontColor(this.cFaint())
          .margin({ top: 2 })
      }
      .alignItems(HorizontalAlign.Start)
      .layoutWeight(1)
      this.inputChip('系统键盘', 0)
      this.inputChip('自带键盘', 1)
    }
    .width('100%')
    .padding({ top: 8, bottom: 8 })
  }

  // 输入方式选项按钮（选中高亮胶囊，样式同外观选项）
  @Builder
  private inputChip(label: string, mode: number) {
    Text(label)
      .fontSize(13)
      .fontColor(this.inputMethodOpt === mode ? '#FFFFFF' : this.cText())
      .backgroundColor(this.inputMethodOpt === mode ? this.cAccent() : (this.dark ? '#33363B' : '#E9EBF2'))
      .padding({ left: 12, right: 12, top: 6, bottom: 6 })
      .borderRadius(15)
      .stateStyles({
        pressed: {
          .backgroundColor(this.inputMethodOpt === mode ? this.cAccent() : (this.dark ? '#3E424A' : '#DDE1EA'))
        }
      })
      .margin({ left: 8 })
      .onClick(() => {
        this.applyInputMethod(mode);
      })
  }

  // 七十包⑤：首次启动隐私政策底部面板（华为审核样式：标题+摘要+双按钮，
  // 同意持久化、不同意退出；不遮内容层之外的系统区）
  // 七十一包①（真机反馈）：面板体原直接挂根 Stack（alignContent Start=
  // 垂直居中）显示在正中——改「整高容器 + Blank 压底」结构（设置面板同
  // 款）锚定屏幕底，并挂上滑转场（从底部拉起）
  @Builder
  private privacySheet() {
    Column()
      .width('100%')
      .height('100%')
      .backgroundColor('rgba(0,0,0,0.55)')
      .transition(TransitionEffect.OPACITY.animation({ duration: 180 }))

    Column() {
      Blank()

      Column() {
        Text('温馨提示')
          .fontSize(18)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.cTitle())
          .width('100%')
          .margin({ top: 20 })

        Text('欢迎使用梦烬几何！我们非常重视您的个人信息与隐私保护。在您使用本应用前，请务必阅读并了解《隐私政策》：')
          .fontSize(13)
          .fontColor(this.cText())
          .width('100%')
          .margin({ top: 12 })
        Text('《隐私政策》')
          .fontSize(13)
          .fontColor(this.cAccent())
          .width('100%')
          .margin({ top: 4 })
          .onClick(() => {
            // 1.1.0.6①：改跳应用内隐私政策页（开鸿系统实测 openLink 打不开
            // 系统浏览器——政策全文随包内置，与关于页同源跳转 pages/Privacy）
            router.pushUrl({ url: 'pages/Privacy' });
          })
        Text('本应用完全离线运行：您的几何文件、计算数据仅保存在本机，我们不会收集、上传任何个人数据。点击「同意并继续」即表示您已阅读并同意上述政策。')
          .fontSize(13)
          .fontColor(this.cText())
          .width('100%')
          .margin({ top: 8 })

        Row({ space: 12 }) {
          Text('不同意')
            .fontSize(15)
            .fontColor(this.cText())
            .textAlign(TextAlign.Center)
            .height(42)
            .layoutWeight(1)
            .borderRadius(21)
            .backgroundColor(this.dark ? '#33363B' : '#E9EBF2')
            .stateStyles({
              pressed: {
                .backgroundColor(this.dark ? '#3E424A' : '#DDE1EA')
              }
            })
            .onClick(() => this.declinePrivacy())
          Text('同意并继续')
            .fontSize(15)
            .fontColor('#FFFFFF')
            .textAlign(TextAlign.Center)
            .height(42)
            .layoutWeight(1)
            .borderRadius(21)
            .backgroundColor(this.cAccent())
            .onClick(() => this.acceptPrivacy())
        }
        .width('100%')
        .margin({ top: 20, bottom: 8 })
      }
      .width(this.isWide ? '60%' : '100%')
      .padding({ left: 20, right: 20, bottom: 28 + Math.max(this.navPadVp, this.avoidFloorVp) })
      .borderRadius({ topLeft: 16, topRight: 16 })
      .backgroundColor(this.cSurface())
      .alignItems(HorizontalAlign.Start)
      .transition(TransitionEffect.asymmetric(
        TransitionEffect.translate({ y: 380 }).animation({ duration: 240, curve: Curve.EaseOut }),
        TransitionEffect.translate({ y: 380 }).animation({ duration: 200, curve: Curve.EaseOut })
      ))
    }
    .width('100%')
    .height('100%')
  }

  build() {
    Stack({ alignContent: Alignment.Start }) {
      // ---------- 主内容 ----------
      Column() {
        // 画布（C++ kernel + Canvas 渲染 + 手势 + 代数输入条）。反馈②：页面
        // 顶栏删除（无实际内容），☰ ↶ ↷ 由 CanvasStage 画布右上浮层渲染，
        // 菜单请求经 onMenuRequest 回调至此打开抽屉
        Column() {
          CanvasView({
            onMenuRequest: (): void => {
              this.fireEvt('evt.dismissKb');   // 打开菜单收回键盘（上游 行为）
              this.menuOpen = true;
            }
          })
            .width('100%')
            .height('100%')
        }
        .layoutWeight(1)
        .width('100%')

        // CAS 冒烟面板已删除（第五包）：上游 没有底部 CAS 栏，功能迁至
        // ☰ 菜单"视图"→ CAS 视图（evt.openCas → CanvasView 底部抽屉 CasPanel）
        //
        // 第十七包②：页面级键盘垫高（原宽屏 224）删除——垫高改 CanvasView
        // 运行时实测（onInputArea），宽/窄屏统一在组件内部垫，Index 级垫高
        // 与输入行不同组件，反解不收敛
      }
      .width('100%')
      .height('100%')
      .backgroundColor(this.cPage())

      // ---------- 汉堡菜单抽屉 ----------
      if (this.menuOpen) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.cScrim())
          .onClick(() => {
            this.menuOpen = false;
          })
          .transition(TransitionEffect.OPACITY.animation({ duration: 180 }))

        Column() {
          Text('梦烬几何')
            .fontSize(20)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.cTitle())
            .width('100%')
            .padding({ left: 20, top: 24 + this.statusTopVp, bottom: 4 })
          Text('原生几何画板')
            .fontSize(11)
            .fontColor(this.cFaint())
            .width('100%')
            .padding({ left: 20, bottom: 12 })

          Divider().color(this.cDivider())

          // 1.5.1：菜单项多时抽屉溢出——Scroll 包住菜单区（标题区常驻），
          // 小屏/自由窗口下「关于」等末尾行可滚动到达可点（审核项）
          Scroll() {
            Column() {
          this.MenuRow('新建', '清空全部对象并重置视图', () => {
            this.confirmNew();
          })
          this.MenuRow('打开', '读取 .ggb 几何文件', () => {
            this.menuOpen = false;
            this.fireEvt('evt.openGgb');
          })
          // 1.5.1 导出合并：保存 .ggb / 图片 / 动画 GIF 三入口收进
          // 「导出」一行，CanvasView 弹三选弹窗分派（PNG 走系统保存
          // 对话框自带允许确认——与 GIF 路径同口径，不再依赖 SaveButton
          // 安全组件包层）
          this.MenuRow('导出', '保存 .ggb 文件 / 图片 / 动画 GIF', () => {
            this.menuOpen = false;
            this.fireEvt('evt.exportMenu');
          })
          this.MenuRow('插入图片', '图库选图插入画布', () => {
            this.menuOpen = false;
            this.fireEvt('evt.insertImage');
          })
          // 173包 自定义工具宏：把构造序列录制成可复用工具（随 .ggb 保存）
          this.MenuRow('自定义工具', '录制 / 使用 / 管理自定义构造工具', () => {
            this.menuOpen = false;
            this.fireEvt('evt.customTools');
          })
          // 173包 轨迹收口：清除轨迹（GGB Ctrl+F 口径——轨迹保留至显式清除）
          this.MenuRow('清除轨迹', '清空全部对象的轨迹追踪残留', () => {
            this.menuOpen = false;
            this.fireEvt('evt.clearTraces');
          })
          this.MenuRow('复制构图', '当前构图 .ggb 文本进剪贴板', () => {
            this.menuOpen = false;
            this.fireEvt('evt.copyGgb');
          })
          this.MenuRow('构造步骤', '构造序逐步回看与步进导航', () => {
            this.menuOpen = false;
            this.fireEvt('evt.openSteps');
          })

          Divider().color(this.cDivider())

          // 视图分组（上游经典版 的 CAS 入口就在 ☰ 菜单"视图"里，第五包
          // 照此迁入；重置视图同属视图操作归组）
          Text('视图')
            .fontSize(12)
            .fontColor(this.cFaint())
            .width('100%')
            .padding({ left: 20, top: 10, bottom: 2 })
          // 1.0.8.1 3D 视图开关（真源 AppStorage view3dOn，CanvasView 切画布）
          this.MenuRow(this.view3dOn ? '退出 3D 视图' : '3D 视图',
            '三维点 / 曲面 / 球柱 / 平面 · 拖动旋转视角', () => {
              this.menuOpen = false;
              AppStorage.setOrCreate('view3dOn', !this.view3dOn);
            })
          this.MenuRow('CAS 视图', '符号计算：解方程 / 化简 / 微积分', () => {
            this.menuOpen = false;
            this.fireEvt('evt.openCas');
          })
          // 1.1.0.6⑤：3D 的视角复位并入本项（原 3D 右上「复位」按钮已删）
          // ——描述按当前视图给出：2D 回标准缩放与原点，3D 回标准轨道视角
          this.MenuRow('重置视图',
            this.view3dOn ? '回到标准视角（方位 30° · 仰角 20°）'
              : '回到标准缩放与原点居中', () => {
              this.menuOpen = false;
              this.fireEvt('evt.resetView');
            })

          Divider().color(this.cDivider())

          this.MenuRow('设置', '键盘 / 网格 / 坐标轴 / 外观', () => {
            this.menuOpen = false;
            this.settingsOpen = true;
          })
          this.MenuRow('关于', '版本与许可声明', () => {
            this.menuOpen = false;
            router.pushUrl({ url: 'pages/About' });
          })

          // 三十八轮：页脚声明改事实表述（早期 Web 方案遗留文案已撤，现应用
          // 零第三方代码；开源地址见「关于」页）
          // 1.5.4（真机复核）：非方角屏底部圆角会裁到「关于」行文案——页脚
          // 底部留出导航条高度的空白（PC/方角无导航条时为 0，无变化）
          Text('原创独立开发 · 源码按 GPL-3.0 协议开源\n基于开源 CAS 库 giac（GPL-3.0+）')
            .fontSize(10)
            .fontColor(this.dark ? '#5F646B' : '#AAAAAA')
            .width('100%')
            .padding({ left: 20, top: 16, bottom: 20 + Math.max(this.navPadVp, this.avoidFloorVp) })
            }
          }
          .scrollBar(BarState.Auto)
          .align(Alignment.Top)
          // 1.6.2（用户令）：侧栏内容超高出现滚动条时支持边界回弹——
          // 顶部/底部越界拖动跟手回弹（EdgeEffect.Spring 弹簧效果）
          .edgeEffect(EdgeEffect.Spring)
          // 1.5.9 ☰ 侧栏滚动修复（用户反馈：手机上侧栏底部内容缺失）：抽屉
          // Column 内的 Scroll 此前无高度约束——高度随内容撑开，而它排在
          // 标题区之下，滚到底时末尾一段仍落在屏幕外（可滚动量按整列高
          // 算，少滚了标题区那一段）。layoutWeight(1) 让 Scroll 恰占标题区
          // 以下的剩余高度，内容超出部分可完整滚出；内容不足时照常 wrap，
          // PC 高窗口无变化。待冒烟在手机布局实测确认
          .layoutWeight(1)
          .constraintSize({ minWidth: this.isWide ? 360 : 300 })
          .width(this.isWide ? 360 : 300)
        }
        .width(this.isWide ? 360 : 300)
        .height('100%')
        .backgroundColor(this.cSurface())
        .alignItems(HorizontalAlign.Start)
        // 1.6.2（用户令）：抽屉内容区左滑收回——水平左滑超过 40vp 松手即关
        //（与点遮罩/点菜单项关闭同口径）。水平 Pan 不与内部 Scroll 的垂直
        // 滚动争抢（方向过滤），菜单行点击不受影响（位移小于点击阈值）
        .gesture(PanGesture({ fingers: 1, direction: PanDirection.Horizontal })
          .onActionEnd((e: GestureEvent) => {
            if (e.offsetX < -40) {
              this.menuOpen = false;
            }
          }))
        .transition(TransitionEffect.asymmetric(
          TransitionEffect.translate({ x: -380 }).animation({ duration: 200 }),
          TransitionEffect.translate({ x: -380 }).animation({ duration: 200 })
        ))
      }

      // ---------- 设置底部面板 ----------
      if (this.settingsOpen) {
        Column()
          .width('100%')
          .height('100%')
          .backgroundColor(this.cScrim())
          .onClick(() => {
            this.settingsOpen = false;
          })
          .transition(TransitionEffect.OPACITY.animation({ duration: 180 }))

        Column() {
          // 面板上方空白：点击即退出设置（真机十四轮；面板本体与"完成"按钮保留，
          // 空白层不遮挡面板区域交互——点行/开关命中子组件）
          Blank()
            .onClick(() => {
              this.settingsOpen = false;
            })

          Column() {
            Row() {
              Text('设置')
                .fontSize(16)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.cText())
                .layoutWeight(1)
              Text('完成')
                .fontSize(15)
                .fontColor(this.cAccent())
                .padding({ left: 12, right: 2 })
                .onClick(() => {
                  this.settingsOpen = false;
                })
            }
            .width('100%')

            Divider().color(this.cDivider()).margin({ top: 10, bottom: 2 })

            Text('外观')
              .fontSize(13)
              .fontColor(this.cSub())
              .width('100%')
              .margin({ top: 6, bottom: 2 })

            this.themeRow()

            Divider().color(this.cDivider()).margin({ top: 4, bottom: 2 })

            Text('视图')
              .fontSize(13)
              .fontColor(this.cSub())
              .width('100%')
              .margin({ top: 6, bottom: 2 })

            Row() {
              Column() {
                Text('显示网格')
                  .fontSize(15)
                  .fontColor(this.cText())
                Text('从刻度延伸的灰色方格网')
                  .fontSize(11)
                  .fontColor(this.cFaint())
                  .margin({ top: 2 })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.setGrid })
                .selectedColor('#007DFF')
                .onChange((on: boolean) => {
                  this.setGrid = on;
                })
            }
            .width('100%')
            .height(56)

            Row() {
              Column() {
                Text('显示坐标轴')
                  .fontSize(15)
                  .fontColor(this.cText())
                Text('坐标轴、刻度与轴上数字')
                  .fontSize(11)
                  .fontColor(this.cFaint())
                  .margin({ top: 2 })
              }
              .alignItems(HorizontalAlign.Start)
              .layoutWeight(1)
              Toggle({ type: ToggleType.Switch, isOn: this.setAxes })
                .selectedColor('#007DFF')
                .onChange((on: boolean) => {
                  this.setAxes = on;
                })
            }
            .width('100%')
            .height(56)

            Divider().color(this.cDivider()).margin({ top: 4, bottom: 2 })

            Text('输入')
              .fontSize(13)
              .fontColor(this.cSub())
              .width('100%')
              .margin({ top: 6, bottom: 2 })

            this.inputMethodRow()
          }
          .width(this.isWide ? '60%' : '100%')
          .padding({ left: 16, right: 16, top: 14, bottom: 24 + Math.max(this.navPadVp, this.avoidFloorVp) })
          .borderRadius({ topLeft: 16, topRight: 16 })
          .backgroundColor(this.cSurface())
        }
        .width('100%')
        .height('100%')
        .alignItems(HorizontalAlign.Center)
        .transition(TransitionEffect.asymmetric(
          TransitionEffect.translate({ y: 340 }).animation({ duration: 200 }),
          TransitionEffect.translate({ y: 340 }).animation({ duration: 200 })
        ))
      }

      // ---------- 首次启动隐私政策底部面板（七十包⑤，最上层） ----------
      if (this.privacyOpen) {
        this.privacySheet()
      }
    }
    .width('100%')
    .height('100%')
    .onAreaChange((_o: Area, n: Area) => {
      this.isWide = (n.width as number) >= 640;
    })
  }
}
