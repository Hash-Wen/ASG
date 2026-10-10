// ---------------------------------------------------------------------------
// AssimpReaderWriter 实现：assimp 模型加载插件（对齐 vsgXchange::assimp）。
//
// D2 骨架建工程/扩展名分派/assimp 导入入口；D3 完善 aiScene → asg::Node 转换：
//   - aiMesh → asg::Geometry（分离数组 position + uv + indices；vn 法线按 roadmap
//     D3「先丢，光照里程碑再接」，故不生成 normal_array）；
//   - 顶点去重/索引化由 assimp 的 aiProcess_JoinIdenticalVertices 完成（D2 已加）；
//   - aiNode 树 → asg::Group（递归，节点自身 mesh 并入其 group）。
// ---------------------------------------------------------------------------

#include <asg/db/assimp_reader_writer.h>

#include <asg/core/array.h>
#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/state/image.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <assimp/GltfMaterial.h> // AI_MATKEY_GLTF_ALPHAMODE / ALPHACUTOFF（v6 批次 1 半透明）
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h> // AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE（平滑角阈值）
#include <assimp/material.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <stb_image.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>

namespace asg::db
{

// PIMPL：内部实现（隐藏 assimp 头与解析逻辑）。
class AssimpReaderWriter::Implementation
{
public:
    // assimp 导入选项（对齐 vsgXchange::assimp 的验证过的 postprocess 集）。
    //   aiProcess_FlipUVs：obj 等格式的 V 约定（V=0 底部）与图形 API（DirectX 约定
    //     V=0 顶部）相反，翻转 V 使贴图方向正确——否则人脸/纹理上下颠倒。
    //   aiProcess_Triangulate：保证每面 3 索引（DrawIndexed 用）。
    //   aiProcess_GenSmoothNormals（E.4）：网格**缺法线**（如无 vn 的 obj）时按面绕序
    //     cross 自动生成**平滑顶点法线**；自带 vn 的模型原样保留不受影响。
    //     ⚠️ **平滑角阈值必须收窄**（2026-10-08 实测）：assimp 默认上限 **175°** ⇒ 90° 的硬边
    //     也会被跨面平均 ⇒ **立方体被当成球面着色**（实测 `box.obj`：36 顶点只产出 **8** 个
    //     角点平均法线 `(±0.408, ±0.408, ±0.816)`，面上出现渐变、高光随旋转"滑动"）。
    //     取 60°：折角 >60° 的两面**各自保留面法线**（硬边锐利），连续曲面（人物等）照旧平滑。
    static constexpr float k_max_smoothing_angle_deg = 60.0f;
    //   不用 aiProcess_JoinIdenticalVertices：obj 按 v/vt/vn 组合索引，assimp 已正确
    //     拆分独立顶点；强制合并可能破坏纹理接缝。不用 OptimizeGraph（重组节点树）。
    static constexpr unsigned int k_import_flags =
        aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_GenSmoothNormals | aiProcess_SortByPType |
        aiProcess_OptimizeMeshes | aiProcess_ImproveCacheLocality;

    // 支持的扩展名（小写，assimp 可读的模型格式）。
    //
    // ⚠️ **`.gltf` / `.glb` 已于 2026-10-10 移除**（v6「asg × glTF 强绑定」Phase 0：**桥在 glTF
    //    路径上出局**）。理由：同一份 glTF 曾有两条语义不同的读路径 —— 库内测试走原生
    //    `read_gltf`（`io/gltf_read.cpp`，fail-closed、按写出器覆盖面重建），上层应用走桥
    //    （assimp + stb，带三角化/法线生成/UV 翻转等"修复"）⇒ "测试绿但 viewer 不显示"、
    //    以及扩展（如 `EXT_texture_webp`）要改两处。现由 `asg::io::GltfReaderWriter` 统一。
    //    **本桥保留为非 glTF 格式的导入器**（obj/fbx/dae/3ds/ply/stl/x）；若要导入式读取
    //    脏 glTF，须先经"桥读 + `write_gltf` 转合规产物"离线转换（登记在 backlog）。
    static constexpr const char* k_extensions[] = {
        ".obj", ".fbx", ".dae", ".3ds", ".ply", ".stl", ".x", nullptr,
    };

