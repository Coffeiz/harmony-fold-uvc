export interface PipelineStats {
  framesCaptured: number;
  framesDropped: number;
  framesRendered: number;
  width: number;
  height: number;
  lastLatencyUs: number;
  isYuy2: boolean;
}

export const startSession: (usbFd: number, busNum: number, devNum: number, rawConfigDescriptor: ArrayBuffer, pushMode: boolean) => boolean;
export const stopSession: () => void;
export interface PreparedSession {
  ok: boolean;
  interfaceNumber: number;
  probeData: ArrayBuffer;
}
export const startTestPattern: (width: number, height: number) => boolean;
export const stopTestPattern: () => void;
export const prepareSession: (rawConfigDescriptor: ArrayBuffer) => PreparedSession;
export const pushVideoBytes: (payload: ArrayBuffer) => boolean;
export const pushStreamReset: () => void;
export const setAspectMode: (mode: number) => void;
export const setPseudoHdr: (strength: number) => void;
export const setCrtScanline: (intensity: number) => void;
export const setMuted: (muted: boolean) => void;
export const setVolume: (volume: number) => void;
export const getStats: () => PipelineStats;
export interface CodecCapabilityInfo {
  mjpegSupported: boolean;
  mjpegHardware: boolean;
  mjpegName: string;
  mjpeg1080p60: boolean;
  mjpegMinWidth: number;
  mjpegMaxWidth: number;
  mjpegMinHeight: number;
  mjpegMaxHeight: number;
  mjpegNativeBufferFormats: string;
  h264Supported: boolean;
  h264Hardware: boolean;
  h264Name: string;
  h264HighProfile: boolean;
  h2641080p60: boolean;
  videoDecoderCount: number;
  videoDecoderList: string;
}
export const probeCodecCapability: () => CodecCapabilityInfo;
