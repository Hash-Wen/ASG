// ---------------------------------------------------------------------------
// 材质纯数据单测（state 域）
//
// v6 批次 1「半透明 · MASK 档」的**数据面**判据：`alpha_mode` / `alpha_cutoff` 两个字段
// 必须被**克隆**、**比较**（去重键）、**默认值**三处覆盖 —— 漏任一处都会变成"静默错渲染"：
//   - 漏克隆 ⇒ 克隆体丢裁剪阈值（树被复制一次后叶片不裁）；
//   - 漏比较 ⇒ 两个仅阈值不同的材质被去重成同一个 ⇒ 其中一个画面错且**无痕**；
//   - 默认值偏规范 ⇒ 外来 glTF 少键时行为与规范不符。
// 渲染面（`effective_alpha_cutoff` → 顶点折入 / per-draw 槽 → PS 的 clip/discard）由
// `asg_verification` 的 `gpu_alpha_mask*` 对拍覆盖（backend 域依本仓约定不设单测）。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/state/material.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("state/material.h 半透明字段默认值 = glTF 规范默认（OPAQUE / 0.5）", "[state]")
{
    const auto material = asg::Material::create();
    // 默认值**必须**等于 glTF 规范默认：glTF 侧"缺键即取默认"（见 gltf_read.cpp），
    // 两侧默认值一旦不一致，往返就不是恒等。
    REQUIRE(material->alpha_mode == asg::AlphaMode::Opaque);
    REQUIRE(material->alpha_cutoff == 0.5f);
}

TEST_CASE("state/material.h 克隆（拷贝构造 + CopyOp）保留半透明字段", "[state]")
{
    auto material = asg::Material::create();
    material->alpha_mode = asg::AlphaMode::Mask;
    material->alpha_cutoff = 0.25f;

    // 拷贝构造（clone 的底层路径；析构受保护 ⇒ 走 `create` 而非栈对象）
    const auto copy_ctor = asg::Material::create(*material);
    REQUIRE(copy_ctor != nullptr);
    REQUIRE(copy_ctor->alpha_mode == asg::AlphaMode::Mask);
    REQUIRE(copy_ctor->alpha_cutoff == 0.25f);

    // ⚠️ **两个坑，都实测踩过**：
    //   ① 无参 `clone()` 是 `Object` 的**非虚**便捷重载，派生类只声明 `clone(const CopyOp&)`
    //      会**隐藏**它 ⇒ 走不到 `Material::clone`（返回基类对象，`cast<Material>()` 为 nullptr）
    //      ⇒ 必须显式传 `CopyOp{}`；
    //   ② 不能写 `material->clone(...)->cast<Material>()`：`->` 拿到的是 `Object*`，调的是
    //      **`Object::cast<T>()`**（`object.h:108-111`，返回**裸指针、不增引用计数**）⇒ 语句末
    //      临时 `ref_ptr<Object>` 析构 → 对象被释放 → 后续断言读到**已释放内存**（值随堆状态变，
    //      时红时绿）。正确写法：先用**具名** `ref_ptr` 持有，再走 `ref_ptr::cast`（会 `ref()`）。
    const auto cloned_object = material->clone(asg::CopyOp{});
    const auto cloned = cloned_object.cast<asg::Material>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->alpha_cutoff == 0.25f);
}

// v6 批次 2 步骤 1：自发光强度（glTF 2.1 `KHR_materials_emissive_strength`）的**数据面**三条：
//   ① 默认 = **规范默认 1.0**（与 glTF 读侧"缺键即 1.0"一致 ⇒ 往返恒等）；
//   ② 深拷贝（拷贝构造 + clone）都要带上新字段；
//   ③ `compare` 覆盖（漏比 ⇒ 强度不同却共用材质 ⇒ 静默错渲染）。
TEST_CASE("state/material.h 自发光强度：默认 1.0 + 克隆保留 + compare 覆盖", "[state]")
{
    const auto material = asg::Material::create();
    REQUIRE(material->emissive_strength == 1.0f);

    auto typed = asg::Material::create();
    typed->emissive_factor = asg::vec4{0.2f, 0.4f, 0.6f, 1.0f};
    typed->emissive_strength = 2.5f;

    const auto copy_ctor = asg::Material::create(*typed);
    REQUIRE(copy_ctor->emissive_strength == 2.5f);

    const auto cloned_object = typed->clone(asg::CopyOp{});
    const auto cloned = cloned_object.cast<asg::Material>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->emissive_strength == 2.5f);
    // 强度**不折进**系数：两个字段必须分开存（glTF 落盘要分开写，见 material.h 字段注释）
    REQUIRE(cloned->emissive_factor.g == 0.4f);

    REQUIRE(material->compare(*typed) != 0);
    REQUIRE(typed->compare(*material) != 0);
}

