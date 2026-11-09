#include <asg/state/material.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cstdint>
#include <cstring>
#include <utility>

namespace asg
{

namespace
{
// ref_ptr<Object> 三态比较（base_color_image/sampler 两个 Object 派生成员）。
int compare_material_object(const ref_ptr<Object>& lhs, const ref_ptr<Object>& rhs)
{
    if (lhs == rhs)
    {
        return 0;
    }
    if (!lhs)
    {
        return -1;
    }
    if (!rhs)
    {
        return 1;
    }
    return lhs->compare(*rhs);
}

// IEEE-754 位模式 → **单调整数键**：升序与数值序一致，且对 NaN / ±0 给出稳定**全序**。
//   符号位为 1（负数，含 -0）→ 整串取反；否则 → 只翻转符号位。
// 为什么需要：`Material::compare` 是材质去重键（`std::map`/`std::set` 语义），必须构成**严格弱序**。
std::uint32_t float_order_key(float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x80000000u) != 0 ? ~bits : (bits | 0x80000000u);
}

// vec4 数值比较：分量逐一比较，首个不同分量决定序。
// ⚠️ **不得**用「`lhs != rhs` + `<`」的组合：NaN 下 `a != a` 为真而 `a < a` 为假 → 返回 1 →
// `compare(a, a) != 0`（**非自反**）→ 破坏严格弱序 → `std::map` 键行为未定义。
// `shader_params` 是公共 API 字段，程序化写入 NaN 可达（`tools/scene_diff --params nan,...` 亦然）
// → 2026-09-11 对抗审查 MED-001。故改走位模式全序；
// 副作用（可接受）：`-0.0` 与 `+0.0` 视为不同值（最多多一次缓存未命中，不影响正确性）。
int compare_vec4(const vec4& lhs, const vec4& rhs)
{
    for (int i = 0; i < 4; ++i)
    {
        const std::uint32_t a = float_order_key(lhs.value[i]);
        const std::uint32_t b = float_order_key(rhs.value[i]);
        if (a != b)
        {
            return a < b ? -1 : 1;
        }
    }
    return 0;
}

// float 数值比较：与 compare_vec4 同走**位模式全序**（理由同上：NaN 下 `<` / `!=` 的组合会
// 破坏严格弱序）。`metallic_factor` / `roughness_factor` 是公共 API 字段，程序化写入 NaN 可达。
int compare_float(float lhs, float rhs)
{
    const std::uint32_t a = float_order_key(lhs);
    const std::uint32_t b = float_order_key(rhs);
    if (a != b)
    {
        return a < b ? -1 : 1;
    }
    return 0;
}

// vec2 / vec3 数值比较：与 compare_vec4 同走位模式全序（理由同上：NaN 下 `<` / `!=` 的组合会
// 破坏严格弱序）。P2 的 sheen 系数与 UV 变换都走这里。
int compare_vec2(const vec2& lhs, const vec2& rhs)
{
    for (int i = 0; i < 2; ++i)
    {
        const std::uint32_t a = float_order_key(lhs.value[i]);
        const std::uint32_t b = float_order_key(rhs.value[i]);
        if (a != b)
        {
            return a < b ? -1 : 1;
        }
    }
    return 0;
}

int compare_vec3(const vec3& lhs, const vec3& rhs)
{
    for (int i = 0; i < 3; ++i)
    {
        const std::uint32_t a = float_order_key(lhs.value[i]);
        const std::uint32_t b = float_order_key(rhs.value[i]);
        if (a != b)
        {
            return a < b ? -1 : 1;
        }
    }
    return 0;
}

// `KHR_texture_transform` 一份通道变换的比较（P2；参与材质去重键 —— 漏比 ⇒ 同一材质被当作
// 可去重，但两个通道的 UV 变换不同 ⇒ 静默错渲染）。
int compare_transform(const TextureTransform& lhs, const TextureTransform& rhs)
{
    if (int r = compare_vec2(lhs.offset, rhs.offset); r != 0)
    {
        return r;
    }
    if (int r = compare_float(lhs.rotation, rhs.rotation); r != 0)
    {
        return r;
    }
    if (int r = compare_vec2(lhs.scale, rhs.scale); r != 0)
    {
        return r;
    }
    if (lhs.tex_coord != rhs.tex_coord)
    {
        return lhs.tex_coord < rhs.tex_coord ? -1 : 1;
    }
    return 0;
}
} // namespace

