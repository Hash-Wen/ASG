#include "gltf_builder_internal.h"

// 写入口（公开面只有这一个：`gltf.h` 的 `write_gltf`）。
// 类声明与文件级辅助在 `gltf_builder_internal.h`（`asg::io_detail`）。

namespace asg
{
// 本文件内使用 `io_detail` 的 `Builder` 与文件级辅助（`container_name` / `generator_for` 等）。
// `using namespace` 只作用于**本 TU**，不影响 `asg` 的公开面。
using namespace io_detail;

namespace io_detail
{


rapidjson::Value& Builder::array(const char* key)
{
    if (!doc_.HasMember(key))
    {
        doc_.AddMember(rapidjson::Value(key, alloc()), rapidjson::Value(rapidjson::kArrayType), alloc());
    }
    return doc_[key];
}

std::size_t Builder::append_bytes(const void* data, std::size_t size)
{
    while (bin_.size() % 4 != 0)
    {
        bin_.push_back(0); // 4 字节对齐（bufferView 起始偏移的对齐要求）
    }
    const std::size_t offset = bin_.size();
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    bin_.insert(bin_.end(), bytes, bytes + size);
    return offset;
}

int Builder::add_buffer_view(std::size_t offset, std::size_t length, int target)
{
    rapidjson::Value view(rapidjson::kObjectType);
    view.AddMember("buffer", rapidjson::Value(0), alloc());
    view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
    view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(length)), alloc());
    view.AddMember("target", rapidjson::Value(target), alloc());
    array("bufferViews").PushBack(view, alloc());
    return static_cast<int>(doc_["bufferViews"].Size()) - 1;
}

int Builder::build_accessor(const Data& data, bool indices)
{
    for (std::size_t i = 0; i < accessors_.size(); ++i)
    {
        if (accessors_[i] == AccessorKey{&data, indices})
        {
            return static_cast<int>(i);
        }
    }

    const std::size_t bytes = data.data_size();
    const std::size_t count = data.value_count();
    const std::size_t element = data.value_size();
    if (bytes == 0 || count == 0 || data.data_pointer() == nullptr)
    {
        warn("write_gltf: 空数据数组（{} 字节 / {} 元素），已跳过", bytes, count);
        return -1;
    }

    rapidjson::Value accessor(rapidjson::kObjectType);
    if (indices)
    {
        // 索引：2 字节 → UNSIGNED_SHORT / 4 字节 → UNSIGNED_INT（规范只允许这两种）。
        if (element != 2 && element != 4)
        {
            warn("write_gltf: 索引元素宽 {} 字节不受支持（需 2 或 4），已跳过", element);
            return -1;
        }
        accessor.AddMember("componentType",
                           rapidjson::Value(element == 2 ? kComponentUnsignedShort : kComponentUnsignedInt),
                           alloc());
        accessor.AddMember("type", rapidjson::Value("SCALAR", alloc()), alloc());
    }
    else
    {
        // 顶点属性：出 float 的 vec2/vec3/vec4（glTF 允许归一化整型，首期不做）。
        // ⚠️ `VEC4` 只有**逐实例 `ROTATION`**（`EXT_mesh_gpu_instancing`）在用 —— 它是四元数，
        //    四个分量全都要（与读侧 `keep_vec4` 对称）。
        if (element != 8 && element != 12 && element != 16)
        {
            warn("write_gltf: 顶点属性元素宽 {} 字节不受支持（首期只出 float vec2/vec3/vec4），已跳过", element);
            return -1;
        }
        accessor.AddMember("componentType", rapidjson::Value(kComponentFloat), alloc());
        accessor.AddMember("type",
                           rapidjson::Value(element == 8 ? "VEC2" : element == 16 ? "VEC4" : "VEC3", alloc()),
                           alloc());
    }
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("bufferView",
                       rapidjson::Value(add_buffer_view(append_bytes(data.data_pointer(), bytes), bytes,
                                                        indices ? kTargetElementArrayBuffer : kTargetArrayBuffer)),
                       alloc());

    // POSITION 必须带 `min`/`max`（规范要求）⇒ vec3 顶点属性一律算（对 NORMAL/TEXCOORD 无害）。
    if (!indices && element == 12)
    {
        float lo[3] = {0.0f, 0.0f, 0.0f};
        float hi[3] = {0.0f, 0.0f, 0.0f};
        local_bounds(data, lo, hi); // 与 `boundingVolume` 同口径（同一份 min/max）
        rapidjson::Value min_value(rapidjson::kArrayType);
        rapidjson::Value max_value(rapidjson::kArrayType);
        for (int c = 0; c < 3; ++c)
        {
            min_value.PushBack(rapidjson::Value(static_cast<double>(lo[c])), alloc());
            max_value.PushBack(rapidjson::Value(static_cast<double>(hi[c])), alloc());
        }
        accessor.AddMember("min", min_value, alloc());
        accessor.AddMember("max", max_value, alloc());
    }

    array("accessors").PushBack(accessor, alloc());
    accessors_.push_back(AccessorKey{&data, indices});
    return static_cast<int>(doc_["accessors"].Size()) - 1;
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

int Builder::build_image(const Image& image)
{
    return build_image_impl(image, GltfImageCodec::Png, true); // PNG 无色彩用途维度 ⇒ 恒 true
}

int Builder::build_second_image(const Image& image, bool color_data)
{
    // 档位来自选项 ⇒ 这里不必再传 codec（`Png` 档不会走到这里，调用方已用 `use_second` 拦住）。
    return build_image_impl(image, options_.image_codec, color_data);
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
        info.AddMember("index", rapidjson::Value(base_color_texture), alloc());
        pbr.AddMember("baseColorTexture", info, alloc());
    }
    if (mr_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        info.AddMember("index", rapidjson::Value(mr_texture), alloc());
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
        info.AddMember("index", rapidjson::Value(emissive_texture), alloc());
        value.AddMember("emissiveTexture", info, alloc());
    }
    // v6 批次 3 步 1：遮蔽贴图（glTF `occlusionTexture`，**核心键**）。`strength`（规范 `minimum: 0`）
    // 挂在 `occlusionTexture` **内部** ⇒ **只能随贴图落盘**；无贴图时该键整体不存在（强度无处声明 ⇒ 不写）。
    // **默认 1.0 不写**（同 `doubleSided` / `alphaMode` / `emissiveStrength` 的"逐字节确定 + 产物简洁"纪律）。
    // 非法值（< 0 / NaN）⇒ 只写 `index`、不写 `strength` 并提示一次（宁可丢倍率也不产非法文件）。
    if (occlusion_texture >= 0)
    {
        rapidjson::Value info(rapidjson::kObjectType);
        info.AddMember("index", rapidjson::Value(occlusion_texture), alloc());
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
        info.AddMember("index", rapidjson::Value(normal_texture), alloc());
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
            rapidjson::Value extensions(rapidjson::kObjectType);
            extensions.AddMember(rapidjson::Value(kEmissiveStrengthExtension, alloc()), strength,
                                 alloc());
            value.AddMember("extensions", extensions, alloc());
            emissive_strength_used_ = true;
        }
    }
    add_extras(value, material);

    array("materials").PushBack(value, alloc());
    materials_.push_back(&material);
    return static_cast<int>(doc_["materials"].Size()) - 1;
}

