// UVC/UAC configuration descriptor parser implementation.
// UVC/UAC 配置描述符解析器实现。

#include "uvc/descriptor_parser.h"

#include <algorithm>
#include <map>

namespace uvc {
namespace {

// Skips the 9-byte standard configuration header, then walks the descriptor
// chain: every descriptor starts with (bLength, bDescriptorType); a walk error
// (bLength < 2) is malformed data, a chain crossing the buffer end is a
// truncated input.
// 跳过 9 字节标准配置头后遍历描述符链：每个描述符以 (bLength, bDescriptorType)
// 开始；遍历错误（bLength < 2）视为非法数据，越过缓冲区结尾则视为输入被截断。
ParseStatus Walk(const uint8_t* config_data, size_t config_length,
                 UsbConfigurationDescription* out) {
  const uint16_t total_length = ReadLE16(config_data + 2);
  out->configTotalLength = total_length;
  if (total_length > config_length) {
    return ParseStatus::kTruncated;
  }
  const size_t limit = total_length;

  // Current interface context while walking. / 遍历过程中的当前接口上下文。
  uint8_t current_interface = 0;
  uint8_t current_alt = 0;
  uint8_t current_class = 0;
  uint8_t current_subclass = 0;

  // interfaceNumber -> index into out->videoStreaming / audioStreaming.
  // 接口编号 -> videoStreaming / audioStreaming 向量中的下标。
  std::map<uint8_t, size_t> vs_index;
  std::map<uint8_t, size_t> as_index;
  uint8_t last_vs_interface = 0xFF; // Per-VS-interface format counter. / 每个 VS 接口内的格式计数。

  size_t i = config_data[0]; // Skip the configuration header. / 跳过配置描述符头。
  while (i + 2 <= limit) {
    const uint8_t b_length = config_data[i];
    if (b_length < 2) {
      return ParseStatus::kMalformed;
    }
    if (i + b_length > limit) {
      return ParseStatus::kTruncated;
    }
    const uint8_t type = config_data[i + 1];
    const uint8_t* d = config_data + i;

    switch (type) {
      case kDescInterface: {
        if (b_length < 9) {
          return ParseStatus::kMalformed;
        }
        current_interface = d[2];
        current_alt = d[3];
        current_class = d[5];
        current_subclass = d[6];
        if (current_class == kClassVideo && current_subclass == kSubclassVideoControl) {
          out->hasVideoControl = true;
          out->videoControlInterface = current_interface;
        } else if (current_class == kClassAudio && current_subclass == kSubclassAudioControl) {
          out->hasAudioControl = true;
        } else if (current_class == kClassVideo && current_subclass == kSubclassVideoStreaming) {
          if (vs_index.find(current_interface) == vs_index.end()) {
            VideoStreamingInterface vs;
            vs.interfaceNumber = current_interface;
            out->videoStreaming.push_back(std::move(vs));
            vs_index.emplace(current_interface, out->videoStreaming.size() - 1);
          }
          if (current_interface != last_vs_interface) {
            // Format ordinals restart for each new VS interface.
            // 每进入新的 VS 接口，格式序号重新计数。
            last_vs_interface = current_interface;
          }
        } else if (current_class == kClassAudio && current_subclass == kSubclassAudioStreaming) {
          if (as_index.find(current_interface) == as_index.end()) {
            AudioStreamingInterface as;
            as.interfaceNumber = current_interface;
            out->audioStreaming.push_back(std::move(as));
            as_index.emplace(current_interface, out->audioStreaming.size() - 1);
          }
        }
        break;
      }
      case kDescEndpoint: {
        if (b_length < 7) {
          return ParseStatus::kMalformed;
        }
        UsbEndpointInfo ep;
        ep.address = d[2];
        ep.attributes = d[3];
        ep.rawMaxPacketSize = ReadLE16(d + 4);
        ep.interval = d[6];

        if (current_class == kClassVideo && current_subclass == kSubclassVideoStreaming) {
          auto it = vs_index.find(current_interface);
          if (it != vs_index.end()) {
            VideoStreamingInterface& vs = out->videoStreaming[it->second];
            // Reuse the alt entry created by the interface descriptor when
            // present; otherwise append one.
            // 若接口描述符已建过该备用设置条目则复用，否则追加。
            VsAltSetting* alt_entry = nullptr;
            for (auto& a : vs.altSettings) {
              if (a.altSetting == current_alt) {
                alt_entry = &a;
                break;
              }
            }
            if (alt_entry == nullptr) {
              vs.altSettings.emplace_back();
              alt_entry = &vs.altSettings.back();
              alt_entry->altSetting = current_alt;
            }
            alt_entry->hasEndpoint = true;
            alt_entry->endpoint = ep;
          }
        } else if (current_class == kClassAudio && current_subclass == kSubclassAudioStreaming) {
          auto it = as_index.find(current_interface);
          if (it != as_index.end() && current_alt > 0) {
            // UAC carries the data endpoint on alt settings >= 1.
            // UAC 的数据端点位于备用设置 >= 1。
            AudioStreamingInterface& as = out->audioStreaming[it->second];
            as.hasEndpoint = true;
            as.endpointAlt = current_alt;
            as.endpoint = ep;
          }
        }
        break;
      }
      case kDescCsInterface: {
        if (b_length < 3) {
          return ParseStatus::kMalformed;
        }
        const uint8_t subtype = d[2];
        const bool in_vc =
            current_class == kClassVideo && current_subclass == kSubclassVideoControl;
        const bool in_vs =
            current_class == kClassVideo && current_subclass == kSubclassVideoStreaming;
        const bool in_as =
            current_class == kClassAudio && current_subclass == kSubclassAudioStreaming;

        if (in_vc) {
          if (subtype == kVcHeader && b_length >= 13) {
            // VC_HEADER: ... dwClockFrequency at offset 7 ...
            // VC_HEADER：…… 偏移 7 为 dwClockFrequency……
            out->videoControlClockHz = ReadLE32(d + 7);
          }
        } else if (in_vs) {
          auto it = vs_index.find(current_interface);
          if (it == vs_index.end()) {
            break;
          }
          VideoStreamingInterface& vs = out->videoStreaming[it->second];
          switch (subtype) {
            case kVsInputHeader: {
              if (b_length < 13) {
                return ParseStatus::kTruncated;
              }
              // bEndpointAddress at offset 6, bTerminalLink at offset 8.
              // 偏移 6 为 bEndpointAddress，偏移 8 为 bTerminalLink。
              vs.hasInputHeader = true;
              vs.inputHeaderEndpointAddress = d[6];
              vs.terminalLink = d[8];
              break;
            }
            case kVsFormatUncompressed: {
              if (b_length < 27) {
                return ParseStatus::kTruncated;
              }
              VideoFormatDesc fmt;
              fmt.kind = VideoFormatKind::kUncompressed;
              // bFormatIndex is the descriptor field at offset 3, which is
              // NOT necessarily the ordinal position inside the interface.
              // bFormatIndex 是描述符偏移 3 的字段，不一定等于接口内的出现顺序。
              fmt.formatIndex = d[3];
              // VS_FORMAT_UNCOMPRESSED: guidFormat spans offsets 5..20
              // (bLength, bDescriptorType, bDescriptorSubtype, bFormatIndex,
              // bNumFrameDescriptors precede it).
              // 未压缩格式描述符：guidFormat 位于偏移 5..20（其前依次为
              // bLength、bDescriptorType、bDescriptorSubtype、bFormatIndex、
              // bNumFrameDescriptors）。
              std::copy(d + 5, d + 21, fmt.guid.begin());
              vs.formats.push_back(std::move(fmt));
              break;
            }
            case kVsFormatMjpeg: {
              if (b_length < 9) {
                return ParseStatus::kTruncated;
              }
              VideoFormatDesc fmt;
              fmt.kind = VideoFormatKind::kMjpeg;
              fmt.formatIndex = d[3];
              vs.formats.push_back(std::move(fmt));
              break;
            }
            case kVsFrameUncompressed:
            case kVsFrameMjpeg: {
              // Both frame descriptors share the same layout:
              // bFrameIndex(3), bmCapabilities(4), wWidth(5), wHeight(7),
              // dwMinBitRate(9), dwMaxBitRate(13), dwMaxVideoFrameBufferSize(17),
              // dwDefaultFrameInterval(21), bFrameIntervalType(25),
              // adwFrameInterval(26..).
              // 两种帧描述符布局相同：bFrameIndex(3)、bmCapabilities(4)、wWidth(5)、
              // wHeight(7)、dwMinBitRate(9)、dwMaxBitRate(13)、
              // dwMaxVideoFrameBufferSize(17)、dwDefaultFrameInterval(21)、
              // bFrameIntervalType(25)、adwFrameInterval(26..)。
              if (vs.formats.empty()) {
                break; // Frame without a preceding format descriptor. / 帧描述符缺少前置格式描述符。
              }
              if (b_length < 26) {
                return ParseStatus::kTruncated;
              }
              VideoFrameDesc frame;
              frame.frameIndex = d[3];
              frame.width = ReadLE16(d + 5);
              frame.height = ReadLE16(d + 7);
              frame.maxVideoFrameBufferSize = ReadLE32(d + 17);
              frame.defaultInterval100ns = ReadLE32(d + 21);
              const uint8_t interval_type = d[25];
              const size_t interval_bytes =
                  interval_type == 0 ? 12u : static_cast<size_t>(interval_type) * 4u;
              if (b_length < 26 + interval_bytes) {
                return ParseStatus::kTruncated;
              }
              if (interval_type == 0) {
                // Continuous: (min, max, step) triple.
                // 连续帧率：(min, max, step) 三元组。
                frame.intervals.continuous = true;
                frame.intervals.min100ns = ReadLE32(d + 26);
                frame.intervals.max100ns = ReadLE32(d + 30);
                frame.intervals.step100ns = ReadLE32(d + 34);
              } else {
                frame.intervals.discrete100ns.reserve(interval_type);
                for (uint8_t k = 0; k < interval_type; ++k) {
                  frame.intervals.discrete100ns.push_back(ReadLE32(d + 26 + 4u * k));
                }
              }
              vs.formats.back().frames.push_back(std::move(frame));
              break;
            }
            default:
              break; // Still image / extension descriptors are ignored. / 忽略静态图像/扩展描述符。
          }
        } else if (in_as) {
          auto it = as_index.find(current_interface);
          if (it == as_index.end()) {
            break;
          }
          AudioStreamingInterface& as = out->audioStreaming[it->second];
          if (subtype == kAsGeneral) {
            if (b_length < 7) {
              return ParseStatus::kTruncated;
            }
            // bTerminalLink at offset 3, wFormatTag at offset 5.
            // 偏移 3 为 bTerminalLink，偏移 5 为 wFormatTag。
            as.hasGeneral = true;
            as.terminalLink = d[3];
            as.formatTag = ReadLE16(d + 5);
          } else if (subtype == kAsFormatType) {
            if (b_length < 8) {
              return ParseStatus::kTruncated;
            }
            // UAC 1.0 Type I: bFormatType(3)==1, bNrChannels(4),
            // bSubframeSize(5), bBitResolution(6), bSamFreqType(7),
            // tSamFreq(8..) as 3-byte little-endian Hz values.
            // UAC 1.0 Type I：bFormatType(3)==1、bNrChannels(4)、bSubframeSize(5)、
            // bBitResolution(6)、bSamFreqType(7)、tSamFreq(8..) 为 3 字节小端 Hz。
            if (d[3] == kAsFormatTypeI) {
              as.nrChannels = d[4];
              as.subframeSize = d[5];
              as.bitResolution = d[6];
              const uint8_t freq_type = d[7];
              const size_t freq_bytes =
                  freq_type == 0 ? 6u : static_cast<size_t>(freq_type) * 3u;
              if (b_length < 8 + freq_bytes) {
                return ParseStatus::kTruncated;
              }
              if (freq_type == 0) {
                as.continuousSampleRate = true;
                as.sampleRateMinHz = ReadLE24(d + 8);
                as.sampleRateMaxHz = ReadLE24(d + 11);
              } else {
                as.sampleRatesHz.reserve(freq_type);
                for (uint8_t k = 0; k < freq_type; ++k) {
                  as.sampleRatesHz.push_back(ReadLE24(d + 8 + 3u * k));
                }
              }
            }
          }
        }
        break;
      }
      default:
        // IAD, string, CS_ENDPOINT, unknown: skipped (IAD grouping is
        // implied by the interface class/subclass chain).
        // IAD、字符串、CS_ENDPOINT、未知描述符：跳过（IAD 分组信息已由接口
        // 类/子类链体现）。
        break;
    }
    i += b_length;
  }
  return i == limit ? ParseStatus::kOk : ParseStatus::kTruncated;
}

}  // namespace

std::string GuidToString(const std::array<uint8_t, 16>& guid) {
  static const char* kHex = "0123456789abcdef";
  std::string s;
  s.reserve(36);
  // Microsoft GUID text form: the first three fields (Data1:4, Data2:2,
  // Data3:2) are little-endian words in binary form, so their text form is
  // the byte sequence printed in reverse; Data4 (8 bytes, including the
  // trailing 00AA00389B71 family suffix) is printed in order. This is the
  // canonical spelling used by DirectShow/UVC ("32595559-0000-0010-...").
  // 微软 GUID 文本形式：前三个字段（Data1:4、Data2:2、Data3:2）在二进制中
  // 是小端字，因此其文本形式需按字节反序输出；Data4（8 字节，含
  // 00AA00389B71 后缀）按原序输出。这是 DirectShow/UVC 采用的规范写法
  // （"32595559-0000-0010-..."）。
  auto append = [&s](const std::array<uint8_t, 16>& g, size_t from, size_t count) {
    for (size_t k = 0; k < count; ++k) {
      const uint8_t b = g[from + k];
      s.push_back(kHex[(b >> 4) & 0x0F]);
      s.push_back(kHex[b & 0x0F]);
    }
  };
  // Data1 (LE). / 字段 1（小端）。
  const uint8_t d1[4] = {guid[3], guid[2], guid[1], guid[0]};
  for (uint8_t b : d1) {
    s.push_back(kHex[(b >> 4) & 0x0F]);
    s.push_back(kHex[b & 0x0F]);
  }
  s.push_back('-');
  // Data2 (LE). / 字段 2（小端）。
  const uint8_t d2[2] = {guid[5], guid[4]};
  for (uint8_t b : d2) {
    s.push_back(kHex[(b >> 4) & 0x0F]);
    s.push_back(kHex[b & 0x0F]);
  }
  s.push_back('-');
  // Data3 (LE). / 字段 3（小端）。
  const uint8_t d3[2] = {guid[7], guid[6]};
  for (uint8_t b : d3) {
    s.push_back(kHex[(b >> 4) & 0x0F]);
    s.push_back(kHex[b & 0x0F]);
  }
  s.push_back('-');
  // Data4, first 2 bytes in order. / 字段 4 的前 2 字节按原序。
  append(guid, 8, 2);
  s.push_back('-');
  // Data4, remaining 6 bytes in order (family suffix). / 字段 4 剩余 6 字节按原序。
  append(guid, 10, 6);
  return s;
}

ParseStatus DescriptorParser::Parse(const uint8_t* config_data, size_t config_length,
                                    UsbConfigurationDescription* out) {
  if (config_data == nullptr || out == nullptr) {
    return ParseStatus::kMalformed;
  }
  if (config_length < 9) {
    return ParseStatus::kTruncated;
  }
  if (config_data[1] != kDescConfiguration || config_data[0] < 9) {
    return ParseStatus::kMalformed;
  }
  *out = UsbConfigurationDescription{}; // Reset the output model. / 复位输出模型。
  return Walk(config_data, config_length, out);
}

ParseStatus DescriptorParser::Parse(const uint8_t* config_data, size_t config_length,
                                    const uint8_t* device_data, size_t device_length,
                                    UsbConfigurationDescription* out) {
  const ParseStatus status = Parse(config_data, config_length, out);
  if (status != ParseStatus::kOk) {
    return status;
  }
  if (device_data != nullptr && device_length >= 18) {
    // Device descriptor: idVendor at offset 8, idProduct at offset 10.
    // 设备描述符：偏移 8 为 idVendor，偏移 10 为 idProduct。
    out->hasDeviceDescriptor = true;
    out->idVendor = ReadLE16(device_data + 8);
    out->idProduct = ReadLE16(device_data + 10);
  }
  return ParseStatus::kOk;
}

}  // namespace uvc