Material::Material(const Material& rhs, const CopyOp& copyop)
    : Inherit<Asset, Material>(rhs, copyop),
      base_color_image(copyop(rhs.base_color_image)),
      sampler(copyop(rhs.sampler)),
      base_color_factor(rhs.base_color_factor),
      emissive_image(copyop(rhs.emissive_image)),
      emissive_factor(rhs.emissive_factor),
      emissive_strength(rhs.emissive_strength), // v6 批次 2：自发光强度（`KHR_materials_emissive_strength`）
      metallic_factor(rhs.metallic_factor),
      roughness_factor(rhs.roughness_factor),
      metallic_roughness_image(copyop(rhs.metallic_roughness_image)),
      occlusion_image(copyop(rhs.occlusion_image)),           // v6 批次 3 步 1：遮蔽贴图（occlusionTexture）
      occlusion_strength(rhs.occlusion_strength),             // v6 批次 3 步 1：遮蔽强度（默认 1.0）
      normal_image(copyop(rhs.normal_image)),                 // v6 批次 3 步 2：法线贴图（normalTexture）
      normal_scale(rhs.normal_scale),                         // v6 批次 3 步 2：法线强度（默认 1.0）
      double_sided(rhs.double_sided),
      alpha_mode(rhs.alpha_mode),
      alpha_cutoff(rhs.alpha_cutoff),
      // P2（2026-10-13）：材质级扩展数据（`unlit` / 逐通道 UV 变换 / sheen）。顺序**必须**与
      // material.h 的声明顺序一致（-Wreorder）。
      unlit(rhs.unlit),
      base_color_transform(rhs.base_color_transform),
      emissive_transform(rhs.emissive_transform),
      metallic_roughness_transform(rhs.metallic_roughness_transform),
      occlusion_transform(rhs.occlusion_transform),
      normal_transform(rhs.normal_transform),
      sheen_color_factor(rhs.sheen_color_factor),
      sheen_roughness_factor(rhs.sheen_roughness_factor),
      sheen_color_image(copyop(rhs.sheen_color_image)),
      sheen_roughness_image(copyop(rhs.sheen_roughness_image)),
      sheen_color_transform(rhs.sheen_color_transform),
      sheen_roughness_transform(rhs.sheen_roughness_transform),
      // v8 主线二（2026-11-05）：clearcoat / ior / specular —— 数据承载（着色层未接）。
      clearcoat_factor(rhs.clearcoat_factor),
      clearcoat_roughness_factor(rhs.clearcoat_roughness_factor),
      clearcoat_image(copyop(rhs.clearcoat_image)),
      clearcoat_roughness_image(copyop(rhs.clearcoat_roughness_image)),
      clearcoat_normal_image(copyop(rhs.clearcoat_normal_image)),
      clearcoat_transform(rhs.clearcoat_transform),
      clearcoat_roughness_transform(rhs.clearcoat_roughness_transform),
      clearcoat_normal_transform(rhs.clearcoat_normal_transform),
      ior(rhs.ior),
      specular_factor(rhs.specular_factor),
      specular_color_factor(rhs.specular_color_factor),
      specular_image(copyop(rhs.specular_image)),
      specular_color_image(copyop(rhs.specular_color_image)),
      specular_transform(rhs.specular_transform),
      specular_color_transform(rhs.specular_color_transform),
      shader(rhs.shader),
      shader_params(rhs.shader_params)
{
}

Material::~Material()
{
}

ref_ptr<Object> Material::clone(const CopyOp& copyop) const
{
    return Material::create(*this, copyop);
}

const char* Material::class_name() const noexcept
{
    return "asg::Material";
}