int Builder::build_mesh(const Geometry& geometry)
{
    const Data* position = geometry.vertex_array.get();
    if (position == nullptr || position->value_size() != 12)
    {
        warn("write_gltf: Geometry 缺有效顶点位置数组（需 vec3 / 12 字节），该节点已跳过");
        return -1;
    }

    const MeshKey key{position,
                      geometry.normal_array.get(),
                      geometry.tex_coord_array.get(),
                      geometry.color_array.get(),
                      geometry.indices.get(),
                      geometry.material.get()};
    for (std::size_t i = 0; i < meshes_.size(); ++i)
    {
        if (meshes_[i] == key)
        {
            return static_cast<int>(i); // 共享几何 ⇒ 复用同一 mesh
        }
    }

    const int position_accessor = build_accessor(*position, false);
    if (position_accessor < 0)
    {
        return -1;
    }

    rapidjson::Value attributes(rapidjson::kObjectType);
    attributes.AddMember("POSITION", rapidjson::Value(position_accessor), alloc());
    if (const Data* normal = geometry.normal_array.get(); normal != nullptr && normal->value_size() == 12)
    {
        const int index = build_accessor(*normal, false);
        if (index >= 0)
        {
            attributes.AddMember("NORMAL", rapidjson::Value(index), alloc());
        }
    }
    if (const Data* tex_coord = geometry.tex_coord_array.get(); tex_coord != nullptr && tex_coord->value_size() == 8)
    {
        const int index = build_accessor(*tex_coord, false);
        if (index >= 0)
        {
            attributes.AddMember("TEXCOORD_0", rapidjson::Value(index), alloc());
        }
    }
    if (const Data* color = geometry.color_array.get(); color != nullptr && color->value_size() == 12)
    {
        const int index = build_accessor(*color, false);
        if (index >= 0)
        {
            attributes.AddMember("COLOR_0", rapidjson::Value(index), alloc());
        }
    }

    rapidjson::Value primitive(rapidjson::kObjectType);
    primitive.AddMember("attributes", attributes, alloc());
    if (const Data* indices = geometry.indices.get(); indices != nullptr)
    {
        const int index = build_accessor(*indices, true);
        if (index >= 0)
        {
            primitive.AddMember("indices", rapidjson::Value(index), alloc());
        }
    }
    if (const Material* material = geometry.material.get(); material != nullptr)
    {
        const int index = build_material(*material);
        if (index >= 0)
        {
            primitive.AddMember("material", rapidjson::Value(index), alloc());
        }
    }

    rapidjson::Value primitives(rapidjson::kArrayType);
    primitives.PushBack(primitive, alloc());
    rapidjson::Value mesh(rapidjson::kObjectType);
    mesh.AddMember("primitives", primitives, alloc());
    add_extras(mesh, geometry);

    array("meshes").PushBack(mesh, alloc());
    meshes_.push_back(key);
    return static_cast<int>(doc_["meshes"].Size()) - 1;
}

int Builder::build_box_shape(const float size[3])
{
    const std::array<float, 3> key{size[0], size[1], size[2]};
    for (std::size_t i = 0; i < shapes_.size(); ++i)
    {
        if (shapes_[i] == key)
        {
            return static_cast<int>(i); // 同尺寸 ⇒ 复用同一 shape（与 mesh/accessor 同口径）
        }
    }

    // `shape.box.schema.json`：**轴对齐**、**居中于局部空间原点**、`size` = 各轴整边长（> 0）。
    rapidjson::Value sizes(rapidjson::kArrayType);
    for (int c = 0; c < 3; ++c)
    {
        sizes.PushBack(rapidjson::Value(static_cast<double>(size[c])), alloc());
    }
    rapidjson::Value box(rapidjson::kObjectType);
    box.AddMember("size", sizes, alloc());

    rapidjson::Value shape(rapidjson::kObjectType);
    shape.AddMember("type", rapidjson::Value("box", alloc()), alloc());
    shape.AddMember("box", box, alloc());

    array("shapes").PushBack(shape, alloc());
    shapes_.push_back(key);
    return static_cast<int>(doc_["shapes"].Size()) - 1;
}

void Builder::add_extras(rapidjson::Value& object, const Asset& source)
{
    rapidjson::Value extras;
    bool has_extras = false;

    const Metadata* metadata = source.metadata();
    if (metadata != nullptr && !metadata->empty())
    {
        write_extras(*metadata, extras, alloc()); // D94 通道（含保留键 `_asg_kinds` ⇒ 往返保真）
        has_extras = true;
    }

    // `Native`（2.1）档：稳定身份落 `extras` —— **保留键 `_asg_uuid`**（base64url 无补齐 = 22 字符）。
    // ⚠️ 2.1 draft **没有 `uid` 字段**（已核七处 schema + 对象模型全文）⇒ 只能走 extras；
    //    `Compat`（2.0）档**不写**（D95 §7.1：2.0 不需要身份）；对象未设 uuid 时也不写
    //    （导出**绝不自动生成** —— 自动生成会让每次产物不同、破坏逐字节对拍）。
    if (options_.profile == GltfProfile::Native && source.has_uuid())
    {
        if (!has_extras)
        {
            extras.SetObject(); // 无元数据表时也要有载体（只放保留键）
            has_extras = true;
        }
        const std::string id_text = source.uuid_text();
        extras.AddMember(rapidjson::Value(kExtrasUuidKey, alloc()),
                         rapidjson::Value(id_text.c_str(), alloc()), alloc());
    }

    if (has_extras)
    {
        object.AddMember("extras", extras, alloc());
    }
}

