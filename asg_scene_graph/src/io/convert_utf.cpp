#include <asg/io/convert_utf.h>

#include <cstdint>
#include <limits>

namespace asg
{

// ---------------------------------------------------------------------------
// UTF-8 <-> UTF-16 编解码
//
// 算法来源（与 VSG/OpenSceneGraph 一致）：
//   https://en.wikipedia.org/wiki/UTF-8
//   https://en.wikipedia.org/wiki/UTF-16
//
// 四个模板函数都以「迭代器 + 输出回调」形式编写，编解码与容器类型解耦：
// 解码器逐个产出 Unicode 码点（uint32_t），编码器逐个产出编码单元。
// ---------------------------------------------------------------------------
namespace
{

// 解码 UTF-8 字节序列，对每个还原出的码点调用 op。
// 传入 count 是为了在遇到非法/截断的 UTF-8 编码时停止，避免越界读取。
template<typename Iterator, class Func>
bool decode_utf8(Iterator itr, size_t count, Func op)
{
    while (count > 0)
    {
        const auto c0 = *itr++;
        --count;

        if ((c0 & 0x80) == 0) // 单字节 ASCII 字符
        {
            op(c0);
            continue;
        }

        if (count == 0) return false;

        const auto c1 = *itr++;
        --count;
        if ((c0 & 0xe0) == 0xc0) // 双字节字符
        {
            op(((c0 & 0x1f) << 6) | (c1 & 0x3f));
            continue;
        }

        if (count == 0) return false;

        const auto c2 = *itr++;
        --count;
        if ((c0 & 0xf0) == 0xe0) // 三字节字符
        {
            op(((c0 & 0xf) << 12) | ((c1 & 0x3f) << 6) | (c2 & 0x3f));
            continue;
        }

        if (count == 0) return false;

        const auto c3 = *itr++;
        --count;

        // 四字节字符。此处未校验 c0 < 0xf8（即编码上限），与 VSG 原版一致：
        // 即使遇到越界的首字节也按四字节公式解码，由调用方决定是否信任结果。
        op(((c0 & 0x7) << 18) | ((c1 & 0x3f) << 12) | ((c2 & 0x3f) << 6) | (c3 & 0x3f));
    }

    return true;
}

// 把码点序列编码为 UTF-8 字节，对每个字节调用 op。
template<typename Iterator, class Func>
bool encode_utf8(Iterator itr, Iterator end, Func op)
{
    while (itr != end)
    {
        const uint32_t c = *itr++;
        if (c < 0x80) // 单字节 ASCII 字符
        {
            op(c);
            continue;
        }

        if (c < 0x800) // 双字节字符
        {
            op(0xc0 | ((c >> 6) & 0x1f)); // 首字节
            op(0x80 | (c & 0x3f));        // 续字节
            continue;
        }

        if (c < 0x10000) // 三字节字符
        {
            op(0xe0 | ((c >> 12) & 0x0f)); // 首字节
            op(0x80 | ((c >> 6) & 0x3f));  // 续字节 1
            op(0x80 | (c & 0x3f));         // 续字节 2
            continue;
        }

        // 四字节字符
        op(0xf0 | ((c >> 18) & 0x07)); // 首字节
        op(0x80 | ((c >> 12) & 0x3f)); // 续字节 1
        op(0x80 | ((c >> 6) & 0x3f));  // 续字节 2
        op(0x80 | (c & 0x3f));         // 续字节 3
    }

    return true;
}

// 解码 UTF-16 序列，对每个还原出的码点调用 op。
// 代理对（surrogate pair）需要两个编码单元拼成一个码点。
template<typename Iterator, class Func>
bool decode_utf16(Iterator itr, size_t count, Func op)
{
    while (count > 0)
    {
        const auto c0 = *itr++;
        --count;

        if ((c0 >= 0x0000 && c0 <= 0xD7FF) || (c0 >= 0xE000 && c0 <= 0xFFFF)) // 双字节 UCS2 字符
        {
            op(c0);
            continue;
        }

        // 高位代理后若已到末尾、或本就是低位代理，说明是未配对的代理项。
        if (count == 0 || c0 >= 0xDC00) return false;

        const auto c1 = *itr++;
        --count;
        if (c1 >= 0xDC00 && c1 <= 0xDFFF) // 四字节代理对
        {
            op((((c0 - 0xD800) << 10) | (c1 - 0xDC00)) + 0x10000);
            continue;
        }
        else
        {
            return false; // 未配对的代理项
        }
    }

    return true;
}

// 把码点序列编码为 UTF-16，对每个编码单元调用 op。
template<typename Iterator, class Func>
bool encode_utf16(Iterator itr, Iterator end, Func op)
{
    while (itr != end)
    {
        const uint32_t c = *itr++;
        if ((/*c >= 0x0000 &&*/ c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFF)) // 双字节 UCS2 字符
        {
            op(c);
            continue;
        }

        // 未配对的代理项（码点落在代理区）：无法编码为合法 UTF-16。
        if (c < 0x10000)
        {
            return false;
        }
        else // 四字节代理对
        {
            op(0xD800 + (((c - 0x10000) >> 10) & 0x3FF)); // 高位代理
            op(0xDC00 + ((c - 0x10000) & 0x3FF));         // 低位代理
            continue;
        }
    }

    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// 两个对外的转换入口
//
// wchar_t 宽度按平台分岔：
//   - Windows（MSVC/MinGW）：wchar_t 为 16 位，需经 UTF-16 编解码；
//   - Linux/macOS：wchar_t 为 32 位，可直接承载码点，省去 UTF-16 环节。
// 用 if constexpr 在编译期择一，两个分支都不会产生运行时开销。
// ---------------------------------------------------------------------------

void convert_utf(const std::string& utf8, std::wstring& dst)
{
    dst.clear();
    if constexpr (std::numeric_limits<wchar_t>::max() == 0xFFFF)
    {
        // UTF-8 解码出码点 -> 立即编码为 UTF-16 单元写入 dst。
        decode_utf8(utf8.begin(), utf8.size(), [&dst](uint32_t c) {
            encode_utf16(&c, (&c) + 1, [&dst](uint32_t cu) { dst.push_back(static_cast<wchar_t>(cu)); });
        });
    }
    else
    {
        decode_utf8(utf8.begin(), utf8.size(), [&dst](uint32_t c) { dst.push_back(static_cast<wchar_t>(c)); });
    }
}

void convert_utf(const std::wstring& src, std::string& utf8)
{
    utf8.clear();
    if constexpr (std::numeric_limits<wchar_t>::max() == 0xFFFF)
    {
        // 先解码为码点序列（u32string 作中间缓冲），再统一编码为 UTF-8。
        std::u32string intermediate;
        decode_utf16(src.begin(), src.size(), [&intermediate](char32_t c) { intermediate.push_back(c); });
        encode_utf8(intermediate.begin(), intermediate.end(),
                    [&utf8](char32_t c) { utf8.push_back(static_cast<char>(c)); });
    }
    else
    {
        encode_utf8(src.begin(), src.end(), [&utf8](uint32_t c) { utf8.push_back(static_cast<char>(c)); });
    }
}

} // namespace asg
