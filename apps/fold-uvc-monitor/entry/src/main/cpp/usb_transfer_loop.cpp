// Asynchronous USB UVC/UAC transfer loop implementation (Linux usbfs over usbFd).
// 异步 USB UVC/UAC 传输循环实现（基于 usbFd 的 usbfs ioctl）。

#include "usb_transfer_loop.h"

#include <cerrno>
#include <chrono>
#include <cstring>

#include <hilog/log.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <unistd.h>

#include "uvc/descriptor_parser.h"

namespace monitor {
namespace {

constexpr unsigned int kLogDomain = 0xFF00;
constexpr const char* kLogTag = "FoldUvcUsb";
constexpr int kVideoUrbCount = 8;
constexpr int kVideoIsoPacketsPerUrb = 32;
constexpr size_t kBulkUrbBytes = 16384;
constexpr int kAudioUrbCount = 4;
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

bool UsbTransferLoop::Start(int usb_fd, const std::vector<uint8_t>& raw_config_descriptor,
                            FrameSlotPool* pool, VideoRenderer* renderer,
                            AudioPassthrough* audio, PipelineControls* controls,
                            PipelineStats* stats) {
  Stop();
  if (usb_fd < 0 || raw_config_descriptor.empty() || pool == nullptr) {
    return false;
  }

  uvc::UsbConfigurationDescription parsed;
  const uvc::ParseStatus st = uvc::DescriptorParser::Parse(
      raw_config_descriptor.data(), raw_config_descriptor.size(), &parsed);
  if (st != uvc::ParseStatus::kOk) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "DescriptorParser::Parse failed: %d", static_cast<int>(st));
    return false;
  }

  const uvc::VideoSelection video_sel = uvc::StreamSelector::SelectVideoStream(parsed);
  if (!video_sel.valid) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag, "No valid UVC video mode");
    return false;
  }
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
}

void UsbTransferLoop::TransferLoop(int usb_fd, uvc::UsbConfigurationDescription parsed,
                                   uvc::VideoSelection video_sel,
                                   uvc::AudioSelection audio_sel) {
  setpriority(PRIO_PROCESS, 0, -10);

  if (!ClaimInterface(usb_fd, video_sel.interfaceNumber)) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "Failed to claim video interface %u (errno=%d)",
                 video_sel.interfaceNumber, errno);
    running_.store(false, std::memory_order_release);
    return;
  }

  // Negotiate VS_PROBE_CONTROL & VS_COMMIT_CONTROL.
  // 协商 VS_PROBE_CONTROL 与 VS_COMMIT_CONTROL。
  uvc::StreamControlBlock probe = video_sel.ToProbeControl(uvc::kStreamControlSizeUvc10);
  uint8_t ctrl_buf[48]{};
  const size_t ctrl_len = uvc::EncodeStreamControl(probe, ctrl_buf, sizeof(ctrl_buf));

  UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                     static_cast<uint16_t>(uvc::kVsProbeControl << 8),
                     video_sel.interfaceNumber, ctrl_buf,
                     static_cast<uint16_t>(ctrl_len), 1000);
  const int got = UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceIn, uvc::kUvcGetCur,
                                     static_cast<uint16_t>(uvc::kVsProbeControl << 8),
                                     video_sel.interfaceNumber, ctrl_buf,
                                     static_cast<uint16_t>(ctrl_len), 1000);
  uvc::StreamControlBlock negotiated = probe;
  if (got >= 26) {
    uvc::DecodeStreamControl(ctrl_buf, static_cast<size_t>(got), &negotiated);
  }
  UsbControlTransfer(usb_fd, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                     static_cast<uint16_t>(uvc::kVsCommitControl << 8),
                     video_sel.interfaceNumber, ctrl_buf,
                     static_cast<uint16_t>(got >= 26 ? got : static_cast<int>(ctrl_len)), 1000);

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
  if (!alt_sel.valid || !SetAltSetting(usb_fd, video_sel.interfaceNumber, alt_sel.altSetting)) {
    OH_LOG_Print(LOG_APP, LOG_ERROR, kLogDomain, kLogTag,
                 "Failed to select/set video alt setting");
    ReleaseInterface(usb_fd, video_sel.interfaceNumber);
    running_.store(false, std::memory_order_release);
    return;
  }

  // Configure FrameAssembler before URB submission (allocation happens here only).
  // 提交 URB 前配置拼帧器（仅此处发生内存分配）。
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig acfg;
  acfg.format = video_sel.isYuy2 ? uvc::VideoFrameFormat::kYuy2 : uvc::VideoFrameFormat::kMjpeg;
  acfg.maxFrameBytes = pool_->SlotCapacity();
  acfg.expectedFrameBytes = video_sel.expectedFrameBytes;
  assembler.Configure(acfg);

  FrameEmitContext emit_ctx;
  emit_ctx.pool = pool_;
  emit_ctx.renderer = renderer_;
  emit_ctx.stats = stats_;
  emit_ctx.videoSel = video_sel;

  // Optional UAC audio setup. / 可选 UAC 音频流配置。
  bool audio_claimed = false;
  if (audio_sel.valid && audio_ != nullptr) {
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

  // Pre-allocate all video & audio URBs. / 预分配全部音视频 URB。
  std::vector<UrbSlot> urbs;
  const bool is_iso = alt_sel.endpoint.IsIsochronous();
  const size_t video_pkt_size = alt_sel.bandwidthPerMicroframe;
  const size_t video_buf_size =
      is_iso ? video_pkt_size * kVideoIsoPacketsPerUrb : kBulkUrbBytes;

  urbs.reserve(kVideoUrbCount + (audio_claimed ? kAudioUrbCount : 0));
  for (int i = 0; i < kVideoUrbCount; ++i) {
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
                   "USBDEVFS_SUBMITURB failed (errno=%d)", errno);
    }
  }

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

      if (running_.load(std::memory_order_acquire)) {
        if (ioctl(usb_fd, USBDEVFS_SUBMITURB, completed) == 0) {
          slot.inFlight = true;
        }
      }
    }
  }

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
