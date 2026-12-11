// Asynchronous USB UVC/UAC transfer loop implementation (Linux usbfs over usbFd).
// 异步 USB UVC/UAC 传输循环实现（基于 usbFd 的 usbfs ioctl）。

#include "usb_transfer_loop.h"

#include <cerrno>
#include <chrono>
#include <cstring>

#include <hilog/log.h>
#include <usb/usb_ddk_api.h>
#include <usb/usb_ddk_types.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include "uvc/descriptor_parser.h"

#include "video_mode_policy.h"

namespace monitor {
namespace {

constexpr unsigned int kLogDomain = 0xFF00;
constexpr const char* kLogTag = "FoldUvcUsb";
constexpr int kVideoUrbCount = 8;
constexpr int kVideoIsoPacketsPerUrb = 32;
constexpr size_t kBulkUrbBytes = 16384;
constexpr int kAudioUrbCount = 4;
constexpr int kDdkVideoThreads = 3;
constexpr size_t kDdkChunkBytes = 16384;
constexpr int kAudioIsoPacketsPerUrb = 8;

int64_t NowSteadyNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

int UsbControlTransfer(int fd, uint8_t req_type, uint8_t req,
                       uint16_t value, uint16_t index,
                       uint8_t* data, uint16_t length, uint32_t timeout_ms) {
  usbdevfs_ctrltransfer ctrl{};
  ctrl.bRequestType = req_type;
  ctrl.bRequest = req;
  ctrl.wValue = value;
  ctrl.wIndex = index;
  ctrl.wLength = length;
  ctrl.timeout = timeout_ms;
  ctrl.data = data;
  return ioctl(fd, USBDEVFS_CONTROL, &ctrl);
}

bool ClaimInterface(int fd, uint8_t interface_number) {
  int iface = static_cast<int>(interface_number);
  if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &iface) == 0) {
    return true;
  }
  // Try detaching kernel driver (e.g. uvcvideo / snd-usb-audio) if busy.
  // 若接口被内核驱动占用，尝试解绑后重新占领。
  usbdevfs_ioctl cmd{};
  cmd.ifno = iface;
  cmd.ioctl_code = USBDEVFS_DISCONNECT;
  cmd.data = nullptr;
  ioctl(fd, USBDEVFS_IOCTL, &cmd);
  return ioctl(fd, USBDEVFS_CLAIMINTERFACE, &iface) == 0;
}

void ReleaseInterface(int fd, uint8_t interface_number) {
  int iface = static_cast<int>(interface_number);
  ioctl(fd, USBDEVFS_RELEASEINTERFACE, &iface);
}

bool SetAltSetting(int fd, uint8_t interface_number, uint8_t alt_setting) {
  usbdevfs_setinterface setif{};
  setif.interface = static_cast<unsigned int>(interface_number);
  setif.altsetting = static_cast<unsigned int>(alt_setting);
  return ioctl(fd, USBDEVFS_SETINTERFACE, &setif) == 0;
}

struct UrbSlot {
  enum class Kind { kVideo, kAudio };
  Kind kind = Kind::kVideo;
  std::vector<uint8_t> buffer;
  // Raw byte array sized for sizeof(usbdevfs_urb) + N * sizeof(usbdevfs_iso_packet_desc).
  // 原始字节数组，容纳 usbdevfs_urb 头及其变长 iso_frame_desc 尾部数组。
  std::vector<uint8_t> urbStorage;
  bool inFlight = false;

  usbdevfs_urb* Urb() {
    return reinterpret_cast<usbdevfs_urb*>(urbStorage.data());
  }
};

struct FrameEmitContext {
  FrameSlotPool* pool = nullptr;
  VideoRenderer* renderer = nullptr;
  PipelineStats* stats = nullptr;
  uvc::VideoSelection videoSel;
};

void OnCompleteVideoFrame(void* raw_ctx, const uint8_t* frame, size_t size,
                          uint32_t /*pts_100ns*/, bool /*has_pts*/) {
  auto* ctx = static_cast<FrameEmitContext*>(raw_ctx);
  if (ctx == nullptr || ctx->pool == nullptr) {
    return;
  }
  const bool ok = ctx->pool->PublishCopy(frame, size, ctx->videoSel.width,
                                         ctx->videoSel.height, ctx->videoSel.formatKind,
                                         NowSteadyNs());
  if (ok) {
    if (ctx->stats != nullptr) {
      ctx->stats->framesCaptured.fetch_add(1, std::memory_order_relaxed);
    }
    if (ctx->renderer != nullptr) {
      ctx->renderer->NotifyNewFrame();
    }
  }
}

}  // namespace

UsbTransferLoop::~UsbTransferLoop() {
  Stop();
}

