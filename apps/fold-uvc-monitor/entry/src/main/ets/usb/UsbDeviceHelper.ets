import { usbManager } from '@kit.BasicServicesKit';
import { commonEventManager } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import nativeMonitor from 'libfold_uvc_monitor.so';

const DOMAIN = 0xFF00;
const TAG = 'UsbDeviceHelper';
const USB_CLASS_VIDEO = 14; // 0x0E UVC

export interface UsbSessionInfo {
  connected: boolean;
  deviceName: string;
  vendorId: number;
  productId: number;
  message: string;
}

/**
 * Dynamically discovers UVC capture devices (no hardcoded VID/PID), acquires
 * user permission and usbFd, and manages lifecycle with the native pipeline.
 * 动态发现 UVC 采集卡（不硬编码 VID/PID），申请用户授权与 usbFd，并管理与
 * Native 管线的生命周期。
 */
export class UsbDeviceHelper {
  private activePipe: usbManager.USBDevicePipe | null = null;
  private activeDeviceName: string = '';
  private subscriber: commonEventManager.CommonEventSubscriber | null = null;
  private onStatusChange: ((info: UsbSessionInfo) => void) | null = null;

  public startWatching(onStatusChange: (info: UsbSessionInfo) => void): void {
    this.onStatusChange = onStatusChange;
    const subscribeInfo: commonEventManager.CommonEventSubscribeInfo = {
      events: [
        commonEventManager.Support.COMMON_EVENT_USB_DEVICE_ATTACHED,
        commonEventManager.Support.COMMON_EVENT_USB_DEVICE_DETACHED,
      ],
    };

    commonEventManager.createSubscriber(subscribeInfo, (err, sub) => {
      if (err || !sub) {
        hilog.error(DOMAIN, TAG, 'createSubscriber failed: %{public}s', JSON.stringify(err));
        return;
      }
      this.subscriber = sub;
      commonEventManager.subscribe(sub, (subErr, data) => {
        if (subErr || !data) {
          return;
        }
        if (data.event === commonEventManager.Support.COMMON_EVENT_USB_DEVICE_ATTACHED) {
          hilog.info(DOMAIN, TAG, 'USB device attached, probing...');
          void this.connectFirstUvcDevice();
        } else if (data.event === commonEventManager.Support.COMMON_EVENT_USB_DEVICE_DETACHED) {
          hilog.info(DOMAIN, TAG, 'USB device detached, stopping session...');
          // Re-verify whether our active device is still present.
          // 检查当前在用设备是否已拔出。
          const stillPresent = this.findUvcDevices().some(
            (d) => d.name === this.activeDeviceName
          );
          if (!stillPresent) {
            this.disconnect();
          }
        }
      });
    });
  }

  public stopWatching(): void {
    if (this.subscriber) {
      commonEventManager.unsubscribe(this.subscriber, () => {});
      this.subscriber = null;
    }
    this.disconnect();
    this.onStatusChange = null;
  }

  public async connectFirstUvcDevice(): Promise<boolean> {
    const uvcDevices = this.findUvcDevices();
    if (uvcDevices.length === 0) {
      this.emitStatus(false, '', 0, 0, '未检测到 USB UVC 采集卡 / No UVC device detected');
      return false;
    }

    const dev = uvcDevices[0];
    if (this.activePipe !== null && this.activeDeviceName === dev.name) {
      return true;
    }

    // Stop any previous session cleanly before opening the new pipe.
    // 打开新设备前先幂等停止旧会话。
    this.disconnect();

    try {
      if (!usbManager.hasRight(dev.name)) {
        const granted = await usbManager.requestRight(dev.name);
        if (!granted) {
          this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
            '未获得 USB 访问授权 / USB permission denied');
          return false;
        }
      }

      const pipe = usbManager.connectDevice(dev);
      if (!pipe) {
        this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
          '打开 USB 设备管道失败 / connectDevice failed');
        return false;
      }

      const rawDesc = usbManager.getRawDescriptor(pipe);
      const usbFd = usbManager.getFileDescriptor(pipe);
      if (!rawDesc || rawDesc.byteLength < 9 || usbFd < 0) {
        usbManager.closePipe(pipe);
        this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
          '获取描述符或 usbFd 失败 / Invalid descriptor or fd');
        return false;
      }

      // Copy into a tightly-sized ArrayBuffer for NAPI transfer.
      // 拷贝到精确长度的 ArrayBuffer 传给 NAPI 层。
      const descCopy = rawDesc.slice(0);
      const started = nativeMonitor.startSession(usbFd, descCopy.buffer);
      if (!started) {
        usbManager.closePipe(pipe);
        this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
          'UVC 管线启动失败 / Native startSession failed');
        return false;
      }

      this.activePipe = pipe;
      this.activeDeviceName = dev.name;
      this.emitStatus(true, dev.name, dev.vendorId, dev.productId,
        `已连接 ${dev.productName || 'UVC Capture'} (VID=${dev.vendorId.toString(16)})`);
      return true;
    } catch (e) {
      hilog.error(DOMAIN, TAG, 'connectFirstUvcDevice exception: %{public}s', JSON.stringify(e));
      this.disconnect();
      this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
        '连接异常 / USB connect exception');
      return false;
    }
  }

  public disconnect(): void {
    // Always stop native threads before closing the USB pipe fd!
    // 必须先停止 Native 线程并释放接口，再关闭 USB pipe！
    nativeMonitor.stopSession();
    if (this.activePipe !== null) {
      try {
        usbManager.closePipe(this.activePipe);
      } catch (e) {
        hilog.warn(DOMAIN, TAG, 'closePipe error: %{public}s', JSON.stringify(e));
      }
      this.activePipe = null;
      this.activeDeviceName = '';
    }
    this.emitStatus(false, '', 0, 0, '已断开 / Disconnected');
  }

  private findUvcDevices(): Array<usbManager.USBDevice> {
    const all = usbManager.getDevices();
    return all.filter((dev) => {
      if (!dev.configs) {
        return false;
      }
      for (const cfg of dev.configs) {
        if (!cfg.interfaces) {
          continue;
        }
        for (const iface of cfg.interfaces) {
          if (iface.clazz === USB_CLASS_VIDEO) {
            return true;
          }
        }
      }
      return false;
    });
  }

  private emitStatus(connected: boolean, deviceName: string,
                     vendorId: number, productId: number, message: string): void {
    if (this.onStatusChange) {
      this.onStatusChange({
        connected,
        deviceName,
        vendorId,
        productId,
        message,
      });
    }
  }
}
