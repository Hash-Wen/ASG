// 单元测试入口。
//
// 测试策略：
// - 当前处于「最小可用 Viewer」阶段，M1（nodes 域）已完成 Node/Group/Geometry，
//   M2（app 域）已完成 Camera/View。
// - 本文件覆盖已实现模块的针对性测试：core 的 type_name、nodes 的场景图遍历与
//   Geometry 顶点存取、app 的 Camera 矩阵与 View 配对。
// - 后续随 roadmap（M3~M5）推进，按模块逐步补充测试。

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/core/array.h>
#include <pls/core/data.h>
#include <pls/core/mipmap_layout.h>
#include <pls/core/result.h>
#include <pls/core/status.h>
#include <pls/core/type_name.h>
#include <pls/core/visitor.h>
#include <pls/io/format.h>
#include <pls/io/input.h>
#include <pls/io/logger.h>
#include <pls/io/object_factory.h>
#include <pls/io/options.h>
#include <pls/io/output.h>
#include <pls/io/read.h>
#include <pls/io/reader_writer.h>
#include <pls/io/write.h>
#include <pls/io/ascii_input.h>
#include <pls/io/ascii_output.h>
#include <pls/io/binary_input.h>
#include <pls/io/binary_output.h>
#include <pls/io/path.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/geometry_builder.h>
#include <pls/nodes/group.h>
#include <pls/state/image.h>
#include <pls/state/sampler.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <limits>
#include <sstream>
#include <string>

TEST_CASE("type_name 返回可读类型名", "[core][type_name]")
{
    REQUIRE(pls::type_name<int>() == "int");
    REQUIRE(pls::type_name<float>() == "float");
    REQUIRE(pls::type_name<double>() == "double");
}

// M1 验收：能构建 Group -> [Geometry, Group -> Geometry] 树，Visitor 遍历能触达所有叶子。
TEST_CASE("M1 场景图遍历触达所有叶子", "[nodes][group][geometry]")
{
    // 场景树：root(Group) -> [ geom1(Geometry), sub(Group) -> geom2(Geometry) ]。
    // C1 分离数组：位置/颜色各一个 vec3 数组。
    auto geom1 = pls::Geometry::create();
    geom1->vertex_array = pls::Vec3Array::create({
        pls::vec3{0.0f, 0.0f, 0.0f},
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
    });
    geom1->color_array = pls::Vec3Array::create({
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 0.0f, 1.0f},
    });

    auto geom2 = pls::Geometry::create();
    geom2->vertex_array = pls::Vec3Array::create({
        pls::vec3{-1.0f, 0.0f, 0.0f},
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, -1.0f, 0.0f},
    });
    geom2->color_array = pls::Vec3Array::create({
        pls::vec3{1.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 1.0f},
        pls::vec3{1.0f, 0.0f, 1.0f},
    });

    auto sub = pls::Group::create();
    sub->add_child(geom2);

    auto root = pls::Group::create();
    root->add_child(geom1);
    root->add_child(sub);

    // 统计访问者：覆写关心的 Group / Geometry 重载。apply(Group&) 内显式调用
    // traverse 递归下钻（VSG 语义：accept 只做一次双重派发，递归由访问者驱动）。
    struct CountingVisitor : pls::Visitor
    {
        int group_count = 0;
        int geometry_count = 0;

        void apply(pls::Group& group) override
        {
            ++group_count;
            group.traverse(*this);
        }

        void apply(pls::Geometry&) override { ++geometry_count; }
    } visitor;

    root->accept(visitor);

    REQUIRE(visitor.group_count == 2);     // root + sub
    REQUIRE(visitor.geometry_count == 2);  // geom1 + geom2
}

// Geometry 分离顶点数组：公有成员直接读写、assign 便捷设置（仅顶点位置）。
TEST_CASE("Geometry 顶点数组存取", "[nodes][geometry]")
{
    auto geom = pls::Geometry::create();
    geom->vertex_array = pls::Vec3Array::create({
        pls::vec3{0.0f, 0.0f, 0.0f},
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
    });
    geom->color_array = pls::Vec3Array::create({
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 0.0f, 1.0f},
    });

    // 分离数组成员直接访问（对齐 VSG 公有成员风格；成员静态类型为 Data，
    // 数组特有接口经 cast<Array 派生> 取回）。
    REQUIRE(geom->vertex_array->cast<pls::Vec3Array>()->size() == 3);
    REQUIRE(geom->vertex_array->cast<pls::Vec3Array>()->at(0) == pls::vec3{0.0f, 0.0f, 0.0f});
    REQUIRE(geom->color_array->cast<pls::Vec3Array>()->at(0) == pls::vec3{1.0f, 0.0f, 0.0f});

    // tex_coord_array / indices 成员同样可写（C4 纹理 / D4 DrawIndexed 起用）。
    geom->tex_coord_array = pls::Vec2Array::create({pls::vec2{0.0f, 0.0f}});
    geom->indices = pls::UShortArray::create({0, 1, 2});
    REQUIRE(geom->tex_coord_array->cast<pls::Vec2Array>()->size() == 1);
    REQUIRE(geom->indices->cast<pls::UShortArray>()->at(2) == 2);

    // 便捷 assign：仅替换顶点位置数组（move 语义）。
    geom->assign(pls::Vec3Array::create({
        pls::vec3{0.5f, 0.5f, 0.5f},
    }));

    REQUIRE(geom->vertex_array->cast<pls::Vec3Array>()->size() == 1);
    REQUIRE(geom->vertex_array->cast<pls::Vec3Array>()->at(0) == pls::vec3{0.5f, 0.5f, 0.5f});
    // assign 不影响其它分离数组成员。
    REQUIRE(geom->color_array->cast<pls::Vec3Array>()->size() == 3);
    REQUIRE(geom->indices->cast<pls::UShortArray>()->at(2) == 2);
}

