#pragma once

// ---------------------------------------------------------------------------
// Base64（**标准字母表 + `=` 补齐**，RFC 4648 §4）—— io 域内部工具（非公开 API）。
//
// 为什么要抽出来（原为 `extras.cpp` 的匿名命名空间实现）：两个消费者都要求**同一份**实现，
// 否则会出现"两套编码悄悄不一致"这类只在深水区才炸的问题：
//   1. `pls/io/extras.h` 的 `BLOB/64|128` 值 ⇒ JSON 字符串（口径见 `core/value.h` 的 BLOB 注释）；
//   2. glTF 的 **Data URI** 缓冲区（`{Compat, Embedded}` 容器：`buffers[0].uri` =
//      `data:application/octet-stream;base64,<载荷>`）。
//
// 为什么自实现而不引库：只有这一种形态（标准字母表、`=` 补齐；无 URL-safe、无 MIME 换行）。
// ⚠️ **不可与 uuid 的 base64url 互换**：`core/asset.cpp` 用的是 RFC 4648 §5（`-`/`_`、**无**补齐）。
//
// 解码是 **fail-closed** 的：长度非 4 的倍数、字母表外字符、非零填充位 ⇒ false 且清空输出
//（"宁可拒绝，不要错数据"；glTF 的 Data URI 只接受我们写出的这一种形态）。
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace asg
{
namespace detail
{

// 标准字母表（与 base64url 的差别见文件头）。
inline constexpr char kBase64Chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// 编码：任意字节串 ⇒ base64 文本（末尾按需 `=` 补齐到 4 的倍数）。
inline std::string base64_encode(const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (std::size_t i = 0; i < size; i += 3)
    {
        const std::uint32_t b0 = bytes[i];
        const std::uint32_t b1 = (i + 1 < size) ? bytes[i + 1] : 0u;
        const std::uint32_t b2 = (i + 2 < size) ? bytes[i + 2] : 0u;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kBase64Chars[(triple >> 18) & 0x3Fu]);
        out.push_back(kBase64Chars[(triple >> 12) & 0x3Fu]);
        out.push_back((i + 1 < size) ? kBase64Chars[(triple >> 6) & 0x3Fu] : '=');
        out.push_back((i + 2 < size) ? kBase64Chars[triple & 0x3Fu] : '=');
    }
    return out;
}

// 单字符 ⇒ 6 位值；不在字母表内（含 `=`）⇒ -1。
inline int base64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

// 解码：只接受"补齐到 4 的倍数"的标准 base64 ⇒ false 时 `out` 已清空。
inline bool base64_decode(const char* text, std::size_t size, std::vector<std::uint8_t>& out)
{
    out.clear();
    if (size == 0 || size % 4 != 0) return false; // 只接受我们写出的"补齐到 4 的倍数"形态
    out.reserve((size / 4) * 3);
    for (std::size_t i = 0; i < size; i += 4)
    {
        int values[4] = {0, 0, 0, 0};
        int pad = 0;
        for (int j = 0; j < 4; ++j)
        {
            const char c = text[i + static_cast<std::size_t>(j)];
            if (c == '=')
            {
                ++pad;
            }
            else
            {
                values[j] = base64_value(c);
                if (values[j] < 0) return false;
            }
        }
        const std::uint32_t triple = (static_cast<std::uint32_t>(values[0]) << 18)
                                     | (static_cast<std::uint32_t>(values[1]) << 12)
                                     | (static_cast<std::uint32_t>(values[2]) << 6)
                                     | static_cast<std::uint32_t>(values[3]);
        out.push_back(static_cast<std::uint8_t>((triple >> 16) & 0xFFu));
        if (pad < 2) out.push_back(static_cast<std::uint8_t>((triple >> 8) & 0xFFu));
        if (pad < 1) out.push_back(static_cast<std::uint8_t>(triple & 0xFFu));
    }
    return true;
}

} // namespace detail
} // namespace asg