    // 判断文件名是否为 assimp 支持的格式（用 asg::compatible_extension，尊重 options 的 extension_hint）。
    bool is_supported(const asg::Path& filename, const asg::Options* options) const
    {
        return asg::compatible_extension(filename, options, k_extensions[0], k_extensions[1], k_extensions[2],
                                         k_extensions[3], k_extensions[4], k_extensions[5], k_extensions[6],
                                         k_extensions[7], k_extensions[8]);
    }

    // RGBA8 纹理格式的 VkFormat 数值（VK_FORMAT_R8G8B8A8_UNORM = 37），backend 据此映射。
    static constexpr uint32_t k_rgba8_unorm = 37;

    // 从 aiMaterial 读指定类型贴图（DIFFUSE/EMISSIVE…），stb 解码成 asg::Image
    //（RGBA8，Array2D<ubvec4>）。贴图有两种来源（**都要支持**）：
    //   ① **外部文件**（obj + mtl、glTF 外链贴图）→ 相对模型目录解析后 `stbi_load`；
    //   ② **内嵌贴图**（glTF 的 `bufferView` / data URI、GLB 内嵌）→ assimp 以 **`*N`**
    //      形式给出（N = `aiScene::mTextures` 下标），必须从**内存**解码。
    // ⚠️ 2026-09-14 补：此前只支持 ① ⇒ 内嵌贴图的资产（如 Khronos **DamagedHelmet**，
    //    glTF 把贴图放在 `bufferView` 里）→ 路径被当成字面量 `*0` 去 fopen → **贴图全缺 →
    //    主色系数是白的 → 整个模型全白**（用户实测报到）。
    // 无贴图 / 解码失败返回空（backend 兜底白纹理 / 无 emissive）。
    asg::ref_ptr<asg::Image> load_texture(const aiMaterial* material, const asg::Path& model_dir,
                                          aiTextureType type, const aiScene* scene) const
    {
        aiString tex_path;
        if (material->GetTexture(type, 0, &tex_path) != AI_SUCCESS)
        {
            return {};
        }

        const std::string path_text = tex_path.C_Str();

        // stb 解码：强制 RGBA（4 通道），返回需 stbi_image_free 释放。
        int w = 0, h = 0, comp = 0;
        unsigned char* data = nullptr;

        if (!path_text.empty() && path_text.front() == '*')
        {
            // —— ② 内嵌贴图：`*N` → aiScene::mTextures[N] ——
            int index = 0;
            for (const char* p = path_text.c_str() + 1; *p >= '0' && *p <= '9'; ++p)
            {
                index = index * 10 + (*p - '0');
            }
            if (scene == nullptr || index < 0 ||
                static_cast<unsigned int>(index) >= scene->mNumTextures)
            {
                asg::warn("[asg_data_bridge] embedded texture '{}' out of range (textures={})", path_text,
                          scene != nullptr ? scene->mNumTextures : 0u);
                return {};
            }
            const aiTexture* embedded = scene->mTextures[index];
            if (embedded == nullptr || embedded->pcData == nullptr)
            {
                asg::warn("[asg_data_bridge] embedded texture '{}' has no data", path_text);
                return {};
            }
            if (embedded->mHeight != 0)
            {
                // 未压缩内嵌（RGBA8888 原始块）——assimp 已废弃该形态，当前不支持（登记为边界）。
                asg::warn("[asg_data_bridge] embedded texture '{}' is uncompressed; unsupported",
                          path_text);
                return {};
            }
            // 压缩内嵌：pcData 是**文件字节**（png/jpg/…），长度 = mWidth。
            data = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(embedded->pcData),
                                         static_cast<int>(embedded->mWidth), &w, &h, &comp, 4);
            if (!data)
            {
                asg::warn("[asg_data_bridge] failed to decode embedded texture '{}': {}", path_text,
                          stbi_failure_reason() ? stbi_failure_reason() : "unknown");
                return {};
            }
        }
        else
        {
            // —— ① 外部文件：路径相对模型所在目录解析（assimp 返回相对路径）——
            const asg::Path texture_file = model_dir / asg::Path(path_text);
            data = stbi_load(texture_file.string().c_str(), &w, &h, &comp, 4);
            if (!data)
            {
                asg::warn("[asg_data_bridge] failed to decode texture '{}': {}", texture_file.string(),
                          stbi_failure_reason() ? stbi_failure_reason() : "unknown");
                return {};
            }
        }

