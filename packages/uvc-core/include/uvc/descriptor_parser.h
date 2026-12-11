// UVC/UAC configuration descriptor parser. / UVC/UAC 配置描述符解析器。
//
// Input is the raw little-endian byte blob of a USB Configuration Descriptor
// (e.g. obtained via libusb on a PC or `usbManager` on HarmonyOS), plus the
// optional 18-byte Device Descriptor. Output is a typed view of all UVC
// VideoStreaming formats / frame rates / endpoints and UAC AudioStreaming
// PCM formats discovered in the configuration.
// 输入为 USB 配置描述符的原始小端字节块（如 PC 上经 libusb、鸿蒙上经 `usbManager`
// 获取），以及可选的 18 字节设备描述符。输出为配置中全部 UVC VideoStreaming
// 格式/帧率/端点与 UAC AudioStreaming PCM 格式的类型化视图。
//
// Note: the parser is generic and never matches vendor/product IDs; device
// quirks must be handled by the caller. Per the project red line, MS2130
// VID/PID must NOT be hardcoded anywhere.
// 注意：解析器保持通用，不做厂商/产品 ID 匹配；设备特例须由调用方处理。按项目
// 红线，严禁在任何地方硬编码 MS2130 的 VID/PID。

#ifndef UVC_CORE_DESCRIPTOR_PARSER_H_
#define UVC_CORE_DESCRIPTOR_PARSER_H_

#include <cstddef>
#include <cstdint>

#include "descriptor_types.h"

namespace uvc {

// Parse outcome. / 解析结果。
enum class ParseStatus {
  kOk,        // Parsed successfully. / 解析成功。
  kTruncated, // Descriptor chain ends before the declared lengths. / 描述符链在声明长度之前终止。
  kMalformed, // Impossible bytes (e.g. bLength < 2, wrong descriptor type). / 非法字节（如 bLength < 2、描述符类型错误）。
};

class DescriptorParser {
 public:
  // Parses a raw USB Configuration Descriptor blob.
  // 解析原始 USB 配置描述符字节块。
  // `configData` must start with the 9-byte standard configuration header and
  // contain at least the number of bytes declared by wTotalLength.
  // `configData` 必须以 9 字节标准配置头开始，且长度不少于 wTotalLength 声明的字节数。
  static ParseStatus Parse(const uint8_t* configData, size_t configLength,
                           UsbConfigurationDescription* out);

  // Same as above, additionally decoding the optional 18-byte Device
  // Descriptor into `out->idVendor` / `out->idProduct`.
  // 与上面相同，并额外把可选的 18 字节设备描述符解码到
  // `out->idVendor` / `out->idProduct`。
  static ParseStatus Parse(const uint8_t* configData, size_t configLength,
                           const uint8_t* deviceData, size_t deviceLength,
                           UsbConfigurationDescription* out);
};

}  // namespace uvc

#endif  // UVC_CORE_DESCRIPTOR_PARSER_H_
