import { display } from '@kit.ArkUI';
import { Callback } from '@kit.BasicServicesKit';
import nativeMonitor, { PipelineStats } from 'libfold_uvc_monitor.so';
import { UsbDeviceHelper, UsbSessionInfo } from '../usb/UsbDeviceHelper';

@Entry
@Component
struct Index {
  @StorageProp('usbAttachEpoch') @Watch('onUsbAttachEpoch') usbAttachEpoch: number = 0;

  @State isHalfFolded: boolean = false;
  @State showFloatingBar: boolean = true;
  @State connected: boolean = false;
  @State statusMessage: string = '等待插入 USB-C HDMI 采集卡 / Waiting for UVC capture card';

  @State aspectMode: number = 0; // 0: 16:9, 1: 4:3, 2: Fill
  @State pseudoHdrEnabled: boolean = false;
  @State pseudoHdrStrength: number = 0.5;
  @State crtEnabled: boolean = false;
  @State crtIntensity: number = 0.6;
  @State muted: boolean = false;
  @State volume: number = 1.0;

  @State resolutionText: string = '--';
  @State fpsText: string = '0';
  @State latencyMsText: string = '--';
  @State droppedText: string = '0';

  private usbHelper: UsbDeviceHelper = new UsbDeviceHelper();
  private statsTimerId: number = -1;
  private lastRenderedCount: number = 0;
  private foldCallback: Callback<display.FoldStatus> | null = null;

  aboutToAppear(): void {
    this.updateFoldStatus(this.readCurrentFoldStatus());
    this.foldCallback = (status: display.FoldStatus) => {
      this.updateFoldStatus(status);
    };
    try {
      display.on('foldStatusChange', this.foldCallback);
    } catch (_e) {
      // Non-foldable emulator fallback: stay in unfolded layout.
    }

    this.usbHelper.startWatching((info: UsbSessionInfo) => {
      this.connected = info.connected;
      this.statusMessage = info.message;
    });

    this.startStatsPolling();
    void this.usbHelper.connectFirstUvcDevice();
  }

  onPageShow(): void {
    if (!this.connected) {
      void this.usbHelper.connectFirstUvcDevice();
    }
  }

  onPageHide(): void {
    this.usbHelper.disconnect();
  }

  aboutToDisappear(): void {
    if (this.statsTimerId >= 0) {
      clearInterval(this.statsTimerId);
      this.statsTimerId = -1;
    }
    if (this.foldCallback) {
      try {
        display.off('foldStatusChange', this.foldCallback);
      } catch (_e) {}
      this.foldCallback = null;
    }
    this.usbHelper.stopWatching();
  }

  onUsbAttachEpoch(): void {
    void this.usbHelper.connectFirstUvcDevice();
  }

  private readCurrentFoldStatus(): display.FoldStatus {
    try {
      return display.getFoldStatus();
    } catch (_e) {
      return display.FoldStatus.FOLD_STATUS_UNKNOWN;
    }
  }

  private updateFoldStatus(status: display.FoldStatus): void {
    this.isHalfFolded = (status === display.FoldStatus.FOLD_STATUS_HALF_FOLDED);
  }

  private startStatsPolling(): void {
    this.lastRenderedCount = 0;
    this.statsTimerId = setInterval(() => {
      const s: PipelineStats = nativeMonitor.getStats();
      const delta = s.framesRendered - this.lastRenderedCount;
      this.lastRenderedCount = s.framesRendered;
      this.fpsText = `${delta}`;
      this.droppedText = `${s.framesDropped}`;
      if (s.width > 0 && s.height > 0) {
        this.resolutionText = `${s.width}x${s.height} ${s.isYuy2 ? 'YUY2' : 'MJPEG'}`;
      }
      if (s.lastLatencyUs > 0) {
        this.latencyMsText = `${(s.lastLatencyUs / 1000).toFixed(1)} ms`;
      }
    }, 1000);
  }

  private applyHdr(): void {
    nativeMonitor.setPseudoHdr(this.pseudoHdrEnabled ? this.pseudoHdrStrength : 0.0);
  }

  private applyCrt(): void {
    nativeMonitor.setCrtScanline(this.crtEnabled ? this.crtIntensity : 0.0);
  }