bool UsbTransferLoop::Start(int usb_fd, uint64_t ddk_device_id, bool push_mode,
                            const std::vector<uint8_t>& raw_config_descriptor,
                            FrameSlotPool* pool, VideoRenderer* renderer,
                            AudioPassthrough* audio, PipelineControls* controls,
                            PipelineStats* stats) {
  Stop();
  ddk_device_id_ = ddk_device_id;
  push_mode_ = push_mode;
  if (usb_fd < 0 || raw_config_descriptor.empty() || pool == nullptr) {
    return false;
  }

  uvc::UsbConfigurationDescription parsed;

  // Some usbManager implementations return a raw descriptor blob that starts
  // with the 18-byte device descriptor followed by the configuration
  // descriptor. Resync to the configuration header when that happens.
  // 部分 usbManager 实现返回的原始描述符以 18 字节设备描述符开头、后接配置
  // 描述符；出现该情况时重同步到配置描述符头。
  const uint8_t* desc_data = raw_config_descriptor.data();
  size_t desc_length = raw_config_descriptor.size();
  if (desc_length >= 20 && desc_data[0] == 18 && desc_data[1] == 0x01 &&
      desc_data[18] == 9 && desc_data[19] == 0x02) {
    desc_data += 18;
    desc_length -= 18;
  }

  // Bounded hex head dump for on-device debugging (first 64 bytes).
  // 有界的十六进制头部转储，便于真机调试（前 64 字节）。
  for (size_t chunk_start = 0; chunk_start < desc_length && chunk_start < 128; chunk_start += 64) {
    char hex[3 * 64 + 1] = {0};
    const size_t dump_len = (desc_length - chunk_start) < 64 ? (desc_length - chunk_start) : 64;
    static const char* kHexDigits = "0123456789abcdef";
    for (size_t i = 0; i < dump_len; ++i) {
      hex[i * 3] = kHexDigits[(desc_data[chunk_start + i] >> 4) & 0x0F];
      hex[i * 3 + 1] = kHexDigits[desc_data[chunk_start + i] & 0x0F];
      hex[i * 3 + 2] = (i + 1 == dump_len) ? '\0' : ' ';
    }
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "desc[%{public}d..] %{public}s", static_cast<int>(chunk_start), hex);
  }

  const uvc::ParseStatus st = uvc::DescriptorParser::Parse(
      desc_data, desc_length, &parsed);
  if (st != uvc::ParseStatus::kOk) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "DescriptorParser::Parse failed: %{public}d", static_cast<int>(st));
    return false;
  }

  const uvc::VideoSelection video_sel =
      uvc::StreamSelector::SelectVideoStream(parsed, monitor::PreferredVideoMode());
  if (!video_sel.valid) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "No valid UVC video mode");
    return false;
  }

  // Dump every parsed VS interface / alt setting for bring-up debugging.
  // 输出每个解析出的 VS 接口 / 备用设置，便于联调定位。
  for (const auto& vs : parsed.videoStreaming) {
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "VS iface=%{public}u alts=%{public}d formats=%{public}d",
                 static_cast<unsigned>(vs.interfaceNumber),
                 static_cast<int>(vs.altSettings.size()),
                 static_cast<int>(vs.formats.size()));
    for (const auto& alt : vs.altSettings) {
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "  alt=%{public}u hasEp=%{public}d ep=0x%{public}x "
                   "iso=%{public}d bulk=%{public}d mps=%{public}u interval=%{public}u",
                   static_cast<unsigned>(alt.altSetting), alt.hasEndpoint ? 1 : 0,
                   alt.hasEndpoint ? static_cast<unsigned>(alt.endpoint.address) : 0u,
                   alt.hasEndpoint ? (alt.endpoint.IsIsochronous() ? 1 : 0) : 0,
                   alt.hasEndpoint ? (alt.endpoint.IsBulk() ? 1 : 0) : 0,
                   alt.hasEndpoint ? static_cast<unsigned>(alt.endpoint.rawMaxPacketSize) : 0u,
                   alt.hasEndpoint ? static_cast<unsigned>(alt.endpoint.interval) : 0u);
    }
  }
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "selected video: iface=%{public}u %{public}ux%{public}u yuy2=%{public}d "
               "maxFrame=%{public}d bps=%{public}u",
               static_cast<unsigned>(video_sel.interfaceNumber),
               static_cast<unsigned>(video_sel.width), static_cast<unsigned>(video_sel.height),
               video_sel.isYuy2 ? 1 : 0, static_cast<int>(video_sel.maxVideoFrameSize),
               static_cast<unsigned>(video_sel.frameInterval100ns));
  const uvc::AudioSelection audio_sel = uvc::StreamSelector::SelectAudioStream(parsed, 48000);

  pool_ = pool;
  renderer_ = renderer;
  audio_ = audio;
  controls_ = controls;
  stats_ = stats;

  const size_t slot_bytes =
      video_sel.maxVideoFrameSize > 0 ? video_sel.maxVideoFrameSize
                                      : (static_cast<size_t>(video_sel.width) * video_sel.height * 2u + 4096u);
  pool_->Allocate(slot_bytes);

  if (stats_ != nullptr) {
    stats_->width.store(video_sel.width, std::memory_order_relaxed);
    stats_->height.store(video_sel.height, std::memory_order_relaxed);
    stats_->isYuy2.store(video_sel.isYuy2, std::memory_order_relaxed);
  }

  wake_event_fd_ = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (wake_event_fd_ < 0) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "eventfd failed: %d", errno);
    return false;
  }

  running_.store(true, std::memory_order_release);
  thread_ = std::thread(&UsbTransferLoop::TransferLoop, this, usb_fd,
                        std::move(parsed), video_sel, audio_sel);
  return true;
}

void UsbTransferLoop::Stop() {
  running_.store(false, std::memory_order_release);
  if (wake_event_fd_ >= 0) {
    const uint64_t one = 1;
    (void)write(wake_event_fd_, &one, sizeof(one));
  }
  if (thread_.joinable()) {
    thread_.join();
  }
  if (wake_event_fd_ >= 0) {
    close(wake_event_fd_);
    wake_event_fd_ = -1;
  }
  if (audio_ != nullptr) {
    audio_->Stop();
  }
  {
    std::lock_guard<std::mutex> guard(feed_mutex_);
    push_assembler_.reset();
  }
}