int Builder::build_light(const Light& light)
{
    // 派生类型判定：`KHR_lights_punctual` 只定义平行 / 点 / 聚光三种，**没有环境光**
    //（`AmbientLight` 及其环境图无标准落点）⇒ warn + 跳过，不静默丢灯。
    const auto* directional = dynamic_cast<const DirectionalLight*>(&light);
    const auto* point = dynamic_cast<const PointLight*>(&light);
    const auto* spot = dynamic_cast<const SpotLight*>(&light);
    if (directional == nullptr && point == nullptr && spot == nullptr)
    {
        warn("write_gltf: 光源 '{}' 在扩展 `{}` 无落点（该扩展只有 directional/point/spot）⇒ 已跳过",
             light.class_name(), kLightsExtension);
        return -1;
    }

    const char* type = spot != nullptr ? "spot" : (point != nullptr ? "point" : "directional");
    const auto* rgb = reinterpret_cast<const float*>(&light.color);
    const float inner = spot != nullptr ? spot->inner_angle : 0.0f;
    const float outer = spot != nullptr ? spot->outer_angle : 0.0f;

    // 取值域守卫（域值已实测：越界各报 1 个 error）⇒ 宁可跳过 + warn，也不写非法产物。
    // ⚠️ 用 `!(x >= 0)` 形式：NaN 也判为越界（普通 `x < 0` 会漏过 NaN）。
    bool in_range = light.intensity >= 0.0f;
    for (int c = 0; c < 3; ++c)
    {
        in_range = in_range && rgb[c] >= 0.0f && rgb[c] <= 1.0f;
    }
    if (spot != nullptr)
    {
        in_range = in_range && inner >= 0.0f && outer > inner && outer <= kHalfPi;
    }
    if (!in_range)
    {
        warn("write_gltf: 光源 '{}' 超出扩展 `{}` 的取值域"
             "（color 各分量 ∈[0,1] / intensity ≥ 0 / 0 ≤ 内锥 < 外锥 ≤ π/2）⇒ 已跳过",
             light.class_name(), kLightsExtension);
        return -1;
    }

    const std::array<float, 7> key{spot != nullptr ? 2.0f : (point != nullptr ? 1.0f : 0.0f),
                                   rgb[0],
                                   rgb[1],
                                   rgb[2],
                                   light.intensity,
                                   inner,
                                   outer};
    for (std::size_t i = 0; i < lights_.size(); ++i)
    {
        if (lights_[i] == key)
        {
            return static_cast<int>(i);
        }
    }

    rapidjson::Value value(rapidjson::kObjectType);
    value.AddMember("type", rapidjson::Value(type, alloc()), alloc());
    rapidjson::Value color(rapidjson::kArrayType);
    for (int c = 0; c < 3; ++c)
    {
        color.PushBack(rapidjson::Value(static_cast<double>(rgb[c])), alloc());
    }
    value.AddMember("color", color, alloc());
    value.AddMember("intensity", rapidjson::Value(static_cast<double>(light.intensity)), alloc());
    if (spot != nullptr)
    {
        // 这两个角就是**半角**（与 `SpotLight::inner_angle` / `outer_angle` 同语义 ⇒ 无换算）
        rapidjson::Value cone(rapidjson::kObjectType);
        cone.AddMember("innerConeAngle", rapidjson::Value(static_cast<double>(inner)), alloc());
        cone.AddMember("outerConeAngle", rapidjson::Value(static_cast<double>(outer)), alloc());
        value.AddMember("spot", cone, alloc());
    }
    // ⚠️ `range`（距离截断）**不写**：asg 的灯没有 range 字段（衰减是 shader 约定，见
    //    `state/light.h` 头注）⇒ 省略 = 无截断，与引擎行为一致（不臆造数值）。

    // 灯资源落在**根级扩展对象**里（`extensions.KHR_lights_punctual.lights`，不是根级 `lights`）。
    // ⚠️ rapidjson 引用在 AddMember/PushBack 后可能失效 ⇒ 两级容器都**现取现用**。
    if (!doc_.HasMember("extensions"))
    {
        doc_.AddMember("extensions", rapidjson::Value(rapidjson::kObjectType), alloc());
    }
    rapidjson::Value& extensions = doc_["extensions"];
    if (!extensions.HasMember(kLightsExtension))
    {
        extensions.AddMember(rapidjson::Value(kLightsExtension, alloc()),
                             rapidjson::Value(rapidjson::kObjectType),
                             alloc());
    }
    rapidjson::Value& extension = extensions[kLightsExtension];
    if (!extension.HasMember("lights"))
    {
        extension.AddMember("lights", rapidjson::Value(rapidjson::kArrayType), alloc());
    }
    rapidjson::Value& list = extension["lights"];
    list.PushBack(value, alloc());
    lights_.push_back(key);
    return static_cast<int>(list.Size()) - 1;
}

int Builder::build_camera(const Camera& camera)
{
    const float* p = reinterpret_cast<const float*>(&camera.projection_matrix());
    // 形态校验：只认 `maths::perspective()` 的对称透视（六个元素位置见本文件常量区注释）
    const bool plain = p[0] > 0.0f && p[5] > 0.0f && p[10] > 0.0f && p[14] > 0.0f && p[11] == -1.0f
                       && p[1] == 0.0f && p[2] == 0.0f && p[3] == 0.0f && p[4] == 0.0f && p[6] == 0.0f
                       && p[7] == 0.0f && p[8] == 0.0f && p[9] == 0.0f && p[12] == 0.0f && p[13] == 0.0f
                       && p[15] == 0.0f;
    if (!plain)
    {
        warn("write_gltf: 相机 '{}' 的投影不是 `maths::perspective()` 的对称透视形态"
             "（正交 / 偏心 / 抖动过 / 未设置投影）⇒ glTF 相机无法表达，已跳过",
             camera.class_name());
        return -1;
    }

    // 反解（推导见本文件常量区注释）+ glTF 取值域守卫（`yfov`/`aspectRatio`/`znear` > 0、`zfar` > `znear`）
    const float focal = p[5];                            // f = 1/tan(yfov/2)
    const float yfov = 2.0f * std::atan(1.0f / focal);
    const float aspect = focal / p[0];
    const float zfar = p[14] / p[10];                    // p[14] = p[10] · zfar
    const float znear = (p[10] * zfar) / (1.0f + p[10]); // 由 p[10] = znear/(zfar−znear) 解出
    if (!(yfov > 0.0f) || !(aspect > 0.0f) || !(znear > 0.0f) || !(zfar > znear))
    {
        warn("write_gltf: 相机 '{}' 反解出的投影参数越界（yfov={} aspect={} znear={} zfar={}）⇒ 已跳过",
             camera.class_name(), yfov, aspect, znear, zfar);
        return -1;
    }

    const std::array<float, 4> key{yfov, aspect, znear, zfar};
    for (std::size_t i = 0; i < cameras_.size(); ++i)
    {
        if (cameras_[i] == key)
        {
            return static_cast<int>(i);
        }
    }

    rapidjson::Value perspective_value(rapidjson::kObjectType);
    perspective_value.AddMember("yfov", rapidjson::Value(static_cast<double>(yfov)), alloc());
    perspective_value.AddMember("aspectRatio", rapidjson::Value(static_cast<double>(aspect)), alloc());
    perspective_value.AddMember("znear", rapidjson::Value(static_cast<double>(znear)), alloc());
    perspective_value.AddMember("zfar", rapidjson::Value(static_cast<double>(zfar)), alloc());

    rapidjson::Value value(rapidjson::kObjectType);
    value.AddMember("type", rapidjson::Value(kCameraPerspective, alloc()), alloc());
    value.AddMember("perspective", perspective_value, alloc());

    array("cameras").PushBack(value, alloc());
    cameras_.push_back(key);
    return static_cast<int>(doc_["cameras"].Size()) - 1;
}