        // 拷贝进 Array2D<ubvec4>（自己分配，避免接管 stb 内存的所有权冲突）。
        auto pixels = asg::Array2D<asg::ubvec4>::create(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
        auto* dest = pixels->data();
        const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
        for (size_t i = 0; i < count; ++i)
        {
            dest[i] = asg::ubvec4{data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]};
        }
        stbi_image_free(data);

        pixels->properties.format = k_rgba8_unorm;
        return asg::Image::create(pixels);
    }

    // 金属度-粗糙度贴图（glTF `metallicRoughnessTexture`：**G = roughness，B = metallic**）。
    //
    // 为什么要探测多个 aiTextureType：assimp 的 glTF2 导入器对同一张合并贴图有两种落法——
    //   ① 合并保留 → `aiTextureType_UNKNOWN`（历史行为）；
    //   ② 拆成两张 → `METALNESS` + `DIFFUSE_ROUGHNESS`（较新行为）。
    // 按 ①→② 顺序探测，取第一个命中者；两者都取不到即返回空（非 PBR 资产走这里，
    // 因 GetTexture 未命中时直接返回，故**不会刷日志**）。
    asg::ref_ptr<asg::Image> load_metallic_roughness_texture(const aiMaterial* material,
                                                            const asg::Path& model_dir,
                                                            const aiScene* scene) const
    {
        const aiTextureType candidates[] = {
            aiTextureType_UNKNOWN, aiTextureType_METALNESS, aiTextureType_DIFFUSE_ROUGHNESS};
        for (const aiTextureType type : candidates)
        {
            if (auto image = load_texture(material, model_dir, type, scene))
            {
                return image;
            }
        }
        return {};
    }