  @Builder
  VideoViewport() {
    Stack({ alignContent: Alignment.Bottom }) {
      XComponent({
        id: 'uvc_monitor_surface',
        type: XComponentType.SURFACE,
        libraryname: 'fold_uvc_monitor',
      })
        .width('100%')
        .height('100%')
        .onClick(() => {
          if (!this.isHalfFolded) {
            this.showFloatingBar = !this.showFloatingBar;
          }
        })

      if (!this.connected) {
        Column({ space: 10 }) {
          Text(this.statusMessage)
            .fontColor('#E5E7EB')
            .fontSize(14)
          Button('扫描并连接 UVC 采集卡 / Scan UVC')
            .backgroundColor('#2563EB')
            .fontColor('#FFFFFF')
            .onClick(() => {
              void this.usbHelper.connectFirstUvcDevice();
            })
        }
        .padding(16)
        .backgroundColor('#CC090D16')
        .borderRadius(12)
        .margin({ bottom: 24 })
      } else if (!this.isHalfFolded && this.showFloatingBar) {
        Row({ space: 10 }) {
          Text(`${this.resolutionText} · ${this.fpsText}fps · ${this.latencyMsText}`)
            .fontColor('#D1D5DB')
            .fontSize(12)
          Button(this.aspectMode === 0 ? '16:9' : (this.aspectMode === 1 ? '4:3' : '铺满'))
            .height(30)
            .fontSize(12)
            .onClick(() => {
              this.aspectMode = (this.aspectMode + 1) % 3;
              nativeMonitor.setAspectMode(this.aspectMode);
            })
          Button(this.pseudoHdrEnabled ? 'HDR 开' : 'HDR 关')
            .height(30)
            .fontSize(12)
            .backgroundColor(this.pseudoHdrEnabled ? '#D97706' : '#374151')
            .onClick(() => {
              this.pseudoHdrEnabled = !this.pseudoHdrEnabled;
              this.applyHdr();
            })
          Button(this.muted ? '静音' : '有声')
            .height(30)
            .fontSize(12)
            .backgroundColor(this.muted ? '#DC2626' : '#374151')
            .onClick(() => {
              this.muted = !this.muted;
              nativeMonitor.setMuted(this.muted);
            })
        }
        .padding({ left: 12, right: 12, top: 8, bottom: 8 })
        .backgroundColor('#B3000000')
        .borderRadius(16)
        .margin({ bottom: 16 })
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#000000')
  }

  @Builder
  HoverArcadeConsole() {
    Column({ space: 12 }) {
      Row() {
        Text('桌面悬停控制台 / Hover Console')
          .fontColor('#F9FAFB')
          .fontSize(16)
          .fontWeight(FontWeight.Medium)
        Blank()
        Text(`${this.resolutionText} | ${this.fpsText} FPS | 延迟 ${this.latencyMsText} | 丢帧 ${this.droppedText}`)
          .fontColor('#9CA3AF')
          .fontSize(12)
      }
      .width('100%')

      // Aspect ratio selector / 画面比例切换
      Row({ space: 10 }) {
        Text('画面比例')
          .fontColor('#D1D5DB')
          .fontSize(14)
          .width(72)
        ForEach([0, 1, 2], (mode: number) => {
          Button(mode === 0 ? '16:9 原比例' : (mode === 1 ? '4:3 复古' : '铺满 OLED'))
            .height(34)
            .fontSize(13)
            .backgroundColor(this.aspectMode === mode ? '#2563EB' : '#1F2937')
            .onClick(() => {
              this.aspectMode = mode;
              nativeMonitor.setAspectMode(mode);
            })
        })
      }
      .width('100%')

      // Pseudo-HDR slider / 伪 HDR 增强
      Row({ space: 10 }) {
        Toggle({ type: ToggleType.Switch, isOn: this.pseudoHdrEnabled })
          .onChange((isOn: boolean) => {
            this.pseudoHdrEnabled = isOn;
            this.applyHdr();
          })
        Text('伪 HDR')
          .fontColor('#D1D5DB')
          .fontSize(14)
          .width(64)
        Slider({ value: this.pseudoHdrStrength * 100, min: 0, max: 100, step: 5 })
          .layoutWeight(1)
          .enabled(this.pseudoHdrEnabled)
          .onChange((val: number) => {
            this.pseudoHdrStrength = val / 100.0;
            this.applyHdr();
          })
      }
      .width('100%')

      // CRT Scanline slider / 复古 CRT 扫描线
      Row({ space: 10 }) {
        Toggle({ type: ToggleType.Switch, isOn: this.crtEnabled })
          .onChange((isOn: boolean) => {
            this.crtEnabled = isOn;
            this.applyCrt();
          })
        Text('CRT 滤镜')
          .fontColor('#D1D5DB')
          .fontSize(14)
          .width(64)
        Slider({ value: this.crtIntensity * 100, min: 0, max: 100, step: 5 })
          .layoutWeight(1)
          .enabled(this.crtEnabled)
          .onChange((val: number) => {
            this.crtIntensity = val / 100.0;
            this.applyCrt();
          })
      }
      .width('100%')

      // Audio volume & USB reconnect / 音量控制与 USB 重连
      Row({ space: 10 }) {
        Button(this.muted ? '已静音' : '音频直通')
          .height(34)
          .fontSize(13)
          .backgroundColor(this.muted ? '#DC2626' : '#059669')
          .onClick(() => {
            this.muted = !this.muted;
            nativeMonitor.setMuted(this.muted);
          })
        Slider({ value: this.volume * 100, min: 0, max: 100, step: 5 })
          .layoutWeight(1)
          .enabled(!this.muted)
          .onChange((val: number) => {
            this.volume = val / 100.0;
            nativeMonitor.setVolume(this.volume);
          })
        Button(this.connected ? '断开' : '重连 USB')
          .height(34)
          .fontSize(13)
          .backgroundColor('#374151')
          .onClick(() => {
            if (this.connected) {
              this.usbHelper.disconnect();
            } else {
              void this.usbHelper.connectFirstUvcDevice();
            }
          })
      }
      .width('100%')
    }
    .width('100%')
    .height('100%')
    .padding(16)
    .backgroundColor('#0F172A')
  }

  build() {
    Column() {
      if (this.isHalfFolded) {
        // 90°~120° Hover Split-Screen: top half unobstructed OLED, bottom half controls.
        // 90°~120° 悬停分屏：上半屏纯净无遮挡显示画面，下半屏控制台。
        Column() {
          this.VideoViewport()
        }
        .width('100%')
        .height('50%')

        Column() {
          this.HoverArcadeConsole()
        }
        .width('100%')
        .height('50%')
      } else {
        this.VideoViewport()
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#000000')
  }
}