void UsbTransferLoop::DdkVideoWorker(uint64_t interface_handle, uint8_t endpoint,
                                     uvc::FrameAssembler* assembler, void* emit_ctx_raw) {
  auto* ctx = static_cast<FrameEmitContext*>(emit_ctx_raw);
  UsbDeviceMemMap* map = nullptr;
  if (OH_Usb_CreateDeviceMemMap(ddk_device_id_, kDdkChunkBytes, &map) != 0 || map == nullptr) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "DDK CreateDeviceMemMap failed");
    return;
  }
  UsbRequestPipe pipe{};
  pipe.interfaceHandle = interface_handle;
  pipe.endpoint = endpoint;
  pipe.timeout = 200;
  while (!ddk_stop_.load(std::memory_order_acquire) &&
         running_.load(std::memory_order_acquire)) {
    map->offset = 0;
    const int32_t rc = OH_Usb_SendPipeRequest(&pipe, map);
    if (rc != 0) {
      OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                   "DDK SendPipeRequest failed rc=%{public}d", rc);
      break;
    }
    if (map->offset > 0) {
      std::lock_guard<std::mutex> guard(feed_mutex_);
      assembler->Feed(map->address, map->offset, ctx, OnCompleteVideoFrame);
    }
  }
  OH_Usb_DestroyDeviceMemMap(map);
}

bool UsbTransferLoop::PushVideoBytes(const uint8_t* data, size_t size) {
  if (data == nullptr || size == 0) {
    return false;
  }
  std::lock_guard<std::mutex> guard(feed_mutex_);
  if (push_assembler_ == nullptr) {
    return false;
  }
  // The negotiated format is authoritative: when YUY2 was committed, every
  // bulk transfer carries a UVC payload header and the assembler slices frames
  // from the header's EOF/FID bits. No JPEG probing is required.
  // 协商格式为准：提交 YUY2 后，每次批量传输都带 UVC 载荷头，拼帧器依据
  // 载荷头的 EOF/FID 位切帧，无需再做 JPEG 探测。
  if (!push_format_decided_) {
    if (push_video_sel_.isYuy2) {
      // This capture card streams uncompressed YUY2 as a headerless byte
      // stream: every bulk transfer starts directly with pixel bytes, and
      // frame boundaries are implied by width*height*2. Slice fixed-size
      // frames instead of using the UVC payload-header assembler.
      // 该采集卡的未压缩 YUY2 为无包头裸字节流：每次批量传输直接以像素开头，
      // 帧边界由 width*height*2 隐含决定，因此按定长切帧而不是走 UVC 拼帧器。
      const size_t frame_bytes =
          static_cast<size_t>(push_video_sel_.width) * push_video_sel_.height * 2u;
      push_format_decided_ = true;
      push_raw_yuy2_ = true;
      if (frame_bytes > 0) {
        push_raw_frame_.assign(frame_bytes, 0);
        push_raw_off_ = 0;
      }
      if (stats_ != nullptr) {
        stats_->isYuy2.store(true, std::memory_order_relaxed);
      }
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "push stream: headerless YUY2 %{public}ux%{public}u (%{public}d bytes/frame)",
                   static_cast<unsigned>(push_video_sel_.width),
                   static_cast<unsigned>(push_video_sel_.height),
                   static_cast<int>(frame_bytes));
    } else {
      // Probe the stream once: UVC payload data starts with a JPEG SOI when the
      // device honours the committed MJPEG mode; otherwise the device keeps
      // streaming raw uncompressed YUY2 and we bypass the UVC assembler and
      // slice fixed-size frames instead.
      // 只探测一次流内容：若设备遵循 MJPEG 提交则载荷以 JPEG SOI 开头；否则设备
      // 仍在输出裸 YUY2，此时绕过 UVC 拼帧器按定长切帧。
      //
      // Buffer up to 64 KiB and look for a JPEG SOI so a chunk boundary landing
      // in the middle of a frame cannot misclassify the stream. Bytes before a
      // SOI (UVC headers included) are discarded by the slicer.
      // 缓冲最多 64 KiB 并查找 JPEG SOI，避免首块恰好落在帧中间导致格式误判；
      // SOI 之前的字节（含 UVC 载荷头）由切帧器丢弃。
      push_probe_buf_.insert(push_probe_buf_.end(), data, data + size);
      bool has_soi = false;
      for (size_t i = 0; i + 1 < push_probe_buf_.size(); ++i) {
        if (push_probe_buf_[i] == 0xFF && push_probe_buf_[i + 1] == 0xD8) {
          has_soi = true;
          break;
        }
      }
      if (!has_soi && push_probe_buf_.size() < 65536) {
        return true;
      }
      push_format_decided_ = true;
      const bool is_jpeg = has_soi;
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "push probe: %{public}d bytes, soi=%{public}d",
                   static_cast<int>(push_probe_buf_.size()), has_soi ? 1 : 0);
      if (!is_jpeg) {
        const size_t frame_bytes =
            static_cast<size_t>(push_video_sel_.width) * push_video_sel_.height * 2u;
        OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                     "push stream is raw YUY2 (%{public}ux%{public}u, %{public}d bytes/frame)",
                     static_cast<unsigned>(push_video_sel_.width),
                     static_cast<unsigned>(push_video_sel_.height),
                     static_cast<int>(frame_bytes));
        if (frame_bytes > 0) {
          push_raw_frame_.assign(frame_bytes, 0);
          push_raw_off_ = 0;
          push_raw_yuy2_ = true;
          if (stats_ != nullptr) {
            stats_->isYuy2.store(true, std::memory_order_relaxed);
          }
        }
      }
    }
  }
  if (push_raw_yuy2_) {
    const uint8_t* src = push_probe_buf_.empty() ? data : push_probe_buf_.data();
    size_t remaining = push_probe_buf_.empty() ? size : push_probe_buf_.size();
    push_probe_buf_.clear();
    while (remaining > 0 && !push_raw_frame_.empty()) {
      const size_t space = push_raw_frame_.size() - push_raw_off_;
      const size_t take = remaining < space ? remaining : space;
      std::memcpy(push_raw_frame_.data() + push_raw_off_, src, take);
      push_raw_off_ += take;
      src += take;
      remaining -= take;
      if (push_raw_off_ == push_raw_frame_.size()) {
        FrameEmitContext ctx{pool_, renderer_, stats_, push_video_sel_};
        OnCompleteVideoFrame(&ctx, push_raw_frame_.data(), push_raw_frame_.size(), 0, false);
        push_raw_off_ = 0;
      }
    }
    return true;
  }
  FrameEmitContext ctx{pool_, renderer_, stats_, push_video_sel_};
  if (!push_probe_buf_.empty()) {
    // The probe buffer already contains the current chunk; feed it once and
    // return so the same bytes are not appended twice.
    // 探测缓冲已包含当前块；只喂一次并返回，避免重复追加同一批字节。
    AppendMjpegSliced(push_probe_buf_.data(), push_probe_buf_.size(), &ctx);
    push_probe_buf_.clear();
    return true;
  }
  AppendMjpegSliced(data, size, &ctx);
  return true;
}