bool Builder::fold_instancing(const Group& group, std::size_t index, std::vector<const Node*>& folded)
{
    folded.clear();

    // ① 收集候选：**恰好 1 个子节点**、且该子节点是 `Geometry` 叶子的 `MatrixTransform`。
    std::vector<const MatrixTransform*> candidates;
    const Geometry* shared = nullptr;
    for (const auto& child : group.children())
    {
        const auto* transform = child != nullptr ? dynamic_cast<const MatrixTransform*>(child.get()) : nullptr;
        if (transform == nullptr || transform->children().size() != 1u)
        {
            continue;
        }
        const auto* geometry = dynamic_cast<const Geometry*>(transform->children()[0].get());
        if (geometry == nullptr)
        {
            continue;
        }
        if (shared != nullptr && shared != geometry)
        {
            // 一个节点只能带**一个**实例化扩展（`mesh` 索引只有一个）⇒ 出现第二种几何即整体放弃。
            // 这不是错误：用户手写的"同一组下多个变换"本就该照原样写出（零扰动）。
            return false;
        }
        shared = geometry;
        candidates.push_back(transform);
    }
    if (candidates.size() < 2u || shared == nullptr)
    {
        return false;
    }

    // ② **先纯校验、后落笔**：逐实例矩阵必须能无损表示为 T · R · S（`decompose` 的适用前提），
    //    且行列式 > 0（逐实例 TRS **表达不了镜像**；退化缩放 = 0 也会让 `decompose` 失败）。
    const auto count = static_cast<std::uint32_t>(candidates.size());
    auto translations = Vec3Array::create(count, vec3(0.0f, 0.0f, 0.0f));
    auto rotations = Vec4Array::create(count, vec4(0.0f, 0.0f, 0.0f, 1.0f));
    auto scales = Vec3Array::create(count, vec3(1.0f, 1.0f, 1.0f));
    for (std::size_t i = 0; i < candidates.size(); ++i)
    {
        vec3 t;
        quat r;
        vec3 s;
        if (determinant(candidates[i]->matrix) <= 0.0f || !decompose(candidates[i]->matrix, t, r, s))
        {
            warn("write_gltf: 节点 {} 的 {} 个子节点看似同一几何的实例，但其中至少一个矩阵无法表示为"
                 " TRANSLATION/ROTATION/SCALE（镜像或退化缩放）⇒ 按普通子节点写出",
                 index,
                 candidates.size());
            return false;
        }
        (*translations)[i] = t;
        (*rotations)[i] = vec4(r.x, r.y, r.z, r.w);
        (*scales)[i] = s;
    }

    // ③ 落笔（此后不再有失败点：`build_accessor` 的失败分支都在写 `accessors[]` / 追加字节**之前**）。
    const int mesh = build_mesh(*shared);
    if (mesh < 0)
    {
        return false; // `build_mesh` 已 warn；退回普通子节点路径（各子节点会再判一次并跳过）
    }
    const int translation_accessor = build_accessor(*translations, false);
    const int rotation_accessor = build_accessor(*rotations, false);
    const int scale_accessor = build_accessor(*scales, false);
    if (translation_accessor < 0 || rotation_accessor < 0 || scale_accessor < 0)
    {
        warn("write_gltf: 节点 {} 的逐实例属性写不出 accessor ⇒ 按普通子节点写出", index);
        return false;
    }

    rapidjson::Value attributes(rapidjson::kObjectType);
    attributes.AddMember("TRANSLATION", rapidjson::Value(translation_accessor), alloc());
    attributes.AddMember("ROTATION", rapidjson::Value(rotation_accessor), alloc());
    attributes.AddMember("SCALE", rapidjson::Value(scale_accessor), alloc());
    rapidjson::Value extension(rapidjson::kObjectType);
    extension.AddMember("attributes", attributes, alloc());
    node_at(index).AddMember("mesh", rapidjson::Value(mesh), alloc());
    node_extensions(index).AddMember(rapidjson::Value(kInstancingExtension, alloc()), extension, alloc());
    instancing_used_ = true;

    for (const auto* candidate : candidates)
    {
        folded.push_back(candidate);
    }
    return true;
}