void Material::read(Input& input)
{
    Object::read(input);

    base_color_image = input.read_object<Image>("base_color_image");
    sampler = input.read_object<Sampler>("sampler");
    // base_color_factor 拆四分量读写（Input read_value 标量通道，避免依赖 vec4 泛型序列化）。
    input.read_value<float>("base_color_factor.r", base_color_factor.r);
    input.read_value<float>("base_color_factor.g", base_color_factor.g);
    input.read_value<float>("base_color_factor.b", base_color_factor.b);
    input.read_value<float>("base_color_factor.a", base_color_factor.a);
    // v4 F.2：emissive（贴图 + 系数），同 base_color 的写法。
    emissive_image = input.read_object<Image>("emissive_image");
    input.read_value<float>("emissive_factor.r", emissive_factor.r);
    input.read_value<float>("emissive_factor.g", emissive_factor.g);
    input.read_value<float>("emissive_factor.b", emissive_factor.b);
    input.read_value<float>("emissive_factor.a", emissive_factor.a);
    // v6 批次 2：自发光强度（glTF 2.1 `KHR_materials_emissive_strength`；默认 1.0 = 规范默认）。
    input.read_value<float>("emissive_strength", emissive_strength);
    // v5 G2：PBR metallicRoughness（MR 贴图 + 两个 factor）。
    metallic_roughness_image = input.read_object<Image>("metallic_roughness_image");
    input.read_value<float>("metallic_factor", metallic_factor);
    input.read_value<float>("roughness_factor", roughness_factor);
    // v6 批次 3 步 1：遮蔽（glTF `occlusionTexture` 的贴图 + `strength`；默认强度 1.0 = 规范默认）。
    occlusion_image = input.read_object<Image>("occlusion_image");
    input.read_value<float>("occlusion_strength", occlusion_strength);
    // v6 批次 3 步 2：法线（glTF `normalTexture` 的贴图 + `scale`；默认强度 1.0 = 规范默认）。
    normal_image = input.read_object<Image>("normal_image");
    input.read_value<float>("normal_scale", normal_scale);
    input.read_value<bool>("double_sided", double_sided);
    // v6 批次 1：半透明（枚举走 uint32_t 通道，与 Sampler 的 address_mode 同一写法）。
    input.read_value<uint32_t>("alpha_mode", alpha_mode);
    input.read_value<float>("alpha_cutoff", alpha_cutoff);
    // P2（2026-10-13）：材质级扩展。`TextureTransform` 用**多属性批量通道**（`read(name, 各分量…)`）
    // 压成一行 —— 7 个通道 × 6 分量若逐分量展开就是 42 行纯样板，且与 glTF writer 长期双份维护。
    // ⚠️ 顺序 = material.h 的声明顺序；每行的分量顺序 = 结构体声明顺序（offset.x/y, rotation,
    //    scale.x/y, texCoord）。
    input.read_value<bool>("unlit", unlit);
    input.read("base_color_transform", base_color_transform.offset.x, base_color_transform.offset.y,
               base_color_transform.rotation, base_color_transform.scale.x, base_color_transform.scale.y,
               base_color_transform.tex_coord);
    input.read("emissive_transform", emissive_transform.offset.x, emissive_transform.offset.y,
               emissive_transform.rotation, emissive_transform.scale.x, emissive_transform.scale.y,
               emissive_transform.tex_coord);
    input.read("metallic_roughness_transform", metallic_roughness_transform.offset.x,
               metallic_roughness_transform.offset.y, metallic_roughness_transform.rotation,
               metallic_roughness_transform.scale.x, metallic_roughness_transform.scale.y,
               metallic_roughness_transform.tex_coord);
    input.read("occlusion_transform", occlusion_transform.offset.x, occlusion_transform.offset.y,
               occlusion_transform.rotation, occlusion_transform.scale.x, occlusion_transform.scale.y,
               occlusion_transform.tex_coord);
    input.read("normal_transform", normal_transform.offset.x, normal_transform.offset.y, normal_transform.rotation,
               normal_transform.scale.x, normal_transform.scale.y, normal_transform.tex_coord);
    input.read("sheen_color_factor", sheen_color_factor.x, sheen_color_factor.y, sheen_color_factor.z);
    input.read_value<float>("sheen_roughness_factor", sheen_roughness_factor);
    sheen_color_image = input.read_object<Image>("sheen_color_image");
    sheen_roughness_image = input.read_object<Image>("sheen_roughness_image");
    input.read("sheen_color_transform", sheen_color_transform.offset.x, sheen_color_transform.offset.y,
               sheen_color_transform.rotation, sheen_color_transform.scale.x, sheen_color_transform.scale.y,
               sheen_color_transform.tex_coord);
    input.read("sheen_roughness_transform", sheen_roughness_transform.offset.x, sheen_roughness_transform.offset.y,
               sheen_roughness_transform.rotation, sheen_roughness_transform.scale.x,
               sheen_roughness_transform.scale.y, sheen_roughness_transform.tex_coord);

    // v8 主线二（2026-11-05）：clearcoat / ior / specular。
    // ⚠️ **一律追加在末尾** —— `Input::read(name, ...)` 的语义是
    //    `if (!match_property_name(name)) return;`（`io/input.h:150-154`）⇒ 旧 `.asg` 文件里
    //    没有这些属性名时**不消费数据、字段保持默认值** ⇒ 向后兼容，不需要版本号。
    input.read_value<float>("clearcoat_factor", clearcoat_factor);
    input.read_value<float>("clearcoat_roughness_factor", clearcoat_roughness_factor);
    clearcoat_image = input.read_object<Image>("clearcoat_image");
    clearcoat_roughness_image = input.read_object<Image>("clearcoat_roughness_image");
    clearcoat_normal_image = input.read_object<Image>("clearcoat_normal_image");
    input.read("clearcoat_transform", clearcoat_transform.offset.x, clearcoat_transform.offset.y,
               clearcoat_transform.rotation, clearcoat_transform.scale.x, clearcoat_transform.scale.y,
               clearcoat_transform.tex_coord);
    input.read("clearcoat_roughness_transform", clearcoat_roughness_transform.offset.x,
               clearcoat_roughness_transform.offset.y, clearcoat_roughness_transform.rotation,
               clearcoat_roughness_transform.scale.x, clearcoat_roughness_transform.scale.y,
               clearcoat_roughness_transform.tex_coord);
    input.read("clearcoat_normal_transform", clearcoat_normal_transform.offset.x,
               clearcoat_normal_transform.offset.y, clearcoat_normal_transform.rotation,
               clearcoat_normal_transform.scale.x, clearcoat_normal_transform.scale.y,
               clearcoat_normal_transform.tex_coord);
    input.read_value<float>("ior", ior);
    input.read_value<float>("specular_factor", specular_factor);
    input.read("specular_color_factor", specular_color_factor.x, specular_color_factor.y,
               specular_color_factor.z);
    specular_image = input.read_object<Image>("specular_image");
    specular_color_image = input.read_object<Image>("specular_color_image");
    input.read("specular_transform", specular_transform.offset.x, specular_transform.offset.y,
               specular_transform.rotation, specular_transform.scale.x, specular_transform.scale.y,
               specular_transform.tex_coord);
    input.read("specular_color_transform", specular_color_transform.offset.x,
               specular_color_transform.offset.y, specular_color_transform.rotation,
               specular_color_transform.scale.x, specular_color_transform.scale.y,
               specular_color_transform.tex_coord);
}

