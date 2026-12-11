// Camera Kit POC: bring up a USB UVC capture card through the system camera
// framework. This path works with a normally-signed app (no USB DDK/system
// privilege) and is used to validate the end-to-end UI on production devices
// where raw usbfs/DDK access is blocked.
// Camera Kit POC：通过系统相机框架点亮 USB UVC 采集卡。该通路普通签名即可用
// （无需 USB DDK/系统权限），用于在原生 usbfs/DDK 被限制的量产设备上验证 UI。

import { camera } from '@kit.CameraKit';
import { image } from '@kit.ImageKit';
import { common } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';

const DOMAIN = 0xFF00;
const TAG = 'CameraKitPoc';

export interface UsbCameraInfo {
  cameraId: string;
  connectionType: number;
  hostDeviceName: string;
  isUsb: boolean;
}

export class CameraKitPreview {
  private cameraManager: camera.CameraManager | null = null;
  private cameraInput: camera.CameraInput | null = null;
  private previewOutput: camera.PreviewOutput | null = null;
  private session: camera.Session | null = null;

  public async listCameras(context: common.Context): Promise<UsbCameraInfo[]> {
    const result: UsbCameraInfo[] = [];
    try {
      this.cameraManager = camera.getCameraManager(context);
      const devices: camera.CameraDevice[] = this.cameraManager.getSupportedCameras();
      hilog.info(DOMAIN, TAG, 'supported cameras: %{public}d', devices.length);
      for (const dev of devices) {
        const isUsb = dev.connectionType === camera.ConnectionType.CAMERA_CONNECTION_USB_PLUGIN;
        hilog.info(DOMAIN, TAG,
                   'camera id=%{public}s pos=%{public}d type=%{public}d conn=%{public}d host=%{public}s',
                   dev.cameraId, dev.cameraPosition, dev.cameraType, dev.connectionType,
                   dev.hostDeviceName ?? '');
        result.push({
          cameraId: dev.cameraId,
          connectionType: dev.connectionType,
          hostDeviceName: dev.hostDeviceName ?? '',
          isUsb: isUsb,
        });
      }
    } catch (e) {
      hilog.error(DOMAIN, TAG, 'listCameras failed: %{public}s', JSON.stringify(e));
    }
    return result;
  }

  public async startPreview(context: common.Context, surfaceId: string,
                            cameraId: string): Promise<boolean> {
    this.stopPreview();
    try {
      if (this.cameraManager === null) {
        this.cameraManager = camera.getCameraManager(context);
      }
      const devices = this.cameraManager.getSupportedCameras();
      const dev = devices.find((d) => d.cameraId === cameraId);
      if (dev === undefined) {
        hilog.error(DOMAIN, TAG, 'camera %{public}s not found', cameraId);
        return false;
      }

      const profile = this.chooseProfile(dev);
      if (profile === null) {
        hilog.error(DOMAIN, TAG, 'no preview profile for %{public}s', cameraId);
        return false;
      }
      hilog.info(DOMAIN, TAG, 'preview profile %{public}dx%{public}d fmt=%{public}d',
                 profile.size.width, profile.size.height, profile.format);

      this.cameraInput = this.cameraManager.createCameraInput(dev);
      await this.cameraInput.open();
      this.previewOutput = this.cameraManager.createPreviewOutput(profile, surfaceId);

      const session: camera.Session = this.cameraManager.createSession(camera.SceneMode.NORMAL_VIDEO);
      this.session = session;
      session.beginConfig();
      session.addInput(this.cameraInput);
      session.addOutput(this.previewOutput);
      await session.commitConfig();
      await session.start();
      hilog.info(DOMAIN, TAG, 'preview started on surface %{public}s', surfaceId);
      return true;
    } catch (e) {
      hilog.error(DOMAIN, TAG, 'startPreview failed: %{public}s', JSON.stringify(e));
      this.stopPreview();
      return false;
    }
  }

  public stopPreview(): void {
    if (this.session !== null) {
      try {
        this.session.stop();
      } catch (_e) {}
      try {
        this.session.release();
      } catch (_e) {}
      this.session = null;
    }
    if (this.previewOutput !== null) {
      try {
        this.previewOutput.release();
      } catch (_e) {}
      this.previewOutput = null;
    }
    if (this.cameraInput !== null) {
      try {
        void this.cameraInput.close();
      } catch (_e) {}
      this.cameraInput = null;
    }
  }

  private chooseProfile(dev: camera.CameraDevice): camera.Profile | null {
    if (this.cameraManager === null) {
      return null;
    }
    const caps = this.cameraManager.getSupportedOutputCapability(dev, camera.SceneMode.NORMAL_VIDEO);
    if (caps.previewProfiles.length === 0) {
      return null;
    }
    // Prefer 1080p, then the largest available, to match the capture card.
    // 优先 1080p，其次最大分辨率，与采集卡输入保持一致。
    let best = caps.previewProfiles[0];
    for (const p of caps.previewProfiles) {
      if (p.size.width === 1920 && p.size.height === 1080) {
        return p;
      }
      if (p.size.width * p.size.height > best.size.width * best.size.height) {
        best = p;
      }
    }
    return best;
  }
}
