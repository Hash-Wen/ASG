#include "gltf_builder_internal.h"

// 节点 / 网格 / 实例化折叠 / 光源 / 相机
// （v7 结构治理 阶段 2：写侧按职责分文件，`gltf.cpp` 只留 `write_gltf` 入口。）

namespace asg
{
namespace io_detail
{

int Builder::build_node(const Node& node)
{
    const auto* geometry = dynamic_cast<const Geometry*>(&node);
    const auto* group = dynamic_cast<const Group*>(&node);
    const auto* transform = dynamic_cast<const MatrixTransform*>(&node);
    const auto* light = dynamic_cast<const Light*>(&node);
    const auto* camera = dynamic_cast<const Camera*>(&node);
    const auto* instancing = dynamic_cast<const InstancingNode*>(&node);
    const auto* mesh_node = dynamic_cast<const Mesh*>(&node);

    // 不支持的节点类型（自研）：warn + 整棵子树跳过（不静默产出空节点）。
    if (group == nullptr && geometry == nullptr && mesh_node == nullptr && light == nullptr && camera == nullptr)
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

    // v7 往返 R1：本节点声明了 `skin` ⇒ 先**登记**，等全部节点写出后再产 `skins[]`。
    // 为什么不能当场写：`skin.joints[]` 存的是**节点索引**，而关节节点可能还没写出（先序 + 自由编排）。
    if (const auto* as_group = node.cast<const Group>(); as_group != nullptr && as_group->has_skeleton())
    {
        pending_skins_.emplace_back(index, as_group->skeleton());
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

    // 局部变换（v7 往返 R3）：**优先写 TRS**，只有分解不可信时才退回 `matrix`。
    //
    // 为什么必须这样（glTF 规范的硬规则）：
    //   ① 节点**要么** `matrix` **要么** TRS，不能同时写；
    //   ② **只要节点被动画通道引用，就必须写 TRS —— `matrix` 必须不存在**（`target.path` 里没有 `matrix`）。
    // 我们的运行时是**矩阵真源**（`MatrixTransform` 只有 `mat4`）⇒ 导出时天然要 `decompose`。
    // 但分解会丢信息（shear / 负缩放 / 非常规缩放+旋转组合）⇒ **写完再 compose 回来比对**，
    // 超容差就保留 `matrix`（宁可这个节点不可动画，也不能把几何写歪）。
    if (transform != nullptr && !is_identity(transform->matrix))
    {
        const mat4& m = transform->matrix;
        vec3 translation{};
        quat rotation{};
        vec3 scaling{};
        bool as_trs = decompose(m, translation, rotation, scaling);
        if (as_trs)
        {
            const mat4 recomposed = translate(translation) * rotate(rotation) * scale(scaling);
            const auto* a = reinterpret_cast<const float*>(&m);
            const auto* b = reinterpret_cast<const float*>(&recomposed);
            for (int i = 0; i < 16; ++i)
            {
                const float tolerance = 1e-5f * std::max(1.0f, std::fabs(a[i]));
                if (std::fabs(a[i] - b[i]) > tolerance)
                {
                    as_trs = false; // 分解有损（shear 等）⇒ 退回矩阵
                    break;
                }
            }
        }

        if (as_trs)
        {
            // 只写**非默认项**（TRS 默认值：t=(0,0,0)、r=(0,0,0,1)、s=(1,1,1)）。
            if (translation.x != 0.0f || translation.y != 0.0f || translation.z != 0.0f)
            {
                rapidjson::Value value(rapidjson::kArrayType);
                value.PushBack(rapidjson::Value(static_cast<double>(translation.x)), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(translation.y)), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(translation.z)), alloc());
                node_at(index).AddMember("translation", value, alloc());
            }
            if (rotation[3] != 1.0f || rotation[0] != 0.0f || rotation[1] != 0.0f || rotation[2] != 0.0f)
            {
                rapidjson::Value value(rapidjson::kArrayType);
                value.PushBack(rapidjson::Value(static_cast<double>(rotation[0])), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(rotation[1])), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(rotation[2])), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(rotation[3])), alloc());
                node_at(index).AddMember("rotation", value, alloc());
            }
            if (scaling.x != 1.0f || scaling.y != 1.0f || scaling.z != 1.0f)
            {
                rapidjson::Value value(rapidjson::kArrayType);
                value.PushBack(rapidjson::Value(static_cast<double>(scaling.x)), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(scaling.y)), alloc());
                value.PushBack(rapidjson::Value(static_cast<double>(scaling.z)), alloc());
                node_at(index).AddMember("scale", value, alloc());
            }
        }
        else
        {
            rapidjson::Value matrix(rapidjson::kArrayType);
            const auto* v = reinterpret_cast<const float*>(&m);
            for (int i = 0; i < 16; ++i)
            {
                matrix.PushBack(rapidjson::Value(static_cast<double>(v[i])), alloc());
            }
            node_at(index).AddMember("matrix", matrix, alloc());
        }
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
            // ⚠️ 变换块可能已经写过 `translation`（R3 起优先写 TRS）⇒ 必须守卫：
            // rapidjson 在 debug 下对**重复成员名**直接 `RAPIDJSON_ASSERT(false)`（实测踩到）。
            if (!node_at(index).HasMember("translation"))
            {
                node_at(index).AddMember("translation", translation, alloc());
            }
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
            // 同上：变换块可能已写 `rotation`（R3 优先 TRS）⇒ 守卫防重复成员。
            if (!node_at(index).HasMember("rotation"))
            {
                node_at(index).AddMember("rotation", value, alloc());
            }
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

    // Mesh（v8 拆分）：写一个 mesh（多 primitive）。
    if (mesh_node != nullptr)
    {
        const int mesh = build_mesh(*mesh_node);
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
        // Geometry 的 shape 参数 ⇒ 用其参数落**精确** shape（sphere 落 sphere，而非一律 AABB→box）。
        const Shape* node_shape = (geometry != nullptr) ? geometry->shape.get() : nullptr;
        if (node_shape != nullptr)
        {
            const int shape_index = build_shape(*node_shape);
            rapidjson::Value volume(rapidjson::kObjectType);
            volume.AddMember("shape", rapidjson::Value(shape_index), alloc());
            // 仅 BoxShape 有可选 `center` 偏移（非居中 box ⇒ translation）；其余 shape 居中。
            if (node_shape->shape_type() == ShapeType::Box)
            {
                const auto& box_shape = static_cast<const BoxShape&>(*node_shape);
                if (box_shape.center.x != 0.0f || box_shape.center.y != 0.0f || box_shape.center.z != 0.0f)
                {
                    rapidjson::Value translation(rapidjson::kArrayType);
                    translation.PushBack(rapidjson::Value(static_cast<double>(box_shape.center.x)), alloc());
                    translation.PushBack(rapidjson::Value(static_cast<double>(box_shape.center.y)), alloc());
                    translation.PushBack(rapidjson::Value(static_cast<double>(box_shape.center.z)), alloc());
                    volume.AddMember("translation", translation, alloc());
                }
            }
            node_at(index).AddMember("boundingVolume", volume, alloc());
        }
        else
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
    }

    add_extras(node_at(index), node);
    return static_cast<int>(index);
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

