#include <asg/core/asset.h>

#include <asg/core/copy_op.h>
#include <asg/core/data.h> // snapshot() 返回 map<string, ref_ptr<Data>> ⇒ 需 Data 完整
#include <asg/core/metadata.h>

#include <chrono>
#include <cstdint>
#include <random>
#include <utility>

namespace asg
{
namespace
{

// uuid 生成器：`thread_local`（D95 §7.1 明文要求 —— 避免静态生成器的数据竞争）；
// 与 `Metadata` 的"每次调用只碰局部量"同一条并发口径。
thread_local std::mt19937_64 uuid_generator{std::random_device{}()};

// base64url 字母表（RFC 4648 §5：`-`/`_` 取代 `+`/`/`），**无 `=` 补齐**。
// 选 base64url 而非 hex：16 B 从 32 字符降到 **22** 字符（−31%），且 URL/JSON 安全（D95 §7.1）。
constexpr char kBase64UrlAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

} // namespace

Asset::Asset() = default;

Asset::Asset(const Asset& rhs, const CopyOp& copyop) :
    Inherit<Object, Asset>(rhs, copyop),
    uuid_(rhs.uuid_) // 稳定身份**随拷贝保留**（D95 §7.1：导出据此把多份拷贝映射到同一实体）
{
    // 元数据：**深拷贝**（容器不共享）。`unique_ptr` 已使"共享"在编译期不可能 ⇒
    // 这里只需复制**内容**：取源表快照（持锁）→ 交 `copyop` 处理值对象（保持图内共享）
    // → 整表写入本对象的新容器。
    // ⚠️ 与拆分前 `Object(rhs, copyop)` 的差别：那套"仅当附加对象为宿主独有才复制"的
    //    守卫是为 `ObserverHook` 的 `connected_object` 断链态准备的，容器无该状态。
    if (rhs.metadata_)
    {
        auto entries = rhs.metadata_->snapshot();
        if (copyop.duplicate_)
        {
            for (auto& entry : entries)
            {
                entry.second = copyop(entry.second);
            }
        }
        get_or_create_metadata()->assign(std::move(entries));
    }
}

Asset& Asset::operator=(const Asset& rhs)
{
    if (this != &rhs)
    {
        Object::operator=(rhs);
        uuid_ = rhs.uuid_; // 与拷贝构造同口径（身份随拷贝保留；清身份是显式的 `clear_uuid()`）
        // 整表**替换**（含清掉目标侧原有键）；源无容器则清空本侧（与"拷贝赋值同步
        // 元数据"的语义一致 —— 源为空即目标为空）。
        if (rhs.metadata_)
        {
            get_or_create_metadata()->assign(rhs.metadata_->snapshot());
        }
        else if (metadata_)
        {
            metadata_->clear();
        }
    }
    return *this;
}

Asset::~Asset() = default;

bool Asset::has_uuid() const noexcept
{
    for (const std::uint8_t byte : uuid_.value)
    {
        if (byte != 0)
        {
            return true;
        }
    }
    return false;
}

const block128& Asset::uuid() const noexcept
{
    return uuid_;
}

void Asset::set_uuid(const block128& id) noexcept
{
    uuid_ = id;
}

void Asset::clear_uuid() noexcept
{
    uuid_ = block128{};
}

void Asset::generate_uuid()
{
    // uuid **v7**（RFC 9562）：48 位 Unix 毫秒时间戳（大端在前 ⇒ **时间有序**，便于排序/索引）
    // + 4 位版本（=7）+ 2 位变体（=0b10）+ 其余随机。
    const auto millis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                       std::chrono::system_clock::now().time_since_epoch())
                                                       .count());
    const std::uint64_t random_a = uuid_generator();
    const std::uint64_t random_b = uuid_generator();

    for (int i = 0; i < 6; ++i)
    {
        uuid_.value[i] = static_cast<std::uint8_t>((millis >> (8 * (5 - i))) & 0xFFu);
    }
    uuid_.value[6] = static_cast<std::uint8_t>(0x70u | (random_a & 0x0Fu));         // version = 7
    uuid_.value[7] = static_cast<std::uint8_t>((random_a >> 8) & 0xFFu);
    uuid_.value[8] = static_cast<std::uint8_t>(0x80u | ((random_a >> 16) & 0x3Fu)); // variant = 0b10
    uuid_.value[9] = static_cast<std::uint8_t>((random_a >> 24) & 0xFFu);
    uuid_.value[10] = static_cast<std::uint8_t>((random_a >> 32) & 0xFFu);
    uuid_.value[11] = static_cast<std::uint8_t>((random_a >> 40) & 0xFFu);
    uuid_.value[12] = static_cast<std::uint8_t>((random_a >> 48) & 0xFFu);
    uuid_.value[13] = static_cast<std::uint8_t>((random_a >> 56) & 0xFFu);
    uuid_.value[14] = static_cast<std::uint8_t>(random_b & 0xFFu);
    uuid_.value[15] = static_cast<std::uint8_t>((random_b >> 8) & 0xFFu);
}

