#pragma once

#include <asg/export.h>

#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/io/convert_utf.h>

#include <map>
#include <string>
#include <vector>

namespace asg
{

// ---------------------------------------------------------------------------
// FileType —— 路径指向的文件系统条目类型（参考 vsg::FileType）
//
// 与 VSG 原版差异：原版为无作用域枚举（FILE_NOT_FOUND / REGULAR_FILE / DIRECTORY），
// asg 按 AGENTS.md 6.1-7 改为 enum class + PascalCase 值——三者是纯分类标记，
// 无算术偏移、位运算或字符码互转需求，作用域化可避免污染 asg 命名空间。
// ---------------------------------------------------------------------------
enum class FileType
{
    FileNotFound, // 路径不存在（或 stat 失败）
    RegularFile,  // 普通文件
    Directory     // 目录
};

// ---------------------------------------------------------------------------
// Path —— 跨平台路径类型（参考 vsg::Path）
//
// 内部按平台存储原生字符：Windows/MSVC 与 MinGW 下 value_type 为 wchar_t
// （UTF-16），其余平台为 char（UTF-8）。对外同时接受 string/wstring/
// u8string 及对应字符指针，经 convert_utf 统一转换，使上层无需关心平台差异。
//
// 定位与 std::filesystem::path 类似，但 VSG 保留它是为了在老编译器上也能工作，
// 并让路径可参与 io 序列化。asg 沿用同一设计，保持与 VSG 生态一致。
//
// 注意：本类型是值语义（非 Object 派生），拷贝即拷贝内部字符串。
// ---------------------------------------------------------------------------
class ASG_API Path
{
public:
#if defined(_MSC_VER) || defined(__MINGW32__)
    using value_type = wchar_t;
    static constexpr value_type windows_separator = L'\\';
    static constexpr value_type posix_separator = L'/';
    static constexpr value_type preferred_separator = windows_separator;
    static constexpr value_type alternate_separator = posix_separator;
    static constexpr const value_type* separators = L"/\\";
#else
    using value_type = char;
    static constexpr value_type windows_separator = '\\';
    static constexpr value_type posix_separator = '/';
    static constexpr value_type preferred_separator = posix_separator;
    static constexpr value_type alternate_separator = windows_separator;
    static constexpr const value_type* separators = "/\\";
#endif
    using string_type = std::basic_string<value_type>;

    using size_type = size_t;
    using reference = value_type&;
    using const_reference = const value_type&;
    using iterator = string_type::iterator;
    using const_iterator = string_type::const_iterator;
    using pointer = value_type*;
    using const_pointer = const value_type*;

    // 与 std::string::npos 同义：查找失败的返回值。
    // 用 constexpr（C++17 起隐式 inline）而非 VSG 的 static const，避免在
    // 被 ODR-used 时还需补类外定义。
    static constexpr size_type npos = static_cast<size_type>(-1);

    Path();
    Path(const Path& path);
    Path(const std::string& str);
    Path(const char* str);
    Path(const std::wstring& str);
    Path(const wchar_t* str);

    iterator begin() { return string_.begin(); }
    iterator end() { return string_.end(); }
    const_iterator begin() const { return string_.begin(); }
    const_iterator end() const { return string_.end(); }

    Path& assign(const Path& path);
    Path& assign(const std::string& str);
    Path& assign(const char* str);
    Path& assign(const std::wstring& str);
    Path& assign(const wchar_t* str);

    Path& operator=(const Path& path) { return assign(path); }
    Path& operator=(const std::string& str) { return assign(str); }
    Path& operator=(const char* str) { return assign(str); }
    Path& operator=(const std::wstring& str) { return assign(str); }
    Path& operator=(const wchar_t* str) { return assign(str); }

    // 三态比较，与 std::string::compare 语义一致（0 相等，<0 小于，>0 大于）。
    int compare(const Path& rhs) const { return string_.compare(rhs.string_); }
    int compare(size_type pos, size_type n, const Path& rhs) const { return string_.compare(pos, n, rhs.string_); }

    // 窄/宽字符串版本：先转换到本平台的 string_type 再比较。
    int compare(const char* rhs) const { return string_.compare(convert_utf<string_type>(rhs)); }
    int compare(const wchar_t* rhs) const { return string_.compare(convert_utf<string_type>(rhs)); }
    int compare(size_type pos, size_type n, const char* rhs) const
    {
        return string_.compare(pos, n, convert_utf<string_type>(rhs));
    }
    int compare(size_type pos, size_type n, const wchar_t* rhs) const
    {
        return string_.compare(pos, n, convert_utf<string_type>(rhs));
    }