bool Builder::build_primitive(const Geometry& geometry, rapidjson::Value& primitive)
{
    const Data* position = geometry.vertex_array.get();
    if (position == nullptr || position->value_size() != 12)
    {
        warn("write_gltf: Geometry 缺有效顶点位置数组（需 vec3 / 12 字节），该 primitive 已跳过");
        return false;
    }

    const int position_accessor = build_accessor(*position, false);
    if (position_accessor < 0)
    {
        return false;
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

    // v7 往返 R1：蒙皮属性。
    //   `JOINTS_0`：规范**只允许** `UNSIGNED_BYTE`/`UNSIGNED_SHORT` ⇒ 走专用 accessor（通用版本会写 FLOAT，非法）；
    //   `WEIGHTS_0`：`FLOAT` VEC4 是合法且**逐值精确**的（写 normalized ubyte 会丢精度，往返不等）。
    if (const Data* joints = geometry.joints_array.get();
        joints != nullptr && joints->value_size() == 16 && joints->data_available())
    {
        const auto* values = static_cast<const float*>(joints->data_pointer());
        const int index = build_ubyte4_accessor(values, static_cast<std::size_t>(joints->value_count()));
        if (index >= 0)
        {
            attributes.AddMember("JOINTS_0", rapidjson::Value(index), alloc());
        }
    }
    if (const Data* weights = geometry.weights_array.get();
        weights != nullptr && weights->value_size() == 16 && weights->data_available())
    {
        const int index = build_accessor(*weights, false);
        if (index >= 0)
        {
            attributes.AddMember("WEIGHTS_0", rapidjson::Value(index), alloc());
        }
    }

    primitive.SetObject();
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

    // v7 往返 R2：morph —— `primitive.targets[i].POSITION` 是**增量** accessor（与基础顶点同长）。
    const MorphData* morph = geometry.morph.get();
    if (morph != nullptr && !morph->position_deltas.empty())
    {
        rapidjson::Value targets(rapidjson::kArrayType);
        for (const auto& delta : morph->position_deltas)
        {
            if (delta == nullptr || delta->value_size() != 12 || !delta->data_available())
            {
                continue;
            }
            const int accessor = build_accessor(*delta, false);
            if (accessor < 0)
            {
                continue;
            }
            rapidjson::Value target(rapidjson::kObjectType);
            target.AddMember("POSITION", rapidjson::Value(accessor), alloc());
            targets.PushBack(target, alloc());
        }
        if (!targets.Empty())
        {
            primitive.AddMember("targets", targets, alloc());
        }
    }
    return true;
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
                      geometry.material.get(),
                      geometry.morph.get()};
    for (std::size_t i = 0; i < meshes_.size(); ++i)
    {
        if (meshes_[i] == key)
        {
            return static_cast<int>(i); // 共享几何 ⇒ 复用同一 mesh
        }
    }

    rapidjson::Value primitive;
    if (!build_primitive(geometry, primitive))
    {
        return -1;
    }

    rapidjson::Value primitives(rapidjson::kArrayType);
    primitives.PushBack(primitive, alloc());
    rapidjson::Value mesh(rapidjson::kObjectType);
    mesh.AddMember("primitives", primitives, alloc());

    // `mesh.weights`：缺省权重（长度必须 == target 数，否则读侧会按全 0 兜底并告警）。
    const MorphData* morph = geometry.morph.get();
    if (morph != nullptr && !morph->position_deltas.empty()
        && morph->default_weights.size() == morph->position_deltas.size())
    {
        rapidjson::Value weights(rapidjson::kArrayType);
        for (const float weight : morph->default_weights)
        {
            weights.PushBack(rapidjson::Value(static_cast<double>(weight)), alloc());
        }
        mesh.AddMember("weights", weights, alloc());
    }
    add_extras(mesh, geometry);

    array("meshes").PushBack(mesh, alloc());
    meshes_.push_back(key);
    return static_cast<int>(doc_["meshes"].Size()) - 1;
}