TEST_CASE("state/material.h compare 覆盖半透明字段（材质去重键）", "[state]")
{
    const auto base = asg::Material::create();
    const auto same = asg::Material::create();
    REQUIRE(base->compare(*same) == 0); // 同为默认 ⇒ 相等（前置条件：uuid 未生成时参与不影响）

    // 仅模式不同
    auto mode_diff = asg::Material::create();
    mode_diff->alpha_mode = asg::AlphaMode::Mask;
    REQUIRE(base->compare(*mode_diff) != 0);
    REQUIRE(mode_diff->compare(*base) != 0); // 反号亦非零（可双向去重）

    // 仅阈值不同（MASK 下才有渲染意义，但**数据面**一律参与比较）
    auto cutoff_diff = asg::Material::create();
    cutoff_diff->alpha_cutoff = 0.75f;
    REQUIRE(base->compare(*cutoff_diff) != 0);

    // 模式与阈值都不同（更不该相等）
    auto both_diff = asg::Material::create();
    both_diff->alpha_mode = asg::AlphaMode::Blend;
    both_diff->alpha_cutoff = 0.1f;
    REQUIRE(mode_diff->compare(*both_diff) != 0);
}

// v6 批次 3 步 1：遮蔽（glTF `occlusionTexture`）的**数据面**三条（同 emissive_strength 的范式）：
//   ① 默认 = 无贴图 + **规范默认强度 1.0**（与 glTF 读侧"缺键即 1.0"一致 ⇒ 往返恒等）；
//   ② 深拷贝（拷贝构造 + clone）都要带上新字段；
//   ③ `compare` 覆盖（漏比 ⇒ 遮蔽不同却共用材质 ⇒ 静默错渲染）。
TEST_CASE("state/material.h 遮蔽：默认（无贴图 + 强度 1.0）+ 克隆保留 + compare 覆盖", "[state]")
{
    const auto material = asg::Material::create();
    REQUIRE(material->occlusion_image == nullptr);
    REQUIRE(material->occlusion_strength == 1.0f);

    auto typed = asg::Material::create();
    typed->occlusion_image = asg::Image::create();
    typed->occlusion_strength = 0.6f;

    const auto copy_ctor = asg::Material::create(*typed);
    REQUIRE(copy_ctor->occlusion_image != nullptr);
    REQUIRE(copy_ctor->occlusion_strength == 0.6f);

    const auto cloned_object = typed->clone(asg::CopyOp{});
    const auto cloned = cloned_object.cast<asg::Material>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->occlusion_image != nullptr);
    REQUIRE(cloned->occlusion_strength == 0.6f);

    // 仅贴图不同 / 仅强度不同 ⇒ 都不得相等（材质去重键必须区分）
    auto image_diff = asg::Material::create();
    image_diff->occlusion_image = asg::Image::create();
    REQUIRE(material->compare(*image_diff) != 0);

    auto strength_diff = asg::Material::create();
    strength_diff->occlusion_strength = 0.25f;
    REQUIRE(material->compare(*strength_diff) != 0);
    REQUIRE(strength_diff->compare(*material) != 0);
}

// v6 批次 3 步 2：法线（glTF `normalTexture`）的**数据面**三条（同遮蔽的范式）：
//   ① 默认 = 无贴图 + **规范默认强度 1.0**；
//   ② 深拷贝（拷贝构造 + clone）都要带上新字段；
//   ③ `compare` 覆盖（漏比 ⇒ 法线不同却共用材质 ⇒ 静默错渲染）；
//   ④ **负强度合法**（规范对 `normalTexture.scale` **未设下限**，与 `occlusionTexture.strength`
//      的 `minimum: 0` 不同）—— 故这一条只测"数据面照样承载、照样参与去重键"，不测校验。
TEST_CASE("state/material.h 法线：默认（无贴图 + 强度 1.0）+ 克隆保留 + compare 覆盖 + 负强度合法", "[state]")
{
    const auto material = asg::Material::create();
    REQUIRE(material->normal_image == nullptr);
    REQUIRE(material->normal_scale == 1.0f);

    auto typed = asg::Material::create();
    typed->normal_image = asg::Image::create();
    typed->normal_scale = 0.6f;

    const auto copy_ctor = asg::Material::create(*typed);
    REQUIRE(copy_ctor->normal_image != nullptr);
    REQUIRE(copy_ctor->normal_scale == 0.6f);

    const auto cloned_object = typed->clone(asg::CopyOp{});
    const auto cloned = cloned_object.cast<asg::Material>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->normal_image != nullptr);
    REQUIRE(cloned->normal_scale == 0.6f);

    // 仅贴图不同 / 仅强度不同 ⇒ 都不得相等（材质去重键必须区分）
    auto image_diff = asg::Material::create();
    image_diff->normal_image = asg::Image::create();
    REQUIRE(material->compare(*image_diff) != 0);

    auto scale_diff = asg::Material::create();
    scale_diff->normal_scale = 0.25f;
    REQUIRE(material->compare(*scale_diff) != 0);
    REQUIRE(scale_diff->compare(*material) != 0);

    // 负强度（翻转扰动方向）：**合法** ⇒ 读入后原样保留，且与 +0.6 不等（去重键区分正负）。
    auto negative = asg::Material::create();
    negative->normal_image = asg::Image::create();
    negative->normal_scale = -0.6f;
    REQUIRE(negative->normal_scale == -0.6f);
    REQUIRE(negative->compare(*typed) != 0);
}
