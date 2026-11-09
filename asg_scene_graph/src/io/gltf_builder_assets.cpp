#include "gltf_builder_internal.h"

// 贴图 / 采样器 / 材质（含 `KHR_materials_emissive_strength` 等扩展）
// （v7 结构治理 阶段 2：写侧按职责分文件，`gltf.cpp` 只留 `write_gltf` 入口。）

namespace asg
{
namespace io_detail
{

int Builder::build_image(const Image& image)
{
    return build_image_impl(image, GltfImageCodec::Png, true); // PNG 无色彩用途维度 ⇒ 恒 true
}

int Builder::build_image_impl(const Image& image, GltfImageCodec codec, bool color_data)
{
    // PNG 与第二源各自**独立去重**（同一个 `Image*` 会各占一条 `images[]`）—— 这正是"同图双出"。
    // ⚠️ 命中时返回**全局下标**（见 `ImageKey` 注释：容器下标 ≠ 全局下标）。
    std::vector<ImageKey>& cache = codec == GltfImageCodec::Png ? images_ : images_second_;
    for (std::size_t i = 0; i < cache.size(); ++i)
    {
        if (cache[i].image == &image && cache[i].color_data == color_data)
        {
            return cache[i].index;
        }
    }

    // 编码失败（空数据 / 非 RGBA8 / 编码器失败 / KTX2 的尺寸硬约束）⇒ 空字节 ⇒ 这一条跳过。
    // 绝不写半截：实测（2026-09-25）校验器**真的解码**图片字节，半截数据必然报错。
    std::vector<std::uint8_t> bytes;
    const char* mime = "image/png";
    const char* suffix = ".png";
    switch (codec)
    {
    case GltfImageCodec::WebP:
        bytes = detail::encode_webp(image);
        mime = "image/webp";
        suffix = ".webp";
        break;
    case GltfImageCodec::Ktx2:
        bytes = detail::encode_ktx2(image, color_data);
        mime = "image/ktx2";
        suffix = ".ktx2";
        break;
    case GltfImageCodec::Png:
        bytes = detail::encode_png(image);
        break;
    }
    if (bytes.empty())
    {
        return -1;
    }

    rapidjson::Value value(rapidjson::kObjectType);
    if (embedded_)
    {
        // 图片**自己的** data URI：实测**允许** `image/png`（与 buffer 的 data URI 规则不同 ✗✓）。
        const std::string uri =
            std::string("data:") + mime + ";base64," + detail::base64_encode(bytes.data(), bytes.size());
        value.AddMember("uri", rapidjson::Value(uri.c_str(), alloc()), alloc());
    }
    else if (bin_uri_.empty())
    {
        // Binary（GLB）：载荷追加进 BIN chunk ⇒ `bufferView` + `mimeType`。
        // `mimeType` **必填**（实测：bufferView 形态缺它报 2 error）。
        // 自建 bufferView（**不写 `target`**：glTF 的 `target` 只允许 34962/34963，图片用不到）；
        // `buffer` 恒为 0（本写出器只产一个 buffer）。
        const std::size_t offset = append_bytes(bytes.data(), bytes.size());
        rapidjson::Value view(rapidjson::kObjectType);
        view.AddMember("buffer", rapidjson::Value(0), alloc());
        view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
        view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bytes.size())), alloc());
        array("bufferViews").PushBack(view, alloc());
        value.AddMember("bufferView", rapidjson::Value(static_cast<int>(doc_["bufferViews"].Size()) - 1), alloc());
        value.AddMember("mimeType", rapidjson::Value(mime, alloc()), alloc());
    }
    else
    {
        // External：落旁路文件（与 `.bin` **同目录**）+ 相对文件名 `uri`。
        // ⚠️ io 的 path.h 没有"取目录"设施（实测 0 命中）⇒ 用 `remove_extension(.gltf)` 拼前缀。
        const Path file = texture_base_ + Path(std::to_string(cache.size()) + suffix);
        // 就地写（不调用文件末尾那个 `write_file`：它是**匿名命名空间**内的实体，此处前向声明
        // 会落进另一个命名空间从而变成第二个重载 ⇒ 既有调用点报 C2668 二义 ✗ 实测踩到）。
        // 用与它**同一写法** `std::filesystem::path(path.native())` ⇒ Windows 宽路径 / 中文路径安全。
        std::ofstream out(std::filesystem::path(file.native()), std::ios::binary | std::ios::trunc);
        if (!out)
        {
            warn("write_gltf: 无法写入贴图文件 '{}' ⇒ 该贴图已跳过", file.string());
            return -1;
        }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        const std::string uri = texture_uri_prefix_ + std::to_string(cache.size()) + suffix;
        value.AddMember("uri", rapidjson::Value(uri.c_str(), alloc()), alloc());
    }
    add_extras(value, image);

    array("images").PushBack(value, alloc());
    const int index = static_cast<int>(doc_["images"].Size()) - 1;
    cache.push_back(ImageKey{&image, index, color_data});
    return index;
}