    bool operator==(const Path& rhs) const { return compare(rhs) == 0; }
    bool operator!=(const Path& rhs) const { return compare(rhs) != 0; }
    bool operator<(const Path& rhs) const { return compare(rhs) < 0; }

    bool operator==(const char* rhs) const { return compare(rhs) == 0; }
    bool operator!=(const char* rhs) const { return compare(rhs) != 0; }

    bool operator==(const wchar_t* rhs) const { return compare(rhs) == 0; }
    bool operator!=(const wchar_t* rhs) const { return compare(rhs) != 0; }

    // 路径非空即为真。
    explicit operator bool() const noexcept { return !string_.empty(); }
    [[nodiscard]] bool empty() const { return string_.empty(); }
    [[nodiscard]] size_type size() const { return string_.size(); }
    [[nodiscard]] size_type length() const { return string_.size(); }

    // 转换为 UTF-8 / 宽字符串（每次都做编码转换，有拷贝开销）。
    [[nodiscard]] std::string string() const
    {
        std::string dest;
        convert_utf(string_, dest);
        return dest;
    }
    [[nodiscard]] std::wstring wstring() const
    {
        std::wstring dest;
        convert_utf(string_, dest);
        return dest;
    }

    // 原生字符串（无转换开销），与 c_str 一起供平台 API 直接消费。
    [[nodiscard]] const string_type& native() const noexcept { return string_; }
    operator const string_type&() const noexcept { return string_; }
    [[nodiscard]] const value_type* c_str() const noexcept { return string_.c_str(); }
#if defined(__MINGW32__)
    // MinGW 下部分系统 API 只接受裸指针，补一个隐式转换。
    operator const value_type*() const noexcept { return string_.c_str(); }
#endif

    reference operator[](size_type pos) { return string_[pos]; }
    const_reference operator[](size_type pos) const { return string_[pos]; }

    void clear() noexcept { string_.clear(); }
    void swap(Path& rhs) noexcept { return string_.swap(rhs.string_); }

    // 直接拼接到末尾，**不**插入路径分隔符。
    Path& concat(const Path& path)
    {
        string_.append(path.string_);
        return *this;
    }

    // 追加单个字符（不做编码转换，按原生字符压入）。
    Path& concat(char c)
    {
        string_.push_back(c);
        return *this;
    }

    // 直接拼接（无分隔符）。
    Path& operator+=(const Path& path) { return concat(path); }

    // 拼接并自动补路径分隔符（实现见 path.cpp，需处理末尾已有的分隔符）。
    Path& append(const Path& path);

    // 拼接并补分隔符。
    Path& operator/=(const Path& path) { return append(path); }

    [[nodiscard]] Path substr(size_type pos, size_type len = Path::npos) const
    {
        return Path(string_.substr(pos, len));
    }

    [[nodiscard]] size_type find(const Path& s, size_type pos = 0) const { return string_.find(s.string_, pos); }
    [[nodiscard]] size_type find(const char* s, size_type pos = 0) const
    {
        return string_.find(convert_utf<string_type>(s), pos);
    }
    [[nodiscard]] size_type find(const wchar_t* s, size_type pos = 0) const
    {
        return string_.find(convert_utf<string_type>(s), pos);
    }

    // 字符与字符串版本统一：先转成 string_type 再交给 basic_string 查找。
    [[nodiscard]] size_type find_first_of(const Path& s, size_type pos = 0) const
    {
        return string_.find_first_of(s.string_, pos);
    }
    [[nodiscard]] size_type find_first_of(const char* s, size_type pos = 0) const
    {
        return find_first_of(convert_utf<string_type>(s), pos);
    }
    [[nodiscard]] size_type find_first_of(const char c, size_type pos = 0) const
    {
        return find_first_of(convert_utf<string_type>(c), pos);
    }
    [[nodiscard]] size_type find_first_of(const wchar_t* s, size_type pos = 0) const
    {
        return find_first_of(convert_utf<string_type>(s), pos);
    }
    [[nodiscard]] size_type find_first_of(const wchar_t c, size_type pos = 0) const
    {
        return find_first_of(convert_utf<string_type>(c), pos);
    }

