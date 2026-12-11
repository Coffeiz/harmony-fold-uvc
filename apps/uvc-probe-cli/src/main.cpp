// PC/macOS CLI diagnostic and benchmark tool for uvc-core.
// 面向 uvc-core 的 PC/macOS 命令行诊断与基准工具。

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "uvc/descriptor_parser.h"
#include "uvc/frame_assembler.h"
#include "uvc/stream_control.h"

#ifdef UVC_PROBE_HAVE_LIBUSB
#include <libusb.h>
#endif

namespace {

void PrintUsage(const char* argv0) {
  std::printf(
      "Usage:\n"
      "  %s --self-test               Run built-in descriptor + assembler benchmark\n"
      "  %s --dump <config.bin>       Parse a raw USB Configuration Descriptor file\n"
      "  %s --live [--seconds N]      Benchmark live UVC capture (requires libusb-1.0)\n",
      argv0, argv0, argv0);
}

std::vector<uint8_t> BuildSyntheticDemoConfig() {
  // Minimal MS2130-style 1080p60 YUY2 + MJPEG + 48kHz UAC descriptor for
  // offline validation when no capture card is attached.
  // 模拟 MS2130 的 1080p60 YUY2 + MJPEG + 48kHz UAC 描述符，供无实卡时离线校验。
  std::vector<uint8_t> d = {
      9, 0x02, 0, 0, 4, 1, 0, 0x80, 250,
      9, 0x04, 0, 0, 0, 0x0E, 0x01, 0, 0,
      13, 0x24, 0x01, 0x00, 0x01, 13, 0, 0x00, 0x6C, 0xDC, 0x02, 1, 1,
      9, 0x04, 1, 0, 0, 0x0E, 0x02, 0, 0,
      14, 0x24, 0x01, 1, 0, 0, 0x81, 0, 1, 0, 0, 0, 1, 0,
  };
  std::vector<uint8_t> fmt_mjpeg = {11, 0x24, 0x06, 1, 1, 0, 1, 0, 0, 0, 0};
  d.insert(d.end(), fmt_mjpeg.begin(), fmt_mjpeg.end());
  // 1920x1080 @ 60fps (166666 * 100ns).
  std::vector<uint8_t> frame_mjpeg = {
      30, 0x24, 0x07, 1, 0,
      0x80, 0x07, 0x38, 0x04,
      0x40, 0x42, 0x0F, 0x00,
      0x00, 0xE1, 0xF5, 0x05,
      0x00, 0x48, 0x3F, 0x00,
      0x0A, 0x8B, 0x02, 0x00,
      1,
      0x0A, 0x8B, 0x02, 0x00,
  };
  d.insert(d.end(), frame_mjpeg.begin(), frame_mjpeg.end());
  // Alt 1: ISO 3072 bytes/microframe.
  d.insert(d.end(), {9, 0x04, 1, 1, 1, 0x0E, 0x02, 0, 0});
  d.insert(d.end(), {7, 0x05, 0x81, 0x05, 0x00, 0x14, 1});
  // AS interface alt 0 & alt 1.
  d.insert(d.end(), {9, 0x04, 3, 0, 0, 0x01, 0x02, 0, 0});
  d.insert(d.end(), {9, 0x04, 3, 1, 1, 0x01, 0x02, 0, 0});
  d.insert(d.end(), {7, 0x24, 0x01, 2, 1, 0x01, 0x00});
  d.insert(d.end(), {11, 0x24, 0x02, 0x01, 2, 2, 16, 1, 0x80, 0xBB, 0x00});
  d.insert(d.end(), {7, 0x05, 0x82, 0x05, 0x00, 0x01, 1});
  d[2] = static_cast<uint8_t>(d.size() & 0xFF);
  d[3] = static_cast<uint8_t>((d.size() >> 8) & 0xFF);
  return d;
}

void PrintSummary(const uvc::UsbConfigurationDescription& desc) {
  if (desc.hasDeviceDescriptor) {
    std::printf("Device: VID=0x%04X PID=0x%04X\n", desc.idVendor, desc.idProduct);
  }
  std::printf("Config total length: %u bytes, VC=%s (if %u), AC=%s\n",
              desc.configTotalLength, desc.hasVideoControl ? "yes" : "no",
              desc.videoControlInterface, desc.hasAudioControl ? "yes" : "no");

  for (const auto& vs : desc.videoStreaming) {
    std::printf("  VS interface %u (endpoint 0x%02X, %s)\n", vs.interfaceNumber,
                vs.inputHeaderEndpointAddress,
                vs.IsIsochronous() ? "ISO" : (vs.IsBulk() ? "BULK" : "NONE"));
    for (const auto& fmt : vs.formats) {
      std::printf("    Format #%u: %s\n", fmt.formatIndex,
                  fmt.IsYuy2() ? "YUY2"
                               : (fmt.kind == uvc::VideoFormatKind::kMjpeg ? "MJPEG" : "UNCOMPRESSED"));
      for (const auto& fr : fmt.frames) {
        std::printf("      Frame #%u: %ux%u (default %.2f fps)\n", fr.frameIndex, fr.width,
                    fr.height, fr.DefaultFps());
      }
    }
    for (const auto& alt : vs.altSettings) {
      if (alt.hasEndpoint) {
        const uint32_t bw = static_cast<uint32_t>(alt.endpoint.MaxPacketSize()) *
                            (1u + alt.endpoint.AdditionalTransactions());
        std::printf("    Alt %u: EP 0x%02X, %u x %u = %u B/uframe\n", alt.altSetting,
                    alt.endpoint.address, alt.endpoint.MaxPacketSize(),
                    1u + alt.endpoint.AdditionalTransactions(), bw);
      }
    }
  }

  for (const auto& as : desc.audioStreaming) {
    std::printf("  AS interface %u: alt %u, EP 0x%02X, %uch %ubit, rates=",
                as.interfaceNumber, as.endpointAlt, as.endpoint.address, as.nrChannels,
                as.bitResolution);
    if (as.continuousSampleRate) {
      std::printf("%u..%u Hz", as.sampleRateMinHz, as.sampleRateMaxHz);
    } else {
      for (size_t i = 0; i < as.sampleRatesHz.size(); ++i) {
        std::printf("%s%u", i == 0 ? "" : ",", as.sampleRatesHz[i]);
      }
      std::printf(" Hz");
    }
    std::printf("\n");
  }

  const uvc::VideoSelection vsel = uvc::StreamSelector::SelectVideoStream(desc);
  if (vsel.valid) {
    std::printf("Selected Video: if=%u fmt=%u (%s) frame=%u %ux%u @ %.2f fps\n",
                vsel.interfaceNumber, vsel.formatIndex,
                vsel.isYuy2 ? "YUY2" : "MJPEG", vsel.frameIndex, vsel.width, vsel.height,
                vsel.fps);
  } else {
    std::printf("Selected Video: <none>\n");
  }

  const uvc::AudioSelection asel = uvc::StreamSelector::SelectAudioStream(desc);
  if (asel.valid) {
    std::printf("Selected Audio: if=%u alt=%u ep=0x%02X %uch %ubit @ %u Hz\n",
                asel.interfaceNumber, asel.altSetting, asel.endpointAddress, asel.channels,
                asel.bitResolution, asel.sampleRateHz);
  } else {
    std::printf("Selected Audio: <none>\n");
  }
}

int RunSelfTest() {
  const std::vector<uint8_t> raw = BuildSyntheticDemoConfig();
  uvc::UsbConfigurationDescription desc;
  const uvc::ParseStatus st = uvc::DescriptorParser::Parse(raw.data(), raw.size(), &desc);
  if (st != uvc::ParseStatus::kOk) {
    std::fprintf(stderr, "Self-test parse failed: %d\n", static_cast<int>(st));
    return 1;
  }
  PrintSummary(desc);

  // Quick FrameAssembler throughput benchmark (1000 synthetic 64KB MJPEG frames).
  // 快速拼帧吞吐基准测试（1000 帧 64KB 合成 MJPEG 帧）。
  uvc::FrameAssembler assembler;
  uvc::AssemblerConfig cfg;
  cfg.format = uvc::VideoFrameFormat::kMjpeg;
  cfg.maxFrameBytes = 256 * 1024;
  assembler.Configure(cfg);

  constexpr size_t kFrameSize = 64 * 1024;
  std::vector<uint8_t> packet(2 + kFrameSize, 0x22);
  packet[0] = 2;
  packet[1] = 0x02; // EOF
  packet[2] = 0xFF;
  packet[3] = 0xD8;
  packet[packet.size() - 2] = 0xFF;
  packet[packet.size() - 1] = 0xD9;

  uint64_t emitted = 0;
  auto cb = [](void* ctx, const uint8_t*, size_t, uint32_t, bool) {
    ++(*static_cast<uint64_t*>(ctx));
  };

  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; ++i) {
    packet[1] = static_cast<uint8_t>((i & 1) | 0x02);
    assembler.Feed(packet.data(), packet.size(), &emitted, cb);
  }
  const auto t1 = std::chrono::steady_clock::now();
  const double ms =
      std::chrono::duration<double, std::milli>(t1 - t0).count();
  std::printf("FrameAssembler benchmark: %llu frames in %.2f ms (%.3f ms/frame)\n",
              static_cast<unsigned long long>(emitted), ms,
              emitted > 0 ? ms / static_cast<double>(emitted) : 0.0);
  return emitted == 1000 ? 0 : 1;
}

