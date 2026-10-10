// D3 验证示例：Options 挂 AssimpReaderWriter，用 asg::read 读 .obj 模型，
// 验证 assimp 导入 + aiScene → asg::Node 转换（position + uv + indices）。
// 用法：data_bridge_demo [model.obj]（默认读同目录 box.obj）。
// 输出：转换出的场景树结构（根节点类型 + 各 Geometry 的顶点/UV/索引数）。

#include <asg/db/assimp_reader_writer.h>

#include <asg/io/options.h>
#include <asg/io/gltf_reader_writer.h> // v6「桥出局」：glTF 走原生读器插件（本示例读 .obj ⇒ 桥）
#include <asg/io/read.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/node.h>

#include <cstdio>

namespace
{

// 递归打印场景树：统计每个 Geometry 的顶点/UV/索引数，验证 D3 转换正确。
void dump(const asg::Node& node, int depth, int& geometry_count)
{
    for (int i = 0; i < depth; ++i)
    {
        std::printf("  ");
    }
    if (const auto* geometry = dynamic_cast<const asg::Geometry*>(&node))
    {
        ++geometry_count;
        const auto vertices = geometry->vertex_array ? geometry->vertex_array->value_count() : 0;
        const auto uvs = geometry->tex_coord_array ? geometry->tex_coord_array->value_count() : 0;
        const auto indices = geometry->indices ? geometry->indices->value_count() : 0;
        const bool has_texture = geometry->image && geometry->image->data;
        std::printf("Geometry: vertices=%zu uv=%zu indices=%zu texture=%dx%d\n", vertices, uvs, indices,
                    has_texture ? static_cast<int>(geometry->image->width()) : 0,
                    has_texture ? static_cast<int>(geometry->image->height()) : 0);
        return;
    }
    if (const auto* group = dynamic_cast<const asg::Group*>(&node))
    {
        std::printf("Group: %zu children\n", group->children().size());
        for (const auto& child : group->children())
        {
            dump(*child, depth + 1, geometry_count);
        }
        return;
    }
    std::printf("Node(%s)\n", node.class_name());
}

} // namespace

int main(int argc, char* argv[])
{
    const char* model = (argc > 1) ? argv[1] : "box.obj";

    // Options 挂 assimp 插件：asg::read 按扩展名分发到 AssimpReaderWriter。
    // v6「桥出局」：glTF 交给原生读器插件；桥保留为非 glTF 格式（本示例的 .obj）导入器。
    auto options = asg::Options::create(asg::GltfReaderWriter::create(),
                                        asg::db::AssimpReaderWriter::create());

    auto result = asg::read(model, options);
    if (!result.is_ok())
    {
        std::printf("read error: %s\n", result.status().to_string().c_str());
        return 1;
    }

    auto* node = dynamic_cast<asg::Node*>(result.value().get());
    if (!node)
    {
        std::printf("read '%s' -> unexpected result (not a Node)\n", model);
        return 1;
    }

    std::printf("read '%s' -> Node(%s)\n", model, node->class_name());
    int geometry_count = 0;
    dump(*node, 0, geometry_count);
    std::printf("total geometries: %d\n", geometry_count);
    return 0;
}
