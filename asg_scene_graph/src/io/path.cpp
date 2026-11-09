#include <asg/io/path.h>

#include <asg/io/file_system.h>

#include <cctype>
#include <cstdint>
#include <cwctype>
#include <list>
#include <type_traits>

namespace asg
{

// ---------------------------------------------------------------------------
// Path
// ---------------------------------------------------------------------------

Path::Path() = default;

Path::Path(const Path& path) :
    string_(path.string_)
{
}

Path::Path(const char* str)
{
    assign(str);
}

Path::Path(const std::string& str)
{
    assign(str);
}

Path::Path(const wchar_t* str)
{
    assign(str);
}

Path::Path(const std::wstring& str)
{
    assign(str);
}

Path& Path::assign(const Path& path)
{
    if (&path != this) string_ = path.string_;
    return *this;
}

Path& Path::assign(const std::string& str)
{
    convert_utf(str, string_);
    return *this;
}

Path& Path::assign(const char* str)
{
    convert_utf(str, string_);
    return *this;
}

Path& Path::assign(const std::wstring& str)
{
    convert_utf(str, string_);
    return *this;
}

Path& Path::assign(const wchar_t* str)
{
    convert_utf(str, string_);
    return *this;
}

Path& Path::replace(size_type pos, size_type n, const Path& str)
{
    string_.replace(pos, n, str.string_);
    return *this;
}
Path& Path::replace(size_type pos, size_type n, const std::string& str)
{
    string_.replace(pos, n, convert_utf<string_type>(str));
    return *this;
}
Path& Path::replace(size_type pos, size_type n, const std::wstring& str)
{
    string_.replace(pos, n, convert_utf<string_type>(str));
    return *this;
}
Path& Path::replace(size_type pos, size_type n, const char* str)
{
    string_.replace(pos, n, convert_utf<string_type>(str));
    return *this;
}
Path& Path::replace(size_type pos, size_type n, const wchar_t* str)
{
    string_.replace(pos, n, convert_utf<string_type>(str));
    return *this;
}

Path& Path::append(const Path& right)
{
    // 空路径直接赋值，避免产生前导分隔符。
    if (empty())
    {
        return assign(right);
    }

    const auto last_char = string_[string_.size() - 1];
    if (last_char == preferred_separator)
    {
        // 已是首选分隔符，直接拼接。
        concat(right.string_);
    }
    else if (last_char == alternate_separator)
    {
        // 把异种分隔符替换为首选分隔符，保持路径分隔符风格统一。
        string_.erase(string_.size() - 1, 1);
        string_.push_back(preferred_separator);
        string_.append(right.string_);
    }
    else // 末尾不是分隔符
    {
        string_.push_back(preferred_separator);
        string_.append(right.string_);
    }

    return *this;
}

Path& Path::erase(size_t pos, size_t len)
{
    string_.erase(pos, len);
    return *this;
}

FileType Path::type() const
{
    return asg::file_type(*this);
}

Path Path::lexically_normal() const
{
    if (string_.empty()) return {};

#if defined(_MSC_VER) || defined(__MINGW32__)
    const value_type* dot_str = L".";
    const value_type* doubledot_str = L"..";
    const value_type colon = L':';
#else
    const value_type* dot_str = ".";
    const value_type* doubledot_str = "..";
    const value_type colon = ':';
#endif

    size_type start_pos = 0;

    // 跳过盘符前缀（如 "C:"），它不参与归一化。
    if ((start_pos + 2) < string_.size())
    {
        if (string_[start_pos + 1] == colon)
        {
            start_pos += 2;
        }
    }

    // 跳过根目录分隔符（绝对路径的根不能消解）。
    const auto c0 = string_[start_pos];
    if (c0 == posix_separator || c0 == windows_separator)
    {
        start_pos += 1;
    }

    using string_view = std::basic_string_view<value_type>;
    const auto* str = string_.data();

    const string_view prefix(str, start_pos);

    // 用 list 而非 vector：归一化过程中会频繁在中间删除段，
    // list 的迭代器在 erase 后仅失效被删元素，逻辑更直观（与 VSG 原版一致）。
    std::list<string_view> path_segments;

    auto pos = start_pos;
    while (pos < string_.size())
    {
        const auto prev_pos = pos;
        pos = string_.find_first_of(separators, prev_pos);
        if (pos != npos)
        {
            path_segments.emplace_back(str + prev_pos, pos - prev_pos);
            ++pos;
            if (pos == string_.size())
            {
                // 最后一个字符是分隔符：补一个空段，保留"目录"语义。
                path_segments.emplace_back();
                break;
            }
        }
        else
        {
            // 最后一段
            path_segments.emplace_back(str + prev_pos, string_.size() - prev_pos);
            break;
        }
    }

    if (path_segments.size() < 2) return *this;

    auto itr = path_segments.begin();
    auto prev_itr = itr++;

    // 记住原始末段是否为 ".."：归一化后若该段被消解掉（说明原路径指向目录），
    // 需在结果末尾补分隔符以保持目录语义。
    const bool last_segment_was_double_dot = path_segments.back().compare(doubledot_str) == 0;
    while (itr != path_segments.end())
    {
        if (prev_itr->compare(dot_str) == 0)
        {
            // "." 表示当前目录，直接删除。
            path_segments.erase(prev_itr);
            if (itr != path_segments.begin())
            {
                prev_itr = itr;
                --prev_itr;
            }
            else
            {
                prev_itr = itr;
                ++itr;
            }
        }
        else if (itr->compare(doubledot_str) == 0)
        {
            if (prev_itr->compare(doubledot_str) == 0)
            {
                // ".." 无法继续上溯（已到根或前一段也是 ".."），保留。
                prev_itr = itr;
                ++itr;
            }
            else
            {
                // ".." 消解掉前一段，并从头重扫（消解可能连锁产生新的可消解对）。
                path_segments.erase(prev_itr);
                path_segments.erase(itr);

                itr = prev_itr = path_segments.begin();
                if (itr != path_segments.end()) ++itr;
            }
        }
        else
        {
            prev_itr = itr;
            ++itr;
        }
    }

    Path new_path;
    if (!prefix.empty()) new_path = string_type(prefix);
    for (const auto& sv : path_segments)
    {
        new_path /= string_type(sv);
    }

    if (last_segment_was_double_dot && !path_segments.empty() && path_segments.back().compare(doubledot_str) != 0)
    {
        // 原末段是 ".." 且已被消解，说明原路径语义上是个目录，补分隔符。
        new_path.concat(preferred_separator);
    }

    return new_path;
}

// ---------------------------------------------------------------------------
// 路径操作自由函数
// ---------------------------------------------------------------------------

Path file_path(const Path& path)
{
    // "." / ".." 结尾没有确定的"所在目录"概念，原样返回。
    if (trailing_relative_path(path)) return path;

    const auto slash = path.find_last_of(Path::separators);
    if (slash != Path::npos)
    {
        return path.substr(0, slash);
    }
    else
    {
        return {};
    }
}

Path file_extension(const Path& path)
{
    const auto dot = path.find_last_of('.');
    // 无点号，或点号在末尾（如 "file."），都视为无扩展名。
    if (dot == Path::npos || (dot + 1) == path.size()) return {};

    // 点号出现在最后一个分隔符之前，说明它属于目录名而非文件名。
    const auto slash = path.find_last_of(Path::separators);
    if (slash != Path::npos && dot < slash) return {};

    return path.substr(dot);
}

Path lower_case_file_extension(const Path& path, bool prune_extras)
{
    Path ext = file_extension(path);

    if (prune_extras)
    {
        const auto question_mark = ext.find_first_of('?');
        if (question_mark != ext.npos) ext.erase(question_mark, Path::npos);
    }

    // 大小写转换需按字符宽度分流：
    //   - 窄字符（char）：std::tolower 只接受可表示为 unsigned char 的值或 EOF，
    //     故先转 unsigned char 避免负值入参（UB）；
    //   - 宽字符（wchar_t，Windows）：必须用 std::towlower；若也走 std::tolower，
    //     向 unsigned char 强转会截断码点，非 ASCII 路径（中文/日文等）会被破坏。
    for (auto& c : ext)
    {
        if constexpr (std::is_same_v<Path::value_type, wchar_t>)
        {
            c = static_cast<wchar_t>(std::towlower(c));
        }
        else
        {
            c = static_cast<Path::value_type>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return ext;
}

Path simple_filename(const Path& path)
{
    if (trailing_relative_path(path)) return {};

    const auto dot = path.find_last_of('.');
    const auto slash = path.find_last_of(Path::separators);
    if (slash != Path::npos)
    {
        // 有点号且点号在分隔符之后才当作扩展名起点，否则整段都是文件名。
        if ((dot == Path::npos) || (dot < slash))
            return path.substr(slash + 1);
        else
            return path.substr(slash + 1, dot - slash - 1);
    }
    else
    {
        if (dot == Path::npos)
            return path;
        else
            return path.substr(0, dot);
    }
}

bool trailing_relative_path(const Path& path)
{
    if (path == ".") return true;
    if (path == "..") return true;
    if (path.size() >= 2)
    {
        if (path.compare(path.size() - 2, 2, "/.") == 0) return true;
        if (path.compare(path.size() - 2, 2, "\\.") == 0) return true;

        if (path.size() >= 3)
        {
            if (path.compare(path.size() - 3, 3, "/..") == 0) return true;
            if (path.compare(path.size() - 3, 3, "\\..") == 0) return true;
        }
    }
    return false;
}

Path remove_extension(const Path& path)
{
    if (trailing_relative_path(path)) return path;

    const auto dot = path.find_last_of('.');
    if (dot == Path::npos) return path;

    const auto slash = path.find_last_of(Path::separators);
    if (slash != Path::npos && dot < slash)
        return path;
    else if (dot > 1)
        return path.substr(0, dot);
    else
        return {};
}

Path filename(const Path& path)
{
    if (trailing_relative_path(path)) return {};

    const auto slash = path.find_last_of(Path::separators);
    return (slash != Path::npos) ? path.substr(slash + 1) : path;
}

bool is_remote(const Path& path)
{
    // 快速否定：本地路径（Windows 盘符 / POSIX 普通路径）不含 ':' 以外的协议记号，
    // 但盘符也含 ':'，所以先按 ':' 粗筛，避免每次都为 Path 做一次 UTF-8 转换。
    // 用 find_first_of(char)：Path 没有暴露 basic_string 的 find(value_type) 重载。
    if (path.find_first_of(':') == Path::npos) return false;

    // 大小写不敏感地找 "://"。转成 UTF-8 视图比较：协议头只含 ASCII，
    // 因此非 ASCII 字节天然不匹配这些字符，不会被误判。
    const std::string utf8 = path.string();
    const auto pos = utf8.find("://");
    if (pos == std::string::npos || pos == 0) return false;

    // scheme 只允许 ALPHA / DIGIT / '+' / '-' / '.'（RFC 3986 §3.1）。
    // "C:/x" 的 ':' 后面不是 "//"，已在上面排除；这里再兜住 "a b://x" 之类。
    for (std::size_t i = 0; i < pos; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        if (!(std::isalnum(c) || c == '+' || c == '-' || c == '.')) return false;
    }
    return true;
}

bool is_relative(const Path& path)
{
    if (path.empty()) return true;

    // 以分隔符开头 ⇒ 绝对（POSIX 根 "/" 或 Windows UNC "\\server"）。
    const auto first = path[0];
    if (first == Path::preferred_separator || first == Path::alternate_separator) return false;

#if defined(_MSC_VER) || defined(__MINGW32__)
    // 盘符 "C:" / "C:/" / "C:\\" ⇒ 绝对。只认字母 + 冒号，避免把 "a:b" 当盘符。
    if (path.size() >= 2 && path[1] == static_cast<Path::value_type>(L':'))
    {
        const auto c = path[0];
        if ((c >= static_cast<Path::value_type>(L'A') && c <= static_cast<Path::value_type>(L'Z')) ||
            (c >= static_cast<Path::value_type>(L'a') && c <= static_cast<Path::value_type>(L'z')))
        {
            return false;
        }
    }
#endif
    return true;
}

bool is_valid(const Path& path)
{
    if (path.empty()) return false;

    // 1) 控制字符（U+0000..U+001F）一律非法。
    using unsigned_value_type = std::make_unsigned_t<Path::value_type>;
    for (Path::size_type i = 0; i < path.size(); ++i)
    {
        const auto code = static_cast<std::uint32_t>(static_cast<unsigned_value_type>(path[i]));
        if (code < 0x20u) return false;
    }

    // 2) 远程路径（URL）只做上述宽松检查：URL 里的 ':' '/' '?' 都是合法字符，
    //    不能套用本地文件名的规则，否则会把所有 URL 判成非法。
    if (is_remote(path)) return true;

#if defined(_MSC_VER) || defined(__MINGW32__)
    // 3) Windows 本地路径：非法字符 + 冒号只允许出现在盘符位置（下标 1）。
    const std::wstring wide = path.wstring();
    for (std::size_t i = 0; i < wide.size(); ++i)
    {
        switch (wide[i])
        {
        case L'<': case L'>': case L'"': case L'|': case L'?': case L'*':
            return false;
        case L':':
            // 冒号只允许盘符：下标 1、下标 0 是字母、且后面是分隔符或结尾
            //（"C:" / "C:\\" / "C:/" 合法；"a:b" / "a:bb" 是 NTFS ADS 流名，非法）。
            if (i != 1u) return false;
            if (!((wide[0] >= L'A' && wide[0] <= L'Z') || (wide[0] >= L'a' && wide[0] <= L'z')))
                return false;
            if (wide.size() > 2u && wide[2] != L'\\' && wide[2] != L'/')
                return false;
            break;
        default:
            break;
        }
    }

    // 4) 保留设备名：看主名（最后一个分隔符之后、第一个 '.' 之前）。
    //    Windows 对保留名与扩展名无关，"aux" / "aux.txt" / "aux.tar.gz" 都命中。
    const Path base = filename(path);
    if (!base.empty())
    {
        std::wstring name = base.wstring();
        const auto dot = name.find_first_of(L'.');
        if (dot != std::wstring::npos)
        {
            name.resize(dot); // 主名 = 第一个 '.' 之前（"aux.tar.gz" → "aux"）
        }
        for (auto& ch : name) ch = static_cast<wchar_t>(std::towupper(ch));

        static const wchar_t* const kReserved[] = {
            L"CON", L"PRN", L"AUX", L"NUL",
            L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
            L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9",
        };
        for (const wchar_t* reserved : kReserved)
        {
            if (name == reserved) return false;
        }
    }
#endif
    return true;
}

} // namespace asg