void UsbTransferLoop::ResetPushStream() {
  std::lock_guard<std::mutex> guard(feed_mutex_);
  push_mjpeg_acc_.clear();
  push_probe_buf_.clear();
  push_raw_off_ = 0;
  static int64_t last_reset_log_ns = 0;
  const int64_t now_ns = NowSteadyNs();
  if (now_ns - last_reset_log_ns > 1000000000LL) {
    last_reset_log_ns = now_ns;
    OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                 "push stream reset after transfer error");
  }
}

void UsbTransferLoop::AppendMjpegSliced(const uint8_t* data, size_t size, void* ctx_raw) {
  auto* ctx = static_cast<FrameEmitContext*>(ctx_raw);
  // This card emits UVC payload headers only at payload boundaries, which do
  // not align with 16 KiB host reads. Heuristically stripping bytes from every
  // chunk truncated mid-frame payload bytes (any leading 0x02..0x20 byte looked
  // like a header) and corrupted ~90% of frames under real content. Append
  // bytes verbatim instead: the SOI scan below already discards headers and
  // inter-frame garbage, and EOI terminates the frame.
  // 该采集卡仅在载荷边界插入 UVC 头，而载荷边界与 16 KiB 主机读取并不对齐。
  // 逐块按首字节猜测头长会截断帧中数据（任何 0x02..0x20 都会被误判为头），
  // 真实画面下约 90% 的帧会被破坏。这里原样追加：SOI 扫描会丢弃帧间垃圾与
  // 载荷头，EOI 负责结束帧。
  push_mjpeg_acc_.insert(push_mjpeg_acc_.end(), data, data + size);

  for (;;) {
    size_t soi = std::string::npos;
    for (size_t i = 0; i + 1 < push_mjpeg_acc_.size(); ++i) {
      if (push_mjpeg_acc_[i] == 0xFF && push_mjpeg_acc_[i + 1] == 0xD8) {
        soi = i;
        break;
      }
    }
    if (soi == std::string::npos) {
      if (push_mjpeg_acc_.size() > 2u * 1024u * 1024u) {
        push_mjpeg_acc_.clear();
      }
      return;
    }
    size_t eoi = std::string::npos;
    for (size_t i = soi + 2; i + 1 < push_mjpeg_acc_.size(); ++i) {
      if (push_mjpeg_acc_[i] == 0xFF && push_mjpeg_acc_[i + 1] == 0xD9) {
        eoi = i + 2;
        break;
      }
    }
    if (eoi == std::string::npos) {
      // A 1080p60 MJPEG frame is typically well under 1 MiB; anything beyond
      // 2 MiB means we lost bytes and are scanning across frames. Drop it
      // instead of feeding a huge corrupt JPEG to the decoder (which freezes
      // the render thread for hundreds of milliseconds).
      // 1080p60 MJPEG 单帧通常远小于 1 MiB；超过 2 MiB 说明丢字节并跨帧扫描，
      // 直接丢弃，避免把超大损坏 JPEG 交给解码器导致渲染线程卡死数百毫秒。
      if (push_mjpeg_acc_.size() > 2u * 1024u * 1024u) {
        push_mjpeg_acc_.clear();
      }
      return;
    }
    const size_t frame_len = eoi - soi;
    static uint64_t sliced = 0;
    if (++sliced % 30 == 1) {
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "mjpeg sliced #%{public}llu len=%{public}d",
                   static_cast<unsigned long long>(sliced), static_cast<int>(frame_len));
    }
    (void)ctx;
    OnCompleteVideoFrame(ctx, push_mjpeg_acc_.data() + soi, frame_len, 0, false);
    push_mjpeg_acc_.erase(push_mjpeg_acc_.begin(),
                          push_mjpeg_acc_.begin() + static_cast<long>(eoi));
  }
}

