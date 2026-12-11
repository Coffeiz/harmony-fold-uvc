import { AbilityConstant, UIAbility, Want } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { window } from '@kit.ArkUI';

const DOMAIN = 0xFF00;
const TAG = 'FoldUvcAbility';

export default class EntryAbility extends UIAbility {
  onCreate(want: Want, _launchParam: AbilityConstant.LaunchParam): void {
    hilog.info(DOMAIN, TAG, 'EntryAbility onCreate action=%{public}s', want.action ?? '');
    AppStorage.setOrCreate('usbAttachEpoch', Date.now());
  }

  onNewWant(want: Want, _launchParam: AbilityConstant.LaunchParam): void {
    hilog.info(DOMAIN, TAG, 'EntryAbility onNewWant action=%{public}s', want.action ?? '');
    // Trigger USB re-probe when launched/brought to front by USB attach.
    // 经 USB 插入拉起或回到前台时触发重新枚举。
    AppStorage.setOrCreate('usbAttachEpoch', Date.now());
  }

  onWindowStageCreate(windowStage: window.WindowStage): void {
    windowStage.getMainWindow((err, win) => {
      if (err.code) {
        hilog.error(DOMAIN, TAG, 'getMainWindow failed: %{public}d', err.code);
        return;
      }
      // Portable monitor mode: keep OLED screen awake and immersive.
      // 便携显示器模式：保持屏幕常亮并进入沉浸式全屏。
      win.setWindowKeepScreenOn(true).catch(() => {});
      win.setWindowLayoutFullScreen(true).catch(() => {});
      win.setWindowSystemBarEnable([]).catch(() => {});
    });

    windowStage.loadContent('pages/Index', (err) => {
      if (err.code) {
        hilog.error(DOMAIN, TAG, 'Failed to load Index: %{public}s', JSON.stringify(err));
      }
    });
  }

  onDestroy(): void {
    hilog.info(DOMAIN, TAG, 'EntryAbility onDestroy');
  }
}