    // aiMaterial → asg::Material（E3-b，决策 D3 材质显式挂 Geometry.material）：
    //   - base_color_image：DIFFUSE 贴图（stb 解码，同原 load_texture 路径）；
    //   - base_color_factor：obj/glTF 均按 aiColor4D(DIFFUSE) 读取（assimp 对 glTF
    //     baseColorFactor 大多落回 $clr.diffuse 语义），再乘 OPACITY 透明度；
    //   - double_sided：AI_MATKEY_TWOSIDED。
    // 无任何可表达差异时仍产出默认 Material（后端与旧隐式 image 路径等价的兜底走位）。
    asg::ref_ptr<asg::Material> convert_material(const aiMaterial* ai_mat,
                                                 const asg::Path& model_dir,
                                                 const aiScene* scene) const
    {
        if (ai_mat == nullptr)
        {
            return {};
        }
        auto material = asg::Material::create();
        material->base_color_image = load_texture(ai_mat, model_dir, aiTextureType_DIFFUSE, scene);
        if (material->base_color_image)
        {
            material->sampler = asg::Sampler::create();
        }
        // v4 F.2：emissive 贴图 + 系数（glTF emissiveTexture/emissiveFactor；obj 无则为默认 0）。
        material->emissive_image = load_texture(ai_mat, model_dir, aiTextureType_EMISSIVE, scene);
        aiColor4D emissive{0.0f, 0.0f, 0.0f, 1.0f};
        if (aiGetMaterialColor(ai_mat, AI_MATKEY_COLOR_EMISSIVE, &emissive) == AI_SUCCESS)
        {
            material->emissive_factor = asg::vec4{emissive.r, emissive.g, emissive.b, 1.0f};
        }
        // v6 批次 2：自发光强度（glTF 2.1 `KHR_materials_emissive_strength` / assimp
        // `AI_MATKEY_EMISSIVE_INTENSITY` = `$mat.emissiveIntensity`，**已在本地 assimp 头文件核实存在**）。
        // **取到才覆盖**（缺省 1.0 = 规范默认）。
        // ⚠️ **边界如实记录**：assimp 是否真把 glTF 的 `emissiveStrength` 映射到该键**未实测**
        //    （仓内无带该扩展的资产可验）⇒ 取不到时静默按 1.0（正确且无副作用）；待出现真实
        //    资产再补一条桥侧往返断言（记 `backlog.md`）。
        float emissive_strength = 1.0f;
        if (aiGetMaterialFloat(ai_mat, AI_MATKEY_EMISSIVE_INTENSITY, &emissive_strength) == AI_SUCCESS)
        {
            material->emissive_strength = emissive_strength;
        }

        // v5 G2：PBR metallicRoughness（glTF `pbrMetallicRoughness`）。
        // **取到才覆盖**（缺省留给 `Material` 的构造默认值：metallic 0.0 / roughness 1.0 =
        // 电介质 + 全粗糙，正是"非 PBR 格式"该有的样子）。
        // ⚠️ 别把这里的缺省写成"glTF 规范默认 1.0"：那是"**glTF 文件内缺字段**"的默认，由
        //    本桥保证（assimp 对 glTF 会提供该键）；`Material` 的构造默认值服务的是
        //    "**该格式根本没有 PBR 信息**"（OBJ/PLY…）⇒ 必须 0.0 电介质（见 state/material.h）。
        // MR 贴图 G=roughness / B=metallic，与 factor 相乘（乘在 shader 侧）。
        float metallic = 0.0f;
        if (aiGetMaterialFloat(ai_mat, AI_MATKEY_METALLIC_FACTOR, &metallic) == AI_SUCCESS)
        {
            material->metallic_factor = metallic;
        }
        float roughness = 1.0f;
        if (aiGetMaterialFloat(ai_mat, AI_MATKEY_ROUGHNESS_FACTOR, &roughness) == AI_SUCCESS)
        {
            material->roughness_factor = roughness;
        }
        material->metallic_roughness_image = load_metallic_roughness_texture(ai_mat, model_dir, scene);

        // 诊断（保留，低噪）：**非 PBR 格式**（OBJ/PLY/早期 FBX）本该落成"电介质 + 全粗糙"。
        // 若这里出现极端值（近镜面 / 近全金属），多半是 assimp 对"未设置"给出的**哨兵值**（常见
        // 0.0）被当成真值 —— 整个模型会显示成镜面/金属（实测踩过：OBJ 人物皮肤像抛光金属、
        // 满身环境反射）。此告警把这类"材质来源可疑"直接指出来，不必再靠肉眼猜。
        if (material->roughness_factor < 0.1f || material->metallic_factor > 0.5f)
        {
            asg::warn("[asg_data_bridge] material has extreme PBR values: metallic={} roughness={} "
                      "— the source may not really provide PBR data; check this asset",
                      material->metallic_factor, material->roughness_factor);
        }

        aiColor4D color{1.0f, 1.0f, 1.0f, 1.0f};
        const bool has_color = aiGetMaterialColor(ai_mat, AI_MATKEY_COLOR_DIFFUSE, &color) == AI_SUCCESS;
        float opacity = 1.0f;
        aiGetMaterialFloat(ai_mat, AI_MATKEY_OPACITY, &opacity);
        // factor.a：无 DIFFUSE 色时以 opacity 为 alpha，否则 DIFFUSE.a × opacity。
        material->base_color_factor = asg::vec4{
            color.r, color.g, color.b, has_color ? color.a * opacity : opacity};

        // v6 批次 1：半透明（glTF `alphaMode` / `alphaCutoff`；assimp 的 glTF 导入器把它们放进
        // `AI_MATKEY_GLTF_ALPHAMODE` / `AI_MATKEY_GLTF_ALPHACUTOFF`，见 assimp/GltfMaterial.h）。
        // **取到才覆盖**（缺省留给 `Material` 的构造默认 `Opaque` / 0.5 = glTF 规范默认）——
        // 与上面 metallic/roughness 同一口径，避免"非 glTF 源吃到 glTF 默认值"。
        // ⚠️ 别拿它推 `OPACITY`（上一段）：OBJ/FBX 的 opacity < 1 不代表 glTF 的 BLEND。
        aiString alpha_mode;
        if (aiGetMaterialString(ai_mat, AI_MATKEY_GLTF_ALPHAMODE, &alpha_mode) == AI_SUCCESS)
        {
            const std::string mode = alpha_mode.C_Str();
            if (mode == "MASK")
            {
                material->alpha_mode = asg::AlphaMode::Mask;
            }
            else if (mode == "BLEND")
            {
                material->alpha_mode = asg::AlphaMode::Blend;
            }
            else if (mode != "OPAQUE")
            {
                asg::warn("[asg_data_bridge] 素材 alphaMode '{}' 非规范取值 ⇒ 按 OPAQUE 处理", mode);
            }
        }
        float alpha_cutoff = 0.0f;
        if (aiGetMaterialFloat(ai_mat, AI_MATKEY_GLTF_ALPHACUTOFF, &alpha_cutoff) == AI_SUCCESS)
        {
            material->alpha_cutoff = alpha_cutoff;
        }

        int twosided = 0;
        aiGetMaterialInteger(ai_mat, AI_MATKEY_TWOSIDED, &twosided);
        material->double_sided = twosided != 0;
        return material;
    }

