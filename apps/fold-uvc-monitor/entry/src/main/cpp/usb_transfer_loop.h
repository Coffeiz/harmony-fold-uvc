// Asynchronous USB UVC/UAC transfer loop operating on HarmonyOS usbFd.
// 基于鸿蒙 usbFd 的异步 USB UVC/UAC 传输循环。

#ifndef FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_
#define FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "audio_passthrough.h"
#include "frame_slot_pool.h"
#include "pipeline_types.h"
#include "uvc/descriptor_types.h"
#include "uvc/frame_assembler.h"
#include "uvc/stream_control.h"
#include "video_renderer.h"

namespace monitor {

class UsbTransferLoop {
 public:
  UsbTransferLoop() = default;
  ~UsbTransferLoop();

  UsbTransferLoop(const UsbTransferLoop&) = delete;
  UsbTransferLoop& operator=(const UsbTransferLoop&) = delete;

  // Parses `raw_config_descriptor`, negotiates UVC Probe/Commit and UAC audio,
  // and starts the async URB loop on `usb_fd`.
  // Note: Caller (ArkTS usbManager) retains ownership of `usb_fd` and closes
  // the pipe after Stop() returns.
  // 解析 `raw_config_descriptor`，协商 UVC Probe/Commit 与 UAC 音频，并在
  // `usb_fd` 上启动异步 URB 循环。注意：调用方保留 `usb_fd` 所有权，需在 Stop()
  // 返回后再 closePipe。
  bool Start(int usb_fd, const std::vector<uint8_t>& raw_config_descriptor,
             FrameSlotPool* pool, VideoRenderer* renderer,
             AudioPassthrough* audio, PipelineControls* controls,
             PipelineStats* stats);

  // Signals stop via eventfd, discards URBs, releases USB interfaces, and
  // joins the capture thread idempotently.
  // 通过 eventfd 唤醒并停止传输、取消 URB、释放 USB 接口并幂等回收线程。
  void Stop();

  bool IsRunning() const { return running_.load(std::memory_order_acquire); }

 private:
  void TransferLoop(int usb_fd, uvc::UsbConfigurationDescription parsed,
                    uvc::VideoSelection video_sel, uvc::AudioSelection audio_sel);

  std::atomic<bool> running_{false};
  int wake_event_fd_ = -1;
  std::thread thread_;

  FrameSlotPool* pool_ = nullptr;
  VideoRenderer* renderer_ = nullptr;
  AudioPassthrough* audio_ = nullptr;
  PipelineControls* controls_ = nullptr;
  PipelineStats* stats_ = nullptr;
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_