int Builder::build_node(const Node& node)
{
    const auto* geometry = dynamic_cast<const Geometry*>(&node);
    const auto* group = dynamic_cast<const Group*>(&node);
    const auto* transform = dynamic_cast<const MatrixTransform*>(&node);
    const auto* light = dynamic_cast<const Light*>(&node);
    const auto* camera = dynamic_cast<const Camera*>(&node);
    const auto* instancing = dynamic_cast<const InstancingNode*>(&node);

    // 不支持的节点类型（自研）：warn + 整棵子树跳过（不静默产出空节点）。
    if (group == nullptr && geometry == nullptr && light == nullptr && camera == nullptr)
    {
        warn("write_gltf: 节点类型 '{}' 暂不支持导出，其子树已跳过", node.class_name());
        return -1;
    }

    // 先序占位（glTF 的 node 索引自由编排 ⇒ 先占位便于子节点回填）。
    array("nodes").PushBack(rapidjson::Value(rapidjson::kObjectType), alloc());
    const std::size_t index = doc_["nodes"].Size() - 1;

    // v7 `V7.5`：记下「asg 变换节点 → 写出的 glTF node 索引」，动画通道要用它填 `target.node`。
    if (transform != nullptr)
    {
        node_indices_.emplace_back(transform, static_cast<int>(index));
    }

    // 可见性（v5 C42/C43 的落盘面）：`(mask & mask_visible) == 0` ⇔ `visible: false`。
    // 位置放在**最前**（与类型判定相邻）⇒ 产物里成员顺序稳定、便于逐字节对拍。
    // ⚠️ 共享子树（DAG）已由写出器**复制**（`build_node` 无节点缓存 ⇒ 同一 asg 节点在
    //   两个父下各产一个 glTF node，选项 `GltfSharedSubtrees::Inline` 的现行含义）⇒ 两条
    //   路径各自带"祖先是否隐藏"，与 asg 的**按路径**剪枝语义一致 ✓
    //   （`backlog.md` P1 第 3b 条；`SplitFiles` 仍未实现）。
    if ((node.mask() & mask_visible) == mask_off)
    {
        visibility_used_ = true;
        rapidjson::Value visible(rapidjson::kObjectType);
        visible.AddMember("visible", rapidjson::Value(false), alloc());
        node_extensions(index).AddMember(rapidjson::Value(kNodeVisibilityExtension, alloc()), visible, alloc());
    }

    // 局部变换：**列主序 16 个 float 原样落**（`MatrixTransform` 是 `Group` 派生，先判它）。
    if (transform != nullptr && !is_identity(transform->matrix))
    {
        rapidjson::Value matrix(rapidjson::kArrayType);
        const auto* v = reinterpret_cast<const float*>(&transform->matrix);
        for (int i = 0; i < 16; ++i)
        {
            matrix.PushBack(rapidjson::Value(static_cast<double>(v[i])), alloc());
        }
        node_at(index).AddMember("matrix", matrix, alloc());
    }

    // 光源叶子 ⇒ 节点级扩展 `KHR_lights_punctual.light`（资源索引）＋ 由灯参数反解**节点 TRS**：
    // 扩展规定「灯方向 = 节点本地 −Z、灯位置 = 节点原点」⇒
    //   - `PointLight.position` / `SpotLight.position`（**局部**坐标）⇒ `translation`
    //   - `DirectionalLight.direction` / `SpotLight.direction`（**局部**方向）⇒ `rotation`
    //     = `quat(本地 −Z, 方向)`（该构造自带平行 / 反平行退化处理 ⇒ 不碰万向节问题）
    if (light != nullptr)
    {
        const int light_index = build_light(*light);
        if (light_index < 0)
        {
            doc_["nodes"].PopBack(); // 撤回占位：灯不可导出 ⇒ 该节点也不写出
            return -1;
        }

        const auto* focused = dynamic_cast<const SpotLight*>(light);   // 聚光：位置 + 朝向
        const auto* positioned = dynamic_cast<const PointLight*>(light); // 点光：仅位置
        const vec3* position = nullptr;
        if (focused != nullptr)
        {
            position = &focused->position;
        }
        else if (positioned != nullptr)
        {
            position = &positioned->position;
        }
        const vec3* direction = nullptr;
        if (const auto* sun = dynamic_cast<const DirectionalLight*>(light); sun != nullptr)
        {
            direction = &sun->direction;
        }
        else if (focused != nullptr)
        {
            direction = &focused->direction;
        }

        if (position != nullptr)
        {
            rapidjson::Value translation(rapidjson::kArrayType);
            translation.PushBack(rapidjson::Value(static_cast<double>(position->x)), alloc());
            translation.PushBack(rapidjson::Value(static_cast<double>(position->y)), alloc());
            translation.PushBack(rapidjson::Value(static_cast<double>(position->z)), alloc());
            node_at(index).AddMember("translation", translation, alloc());
        }
        if (direction != nullptr)
        {
            // ⚠️ `!(len > 0)` 而非 `len <= 0`：零向量（含 NaN）无法表达朝向 ⇒ 跳过该灯。
            if (!(length2(*direction) > 0.0f))
            {
                warn("write_gltf: 光源 '{}' 的方向是零向量 / 非数（无法表达朝向）⇒ 该灯已跳过",
                     light->class_name());
                doc_["nodes"].PopBack();
                return -1;
            }
            // 方向**不做归一化**直接构造：方向只承载角度信息（长度无意义），`quat(from,to)`
            // 按夹角构造、结果与两向量长度无关 ⇒ 读回时自然是单位方向。
            const quat rotation(vec3(0.0f, 0.0f, -1.0f), *direction);
            rapidjson::Value value(rapidjson::kArrayType);
            for (int c = 0; c < 4; ++c)
            {
                value.PushBack(rapidjson::Value(static_cast<double>(rotation[c])), alloc());
            }
            node_at(index).AddMember("rotation", value, alloc());
        }

        rapidjson::Value reference(rapidjson::kObjectType);
        reference.AddMember("light", rapidjson::Value(light_index), alloc());
        // 经 `node_extensions` 合并（该节点可能已因可见性建有 `extensions` 对象）
        node_extensions(index).AddMember(rapidjson::Value(kLightsExtension, alloc()), reference, alloc());
    }

    // 相机叶子 ⇒ 节点级 `camera` 索引 + **相机→世界**矩阵：
    // glTF 相机看节点本地 −Z ⇒ `inverse(视图矩阵)` 就是"相机在世界里的位姿"；但引擎的视图矩阵是
    // **世界空间**的（见 `app/view_matrix.h`）⇒ 相机挂在变换之下时要**除去祖先变换**，才是 glTF
    // 需要的**局部**矩阵（否则祖先会被施加两次 —— 静默错位，比拒绝更糟）。
    if (camera != nullptr)
    {
        const int camera_index = build_camera(*camera);
        const ref_ptr<ViewMatrix> view = camera->view_matrix();
        if (camera_index < 0 || view == nullptr)
        {
            if (view == nullptr)
            {
                warn("write_gltf: 相机 '{}' 的视图矩阵为空（`ViewMatrix` 策略未设置）⇒ 该相机已跳过",
                     camera->class_name());
            }
            doc_["nodes"].PopBack();
            return -1;
        }
        const mat4 local = inverse(ancestor_world_) * inverse(view->transform());
        if (!is_identity(local))
        {
            rapidjson::Value matrix(rapidjson::kArrayType);
            const auto* v = reinterpret_cast<const float*>(&local);
            for (int i = 0; i < 16; ++i)
            {
                matrix.PushBack(rapidjson::Value(static_cast<double>(v[i])), alloc());
            }
            node_at(index).AddMember("matrix", matrix, alloc());
        }
        node_at(index).AddMember("camera", rapidjson::Value(camera_index), alloc());
    }

    // 几何叶子 ⇒ `mesh`；几何不可导出则连节点一起撤（PopBack 撤回占位）。
    if (geometry != nullptr)
    {
        const int mesh = build_mesh(*geometry);
        if (mesh < 0)
        {
            doc_["nodes"].PopBack();
            return -1;
        }
        node_at(index).AddMember("mesh", rapidjson::Value(mesh), alloc());
    }

    // 实例化节点（读侧双轨产出的 `InstancingNode`）：逐实例 T/R/S 直接写成本扩展 + `mesh`；
    // 其"子节点"就是被实例化的唯一 mesh（已由扩展引用）⇒ 不再单独写 children。
    // 缺省分量按单位值补齐（规范语义，与读侧展开档一致）；无单几何子 / accessor 建失败 ⇒ 退回
    // 普通组（下方 children 循环照写，不丢数据）。
    bool wrote_instancing = false;
    if (instancing != nullptr && instancing->instance_count() > 0u)
    {
        const Geometry* shared = nullptr;
        for (const auto& child : instancing->children())
        {
            if (child != nullptr)
            {
                if (const auto* candidate = child->cast<const Geometry>(); candidate != nullptr)
                {
                    shared = candidate;
                    break;
                }
            }
        }
        const std::uint32_t count = instancing->instance_count();
        if (shared != nullptr)
        {
            const int mesh = build_mesh(*shared);
            auto translations = Vec3Array::create(count, vec3(0.0f, 0.0f, 0.0f));
            auto rotations = Vec4Array::create(count, vec4(0.0f, 0.0f, 0.0f, 1.0f));
            auto scales = Vec3Array::create(count, vec3(1.0f, 1.0f, 1.0f));
            for (std::uint32_t i = 0; i < count; ++i)
            {
                if (instancing->translations)
                {
                    (*translations)[i] = (*instancing->translations)[i];
                }
                if (instancing->rotations)
                {
                    (*rotations)[i] = (*instancing->rotations)[i];
                }
                if (instancing->scales)
                {
                    (*scales)[i] = (*instancing->scales)[i];
                }
            }
            const int translation_accessor = build_accessor(*translations, false);
            const int rotation_accessor = build_accessor(*rotations, false);
            const int scale_accessor = build_accessor(*scales, false);
            if (mesh >= 0 && translation_accessor >= 0 && rotation_accessor >= 0 && scale_accessor >= 0)
            {
                rapidjson::Value attributes(rapidjson::kObjectType);
                attributes.AddMember("TRANSLATION", rapidjson::Value(translation_accessor), alloc());
                attributes.AddMember("ROTATION", rapidjson::Value(rotation_accessor), alloc());
                attributes.AddMember("SCALE", rapidjson::Value(scale_accessor), alloc());
                rapidjson::Value extension(rapidjson::kObjectType);
                extension.AddMember("attributes", attributes, alloc());
                node_at(index).AddMember("mesh", rapidjson::Value(mesh), alloc());
                node_extensions(index).AddMember(rapidjson::Value(kInstancingExtension, alloc()), extension, alloc());
                instancing_used_ = true;
                wrote_instancing = true;
            }
        }
        if (!wrote_instancing)
        {
            warn("write_gltf: 节点 {} 的 `InstancingNode` 无法无损写出（无单几何子 / accessor 建失败）⇒ "
                 "按普通组写出",
                 index);
        }
    }

    // 子节点（`Group` 派生，含 `MatrixTransform`）。`InstancingNode` 成功写出扩展时其 mesh 已由
    // 扩展引用 ⇒ 不再单独写 children（否则会多写一份"单实例"的 mesh）。
    if (group != nullptr && !wrote_instancing)
    {
        // 实例化（`EXT_mesh_gpu_instancing`，v6 `V6.5` 步 1）：先看子节点是否是"同一几何的 N 个实例"
        // ⇒ 折回扩展（**读侧展开的逆运算**）。位置在 `children` 之前 ⇒ 成员顺序稳定
        //（`mesh` → `extensions` → `children`）；被折叠的子节点**不再**单独写出。
        std::vector<const Node*> folded;
        fold_instancing(*group, index, folded);

        // 祖先世界变换累积：把本层的 `matrix`（缺省即恒等）乘进去 —— 相机的局部矩阵要用它
        // 除去祖先变换（灯用自己的局部 position/direction ⇒ 不受影响）。
        const mat4 saved_ancestor = ancestor_world_;
        ancestor_world_ = saved_ancestor * (transform != nullptr ? transform->matrix : mat4());
        rapidjson::Value children(rapidjson::kArrayType);
        for (const auto& child : group->children())
        {
            if (child == nullptr)
            {
                continue;
            }
            if (std::find(folded.begin(), folded.end(), child.get()) != folded.end())
            {
                continue; // 已折进 `EXT_mesh_gpu_instancing`
            }
            const int child_index = build_node(*child);
            if (child_index >= 0)
            {
                children.PushBack(rapidjson::Value(child_index), alloc());
            }
        }
        if (children.Size() > 0)
        {
            // ⚠️ 空数组**不写**：规范各数组字段均 `minItems: 1`（空数组非法）。
            node_at(index).AddMember("children", children, alloc());
        }
        ancestor_world_ = saved_ancestor; // 还原（兄弟子树互不影响）
    }

    // --- `Native`（2.1）：节点级 `boundingVolume`（几何叶子**与组节点**）------------
    // 2.1 的 `boundingVolume` **不含几何**：它是 `shape` 索引 + TRS（**节点本地空间**），
    // 几何落在顶层 `shapes[]`（见 `build_box_shape`）。
    // 盒 = 节点**局部空间**的 AABB：几何叶子 = 顶点 AABB；组节点 = 各子节点子树盒的并集
    //（见 `node_local_box`）⇒ 全轴对齐 ⇒ 恰可**无损**表达为「轴对齐 box（居中原点）+
    // `translation` = 盒心」；"父包住后代"由并集构造保证。
    // ⚠️ box 要求各轴尺寸 **> 0**（`shape.box.schema.json` 的 `exclusiveMinimum: 0`）
    //    ⇒ 平面子树（某轴尺寸 0）**跳过 + warn**（不产非法字段）。
    // ⚠️ 子树内没有几何（空组 / 纯变换）⇒ **静默省略**（`boundingVolume` 本就是可选项）。
    if (options_.profile == GltfProfile::Native)
    {
        dbox local_box;
        if (node_local_box(node, local_box))
        {
            const double size[3] = {local_box.max.x - local_box.min.x,
                                    local_box.max.y - local_box.min.y,
                                    local_box.max.z - local_box.min.z};
            const double center[3] = {(local_box.min.x + local_box.max.x) * 0.5,
                                      (local_box.min.y + local_box.max.y) * 0.5,
                                      (local_box.min.z + local_box.max.z) * 0.5};
            if (size[0] > 0.0 && size[1] > 0.0 && size[2] > 0.0)
            {
                const float size_f[3] = {static_cast<float>(size[0]), static_cast<float>(size[1]),
                                         static_cast<float>(size[2])};
                const int shape = build_box_shape(size_f);
                rapidjson::Value volume(rapidjson::kObjectType);
                volume.AddMember("shape", rapidjson::Value(shape), alloc());
                if (center[0] != 0.0 || center[1] != 0.0 || center[2] != 0.0)
                {
                    rapidjson::Value translation(rapidjson::kArrayType);
                    for (const double value : center)
                    {
                        translation.PushBack(rapidjson::Value(value), alloc());
                    }
                    volume.AddMember("translation", translation, alloc());
                }
                node_at(index).AddMember("boundingVolume", volume, alloc());
            }
            else
            {
                warn("write_gltf: 包围体在某个轴上尺寸为 0（平面子树）⇒ 2.1 box 形状要求各轴尺寸 > 0，"
                     "该节点的 boundingVolume 已跳过");
            }
        }
    }

    add_extras(node_at(index), node);
    return static_cast<int>(index);
}