int Builder::build_second_image(const Image& image, bool color_data)
{
    // 档位来自选项 ⇒ 这里不必再传 codec（`Png` 档不会走到这里，调用方已用 `use_second` 拦住）。
    return build_image_impl(image, options_.image_codec, color_data);
}

int Builder::build_texture(int image_index, int second_index, int sampler_index)
{
    const std::array<int, 3> key{image_index, second_index, sampler_index};
    for (std::size_t i = 0; i < textures_.size(); ++i)
    {
        if (textures_[i] == key)
        {
            return static_cast<int>(i);
        }
    }

    rapidjson::Value value(rapidjson::kObjectType);
    // `source` **必填**：实测缺它校验器报 0 error（不把关）⇒ 只能自己保证（此处 image_index 由
    // build_image 保证非负；负值属调用侧 bug，直接拒绝而不是写出坏引用）。
    if (image_index < 0)
    {
        warn("write_gltf: 纹理的 `source` 索引无效（{}）⇒ 该纹理已跳过", image_index);
        return -1;
    }
    value.AddMember("source", rapidjson::Value(image_index), alloc());
    // 第二源：`extensions.<扩展>.source` —— **核心 `source` 照写**（那张 PNG 就是回退）。故该扩展
    // 进 `extensionsUsed` 即可（`D102`；不认它的加载器读到的仍是完整 PNG 纹理）。
    // ⚠️ 本写出器**只产"带回退"形态**：`KHR_texture_basisu` 另有"无回退"形态（省一张 PNG，
    // 但代价是进 `extensionsRequired` ⇒ 不认该扩展的加载器**必须拒绝整个文件**）—— 那个取舍
    // 不值得（见 `D102` 与 `texture_webp.md` §4 的"体积悖论"）。
    if (second_index >= 0)
    {
        rapidjson::Value second_value(rapidjson::kObjectType);
        second_value.AddMember("source", rapidjson::Value(second_index), alloc());
        rapidjson::Value extensions(rapidjson::kObjectType);
        extensions.AddMember(rapidjson::Value(second_source_extension(options_.image_codec), alloc()), second_value,
                             alloc());
        value.AddMember("extensions", extensions, alloc());
        second_source_used_ = true;
    }
    if (sampler_index >= 0)
    {
        value.AddMember("sampler", rapidjson::Value(sampler_index), alloc());
    }
    array("textures").PushBack(value, alloc());
    textures_.push_back(key);
    return static_cast<int>(doc_["textures"].Size()) - 1;
}