void UsbTransferLoop::TransferLoop(int usb_fd, uvc::UsbConfigurationDescription parsed,
                                   uvc::VideoSelection video_sel,
                                   uvc::AudioSelection audio_sel) {
  setpriority(PRIO_PROCESS, 0, -10);

  // The ArkTS side claims every interface through usbManager before starting
  // the session (required on HarmonyOS: the raw USBDEVFS_CLAIMINTERFACE alone
  // makes bulk URBs fail with EPROTO). Claim here only as a best-effort
  // fallback for platforms without the usbManager claim (e.g. plain Linux).
  // ArkTS 侧在启动会话前已通过 usbManager 声明所有接口（鸿蒙上必须如此：仅靠
  // USBDEVFS_CLAIMINTERFACE 会让批量 URB 报 EPROTO）。此处仅作为无
  // usbManager 声明环境（如桌面 Linux）的最佳努力回退。
  if (!push_mode_ && !ClaimInterface(usb_fd, video_sel.interfaceNumber)) {
    OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                 "USBDEVFS_CLAIMINTERFACE video iface=%{public}u failed (errno=%{public}d); "
                 "assuming ArkTS usbManager claim is in effect",
                 static_cast<unsigned>(video_sel.interfaceNumber), errno);
  }

  // Negotiate VS_PROBE_CONTROL & VS_COMMIT_CONTROL on the raw fd. In push mode
  // the ArkTS side performs the same requests via usbManager.controlTransfer.
  // 在原始 fd 上协商 VS_PROBE_CONTROL 与 VS_COMMIT_CONTROL。push 模式下由
  // ArkTS 侧通过 usbManager.controlTransfer 完成同样的请求。
  uvc::StreamControlBlock probe = video_sel.ToProbeControl(uvc::kStreamControlSizeUvc10);
  uint8_t ctrl_buf[48]{};
  uvc::StreamControlBlock negotiated = probe;
  if (!push_mode_) {
  const size_t ctrl_len = uvc::EncodeStreamControl(probe, ctrl_buf, sizeof(ctrl_buf));

  const int set_probe_rc =
      UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                         static_cast<uint16_t>(uvc::kVsProbeControl << 8),
                         video_sel.interfaceNumber, ctrl_buf,
                         static_cast<uint16_t>(ctrl_len), 1000);
  const int probe_errno = errno;
  const int got = UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceIn, uvc::kUvcGetCur,
                                     static_cast<uint16_t>(uvc::kVsProbeControl << 8),
                                     video_sel.interfaceNumber, ctrl_buf,
                                     static_cast<uint16_t>(ctrl_len), 1000);
  const int get_probe_errno = errno;
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "probe: set_rc=%{public}d(errno=%{public}d) get_rc=%{public}d(errno=%{public}d)",
               set_probe_rc, probe_errno, got, get_probe_errno);
  if (got >= 26) {
    uvc::DecodeStreamControl(ctrl_buf, static_cast<size_t>(got), &negotiated);
  }
  const int commit_rc =
      UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                         static_cast<uint16_t>(uvc::kVsCommitControl << 8),
                         video_sel.interfaceNumber, ctrl_buf,
                         static_cast<uint16_t>(got >= 26 ? got : static_cast<int>(ctrl_len)), 1000);
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "commit: set_rc=%{public}d(errno=%{public}d) frame=%{public}u interval=%{public}u payload=%{public}u",
               commit_rc, errno, static_cast<unsigned>(negotiated.dwMaxVideoFrameSize),
               static_cast<unsigned>(negotiated.dwFrameInterval),
               static_cast<unsigned>(negotiated.dwMaxPayloadTransferSize));

  }

  const uvc::VideoStreamingInterface* vs_iface = nullptr;
  for (const auto& vs : parsed.videoStreaming) {
    if (vs.interfaceNumber == video_sel.interfaceNumber) {
      vs_iface = &vs;
      break;
    }
  }
  if (vs_iface == nullptr) {
    ReleaseInterface(usb_fd, video_sel.interfaceNumber);
    running_.store(false, std::memory_order_release);
    return;
  }

  const uvc::AltSettingSelection alt_sel =
      uvc::StreamSelector::SelectAltSetting(*vs_iface, negotiated.dwMaxPayloadTransferSize);
  // In push mode the interface is owned by usbManager; SET_INTERFACE via
  // ioctl is not permitted. Bulk streaming uses the default alt setting 0.
  // push 模式下接口由 usbManager 持有，ioctl 的 SET_INTERFACE 不被允许；
  // 批量流使用默认备用设置 0。
  const bool alt_ok = push_mode_ ? alt_sel.valid
                                 : SetAltSetting(usb_fd, video_sel.interfaceNumber,
                                                 alt_sel.altSetting);
  if (!alt_sel.valid || !alt_ok) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "Failed to select/set video alt setting");
    if (!push_mode_) {
      ReleaseInterface(usb_fd, video_sel.interfaceNumber);
    }
    running_.store(false, std::memory_order_release);
    return;
  }

  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "negotiated: dwMaxPayloadTransferSize=%{public}u maxFrame=%{public}u "
               "interval=%{public}u altSel=%{public}u bw=%{public}u",
               static_cast<unsigned>(negotiated.dwMaxPayloadTransferSize),
               static_cast<unsigned>(negotiated.dwMaxVideoFrameSize),
               static_cast<unsigned>(negotiated.dwFrameInterval), static_cast<unsigned>(alt_sel.altSetting),
               static_cast<unsigned>(alt_sel.bandwidthPerMicroframe));

  // Configure FrameAssembler before URB submission (allocation happens here only).
  // 提交 URB 前配置拼帧器（仅此处发生内存分配）。
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig acfg;
  acfg.format = video_sel.isYuy2 ? uvc::VideoFrameFormat::kYuy2 : uvc::VideoFrameFormat::kMjpeg;
  acfg.maxFrameBytes = pool_->SlotCapacity();
  acfg.expectedFrameBytes = video_sel.expectedFrameBytes;
  assembler.Configure(acfg);

  {
    std::lock_guard<std::mutex> guard(feed_mutex_);
    push_assembler_ = std::make_unique<uvc::FrameAssembler>();
    push_assembler_->Configure(acfg);
    push_video_sel_ = video_sel;
  }

  FrameEmitContext emit_ctx;
  emit_ctx.pool = pool_;
  emit_ctx.renderer = renderer_;
  emit_ctx.stats = stats_;
  emit_ctx.videoSel = video_sel;

  if (push_mode_) {
    // Close the usbfs fd after negotiation: keeping it open makes usb_service
    // reject bulk transfers on the same interface with EBUSY.
    // 协商完成后关闭 usbfs fd：保持打开会让 usb_service 对同接口的批量传输
    // 返回 EBUSY。之后由 ArkTS 批量泵负责收流。
    close(usb_fd);
    OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                 "push mode active: usbfs fd closed, waiting on ArkTS pump");
    pollfd wake_fds[1]{};
    wake_fds[0].fd = wake_event_fd_;
    wake_fds[0].events = POLLIN;
    while (running_.load(std::memory_order_acquire)) {
      const int pr = poll(wake_fds, 1, 200);
      if (pr < 0 && errno != EINTR) {
        break;
      }
      if ((wake_fds[0].revents & POLLIN) != 0 || !running_.load(std::memory_order_acquire)) {
        break;
      }
    }
    return;
  }

  // Optional UAC audio setup. / 可选 UAC 音频流配置。
  bool audio_claimed = false;
  if (!push_mode_ && audio_sel.valid && audio_ != nullptr) {
    if (ClaimInterface(usb_fd, audio_sel.interfaceNumber)) {
      if (SetAltSetting(usb_fd, audio_sel.interfaceNumber, audio_sel.altSetting)) {
        uint8_t rate_buf[3]{};
        uvc::EncodeUacSampleRate(audio_sel.sampleRateHz, rate_buf);
        UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassEndpointOut, uvc::kUvcSetCur,
                           static_cast<uint16_t>(uvc::kUacSamplingFreqControl << 8),
                           audio_sel.endpointAddress, rate_buf, 3, 500);
        audio_claimed = audio_->Start(audio_sel.sampleRateHz, audio_sel.channels,
                                      audio_sel.bitResolution, controls_, stats_);
      }
      if (!audio_claimed) {
        ReleaseInterface(usb_fd, audio_sel.interfaceNumber);
      }
    }
  }

  // Engage the USB DDK bulk path when available: on HarmonyOS the usbManager
  // fd rejects bulk URBs with EPROTO (-71), while OH_Usb_SendPipeRequest works.
  // 在可用时启用 USB DDK 批量路径：鸿蒙上 usbManager 的 fd 会对批量 URB 返回
  // EPROTO(-71)，而 OH_Usb_SendPipeRequest 可正常工作。
  bool ddk_video = false;
  uint64_t ddk_handle = 0;
  std::vector<std::thread> ddk_threads;
  if (!push_mode_ && ddk_device_id_ != 0 && alt_sel.valid && alt_sel.endpoint.IsBulk()) {
    const int32_t ddk_init_rc = OH_Usb_Init();
    if (ddk_init_rc == 0) {
      if (OH_Usb_ClaimInterface(ddk_device_id_, video_sel.interfaceNumber, &ddk_handle) == 0) {
        OH_Usb_SelectInterfaceSetting(ddk_handle, alt_sel.altSetting);
        ddk_video = true;
        ddk_stop_.store(false, std::memory_order_release);
        OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                     "USB DDK bulk path engaged: iface=%{public}u ep=0x%{public}x "
                     "threads=%{public}d",
                     static_cast<unsigned>(video_sel.interfaceNumber),
                     static_cast<unsigned>(alt_sel.endpoint.address), kDdkVideoThreads);
        for (int i = 0; i < kDdkVideoThreads; ++i) {
          ddk_threads.emplace_back(&UsbTransferLoop::DdkVideoWorker, this, ddk_handle,
                                   alt_sel.endpoint.address, &assembler, &emit_ctx);
        }
      } else {
        OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                     "DDK ClaimInterface failed for video iface");
      }
    } else {
      OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                   "OH_Usb_Init failed rc=%{public}d", ddk_init_rc);
    }
  }

  // Pre-allocate all video & audio URBs. / 预分配全部音视频 URB。
  std::vector<UrbSlot> urbs;
  const bool is_iso = alt_sel.endpoint.IsIsochronous();
  const size_t video_pkt_size = alt_sel.bandwidthPerMicroframe;
  const size_t video_buf_size =
      is_iso ? video_pkt_size * kVideoIsoPacketsPerUrb : kBulkUrbBytes;

  urbs.reserve(kVideoUrbCount + (audio_claimed ? kAudioUrbCount : 0));
  for (int i = 0; i < (!push_mode_ && !ddk_video ? kVideoUrbCount : 0); ++i) {
    UrbSlot slot;
    slot.kind = UrbSlot::Kind::kVideo;
    slot.buffer.resize(video_buf_size, 0);
    const int iso_n = is_iso ? kVideoIsoPacketsPerUrb : 0;
    slot.urbStorage.resize(sizeof(usbdevfs_urb) + iso_n * sizeof(usbdevfs_iso_packet_desc), 0);
    auto* u = slot.Urb();
    u->type = is_iso ? USBDEVFS_URB_TYPE_ISO : USBDEVFS_URB_TYPE_BULK;
    u->endpoint = alt_sel.endpoint.address;
    u->buffer = slot.buffer.data();
    u->buffer_length = static_cast<int>(video_buf_size);
    u->number_of_packets = iso_n;
    u->usercontext = reinterpret_cast<void*>(static_cast<uintptr_t>(urbs.size()));
    for (int p = 0; p < iso_n; ++p) {
      u->iso_frame_desc[p].length = static_cast<unsigned int>(video_pkt_size);
    }
    urbs.push_back(std::move(slot));
  }

  if (audio_claimed) {
    const size_t aud_pkt = audio_sel.maxPacketSize > 0 ? audio_sel.maxPacketSize : 256u;
    const size_t aud_buf = aud_pkt * kAudioIsoPacketsPerUrb;
    for (int i = 0; i < kAudioUrbCount; ++i) {
      UrbSlot slot;
      slot.kind = UrbSlot::Kind::kAudio;
      slot.buffer.resize(aud_buf, 0);
      slot.urbStorage.resize(
          sizeof(usbdevfs_urb) + kAudioIsoPacketsPerUrb * sizeof(usbdevfs_iso_packet_desc), 0);
      auto* u = slot.Urb();
      u->type = USBDEVFS_URB_TYPE_ISO;
      u->endpoint = audio_sel.endpointAddress;
      u->buffer = slot.buffer.data();
      u->buffer_length = static_cast<int>(aud_buf);
      u->number_of_packets = kAudioIsoPacketsPerUrb;
      u->usercontext = reinterpret_cast<void*>(static_cast<uintptr_t>(urbs.size()));
      for (int p = 0; p < kAudioIsoPacketsPerUrb; ++p) {
        u->iso_frame_desc[p].length = static_cast<unsigned int>(aud_pkt);
      }
      urbs.push_back(std::move(slot));
    }
  }

  for (auto& slot : urbs) {
    // Re-point usercontext after vector stopped reallocating.
    auto* u = slot.Urb();
    if (ioctl(usb_fd, USBDEVFS_SUBMITURB, u) == 0) {
      slot.inFlight = true;
    } else {
      OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                   "USBDEVFS_SUBMITURB failed (errno=%{public}d)", errno);
    }
  }
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "URB loop armed: iso=%{public}d video_urbs=%{public}d audio_urbs=%{public}d "
               "pkt=%{public}d alt=%{public}d",
               is_iso ? 1 : 0, kVideoUrbCount, audio_claimed ? kAudioUrbCount : 0,
               static_cast<int>(video_pkt_size), static_cast<int>(alt_sel.altSetting));

  // Periodic pipeline diagnostics (1 Hz): makes on-device bring-up debuggable.
  // 每秒一次的管线诊断日志：便于真机联调定位。
  int64_t diag_next_ns = NowSteadyNs() + 1000000000LL;
  uint64_t diag_urbs = 0;
  uint64_t diag_payload_bytes = 0;
  uint64_t diag_emit_before = 0;
  uint64_t diag_bad_status = 0;
  int diag_last_status = 0;
  int video_urb_errors = 0;
  bool video_urbs_disabled = false;

  pollfd fds[2]{};
  fds[0].fd = usb_fd;
  fds[0].events = POLLOUT; // usbfs signals completed URB reapability via POLLOUT.
  fds[1].fd = wake_event_fd_;
  fds[1].events = POLLIN;

  while (running_.load(std::memory_order_acquire)) {
    const int pr = poll(fds, 2, 200);
    if (pr < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    if ((fds[1].revents & POLLIN) != 0 || !running_.load(std::memory_order_acquire)) {
      break;
    }
    if ((fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
      OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag, "USB fd hangup/error");
      break;
    }

    // Reap all available completed URBs without blocking.
    // 非阻塞回收所有已完成的 URB。
    while (running_.load(std::memory_order_acquire)) {
      usbdevfs_urb* completed = nullptr;
      if (ioctl(usb_fd, USBDEVFS_REAPURBNDELAY, &completed) < 0) {
        if (errno == EAGAIN) {
          break;
        }
        OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                     "USBDEVFS_REAPURBNDELAY error: %d", errno);
        running_.store(false, std::memory_order_release);
        break;
      }
      if (completed == nullptr) {
        break;
      }
      const size_t idx = static_cast<size_t>(reinterpret_cast<uintptr_t>(completed->usercontext));
      if (idx >= urbs.size()) {
        continue;
      }
      UrbSlot& slot = urbs[idx];
      slot.inFlight = false;
      if (slot.kind == UrbSlot::Kind::kVideo) {
        ++diag_urbs;
        diag_payload_bytes += static_cast<uint64_t>(completed->actual_length);
        if (completed->status != 0) {
          ++diag_bad_status;
          diag_last_status = completed->status;
        }
      }

      if (completed->status == 0) {
        if (slot.kind == UrbSlot::Kind::kVideo) {
          if (completed->type == USBDEVFS_URB_TYPE_ISO) {
            size_t offset = 0;
            for (int p = 0; p < completed->number_of_packets; ++p) {
              const auto& iso = completed->iso_frame_desc[p];
              if (iso.status == 0 && iso.actual_length > 0 &&
                  offset + iso.actual_length <= slot.buffer.size()) {
                const auto res = assembler.Feed(slot.buffer.data() + offset,
                                                iso.actual_length, &emit_ctx,
                                                OnCompleteVideoFrame);
                if (res == uvc::FeedResult::kFrameDropped && stats_ != nullptr) {
                  stats_->framesDropped.store(assembler.FramesDropped(),
                                              std::memory_order_relaxed);
                }
              }
              offset += iso.length;
            }
          } else if (completed->actual_length > 0) {
            const auto res = assembler.Feed(slot.buffer.data(),
                                            static_cast<size_t>(completed->actual_length),
                                            &emit_ctx, OnCompleteVideoFrame);
            if (res == uvc::FeedResult::kFrameDropped && stats_ != nullptr) {
              stats_->framesDropped.store(assembler.FramesDropped(),
                                          std::memory_order_relaxed);
            }
          }
        } else if (slot.kind == UrbSlot::Kind::kAudio && audio_ != nullptr) {
          size_t offset = 0;
          for (int p = 0; p < completed->number_of_packets; ++p) {
            const auto& iso = completed->iso_frame_desc[p];
            if (iso.status == 0 && iso.actual_length > 0 &&
                offset + iso.actual_length <= slot.buffer.size()) {
              audio_->PushPcm(slot.buffer.data() + offset, iso.actual_length);
            }
            offset += iso.length;
          }
        }
      }

      if (slot.kind == UrbSlot::Kind::kVideo && completed->status != 0) {
        ++video_urb_errors;
        if (!video_urbs_disabled && video_urb_errors >= 4) {
          video_urbs_disabled = true;
          OH_LOG_Print(LOG_APP, LOG_WARN, kLogDomain, kLogTag,
                       "video URBs disabled after repeated errors (status=%{public}d); "
                       "streaming must go through usbManager.bulkTransfer",
                       completed->status);
        }
      }

      if (running_.load(std::memory_order_acquire) &&
          !(slot.kind == UrbSlot::Kind::kVideo && video_urbs_disabled)) {
        if (ioctl(usb_fd, USBDEVFS_SUBMITURB, completed) == 0) {
          slot.inFlight = true;
        }
      }
    }

    if (NowSteadyNs() >= diag_next_ns) {
      diag_next_ns += 1000000000LL;
      const uint64_t emitted = assembler.FramesEmitted();
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "diag: video_urbs=%{public}llu emitted=%{public}llu dropped=%{public}llu "
                   "framesRendered=%{public}llu",
                   static_cast<unsigned long long>(diag_urbs),
                   static_cast<unsigned long long>(emitted),
                   static_cast<unsigned long long>(assembler.FramesDropped()),
                   static_cast<unsigned long long>(stats_ != nullptr
                                                       ? stats_->framesRendered.load()
                                                       : 0));
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "diag2: bytes=%{public}llu badStatus=%{public}llu lastStatus=%{public}d",
                   static_cast<unsigned long long>(diag_payload_bytes),
                   static_cast<unsigned long long>(diag_bad_status), diag_last_status);
      diag_emit_before = emitted;
    }
  }

  ddk_stop_.store(true, std::memory_order_release);
  for (auto& t : ddk_threads) {
    if (t.joinable()) {
      t.join();
    }
  }
  if (ddk_video) {
    OH_Usb_ReleaseInterface(ddk_handle);
  }
  OH_Usb_Release();

  // Cancel and reap all in-flight URBs before resetting alt settings.
  // 复位备用设置前，先取消并回收所有在途 URB。
  for (auto& slot : urbs) {
    if (slot.inFlight) {
      ioctl(usb_fd, USBDEVFS_DISCARDURB, slot.Urb());
    }
  }
  for (int tries = 0; tries < 32; ++tries) {
    bool any_left = false;
    for (const auto& slot : urbs) {
      if (slot.inFlight) {
        any_left = true;
        break;
      }
    }
    if (!any_left) {
      break;
    }
    usbdevfs_urb* reaped = nullptr;
    if (ioctl(usb_fd, USBDEVFS_REAPURBNDELAY, &reaped) < 0) {
      if (errno == EAGAIN) {
        usleep(1000);
        continue;
      }
      break;
    }
    if (reaped != nullptr) {
      const size_t idx = static_cast<size_t>(reinterpret_cast<uintptr_t>(reaped->usercontext));
      if (idx < urbs.size()) {
        urbs[idx].inFlight = false;
      }
    }
  }

  SetAltSetting(usb_fd, video_sel.interfaceNumber, 0);
  ReleaseInterface(usb_fd, video_sel.interfaceNumber);
  if (audio_claimed) {
    SetAltSetting(usb_fd, audio_sel.interfaceNumber, 0);
    ReleaseInterface(usb_fd, audio_sel.interfaceNumber);
  }
  running_.store(false, std::memory_order_release);
}

}  // namespace monitor