    // aiMesh → asg::Geometry：分离数组 position + uv + indices（vn 丢弃）+ 材质。
    asg::ref_ptr<asg::Geometry> convert_mesh(const aiMesh* mesh, const aiScene* scene,
                                             const asg::Path& model_dir) const
    {
        auto geometry = asg::Geometry::create();

        // 顶点位置（position）。
        auto vertices = asg::Vec3Array::create(mesh->mNumVertices);
        for (unsigned i = 0; i < mesh->mNumVertices; ++i)
        {
            const auto& v = mesh->mVertices[i];
            (*vertices)[i] = asg::vec3{v.x, v.y, v.z};
        }
        geometry->vertex_array = vertices;

        // 纹理坐标（uv，仅取第一套；无 UV 则留空，backend 兜底）。
        if (mesh->HasTextureCoords(0))
        {
            auto uvs = asg::Vec2Array::create(mesh->mNumVertices);
            for (unsigned i = 0; i < mesh->mNumVertices; ++i)
            {
                const auto& t = mesh->mTextureCoords[0][i];
                (*uvs)[i] = asg::vec2{t.x, t.y};
            }
            geometry->tex_coord_array = uvs;
        }

        // E.4 法线（D5 回补）：obj `vn` / assimp 导入法线 → normal_array；无则留空，
        // backend 打包兜底 (0,1,0)。
        if (mesh->HasNormals())
        {
            auto normals = asg::Vec3Array::create(mesh->mNumVertices);
            for (unsigned i = 0; i < mesh->mNumVertices; ++i)
            {
                const auto& n = mesh->mNormals[i];
                (*normals)[i] = asg::vec3{n.x, n.y, n.z};
            }
            geometry->normal_array = normals;
        }

        // 索引（已三角化；obj 每面展开为多个三角，assimp 已处理）。
        // 预分配 mNumFaces×3（Triangulate 保证每面 3 索引），但以实际写入为准。
        auto indices = asg::UIntArray::create(mesh->mNumFaces * 3u);
        size_t k = 0;
        for (unsigned j = 0; j < mesh->mNumFaces; ++j)
        {
            const auto& face = mesh->mFaces[j];
            for (unsigned i = 0; i < face.mNumIndices; ++i)
            {
                (*indices)[k++] = face.mIndices[i];
            }
        }
        geometry->indices = indices;

        // E3-b 材质：mesh 关联的 aiMaterial → asg::Material 挂 geometry->material
        //（贴图/主色系数/双面，见 convert_material）。backend 统一经 material_util 取
        // base_color_image / base_color_factor；旧 geometry->image 字段不再由本插件产出
        //（材质语义 per-mesh，决策 D3；无 material 的旧几何路径保持不变）。
        const aiMaterial* ai_mat = nullptr;
        if (scene != nullptr && scene->mNumMaterials > 0 && mesh->mMaterialIndex < scene->mNumMaterials)
        {
            ai_mat = scene->mMaterials[mesh->mMaterialIndex];
        }
        if (auto material = convert_material(ai_mat, model_dir, scene))
        {
            geometry->material = material;
        }

        return geometry;
    }

