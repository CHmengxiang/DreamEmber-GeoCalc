import { AbilityConstant, Configuration, ConfigurationConstant, UIAbility, Want } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { preferences } from '@kit.ArkData';
import { webview } from '@kit.ArkWeb';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { window, display } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';

const DOMAIN = 0x0000;

export default class EntryAbility extends UIAbility {
  onCreate(want: Want, launchParam: AbilityConstant.LaunchParam): void {
    // N3 深色模式：应用保持跟随系统（NOT_SET），再按持久化的外观设置覆盖
    try {
      this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_NOT_SET);
    } catch (err) {
      hilog.error(DOMAIN, 'testTag', 'Failed to set colorMode. Cause: %{public}s', JSON.stringify(err));
    }
    this.restoreThemeMode();
    this.restoreInputMethod();
    // 同步系统/应用色深给 ArkUI 组件树（'ui.dark'）
    this.syncColorMode();
    // 1.5.9 2in1/PC 免顶底避让：桌面形态（deviceInfo.deviceType 为 2in1；pc
    // 为防御性同义取值——API 26 枚举 DeviceTypes 仅 TYPE_2IN1）窗口是系统
    // 标题栏的自由窗口，无状态栏/导航条悬浮遮挡内容。手机/平板的「状态栏
    // 避让下限 28vp」与「导航条避让下限 max(navPadVp, 28)」在桌面上是两条
    // 多余留白——桌面跳过。'ui.avoidFloorVp' 为底部下限单一真源（CanvasView
    // 两处 / Index 三处消费）；'ui.desktop' 供日志与调试核对
    this.detectDesktop();
    // 记录设备形态信息：deviceTypes=device 下 app 无法从系统直接拿到 phone/tablet 标签，
    // 用 screen density/width 与 marketName 辅助判定 UI 布局，若异常可在 hilog 中核对。
    try {
      hilog.info(DOMAIN, 'testTag',
        'device: marketName=%{public}s productModel=%{public}s sdkApi=%{public}d osFullName=%{public}s',
        deviceInfo.marketName, deviceInfo.productModel, deviceInfo.sdkApiVersion, deviceInfo.osFullName);
    } catch (err) {
      hilog.warn(DOMAIN, 'testTag', 'deviceInfo unavailable: %{public}s', JSON.stringify(err));
    }
    // 预热 Web 内核：在 Web 组件首次创建前完成内核初始化，
    // 消除内核冷启动带来的首帧白屏延迟（官方建议在 Ability onCreate 调用）。
    try {
      webview.WebviewController.initializeWebEngine();
    } catch (err) {
      hilog.error(DOMAIN, 'testTag', 'initializeWebEngine failed. Cause: %{public}s', JSON.stringify(err));
    }
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onCreate');
  }

  // 1.5.9 桌面形态判定（2in1/PC）：deviceType 小写比对 2in1 / pc。KaihongOS
  // deviceType 同为 pc（用户确认），一并归入桌面。读取异常一律按非桌面处理
  // （维持 28vp 避让——手机/平板审核口径的保守默认）。
  private detectDesktop(): void {
    let desktop = false;
    let dt = '';
    try {
      dt = deviceInfo.deviceType.toLowerCase();
      desktop = dt === '2in1' || dt === 'pc';
    } catch (err) {
      hilog.warn(DOMAIN, 'testTag', 'deviceType read failed, keep avoidance. %{public}s', JSON.stringify(err));
    }
    AppStorage.setOrCreate('ui.desktop', desktop);
    AppStorage.setOrCreate('ui.avoidFloorVp', desktop ? 0 : 28);
    hilog.info(DOMAIN, 'testTag', 'deviceType=%{public}s desktop=%{public}s', dt, desktop);
  }

  // 恢复持久化的外观设置（0=跟随系统 1=浅色 2=深色，Index 设置页写入）
  private restoreThemeMode(): void {
    try {
      const pref = preferences.getPreferencesSync(
        this.context.getApplicationContext(), { name: 'dreamember_settings' });
      const mode = pref.getSync('themeMode', 0) as number;
      AppStorage.setOrCreate('ui.themeMode', mode);
      if (mode === 2) {
        this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_DARK);
      } else if (mode === 1) {
        this.context.getApplicationContext().setColorMode(ConfigurationConstant.ColorMode.COLOR_MODE_LIGHT);
      }
    } catch (err) {
      hilog.warn(DOMAIN, 'testTag', 'restoreThemeMode failed. %{public}s', JSON.stringify(err));
    }
  }

  // 恢复持久化的默认输入方式（0=系统键盘 1=自带键盘，Index 设置页写入）。
  // 第十六包③：第十五包把默认翻成 1 但真机未生效——v1 及之前的版本默认
  // 0=系统键盘，且旧包已把当时的默认值写进了持久化（restoreInputMethod
  // 的「已持久化不受影响」把旧默认当成了用户选择，设置页也显示系统键盘
  // 选中）。用 optDefaultsVer 标记区分：无标记 → 持久化值是旧默认残留，
  // 一次性翻到新默认 1=自带键盘并写回；此后用户在设置页的显式选择照常
  // 持久化、永久生效
  private restoreInputMethod(): void {
    try {
      const pref = preferences.getPreferencesSync(
        this.context.getApplicationContext(), { name: 'dreamember_settings' });
      const ver = pref.getSync('optDefaultsVer', 0) as number;
      let mode = pref.getSync('inputMethod', 1) as number;
      if (ver < 2) {
        mode = 1;
        pref.putSync('optDefaultsVer', 2);
        pref.putSync('inputMethod', mode);
        pref.flush();
      }
      AppStorage.setOrCreate('opt.inputMethod', mode);
    } catch (err) {
      hilog.warn(DOMAIN, 'testTag', 'restoreInputMethod failed. %{public}s', JSON.stringify(err));
    }
  }

  // 系统深浅色切换（含首次启动读取），广播给所有组件（AppStorage 'ui.dark'）
  private syncColorMode(colorMode?: ConfigurationConstant.ColorMode): void {
    let dark = false;
    if (colorMode !== undefined) {
      dark = colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK;
    } else {
      try {
        const cfg: Configuration = this.context.config;
        dark = cfg.colorMode === ConfigurationConstant.ColorMode.COLOR_MODE_DARK;
      } catch (err) {
        hilog.warn(DOMAIN, 'testTag', 'read config failed, default light. %{public}s', JSON.stringify(err));
      }
    }
    AppStorage.setOrCreate('ui.dark', dark);
  }

  onConfigurationUpdate(newConfig: Configuration): void {
    this.syncColorMode(newConfig.colorMode);
    // 1.5.4：全屏铺展后画布顶入状态栏区，状态栏内容色随主题（设置页切换
    // 外观经 setColorMode 触发本回调）
    this.applySystemBarTheme();
  }

  // 1.5.4：状态栏内容色随有效深浅（浅色画布配深色内容、深色画布配浅色
  // 内容）。onWindowStageCreate（冷启动/铺满成功后）与 onConfigurationUpdate
  // （系统/应用主题切换）调用
  private applySystemBarTheme(): void {
    try {
      window.getLastWindow(this.context).then((w: window.Window) => {
        const dark = AppStorage.get<boolean>('ui.dark') === true;
        w.setWindowSystemBarProperties({
          statusBarContentColor: dark ? '#F2F3F5' : '#1C1C1F'
        });
      }).catch((_e: BusinessError) => {
      });
    } catch (_e) {
    }
  }

  onDestroy(): void {
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onDestroy');
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    // Main window is created, set main page for this ability
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onWindowStageCreate');

    // 1.5.4（真机复核）：窗口全屏铺展——应用最上/最下的系统避让区黑边消除：
    // 画布向上拓展进状态栏区，底栏背景色下沉导航条区（按钮位不变）。
    // 铺满后「页面底 = 窗口底」，第十九包①键盘反解的导航条差额
    // 'ui.navBottomVp' 归 0（mathKbOverlay 下探平移、applyKbSpacer 折算、
    // 滑动条避让管线同源消费，全部自洽归零）；状态栏高度存
    // 'ui.statusTopVp' 供画布浮层按钮/指令面板顶栏/次级页顶栏下移避让，
    // 导航条实高存 'ui.navPadVp' 供面板类底部内边距延色。
    // 铺满失败（部分 PC/自由窗口受限）时维持旧避让布局：navBottomVp
    // 回填查询值、statusTopVp 置 0，行为与 1.5.3 全等
    try {
      const mainWin = windowStage.getMainWindowSync();
      const den = display.getDefaultDisplaySync().densityPixels;
      let navVp = 0;
      let statusVp = 0;
      try {
        const nav = mainWin.getWindowAvoidArea(window.AvoidAreaType.TYPE_NAVIGATION_INDICATOR);
        navVp = Math.round((nav.bottomRect.height / den) * 10) / 10;
      } catch (err) {
        hilog.warn(DOMAIN, 'testTag', 'navIndicator query failed. %{public}s', JSON.stringify(err));
      }
      try {
        const sys = mainWin.getWindowAvoidArea(window.AvoidAreaType.TYPE_SYSTEM);
        statusVp = Math.round((sys.topRect.height / den) * 10) / 10;
      } catch (err) {
        hilog.warn(DOMAIN, 'testTag', 'statusBar query failed. %{public}s', JSON.stringify(err));
      }
      AppStorage.setOrCreate('ui.navPadVp', navVp);
      const desktop = AppStorage.get<boolean>('ui.desktop') === true;
      if (desktop) {
        // 1.6.10 桌面形态（2in1/PC）：首次启动为最大化窗口（非全屏）——
        // maximize(EXIT_IMMERSIVE)=最大化且退出全屏沉浸态，保留标题栏/任务栏
        // 可见；避免 KaihongOS 类桌面任务栏顶层遮挡按钮。桌面无状态栏悬浮，
        // statusTopVp 取查询值（约 0）、navBottomVp 归 0。
        mainWin.maximize(window.MaximizePresentation.EXIT_IMMERSIVE).then(() => {
          AppStorage.setOrCreate('ui.statusTopVp', statusVp);
          AppStorage.setOrCreate('ui.navBottomVp', 0);
          this.applySystemBarTheme();
        }).catch((_e: BusinessError) => {
          AppStorage.setOrCreate('ui.statusTopVp', 0);
          AppStorage.setOrCreate('ui.navBottomVp', navVp);
          hilog.warn(DOMAIN, 'testTag', '%{public}s', 'maximize failed, keep legacy avoid layout');
        });
      } else {
        mainWin.setWindowLayoutFullScreen(true).then(() => {
          // 1.5.6 华为审核：折叠设备状态栏高度可能 <28vp（审核硬指标），取
          // max(查询值, 28) 兜底——现代设备状态栏均 ≥28vp，不会误伤。
          AppStorage.setOrCreate('ui.statusTopVp', Math.max(statusVp, 28));
          AppStorage.setOrCreate('ui.navBottomVp', 0);
          this.applySystemBarTheme();
        }).catch((_e: BusinessError) => {
          AppStorage.setOrCreate('ui.statusTopVp', 0);
          AppStorage.setOrCreate('ui.navBottomVp', navVp);
          hilog.warn(DOMAIN, 'testTag', '%{public}s', 'layoutFullScreen failed, keep legacy avoid layout');
        });
      }
    } catch (err) {
      AppStorage.setOrCreate('ui.navBottomVp', 0);
      AppStorage.setOrCreate('ui.statusTopVp', 0);
      AppStorage.setOrCreate('ui.navPadVp', 0);
      hilog.warn(DOMAIN, 'testTag', 'fullscreen setup failed. %{public}s', JSON.stringify(err));
    }

    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(DOMAIN, 'testTag', 'Failed to load the content. Cause: %{public}s', JSON.stringify(err));
        return;
      }
      hilog.info(DOMAIN, 'testTag', 'Succeeded in loading the content.');
    });
  }

  onWindowStageDestroy(): void {
    // Main window is destroyed, release UI related resources
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onWindowStageDestroy');
  }

  onForeground(): void {
    // Ability has brought to foreground
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onForeground');
  }

  onBackground(): void {
    // Ability has back to background
    hilog.info(DOMAIN, 'testTag', '%{public}s', 'Ability onBackground');
  }
}