void Material::write(Output& output) const
{
    Object::write(output);

    output.write_object("base_color_image", base_color_image.get());
    output.write_object("sampler", sampler.get());
    output.write_value<float>("base_color_factor.r", base_color_factor.r);
    output.write_value<float>("base_color_factor.g", base_color_factor.g);
    output.write_value<float>("base_color_factor.b", base_color_factor.b);
    output.write_value<float>("base_color_factor.a", base_color_factor.a);
    output.write_object("emissive_image", emissive_image.get());
    output.write_value<float>("emissive_factor.r", emissive_factor.r);
    output.write_value<float>("emissive_factor.g", emissive_factor.g);
    output.write_value<float>("emissive_factor.b", emissive_factor.b);
    output.write_value<float>("emissive_factor.a", emissive_factor.a);
    output.write_value<float>("emissive_strength", emissive_strength);
    output.write_object("metallic_roughness_image", metallic_roughness_image.get());
    output.write_value<float>("metallic_factor", metallic_factor);
    output.write_value<float>("roughness_factor", roughness_factor);
    output.write_object("occlusion_image", occlusion_image.get());
    output.write_value<float>("occlusion_strength", occlusion_strength);
    output.write_object("normal_image", normal_image.get());
    output.write_value<float>("normal_scale", normal_scale);
    output.write_value<bool>("double_sided", double_sided);
    output.write_value<uint32_t>("alpha_mode", alpha_mode);
    output.write_value<float>("alpha_cutoff", alpha_cutoff);
    // P2（2026-10-13）：材质级扩展，与 read 侧**严格同序同名同分量**（见上面的说明）。
    output.write_value<bool>("unlit", unlit);
    output.write("base_color_transform", base_color_transform.offset.x, base_color_transform.offset.y,
                 base_color_transform.rotation, base_color_transform.scale.x, base_color_transform.scale.y,
                 base_color_transform.tex_coord);
    output.write("emissive_transform", emissive_transform.offset.x, emissive_transform.offset.y,
                 emissive_transform.rotation, emissive_transform.scale.x, emissive_transform.scale.y,
                 emissive_transform.tex_coord);
    output.write("metallic_roughness_transform", metallic_roughness_transform.offset.x,
                 metallic_roughness_transform.offset.y, metallic_roughness_transform.rotation,
                 metallic_roughness_transform.scale.x, metallic_roughness_transform.scale.y,
                 metallic_roughness_transform.tex_coord);
    output.write("occlusion_transform", occlusion_transform.offset.x, occlusion_transform.offset.y,
                 occlusion_transform.rotation, occlusion_transform.scale.x, occlusion_transform.scale.y,
                 occlusion_transform.tex_coord);
    output.write("normal_transform", normal_transform.offset.x, normal_transform.offset.y,
                 normal_transform.rotation, normal_transform.scale.x, normal_transform.scale.y,
                 normal_transform.tex_coord);
    output.write("sheen_color_factor", sheen_color_factor.x, sheen_color_factor.y, sheen_color_factor.z);
    output.write_value<float>("sheen_roughness_factor", sheen_roughness_factor);
    output.write_object("sheen_color_image", sheen_color_image.get());
    output.write_object("sheen_roughness_image", sheen_roughness_image.get());
    output.write("sheen_color_transform", sheen_color_transform.offset.x, sheen_color_transform.offset.y,
                 sheen_color_transform.rotation, sheen_color_transform.scale.x, sheen_color_transform.scale.y,
                 sheen_color_transform.tex_coord);
    output.write("sheen_roughness_transform", sheen_roughness_transform.offset.x,
                 sheen_roughness_transform.offset.y, sheen_roughness_transform.rotation,
                 sheen_roughness_transform.scale.x, sheen_roughness_transform.scale.y,
                 sheen_roughness_transform.tex_coord);
    // v8 主线二（2026-11-05）：clearcoat / ior / specular，与 read 侧**严格同序同名同分量**。
    // 追加在末尾 ⇒ 旧读者读到未知属性会跳过（`match_property_name` 失配即 return）。
    output.write_value<float>("clearcoat_factor", clearcoat_factor);
    output.write_value<float>("clearcoat_roughness_factor", clearcoat_roughness_factor);
    output.write_object("clearcoat_image", clearcoat_image.get());
    output.write_object("clearcoat_roughness_image", clearcoat_roughness_image.get());
    output.write_object("clearcoat_normal_image", clearcoat_normal_image.get());
    output.write("clearcoat_transform", clearcoat_transform.offset.x, clearcoat_transform.offset.y,
                 clearcoat_transform.rotation, clearcoat_transform.scale.x, clearcoat_transform.scale.y,
                 clearcoat_transform.tex_coord);
    output.write("clearcoat_roughness_transform", clearcoat_roughness_transform.offset.x,
                 clearcoat_roughness_transform.offset.y, clearcoat_roughness_transform.rotation,
                 clearcoat_roughness_transform.scale.x, clearcoat_roughness_transform.scale.y,
                 clearcoat_roughness_transform.tex_coord);
    output.write("clearcoat_normal_transform", clearcoat_normal_transform.offset.x,
                 clearcoat_normal_transform.offset.y, clearcoat_normal_transform.rotation,
                 clearcoat_normal_transform.scale.x, clearcoat_normal_transform.scale.y,
                 clearcoat_normal_transform.tex_coord);
    output.write_value<float>("ior", ior);
    output.write_value<float>("specular_factor", specular_factor);
    output.write("specular_color_factor", specular_color_factor.x, specular_color_factor.y,
                 specular_color_factor.z);
    output.write_object("specular_image", specular_image.get());
    output.write_object("specular_color_image", specular_color_image.get());
    output.write("specular_transform", specular_transform.offset.x, specular_transform.offset.y,
                 specular_transform.rotation, specular_transform.scale.x, specular_transform.scale.y,
                 specular_transform.tex_coord);
    output.write("specular_color_transform", specular_color_transform.offset.x,
                 specular_color_transform.offset.y, specular_color_transform.rotation,
                 specular_color_transform.scale.x, specular_color_transform.scale.y,
                 specular_color_transform.tex_coord);
}