    // aiMatrix4x4（row-major，a1 起连续 16 元素）→ 本项目列主序 mat4。
    // 列主序存储 value[c][r] = 第 c 列第 r 行 = row-major 元素 data[r*4 + c]（即转置）。
    asg::mat4 convert_matrix(const aiMatrix4x4& m) const
    {
        const float* data = &m.a1;
        asg::mat4 out;
        for (int c = 0; c < 4; ++c)
        {
            for (int r = 0; r < 4; ++r)
            {
                out.value[c][r] = data[r * 4 + c];
            }
        }
        return out;
    }

    // aiNode 递归 → asg::MatrixTransform：节点局部变换入矩阵，mesh 转 Geometry 为子，
    // 子节点递归。ST：backend 收集期把局部矩阵累乘为世界矩阵并烘焙进顶点。
    asg::ref_ptr<asg::Node> convert_node(const aiNode* node, const aiScene* scene,
                                         const asg::Path& model_dir) const
    {
        auto transform = asg::MatrixTransform::create(convert_matrix(node->mTransformation));
        for (unsigned i = 0; i < node->mNumMeshes; ++i)
        {
            const auto* mesh = scene->mMeshes[node->mMeshes[i]];
            transform->add_child(convert_mesh(mesh, scene, model_dir));
        }
        for (unsigned c = 0; c < node->mNumChildren; ++c)
        {
            transform->add_child(convert_node(node->mChildren[c], scene, model_dir));
        }
        return transform;
    }

    // aiScene → asg::Node（root Group）：从根节点递归转换。
    asg::ref_ptr<asg::Node> convert_scene(const aiScene* scene, const asg::Path& model_dir) const
    {
        return convert_node(scene->mRootNode, scene, model_dir);
    }
};

AssimpReaderWriter::AssimpReaderWriter() : _implementation(new Implementation()) {}

AssimpReaderWriter::~AssimpReaderWriter()
{
    delete _implementation;
}

asg::Result<asg::ref_ptr<asg::Object>> AssimpReaderWriter::read(const asg::Path& filename,
                                                                 asg::ref_ptr<const asg::Options> options) const
{
    // 扩展名不匹配 → 不支持（NotSupported，让分发层继续尝试下一插件）。
    if (!_implementation->is_supported(filename, options.get()))
    {
        return asg::StatusCode::NotSupported;
    }

    // assimp ReadFile 接受 UTF-8 char*；asg::Path 在 Windows 是 wchar_t，需用 string() 转 UTF-8。
    Assimp::Importer importer;
    // 平滑角阈值（理由见 k_max_smoothing_angle_deg 注释）：**必须在 ReadFile 之前**设置。
    importer.SetPropertyFloat(AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE, Implementation::k_max_smoothing_angle_deg);
    const std::string utf8_filename = filename.string();
    const aiScene* scene = importer.ReadFile(utf8_filename.c_str(), Implementation::k_import_flags);
    if (!scene)
    {
        return asg::Status(asg::StatusCode::ParseError,
                           "assimp failed to import '" + filename.string() + "': " +
                               std::string(importer.GetErrorString()));
    }

    // aiScene → asg::Node（position + uv + indices + 贴图，vn 丢弃）。
    // 贴图路径相对模型文件目录，故传 file_path(filename)（所在目录）供材质贴图解析。
    // asg::Path 是自定义路径类型（非 std::filesystem::path），无 parent_path()，用 file_path()。
    asg::info("[asg_data_bridge] assimp imported '{}' (meshes={})", filename.string(), scene->mNumMeshes);

    // ref_ptr<Node> → ref_ptr<Object>（隐式向上转型）→ Result<ref_ptr<Object>>。
    asg::ref_ptr<asg::Object> node = _implementation->convert_scene(scene, asg::file_path(filename));
    return node;
}

} // namespace asg::db
