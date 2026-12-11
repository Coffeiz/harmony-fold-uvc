// Asynchronous USB UVC/UAC transfer loop operating on HarmonyOS usbFd.
// 基于鸿蒙 usbFd 的异步 USB UVC/UAC 传输循环。

#ifndef FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_
#define FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_

#include <atomic>
#include <memory>
#include <mutex>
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
  bool Start(int usb_fd, uint64_t ddk_device_id, bool push_mode,
             const std::vector<uint8_t>& raw_config_descriptor,
             FrameSlotPool* pool, VideoRenderer* renderer,
             AudioPassthrough* audio, PipelineControls* controls,
             PipelineStats* stats);

  // Signals stop via eventfd, discards URBs, releases USB interfaces, and
  // joins the capture thread idempotently.
  // 通过 eventfd 唤醒并停止传输、取消 URB、释放 USB 接口并幂等回收线程。
  void Stop();

  bool IsRunning() const { return running_.load(std::memory_order_acquire); }

  // Feeds raw UVC payload bytes (stripped of nothing) from the ArkTS bulk pump
  // into the frame assembler. Used when the usbManager fd rejects bulk URBs
  // (EPROTO) so the app streams via usbManager.bulkTransfer instead.
  // 将 ArkTS 批量泵取的原始 UVC 载荷字节喂给拼帧器。当 usbManager 的 fd 拒绝
  // 批量 URB（EPROTO）时，应用改由 usbManager.bulkTransfer 收流。
  bool PushVideoBytes(const uint8_t* data, size_t size);

  // Drops partial frame state after a bulk transfer error so the byte stream
  // resynchronises at the next SOI instead of merging two JPEGs.
  // 批量传输出错后丢弃半帧状态，让字节流在下一个 SOI 重新同步，避免拼接两帧。
  void ResetPushStream();

 private:
  void TransferLoop(int usb_fd, uvc::UsbConfigurationDescription parsed,
                    uvc::VideoSelection video_sel, uvc::AudioSelection audio_sel);
  void AppendMjpegSliced(const uint8_t* data, size_t size, void* ctx);
  void DdkVideoWorker(uint64_t interface_handle, uint8_t endpoint,
                      uvc::FrameAssembler* assembler, void* emit_ctx);

  std::atomic<bool> running_{false};
  int wake_event_fd_ = -1;
  uint64_t ddk_device_id_ = 0;
  bool push_mode_ = false;
  std::atomic<bool> ddk_stop_{false};
  std::mutex feed_mutex_;
  std::unique_ptr<uvc::FrameAssembler> push_assembler_;
  uvc::VideoSelection push_video_sel_;
  std::vector<uint8_t> push_raw_frame_;
  size_t push_raw_off_ = 0;
  bool push_format_decided_ = false;
  std::vector<uint8_t> push_probe_buf_;
  std::vector<uint8_t> push_mjpeg_acc_;
  bool push_raw_yuy2_ = false;    // Push stream is identity-sliced raw YUY2. / push 流按定长切分的裸 YUY2。
  std::thread thread_;

  FrameSlotPool* pool_ = nullptr;
  VideoRenderer* renderer_ = nullptr;
  AudioPassthrough* audio_ = nullptr;
  PipelineControls* controls_ = nullptr;
  PipelineStats* stats_ = nullptr;
};

}  // namespace monitor

#endif  // FOLD_UVC_MONITOR_USB_TRANSFER_LOOP_H_