// M2 验收：Camera 能产出投影/视图矩阵（复用 maths::perspective/lookAt）。
TEST_CASE("Camera 投影与视图矩阵", "[app][camera]")
{
    auto camera = pls::Camera::create();

    // 默认单位矩阵。
    REQUIRE(camera->projection_matrix() == pls::mat4{});

    // 反深度透视投影：m(2,3) = -1（透视符号项）、m(3,3) = 0（透视除法项）。
    camera->set_perspective(1.5707963f, 1.0f, 0.1f, 100.0f);
    REQUIRE(camera->projection_matrix()(2, 3) == -1.0f);
    REQUIRE(camera->projection_matrix()(3, 3) == 0.0f);

    // 视图矩阵：lookAt 把 eye 变换到原点。
    const pls::vec3 eye{0.0f, 0.0f, 1.0f};
    camera->set_look_at(eye, pls::vec3{0.0f, 0.0f, 0.0f}, pls::vec3{0.0f, 1.0f, 0.0f});
    const pls::vec3 transformed = camera->view_transform() * eye;
    REQUIRE(transformed[0] == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(transformed[1] == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(transformed[2] == Catch::Approx(0.0f).margin(1e-5f));
}

// M2 验收：View 能配对相机与场景子图。
TEST_CASE("View 配对相机与场景子图", "[app][view]")
{
    auto camera = pls::Camera::create();
    auto scene = pls::Group::create();
    auto geom = pls::Geometry::create();
    geom->vertex_array = pls::Vec3Array::create({
        pls::vec3{0.0f, 0.0f, 0.0f},
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
    });
    scene->add_child(geom);

    auto view = pls::View::create(camera, scene);

    // 相机配对正确。
    REQUIRE(view->camera() == camera);

    // 场景子图作为子节点加入（View 继承 Group）。
    REQUIRE(view->children().size() == 1);
    REQUIRE(view->children()[0] == scene);

    // 替换相机。
    auto camera2 = pls::Camera::create();
    view->set_camera(camera2);
    REQUIRE(view->camera() == camera2);
}

// ---------------------------------------------------------------------------
// io 迁移阶段 1~3 验收测试
// ---------------------------------------------------------------------------

// 捕获日志内容的测试用 Logger：把消息与级别记下来，便于断言。
// 用于验证级别过滤、格式串格式化，以及 fatal 不终止进程。
class CaptureLogger : public pls::Inherit<pls::Logger, CaptureLogger>
{
public:
    std::string last_message;
    pls::Logger::Level last_level = pls::Logger::Off;
    int call_count = 0;

protected:
    ~CaptureLogger() override = default;

    void record(pls::Logger::Level level, const std::string_view& message)
    {
        last_level = level;
        last_message = message;
        ++call_count;
    }

    void debug_implementation(const std::string_view& message) override { record(pls::Logger::Debug, message); }
    void info_implementation(const std::string_view& message) override { record(pls::Logger::Info, message); }
    void warn_implementation(const std::string_view& message) override { record(pls::Logger::Warn, message); }
    void error_implementation(const std::string_view& message) override { record(pls::Logger::Error, message); }
    void fatal_implementation(const std::string_view& message) override { record(pls::Logger::Fatal, message); }
};

// 平台分隔符字符串：Windows 为 "\\"，POSIX 为 "/"。
//
// 必要性：append（operator/）与 lexically_normal 会用 Path::preferred_separator
// **重建**路径，分隔符被规范化；而直接用字符串构造的 Path 原样保留输入字符。
// 因此期望值必须按平台分隔符拼装，否则 Windows 下 "a/b" 与 "a\b" 不相等。
// 注意：**必须**用圆括号而非花括号构造。
// std::string{1, ch} 会优先匹配 initializer_list<char> 重载，产生两个字符
// （char(1) 与 ch）；std::string(1, ch) 才走 string(size_type, char)，得到单字符。
[[nodiscard]] std::string path_separator()
{
    return std::string(1, static_cast<char>(pls::Path::preferred_separator));
}

// 阶段 1 验收：Path 的常用路径操作。
TEST_CASE("Path 路径操作", "[io][path]")
{
    using pls::Path;

    REQUIRE(pls::file_path(Path("a/b/c.txt")) == Path("a/b"));
    REQUIRE(pls::file_extension(Path("a/b/c.txt")) == Path(".txt"));
    REQUIRE(pls::simple_filename(Path("a/b/c.txt")) == Path("c"));
    REQUIRE(pls::remove_extension(Path("a/b/c.txt")) == Path("a/b/c"));

    // 无扩展名：原样返回，扩展名为空。
    REQUIRE(pls::file_extension(Path("a/b/c")) == Path());
    REQUIRE(pls::remove_extension(Path("a/b/c")) == Path("a/b/c"));

    // 点号在目录名中（早于分隔符）时，不算文件扩展名。
    REQUIRE(pls::file_extension(Path("a.b/c")) == Path());
    REQUIRE(pls::simple_filename(Path("a.b/c")) == Path("c"));

    // 小写扩展名 + REST 附加串裁剪。
    REQUIRE(pls::lower_case_file_extension(Path("a/b/c.VSGT")) == Path(".vsgt"));
    REQUIRE(pls::lower_case_file_extension(Path("a/b/c.jpeg?g=42")) == Path(".jpeg"));
    REQUIRE(pls::lower_case_file_extension(Path("a/b/c.jpeg?g=42"), false) == Path(".jpeg?g=42"));

    // 相对路径记号判定。
    REQUIRE(pls::trailing_relative_path(Path(".")));
    REQUIRE(pls::trailing_relative_path(Path("..")));
    REQUIRE(pls::trailing_relative_path(Path("a/b/..")));
    REQUIRE_FALSE(pls::trailing_relative_path(Path("a/b")));

    // 路径拼接：/ 运算符自动补分隔符（分隔符经平台规范化）。
    REQUIRE(Path("a/b") / Path("c.txt") == Path("a/b" + path_separator() + "c.txt"));
}

// 阶段 1 验收：Path 的词法归一化（解析 . 与 ..）。
TEST_CASE("Path 词法归一化", "[io][path]")
{
    using pls::Path;
    const std::string sep = path_separator();

    // ".." 消解掉前一段。
    REQUIRE(Path("a/b/../c").lexically_normal() == Path("a" + sep + "c"));
    // "." 表示当前目录，直接删除。
    REQUIRE(Path("a/./b").lexically_normal() == Path("a" + sep + "b"));
    // 末段 ".." 被消解后，原路径语义上是目录，故结果保留尾部分隔符。
    REQUIRE(Path("a/b/..").lexically_normal() == Path("a" + sep));
}

// 阶段 2 验收：maths 类型的 std::formatter 特化。
TEST_CASE("formatter 特化输出", "[io][format]")
{
    using namespace pls;

    REQUIRE(std::format("{}", vec3{1.0f, 2.0f, 3.0f}) == "(1, 2, 3)");
    REQUIRE(std::format("{}", vec2{1.0f, 2.0f}) == "(1, 2)");
    REQUIRE(std::format("{}", vec4{1.0f, 2.0f, 3.0f, 4.0f}) == "(1, 2, 3, 4)");

    // Path 统一按 UTF-8 文本输出。
    REQUIRE(std::format("{}", Path("a/b.txt")) == "a/b.txt");

    // 矩阵按数学书写习惯逐行输出（存储为列主序，输出转置为行）。
    const std::string mat3_text = std::format("{}", mat3{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(mat3_text.find("1 0 0") != std::string::npos);
}

// 阶段 3 验收：Logger 级别过滤。
TEST_CASE("Logger 级别过滤", "[io][logger]")
{
    auto original = pls::Logger::instance();
    auto capture = CaptureLogger::create();
    pls::Logger::instance() = capture;

    capture->level = pls::Logger::Warn;

    // 低于 Warn 的级别应被过滤（不调用实现）。
    capture->call_count = 0;
    capture->debug("d");
    capture->info("i");
    REQUIRE(capture->call_count == 0);

    // Warn 及以上应通过。
    capture->warn("w");
    REQUIRE(capture->call_count == 1);
    REQUIRE(capture->last_level == pls::Logger::Warn);
    REQUIRE(capture->last_message == "w");

    capture->error("e");
    REQUIRE(capture->call_count == 2);
    REQUIRE(capture->last_level == pls::Logger::Error);

    // 恢复原 Logger，避免影响其他测试。
    pls::Logger::instance() = original;
}

// 阶段 3 验收：格式串接口（std::format_string 编译期校验，支持 PLS 数学类型）。
TEST_CASE("Logger 格式串", "[io][logger]")
{
    auto original = pls::Logger::instance();
    auto capture = CaptureLogger::create();
    pls::Logger::instance() = capture;
    capture->level = pls::Logger::All;

    // 基础类型混排。
    capture->info("count={} pi={}", 42, 3.14);
    REQUIRE(capture->last_message == "count=42 pi=3.14");

    // PLS 数学类型走 formatter 特化。
    capture->info("v={}", pls::vec3{1.0f, 2.0f, 3.0f});
    REQUIRE(capture->last_message == "v=(1, 2, 3)");

    // log() 按指定级别分派。
    capture->log(pls::Logger::Error, "boom");
    REQUIRE(capture->last_level == pls::Logger::Error);
    REQUIRE(capture->last_message == "boom");

    pls::Logger::instance() = original;
}

// 阶段 3 验收（关键设计决策）：fatal 仅输出，**不终止进程**。
// PLS 是 SHARED 库，终止宿主进程是使用方的权利；fatal 只负责「告知严重性」。
TEST_CASE("Logger fatal 不终止进程", "[io][logger]")
{
    auto original = pls::Logger::instance();
    auto capture = CaptureLogger::create();
    pls::Logger::instance() = capture;
    capture->level = pls::Logger::All;

    capture->fatal("unrecoverable but not fatal to the process");

    // 若 fatal 调用 abort/exit，本行不会被执行。
    REQUIRE(capture->last_level == pls::Logger::Fatal);
    REQUIRE(capture->last_message == "unrecoverable but not fatal to the process");

    pls::Logger::instance() = original;
}

// ---------------------------------------------------------------------------
// io 阶段 5：Options 域
// ---------------------------------------------------------------------------

TEST_CASE("Options 默认值与默认坐标系表", "[io][options]")
{
    auto options = pls::Options::create();
    REQUIRE(options->paths.empty());
    REQUIRE(options->check_filename_hint == pls::Options::FindFileHint::CheckOriginalFilenameExistsFirst);
    REQUIRE(options->scene_coordinate_convention == pls::CoordinateConvention::ZUp);
    REQUIRE(options->map_rgb_to_rgba_hint);
    REQUIRE(!options->extension_hint);
    REQUIRE(!options->find_file_callback);

    // 默认格式坐标系表：glTF/Collada 约定 Y 轴向上，STL/OBJ 无强约定。
    REQUIRE(options->format_coordinate_conventions.at(".gltf") == pls::CoordinateConvention::YUp);
    REQUIRE(options->format_coordinate_conventions.at(".glb") == pls::CoordinateConvention::YUp);
    REQUIRE(options->format_coordinate_conventions.at(".dae") == pls::CoordinateConvention::YUp);
    REQUIRE(options->format_coordinate_conventions.at(".stl") == pls::CoordinateConvention::NoPreference);
    REQUIRE(options->format_coordinate_conventions.at(".obj") == pls::CoordinateConvention::NoPreference);
}

TEST_CASE("Options 拷贝与 compare", "[io][options]")
{
    auto a = pls::Options::create();
    a->paths = {"assets", "data"};
    a->extension_hint = ".obj";
    a->check_filename_hint = pls::Options::FindFileHint::OnlyCheckPaths;
    a->scene_coordinate_convention = pls::CoordinateConvention::YUp;

    auto b = pls::Options::create(*a);
    REQUIRE(b != a);
    REQUIRE(b->paths == a->paths);
    REQUIRE(b->extension_hint == a->extension_hint);
    REQUIRE(b->check_filename_hint == a->check_filename_hint);
    REQUIRE(b->scene_coordinate_convention == a->scene_coordinate_convention);
    REQUIRE(a->compare(*b) == 0);
    REQUIRE(a->compare(*a) == 0);

    // 内容不同 → 三态比较非零。
    b->paths.push_back("extra");
    REQUIRE(a->compare(*b) != 0);
}

TEST_CASE("find_file 支持 Options", "[io][options]")
{
    // 1) 自定义回调分流：非空即直接返回，不碰文件系统。
    auto callback_options = pls::Options::create();
    callback_options->find_file_callback = [](const pls::Path&, const pls::Options*) { return pls::Path("callback-hit"); };
    REQUIRE(pls::find_file("any-name", callback_options.get()) == pls::Path("callback-hit"));

    // 2) paths 搜索：临时目录命中/未命中。
    const pls::Path temp_dir = "pls_test_tmp";
    pls::make_directory(temp_dir);
    const pls::Path test_file = temp_dir / "dummy.txt";
    if (auto* f = pls::fopen(test_file, "w"))
    {
        std::fputs("hello", f);
        std::fclose(f);
    }

    auto options = pls::Options::create();
    options->paths = {temp_dir};
    REQUIRE(pls::find_file("dummy.txt", options.get()) == test_file);
    REQUIRE(!pls::find_file("missing.txt", options.get()));

    // 3) OnlyCheckPaths：只搜 paths，即使原文件名存在于工作目录也不直查。
    options->check_filename_hint = pls::Options::FindFileHint::OnlyCheckPaths;
    options->paths = {"not_exist_dir"};
    REQUIRE(!pls::find_file("dummy.txt", options.get()));

    // 清理临时目录（文件一并删除）。
    std::filesystem::remove_all(temp_dir.wstring());
}

TEST_CASE("prepend_path_to_options_if_required", "[io][options]")
{
    auto options = pls::Options::create();
    options->paths = {"assets"};

    // 带目录前缀 → 复制并头部插入该目录。
    auto duplicated = pls::prepend_path_to_options_if_required("dir/sub/file.obj", options);
    REQUIRE(duplicated != options);
    REQUIRE(duplicated->paths.size() == 2);
    REQUIRE(duplicated->paths.front() == "dir/sub");
    REQUIRE(duplicated->paths.back() == "assets");

    // 纯文件名 → 直接复用原对象，无拷贝。
    auto same = pls::prepend_path_to_options_if_required("file.obj", options);
    REQUIRE(same == options);
}

TEST_CASE("compatible_extension", "[io][options]")
{
    auto options = pls::Options::create();

    // 按文件名小写扩展名判定。
    REQUIRE(pls::compatible_extension(pls::Path("model.obj"), options.get(), ".obj", ".gltf"));
    REQUIRE(!pls::compatible_extension(pls::Path("model.obj"), options.get(), ".gltf"));

    // extension_hint 是备用扩展名：hint 命中即 true；未命中则回退文件名扩展名判断。
    options->extension_hint = ".gltf";
    REQUIRE(pls::compatible_extension(pls::Path("model.obj"), options.get(), ".gltf")); // hint 命中
    REQUIRE(pls::compatible_extension(pls::Path("model.obj"), options.get(), ".obj"));  // hint 未命中 → 文件名 .obj 命中
    REQUIRE(!pls::compatible_extension(pls::Path("model.obj"), options.get(), ".dae")); // 均未命中

    // 无 filename 版本：只看 hint。
    REQUIRE(pls::compatible_extension(options.get(), ".gltf"));
    REQUIRE(!pls::compatible_extension(options.get(), ".obj"));
}

// ---------------------------------------------------------------------------
// io 阶段 4：ObjectFactory 域
// ---------------------------------------------------------------------------

TEST_CASE("ObjectFactory 注册与创建", "[io][object_factory]")
{
    auto& factory = pls::ObjectFactory::instance();
    REQUIRE(factory);

    // 单测间共享单例，先重置保证自足（不依赖测试执行顺序）。
    factory->clear();

    // 1) add<T>() 对 Object 自身：key 由 type_name<T>() 生成（"Object"），工厂走 T::create()。
    factory->add<pls::Object>();
    REQUIRE(factory->create("Object"));

    // 2) 派生类注册与转型：create 返回基类引用，cast<T>() 取回具体类型。
    factory->add<pls::Group>();
    auto group = factory->create("Group");
    REQUIRE(group);
    REQUIRE(group->cast<pls::Group>() != nullptr);

    // 3) 未注册类型：返回空 ref_ptr（不抛异常）。
    REQUIRE(!factory->create("NotExist"));

    // 4) 显式 key + 自定义工厂注册（扩展方场景，如未来 pls_data_bridge）。
    factory->add("custom", []() { return pls::Object::create(); });
    REQUIRE(factory->create("custom"));
    REQUIRE(factory->create_map().count("custom") == 1);

    factory->clear();
}

// ---------------------------------------------------------------------------
// core 域 Data 体系（Data / Array / MipmapLayout）
// ---------------------------------------------------------------------------

TEST_CASE("Array 创建、访问与迭代", "[core][data]")
{
    using Vec3 = pls::vec3; // Vec3<float> 别名：字面量直接构造为 float 元素

    // 1) initializer_list 构造 + 下标/at/data/set 访问。
    auto a = pls::Vec3Array::create({Vec3{1, 2, 3}, Vec3{4, 5, 6}});
    REQUIRE(a->size() == 2);
    REQUIRE(a->data_available());
    REQUIRE(!a->empty());
    REQUIRE(a->value_size() == sizeof(Vec3));
    REQUIRE(a->stride() == sizeof(Vec3));
    REQUIRE(a->contiguous());
    REQUIRE(a->dimensions() == 1);
    REQUIRE(a->width() == 2);
    REQUIRE(a->height() == 1);
    REQUIRE(a->depth() == 1);
    REQUIRE(a->value_count() == 2);
    REQUIRE(a->data_size() == 2 * sizeof(Vec3));

    REQUIRE(a->at(0) == Vec3{1, 2, 3});
    REQUIRE((*a)[1] == Vec3{4, 5, 6});
    a->set(0, Vec3{7, 8, 9});
    REQUIRE(a->at(0) == Vec3{7, 8, 9});

    // 2) stride_iterator 遍历。
    std::size_t count = 0;
    for (const auto& v : *a) { REQUIRE(v == a->at(count)); ++count; }
    REQUIRE(count == 2);

    // 3) create(n) + 填充构造函数。
    auto b = pls::Vec3Array::create(4, Vec3{0, 0, 0});
    REQUIRE(b->size() == 4);
    REQUIRE(b->at(2) == Vec3{0, 0, 0});

    // 4) data_pointer(i) 与 data(i) 一致性。
    REQUIRE(a->data_pointer(1) == static_cast<void*>(a->data(1)));
    REQUIRE(static_cast<const void*>(a->data_pointer(1)) == static_cast<const void*>(a->data(1)));
}

TEST_CASE("Array 拷贝构造、clone 与赋值", "[core][data]")
{
    using Vec3 = pls::vec3;

    auto a = pls::Vec3Array::create({Vec3{1, 1, 1}, Vec3{2, 2, 2}});

    // 拷贝构造：内容独立复制。
    auto b = pls::Vec3Array::create(*a);
    REQUIRE(b != a);
    REQUIRE(b->size() == a->size());
    REQUIRE(b->at(1) == Vec3{2, 2, 2});

    // clone（经 CopyOp 显式传参）。
    auto c = a->clone(pls::CopyOp{});
    REQUIRE(c);
    REQUIRE(c->cast<pls::Vec3Array>() != nullptr);
    REQUIRE(c->cast<pls::Vec3Array>()->at(0) == Vec3{1, 1, 1});

    // 赋值运算符：自赋值安全 + 内容复制。
    auto d = pls::Vec3Array::create(3, Vec3{9, 9, 9});
    *d = *a;
    REQUIRE(d->size() == 2);
    REQUIRE(d->at(0) == Vec3{1, 1, 1});
}

TEST_CASE("Array assign 与 data_release", "[core][data]")
{
    using Vec3 = pls::vec3;

    // 1) assign 接管外部内存：不负责释放（data_release 交还所有权）。
    auto external = new Vec3[2]{Vec3{1, 0, 0}, Vec3{0, 1, 0}};
    auto a = pls::Vec3Array::create();
    a->assign(2, external);
    REQUIRE(a->size() == 2);
    REQUIRE(a->at(1) == Vec3{0, 1, 0});

    void* released = a->data_release();
    REQUIRE(released == external);
    REQUIRE(!a->data_available());
    REQUIRE(a->size() == 0);
    delete[] external;

    // 2) assign 引用其它 Data 子区间（storage 模式）：不释放源数据。
    auto storage = pls::FloatArray::create({1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f});
    auto view = pls::FloatArray::create(storage, 1 * sizeof(float), sizeof(float), 3);
    REQUIRE(view->size() == 3);
    REQUIRE(view->at(0) == 2.0f);
    REQUIRE(view->at(2) == 4.0f);
    REQUIRE(view->storage() == storage.get());

    // storage 模式 data_release 返回 nullptr 且不释放源数据。
    REQUIRE(view->data_release() == nullptr);
    REQUIRE(storage->at(0) == 1.0f);
}

TEST_CASE("Array 分配策略与数据比较", "[core][data]")
{
    // 1) 显式 NewDelete 分配：析构走 delete[]。
    pls::Data::Properties props;
    props.allocator_type = pls::AllocatorType::NewDelete;
    auto a = pls::FloatArray::create(4, 1.5f, props);
    REQUIRE(a->at(2) == 1.5f);

    // 2) compare：内容相同 → 0；内容不同 → 非 0。
    //（allocator_type 参与 properties 比较，b 须用相同分配策略。）
    auto b = pls::FloatArray::create(4, 1.5f, props);
    REQUIRE(a->compare(*b) == 0);

    b->at(0) = 2.5f;
    REQUIRE(a->compare(*b) != 0);
}

TEST_CASE("Data 修改计数与动态属性", "[core][data]")
{
    auto a = pls::FloatArray::create({1.0f, 2.0f});

    pls::ModifiedCount mc;
    REQUIRE(a->different_modified_count(mc));
    REQUIRE(a->get_modified_count(mc));
    REQUIRE(!a->different_modified_count(mc));

    a->dirty();
    REQUIRE(a->different_modified_count(mc));
    REQUIRE(a->get_modified_count(mc));

    // 静态数据非动态；标记 DynamicData 后 dynamic() 为 true。
    REQUIRE(!a->dynamic());
    a->properties.data_variance = pls::DataVariance::DynamicData;
    REQUIRE(a->dynamic());
}

TEST_CASE("MipmapLayout 与含 mipmap 的元素计数", "[core][data]")
{
    using Vec3 = pls::vec3;

    auto a = pls::Vec3Array::create(64);
    a->properties.mip_levels = 2;
    a->properties.block_width = 4;
    a->properties.block_height = 4;

    // 无显式布局：x = width(64) × block_width(4) = 256 像素 → 64 块；
    // level1: x=128 → 32 块；合计 96。
    REQUIRE(a->compute_value_count_including_mipmaps() == 96);
    REQUIRE(a->size() == 96); // mip_levels > 1 时 size() 含 mipmap 总数

    // 显式布局：按布局各级像素尺寸向上取整到块尺寸累计。
    auto layout = pls::MipmapLayout::create(2);
    layout->set(0, {16, 4, 1});
    layout->set(1, {8, 2, 1});
    a->set_mipmap_layout(layout.get());

    // level0: ceil(16/4) × ceil(4/4) = 4 块；level1: ceil(8/4) × ceil(2/4) = 2 块；合计 6。
    REQUIRE(a->compute_value_count_including_mipmaps() == 6);
    REQUIRE(a->get_mipmap_layout() == layout.get());

    // pixel_extents 以布局首级为准。
    auto [w, h, d, layers] = a->pixel_extents();
    REQUIRE(w == 16);
    REQUIRE(h == 4);
    REQUIRE(d == 1);
    REQUIRE(layers == 1);

    // 清除布局后回退到自动计算。
    a->set_mipmap_layout(nullptr);
    REQUIRE(a->get_mipmap_layout() == nullptr);
    REQUIRE(a->compute_value_count_including_mipmaps() == 96);
}

TEST_CASE("face_depth_and_count", "[core][data]")
{
    auto a = pls::FloatArray::create(6);

    // 默认（Undefined）：{depth=1, 1}。
    auto [depth1, count1] = a->face_depth_and_count();
    REQUIRE(depth1 == 1);
    REQUIRE(count1 == 1);

    // Type2DArray：{1, depth()}；Array 是 1D，depth() 恒为 1（面数语义留待
    // Array2D/Image 落地后验证，C2 里程碑）。
    a->properties.image_view_type = pls::ImageViewType::Type2DArray;
    auto [depth2, count2] = a->face_depth_and_count();
    REQUIRE(depth2 == 1);
    REQUIRE(count2 == 1);
}

TEST_CASE("Array 类名与 ObjectFactory 注册", "[core][data]")
{
    // class_name() 与 type_name<Array<T>>() 一致（均去除 pls:: 前缀）。
    auto a = pls::Vec3Array::create();
    REQUIRE(a->class_name() == pls::type_name<pls::Array<pls::vec3>>());

    // ObjectFactory 可注册具体数组类型并按名创建。
    auto& factory = pls::ObjectFactory::instance();
    factory->clear();
    factory->add<pls::Vec3Array>();
    auto obj = factory->create(pls::type_name<pls::Array<pls::vec3>>());
    REQUIRE(obj);
    REQUIRE(obj->cast<pls::Vec3Array>() != nullptr);
    factory->clear();
}

// ---------------------------------------------------------------------------
// io 阶段 6：Input/Output 序列化核心
// ---------------------------------------------------------------------------

namespace
{

// 极简内存格式 stub：实现全部纯虚通道（数值走字节缓冲，string/Path 空实现
// 仅占位——真实格式在 io 阶段 8 ascii/binary 落地）。仅用于验证 Input/
// Output 基类机制与回调链，不做格式语义。
class StubInput : public pls::Input
{
public:
    using pls::Input::Input;
    std::vector<uint8_t> data;
    size_t pos = 0;

    bool match_property_name(const char*) override { return true; }
#define STUB_READ(TYPE) \
    void read(size_t num, TYPE* v) override \
    { \
        std::memcpy(v, data.data() + pos, num * sizeof(TYPE)); \
        pos += num * sizeof(TYPE); \
    }
    STUB_READ(int8_t)
    STUB_READ(uint8_t)
    STUB_READ(int16_t)
    STUB_READ(uint16_t)
    STUB_READ(int32_t)
    STUB_READ(uint32_t)
    STUB_READ(int64_t)
    STUB_READ(uint64_t)
    STUB_READ(float)
    STUB_READ(double)
    STUB_READ(pls::vec3)
#undef STUB_READ
    void read(size_t, std::string*) override {}
    void read(size_t, pls::Path*) override {}
    pls::ref_ptr<pls::Object> read() override { return {}; }
};

class StubOutput : public pls::Output
{
public:
    using pls::Output::Output;
    std::vector<uint8_t> data;
    std::vector<std::string> property_names;
    size_t newline_count = 0;

    void write_property_name(const char* name) override { property_names.push_back(name); }
    void write_end_of_line() override { ++newline_count; }
#define STUB_WRITE(TYPE) \
    void write(size_t num, const TYPE* v) override \
    { \
        const auto* bytes = reinterpret_cast<const uint8_t*>(v); \
        data.insert(data.end(), bytes, bytes + num * sizeof(TYPE)); \
    }
    STUB_WRITE(int8_t)
    STUB_WRITE(uint8_t)
    STUB_WRITE(int16_t)
    STUB_WRITE(uint16_t)
    STUB_WRITE(int32_t)
    STUB_WRITE(uint32_t)
    STUB_WRITE(int64_t)
    STUB_WRITE(uint64_t)
    STUB_WRITE(float)
    STUB_WRITE(double)
    STUB_WRITE(pls::vec3)
#undef STUB_WRITE
    void write(size_t, const std::string*) override {}
    void write(size_t, const pls::Path*) override {}
    void write(const pls::Object*) override {}
};

} // namespace

TEST_CASE("Input/Output 基类构造与去重映射", "[io][input][output]")
{
    auto factory = pls::ObjectFactory::instance();
    auto options = pls::Options::create();
    StubInput in{factory, options};
    REQUIRE(in.object_id_map[0] == nullptr); // 0 号 ID 保留给空对象
    REQUIRE(in.object_factory == factory);
    REQUIRE(in.options == options);

    StubOutput out{options};
    REQUIRE(out.object_id_map[nullptr] == 0);
    REQUIRE(out.object_id == 1);
    REQUIRE(out.options == options);
}

TEST_CASE("read_value/write_value 与 HasReadWrite", "[io][input][output]")
{
    // HasReadWrite：POD（vec3/int）无 read/write 成员 → false；
    // 继承 Object 且有 read/write 覆写的类型（Array）→ true。
    static_assert(!pls::HasReadWrite<pls::vec3>::value);
    static_assert(!pls::HasReadWrite<int>::value);
    static_assert(pls::HasReadWrite<pls::Vec3Array>::value);

    // 读侧：预填 1 个 uint32，read_value 经 match + 基础通道读回。
    StubInput in{pls::ObjectFactory::instance(), nullptr};
    uint32_t raw = 42;
    in.data.assign(reinterpret_cast<uint8_t*>(&raw), reinterpret_cast<uint8_t*>(&raw) + sizeof(raw));
    REQUIRE(in.read_value<uint32_t>("x") == 42);

    // 写侧：write_value 写属性名 + 4 字节 + 换行。
    StubOutput out;
    out.write_value<uint32_t>("answer", 7);
    REQUIRE(out.property_names == std::vector<std::string>{"answer"});
    REQUIRE(out.newline_count == 1);
    REQUIRE(out.data.size() == sizeof(uint32_t));
    uint32_t back = 0;
    std::memcpy(&back, out.data.data(), sizeof(uint32_t));
    REQUIRE(back == 7);
}

TEST_CASE("Data::write 序列化回调链", "[io][input][output]")
{
    auto a = pls::FloatArray::create({1.0f, 2.0f});
    StubOutput out;
    a->write(out); // 虚调用 Array::write = Data 元数据 + count + 元素
    // 9 个 Properties 字段 + count，按序写出（format…data_variance, count）。
    REQUIRE(out.property_names.size() == 10);
    REQUIRE(out.property_names[0] == "format");
    REQUIRE(out.property_names[8] == "data_variance");
    REQUIRE(out.property_names[9] == "count");
    REQUIRE(out.newline_count == 10);
    // 9 属性 uint32 + count uint32 + 2 个 float 元素。
    REQUIRE(out.data.size() == 9 * sizeof(uint32_t) + sizeof(uint32_t) + 2 * sizeof(float));
}

TEST_CASE("Data/Array::read 序列化回调链", "[io][input][output]")
{
    // 预填：9 个属性 uint32（format=7, stride=4, …）+ count=2 + 2 个 float。
    StubInput in{pls::ObjectFactory::instance(), nullptr};
    std::vector<uint8_t> buf;
    const uint32_t attrs[9] = {7, 4, 1, 0, 0, 0, 0, 0, 1};
    const uint32_t count = 2;
    const float elems[2] = {3.5f, 4.5f};
    buf.insert(buf.end(), reinterpret_cast<const uint8_t*>(attrs), reinterpret_cast<const uint8_t*>(attrs) + sizeof(attrs));
    buf.insert(buf.end(), reinterpret_cast<const uint8_t*>(&count), reinterpret_cast<const uint8_t*>(&count) + sizeof(count));
    buf.insert(buf.end(), reinterpret_cast<const uint8_t*>(elems), reinterpret_cast<const uint8_t*>(elems) + sizeof(elems));
    in.data = std::move(buf);

    auto a = pls::FloatArray::create();
    a->read(in);
    REQUIRE(a->properties.format == 7);
    REQUIRE(a->properties.stride == 4);
    REQUIRE(a->size() == 2);
    REQUIRE(a->at(0) == 3.5f);
    REQUIRE(a->at(1) == 4.5f);
}

TEST_CASE("Options::write 序列化回调链", "[io][input][output]")
{
    auto options = pls::Options::create();
    options->extension_hint = ".gltf";
    StubOutput out;
    options->write(out);
    REQUIRE(out.property_names.size() == 1);
    REQUIRE(out.property_names[0] == "extension_hint");
}

// ---------------------------------------------------------------------------
// io 阶段 7：读写分派 read / write / ReaderWriter
// ---------------------------------------------------------------------------

namespace
{

// stub 插件：支持 .stub 扩展名，read 成功返回 Options 对象（内容无关，仅验证分发）。
class StubReaderWriter : public pls::ReaderWriter
{
public:
    static pls::ref_ptr<StubReaderWriter> create() { return pls::ref_ptr<StubReaderWriter>{new StubReaderWriter()}; }

    pls::Result<pls::ref_ptr<pls::Object>> read(const pls::Path& filename, pls::ref_ptr<const pls::Options> options) const override
    {
        if (!pls::compatible_extension(filename, options.get(), ".stub")) return pls::StatusCode::NotSupported;
        return pls::ref_ptr<pls::Object>(pls::Options::create());
    }
    bool write(const pls::Object*, const pls::Path& filename, pls::ref_ptr<const pls::Options> options) const override
    {
        return pls::compatible_extension(filename, options.get(), ".stub");
    }

protected:
    ~StubReaderWriter() override = default;
};

// 返回错误的插件：模拟「识别格式但解析出错」。
class ErrorReaderWriter : public pls::ReaderWriter
{
public:
    static pls::ref_ptr<ErrorReaderWriter> create() { return pls::ref_ptr<ErrorReaderWriter>{new ErrorReaderWriter()}; }

    pls::Result<pls::ref_ptr<pls::Object>> read(const pls::Path& filename, pls::ref_ptr<const pls::Options> options) const override
    {
        if (!pls::compatible_extension(filename, options.get(), ".bad")) return pls::StatusCode::NotSupported;
        return pls::Status(pls::StatusCode::ParseError, "parse failed: " + filename.string());
    }
    bool write(const pls::Object*, const pls::Path&, pls::ref_ptr<const pls::Options>) const override { return false; }

protected:
    ~ErrorReaderWriter() override = default;
};

} // namespace

TEST_CASE("read 分发与插件注册", "[io][read][reader_writer]")
{
    // 1) options 为空：无插件可分派 → 返回 NotSupported。
    REQUIRE(pls::read("model.stub").status().code() == static_cast<int>(pls::StatusCode::NotSupported));

    // 2) 变参构造注册 stub 插件：.stub 命中返回对象，.obj 未命中返回 NotSupported。
    auto options = pls::Options::create(StubReaderWriter::create());
    REQUIRE(options->reader_writers.size() == 1);
    auto obj = pls::read("model.stub", options);
    REQUIRE(obj.is_ok());
    REQUIRE(pls::read("model.obj", options).is_error());

    // 3) add ×2 重载（ref_ptr 与裸指针），注册顺序即分派顺序。
    auto options2 = pls::Options::create();
    options2->add(StubReaderWriter::create());
    options2->add(StubReaderWriter::create().get());
    options2->add(static_cast<pls::ReaderWriter*>(nullptr)); // 空指针忽略
    REQUIRE(options2->reader_writers.size() == 2);
}

TEST_CASE("read 错误透传", "[io][read][reader_writer]")
{
    auto options = pls::Options::create(ErrorReaderWriter::create());
    auto result = pls::read("bad.bad", options);
    REQUIRE(result.is_error());
    REQUIRE(result.status().code() == static_cast<int>(pls::StatusCode::ParseError));
    REQUIRE(result.status().message() == "parse failed: bad.bad");

    // 未命中扩展名 → 插件返回 NotSupported → read 返回 NotSupported（区别于解析出错）。
    auto unsupported = pls::read("bad.obj", options);
    REQUIRE(unsupported.is_error());
    REQUIRE(unsupported.status().code() == static_cast<int>(pls::StatusCode::NotSupported));
}

TEST_CASE("write 分发", "[io][write][reader_writer]")
{
    auto options = pls::Options::create(StubReaderWriter::create());
    auto object = pls::Options::create();

    REQUIRE(pls::write(object, "out.stub", options));
    REQUIRE(!pls::write(object, "out.obj", options));
    REQUIRE(!pls::write(object, "out.stub")); // options 为空 → false
}

TEST_CASE("Options 拷贝与 compare 含 reader_writers", "[io][options][reader_writer]")
{
    auto a = pls::Options::create(StubReaderWriter::create());
    auto b = pls::Options::create(*a);
    REQUIRE(b->reader_writers.size() == 1);
    REQUIRE(b->reader_writers[0] == a->reader_writers[0]); // 浅拷贝共享插件实例
    REQUIRE(a->compare(*b) == 0);

    auto c = pls::Options::create(ErrorReaderWriter::create());
    REQUIRE(a->compare(*c) != 0); // 不同插件 → 比较非零

    auto d = pls::Options::create();
    REQUIRE(a->compare(*d) != 0); // 插件数不同 → 比较非零
}

// ---------------------------------------------------------------------------
// io 阶段 8：格式实现 ascii_input/output + binary_input/output
// ---------------------------------------------------------------------------

namespace
{

// round-trip 前置：注册可序列化类型（全局单例，clear 后重建保证自足）。
// 序列化写端写出 class_name() 完整名（"pls::Options"），ObjectFactory::create
// 有剥前缀兜底，故注册用 type_name<T>() 去前缀 key 即可。
void register_io_round_trip_types()
{
    auto& factory = pls::ObjectFactory::instance();
    factory->clear();
    factory->add<pls::Object>();
    factory->add<pls::Options>();
    factory->add<pls::Group>();
    factory->add<pls::Geometry>();
    factory->add<pls::Vec3Array>();
    factory->add<pls::Vec2Array>();
    factory->add<pls::UShortArray>();
    factory->add<pls::Vec4Array>();
    factory->add<pls::Image>();
    factory->add<pls::Sampler>();
}

} // namespace

TEST_CASE("AsciiOutput 文本形态", "[io][ascii][output]")
{
    std::stringstream ss;
    pls::AsciiOutput output(ss);
    auto options = pls::Options::create();
    options->extension_hint = ".gltf";
    output.write(options.get());

    // 形态：对象头 "id=N 类名" + "{ ... }" 嵌套块，属性缩进 2 空格，
    // Path 值引号包裹。内容无关的锚点断言（不锁死整体格式）。
    auto text = ss.str();
    REQUIRE(text.find("id=1 pls::Options") != std::string::npos);
    REQUIRE(text.find("extension_hint \".gltf\"") != std::string::npos);
}

TEST_CASE("Ascii round-trip Options", "[io][ascii][round_trip]")
{
    register_io_round_trip_types();

    std::stringstream ss;
    {
        pls::AsciiOutput output(ss);
        auto options = pls::Options::create();
        options->extension_hint = "assets/model.gltf";
        output.write(options.get());
    }

    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    auto obj = input.read();
    REQUIRE(obj);
    auto read_back = obj->cast<pls::Options>();
    REQUIRE(read_back);
    REQUIRE(read_back->extension_hint == "assets/model.gltf");
}

TEST_CASE("Ascii round-trip 共享引用去重与 nullptr", "[io][ascii][round_trip]")
{
    register_io_round_trip_types();

    std::stringstream ss;
    {
        pls::AsciiOutput output(ss);
        auto a = pls::Options::create();
        a->extension_hint = ".gltf";
        auto b = pls::Options::create();
        b->extension_hint = ".obj";
        output.write(a.get());
        output.write(b.get());
        output.write(a.get()); // 已见对象：只写引用 id
        output.write(nullptr); // nullptr：预置 id=0 引用
    }

    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    auto r1 = input.read();
    auto r2 = input.read();
    auto r3 = input.read();
    auto r4 = input.read();
    REQUIRE(r1);
    REQUIRE(r2);
    REQUIRE(r3 == r1); // 引用去重：读回同一实例
    REQUIRE(r3 != r2); // 不同对象
    REQUIRE(!r4);      // nullptr → 空
}

TEST_CASE("Ascii 字符串转义 round-trip", "[io][ascii][input][output]")
{
    // 写端仅转义 "、读端仅还原 \"（其余字符逐字符原样）：含引号/反斜杠/
    // 真实换行的字符串须逐字符往返一致。
    std::string original = "a\"b\\c\nd";
    std::stringstream ss;
    {
        pls::AsciiOutput output(ss);
        output.write(1, &original);
    }

    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    std::string read_back;
    input.read(1, &read_back);
    REQUIRE(read_back == original);
}

TEST_CASE("Ascii 数值通道与 NaN 兜底", "[io][ascii][input][output]")
{
    std::stringstream ss;
    {
        pls::AsciiOutput output(ss);
        const int32_t i = -42;
        output.write(1, &i);
        const uint32_t u = 123456;
        output.write(1, &u);
        const float f = 3.5f;
        output.write(1, &f);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        output.write(1, &nan);
    }

    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    int32_t i = 0;
    uint32_t u = 0;
    float f = 0.0f;
    double d = 1.0;
    input.read(1, &i);
    input.read(1, &u);
    input.read(1, &f);
    input.read(1, &d);
    REQUIRE(i == -42);
    REQUIRE(u == 123456);
    REQUIRE(f == 3.5f);
    REQUIRE(d == 0.0); // NaN 兜底写出 0.0
}

TEST_CASE("Ascii 未注册类名 → 空", "[io][ascii][input]")
{
    register_io_round_trip_types();

    // 手工拼一段未知类型文本：create 失败（剥前缀后仍未命中）→ warn + 空。
    std::stringstream ss;
    ss << " id=1 pls::DoesNotExist\n{\n}\n";
    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    REQUIRE(!input.read());
}

TEST_CASE("Binary round-trip Options", "[io][binary][round_trip]")
{
    register_io_round_trip_types();

    std::stringstream ss;
    {
        pls::BinaryOutput output(ss);
        auto options = pls::Options::create();
        options->extension_hint = "assets/model.gltf";
        output.write(options.get());
    }

    pls::BinaryInput input(ss, pls::ObjectFactory::instance());
    auto obj = input.read();
    REQUIRE(obj);
    auto read_back = obj->cast<pls::Options>();
    REQUIRE(read_back);
    REQUIRE(read_back->extension_hint == "assets/model.gltf");
}

TEST_CASE("Binary round-trip 共享引用与 nullptr", "[io][binary][round_trip]")
{
    register_io_round_trip_types();

    std::stringstream ss;
    {
        pls::BinaryOutput output(ss);
        auto a = pls::Options::create();
        a->extension_hint = ".gltf";
        auto b = pls::Options::create();
        b->extension_hint = ".obj";
        output.write(a.get());
        output.write(b.get());
        output.write(a.get()); // 已见对象：只写引用 id
        output.write(nullptr); // nullptr：预置 id=0 引用
    }

    pls::BinaryInput input(ss, pls::ObjectFactory::instance());
    auto r1 = input.read();
    auto r2 = input.read();
    auto r3 = input.read();
    auto r4 = input.read();
    REQUIRE(r1);
    REQUIRE(r2);
    REQUIRE(r3 == r1);
    REQUIRE(r3 != r2);
    REQUIRE(!r4);
}

TEST_CASE("Binary 数值/字符串/Path 通道", "[io][binary][input][output]")
{
    std::stringstream ss;
    {
        pls::BinaryOutput output(ss);
        const double d = 1.25;
        output.write(1, &d);
        const std::string s = "hello\nworld";
        output.write(1, &s);
        const pls::Path p = "dir/file.bin";
        output.write(1, &p);
    }

    pls::BinaryInput input(ss, pls::ObjectFactory::instance());
    double d = 0.0;
    std::string s;
    pls::Path p;
    input.read(1, &d);
    input.read(1, &s);
    input.read(1, &p);
    REQUIRE(d == 1.25);
    REQUIRE(s == "hello\nworld");
    REQUIRE(p == pls::Path("dir/file.bin"));
}

// ---------------------------------------------------------------------------
// io 阶段 9：引爆全库（各域 read/write + 树级 round-trip 验收）
// ---------------------------------------------------------------------------

namespace
{

// 构造一棵树级 round-trip 测试树：root → g1(3 顶点三角形)、g2(单点)、
// sub → g2（共享引用：同一 Geometry 挂 root 与 sub 两处）。
// 顶点用 6 位十进制精度内可精确表示的值（ascii round-trip 后逐位一致，
// compare 精确比较可过）。
pls::ref_ptr<pls::Group> make_round_trip_tree()
{
    auto root = pls::Group::create();

    // g1：四个分离数组成员全带（C1：tex_coord_array / indices 同样参与 round-trip）。
    auto g1 = pls::Geometry::create();
    g1->vertex_array = pls::Vec3Array::create({
        pls::vec3{0.5f, 0.5f, 0.0f},
        pls::vec3{0.5f, -0.5f, 0.0f},
        pls::vec3{-0.5f, 0.0f, 0.0f},
    });
    g1->color_array = pls::Vec3Array::create({
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 0.0f, 1.0f},
    });
    g1->tex_coord_array = pls::Vec2Array::create({
        pls::vec2{0.0f, 0.0f},
        pls::vec2{1.0f, 0.0f},
        pls::vec2{0.5f, 1.0f},
    });
    g1->indices = pls::UShortArray::create({0, 1, 2});

    auto g2 = pls::Geometry::create();
    g2->vertex_array = pls::Vec3Array::create({
        pls::vec3{0.0f, 0.0f, 0.0f},
    });
    g2->color_array = pls::Vec3Array::create({
        pls::vec3{1.0f, 1.0f, 1.0f},
    });

    auto sub = pls::Group::create();
    sub->add_child(g2);

    root->add_child(g1);
    root->add_child(g2);
    root->add_child(sub);
    return root;
}

} // namespace

TEST_CASE("Vec3 便捷通道 round-trip", "[io][vec3][round_trip]")
{
    // 阶段 9 回补的 vec3 便捷通道：逐分量读写（ascii 每分量一值可读、
    // binary 与连续 float 布局等价）。双格式逐位一致。
    const pls::vec3 src{0.5f, -1.25f, 2.0f};
    for (int pass = 0; pass < 2; ++pass)
    {
        std::stringstream ss;
        if (pass == 0)
        {
            pls::AsciiOutput output(ss);
            output.write(1, &src);
        }
        else
        {
            pls::BinaryOutput output(ss);
            output.write(1, &src);
        }

        pls::vec3 dst{};
        if (pass == 0)
        {
            pls::AsciiInput input(ss, pls::ObjectFactory::instance());
            input.read(1, &dst);
        }
        else
        {
            pls::BinaryInput input(ss, pls::ObjectFactory::instance());
            input.read(1, &dst);
        }
        REQUIRE(dst == src);
    }
}

TEST_CASE("Ascii 树级 round-trip Group+Geometry", "[io][ascii][round_trip][tree]")
{
    register_io_round_trip_types();

    auto root = make_round_trip_tree();
    std::stringstream ss;
    {
        pls::AsciiOutput output(ss);
        output.write(root.get());
    }

    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    auto obj = input.read();
    REQUIRE(obj);
    auto read_back = obj->cast<pls::Group>();
    REQUIRE(read_back);
    REQUIRE(read_back->compare(*root) == 0); // 树级内容相等

    // 共享引用去重：同一 Geometry 挂 root 与 sub 两处 → 读回同一实例。
    const auto& root_children = read_back->children();
    const auto& sub_children = root_children[2]->cast<pls::Group>()->children();
    REQUIRE(root_children.size() == 3);
    REQUIRE(sub_children.size() == 1);
    REQUIRE(root_children[1] == sub_children[0]);
}

TEST_CASE("Binary 树级 round-trip Group+Geometry", "[io][binary][round_trip][tree]")
{
    register_io_round_trip_types();

    auto root = make_round_trip_tree();
    std::stringstream ss;
    {
        pls::BinaryOutput output(ss);
        output.write(root.get());
    }

    pls::BinaryInput input(ss, pls::ObjectFactory::instance());
    auto obj = input.read();
    REQUIRE(obj);
    auto read_back = obj->cast<pls::Group>();
    REQUIRE(read_back);
    REQUIRE(read_back->compare(*root) == 0);

    // 共享引用去重（与 ascii 同款断言）。
    const auto& root_children = read_back->children();
    const auto& sub_children = root_children[2]->cast<pls::Group>()->children();
    REQUIRE(root_children[1] == sub_children[0]);
}

TEST_CASE("树 compare 内容差异", "[io][round_trip][compare]")
{
    register_io_round_trip_types();

    auto root = make_round_trip_tree();
    auto root2 = make_round_trip_tree();
    REQUIRE(root->compare(*root2) == 0); // 同构树相等

    // 顶点内容差异 → compare 非零（assign 仅替换位置数组，数量已不同）。
    auto g = root2->children()[0]->cast<pls::Geometry>();
    g->assign(pls::Vec3Array::create({
        pls::vec3{1.0f, 0.0f, 0.0f},
    }));
    REQUIRE(root->compare(*root2) != 0);

    // 子节点数量差异 → compare 非零。
    auto root3 = make_round_trip_tree();
    root3->add_child(pls::Geometry::create());
    REQUIRE(root->compare(*root3) != 0);
}

TEST_CASE("Vec3Array round-trip 真格式", "[io][round_trip][data]")
{
    // 阶段 6 只以 Stub 验证 Array 回调链；这里用真格式（ascii/binary）验证
    // Data::read/write + count + 逐元素 vec3 通道的完整往返。
    register_io_round_trip_types();

    auto array = pls::Vec3Array::create(3);
    (*array)[0] = {0.5f, 0.5f, 0.0f};
    (*array)[1] = {0.5f, -0.5f, 0.0f};
    (*array)[2] = {-0.5f, 0.0f, 0.0f};

    for (int pass = 0; pass < 2; ++pass)
    {
        std::stringstream ss;
        if (pass == 0)
        {
            pls::AsciiOutput output(ss);
            output.write(array.get());
        }
        else
        {
            pls::BinaryOutput output(ss);
            output.write(array.get());
        }

        pls::ref_ptr<pls::Object> obj;
        if (pass == 0)
        {
            pls::AsciiInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        else
        {
            pls::BinaryInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        REQUIRE(obj);
        auto read_back = obj->cast<pls::Vec3Array>();
        REQUIRE(read_back);
        REQUIRE(read_back->size() == 3);
        REQUIRE((*read_back)[0] == (*array)[0]);
        REQUIRE((*read_back)[1] == (*array)[1]);
        REQUIRE((*read_back)[2] == (*array)[2]);
    }
}

// ---------------------------------------------------------------------------
// state 域 Image / Sampler（C2 新建，roadmap_v2.md C2）
// ---------------------------------------------------------------------------

TEST_CASE("Sampler 默认值与修改", "[state][sampler]")
{
    auto sampler = pls::Sampler::create();
    REQUIRE(sampler->mag_filter == pls::Filter::Linear);
    REQUIRE(sampler->min_filter == pls::Filter::Linear);
    REQUIRE(sampler->address_mode_u == pls::AddressMode::Repeat);
    REQUIRE(sampler->address_mode_v == pls::AddressMode::Repeat);
    REQUIRE(sampler->address_mode_w == pls::AddressMode::Repeat);
    REQUIRE(sampler->max_anisotropy == Catch::Approx(0.0f));

    // 修改后克隆：纯配置值复制，compare 相等。
    sampler->mag_filter = pls::Filter::Nearest;
    sampler->address_mode_w = pls::AddressMode::ClampToEdge;
    sampler->max_anisotropy = 8.0f;
    auto copy = sampler->clone();
    REQUIRE(copy->cast<pls::Sampler>());
    REQUIRE(copy->compare(*sampler) == 0);
}

TEST_CASE("Sampler round-trip", "[io][round_trip][state]")
{
    register_io_round_trip_types();

    auto sampler = pls::Sampler::create();
    sampler->min_filter = pls::Filter::Nearest;
    sampler->address_mode_u = pls::AddressMode::ClampToEdge;
    sampler->max_anisotropy = 4.0f;

    for (int pass = 0; pass < 2; ++pass)
    {
        std::stringstream ss;
        if (pass == 0)
        {
            pls::AsciiOutput output(ss);
            output.write(sampler.get());
        }
        else
        {
            pls::BinaryOutput output(ss);
            output.write(sampler.get());
        }

        pls::ref_ptr<pls::Object> obj;
        if (pass == 0)
        {
            pls::AsciiInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        else
        {
            pls::BinaryInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        REQUIRE(obj);
        auto read_back = obj->cast<pls::Sampler>();
        REQUIRE(read_back);
        REQUIRE(read_back->compare(*sampler) == 0);
    }
}

TEST_CASE("Image 构造继承 format 与 round-trip", "[io][round_trip][state]")
{
    register_io_round_trip_types();

    // data 自带 format（properties.format）→ Image 构造继承；无数据时 format 为 0。
    auto data = pls::Vec3Array::create(2);
    data->properties.format = 44; // VK_FORMAT_R8G8B8A8_UNORM
    (*data)[0] = {0.5f, 0.5f, 0.0f};
    (*data)[1] = {0.5f, -0.5f, 0.0f};

    auto image = pls::Image::create(data);
    REQUIRE(image->data == data);
    REQUIRE(image->format == 44);

    // 克隆（CopyOp 默认浅拷贝：data 共享）compare 相等。
    auto cloned = image->clone();
    REQUIRE(cloned->cast<pls::Image>());
    REQUIRE(cloned->compare(*image) == 0);

    for (int pass = 0; pass < 2; ++pass)
    {
        std::stringstream ss;
        if (pass == 0)
        {
            pls::AsciiOutput output(ss);
            output.write(image.get());
        }
        else
        {
            pls::BinaryOutput output(ss);
            output.write(image.get());
        }

        pls::ref_ptr<pls::Object> obj;
        if (pass == 0)
        {
            pls::AsciiInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        else
        {
            pls::BinaryInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        REQUIRE(obj);
        auto read_back = obj->cast<pls::Image>();
        REQUIRE(read_back);
        REQUIRE(read_back->compare(*image) == 0);
        // data 内容经序列化完整往返（compare 已覆盖，再显式验证引用恢复）。
        REQUIRE(read_back->data);
    }
}

TEST_CASE("Image/Sampler compare 差异", "[state]")
{
    auto s1 = pls::Sampler::create();
    auto s2 = pls::Sampler::create();
    REQUIRE(s1->compare(*s2) == 0);
    s2->mag_filter = pls::Filter::Nearest;
    REQUIRE(s1->compare(*s2) != 0);

    auto i1 = pls::Image::create();
    auto i2 = pls::Image::create();
    REQUIRE(i1->compare(*i2) == 0);
    i2->format = 1;
    REQUIRE(i1->compare(*i2) != 0);
    i2->format = 0;
    i2->data = pls::Vec3Array::create(2);
    REQUIRE(i1->compare(*i2) != 0);
}

// ---------------------------------------------------------------------------
// C3 立方体生成器（roadmap_v2.md C3，对齐 VSG Builder::createBox）
// ---------------------------------------------------------------------------

TEST_CASE("create_box 默认单位盒结构", "[nodes][geometry][box]")
{
    auto geometry = pls::create_box();
    REQUIRE(geometry);

    auto vertices = geometry->vertex_array->cast<pls::Vec3Array>();
    auto texcoords = geometry->tex_coord_array->cast<pls::Vec2Array>();
    auto indices = geometry->indices->cast<pls::UShortArray>();
    REQUIRE(vertices);
    REQUIRE(texcoords);
    REQUIRE(indices);

    // 6 面 × 4 顶点 = 24 顶点；6 面 × 2 三角 × 3 索引 = 36 索引。
    REQUIRE(vertices->size() == 24);
    REQUIRE(texcoords->size() == 24);
    REQUIRE(indices->size() == 36);
    // C3 不产法线/颜色数组（D3 模型加载再接 normal）。
    REQUIRE(!geometry->color_array);

    // 默认单位立方体 [-0.5, 0.5]^3。
    for (size_t i = 0; i < vertices->size(); ++i)
    {
        REQUIRE((*vertices)[i].x >= -0.5f - 1e-6f);
        REQUIRE((*vertices)[i].x <= 0.5f + 1e-6f);
        REQUIRE((*vertices)[i].y >= -0.5f - 1e-6f);
        REQUIRE((*vertices)[i].y <= 0.5f + 1e-6f);
        REQUIRE((*vertices)[i].z >= -0.5f - 1e-6f);
        REQUIRE((*vertices)[i].z <= 0.5f + 1e-6f);
    }

    // 每面独立 UV：每面 4 个 UV 固定模式 (0,0)(1,0)(1,1)(0,1)，6 面全同。
    const pls::vec2 t00(0.0f, 0.0f);
    const pls::vec2 t10(1.0f, 0.0f);
    const pls::vec2 t11(1.0f, 1.0f);
    const pls::vec2 t01(0.0f, 1.0f);
    for (int face = 0; face < 6; ++face)
    {
        REQUIRE((*texcoords)[face * 4 + 0] == t00);
        REQUIRE((*texcoords)[face * 4 + 1] == t10);
        REQUIRE((*texcoords)[face * 4 + 2] == t11);
        REQUIRE((*texcoords)[face * 4 + 3] == t01);
    }

    // 36 索引：每面三角对 (0,1,2)(0,2,3)，基址偏移 4；全部落在 24 顶点范围内。
    for (int face = 0; face < 6; ++face)
    {
        const uint16_t base = static_cast<uint16_t>(face * 4);
        REQUIRE((*indices)[face * 6 + 0] == base + 0);
        REQUIRE((*indices)[face * 6 + 1] == base + 1);
        REQUIRE((*indices)[face * 6 + 2] == base + 2);
        REQUIRE((*indices)[face * 6 + 3] == base + 0);
        REQUIRE((*indices)[face * 6 + 4] == base + 2);
        REQUIRE((*indices)[face * 6 + 5] == base + 3);
    }
    for (size_t i = 0; i < indices->size(); ++i)
    {
        REQUIRE((*indices)[i] < 24);
    }
}

TEST_CASE("create_box 自定义包围盒", "[nodes][geometry][box]")
{
    auto geometry = pls::create_box(pls::box{pls::vec3{0.0f, 1.0f, 4.0f}, pls::vec3{2.0f, 3.0f, 6.0f}});
    auto vertices = geometry->vertex_array->cast<pls::Vec3Array>();
    REQUIRE(vertices);

    // 角点由 bb.min 与三轴全尺寸向量 dx/dy/dz 组合求得（对齐 VSG 8 角点公式）。
    REQUIRE((*vertices)[0] == pls::vec3(0.0f, 1.0f, 4.0f));        // front 面 v000 = min
    REQUIRE((*vertices)[2] == pls::vec3(2.0f, 1.0f, 6.0f));        // front 面 v101 = min + dx + dz
    REQUIRE((*vertices)[6] == pls::vec3(2.0f, 3.0f, 6.0f));        // right 面 v111 = max
    REQUIRE((*vertices)[23] == pls::vec3(0.0f, 3.0f, 6.0f));       // top 面最后一点 v011
    REQUIRE(geometry->indices->cast<pls::UShortArray>()->size() == 36);
}

TEST_CASE("create_box round-trip", "[io][round_trip][nodes][box]")
{
    register_io_round_trip_types();

    auto geometry = pls::create_box(pls::box{pls::vec3{-2.0f, -1.0f, 0.0f}, pls::vec3{2.0f, 1.0f, 4.0f}});

    std::stringstream ss;
    pls::AsciiOutput output(ss);
    output.write(geometry.get());

    pls::ref_ptr<pls::Object> obj;
    pls::AsciiInput input(ss, pls::ObjectFactory::instance());
    obj = input.read();
    REQUIRE(obj);

    auto read_back = obj->cast<pls::Geometry>();
    REQUIRE(read_back);
    // compare 已覆盖四成员内容（顶点/UV/索引逐元素）。
    REQUIRE(read_back->compare(*geometry) == 0);
}

// C4：Geometry 挂载 image/sampler 后，clone/compare/round-trip 完整往返。
TEST_CASE("Geometry 纹理挂载 round-trip", "[io][round_trip][nodes][state]")
{
    register_io_round_trip_types();

    // 构造带像素数据与采样参数的 Image/Sampler。
    auto pixel = pls::Vec4Array::create(2 * 2); // 2×2 像素
    pixel->properties.format = 37;              // VK_FORMAT_R8G8B8A8_UNORM
    pixel->properties.image_view_type = pls::ImageViewType::Type2D;
    (*pixel)[0] = pls::vec4(1.0f, 0.0f, 0.0f, 1.0f);
    (*pixel)[1] = pls::vec4(0.0f, 1.0f, 0.0f, 1.0f);
    (*pixel)[2] = pls::vec4(0.0f, 0.0f, 1.0f, 1.0f);
    (*pixel)[3] = pls::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    auto image = pls::Image::create(pixel);
    auto sampler = pls::Sampler::create();

    auto geometry = pls::create_box();
    geometry->image = image;
    geometry->sampler = sampler;

    // clone 默认浅拷贝：image/sampler 共享，compare 相等。
    auto cloned = geometry->clone();
    auto cloned_geometry = cloned->cast<pls::Geometry>();
    REQUIRE(cloned_geometry);
    REQUIRE(cloned_geometry->image == image);
    REQUIRE(cloned_geometry->sampler == sampler);
    REQUIRE(cloned_geometry->compare(*geometry) == 0);

    // round-trip：image/sampler 经对象引用序列化完整往返（共享引用去重）。
    for (int pass = 0; pass < 2; ++pass)
    {
        std::stringstream ss;
        if (pass == 0)
        {
            pls::AsciiOutput output(ss);
            output.write(geometry.get());
        }
        else
        {
            pls::BinaryOutput output(ss);
            output.write(geometry.get());
        }

        pls::ref_ptr<pls::Object> obj;
        if (pass == 0)
        {
            pls::AsciiInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        else
        {
            pls::BinaryInput input(ss, pls::ObjectFactory::instance());
            obj = input.read();
        }
        REQUIRE(obj);
        auto read_back = obj->cast<pls::Geometry>();
        REQUIRE(read_back);
        REQUIRE(read_back->compare(*geometry) == 0);
        REQUIRE(read_back->image);
        REQUIRE(read_back->sampler);
        REQUIRE(read_back->image->format == 37);
        // image 像素数据经序列化往返（compare 已覆盖，再显式验证引用恢复）。
        REQUIRE(read_back->image->data);
    }

    // compare 差异：image 不同 → 不相等。
    auto other = pls::create_box();
    REQUIRE(other->compare(*geometry) != 0);
}

// ---------------------------------------------------------------------------
// core 域 Status / Result（完整 core 目标：错误处理值类型体系）
// ---------------------------------------------------------------------------

namespace
{

// 自定义状态码域：验证 StatusCategory 继承点与跨工程扩展（模拟未来地球引擎）。
class GeoStatusCategory : public pls::StatusCategory
{
public:
    const char* name() const noexcept override { return "geo_engine"; }
    std::string message(int code) const override
    {
        switch (code)
        {
        case 404: return "NotFound";
        case 503: return "Unavailable";
        default: return "Unknown";
        }
    }
};

const pls::StatusCategory& geo_category()
{
    static const GeoStatusCategory category;
    return category;
}

} // namespace

TEST_CASE("Status 默认构造与成功判断", "[core][status]")
{
    pls::Status status;
    REQUIRE(status.is_ok());
    REQUIRE_FALSE(status.is_error());
    REQUIRE(status.code() == 0);
    REQUIRE(status.category() == nullptr);
    REQUIRE(status.message().empty());
    REQUIRE(status.to_string() == "ok");
}

TEST_CASE("Status 核心域错误", "[core][status]")
{
    pls::Status status(pls::StatusCode::FileError, "cannot open file");
    REQUIRE_FALSE(status.is_ok());
    REQUIRE(status.is_error());
    REQUIRE(status.code() == static_cast<int>(pls::StatusCode::FileError));
    REQUIRE(status.category() == &pls::status_category());
    REQUIRE(status.message() == "cannot open file");
    REQUIRE(status.to_string() == "[pls] FileError: cannot open file");

    // 无附加消息时省略冒号与消息。
    pls::Status not_found(pls::StatusCode::NotFound);
    REQUIRE(not_found.to_string() == "[pls] NotFound");
}

TEST_CASE("Status 自定义错误域", "[core][status]")
{
    pls::Status status(geo_category(), 404, "tile missing");
    REQUIRE_FALSE(status.is_ok());
    REQUIRE(status.code() == 404);
    REQUIRE(status.category() == &geo_category());
    REQUIRE(status.to_string() == "[geo_engine] NotFound: tile missing");
}

TEST_CASE("Status 相等与比较", "[core][status]")
{
    REQUIRE(pls::Status() == pls::Status(pls::StatusCode::Success));
    REQUIRE(pls::Status(pls::StatusCode::FileError) == pls::Status(pls::StatusCode::FileError));
    REQUIRE(pls::Status(pls::StatusCode::FileError) != pls::Status(pls::StatusCode::NotFound));
    // 不同域即使码相同也不相等。
    REQUIRE(pls::Status(pls::StatusCode::NotFound) != pls::Status(geo_category(), 404));

    // 自定义域 code=0 归一化为 Success（category=nullptr），与 Status::OK 严格相等，
    // 避免「成功态表示不唯一」导致 == 因域不一致而误判。
    REQUIRE(pls::Status(geo_category(), 0, "ok") == pls::Status::OK);
    REQUIRE(pls::Status(geo_category(), 0).category() == nullptr);
    REQUIRE(pls::Status(geo_category(), 0).is_ok());
}

TEST_CASE("Status 静态工厂方法", "[core][status]")
{
    // OK 常量与 ok() 静态方法：等价默认构造（Success）。
    REQUIRE(pls::Status::OK.is_ok());
    REQUIRE(pls::Status::OK == pls::Status());
    REQUIRE(pls::Status::ok().is_ok());
    REQUIRE(pls::Status::ok() == pls::Status::OK);

    // 静态方法等价 Status(StatusCode, message)。
    REQUIRE(pls::Status::file_error("boom") == pls::Status(pls::StatusCode::FileError, "boom"));
    REQUIRE(pls::Status::not_found("x") == pls::Status(pls::StatusCode::NotFound, "x"));
    REQUIRE(pls::Status::unimplemented() == pls::Status(pls::StatusCode::Unimplemented));
    REQUIRE(pls::Status::file_error("boom").to_string() == "[pls] FileError: boom");
}

TEST_CASE("StatusCategory status 工厂", "[core][status]")
{
    // 扩展域经 StatusCategory::status(code, msg) 生成 Status（与核心域静态方法对称）。
    pls::Status status = geo_category().status(404, "tile missing");
    REQUIRE(status.is_error());
    REQUIRE(status.code() == 404);
    REQUIRE(status.category() == &geo_category());
    REQUIRE(status.to_string() == "[geo_engine] NotFound: tile missing");
}

TEST_CASE("Result 静态工厂方法", "[core][result]")
{
    // ok/error 静态工厂等价对应构造。
    auto ok = pls::Result<int>::ok(42);
    REQUIRE(ok.is_ok());
    REQUIRE(ok.value() == 42);

    auto err = pls::Result<int>::error(pls::Status::file_error("boom"));
    REQUIRE(err.is_error());
    REQUIRE(err.status().to_string() == "[pls] FileError: boom");

    // Result<void> 静态工厂。
    auto void_ok = pls::Result<void>::ok();
    REQUIRE(void_ok.is_ok());
    auto void_err = pls::Result<void>::error(pls::StatusCode::Unavailable, "busy");
    REQUIRE(void_err.is_error());
}

TEST_CASE("Result 成功与取值", "[core][result]")
{
    pls::Result<int> ok(42);
    REQUIRE(ok.is_ok());
    REQUIRE_FALSE(ok.is_error());
    REQUIRE(ok.value() == 42);
    REQUIRE(*ok == 42);
    REQUIRE(ok.value_or(-1) == 42);

    // move 构造。
    std::string text = "hello";
    pls::Result<std::string> moved(std::move(text));
    REQUIRE(moved.value() == "hello");
}

TEST_CASE("Result 失败与状态", "[core][result]")
{
    pls::Result<int> err(pls::StatusCode::FileError, "boom");
    REQUIRE_FALSE(err.is_ok());
    REQUIRE(err.is_error());
    REQUIRE(err.status().code() == static_cast<int>(pls::StatusCode::FileError));
    REQUIRE(err.value_or(7) == 7); // 失败返回默认值

    // 从 Status 隐式转换。
    pls::Status status(pls::StatusCode::NotFound);
    pls::Result<int> converted = status;
    REQUIRE(converted.is_error());
    REQUIRE(converted.status() == status);
}

TEST_CASE("Result ref_ptr 语义", "[core][result]")
{
    auto obj = pls::Object::create();
    pls::Result<pls::ref_ptr<pls::Object>> ok(obj);
    REQUIRE(ok.is_ok());
    REQUIRE(ok.value() == obj);
    REQUIRE(ok.value_or(pls::ref_ptr<pls::Object>{}) == obj);

    // 失败态 value 为默认构造（空 ref_ptr），value_or 返回默认值。
    pls::Result<pls::ref_ptr<pls::Object>> err(pls::StatusCode::Internal);
    REQUIRE(err.is_error());
    REQUIRE(err.value_or(obj) == obj);
}

TEST_CASE("Result<void>", "[core][result]")
{
    pls::Result<void> ok;
    REQUIRE(ok.is_ok());
    REQUIRE_FALSE(ok.is_error());

    pls::Result<void> err(pls::StatusCode::Unavailable, "try later");
    REQUIRE_FALSE(err.is_ok());
    REQUIRE(err.is_error());
    REQUIRE(err.status().code() == static_cast<int>(pls::StatusCode::Unavailable));
    REQUIRE(err.status().to_string() == "[pls] Unavailable: try later");
}

TEST_CASE("Result 支持不可默认构造类型", "[core][result]")
{
    // optional 存储：T 无需默认构造（此前 T value_{} 方案要求可默认构造，已解除）。
    struct NonDefault
    {
        int value;
        explicit NonDefault(int v) : value(v) {}
        NonDefault(const NonDefault&) = default;
        NonDefault& operator=(const NonDefault&) = default;
    };

    pls::Result<NonDefault> ok(NonDefault{42});
    REQUIRE(ok.is_ok());
    REQUIRE(ok.value().value == 42);
    REQUIRE(ok->value == 42);

    // 失败态无需构造 value。
    pls::Result<NonDefault> err(pls::StatusCode::FileError, "boom");
    REQUIRE(err.is_error());
    REQUIRE(err.status().code() == static_cast<int>(pls::StatusCode::FileError));
}