bool Builder::build(const ref_ptr<Object>& root)
{
    doc_.SetObject();

    rapidjson::Value asset(rapidjson::kObjectType);
    // 版本号写在**它该在的地方**（`asset.version`）：档位名不带 2.0/2.1（见设计稿 §2）
    const char* version = options_.profile == GltfProfile::Native ? kVersionNative : kVersionCompat;
    asset.AddMember("version", rapidjson::Value(version, alloc()), alloc());
    asset.AddMember("generator", rapidjson::Value(generator_.c_str(), alloc()), alloc());
    doc_.AddMember("asset", asset, alloc());

    const auto* node = root != nullptr ? dynamic_cast<const Node*>(root.get()) : nullptr;
    if (node == nullptr)
    {
        warn("write_gltf: 根对象必须是场景节点（Node 派生），当前为 '{}'",
             root != nullptr ? root->class_name() : "<空>");
        return false;
    }

    const int root_index = build_node(*node);
    if (root_index < 0)
    {
        warn("write_gltf: 根节点不可导出，已中止（无任何节点写出）");
        return false;
    }

    // v7 `V7.5`：动画必须在**节点写出之后**（通道的 `target.node` 要用新索引）。
    write_animations(*node);

    rapidjson::Value scene_nodes(rapidjson::kArrayType);
    scene_nodes.PushBack(rapidjson::Value(root_index), alloc());
    rapidjson::Value scene(rapidjson::kObjectType);
    scene.AddMember("nodes", scene_nodes, alloc());
    rapidjson::Value scenes(rapidjson::kArrayType);
    scenes.PushBack(scene, alloc());
    doc_.AddMember("scenes", scenes, alloc());
    doc_.AddMember("scene", rapidjson::Value(0), alloc());

    // 用到扩展 ⇒ 根级 `extensionsUsed` **必须**声明（实测：缺声明报 2 个 error）。
    // ⚠️ `extensionsRequired` **不写**：灯与节点可见性都是"可忽略扩展"（viewer 不认识它照样
    //    能显示几何），按规范语义写进 required 会让"不支持该扩展的 viewer **必须拒绝整个
    //    文件**" ⇒ 反而更不可读。`GltfWriteOptions::extensions_required` 留给将来真正必需的
    //    扩展（当前无）。
    // 顺序固定（**字母序**：`EXT_` < `KHR_`，同前缀内按字母）⇒ 同一场景两次导出逐字节一致。
    // 两个第二源扩展**互斥**（`image_codec` 是单值枚举）⇒ `KHR_texture_basisu` 落在 KHR 段末尾
    //（`KHR_node_visibility` < `KHR_texture_basisu`），任一档都不会破坏字母序。
    if (!lights_.empty() || emissive_strength_used_ || visibility_used_ || second_source_used_ || instancing_used_)
    {
        rapidjson::Value used(rapidjson::kArrayType);
        if (instancing_used_)
        {
            used.PushBack(rapidjson::Value(kInstancingExtension, alloc()), alloc()); // EXT_mesh_… < EXT_texture_…
        }
        if (second_source_used_ && options_.image_codec == GltfImageCodec::WebP)
        {
            used.PushBack(rapidjson::Value(kTextureWebpExtension, alloc()), alloc());
        }
        if (!lights_.empty())
        {
            used.PushBack(rapidjson::Value(kLightsExtension, alloc()), alloc());
        }
        if (emissive_strength_used_)
        {
            used.PushBack(rapidjson::Value(kEmissiveStrengthExtension, alloc()), alloc());
        }
        if (visibility_used_)
        {
            used.PushBack(rapidjson::Value(kNodeVisibilityExtension, alloc()), alloc());
        }
        if (second_source_used_ && options_.image_codec == GltfImageCodec::Ktx2)
        {
            used.PushBack(rapidjson::Value(kTextureBasisuExtension, alloc()), alloc());
        }
        doc_.AddMember("extensionsUsed", used, alloc());
    }

    // `buffers` 在**遍历结束后**才加：此刻才知道二进制载荷是否为空
    //（空则整段省略 —— 规范 `minItems: 1` 不允许空数组）。
    if (!bin_.empty())
    {
        // 末尾补齐到 4 字节：`append_bytes` 只保证**每次追加的起始**对齐，末段长度可能不是
        // 4 的倍数；整体补齐可让 `byteLength` 与"按 4 对齐"的读法都无歧义（GLB 的 BIN chunk
        // 本身也要求 4 对齐 ⇒ 同一份载荷两处通用）。
        while (bin_.size() % 4 != 0)
        {
            bin_.push_back(0);
        }
        rapidjson::Value buffer(rapidjson::kObjectType);
        buffer.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bin_.size())), alloc());
        // `uri` 三形态：
        //   External ⇒ 旁路 `.bin` 的相对文件名；Embedded ⇒ **Data URI**（此处才生成：需要完整
        //   载荷；内联的就是这份载荷、与上面的 `byteLength` **同源** ⇒ 满足实测到的
        //   "`byteLength` 必须等于解码字节数"约束）；Binary（GLB）⇒ 不写 `uri`（即 BIN chunk）。
        const std::string uri =
            embedded_ ? kEmbeddedUriPrefix + detail::base64_encode(bin_.data(), bin_.size()) : bin_uri_;
        if (!uri.empty())
        {
            buffer.AddMember("uri", rapidjson::Value(uri.c_str(), alloc()), alloc());
        }
        array("buffers").PushBack(buffer, alloc());
    }
    return true;
}

