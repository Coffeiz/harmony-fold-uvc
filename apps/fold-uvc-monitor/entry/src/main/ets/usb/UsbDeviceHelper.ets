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
  private bulkSessionId: number = 0;
  private lastAutoReconnectMs: number = 0;
  private connectInFlight: boolean = false;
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
          // A re-plug leaves the old pipe dead but still referenced; force a
          // clean teardown so Probe/Commit and the bulk pump restart.
          // 重新插拔后旧管道已失效但仍被引用；先强制清理，再重新 Probe/Commit
          // 并启动收流泵。
          this.disconnect();
          void this.connectFirstUvcDevice();
        } else if (data.event === commonEventManager.Support.COMMON_EVENT_USB_DEVICE_DETACHED) {
          hilog.info(DOMAIN, TAG, 'USB device detached, stopping session...');
          // Always tear down on detach: a half-dead pipe would otherwise make
          // every subsequent bulk transfer time out.
          // 拔出时总是清理会话：残留的半死管道会让后续批量传输全部超时。
          this.disconnect();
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
    // Serialize connection attempts: the attach event and the initial scan can
    // fire concurrently, and two pumps on one bulk endpoint make every
    // submit fail with EBUSY.
    // 串行化连接流程：插入事件与首次扫描可能并发触发，而同一批量端点上的两个
    // 泵会使每次提交都返回 EBUSY。
    if (this.connectInFlight) {
      hilog.info(DOMAIN, TAG, 'connect already in flight, skipping duplicate attempt');
      return false;
    }
    this.connectInFlight = true;
    try {
      return await this.connectInner();
    } finally {
      this.connectInFlight = false;
    }
  }

  private async connectInner(): Promise<boolean> {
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
      // Always request the temporary device access right: hasRight() can be
      // true while the current pipe has no session right yet (error 88080488
      // on claim/transfer otherwise).
      // 始终显式申请设备临时访问权限：hasRight() 为真并不代表当前管道已获得
      // 会话授权（否则 claim/传输会报 88080488）。
      const granted = await usbManager.requestRight(dev.name);
      hilog.info(DOMAIN, TAG, 'requestRight = %{public}s', String(granted));
      if (!granted) {
        this.emitStatus(false, dev.name, dev.vendorId, dev.productId,
          '未获得 USB 访问授权 / USB permission denied');
        return false;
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
      for (let ci = 0; ci < dev.configs.length; ci++) {
        const cfg = dev.configs[ci];
        hilog.info(DOMAIN, TAG, 'config[%{public}d] id=%{public}d ifaces=%{public}d',
                   ci, cfg.id, cfg.interfaces ? cfg.interfaces.length : -1);
        if (!cfg.interfaces) {
          continue;
        }
        for (const iface of cfg.interfaces) {
          hilog.info(DOMAIN, TAG, '  iface id=%{public}d cls=%{public}d sub=%{public}d eps=%{public}d',
                     iface.id, iface.clazz, iface.subClass ?? -1,
                     iface.endpoints ? iface.endpoints.length : -1);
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
      // UVC Probe/Commit must run through usbManager (the raw usbfs fd cannot
      // issue class control requests while usbManager owns the interface).
      // UVC Probe/Commit 必须经 usbManager 下发（usbManager 持有接口时原始
      // usbfs fd 无法发起类控制请求）。
      const prepared = nativeMonitor.prepareSession(descCopy.buffer);
      if (prepared.ok) {
        // Raw class-interface requests (bmRequestType 0x21/0xA1) via the
        // modern usbControlTransfer API.
        // 通过新一代 usbControlTransfer 发送原始类接口请求（0x21/0xA1）。
        const setProbeParams: usbManager.USBDeviceRequestParams = {
          bmRequestType: 0x21,
          bRequest: 0x01, // SET_CUR
          wValue: 0x0100, // VS_PROBE_CONTROL
          wIndex: prepared.interfaceNumber,
          wLength: 26,
          data: new Uint8Array(prepared.probeData),
        };
        const setProbe = await usbManager.usbControlTransfer(pipe, setProbeParams, 1000);
        const negotiated = new Uint8Array(26);
        const getProbeParams: usbManager.USBDeviceRequestParams = {
          bmRequestType: 0xA1,
          bRequest: 0x81, // GET_CUR
          wValue: 0x0100,
          wIndex: prepared.interfaceNumber,
          wLength: 26,
          data: negotiated,
        };
        const getProbe = await usbManager.usbControlTransfer(pipe, getProbeParams, 1000);
        const commitParams: usbManager.USBDeviceRequestParams = {
          bmRequestType: 0x21,
          bRequest: 0x01, // SET_CUR
          wValue: 0x0200, // VS_COMMIT_CONTROL
          wIndex: prepared.interfaceNumber,
          wLength: 26,
          data: getProbe >= 26 ? negotiated : new Uint8Array(prepared.probeData),
        };
        const setCommit = await usbManager.usbControlTransfer(pipe, commitParams, 1000);
        const le32 = (b: Uint8Array, o: number): number => {
          return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
        };
        hilog.info(DOMAIN, TAG,
                   'uvc probe/commit: set=%{public}d get=%{public}d commit=%{public}d ' +
                   'fmt=%{public}d frame=%{public}d interval=%{public}d maxFrame=%{public}d payload=%{public}d',
                   setProbe, getProbe, setCommit, negotiated[2], negotiated[3],
                   le32(negotiated, 4), le32(negotiated, 18), le32(negotiated, 22));
      } else {
        hilog.warn(DOMAIN, TAG, 'prepareSession failed, skipping probe/commit');
      }

      // Re-apply the streaming alternate setting. After an abnormal session end
      // the card keeps its bulk FIFO idle until SET_INTERFACE is issued again,
      // which otherwise makes every subsequent bulk request time out.
      // 重新下发流接口的备用设置。异常结束会话后，采集卡的批量 FIFO 会保持空闲，
      // 直到再次 SET_INTERFACE；否则后续所有批量请求都会超时。
      let vsIface: usbManager.USBInterface | null = null;
      for (const iface of this.claimedInterfaces) {
        if (iface.clazz === USB_CLASS_VIDEO && iface.subClass === 2) {
          vsIface = iface;
          break;
        }
      }
      if (vsIface !== null) {
        try {
          vsIface.alternateSetting = 0;
          const setAltRet = usbManager.setInterface(pipe, vsIface);
          hilog.info(DOMAIN, TAG, 'setInterface VS alt=0 ret=%{public}d', setAltRet);
        } catch (setAltErr) {
          hilog.warn(DOMAIN, TAG, 'setInterface failed: %{public}s', JSON.stringify(setAltErr));
        }
      }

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
    const session = ++this.bulkSessionId;
    // Keep a few requests in flight to absorb ArkTS main-thread scheduling
    // jitter. Completions may arrive out of order, so bytes are reassembled by
    // submission sequence before being handed to the native slicer; otherwise
    // the MJPEG byte stream would be scrambled.
    // 保持多路在途请求以吸收 ArkTS 主线程调度抖动；完成回调可能乱序，因此按
    // 提交序号重排后再交给原生切帧器，避免 MJPEG 字节流被打乱。
    const maxInFlight = 4;
    let inFlight = 0;
    let attempts = 0;
    let nextSeq = 0;
    let consecutiveFails = 0;
    let deliverSeq = 0;
    const pending: Map<number, ArrayBuffer> = new Map<number, ArrayBuffer>();
    const flushPending = (): void => {
      while (pending.has(deliverSeq)) {
        const buf: ArrayBuffer | undefined = pending.get(deliverSeq);
        pending.delete(deliverSeq);
        deliverSeq++;
        if (buf !== undefined && buf.byteLength > 0) {
          nativeMonitor.pushVideoBytes(buf);
        }
      }
    };
    const resyncStream = (): void => {
      pending.clear();
      deliverSeq = nextSeq;
      nativeMonitor.pushStreamReset();
    };
    const pump = (): void => {
      if (!this.bulkPumping || this.bulkSessionId !== session || this.activePipe !== pipe) {
        hilog.info(DOMAIN, TAG,
                   'bulk pump stopped session=%{public}d attempts=%{public}d total=%{public}d',
                   session, attempts, this.lastBulkBytes);
        return;
      }
      while (inFlight < maxInFlight) {
        inFlight++;
        const seq = nextSeq++;
        const chunk = new Uint8Array(16384);
        const params: usbManager.UsbDataTransferParams = {
          devPipe: pipe,
          flags: usbManager.UsbTransferFlags.USB_TRANSFER_SHORT_NOT_OK,
          endpoint: bulkEp.address,
          type: usbManager.UsbEndpointTransferType.TRANSFER_TYPE_BULK,
          timeout: 500,
          length: chunk.length,
          userData: new Uint8Array(0),
          buffer: chunk,
          isoPacketCount: 0,
          callback: (err: Error, data: usbManager.SubmitTransferCallback) => {
            inFlight--;
            if (err) {
              if (attempts < 5) {
                hilog.warn(DOMAIN, TAG, 'usbSubmitTransfer error: %{public}s', err.message);
              }
              attempts++;
              // A failed transfer leaves a byte-stream gap; drop the partial
              // frame so slicing resyncs at the next SOI.
              // 传输失败会留下字节缺口；丢弃半帧，让切帧在下一个 SOI 重新同步。
              consecutiveFails++;
              resyncStream();
              if (consecutiveFails >= 12) {
                const nowMs = Date.now();
                if (nowMs - this.lastAutoReconnectMs > 10000) {
                  this.lastAutoReconnectMs = nowMs;
                  hilog.warn(DOMAIN, TAG, 'auto reconnect after repeated transfer failures');
                  this.disconnect();
                  setTimeout(() => { void this.connectFirstUvcDevice(); }, 800);
                  return;
                }
                consecutiveFails = 0;
              }
              setTimeout(pump, 5);
              return;
            }
            if (data.status !== 0) {
              if (attempts < 5) {
                hilog.warn(DOMAIN, TAG, 'xfer non-zero status=%{public}d', data.status);
              }
              attempts++;
              consecutiveFails++;
              resyncStream();
              if (consecutiveFails >= 12) {
                const nowMs = Date.now();
                if (nowMs - this.lastAutoReconnectMs > 10000) {
                  this.lastAutoReconnectMs = nowMs;
                  hilog.warn(DOMAIN, TAG, 'auto reconnect after repeated transfer failures');
                  this.disconnect();
                  setTimeout(() => { void this.connectFirstUvcDevice(); }, 800);
                  return;
                }
                consecutiveFails = 0;
              }
              setTimeout(pump, 5);
              return;
            }
            if (attempts < 3) {
              let hex = '';
              const n = Math.min(32, data.actualLength);
              for (let i = 0; i < n; i++) {
                hex += chunk[i].toString(16).padStart(2, '0') + ' ';
              }
              hilog.info(DOMAIN, TAG, 'xfer status=%{public}d len=%{public}d head=%{public}s',
                         data.status, data.actualLength, hex);
            }
            if (data.actualLength > 0) {
              this.lastBulkBytes += data.actualLength;
              pending.set(seq, chunk.buffer.slice(0, data.actualLength));
            } else {
              pending.set(seq, new ArrayBuffer(0));
            }
            attempts++;
            consecutiveFails = 0;
            flushPending();
            pump();
          },
        };
        try {
          usbManager.usbSubmitTransfer(params);
        } catch (e) {
          inFlight--;
          hilog.warn(DOMAIN, TAG, 'usbSubmitTransfer throw: %{public}s', JSON.stringify(e));
          this.bulkPumping = false;
          return;
        }
      }
    };
    pump();
  }

  private findVideoBulkInEndpoint(dev: usbManager.USBDevice): usbManager.USBEndpoint | null {
    if (!dev.configs || dev.configs.length === 0) {
      return null;
    }
    for (const cfg of dev.configs) {
      if (!cfg.interfaces) {
        continue;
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
    }
    return null;
  }

  public disconnect(): void {
    // Always stop native threads before closing the USB pipe fd!
    // 必须先停止 Native 线程并释放接口，再关闭 USB pipe！
    this.bulkPumping = false;
    this.bulkSessionId++;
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