int Builder::build_mesh(const Mesh& mesh)
{
    // v8 拆分：一个 mesh 含多个 primitive（每个 primitive 一个 Geometry）。**不去重**——
    // Mesh 是"物体节点"，语义上不可与其它 Mesh 合并；多 primitive 列表去重收益低、易错。
    rapidjson::Value primitives(rapidjson::kArrayType);
    for (const auto& primitive : mesh.primitives())
    {
        if (primitive == nullptr)
        {
            continue;
        }
        rapidjson::Value entry;
        if (build_primitive(*primitive, entry))
        {
            primitives.PushBack(entry, alloc());
        }
    }
    if (primitives.Empty())
    {
        warn("write_gltf: Mesh 的所有 primitive 都无法导出 ⇒ 该 mesh 已跳过");
        return -1;
    }

    rapidjson::Value mesh_obj(rapidjson::kObjectType);
    mesh_obj.AddMember("primitives", primitives, alloc());
    add_extras(mesh_obj, mesh);

    array("meshes").PushBack(mesh_obj, alloc());
    return static_cast<int>(doc_["meshes"].Size()) - 1;
}

int Builder::build_box_shape(const float size[3])
{
    const ShapeKey key{ShapeType::Box, {size[0], size[1], size[2]}};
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

int Builder::build_shape(const Shape& shape)
{
    // box 分支委托 build_box_shape（AABB→box 路径与 Shape 路径共用同一写逻辑）。
    if (shape.shape_type() == ShapeType::Box)
    {
        const auto& box_shape = static_cast<const BoxShape&>(shape);
        const float size[3] = {box_shape.size.x, box_shape.size.y, box_shape.size.z};
        return build_box_shape(size);
    }

    // 构造去重键（非 box）。
    ShapeKey key{};
    switch (shape.shape_type())
    {
    case ShapeType::Sphere:
    {
        const auto& s = static_cast<const SphereShape&>(shape);
        key = ShapeKey{ShapeType::Sphere, {s.radius, 0.0f, 0.0f}};
        break;
    }
    case ShapeType::Capsule:
    {
        const auto& s = static_cast<const CapsuleShape&>(shape);
        key = ShapeKey{ShapeType::Capsule, {s.height, s.radius_bottom, s.radius_top}};
        break;
    }
    case ShapeType::Cylinder:
    {
        const auto& s = static_cast<const CylinderShape&>(shape);
        key = ShapeKey{ShapeType::Cylinder, {s.height, s.radius_bottom, s.radius_top}};
        break;
    }
    case ShapeType::Plane:
    {
        const auto& s = static_cast<const PlaneShape&>(shape);
        key = ShapeKey{ShapeType::Plane, {s.size_x, s.size_z, 0.0f}};
        break;
    }
    case ShapeType::Box:
        break; // 已在上方返回
    }

    for (std::size_t i = 0; i < shapes_.size(); ++i)
    {
        if (shapes_[i] == key)
        {
            return static_cast<int>(i);
        }
    }

    // 写资源（字段名对齐 glTF 2.1 shape schema）。
    rapidjson::Value entry(rapidjson::kObjectType);
    switch (key.type)
    {
    case ShapeType::Sphere:
    {
        rapidjson::Value sphere(rapidjson::kObjectType);
        sphere.AddMember("radius", rapidjson::Value(static_cast<double>(key.p[0])), alloc());
        entry.AddMember("type", rapidjson::Value("sphere", alloc()), alloc());
        entry.AddMember("sphere", sphere, alloc());
        break;
    }
    case ShapeType::Capsule:
    {
        rapidjson::Value capsule(rapidjson::kObjectType);
        capsule.AddMember("height", rapidjson::Value(static_cast<double>(key.p[0])), alloc());
        capsule.AddMember("radiusBottom", rapidjson::Value(static_cast<double>(key.p[1])), alloc());
        capsule.AddMember("radiusTop", rapidjson::Value(static_cast<double>(key.p[2])), alloc());
        entry.AddMember("type", rapidjson::Value("capsule", alloc()), alloc());
        entry.AddMember("capsule", capsule, alloc());
        break;
    }
    case ShapeType::Cylinder:
    {
        rapidjson::Value cylinder(rapidjson::kObjectType);
        cylinder.AddMember("height", rapidjson::Value(static_cast<double>(key.p[0])), alloc());
        cylinder.AddMember("radiusBottom", rapidjson::Value(static_cast<double>(key.p[1])), alloc());
        cylinder.AddMember("radiusTop", rapidjson::Value(static_cast<double>(key.p[2])), alloc());
        entry.AddMember("type", rapidjson::Value("cylinder", alloc()), alloc());
        entry.AddMember("cylinder", cylinder, alloc());
        break;
    }
    case ShapeType::Plane:
    {
        rapidjson::Value plane(rapidjson::kObjectType);
        plane.AddMember("sizeX", rapidjson::Value(static_cast<double>(key.p[0])), alloc());
        plane.AddMember("sizeZ", rapidjson::Value(static_cast<double>(key.p[1])), alloc());
        entry.AddMember("type", rapidjson::Value("plane", alloc()), alloc());
        entry.AddMember("plane", plane, alloc());
        break;
    }
    case ShapeType::Box:
        break; // 不可达
    }

    array("shapes").PushBack(entry, alloc());
    shapes_.push_back(key);
    return static_cast<int>(doc_["shapes"].Size()) - 1;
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

} // namespace io_detail
} // namespace asg