int Material::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }

    // Object::compare 已保证同类型 → 成员逐一比较。
    const auto& other = static_cast<const Material&>(rhs);
    if (int r = compare_material_object(base_color_image, other.base_color_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(sampler, other.sampler); r != 0)
    {
        return r;
    }
    if (int r = compare_vec4(base_color_factor, other.base_color_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(emissive_image, other.emissive_image); r != 0)
    {
        return r;
    }
    if (int r = compare_vec4(emissive_factor, other.emissive_factor); r != 0)
    {
        return r;
    }
    // v6 批次 2：自发光强度参与比较（同为材质去重键的一部分 —— 漏比 ⇒ 强度不同却共用材质）。
    if (int r = compare_float(emissive_strength, other.emissive_strength); r != 0)
    {
        return r;
    }
    // v5 G2：PBR metallicRoughness 参与比较（同 shader_params 的理由：漏比 → 材质去重键相同而
    // 参数不同 → 静默错渲染）。
    if (int r = compare_material_object(metallic_roughness_image, other.metallic_roughness_image); r != 0)
    {
        return r;
    }
    if (int r = compare_float(metallic_factor, other.metallic_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_float(roughness_factor, other.roughness_factor); r != 0)
    {
        return r;
    }
    // v6 批次 3 步 1：遮蔽参与比较（同 shader_params 的理由：漏比 → 材质去重键相同而遮蔽
    // 不同 → 静默错渲染）。
    if (int r = compare_material_object(occlusion_image, other.occlusion_image); r != 0)
    {
        return r;
    }
    if (int r = compare_float(occlusion_strength, other.occlusion_strength); r != 0)
    {
        return r;
    }
    // v6 批次 3 步 2：法线参与比较（同 shader_params 的理由：漏比 → 材质去重键相同而法线贴图 /
    // 强度不同 → 静默错渲染）。
    if (int r = compare_material_object(normal_image, other.normal_image); r != 0)
    {
        return r;
    }
    if (int r = compare_float(normal_scale, other.normal_scale); r != 0)
    {
        return r;
    }
    if (double_sided != other.double_sided)
    {
        return double_sided ? 1 : -1;
    }
    // v6 批次 1：半透明参与比较（同 shader_params 的理由：漏比 → 材质去重键相同而
    // 可见性/裁剪阈值不同 → 静默错渲染）。
    if (alpha_mode != other.alpha_mode)
    {
        return alpha_mode < other.alpha_mode ? -1 : 1;
    }
    if (int r = compare_float(alpha_cutoff, other.alpha_cutoff); r != 0)
    {
        return r;
    }
    // P2（2026-10-13）：材质级扩展参与比较（同 shader_params 的理由：漏比 → 材质去重键相同而
    // unlit / UV 变换 / sheen 参数不同 → 静默错渲染）。顺序与 material.h 声明顺序一致。
    if (unlit != other.unlit)
    {
        return unlit ? 1 : -1;
    }
    if (int r = compare_transform(base_color_transform, other.base_color_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(emissive_transform, other.emissive_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(metallic_roughness_transform, other.metallic_roughness_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(occlusion_transform, other.occlusion_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(normal_transform, other.normal_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_vec3(sheen_color_factor, other.sheen_color_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_float(sheen_roughness_factor, other.sheen_roughness_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(sheen_color_image, other.sheen_color_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(sheen_roughness_image, other.sheen_roughness_image); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(sheen_color_transform, other.sheen_color_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(sheen_roughness_transform, other.sheen_roughness_transform); r != 0)
    {
        return r;
    }
    // v8 主线二（2026-11-05）：clearcoat / ior / specular 参与比较（同上面理由：漏比 →
    // 材质去重键相同而参数不同 → 静默错渲染）。顺序与 material.h 的声明顺序一致。
    if (int r = compare_float(clearcoat_factor, other.clearcoat_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_float(clearcoat_roughness_factor, other.clearcoat_roughness_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(clearcoat_image, other.clearcoat_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(clearcoat_roughness_image, other.clearcoat_roughness_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(clearcoat_normal_image, other.clearcoat_normal_image); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(clearcoat_transform, other.clearcoat_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(clearcoat_roughness_transform, other.clearcoat_roughness_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(clearcoat_normal_transform, other.clearcoat_normal_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_float(ior, other.ior); r != 0)
    {
        return r;
    }
    if (int r = compare_float(specular_factor, other.specular_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_vec3(specular_color_factor, other.specular_color_factor); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(specular_image, other.specular_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(specular_color_image, other.specular_color_image); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(specular_transform, other.specular_transform); r != 0)
    {
        return r;
    }
    if (int r = compare_transform(specular_color_transform, other.specular_color_transform); r != 0)
    {
        return r;
    }
    // v4 F.4b-2：自定义着色程序名参与比较（影响材质去重键，勿漏）。
    if (shader != other.shader)
    {
        return shader < other.shader ? -1 : 1;
    }
    // v4 F.4 收尾（验证实例）：自定义参数参与比较——它折入顶点/槽，漏比会导致材质去重键
    // 相同而参数不同 → 静默错渲染。
    if (int r = compare_vec4(shader_params, other.shader_params); r != 0)
    {
        return r;
    }
    return 0;
}

} // namespace asg
