// HarmonyOS NAPI entry point and XComponent surface lifecycle bridge.
// 鸿蒙 NAPI 入口与 XComponent Surface 生命周期桥接。

#include <cstdint>
#include <cstring>
#include <string>

#include <uvc/descriptor_parser.h>
#include <uvc/stream_control.h>
#include <mutex>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include <ace/xcomponent/native_interface_xcomponent.h>
#include <hilog/log.h>
#include <napi/native_api.h>
#include <native_window/external_window.h>

#include "audio_passthrough.h"
#include "codec_capability_probe.h"
#include "frame_slot_pool.h"
#include "pipeline_types.h"
#include "usb_transfer_loop.h"
#include "video_mode_policy.h"
#include "video_renderer.h"

namespace {

constexpr unsigned int kLogDomain = 0xFF00;
constexpr const char* kLogTag = "FoldUvcNapi";

void StopTestPatternLocked();

struct AppNativeEngine {
  std::mutex lifecycleMutex;
  std::thread testPatternThread;
  std::atomic<bool> testPatternRunning{false};
  OHNativeWindow* window = nullptr;
  uint32_t surfaceWidth = 0;
  uint32_t surfaceHeight = 0;

  monitor::PipelineControls controls;
  monitor::PipelineStats stats;
  monitor::FrameSlotPool pool;
  monitor::VideoRenderer renderer;
  monitor::AudioPassthrough audio;
  monitor::UsbTransferLoop usbLoop;
};

AppNativeEngine g_engine;

void OnSurfaceCreatedCB(OH_NativeXComponent* component, void* window) {
  auto* native_win = static_cast<OHNativeWindow*>(window);
  uint64_t w = 0;
  uint64_t h = 0;
  OH_NativeXComponent_GetXComponentSize(component, window, &w, &h);

  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  if (g_engine.window != nullptr) {
    g_engine.renderer.Stop();
    OH_NativeWindow_NativeObjectUnreference(g_engine.window);
    g_engine.window = nullptr;
  }
  if (native_win != nullptr) {
    OH_NativeWindow_NativeObjectReference(native_win);
    g_engine.window = native_win;
    g_engine.surfaceWidth = static_cast<uint32_t>(w);
    g_engine.surfaceHeight = static_cast<uint32_t>(h);
    g_engine.renderer.OnSurfaceResized(g_engine.surfaceWidth, g_engine.surfaceHeight);
    if (g_engine.usbLoop.IsRunning()) {
      g_engine.renderer.Start(g_engine.window, &g_engine.pool,
                              &g_engine.controls, &g_engine.stats);
    }
  }
}

void OnSurfaceChangedCB(OH_NativeXComponent* component, void* window) {
  uint64_t w = 0;
  uint64_t h = 0;
  OH_NativeXComponent_GetXComponentSize(component, window, &w, &h);
  g_engine.surfaceWidth = static_cast<uint32_t>(w);
  g_engine.surfaceHeight = static_cast<uint32_t>(h);
  g_engine.renderer.OnSurfaceResized(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
}

void OnSurfaceDestroyedCB(OH_NativeXComponent* /*component*/, void* /*window*/) {
  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  g_engine.renderer.Stop();
  if (g_engine.window != nullptr) {
    OH_NativeWindow_NativeObjectUnreference(g_engine.window);
    g_engine.window = nullptr;
  }
}

void OnDispatchTouchEventCB(OH_NativeXComponent* /*component*/, void* /*window*/) {}

OH_NativeXComponent_Callback g_xcomponent_cb = {
    OnSurfaceCreatedCB,
    OnSurfaceChangedCB,
    OnSurfaceDestroyedCB,
    OnDispatchTouchEventCB,
};

// startSession(usbFd: number, busNum: number, devNum: number,
//              rawConfigDescriptor: ArrayBuffer, pushMode: boolean): boolean
napi_value NapiStartSession(napi_env env, napi_callback_info info) {
  size_t argc = 5;
  napi_value args[5]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

  napi_value ret;
  if (argc < 5) {
    napi_get_boolean(env, false, &ret);
    return ret;
  }

  int32_t usb_fd = -1;
  napi_get_value_int32(env, args[0], &usb_fd);
  // Device address for the USB DDK device id: (busNum << 32) | devNum.
  // USB DDK 设备 ID 的地址组成：(busNum << 32) | devNum。
  uint32_t bus_num = 0;
  uint32_t dev_num = 0;
  napi_get_value_uint32(env, args[1], &bus_num);
  napi_get_value_uint32(env, args[2], &dev_num);
  const uint64_t ddk_device_id = (static_cast<uint64_t>(bus_num) << 32) |
                                 static_cast<uint64_t>(dev_num);
  bool push_mode = false;
  napi_get_value_bool(env, args[4], &push_mode);

  void* buf_data = nullptr;
  size_t buf_len = 0;
  if (napi_get_arraybuffer_info(env, args[3], &buf_data, &buf_len) != napi_ok ||
      buf_data == nullptr || buf_len < 9) {
    napi_get_boolean(env, false, &ret);
    return ret;
  }

  std::vector<uint8_t> raw_desc(static_cast<const uint8_t*>(buf_data),
                                static_cast<const uint8_t*>(buf_data) + buf_len);

  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  g_engine.usbLoop.Stop();
  g_engine.renderer.Stop();

  g_engine.stats.framesCaptured.store(0);
  g_engine.stats.framesDropped.store(0);
  g_engine.stats.framesRendered.store(0);
  g_engine.stats.audioBytesReceived.store(0);
  g_engine.stats.audioBytesOverflowed.store(0);

  const bool usb_ok = g_engine.usbLoop.Start(
      usb_fd, ddk_device_id, push_mode, raw_desc, &g_engine.pool, &g_engine.renderer, &g_engine.audio,
      &g_engine.controls, &g_engine.stats);
  if (usb_ok && g_engine.window != nullptr) {
    g_engine.renderer.OnSurfaceResized(g_engine.surfaceWidth, g_engine.surfaceHeight);
    g_engine.renderer.Start(g_engine.window, &g_engine.pool,
                            &g_engine.controls, &g_engine.stats);
  }
  napi_get_boolean(env, usb_ok, &ret);
  return ret;
}

napi_value NapiStopSession(napi_env env, napi_callback_info /*info*/) {
  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  g_engine.usbLoop.Stop();
  g_engine.renderer.Stop();
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiSetAspectMode(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  if (argc >= 1) {
    int32_t mode = 0;
    napi_get_value_int32(env, args[0], &mode);
    g_engine.controls.aspectMode.store(mode, std::memory_order_relaxed);
  }
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiSetPseudoHdr(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  if (argc >= 1) {
    double val = 0.0;
    napi_get_value_double(env, args[0], &val);
    g_engine.controls.pseudoHdrStrength.store(static_cast<float>(val),
                                              std::memory_order_relaxed);
  }
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiSetCrtScanline(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  if (argc >= 1) {
    double val = 0.0;
    napi_get_value_double(env, args[0], &val);
    g_engine.controls.crtScanlineIntensity.store(static_cast<float>(val),
                                                 std::memory_order_relaxed);
  }
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiSetMuted(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  if (argc >= 1) {
    bool muted = false;
    napi_get_value_bool(env, args[0], &muted);
    g_engine.controls.muted.store(muted, std::memory_order_relaxed);
  }
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiSetVolume(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  if (argc >= 1) {
    double vol = 1.0;
    napi_get_value_double(env, args[0], &vol);
    g_engine.controls.volume.store(static_cast<float>(vol), std::memory_order_relaxed);
  }
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiPrepareSession(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  napi_value obj;
  napi_create_object(env, &obj);
  void* buf_data = nullptr;
  size_t buf_len = 0;
  if (argc < 1 ||
      napi_get_arraybuffer_info(env, args[0], &buf_data, &buf_len) != napi_ok ||
      buf_data == nullptr || buf_len < 9) {
    napi_value f;
    napi_get_boolean(env, false, &f);
    napi_set_named_property(env, obj, "ok", f);
    return obj;
  }
  std::vector<uint8_t> raw(static_cast<const uint8_t*>(buf_data),
                           static_cast<const uint8_t*>(buf_data) + buf_len);
  // Resync past an 18-byte device descriptor prefix, same as the USB loop.
  // 与 USB 循环一致：跳过 18 字节设备描述符前缀。
  size_t desc_off = 0;
  if (raw.size() >= 20 && raw[0] == 18 && raw[1] == 0x01 && raw[18] == 9 && raw[19] == 0x02) {
    desc_off = 18;
  }
  uvc::UsbConfigurationDescription parsed;
  const uvc::ParseStatus ps =
      uvc::DescriptorParser::Parse(raw.data() + desc_off, raw.size() - desc_off, &parsed);
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "prepareSession len=%{public}d parse=%{public}d bcdUSB=%{public}x",
               static_cast<int>(raw.size()), static_cast<int>(ps),
               raw.size() >= 4 ? (static_cast<unsigned>(raw[2]) |
                                   (static_cast<unsigned>(raw[3]) << 8)) : 0u);
  if (ps != uvc::ParseStatus::kOk) {
    napi_value f;
    napi_get_boolean(env, false, &f);
    napi_set_named_property(env, obj, "ok", f);
    return obj;
  }
  for (const auto& vs : parsed.videoStreaming) {
    for (const auto& fmt : vs.formats) {
      char guid_hex[3 * 16 + 1] = {0};
      static const char* kHex = "0123456789abcdef";
      for (size_t gi = 0; gi < fmt.guid.size(); ++gi) {
        guid_hex[gi * 3] = kHex[(fmt.guid[gi] >> 4) & 0x0F];
        guid_hex[gi * 3 + 1] = kHex[fmt.guid[gi] & 0x0F];
        guid_hex[gi * 3 + 2] = (gi + 1 == fmt.guid.size()) ? '\0' : ' ';
      }
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                   "fmt idx=%{public}d kind=%{public}d yuy2=%{public}d frames=%{public}d "
                   "guid=[%{public}s]",
                   static_cast<int>(fmt.formatIndex), static_cast<int>(fmt.kind),
                   fmt.IsYuy2() ? 1 : 0, static_cast<int>(fmt.frames.size()), guid_hex);
      for (const auto& fr : fmt.frames) {
        std::string interval_list;
        for (size_t i = 0; i < fr.intervals.discrete100ns.size(); ++i) {
          if (i != 0) {
            interval_list += ',';
          }
          interval_list += std::to_string(fr.intervals.discrete100ns[i]);
        }
        OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
                     "  frame idx=%{public}d %{public}ux%{public}u max=%{public}u "
                     "defaultInterval=%{public}u fps=%{public}.1f intervals=[%{public}s]",
                     static_cast<int>(fr.frameIndex), static_cast<unsigned>(fr.width),
                     static_cast<unsigned>(fr.height),
                     static_cast<unsigned>(fr.maxVideoFrameBufferSize),
                     static_cast<unsigned>(fr.defaultInterval100ns), fr.DefaultFps(),
                     interval_list.c_str());
      }
    }
  }
  const uvc::VideoSelection sel =
      uvc::StreamSelector::SelectVideoStream(parsed, monitor::PreferredVideoMode());
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag,
               "prepareSession select valid=%{public}d iface=%{public}u %{public}ux%{public}u "
               "yuy2=%{public}d fps=%{public}.1f interval=%{public}u",
               sel.valid ? 1 : 0, static_cast<unsigned>(sel.interfaceNumber),
               static_cast<unsigned>(sel.width), static_cast<unsigned>(sel.height),
               sel.isYuy2 ? 1 : 0, sel.fps,
               static_cast<unsigned>(sel.frameInterval100ns));
  napi_value okv;
  napi_get_boolean(env, sel.valid, &okv);
  napi_set_named_property(env, obj, "ok", okv);
  napi_value ifacev;
  napi_create_uint32(env, sel.interfaceNumber, &ifacev);
  napi_set_named_property(env, obj, "interfaceNumber", ifacev);
  const uvc::StreamControlBlock probe = sel.ToProbeControl(uvc::kStreamControlSizeUvc10);
  uint8_t ctrl[48]{};
  const size_t ctrl_len = uvc::EncodeStreamControl(probe, ctrl, sizeof(ctrl));
  void* out = nullptr;
  napi_value ab;
  napi_create_arraybuffer(env, ctrl_len, &out, &ab);
  if (out != nullptr) {
    std::memcpy(out, ctrl, ctrl_len);
  }
  napi_set_named_property(env, obj, "probeData", ab);
  return obj;
}

napi_value NapiPushStreamReset(napi_env env, napi_callback_info /*info*/) {
  g_engine.usbLoop.ResetPushStream();
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

napi_value NapiPushVideoBytes(napi_env env, napi_callback_info info) {
  size_t argc = 1;
  napi_value args[1]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  napi_value ret;
  if (argc < 1) {
    napi_get_boolean(env, false, &ret);
    return ret;
  }
  void* data = nullptr;
  size_t len = 0;
  bool ok = false;
  if (napi_get_arraybuffer_info(env, args[0], &data, &len) == napi_ok && data != nullptr &&
      len > 0) {
    ok = g_engine.usbLoop.PushVideoBytes(static_cast<const uint8_t*>(data), len);
  }
  napi_get_boolean(env, ok, &ret);
  return ret;
}

namespace {
int64_t NowSteadyNanosLocal() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}
}  // namespace

void StopTestPatternLocked() {
  g_engine.testPatternRunning.store(false, std::memory_order_release);
  if (g_engine.testPatternThread.joinable()) {
    g_engine.testPatternThread.join();
  }
}

// Synthetic YUY2 color-bar source used to validate the EGL/GLES pipeline on
// devices where USB transfer is blocked by the platform.
// 合成 YUY2 彩条源，用于在 USB 传输被平台限制的设备上验证 EGL/GLES 管线。
napi_value NapiStartTestPattern(napi_env env, napi_callback_info info) {
  size_t argc = 2;
  napi_value args[2]{};
  napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
  int32_t width = 640;
  int32_t height = 360;
  if (argc >= 1) {
    napi_get_value_int32(env, args[0], &width);
  }
  if (argc >= 2) {
    napi_get_value_int32(env, args[1], &height);
  }
  if (width < 16 || height < 16 || width > 4096 || height > 4096) {
    napi_value f;
    napi_get_boolean(env, false, &f);
    return f;
  }
  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  StopTestPatternLocked();
  g_engine.pool.Allocate(static_cast<size_t>(width) * height * 2u + 64u);
  g_engine.stats.width.store(static_cast<uint32_t>(width), std::memory_order_relaxed);
  g_engine.stats.height.store(static_cast<uint32_t>(height), std::memory_order_relaxed);
  g_engine.stats.isYuy2.store(true, std::memory_order_relaxed);
  if (g_engine.window != nullptr) {
    g_engine.renderer.OnSurfaceResized(g_engine.surfaceWidth, g_engine.surfaceHeight);
    g_engine.renderer.Start(g_engine.window, &g_engine.pool, &g_engine.controls,
                            &g_engine.stats);
  }
  g_engine.testPatternRunning.store(true, std::memory_order_release);
  g_engine.testPatternThread = std::thread([width, height]() {
    std::vector<uint8_t> frame(static_cast<size_t>(width) * height * 2u);
    const uint8_t bars[8][3] = {{235, 128, 128}, {210, 16, 146}, {170, 166, 16},
                                {145, 54, 34},  {106, 202, 222}, {81, 90, 240},
                                {41, 240, 110}, {16, 128, 128}};
    uint32_t tick = 0;
    while (g_engine.testPatternRunning.load(std::memory_order_acquire)) {
      const int shift = static_cast<int>(tick % static_cast<uint32_t>(width));
      for (int y = 0; y < height; ++y) {
        uint8_t* row = frame.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 2u;
        for (int x = 0; x < width; x += 2) {
          const int bar = ((x + shift) * 8 / width) % 8;
          const uint8_t yy = static_cast<uint8_t>(bars[bar][0] * 235 / 255);
          const uint8_t u = bars[bar][1];
          const uint8_t v = bars[bar][2];
          row[x * 2] = yy;
          row[x * 2 + 1] = u;
          row[x * 2 + 2] = yy;
          row[x * 2 + 3] = v;
        }
      }
      g_engine.pool.PublishCopy(frame.data(), frame.size(), static_cast<uint32_t>(width),
                                static_cast<uint32_t>(height),
                                uvc::VideoFormatKind::kUncompressed, NowSteadyNanosLocal());
      g_engine.stats.framesCaptured.fetch_add(1, std::memory_order_relaxed);
      g_engine.renderer.NotifyNewFrame();
      ++tick;
      std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
  });
  napi_value t;
  napi_get_boolean(env, true, &t);
  return t;
}

napi_value NapiStopTestPattern(napi_env env, napi_callback_info /*info*/) {
  std::lock_guard<std::mutex> lock(g_engine.lifecycleMutex);
  StopTestPatternLocked();
  napi_value undef;
  napi_get_undefined(env, &undef);
  return undef;
}

void SetInt64Prop(napi_env env, napi_value obj, const char* key, int64_t val) {
  napi_value v;
  napi_create_int64(env, val, &v);
  napi_set_named_property(env, obj, key, v);
}

void SetBoolProp(napi_env env, napi_value obj, const char* key, bool val) {
  napi_value v;
  napi_get_boolean(env, val, &v);
  napi_set_named_property(env, obj, key, v);
}

void SetInt32Prop(napi_env env, napi_value obj, const char* key, int32_t val) {
  napi_value v;
  napi_create_int32(env, val, &v);
  napi_set_named_property(env, obj, key, v);
}

void SetStringProp(napi_env env, napi_value obj, const char* key, const std::string& val) {
  napi_value v;
  napi_create_string_utf8(env, val.c_str(), val.size(), &v);
  napi_set_named_property(env, obj, key, v);
}

// probeCodecCapability(): reports whether the platform exposes a hardware
// MJPEG/H.264 decoder and which sizes/frame rates it covers.
// 探测平台是否提供 MJPEG/H.264 硬件解码器及其分辨率/帧率能力。
napi_value NapiProbeCodecCapability(napi_env env, napi_callback_info /*info*/) {
  const monitor::CodecCapabilityInfo info = monitor::ProbeCodecCapabilities();
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "codec probe: %{public}s",
               monitor::FormatCodecCapabilities(info).c_str());

  napi_value obj;
  napi_create_object(env, &obj);
  SetBoolProp(env, obj, "mjpegSupported", info.mjpegSupported);
  SetBoolProp(env, obj, "mjpegHardware", info.mjpegHardware);
  SetStringProp(env, obj, "mjpegName", info.mjpegName);
  SetBoolProp(env, obj, "mjpeg1080p60", info.mjpeg1080p60);
  SetInt32Prop(env, obj, "mjpegMinWidth", info.mjpegMinWidth);
  SetInt32Prop(env, obj, "mjpegMaxWidth", info.mjpegMaxWidth);
  SetInt32Prop(env, obj, "mjpegMinHeight", info.mjpegMinHeight);
  SetInt32Prop(env, obj, "mjpegMaxHeight", info.mjpegMaxHeight);
  SetStringProp(env, obj, "mjpegNativeBufferFormats", info.mjpegNativeBufferFormats);
  SetBoolProp(env, obj, "h264Supported", info.h264Supported);
  SetBoolProp(env, obj, "h264Hardware", info.h264Hardware);
  SetStringProp(env, obj, "h264Name", info.h264Name);
  SetBoolProp(env, obj, "h264HighProfile", info.h264HighProfile);
  SetBoolProp(env, obj, "h2641080p60", info.h2641080p60);
  SetInt32Prop(env, obj, "videoDecoderCount", info.videoDecoderCount);
  SetStringProp(env, obj, "videoDecoderList", info.videoDecoderList);
  return obj;
}

napi_value NapiGetStats(napi_env env, napi_callback_info /*info*/) {
  napi_value obj;
  napi_create_object(env, &obj);
  SetInt64Prop(env, obj, "framesCaptured",
               static_cast<int64_t>(g_engine.stats.framesCaptured.load(std::memory_order_relaxed)));
  SetInt64Prop(env, obj, "framesDropped",
               static_cast<int64_t>(g_engine.stats.framesDropped.load(std::memory_order_relaxed)));
  SetInt64Prop(env, obj, "framesRendered",
               static_cast<int64_t>(g_engine.stats.framesRendered.load(std::memory_order_relaxed)));
  SetInt64Prop(env, obj, "width",
               static_cast<int64_t>(g_engine.stats.width.load(std::memory_order_relaxed)));
  SetInt64Prop(env, obj, "height",
               static_cast<int64_t>(g_engine.stats.height.load(std::memory_order_relaxed)));
  SetInt64Prop(env, obj, "lastLatencyUs",
               g_engine.stats.lastLatencyUs.load(std::memory_order_relaxed));
  napi_value is_yuy2;
  napi_get_boolean(env, g_engine.stats.isYuy2.load(std::memory_order_relaxed), &is_yuy2);
  napi_set_named_property(env, obj, "isYuy2", is_yuy2);
  return obj;
}

EXTERN_C_START
static napi_value Init(napi_env env, napi_value exports) {
  napi_property_descriptor desc[] = {
      {"startSession", nullptr, NapiStartSession, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"stopSession", nullptr, NapiStopSession, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"startTestPattern", nullptr, NapiStartTestPattern, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"stopTestPattern", nullptr, NapiStopTestPattern, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"prepareSession", nullptr, NapiPrepareSession, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"pushVideoBytes", nullptr, NapiPushVideoBytes, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"pushStreamReset", nullptr, NapiPushStreamReset, nullptr, nullptr, nullptr, napi_default,
       nullptr},
      {"setAspectMode", nullptr, NapiSetAspectMode, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"setPseudoHdr", nullptr, NapiSetPseudoHdr, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"setCrtScanline", nullptr, NapiSetCrtScanline, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"setMuted", nullptr, NapiSetMuted, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"setVolume", nullptr, NapiSetVolume, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"getStats", nullptr, NapiGetStats, nullptr, nullptr, nullptr, napi_default, nullptr},
      {"probeCodecCapability", nullptr, NapiProbeCodecCapability, nullptr, nullptr, nullptr,
       napi_default, nullptr},
  };
  napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);

  // Log decoder capability once at load time so bring-up diagnostics are
  // available without any UI interaction.
  // 模块加载时记录一次解码能力，便于无 UI 交互的真机诊断。
  OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "codec probe: %{public}s",
               monitor::FormatCodecCapabilities(monitor::ProbeCodecCapabilities()).c_str());

  // Bind XComponent native surface callbacks if ArkTS loaded via XComponent libraryname.
  // 若经 XComponent libraryname 加载本动态库，绑定原生 Surface 回调。
  napi_value export_instance = nullptr;
  if (napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &export_instance) ==
          napi_ok &&
      export_instance != nullptr) {
    OH_NativeXComponent* xcomp = nullptr;
    if (napi_unwrap(env, export_instance, reinterpret_cast<void**>(&xcomp)) == napi_ok &&
        xcomp != nullptr) {
      OH_NativeXComponent_RegisterCallback(xcomp, &g_xcomponent_cb);
      OH_LOG_Print(LOG_APP, LOG_INFO, kLogDomain, kLogTag, "XComponent callback registered");
    }
  }
  return exports;
}
EXTERN_C_END

// napi_module layout (napi/native_node_api.h):
// nm_version, nm_flags, nm_filename, nm_register_func, nm_modname,
// nm_priv, reserved[4]. Exactly one initializer per member — an extra
// nullptr shifts the register function into the filename slot.
// napi_module 结构布局（napi/native_node_api.h）：
// nm_version、nm_flags、nm_filename、nm_register_func、nm_modname、
// nm_priv、reserved[4]。每个成员恰好一个初始化值 —— 多写 nullptr
// 会把注册函数挤进文件名字段。
static napi_module g_module = {
    1,                  // nm_version
    0,                  // nm_flags
    nullptr,            // nm_filename
    Init,               // nm_register_func
    "fold_uvc_monitor", // nm_modname
    nullptr,            // nm_priv
    {0},                // reserved
};

extern "C" __attribute__((constructor)) void RegisterFoldUvcMonitorModule(void) {
  napi_module_register(&g_module);
}

}  // namespace