bool Asset::set_uuid_text(const std::string& text)
{
    // base64url（无补齐）→ 16 字节。**fail-closed**：字符表外、长度不符、解出的字节数 ≠ 16
    // ⇒ 一律 false 且不改动本对象（"宁可没身份，不要错身份"）。
    block128 decoded{};
    std::uint32_t buffer = 0;
    int bits = 0;
    std::size_t written = 0;
    for (const char c : text)
    {
        std::uint32_t value = 0;
        if (c >= 'A' && c <= 'Z')
        {
            value = static_cast<std::uint32_t>(c - 'A');
        }
        else if (c >= 'a' && c <= 'z')
        {
            value = static_cast<std::uint32_t>(c - 'a') + 26u;
        }
        else if (c >= '0' && c <= '9')
        {
            value = static_cast<std::uint32_t>(c - '0') + 52u;
        }
        else if (c == '-')
        {
            value = 62u;
        }
        else if (c == '_')
        {
            value = 63u;
        }
        else
        {
            return false; // 含 padding 或表外字符
        }

        buffer = ((buffer << 6) | value) & 0xFFFFu;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            if (written >= 16u)
            {
                return false; // 解出的字节数超过 16 ⇒ 输入过长
            }
            decoded.value[written] = static_cast<std::uint8_t>((buffer >> bits) & 0xFFu);
            ++written;
        }
    }
    // 余下的位必须是**补零**（否则输入有非零填充位 ⇒ 非规范编码）
    if (bits > 0 && (buffer & ((1u << bits) - 1u)) != 0u)
    {
        return false;
    }
    if (written != 16u)
    {
        return false;
    }
    uuid_ = decoded;
    return true;
}

std::string Asset::uuid_text() const
{
    // 每 3 字节 → 4 字符；128 位 = 21×6 + 2 ⇒ **22 字符**（末组左移补零，不补 `=`）。
    std::string text;
    text.reserve(22);
    std::uint32_t buffer = 0;
    int bits = 0;
    for (const std::uint8_t byte : uuid_.value)
    {
        buffer = ((buffer << 8) | byte) & 0xFFFFu; // 只需低 16 位（消费后 bits ≤ 14）
        bits += 8;
        while (bits >= 6)
        {
            bits -= 6;
            text.push_back(kBase64UrlAlphabet[(buffer >> bits) & 0x3Fu]);
        }
    }
    if (bits > 0)
    {
        text.push_back(kBase64UrlAlphabet[(buffer << (6 - bits)) & 0x3Fu]);
    }
    return text;
}

Metadata* Asset::get_or_create_metadata()
{
    // `make_unique` 即受控构造点（符合"业务裸 new 禁区"）；**惰性**：不写元数据不分配。
    if (!metadata_)
    {
        metadata_ = std::make_unique<Metadata>();
    }
    return metadata_.get();
}

} // namespace asg