int Builder::build_sampler(const Sampler& sampler)
{
    for (std::size_t i = 0; i < samplers_.size(); ++i)
    {
        if (samplers_[i] == &sampler)
        {
            return static_cast<int>(i);
        }
    }

    // 引擎枚举 → glTF 数值：**必须显式映射**（引擎值对齐 VkFilter/VkSamplerAddressMode 的 0/1/2，
    // 而 glTF 用 9728/9729 与 10497/33648/33071）。实测（2026-09-25）：**校验器不校验这些枚举**
    //（`magFilter: 7` 报 0 error）⇒ 写错不会被第三方发现 ⇒ 只能靠这里写对 + 单测断言。
    const auto gltf_filter = [](Filter filter) { return filter == Filter::Nearest ? 9728 : 9729; };
    const auto gltf_address = [](AddressMode mode) {
        switch (mode)
        {
        case AddressMode::MirrorRepeat:
            return 33648;
        case AddressMode::ClampToEdge:
            return 33071;
        case AddressMode::Repeat:
        default:
            return 10497;
        }
    };

    // ⚠️ 引擎有 W 轴寻址、glTF 只有 `wrapS`/`wrapT` ⇒ 不可表达时**明确 warn**（不静默丢）。
    if (sampler.address_mode_w != sampler.address_mode_u && !warned_wrap_w_)
    {
        warn("write_gltf: 采样器的 W 轴寻址与 U 不同，而 glTF `samplers` 无 `wrapR` ⇒ 已按 U 写出");
        warned_wrap_w_ = true;
    }
    // ⚠️ 各向异性在 glTF 无字段（纹理本身仍照写，仅此参数不可表达）。
    if (sampler.max_anisotropy > 0.0f && !warned_anisotropy_)
    {
        warn("write_gltf: 采样器各向异性 {}（glTF 无对应字段）⇒ 已忽略", sampler.max_anisotropy);
        warned_anisotropy_ = true;
    }

    rapidjson::Value value(rapidjson::kObjectType);
    value.AddMember("magFilter", rapidjson::Value(gltf_filter(sampler.mag_filter)), alloc());
    value.AddMember("minFilter", rapidjson::Value(gltf_filter(sampler.min_filter)), alloc());
    value.AddMember("wrapS", rapidjson::Value(gltf_address(sampler.address_mode_u)), alloc());
    value.AddMember("wrapT", rapidjson::Value(gltf_address(sampler.address_mode_v)), alloc());
    add_extras(value, sampler);

    array("samplers").PushBack(value, alloc());
    samplers_.push_back(&sampler);
    return static_cast<int>(doc_["samplers"].Size()) - 1;
}

