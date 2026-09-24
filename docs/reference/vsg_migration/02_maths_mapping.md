# maths/ —— 数学库

VSG `maths` 模块 → asg `maths` 域的迁移档案。记录命名整改、bug 修复、设计差异（除 transform 外纯 header）。

## 文件清单

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| box.h | | 轴对齐包围盒 | ✅已实现 |
| clamp.h | | 数值钳制 | ✅已实现 |
| color.h | | 颜色类型 | ✅已实现 |
| common.h | maths/common.cpp | 通用数学定义 | ✅已实现 |
| mat2.h | | 2×2 矩阵 | ✅已实现 |
| mat3.h | | 3×3 矩阵 | ✅已实现 |
| mat4.h | | 4×4 矩阵（列主序）| ✅已实现 |
| numbers.h | | 常量/数值 | ✅已实现 |
| plane.h | | 平面 | ✅已实现 |
| quat.h | | 四元数 | ✅已实现 |
| sample.h | | 采样工具 | ➖暂缓 |
| sphere.h | | 球体包围体 | ✅已实现 |
| transform.h | maths/transform.cpp | 变换构造（translate/rotate/scale）| ✅已实现（暂缓 ComputeTransform/computeTransform）|
| vec2.h | | 二维向量 | ✅已实现 |
| vec3.h | | 三维向量 | ✅已实现 |
| vec4.h | | 四维向量 | ✅已实现 |

## 对照说明

- 命名转换：模板类 `t_vec2/t_vec3/t_vec4/t_quat/t_mat2/t_mat3/t_mat4/t_plane/t_sphere/t_box` → `Vec2/Vec3/Vec4/Quat/Mat2/Mat3/Mat4/Plane/Sphere`（PascalCase）；类型别名保持小写（`vec2/mat4/quat/sphere` 等）；`numbers` 结构体 → `Numbers<T>`；函数/变量 snake_case，成员加 `_` 后缀。
- 保留 VSG 匿名 union/struct（`x/y`、`r/g`、`s/t`、`xyz/rgb` 子向量），GCC/Clang 加 pragma 抑制 `-Wgnu-anonymous-struct` 警告。
- 矩阵列主序，与 Diligent/Vulkan/OpenGL 一致；`fabs/cos/sin/acos/sqrt` 等改为 `std::` 版本。
- **移除 Vulkan glue**：`clamp.h` 的 `VkSamplerAddressMode` 重载、`vec4.h` 的 `VkClearColorValue` 4 项、`color.h` 的 `VkBorderColor` 重载——Diligent 枚举转换留待 render 层，maths 层不依赖图形 API。
- **修复 VSG 原版 bug**：`opaque_white()` 返回 `{0,0,1,1}`（蓝）→ `{1,1,1,1}`（白）；`mat4*plane` 返回类型 `t_plane<R>`/`t_plane<T>` 不一致统一为 `Plane<R>`；`plane.h` 重复的无用模板重载 `template<typename R> explicit t_plane(const t_vec4<T>&)` 删除。
- **C++20 改进**：`[[nodiscard]]` + `noexcept` 激进标注；`std::span`/`std::optional` 按需。
- `transform.h` 中 extern 函数（`transform`/`inverse_*`/`determinant`/`decompose`/`computeFrustumBound`）拆到 `maths/transform.cpp` 单独编译并加 `ASG_API` 导出；模板部分（`rotate`/`translate`/`scale`/`perspective`/`lookAt`/`computeBillboardMatrix` 等）保持 header-only。
- `common.h` 的 `native_long_double_bits()` 拆到 `maths/common.cpp`（用 `<cfloat>` 的 `LDBL_MANT_DIG`/`DBL_MANT_DIG`）；精简原版冗余 include（mat3/mat4/quat/vec3/ConstVisitor/visit）；`PI`/`PIf` 保留大写（延续 `Numbers<T>::PI()` 惯例）；`smoothstep`/`mix` 加 `constexpr` + `noexcept`。
- **暂缓项**：`ComputeTransform` 结构体与 `computeTransform` 模板（依赖 nodes/app 层，待场景图定稿后补）；`sample.h`（采样工具，依赖后续使用场景）。
