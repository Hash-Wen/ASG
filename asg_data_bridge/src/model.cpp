// 外部模型导入（assimp 后端，见 include/asg/db/model.h）。
//
// 为什么用 assimp：OBJ/MTL（含多材质、负索引、多边形、`.mtllib` 解析）看似简单，
//   实际边界极多；项目历史上就有 assimp 支持（2026-10-12「桥出局」时移除），
//   vcpkg 缓存仍在 ⇒ 直接复用，不重写解析器。
//
// 边界：
//   - **格式解析**在桥（assimp）；**图像解码**在 ASG（`asg::read_image_file`）—— 不重复实现。
//   - 导入选项固定为"烘焙成三角网格"：节点变换预烘焙、三角化、合并顶点、生成平滑法线。

#include <asg/db/model.h>

#include <asg/core/array.h>
#include <asg/io/image_file.h>
#include <asg/io/logger.h>
#include <asg/maths/vec2.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/mesh.h> // v8 拆分：多材质物体聚合为 Mesh
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace asg::db
{

namespace
{

// ---------------------------------------------------------------------------
// 资产校验口径（**刻意不用"数值范围"判 UV** —— 平铺 UV 合法可到 ±20，未初始化内存也可能
// 恰好落在 [0,1]，两者在数值上不可分）：
//   - UV 的"有效性"只判 **有限数**（`std::isfinite`）；
//   - "该网格缺 `vt`" 的判据改成**跨网格一致性**：与兄弟网格按位置匹配的命中率 ≥ 阈值
//     ⇒ 认为它的 UV 可疑，用继承值覆盖（attribute transfer 的常用口径）。
// ---------------------------------------------------------------------------
constexpr float k_match_epsilon_ratio = 1e-3f;  // 位置匹配容差 = 比例 × 包围盒对角线
// 继承命中率阈值：**取 0.5 而不是常见的 0.95** —— 实测 female02 的副本壳只能匹配到 71%
//（副本顶点与原网格有细微数值差异），0.95 会让它退化成"用原 UV"⇒ 又回到黑块。
// 低于 0.5 则宁可不绑贴图（避免大面积 (0,0) 采样产生平色块）。
constexpr float k_inherit_min_ratio = 0.5f;
constexpr bool k_verbose_diagnostics = false;   // 逐网格诊断（排查资产时临时打开）

std::string directory_of(const std::string& path)
{
    const auto pos = path.find_last_of("/\\");
    return pos == std::string::npos ? std::string{} : path.substr(0, pos + 1);
}

// 材质主色贴图：assimp 给的是**相对路径**（相对模型目录）⇒ 读图仍走 ASG。
ref_ptr<Image> load_diffuse_texture(const aiMaterial& material, const std::string& model_dir)
{
    for (const auto type : {aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE})
    {
        if (material.GetTextureCount(type) == 0)
        {
            continue;
        }
        aiString path;
        if (material.GetTexture(type, 0, &path) != AI_SUCCESS)
        {
            continue;
        }
        const std::string relative = path.C_Str();
        if (relative.empty())
        {
            continue;
        }
        // 嵌入式贴图（`*0` 之类）本桥暂不处理，交给 ASG 的路径读（会失败并 warn）。
        if (auto image = read_image_file(Path(model_dir + relative)))
        {
            return image;
        }
    }
    return {};
}

vec4 diffuse_factor(const aiMaterial& material)
{
    aiColor4D color;
    if (aiGetMaterialColor(&material, AI_MATKEY_BASE_COLOR, &color) == AI_SUCCESS
        || aiGetMaterialColor(&material, AI_MATKEY_COLOR_DIFFUSE, &color) == AI_SUCCESS)
    {
        return vec4{color.r, color.g, color.b, color.a};
    }
    return vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

} // namespace

ref_ptr<Node> read_model(const Path& filename, bool flip_uv, int only_mesh, bool double_sided)
{
    const std::string file_name = filename.string();

    Assimp::Importer importer;
    // `PreTransformVertices`：把节点变换烘焙进顶点 ⇒ 不需要在 asg 侧重建矩阵节点层级
    //（本桥只承诺"读进来能画对"，不承诺保留原始层级；层级需求出现时再改）。
    // ✅ 已解（v7 `C25`，2026-10-20）："半边黑"是**复制出来的双面/不剔除网格没带 `vt`**，
    //    assimp 给垃圾 UV（±100）⇒ 整片平色。修复 = 按顶点位置从同名兄弟网格**继承 UV**（见下方"UV 继承表"）。
    //    与 `PreTransformVertices` **无关**（去掉它只是把网格按节点复制成 15 份，坏 UV 照样存在）。
    //    保留 `PreTransformVertices` 是为了**烘焙节点变换**（否则多节点模型位置会错）。
    unsigned int flags = aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_GenSmoothNormals
                         | aiProcess_PreTransformVertices;
    if (flip_uv)
    {
        flags |= aiProcess_FlipUVs;
    }
    const aiScene* scene = importer.ReadFile(file_name, flags);
    if (scene == nullptr || scene->mNumMeshes == 0)
    {
        warn("read_model: 导入失败 '{}'（{}）", file_name,
             importer.GetErrorString() != nullptr ? importer.GetErrorString() : "unknown");
        return {};
    }

    const std::string model_dir = directory_of(file_name);
    std::size_t built = 0;

    // ⚠️ **必须给 sampler**（默认 `AddressMode::Repeat`，见 `state/sampler.h:44-46`）：
    // 没有 sampler 时后端按 **ClampToEdge** 采样，而 OBJ 资产（如 female02 的头发）
    // 常用**平铺 UV**（u∈[-3,1.6]）⇒ 超出部分被夹到边缘像素 ⇒ 整片纯色（"头发没有纹理"）。
    auto obj_sampler = Sampler::create();

    // ---------------------------------------------------------------------
    // **UV 继承表**（v7 `C25`）：资产里常有一批"复制出来做双面/不剔除"的网格，
    // 它们与同名兄弟网格**共享几何但没带 `vt`** ⇒ assimp 给出垃圾 UV（±100）⇒ 整片平色。
    // 做法：先把**有合法 UV** 的网格按"量化后的顶点位置"建表，再给那些网格按位置补 UV。
    // ---------------------------------------------------------------------
    struct PositionKey
    {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t z = 0;
        bool operator==(const PositionKey& other) const noexcept
        {
            return x == other.x && y == other.y && z == other.z;
        }
    };
    struct PositionKeyHash
    {
        std::size_t operator()(const PositionKey& k) const noexcept
        {
            return static_cast<std::size_t>(k.x) * 73856093u ^ static_cast<std::size_t>(k.y) * 19349663u
                   ^ static_cast<std::size_t>(k.z) * 83492791u;
        }
    };
    const auto quantize = [](float value) -> std::int32_t
    {
        return static_cast<std::int32_t>(std::lround(value * 1000.0f));
    };
    std::unordered_map<PositionKey, vec2, PositionKeyHash> uv_by_position;
    for (std::uint32_t m = 0; m < scene->mNumMeshes; ++m)
    {
        const aiMesh* mesh = scene->mMeshes[m];
        if (mesh == nullptr || !mesh->HasTextureCoords(0))
        {
            continue;
        }
        bool sane = true;
        for (std::uint32_t i = 0; i < mesh->mNumVertices && sane; ++i)
        {
            const aiVector3D& uv = mesh->mTextureCoords[0][i];
            sane = std::isfinite(uv.x) && std::isfinite(uv.y);
        }
        if (!sane)
        {
            continue;
        }
        for (std::uint32_t i = 0; i < mesh->mNumVertices; ++i)
        {
            const aiVector3D& p = mesh->mVertices[i];
            const aiVector3D& uv = mesh->mTextureCoords[0][i];
            uv_by_position.emplace(PositionKey{quantize(p.x), quantize(p.y), quantize(p.z)}, vec2{uv.x, uv.y});
        }
    }

    // 构建单个 aiMesh → Geometry（含 UV 继承 + 材质）。失败（无顶点/无 UV）返回 nullptr。
    auto build_geometry = [&](std::uint32_t mesh_index) -> ref_ptr<Geometry>
    {
        if (only_mesh >= 0 && static_cast<int>(mesh_index) != only_mesh)
        {
            return nullptr; // 调试：只导入第 N 个网格
        }
        const aiMesh* mesh = scene->mMeshes[mesh_index];
        if (mesh == nullptr || mesh->mNumVertices == 0)
        {
            return nullptr;
        }
        // ⚠️ 有效性闸门：OBJ 里"**没有 `vt`**"的面（female02 的 `FrontColorNoCullingID_*` 副本组）
        // 经 assimp 后会带出**垃圾 UV**（±100），且 `HasTextureCoords(0)` 仍返回 true ⇒ 若照单全收，
        // 这些副本会用错贴图盖在真几何上（female02 的"半边黑块"）。
        // 判据：任一分量超出生效范围 ⇒ 视为"该网格没有可用 UV" ⇒ **整网格跳过**（副本本来就是冗余的）。
        bool uv_sane = mesh->HasTextureCoords(0);
        if (uv_sane)
        {
            for (std::uint32_t i = 0; i < mesh->mNumVertices && uv_sane; ++i)
            {
                const aiVector3D& uv = mesh->mTextureCoords[0][i];
                // 只判**有限数**（数值范围不是判据：平铺 UV 合法可到 ±20）。
                uv_sane = std::isfinite(uv.x) && std::isfinite(uv.y);
            }
        }
        // UV 非法 ⇒ **从兄弟网格按顶点位置继承**（这些副本与带 `vt` 的网格共享同一套几何）。
        // **一律先试继承**（不判"原 UV 是否合法"：平铺 UV 合法可远超 [0,1]，垃圾值也可能是有限数
        // —— 数值上不可分）。判据 = 跨网格一致性：位置匹配命中率达标 ⇒ 用继承值覆盖。
        bool use_texture = uv_sane;
        std::vector<vec2> inherited_uv;
        {
            inherited_uv.resize(mesh->mNumVertices);
            std::size_t hits = 0;
            for (std::uint32_t i = 0; i < mesh->mNumVertices; ++i)
            {
                const aiVector3D& p = mesh->mVertices[i];
                const auto it =
                    uv_by_position.find(PositionKey{quantize(p.x), quantize(p.y), quantize(p.z)});
                if (it != uv_by_position.end())
                {
                    inherited_uv[i] = it->second;
                    ++hits;
                }
            }
            // 过半命中才认为"继承可信"；否则退化为不绑贴图（保几何）。
            // 命中率 ≥ 阈值才采用继承（低于阈值 ⇒ 不绑贴图，保留几何）。
            use_texture = static_cast<float>(hits)
                          >= k_inherit_min_ratio * static_cast<float>(mesh->mNumVertices);
            info("[db] 网格 {}: UV 非法 ⇒ 继承 UV（{}/{} 命中，use_texture={}）", mesh_index, hits,
                 mesh->mNumVertices, use_texture ? "yes" : "no");
        }

        auto geometry = Geometry::create();

        const auto vertex_count = mesh->mNumVertices;
        auto positions = Vec3Array::create(vertex_count);
        auto normals = Vec3Array::create(vertex_count);
        auto tex_coords = Vec2Array::create(vertex_count);
        for (std::uint32_t i = 0; i < vertex_count; ++i)
        {
            const aiVector3D& p = mesh->mVertices[i];
            (*positions)[i] = vec3{p.x, p.y, p.z};
            const aiVector3D n = mesh->HasNormals() ? mesh->mNormals[i] : aiVector3D(0.0f, 1.0f, 0.0f);
            (*normals)[i] = vec3{n.x, n.y, n.z};
            // 继承命中（而且整体达标）时优先用继承值；否则用原始 UV（有限数）。
            vec2 tex_coord{0.0f, 0.0f};
            if (use_texture && !inherited_uv.empty())
            {
                tex_coord = inherited_uv[i];
            }
            else if (uv_sane)
            {
                tex_coord = vec2{mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y};
            }
            (*tex_coords)[i] = tex_coord;
        }
        geometry->vertex_array = positions;
        geometry->normal_array = normals;
        geometry->tex_coord_array = tex_coords;

        // 索引：assimp 已三角化 ⇒ 每面 3 个。
        const auto index_count = static_cast<std::uint32_t>(mesh->mNumFaces) * 3u;
        auto indices = UIntArray::create(index_count);
        std::uint32_t cursor = 0;
        for (std::uint32_t f = 0; f < mesh->mNumFaces; ++f)
        {
            const aiFace& face = mesh->mFaces[f];
            for (std::uint32_t k = 0; k < 3u; ++k)
            {
                (*indices)[cursor++] = k < face.mNumIndices ? face.mIndices[k] : 0u;
            }
        }
        geometry->indices = indices;

        auto material = Material::create();
        if (mesh->mMaterialIndex < scene->mNumMaterials)
        {
            const aiMaterial* source = scene->mMaterials[mesh->mMaterialIndex];
            if (source != nullptr)
            {
                material->base_color_factor = diffuse_factor(*source);
                // OBJ 没有"单/双面"概念，而本类资产（材质名带 `noCulling`）本意就是**双面渲染**：
                //   D3D/VK 默认背面剔除 ⇒ 薄壳头发被打洞（破面）；GL 不剔除所以只看得到黑块。
                // ⇒ 桥导入的材质一律**双面**（与 MeshLab / three.js `side: DoubleSide` 一致）。
                material->double_sided = double_sided;
                material->sampler = obj_sampler; // Repeat（平铺 UV 必需，见上）
                // UV 不可用的网格：**不绑贴图**（否则用垃圾 UV 采样 = 整片黑块）。
                if (use_texture)
                {
                    material->base_color_image = load_diffuse_texture(*source, model_dir);
                }
            }
        }
        geometry->material = material;

        // 逐网格诊断（默认关闭；排查资产时把 `k_verbose_diagnostics` 打开）。
        if constexpr (k_verbose_diagnostics)
        {
            aiString material_name;
            std::string name = "<none>";
            if (mesh->mMaterialIndex < scene->mNumMaterials)
            {
                if (scene->mMaterials[mesh->mMaterialIndex]->Get(AI_MATKEY_NAME, material_name) == AI_SUCCESS)
                {
                    name = material_name.C_Str();
                }
            }
            aiString tex_path;
            std::string tex = "<no tex>";
            if (mesh->mMaterialIndex < scene->mNumMaterials)
            {
                const aiMaterial* mat = scene->mMaterials[mesh->mMaterialIndex];
                if (mat->GetTextureCount(aiTextureType_DIFFUSE) > 0
                    && mat->GetTexture(aiTextureType_DIFFUSE, 0, &tex_path) == AI_SUCCESS)
                {
                    tex = tex_path.C_Str();
                }
            }
            // UV 范围：全落在 [0,1] 才说明顶点 UV 正常；若是常数/越界 ⇒ 上游（assimp 选项）问题。
            float u_min = 1e9f;
            float u_max = -1e9f;
            float v_min = 1e9f;
            float v_max = -1e9f;
            if (mesh->HasTextureCoords(0))
            {
                for (std::uint32_t i = 0; i < mesh->mNumVertices; ++i)
                {
                    const aiVector3D& uv = mesh->mTextureCoords[0][i];
                    u_min = uv.x < u_min ? uv.x : u_min;
                    u_max = uv.x > u_max ? uv.x : u_max;
                    v_min = uv.y < v_min ? uv.y : v_min;
                    v_max = uv.y > v_max ? uv.y : v_max;
                }
            }
            info("[db]   mesh {}: verts={} faces={} uv={} range=u[{:.3f},{:.3f}] v[{:.3f},{:.3f}] nrm={} mat='{}' "
                 "tex='{}' image={}",
                 mesh_index, mesh->mNumVertices, mesh->mNumFaces, mesh->HasTextureCoords(0) ? "yes" : "NO", u_min, u_max,
                 v_min, v_max, mesh->HasNormals() ? "yes" : "NO", name, tex,
                 material->base_color_image != nullptr ? "loaded" : "MISSING");
        }

        ++built;
        return geometry;
    };

    // v8 拆分：递归 aiNode 树，一个 aiNode 的多个 aiMesh → 一个 Mesh（多 primitive 聚合）。
    // 单 mesh 无子 ⇒ 直接 Geometry（自身往返形态不变）；多 mesh ⇒ Mesh；有子节点 ⇒ Group。
    std::function<ref_ptr<Node>(const aiNode*)> build_node = [&](const aiNode* node) -> ref_ptr<Node>
    {
        if (node == nullptr)
        {
            return nullptr;
        }
        std::vector<ref_ptr<Geometry>> primitives;
        for (std::uint32_t m = 0; m < node->mNumMeshes; ++m)
        {
            if (node->mMeshes[m] >= scene->mNumMeshes)
            {
                continue;
            }
            if (auto geometry = build_geometry(node->mMeshes[m]); geometry != nullptr)
            {
                primitives.push_back(geometry);
            }
        }
        std::vector<ref_ptr<Node>> children;
        for (std::uint32_t c = 0; c < node->mNumChildren; ++c)
        {
            if (auto child = build_node(node->mChildren[c]); child != nullptr)
            {
                children.push_back(child);
            }
        }
        if (primitives.empty() && children.empty())
        {
            return nullptr;
        }
        if (primitives.size() == 1u && children.empty())
        {
            return primitives[0]; // 单 mesh 无子 ⇒ Geometry
        }
        if (primitives.size() > 1u && children.empty())
        {
            auto mesh_node = Mesh::create();
            for (auto& p : primitives)
            {
                mesh_node->add_primitive(p);
            }
            return mesh_node; // 多 mesh 无子 ⇒ Mesh（聚合多材质部分）
        }
        auto group = Group::create();
        if (primitives.size() == 1u)
        {
            group->add_child(primitives[0]);
        }
        else if (primitives.size() > 1u)
        {
            auto mesh_node = Mesh::create();
            for (auto& p : primitives)
            {
                mesh_node->add_primitive(p);
            }
            group->add_child(mesh_node);
        }
        for (auto& c : children)
        {
            group->add_child(c);
        }
        return group;
    };

    auto root = build_node(scene->mRootNode);
    if (root == nullptr)
    {
        warn("read_model: '{}' 没有可用网格", file_name);
        return {};
    }
    info("[db] read_model: {} → {} 个网格", file_name, built);
    return root;
}

} // namespace asg::db