std::string Builder::json() const
{
    rapidjson::StringBuffer buffer;
    if (options_.pretty_json)
    {
        rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
        writer.SetIndent(' ', 2);
        doc_.Accept(writer);
    }
    else
    {
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        doc_.Accept(writer);
    }
    return std::string(buffer.GetString(), buffer.GetSize());
}

bool write_file(const Path& path, const void* data, std::size_t size)
{
    std::ofstream out(std::filesystem::path(path.native()), std::ios::binary | std::ios::trunc);
    if (!out)
    {
        warn("write_gltf: 无法写入文件 '{}'", path.string());
        return false;
    }
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out)
    {
        warn("write_gltf: 写入文件 '{}' 时出错", path.string());
        return false;
    }
    return true;
}


} // namespace io_detail

bool write_gltf(const ref_ptr<Object>& root, const Path& filename, const GltfWriteOptions& options)
{
    const bool binary = options.container == GltfContainer::Binary;
    const bool embedded = options.container == GltfContainer::Embedded;
    if (!binary && !embedded && options.container != GltfContainer::External)
    {
        // `Packaged` 仍缺：需要 2.1 的 `files` 虚拟文件系统 + External Assets 机制（TF13 未决）
        warn("write_gltf: 容器 '{}' 尚未实现（当前支持 External / Embedded / Binary）",
             container_name(options.container));
        return false;
    }
    // ⚠️ 2026-09-28（C19）：**不再拒绝 `{Native, Binary}`** —— 原守卫的前提"2.1 的 `.glb` = GLB v3"
    // 是错的 ✗：GLB 头的版本号只表示【容器版本】，与 `asset.version`（JSON 版本）**无关**
    //（`docs/planning/gltf_export_modes.md` 文首的规范核对原文 ⭐）⇒「**GLB v2 容器 + 2.1 JSON**」
    // 合法 ⇒ 直接复用已验证的 v2 码路即可（零新容器代码）。
    // `GlbVersion::V3`（64 位容器）仍显式拒绝：只在 >4 GiB 才需要，且规范 GLB 章**至今未核** ✗。
    if (binary && options.glb_version == GlbVersion::V3)
    {
        warn("write_gltf: GLB v3（64 位容器）未实现（请用 Auto / V2）");
        return false;
    }

    // `.bin` = 同目录同名、仅换扩展名（`External` 姿态）；JSON 里的 `uri` 用**相对文件名**
    //（只留文件名部分、**保留**扩展名 —— `simple_filename` 会连扩展名一起去掉，故补回）。
    // Embedded：`uri` 由 Builder 写成 **Data URI** ⇒ 这里留空、且**不产旁路 `.bin`**。
    // Binary（GLB）：`uri` **留空** ⇒ Builder 不写该键 ⇒ 载荷进 BIN chunk。
    const Path bin_path = remove_extension(filename) + Path(".bin");
    std::string bin_uri;
    if (!binary && !embedded)
    {
        bin_uri = (simple_filename(bin_path) + file_extension(bin_path)).string();
    }

    // External 容器的贴图落盘前缀（与 `.bin` 完全同法：`<dir>/<name>_tex` + `<n>.png`）：
    //   `texture_base_` = 带目录的完整前缀（落盘用）；`texture_uri_prefix_` = 只留文件名的部分
    //   （JSON 里的相对 `uri` 用）—— 两者同源，故不会指纹到不同目录。
    const Path texture_base = remove_extension(filename) + Path("_tex");
    const std::string texture_uri_prefix = simple_filename(texture_base).string();

    Builder builder(options, bin_uri, generator_for(options), embedded, texture_base, texture_uri_prefix);
    if (!builder.build(root))
    {
        return false;
    }

    const std::string text = builder.json();
    if (binary)
    {
        // 单文件：头 + JSON chunk + BIN chunk 一次写盘（不再产任何旁路 `.bin`）
        const std::vector<std::uint8_t> glb = pack_glb(text, builder.bin());
        return write_file(filename, glb.data(), glb.size());
    }

    if (!write_file(filename, text.data(), text.size()))
    {
        return false;
    }
    if (embedded)
    {
        // 载荷已 base64 内联进 JSON ⇒ **不产旁路 `.bin`**（单文件自足正是 Embedded 的意义）
        return true;
    }
    const auto& bin = builder.bin();
    if (!bin.empty() && !write_file(bin_path, bin.data(), bin.size()))
    {
        return false;
    }
    return true;
}

