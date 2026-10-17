// CommandLine（v6 `V6.16` `C3` 余项）：消费式 argv 解析的判据。
//
// 覆盖：取值 / 别名 / 同名重复（最后一个生效）/ 整数解析 fail-closed / flag 不吃下一个 token /
// 位置参数 = 未消费项 / 就地收缩 argv（保持 `argv[argc] == nullptr`）。
//
// ⚠️ 本类是**消费式**（命中即把参数从 argv 移除）⇒ 每个用例自己搭一份**可写** argv，
//    并对"消费之后剩下什么"下断言 —— 那正是 `positionals()` 的语义来源。

#include <asg/config/command_line.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace
{

// 可写 argv 的最小载体：`CommandLine` 只**重排指针**、不改字符 ⇒ 用 `const_cast` 喂字符串字面量是安全的。
class Argv
{
public:
    explicit Argv(std::initializer_list<const char*> tokens)
    {
        storage_.reserve(tokens.size() + 1);
        for (const char* token : tokens)
        {
            storage_.push_back(const_cast<char*>(token));
        }
        storage_.push_back(nullptr); // C 约定
        argc_ = static_cast<int>(tokens.size());
    }

    Argv(const Argv&) = delete;
    Argv& operator=(const Argv&) = delete;

    [[nodiscard]] int* argc_ptr() noexcept { return &argc_; }
    [[nodiscard]] char** argv_ptr() noexcept { return storage_.data(); }
    [[nodiscard]] int argc() const noexcept { return argc_; }

private:
    std::vector<char*> storage_;
    int argc_ = 0;
};

} // namespace

TEST_CASE("config/command_line.h 取值 / 别名 / 同名重复", "[config][command_line]")
{
    Argv args{"prog", "-m", "d3d11", "--msaa", "4", "--msaa", "8", "-m", "vk"};
    asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());

    // 别名列表：`-m` / `--mode` 任一命中即算；同名出现多次 ⇒ **最后一个生效**。
    REQUIRE(command_line.value("gl", {"-m", "--mode"}) == std::string{"vk"});
    REQUIRE(command_line.value(1, {"--msaa"}) == 8);

    // 全部命中项都被消费 ⇒ 没有位置参数留下（`--mode` 没给过，不受影响）。
    REQUIRE(command_line.positionals().empty());
    REQUIRE(command_line.value("gl", {"--mode"}) == std::string{"gl"});
}

TEST_CASE("config/command_line.h flag 只吃自己 + 位置参数 = 未消费项", "[config][command_line]")
{
    Argv args{"prog", "a.gltf", "-q", "--msaa", "4", "b.gltf"};
    asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());

    REQUIRE(command_line.has({"-q", "--quad"})); // flag：**不动**紧随其后的 token
    REQUIRE(command_line.value(1, {"--msaa"}) == 4);

    const auto positionals = command_line.positionals();
    REQUIRE(positionals.size() == 2);
    REQUIRE(std::string{positionals.front()} == "a.gltf");
    // 模型路径的既有口径 = **最后一个**位置参数（与旧 `parse_model` 的"取最后一个非选项参数"一致）。
    REQUIRE(std::string{positionals.back()} == "b.gltf");
}

TEST_CASE("config/command_line.h 整数解析 fail-closed", "[config][command_line]")
{
    SECTION("非法整串 ⇒ warn + 回落 fallback（旧实现 `atoi` 会静默截成 4）")
    {
        Argv args{"prog", "--msaa", "4x"};
        asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());
        REQUIRE(command_line.value(1, {"--msaa"}) == 1);
        REQUIRE(command_line.positionals().empty()); // 非法值**照样被消费**，否则会污染位置参数
    }

    SECTION("缺值 ⇒ 回落 fallback，且不越界")
    {
        Argv args{"prog", "--msaa"};
        asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());
        REQUIRE(command_line.value(1, {"--msaa"}) == 1);
    }

    SECTION("负值 / 零原样返回（钳制是调用方的策略，不是解析器的）")
    {
        Argv args{"prog", "--threads", "-1"};
        asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());
        REQUIRE(command_line.value(0, {"--threads"}) == -1);
    }

    SECTION("未出现的选项 ⇒ fallback（不误伤后面那个值的语义）")
    {
        Argv args{"prog", "model.gltf"};
        asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());
        REQUIRE(command_line.value(1, {"--msaa"}) == 1);
        REQUIRE(command_line.positionals().size() == 1);
    }
}

TEST_CASE("config/command_line.h 就地收缩 argv（保持 argv[argc] == nullptr）", "[config][command_line]")
{
    Argv args{"prog", "-m", "gl", "model.gltf"};
    asg::CommandLine command_line(args.argc_ptr(), args.argv_ptr());

    REQUIRE(command_line.value("vk", {"-m"}) == std::string{"gl"});

    REQUIRE(command_line.argc() == 2);
    REQUIRE(std::string{command_line[0]} == "prog");
    REQUIRE(std::string{command_line[1]} == "model.gltf");
    REQUIRE(command_line[2] == nullptr); // C 约定：argv[argc] == nullptr
    REQUIRE(args.argc() == 2);           // 底层 argc 同步收缩（消费式口径）
}