int Builder::build_material(const Material& material)
{
    for (std::size_t i = 0; i < materials_.size(); ++i)
    {
        if (materials_[i] == &material)
        {
            return static_cast<int>(i);
        }
    }

    // 纹理三件套：`image`（按 `Image*` 去重）→ `texture`（按 {source, sampler} 去重）。
    // `sampler` 是本材质的**一个共享采样器** ⇒ 先建一次，三条纹理信息都引用它（glTF 语义如此）。
    // 编码失败（`build_image` 返回 -1）⇒ 该贴图**整体跳过**，只留因子（不写坏的 `source` 引用 ✓）。
    const int sampler_index = material.sampler ? build_sampler(*material.sampler) : -1;
    // 贴图编码由 `GltfWriteOptions::image_codec` 决定（**默认 PNG = 现状**）。选 WebP / KTX2 时
    // **同图双出**：PNG 条目 = 核心 `source`（**回退**），第二源条目 = 扩展。第二源编码失败 ⇒
    // `second_index == -1` ⇒ 该纹理**只留 PNG**（优雅降级、**不算错误** —— 这正是"带回退"的意义，
    // `D102`；KTX2 档还会因"宽高非 4 倍数"走到这里，那是规范要求，见 `encode_ktx2`）。
    const bool use_second = options_.image_codec != GltfImageCodec::Png;
    // 每个槽的 `color_data`：规范口径 = **色彩数据**（baseColor / emissive，DFD 记 SRGB）vs
    // **非色彩数据**（normal / metallicRoughness / occlusion，记 LINEAR）。只影响 KTX2 的 DFD。
    const auto texture_of = [this, sampler_index, use_second](const ref_ptr<Image>& image, bool color_data) -> int {
        if (!image)
        {
            return -1;
        }
        const int image_index = build_image(*image);
        if (image_index < 0)
        {
            return -1;
        }
        const int second_index = use_second ? build_second_image(*image, color_data) : -1;
        return build_texture(image_index, second_index, sampler_index);
    };
    const int base_color_texture = texture_of(material.base_color_image, true);
    const int mr_texture = texture_of(material.metallic_roughness_image, false);
    const int emissive_texture = texture_of(material.emissive_image, true);
    const int occlusion_texture = texture_of(material.occlusion_image, false); // v6 批次 3 步 1
    const int normal_texture = texture_of(material.normal_image, false);       // v6 批次 3 步 2
    // v7 往返 R4c：`KHR_materials_sheen` 的两张可选贴图（数据层，着色层未接入）。
    const int sheen_color_texture = texture_of(material.sheen_color_image, true);
    const int sheen_roughness_texture = texture_of(material.sheen_roughness_image, false);
    // v8 主线二（2026-11-05）：clearcoat / specular 的贴图通道（**数据层**，着色未接）。
    // sRGB 口径：只有**颜色**类贴图走 sRGB；强度 / 粗糙度 / 法线都是线性数据。
    const int clearcoat_texture = texture_of(material.clearcoat_image, false);                    // R = 强度
    const int clearcoat_roughness_texture = texture_of(material.clearcoat_roughness_image, false); // G
    const int clearcoat_normal_texture = texture_of(material.clearcoat_normal_image, false);
    const int specular_texture = texture_of(material.specular_image, false);            // A = 强度
    const int specular_color_texture = texture_of(material.specular_color_image, true); // RGB = 颜色
    if (!warned_shader_ && !material.shader.empty())
    {
        warn("write_gltf: 自定义 shader '{}' 在 glTF 无落点（首期忽略）", material.shader);
        warned_shader_ = true;
    }

    const auto* base_color = reinterpret_cast<const float*>(&material.base_color_factor);
    const auto* emissive = reinterpret_cast<const float*>(&material.emissive_factor);

    rapidjson::Value pbr(rapidjson::kObjectType);
    rapidjson::Value base_color_factor(rapidjson::kArrayType);
    for (int i = 0; i < 4; ++i)
    {
        base_color_factor.PushBack(rapidjson::Value(static_cast<double>(base_color[i])), alloc());
    }
    pbr.AddMember("baseColorFactor", base_color_factor, alloc());
    pbr.AddMember("metallicFactor", rapidjson::Value(static_cast<double>(material.metallic_factor)), alloc());
    pbr.AddMember("roughnessFactor", rapidjson::Value(static_cast<double>(material.roughness_factor)), alloc());
    // 纹理信息：`index` = `textures[]` 索引；**省略 `texCoord`** = 用 TEXCOORD_0（规范默认）。
    // `*_image` 为空或编码失败时上面已给出 -1 ⇒ 这里就不写该键（材质退化为纯因子）。
    if (base_color_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        apply_texture_transform(info, base_color_texture, material.base_color_transform);
        pbr.AddMember("baseColorTexture", info, alloc());
    }
    if (mr_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        apply_texture_transform(info, mr_texture, material.metallic_roughness_transform);
        pbr.AddMember("metallicRoughnessTexture", info, alloc());
    }

    rapidjson::Value value(rapidjson::kObjectType);
    value.AddMember("pbrMetallicRoughness", pbr, alloc());

    rapidjson::Value emissive_factor(rapidjson::kArrayType);
    for (int i = 0; i < 3; ++i)
    {
        emissive_factor.PushBack(rapidjson::Value(static_cast<double>(emissive[i])), alloc());
    }
    value.AddMember("emissiveFactor", emissive_factor, alloc());
    if (emissive_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        apply_texture_transform(info, emissive_texture, material.emissive_transform);
        value.AddMember("emissiveTexture", info, alloc());
    }
    // v6 批次 3 步 1：遮蔽贴图（glTF `occlusionTexture`，**核心键**）。`strength`（规范 `minimum: 0`）
    // 挂在 `occlusionTexture` **内部** ⇒ **只能随贴图落盘**；无贴图时该键整体不存在（强度无处声明 ⇒ 不写）。
    // **默认 1.0 不写**（同 `doubleSided` / `alphaMode` / `emissiveStrength` 的"逐字节确定 + 产物简洁"纪律）。
    // 非法值（< 0 / NaN）⇒ 只写 `index`、不写 `strength` 并提示一次（宁可丢倍率也不产非法文件）。
    if (occlusion_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        apply_texture_transform(info, occlusion_texture, material.occlusion_transform);
        if (material.occlusion_strength != 1.0f)
        {
            if (!(material.occlusion_strength >= 0.0f)) // 反向判断同时拦住 NaN
            {
                if (!warned_occlusion_strength_)
                {
                    warn("write_gltf: 遮蔽强度 {} 非法（规范要求 >= 0）⇒ 不写 `strength`"
                         "（按规范默认 1.0 落盘）",
                         material.occlusion_strength);
                    warned_occlusion_strength_ = true;
                }
            }
            else
            {
                info.AddMember("strength",
                               rapidjson::Value(static_cast<double>(material.occlusion_strength)), alloc());
            }
        }
        value.AddMember("occlusionTexture", info, alloc());
    }
    // v6 批次 3 步 2：法线贴图（glTF `normalTexture`，**核心键**，切线空间扰动法线）。
    // 同 `occlusionTexture`：`scale` 挂在键**内部** ⇒ **只能随贴图落盘**；无贴图时该键整体不存在。
    // **默认 1.0 不写**（同 `strength` / `doubleSided` 的"逐字节确定 + 产物简洁"纪律）。
    // ⚠️ 规范对 `scale` **未设下限** ⇒ **负值合法**（翻转扰动方向）、**照写**；只有 NaN 不写并提示一次
    //    （与 `occlusionTexture.strength` 的 `minimum: 0` 校验**不同**，勿照抄那一套）。
    if (normal_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        apply_texture_transform(info, normal_texture, material.normal_transform);
        if (material.normal_scale != 1.0f)
        {
            // 仅拦 NaN：`NaN` 是唯一既不 `>= 0` 也不 `<= 0` 的值（反向判断，避免对 float 用 ==/!=）。
            if (!(material.normal_scale >= 0.0f) && !(material.normal_scale <= 0.0f))
            {
                if (!warned_normal_scale_)
                {
                    warn("write_gltf: 法线强度为 NaN ⇒ 不写 `scale`（按规范默认 1.0 落盘）");
                    warned_normal_scale_ = true;
                }
            }
            else
            {
                info.AddMember("scale",
                               rapidjson::Value(static_cast<double>(material.normal_scale)), alloc());
            }
        }
        value.AddMember("normalTexture", info, alloc());
    }
    if (material.double_sided)
    {
        value.AddMember("doubleSided", rapidjson::Value(true), alloc());
    }
    // v6 批次 1：半透明（glTF `alphaMode` / `alphaCutoff`，核心键、**无需扩展**）。
    // **默认值不写**（守"逐字节确定 + 产物简洁"纪律，与 `doubleSided` / 倍率键同款）：
    //   - `OPAQUE`（规范默认）⇒ 不写 `alphaMode`；
    //   - `MASK` / `BLEND` ⇒ 写；
    //   - `alphaCutoff` **仅 MASK 且值 ≠ 0.5（规范默认）时写**（其余情形写它无意义，只增噪声）。
    // ⚠️ `BLEND` 是**如实写出**（往返保真）；渲染端本期按不透明处理（混合 + 排序 = 步骤 2，
    //    见 docs/planning/alpha_blending.md）—— 故这里**不**降级成 `MASK`、也不吞掉该键。
    if (material.alpha_mode != AlphaMode::Opaque)
    {
        const char* mode_name = (material.alpha_mode == AlphaMode::Mask) ? "MASK" : "BLEND";
        value.AddMember("alphaMode", rapidjson::Value(mode_name, alloc()), alloc());
        if (material.alpha_mode == AlphaMode::Mask && material.alpha_cutoff != 0.5f)
        {
            value.AddMember("alphaCutoff",
                            rapidjson::Value(static_cast<double>(material.alpha_cutoff)), alloc());
        }
    }
    // v6 批次 2 步骤 1：自发光强度（`KHR_materials_emissive_strength`，glTF **2.1 合规必需**）。
    // **默认 1.0 不写**（与 `doubleSided` / `alphaMode` 同款纪律：产物里出现该扩展 = 强度真不是 1）。
    // ⚠️ 取值域（规范 `minimum: 0`）：负值 / NaN **不写**并提示一次（与灯的域校验同款处理 ——
    //    宁可丢这个倍率也不产非法文件；落在文件里的语义 = 规范默认 1.0）。
    // ⚠️ 要在 `PushBack` **之前**写进 `value`：材质级没有 `node_extensions` 那样的合并 helper。
    if (material.emissive_strength != 1.0f)
    {
        if (!(material.emissive_strength >= 0.0f)) // 反向判断同时拦住 NaN
        {
            if (!warned_emissive_strength_)
            {
                warn("write_gltf: 自发光强度 {} 非法（扩展 `{}` 要求 >= 0）⇒ 该扩展不写"
                     "（按规范默认 1.0 落盘）",
                     material.emissive_strength, kEmissiveStrengthExtension);
                warned_emissive_strength_ = true;
            }
        }
        else
        {
            rapidjson::Value strength(rapidjson::kObjectType);
            strength.AddMember("emissiveStrength",
                               rapidjson::Value(static_cast<double>(material.emissive_strength)),
                               alloc());
            material_extensions(value).AddMember(rapidjson::Value(kEmissiveStrengthExtension, alloc()),
                                                 strength, alloc());
            emissive_strength_used_ = true;
        }
    }

    // v7 往返 R4：`KHR_materials_unlit` —— **空对象 `{}` 即生效**（规范形态），
    // 语义 = 只输出主色、不算光照 / IBL。默认（非 unlit）**不写该键**。
    if (material.unlit)
    {
        material_extensions(value).AddMember(rapidjson::Value(kUnlitExtension, alloc()),
                                             rapidjson::Value(rapidjson::kObjectType), alloc());
        unlit_used_ = true;
    }
    // v7 往返 R4c：`KHR_materials_sheen`（**数据层**：因子 + 两张可选贴图 + 各自 UV 变换）。
    // 规范默认 `sheenColorFactor=(0,0,0)` = 无光泽层 ⇒ **全默认时不写该扩展**。
    {
        const bool has_factor = material.sheen_color_factor.x != 0.0f
                                || material.sheen_color_factor.y != 0.0f
                                || material.sheen_color_factor.z != 0.0f
                                || material.sheen_roughness_factor != 0.0f;
        if (has_factor || sheen_color_texture >= 0 || sheen_roughness_texture >= 0)
        {
            rapidjson::Value sheen(rapidjson::kObjectType);
            if (material.sheen_color_factor.x != 0.0f || material.sheen_color_factor.y != 0.0f
                || material.sheen_color_factor.z != 0.0f)
            {
                rapidjson::Value color(rapidjson::kArrayType);
                color.PushBack(rapidjson::Value(static_cast<double>(material.sheen_color_factor.x)), alloc());
                color.PushBack(rapidjson::Value(static_cast<double>(material.sheen_color_factor.y)), alloc());
                color.PushBack(rapidjson::Value(static_cast<double>(material.sheen_color_factor.z)), alloc());
                sheen.AddMember("sheenColorFactor", color, alloc());
            }
            if (material.sheen_roughness_factor != 0.0f)
            {
                sheen.AddMember("sheenRoughnessFactor",
                                rapidjson::Value(static_cast<double>(material.sheen_roughness_factor)),
                                alloc());
            }
            if (sheen_color_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, sheen_color_texture, material.sheen_color_transform);
                sheen.AddMember("sheenColorTexture", info, alloc());
            }
            if (sheen_roughness_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, sheen_roughness_texture,
                                        material.sheen_roughness_transform);
                sheen.AddMember("sheenRoughnessTexture", info, alloc());
            }
            material_extensions(value).AddMember(rapidjson::Value(kSheenExtension, alloc()), sheen,
                                                 alloc());
            sheen_used_ = true;
        }
    }
    // v8 主线二（2026-11-05）：`KHR_materials_clearcoat`（**数据层**，着色未接）。
    // 规范默认 clearcoatFactor = 0、clearcoatRoughnessFactor = 0 ⇒ **全默认不写该扩展**。
    {
        const bool has_factor = material.clearcoat_factor != 0.0f || material.clearcoat_roughness_factor != 0.0f;
        if (has_factor || clearcoat_texture >= 0 || clearcoat_roughness_texture >= 0
            || clearcoat_normal_texture >= 0)
        {
            rapidjson::Value coat(rapidjson::kObjectType);
            if (material.clearcoat_factor != 0.0f)
            {
                coat.AddMember("clearcoatFactor",
                               rapidjson::Value(static_cast<double>(material.clearcoat_factor)), alloc());
            }
            if (material.clearcoat_roughness_factor != 0.0f)
            {
                coat.AddMember("clearcoatRoughnessFactor",
                               rapidjson::Value(static_cast<double>(material.clearcoat_roughness_factor)),
                               alloc());
            }
            if (clearcoat_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, clearcoat_texture, material.clearcoat_transform);
                coat.AddMember("clearcoatTexture", info, alloc());
            }
            if (clearcoat_roughness_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, clearcoat_roughness_texture,
                                        material.clearcoat_roughness_transform);
                coat.AddMember("clearcoatRoughnessTexture", info, alloc());
            }
            if (clearcoat_normal_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, clearcoat_normal_texture,
                                        material.clearcoat_normal_transform);
                coat.AddMember("clearcoatNormalTexture", info, alloc());
            }
            material_extensions(value).AddMember(rapidjson::Value(kClearcoatExtension, alloc()), coat,
                                                 alloc());
            clearcoat_used_ = true;
        }
    }
    // `KHR_materials_ior`：规范默认 1.5 ⇒ **等于默认不写**（写了不改变行为，只会污染产物）。
    if (material.ior != 1.5f)
    {
        rapidjson::Value ior_value(rapidjson::kObjectType);
        ior_value.AddMember("ior", rapidjson::Value(static_cast<double>(material.ior)), alloc());
        material_extensions(value).AddMember(rapidjson::Value(kIorExtension, alloc()), ior_value, alloc());
        ior_used_ = true;
    }
    // `KHR_materials_specular`：规范默认 specularFactor = 1、specularColorFactor = (1,1,1)
    // ⇒ **全默认不写**。
    {
        const bool has_color = material.specular_color_factor.x != 1.0f
                               || material.specular_color_factor.y != 1.0f
                               || material.specular_color_factor.z != 1.0f;
        if (material.specular_factor != 1.0f || has_color || specular_texture >= 0
            || specular_color_texture >= 0)
        {
            rapidjson::Value spec(rapidjson::kObjectType);
            if (material.specular_factor != 1.0f)
            {
                spec.AddMember("specularFactor",
                               rapidjson::Value(static_cast<double>(material.specular_factor)), alloc());
            }
            if (has_color)
            {
                rapidjson::Value color(rapidjson::kArrayType);
                color.PushBack(rapidjson::Value(static_cast<double>(material.specular_color_factor.x)),
                               alloc());
                color.PushBack(rapidjson::Value(static_cast<double>(material.specular_color_factor.y)),
                               alloc());
                color.PushBack(rapidjson::Value(static_cast<double>(material.specular_color_factor.z)),
                               alloc());
                spec.AddMember("specularColorFactor", color, alloc());
            }
            if (specular_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, specular_texture, material.specular_transform);
                spec.AddMember("specularTexture", info, alloc());
            }
            if (specular_color_texture >= 0)
            {
                rapidjson::Value info(rapidjson::kObjectType);
                apply_texture_transform(info, specular_color_texture, material.specular_color_transform);
                spec.AddMember("specularColorTexture", info, alloc());
            }
            material_extensions(value).AddMember(rapidjson::Value(kSpecularExtension, alloc()), spec,
                                                 alloc());
            specular_used_ = true;
        }
    }
    add_extras(value, material);

    array("materials").PushBack(value, alloc());
    materials_.push_back(&material);
    return static_cast<int>(doc_["materials"].Size()) - 1;
}