// ===== v7 `V7.5`：动画写出 =====

int Builder::build_float_accessor(const float* values, std::size_t count, std::size_t components,
                                  const char* type_name)
{
    if (values == nullptr || count == 0u || components == 0u || components > 4u)
    {
        return -1;
    }

    const std::size_t bytes = count * components * sizeof(float);
    const std::size_t offset = append_bytes(values, bytes);

    // ⚠️ 动画数据的 `bufferView` **不能带 `target`**（规范只允许 ARRAY_BUFFER / ELEMENT_ARRAY_BUFFER，
    // 动画数据两者都不是）。故这里单独构造，不复用 `add_buffer_view`（它无条件写 target）。
    rapidjson::Value view(rapidjson::kObjectType);
    view.AddMember("buffer", rapidjson::Value(0), alloc());
    view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
    view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bytes)), alloc());
    array("bufferViews").PushBack(view, alloc());
    const int view_index = static_cast<int>(doc_["bufferViews"].Size()) - 1;

    // min/max：**时间轴是规范强制要求**（`sampler.input` 必须带），值轴一并给出便于校验。
    float lo[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float hi[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (std::size_t c = 0; c < components; ++c)
    {
        lo[c] = values[c];
        hi[c] = values[c];
    }
    for (std::size_t i = 1; i < count; ++i)
    {
        for (std::size_t c = 0; c < components; ++c)
        {
            const float v = values[i * components + c];
            lo[c] = v < lo[c] ? v : lo[c];
            hi[c] = v > hi[c] ? v : hi[c];
        }
    }

    rapidjson::Value accessor(rapidjson::kObjectType);
    accessor.AddMember("bufferView", rapidjson::Value(view_index), alloc());
    accessor.AddMember("componentType", rapidjson::Value(kComponentFloat), alloc());
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("type", rapidjson::Value(type_name, alloc()), alloc());
    rapidjson::Value min_values(rapidjson::kArrayType);
    rapidjson::Value max_values(rapidjson::kArrayType);
    for (std::size_t c = 0; c < components; ++c)
    {
        min_values.PushBack(rapidjson::Value(lo[c]), alloc());
        max_values.PushBack(rapidjson::Value(hi[c]), alloc());
    }
    accessor.AddMember("min", min_values, alloc());
    accessor.AddMember("max", max_values, alloc());

    array("accessors").PushBack(accessor, alloc());
    return static_cast<int>(doc_["accessors"].Size()) - 1;
}

void Builder::write_animations(const Node& root)
{
    // 收集所有 `AnimationGroup`（对齐 `vsg::AnimationGroup`：动画是模型的一部分）。
    std::vector<const AnimationGroup*> groups;
    const auto collect = [&groups](const Node& node, const auto& self) -> void
    {
        if (const auto* group = dynamic_cast<const AnimationGroup*>(&node))
        {
            groups.push_back(group);
        }
        if (const auto* children = dynamic_cast<const Group*>(&node))
        {
            for (const auto& child : children->children())
            {
                if (child != nullptr)
                {
                    self(*child, self);
                }
            }
        }
    };
    collect(root, collect);

    if (groups.empty())
    {
        return;
    }

    const auto node_index_of = [this](const MatrixTransform* transform) -> int
    {
        for (const auto& entry : node_indices_)
        {
            if (entry.first == transform)
            {
                return entry.second;
            }
        }
        return -1;
    };

    rapidjson::Value& animations = array("animations");
    for (const AnimationGroup* group : groups)
    {
        for (const Animation& animation : group->animations)
        {
            rapidjson::Value out_animation(rapidjson::kObjectType);
            if (!animation.name.empty())
            {
                out_animation.AddMember("name", rapidjson::Value(animation.name.c_str(), alloc()), alloc());
            }

            rapidjson::Value out_samplers(rapidjson::kArrayType);
            rapidjson::Value out_channels(rapidjson::kArrayType);

            for (const AnimationChannel& channel : animation.channels)
            {
                const MatrixTransform* target =
                    (channel.node < group->nodes.size()) ? group->nodes[channel.node] : nullptr;
                const int target_index = node_index_of(target);
                if (target == nullptr || target_index < 0)
                {
                    // 关键帧可能指向本次没有写出的节点（被可见性剪枝 / 不是变换节点）⇒ 跳过该通道，
                    // 但**保留其余通道**（不因一条失败丢整条动画）。
                    warn("write_gltf: 动画 '{}' 的通道目标节点未写出，已跳过该通道", animation.name);
                    continue;
                }
                if (channel.times.empty() || channel.values.empty())
                {
                    continue;
                }

                const std::size_t components = (channel.path == AnimationPath::Rotation) ? 4u : 3u;
                const std::size_t slots = channel.value_slots();          // CUBICSPLINE ⇒ 3
                const std::size_t keys = channel.times.size();
                if (channel.values.size() != keys * slots * components)
                {
                    warn("write_gltf: 动画 '{}' 的通道数据长度与关键帧数不符，已跳过", animation.name);
                    continue;
                }

                const int input_accessor =
                    build_float_accessor(channel.times.data(), keys, 1u, "SCALAR");
                const int output_accessor = build_float_accessor(channel.values.data(), keys * slots,
                                                                 components,
                                                                 components == 4u ? "VEC4" : "VEC3");
                if (input_accessor < 0 || output_accessor < 0)
                {
                    continue;
                }

                rapidjson::Value sampler(rapidjson::kObjectType);
                sampler.AddMember("input", rapidjson::Value(input_accessor), alloc());
                sampler.AddMember("output", rapidjson::Value(output_accessor), alloc());
                const char* interpolation =
                    channel.interpolation == AnimationInterpolation::Step          ? "STEP"
                    : channel.interpolation == AnimationInterpolation::CubicSpline ? "CUBICSPLINE"
                                                                                   : "LINEAR";
                sampler.AddMember("interpolation", rapidjson::Value(interpolation, alloc()), alloc());
                const int sampler_index = static_cast<int>(out_samplers.Size());
                out_samplers.PushBack(sampler, alloc());

                rapidjson::Value target_object(rapidjson::kObjectType);
                target_object.AddMember("node", rapidjson::Value(target_index), alloc());
                const char* path = channel.path == AnimationPath::Rotation   ? "rotation"
                                   : channel.path == AnimationPath::Scale    ? "scale"
                                                                             : "translation";
                target_object.AddMember("path", rapidjson::Value(path, alloc()), alloc());

                rapidjson::Value out_channel(rapidjson::kObjectType);
                out_channel.AddMember("sampler", rapidjson::Value(sampler_index), alloc());
                out_channel.AddMember("target", target_object, alloc());
                out_channels.PushBack(out_channel, alloc());
            }

            if (out_channels.Empty())
            {
                continue; // 整条动画的通道都不可写 ⇒ 不产出空动画
            }
            out_animation.AddMember("samplers", out_samplers, alloc());
            out_animation.AddMember("channels", out_channels, alloc());
            animations.PushBack(out_animation, alloc());
        }
    }

    if (animations.Empty())
    {
        doc_.RemoveMember("animations");
    }
}


} // namespace asg