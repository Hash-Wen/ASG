// gltf_fuzz —— glTF 读器的**便携变异 fuzzer**（v7 `V7.7`）。
//
// 为什么不用 libFuzzer：本项目主用 MSVC（libFuzzer 只在 clang 上有），且读器只需 CPU、无需 GPU。
// 这里用"种子 + 随机变异 + 反复读入"的**便携驱动**：任何崩溃 / 未定义行为都由进程异常退出暴露
// （配合 ASAN 构建效果最好：`-DASG_SANITIZE=address`，见根 CMakeLists）。
//
// 种子 = 用写出器程序化产一个**合法** glTF（box）+ 同目录 `.bin`（相对引用可解析）；
// 变异只动 `.gltf` 的 JSON 文本（读器的主要攻击面），不碰 `.bin`。
//
// 用法：gltf_fuzz [--iterations N] [--dir TMP]
// 判据：全部迭代跑完且进程正常退出 ⇒ 通过；崩溃 ⇒ 非零退出（ctest 判失败）。

#include <asg/io/gltf.h>
#include <asg/nodes/geometry.h>        // `create_box()` 返回 `ref_ptr<Geometry>` ⇒ 需完整类型
#include <asg/nodes/geometry_builder.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>

namespace
{
std::string read_text(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void write_text(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream out(path, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

// 随机变异：位翻转 / 随机字节 / 截断 / 插入 / 删除 / 重复片段（制造重复键、越界值、坏 JSON）。
void mutate(std::string& text, std::mt19937& rng)
{
    if (text.empty())
    {
        return;
    }
    std::uniform_int_distribution<int> op_dist(0, 5);
    const int ops = 1 + static_cast<int>(rng() % 6u);
    for (int n = 0; n < ops; ++n)
    {
        if (text.empty())
        {
            return;
        }
        switch (op_dist(rng))
        {
        case 0: // 位翻转
        {
            const std::size_t i = rng() % text.size();
            text[i] = static_cast<char>(text[i] ^ (1 << (rng() % 8u)));
            break;
        }
        case 1: // 随机字节
        {
            const std::size_t i = rng() % text.size();
            text[i] = static_cast<char>(rng() & 0xFFu);
            break;
        }
        case 2: // 截断
        {
            text.resize(rng() % text.size());
            break;
        }
        case 3: // 插入
        {
            const std::size_t i = rng() % text.size();
            text.insert(i, 1, static_cast<char>(rng() & 0xFFu));
            break;
        }
        case 4: // 删除
        {
            const std::size_t i = rng() % text.size();
            text.erase(i, 1);
            break;
        }
        default: // 复制一段
        {
            const std::size_t i = rng() % text.size();
            const std::size_t len = std::min<std::size_t>(1 + rng() % 16u, text.size() - i);
            text.insert(i, text.substr(i, len));
            break;
        }
        }
    }
}
} // namespace

int main(int argc, char** argv)
{
    int iterations = 300;
    std::filesystem::path dir = std::filesystem::temp_directory_path() / "asg_gltf_fuzz";
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--iterations" && i + 1 < argc)
        {
            iterations = std::atoi(argv[++i]);
        }
        else if (arg == "--dir" && i + 1 < argc)
        {
            dir = argv[++i];
        }
    }
    if (iterations <= 0)
    {
        std::fprintf(stderr, "[gltf_fuzz] --iterations must be > 0\n");
        return 2;
    }
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);

    // 种子：写出器产一个合法 glTF（+ 同目录 .bin）。
    const auto seed_path = dir / "seed.gltf";
    {
        auto box = asg::create_box();
        asg::GltfWriteOptions options;
        if (!asg::write_gltf(box, seed_path.string(), options))
        {
            std::fprintf(stderr, "[gltf_fuzz] seed write failed\n");
            return 2;
        }
    }
    const std::string seed = read_text(seed_path);
    if (seed.empty())
    {
        std::fprintf(stderr, "[gltf_fuzz] empty seed\n");
        return 2;
    }

    std::mt19937 rng(0xC0FFEEu);
    const auto fuzz_path = dir / "fuzz.gltf";
    int parsed = 0;
    for (int n = 0; n < iterations; ++n)
    {
        std::string text = seed;
        mutate(text, rng);
        write_text(fuzz_path, text);
        if (asg::read_gltf(fuzz_path.string()) != nullptr)
        {
            ++parsed;
        }
        if ((n + 1) % 100 == 0)
        {
            std::printf("[gltf_fuzz] %d/%d (%d parsed ok)\n", n + 1, iterations, parsed);
        }
    }
    std::printf("[gltf_fuzz] done: %d iterations, %d parsed ok\n", iterations, parsed);
    std::filesystem::remove_all(dir, ec);
    return 0;
}