int RunDump(const char* path) {
  std::ifstream ifs(path, std::ios::binary | std::ios::ate);
  if (!ifs) {
    std::fprintf(stderr, "Failed to open descriptor file: %s\n", path);
    return 1;
  }
  const std::streamsize len = ifs.tellg();
  if (len <= 0) {
    std::fprintf(stderr, "Empty descriptor file: %s\n", path);
    return 1;
  }
  ifs.seekg(0, std::ios::beg);
  std::vector<uint8_t> buf(static_cast<size_t>(len));
  if (!ifs.read(reinterpret_cast<char*>(buf.data()), len)) {
    std::fprintf(stderr, "Failed to read descriptor file: %s\n", path);
    return 1;
  }
  uvc::UsbConfigurationDescription desc;
  const uvc::ParseStatus st = uvc::DescriptorParser::Parse(buf.data(), buf.size(), &desc);
  if (st != uvc::ParseStatus::kOk) {
    std::fprintf(stderr, "Descriptor parse error: %d\n", static_cast<int>(st));
    return 1;
  }
  PrintSummary(desc);
  return 0;
}

#ifdef UVC_PROBE_HAVE_LIBUSB
struct LiveContext {
  uvc::FrameAssembler assembler;
  std::atomic<uint64_t> frames{0};
  std::atomic<uint64_t> bytes{0};
  std::atomic<bool> stop{false};
};