    [[nodiscard]] size_type find_last_of(const Path& s, size_type pos = npos) const
    {
        return string_.find_last_of(s.string_, pos);
    }
    [[nodiscard]] size_type find_last_of(const char* s, size_type pos = npos) const
    {
        return find_last_of(convert_utf<string_type>(s), pos);
    }
    [[nodiscard]] size_type find_last_of(const char c, size_type pos = npos) const
    {
        return find_last_of(convert_utf<string_type>(c), pos);
    }
    [[nodiscard]] size_type find_last_of(const wchar_t* s, size_type pos = npos) const
    {
        return find_last_of(convert_utf<string_type>(s), pos);
    }
    [[nodiscard]] size_type find_last_of(const wchar_t c, size_type pos = npos) const
    {
        return find_last_of(convert_utf<string_type>(c), pos);
    }

    Path& replace(size_type pos, size_type n, const Path& str);
    Path& replace(size_type pos, size_type n, const std::string& str);
    Path& replace(size_type pos, size_type n, const std::wstring& str);
    Path& replace(size_type pos, size_type n, const char* str);
    Path& replace(size_type pos, size_type n, const wchar_t* str);

    Path& erase(size_t pos = 0, size_t len = Path::npos);

    // 查询该路径在文件系统中的实际类型（转发 file_type，实现见 path.cpp）。
    [[nodiscard]] FileType type() const;

    // 纯词法归一化：解析掉 "." 与 ".."，不访问文件系统（与 std::filesystem 同名函数语义一致）。
    [[nodiscard]] Path lexically_normal() const;

protected:
    string_type string_;
};

// 直接拼接两个路径，无分隔符。
inline Path operator+(const Path& lhs, const Path& rhs)
{
    Path path(lhs);
    return path.concat(rhs);
}

// 拼接两个路径，中间补分隔符（最常用的路径组合方式）。
inline Path operator/(const Path& lhs, const Path& rhs)
{
    Path path(lhs);
    return path /= rhs;
}

using Paths = std::vector<Path>;
using PathObjects = std::map<Path, ref_ptr<Object>>;

// 去掉最后一段（文件名或目录名），返回所在目录；无分隔符时返回空路径。
extern ASG_API Path file_path(const Path& path);

// 返回含前导点号的扩展名，如 file_path("a/b.vsgt") -> ".vsgt"；无扩展名返回空。
extern ASG_API Path file_extension(const Path& path);

// 返回小写扩展名，如 ".VSGT" -> ".vsgt"。
// prune_extras 为真时先裁掉 "?" 及其后的 REST 附加串，如 ".jpeg?g=42" -> ".jpeg"。
extern ASG_API Path lower_case_file_extension(const Path& path, bool prune_extras = true);

// 返回不含目录与扩展名的纯文件名，如 "path/file.vsgb" -> "file"。
extern ASG_API Path simple_filename(const Path& path);

// 路径是否以相对目录记号结尾（.、..、/.、\.. 等）。
extern ASG_API bool trailing_relative_path(const Path& path);

// 去掉扩展名，如 "path/file.png" -> "path/file"；无扩展名时原样返回。
extern ASG_API Path remove_extension(const Path& path);

// 返回**含**扩展名的纯文件名（basename），如 "path/file.vsgb" -> "file.vsgb"。
// 与 `simple_filename`（stem，不含扩展名）互补；无分隔符时原样返回。
extern ASG_API Path filename(const Path& path);

// 是否远程路径：含 RFC 3986 的 scheme + "://"（http/https/ftp/file ...），大小写不敏感。
// "://" 之前的 scheme 只允许字母/数字/`+`/`-`/`.`，因此 "C:/x" 这类盘符路径不会被误判。
extern ASG_API bool is_remote(const Path& path);

// 是否相对路径（不含盘符、不以分隔符开头、非 UNC）。空路径视为相对。
extern ASG_API bool is_relative(const Path& path);

// 路径合法性（**纯词法，不访问文件系统**）：
//   - 空路径 ⇒ false；
//   - 含控制字符（U+0000..U+001F）⇒ false；
//   - 远程路径（is_remote）只做上述两条宽松检查（URL 里 `?` `:` 合法）；
//   - Windows 本地路径：含 `< > " | ? *`、或 `:` 不在盘符位置（下标 1）⇒ false；
//   - Windows 本地路径：文件名 stem 命中保留设备名（CON/PRN/AUX/NUL/COM1-9/LPT1-9，
//     大小写不敏感，`CON.txt` 同样命中）⇒ false。
// 不检查长度：现代 Windows 已支持长路径，按 260 硬判会误伤合法长路径。
extern ASG_API bool is_valid(const Path& path);

} // namespace asg
