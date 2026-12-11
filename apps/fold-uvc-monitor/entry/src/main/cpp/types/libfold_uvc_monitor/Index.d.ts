export interface PipelineStats {
  framesCaptured: number;
  framesDropped: number;
  framesRendered: number;
  width: number;
  height: number;
  lastLatencyUs: number;
  isYuy2: boolean;
}

export const startSession: (usbFd: number, rawConfigDescriptor: ArrayBuffer) => boolean;
export const stopSession: () => void;
export const setAspectMode: (mode: number) => void;
export const setPseudoHdr: (strength: number) => void;
export const setCrtScanline: (intensity: number) => void;
export const setMuted: (muted: boolean) => void;
export const setVolume: (volume: number) => void;
export const getStats: () => PipelineStats;