void LIBUSB_CALL OnUsbTransfer(libusb_transfer* xfer) {
  auto* ctx = static_cast<LiveContext*>(xfer->user_data);
  if (ctx->stop.load(std::memory_order_relaxed)) {
    return;
  }
  auto on_frame = [](void* user, const uint8_t*, size_t sz, uint32_t, bool) {
    auto* live = static_cast<LiveContext*>(user);
    live->frames.fetch_add(1, std::memory_order_relaxed);
    live->bytes.fetch_add(sz, std::memory_order_relaxed);
  };
  if (xfer->status == LIBUSB_TRANSFER_COMPLETED) {
    if (xfer->type == LIBUSB_TRANSFER_TYPE_ISOCHRONOUS) {
      for (int i = 0; i < xfer->num_iso_packets; ++i) {
        const auto& pkt = xfer->iso_packet_desc[i];
        if (pkt.status == LIBUSB_TRANSFER_COMPLETED && pkt.actual_length > 0) {
          const uint8_t* ptr = libusb_get_iso_packet_buffer_simple(xfer, static_cast<unsigned>(i));
          ctx->assembler.Feed(ptr, pkt.actual_length, ctx, on_frame);
        }
      }
    } else if (xfer->actual_length > 0) {
      ctx->assembler.Feed(xfer->buffer, static_cast<size_t>(xfer->actual_length), ctx, on_frame);
    }
  }
  if (!ctx->stop.load(std::memory_order_relaxed)) {
    libusb_submit_transfer(xfer);
  }
}

