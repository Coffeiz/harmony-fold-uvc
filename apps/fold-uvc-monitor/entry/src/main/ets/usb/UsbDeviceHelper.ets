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
  private claimedInterfaces: Array<usbManager.USBInterface> = [];
  private bulkPumping: boolean = false;
  private lastBulkBytes: number = 0;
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

      // HarmonyOS usbfs proxies endpoint access through usbManager: every
      // interface carrying a streaming endpoint must be claimed here (the raw
      // USBDEVFS_CLAIMINTERFACE ioctl alone is rejected with EPROTO on bulk
      // endpoints). Claim all interfaces of the active configuration.
      // HarmonyOS 的 usbfs 通过 usbManager 代理端点访问：携带流端点的接口必须
      // 在此声明（仅靠 USBDEVFS_CLAIMINTERFACE ioctl 时批量端点会报 EPROTO）。
      // 这里声明当前配置的全部接口。
      this.claimedInterfaces = [];
      const activeConfig = dev.configs[0];
      if (activeConfig && activeConfig.interfaces) {
        for (const iface of activeConfig.interfaces) {
          try {
            const claimRet = usbManager.claimInterface(pipe, iface, true);
            hilog.info(DOMAIN, TAG, 'claimInterface id=%{public}d ret=%{public}d',
                       iface.id, claimRet);
            this.claimedInterfaces.push(iface);
          } catch (claimErr) {
            hilog.warn(DOMAIN, TAG, 'claimInterface id=%{public}d failed: %{public}s',
                       iface.id, JSON.stringify(claimErr));
          }
        }
      }

      // Copy into a tightly-sized ArrayBuffer for NAPI transfer.
      // 拷贝到精确长度的 ArrayBuffer 传给 NAPI 层。
      const descCopy = rawDesc.slice(0);
      const started = nativeMonitor.startSession(usbFd, dev.busNum, dev.devAddress, descCopy.buffer, true);
      if (!started) {
        usbManager.closePipe(pipe);
        this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
          'UVC 管线启动失败 / Native startSession failed');
        return false;
      }

      this.activePipe = pipe;
      this.activeDeviceName = dev.name;
      this.startBulkPump(pipe, dev);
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

  /**
   * Pumps UVC bulk payload bytes through usbManager.bulkTransfer when the raw
   * usbfs URB path is unavailable (HarmonyOS returns EPROTO for bulk URBs on
   * the usbManager fd). Frames still assemble natively.
   * 当原生 usbfs URB 路径不可用（鸿蒙对 usbManager fd 的批量 URB 返回 EPROTO）
   * 时，通过 usbManager.bulkTransfer 泵取 UVC 载荷字节；拼帧仍由 Native 完成。
   */
  private startBulkPump(pipe: usbManager.USBDevicePipe, dev: usbManager.USBDevice): void {
    const bulkEp = this.findVideoBulkInEndpoint(dev);
    if (!bulkEp) {
      hilog.warn(DOMAIN, TAG, 'no bulk IN video endpoint found; pump not started');
      return;
    }
    hilog.info(DOMAIN, TAG, 'bulk pump start endpoint=0x%{public}x mps=%{public}d',
               bulkEp.address, bulkEp.maxPacketSize);
    this.bulkPumping = true;
    const chunk = new Uint8Array(16384);
    const loop = async (): Promise<void> => {
      while (this.bulkPumping && this.activePipe === pipe) {
        try {
          const n = await usbManager.bulkTransfer(pipe, bulkEp, chunk, 200);
          if (n > 0) {
            this.lastBulkBytes += n;
            nativeMonitor.pushVideoBytes(chunk.buffer.slice(0, n));
          }
        } catch (e) {
          hilog.warn(DOMAIN, TAG, 'bulkTransfer error: %{public}s', JSON.stringify(e));
          break;
        }
      }
      hilog.info(DOMAIN, TAG, 'bulk pump stopped total=%{public}d', this.lastBulkBytes);
    };
    void loop();
  }

  private findVideoBulkInEndpoint(dev: usbManager.USBDevice): usbManager.USBEndpoint | null {
    if (!dev.configs || dev.configs.length === 0) {
      return null;
    }
    const cfg = dev.configs[0];
    if (!cfg.interfaces) {
      return null;
    }
    for (const iface of cfg.interfaces) {
      if (iface.clazz !== USB_CLASS_VIDEO) {
        continue;
      }
      if (!iface.endpoints) {
        continue;
      }
      for (const ep of iface.endpoints) {
        // direction IN and bulk transfer type (attributes & 0x03 == 0x02)
        if (ep.direction === usbManager.USBRequestDirection.USB_REQUEST_DIR_FROM_DEVICE &&
            (ep.attributes & 0x3) === 0x2) {
          return ep;
        }
      }
    }
    return null;
  }

  public disconnect(): void {
    // Always stop native threads before closing the USB pipe fd!
    // 必须先停止 Native 线程并释放接口，再关闭 USB pipe！
    this.bulkPumping = false;
    nativeMonitor.stopSession();
    if (this.activePipe !== null) {
      for (const iface of this.claimedInterfaces) {
        try {
          usbManager.releaseInterface(this.activePipe, iface);
        } catch (releaseErr) {
          hilog.warn(DOMAIN, TAG, 'releaseInterface failed: ' + JSON.stringify(releaseErr));
        }
      }
      this.claimedInterfaces = [];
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