void Builder::apply_texture_transform(rapidjson::Value& info, int index,
                                      const TextureTransform& transform)
{
    info.AddMember("index", rapidjson::Value(index), alloc());
    if (transform.is_identity())
    {
        return; // 规范默认全恒等 ⇒ 不写扩展（"产物里出现该扩展 = 变换真不是默认"）
    }
    rapidjson::Value value(rapidjson::kObjectType);
    if (transform.offset.x != 0.0f || transform.offset.y != 0.0f)
    {
        rapidjson::Value offset(rapidjson::kArrayType);
        offset.PushBack(rapidjson::Value(static_cast<double>(transform.offset.x)), alloc());
        offset.PushBack(rapidjson::Value(static_cast<double>(transform.offset.y)), alloc());
        value.AddMember("offset", offset, alloc());
    }
    if (transform.rotation != 0.0f)
    {
        value.AddMember("rotation", rapidjson::Value(static_cast<double>(transform.rotation)), alloc());
    }
    if (transform.scale.x != 1.0f || transform.scale.y != 1.0f)
    {
        rapidjson::Value scale(rapidjson::kArrayType);
        scale.PushBack(rapidjson::Value(static_cast<double>(transform.scale.x)), alloc());
        scale.PushBack(rapidjson::Value(static_cast<double>(transform.scale.y)), alloc());
        value.AddMember("scale", scale, alloc());
    }
    if (transform.tex_coord != 0u)
    {
        value.AddMember("texCoord", rapidjson::Value(transform.tex_coord), alloc());
    }

    rapidjson::Value extensions(rapidjson::kObjectType);
    extensions.AddMember(rapidjson::Value(kTextureTransformExtension, alloc()), value, alloc());
    info.AddMember("extensions", extensions, alloc());
    texture_transform_used_ = true;
}

rapidjson::Value& Builder::material_extensions(rapidjson::Value& material)
{
    if (!material.HasMember("extensions"))
    {
        material.AddMember("extensions", rapidjson::Value(rapidjson::kObjectType), alloc());
    }
    return material["extensions"];
}

} // namespace io_detail
} // namespace asg