int RunLive(int seconds) {
  libusb_context* usb = nullptr;
  if (libusb_init(&usb) != 0) {
    std::fprintf(stderr, "libusb_init failed\n");
    return 1;
  }
  libusb_device** devs = nullptr;
  const ssize_t count = libusb_get_device_list(usb, &devs);

  libusb_device_handle* handle = nullptr;
  uvc::UsbConfigurationDescription parsed;
  for (ssize_t i = 0; i < count && handle == nullptr; ++i) {
    libusb_device_descriptor ddesc{};
    if (libusb_get_device_descriptor(devs[i], &ddesc) != 0) {
      continue;
    }
    libusb_config_descriptor* cdesc = nullptr;
    if (libusb_get_active_config_descriptor(devs[i], &cdesc) != 0 || cdesc == nullptr) {
      continue;
    }
    bool has_uvc = false;
    for (uint8_t k = 0; k < cdesc->bNumInterfaces; ++k) {
      const auto& alt0 = cdesc->interface[k].altsetting[0];
      if (alt0.bInterfaceClass == uvc::kClassVideo) {
        has_uvc = true;
        break;
      }
    }
    libusb_free_config_descriptor(cdesc);
    if (!has_uvc) {
      continue;
    }
    if (libusb_open(devs[i], &handle) != 0) {
      continue;
    }
    std::vector<uint8_t> raw(4096);
    const int r = libusb_get_descriptor(handle, LIBUSB_DT_CONFIG, 0, raw.data(),
                                        static_cast<int>(raw.size()));
    if (r < 9 || uvc::DescriptorParser::Parse(raw.data(), static_cast<size_t>(r), &parsed) !=
                     uvc::ParseStatus::kOk) {
      libusb_close(handle);
      handle = nullptr;
      continue;
    }
    parsed.hasDeviceDescriptor = true;
    parsed.idVendor = ddesc.idVendor;
    parsed.idProduct = ddesc.idProduct;
  }
  libusb_free_device_list(devs, 1);

  if (handle == nullptr) {
    std::fprintf(stderr, "No accessible UVC device found.\n");
    libusb_exit(usb);
    return 1;
  }

  PrintSummary(parsed);
  const uvc::VideoSelection vsel = uvc::StreamSelector::SelectVideoStream(parsed);
  if (!vsel.valid) {
    std::fprintf(stderr, "No usable video format.\n");
    libusb_close(handle);
    libusb_exit(usb);
    return 1;
  }

#if defined(__linux__)
  libusb_set_auto_detach_kernel_driver(handle, 1);
#endif
  libusb_claim_interface(handle, vsel.interfaceNumber);

  // Probe & Commit negotiation. / Probe & Commit 协商。
  const auto probe = vsel.ToProbeControl(uvc::kStreamControlSizeUvc10);
  uint8_t ctrl_buf[48]{};
  const size_t ctrl_len = uvc::EncodeStreamControl(probe, ctrl_buf, sizeof(ctrl_buf));
  const uint16_t wIndex = vsel.interfaceNumber;
  libusb_control_transfer(handle, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                          static_cast<uint16_t>(uvc::kVsProbeControl << 8), wIndex, ctrl_buf,
                          static_cast<uint16_t>(ctrl_len), 1000);
  const int got = libusb_control_transfer(
      handle, uvc::kUsbReqTypeClassInterfaceIn, uvc::kUvcGetCur,
      static_cast<uint16_t>(uvc::kVsProbeControl << 8), wIndex, ctrl_buf,
      static_cast<uint16_t>(ctrl_len), 1000);
  uvc::StreamControlBlock negotiated = probe;
  if (got >= 26) {
    uvc::DecodeStreamControl(ctrl_buf, static_cast<size_t>(got), &negotiated);
  }
  libusb_control_transfer(handle, uvc::kUsbReqTypeClassInterfaceOut, uvc::kUvcSetCur,
                          static_cast<uint16_t>(uvc::kVsCommitControl << 8), wIndex, ctrl_buf,
                          static_cast<uint16_t>(got >= 26 ? got : static_cast<int>(ctrl_len)),
                          1000);

  const auto* vs_iface = &parsed.videoStreaming[0];
  for (const auto& vs : parsed.videoStreaming) {
    if (vs.interfaceNumber == vsel.interfaceNumber) {
      vs_iface = &vs;
      break;
    }
  }
  const auto alt_sel =
      uvc::StreamSelector::SelectAltSetting(*vs_iface, negotiated.dwMaxPayloadTransferSize);
  if (!alt_sel.valid) {
    std::fprintf(stderr, "No usable streaming alt setting.\n");
    libusb_release_interface(handle, vsel.interfaceNumber);
    libusb_close(handle);
    libusb_exit(usb);
    return 1;
  }
  libusb_set_interface_alt_setting(handle, vsel.interfaceNumber, alt_sel.altSetting);

  LiveContext live;
  uvc::AssemblerConfig acfg;
  acfg.format = vsel.isYuy2 ? uvc::VideoFrameFormat::kYuy2 : uvc::VideoFrameFormat::kMjpeg;
  acfg.maxFrameBytes =
      vsel.maxVideoFrameSize > 0 ? vsel.maxVideoFrameSize : (1920u * 1080u * 2u + 4096u);
  acfg.expectedFrameBytes = vsel.expectedFrameBytes;
  live.assembler.Configure(acfg);

  constexpr int kNumTransfers = 8;
  constexpr int kIsoPackets = 32;
  const size_t pkt_size = alt_sel.bandwidthPerMicroframe;
  const size_t buf_size =
      alt_sel.endpoint.IsIsochronous() ? pkt_size * kIsoPackets : 16384u;

  std::vector<std::vector<uint8_t>> bufs(kNumTransfers, std::vector<uint8_t>(buf_size));
  std::vector<libusb_transfer*> xfers(kNumTransfers, nullptr);
  for (int i = 0; i < kNumTransfers; ++i) {
    if (alt_sel.endpoint.IsIsochronous()) {
      xfers[i] = libusb_alloc_transfer(kIsoPackets);
      libusb_fill_iso_transfer(xfers[i], handle, alt_sel.endpoint.address, bufs[i].data(),
                               static_cast<int>(buf_size), kIsoPackets, OnUsbTransfer, &live,
                               1000);
      libusb_set_iso_packet_lengths(xfers[i], static_cast<unsigned int>(pkt_size));
    } else {
      xfers[i] = libusb_alloc_transfer(0);
      libusb_fill_bulk_transfer(xfers[i], handle, alt_sel.endpoint.address, bufs[i].data(),
                                static_cast<int>(buf_size), OnUsbTransfer, &live, 1000);
    }
    libusb_submit_transfer(xfers[i]);
  }

  const auto start = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() - start < std::chrono::seconds(seconds)) {
    timeval tv{0, 100000};
    libusb_handle_events_timeout(usb, &tv);
  }
  live.stop.store(true);
  for (auto* x : xfers) {
    libusb_cancel_transfer(x);
  }
  for (int i = 0; i < 10; ++i) {
    timeval tv{0, 20000};
    libusb_handle_events_timeout(usb, &tv);
  }
  for (auto* x : xfers) {
    libusb_free_transfer(x);
  }

  const uint64_t total_frames = live.frames.load();
  const uint64_t total_bytes = live.bytes.load();
  std::printf("Live benchmark (%ds): %llu frames (%.2f fps), dropped=%llu, %.2f MB/s\n",
              seconds, static_cast<unsigned long long>(total_frames),
              static_cast<double>(total_frames) / static_cast<double>(seconds),
              static_cast<unsigned long long>(live.assembler.FramesDropped()),
              static_cast<double>(total_bytes) / (1024.0 * 1024.0 * seconds));

  libusb_set_interface_alt_setting(handle, vsel.interfaceNumber, 0);
  libusb_release_interface(handle, vsel.interfaceNumber);
  libusb_close(handle);
  libusb_exit(usb);
  return total_frames > 0 ? 0 : 1;
}
#endif

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    PrintUsage(argv[0]);
    return 1;
  }
  const std::string mode = argv[1];
  if (mode == "--self-test") {
    return RunSelfTest();
  }
  if (mode == "--dump" && argc >= 3) {
    return RunDump(argv[2]);
  }
  if (mode == "--live") {
#ifdef UVC_PROBE_HAVE_LIBUSB
    int seconds = 5;
    if (argc >= 4 && std::string(argv[2]) == "--seconds") {
      seconds = std::max(1, std::atoi(argv[3]));
    }
    return RunLive(seconds);
#else
    std::fprintf(stderr, "uvc-probe-cli was built without libusb-1.0.\n");
    return 1;
#endif
  }
  PrintUsage(argv[0]);
  return 1;
}
