# ---------------------------------------------------------------------------
# asg 核心库（单库）
#
# 功能域划分：core（基础设施）/ maths（数学）/ nodes（场景图）/ state（渲染状态
# 纯数据）/ io（读写/序列化/文件系统）/ ui（事件数据）/ app（应用控制）/
# backend（渲染后端，Diligent）。
# 命名空间统一为 asg::。
#
# 依赖关系：
#   - core / maths / nodes / state / io / ui 六个功能域零外部依赖
#   - app 通过 backend 接口间接使用 Diligent，不直接 include DG 头
#   - backend 依赖 Diligent（PRIVATE，不泄漏给使用方）
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# Diligent Engine 产物（backend 需要）
#
# Diligent 已迁出独立构建（源码与 install 由构建方自行准备，路径经 DILIGENT_INSTALL_DIR 传入）：
# 基线 = master 分支（submodule 结构，独立构建于源码同层 BUILD/），
# 此处只引用顶层 INSTALL/ 产物（头文件 + 静态库），不再下载/编译源码。
#
# install 布局按组件分目录：
#   <DIR>/include/DiligentCore/           头文件（其下即 Graphics/Common/Platforms/Primitives）
#   <DIR>/lib/DiligentCore/<配置>/        引擎核心 + 各后端 + 第三方静态库
#   （DiligentFX / DiligentTools **均不再需要**：IBL 烘焙已自研，见 backend/ibl_cache）
#
# 注意：各图形后端不合并进 DiligentCore.lib，而是独立产出
#   GraphicsEngine{D3D12,OpenGL,Vk}_64<d|r>.lib，需逐个显式链接（D3D11 已移除）。
# 若迁移 Diligent 路径，修改下面的缓存变量即可，无需改代码。
#
# ⚠️ 2026-11-09：曾改为 FetchContent 源码化，因 DG 内置 abseil 与 vcpkg 的 add_library
# wrapper 冲突（`absl_strings links to itself`）而**回退**，详见根 CMakeLists.txt 同处注释。
# ---------------------------------------------------------------------------
# ⚠️ **已停用相对默认值**（V5.1.4 / V5.1.1）：值由**库仓顶层**校验（空 / 不存在 ⇒ 明确 FATAL，
# 见 asg_scene_graph/CMakeLists.txt）——伞仓以同名 CACHE 变量传入，独立构建由 -D 或 presets 提供。
set(DILIGENT_INSTALL_DIR "" CACHE PATH
    "Diligent Engine install 产物目录（含 include/<组件> 与 lib/<组件>/<config>）")

# ---------------------------------------------------------------------------
# asg 库
# ---------------------------------------------------------------------------
add_library(asg SHARED
    core/allocator.cpp
    core/observer_hook.cpp
    core/data.cpp
    core/external.cpp
    core/intrusive_allocator.cpp
    core/asset.cpp
    core/memory_slots.cpp
    core/metadata.cpp
    core/object.cpp
    core/objects.cpp
    core/observable.cpp
    core/status.cpp
    core/visitor.cpp
    io/convert_utf.cpp
    io/path.cpp
    io/file_system.cpp
    io/stream.cpp
    io/logger.cpp
    io/format.cpp
    io/io_options.cpp
    io/shader_path.cpp
    io/object_factory.cpp
    io/input.cpp
    io/output.cpp
    io/reader_writer.cpp
    io/read.cpp
    io/write.cpp
    io/ascii_input.cpp
    io/ascii_output.cpp
    io/binary_input.cpp
    io/binary_output.cpp
    io/json_output.cpp
    io/json_input.cpp
    io/extras.cpp
    io/gltf.cpp
    # v7 结构治理（2026-10-24）：写侧按职责分文件（原先单文件 1960 行背 7 个职责）。
    io/gltf_builder_core.cpp
    io/gltf_builder_assets.cpp
    io/gltf_builder_scene.cpp
    io/gltf_builder_anim.cpp
    io/gltf_read.cpp
    io/gltf_reader_writer.cpp
    config/settings.cpp
    config/configuration.cpp
    config/command_line.cpp
    config/argv_utf8.cpp
    app/trackball_settings.cpp
    maths/common.cpp
    maths/transform.cpp
    nodes/node.cpp
    nodes/group.cpp
    nodes/matrix_transform.cpp
    nodes/instancing_node.cpp
    nodes/geometry.cpp
    nodes/geometry_builder.cpp
    nodes/shape.cpp
    nodes/mesh.cpp
    nodes/morph.cpp
    nodes/bound.cpp
    nodes/lod.cpp
    nodes/paged_lod.cpp
    nodes/compute_bounds.cpp
    state/image.cpp
    state/sampler.cpp
    state/material.cpp
    state/light.cpp
    state/render_settings.cpp
    ui/keyboard.cpp
    app/camera.cpp
    app/close_handler.cpp
    app/trackball.cpp
    app/view.cpp
    app/window.cpp
    app/viewer.cpp
    app/quickstart.cpp
    app/database_pager.cpp
    backend/render_engine.cpp
    backend/record_traversal.cpp
    backend/render_path.cpp
    backend/modern_path.cpp
    backend/texture_cache.cpp
    backend/ibl_cache.cpp
    backend/geometry_cache_modern.cpp
    backend/shadow_map.cpp
    backend/modern_pipeline.cpp
    backend/shader_loader.cpp
    backend/compute_pass.cpp
    backend/instance_data.cpp
    backend/prep_pool.cpp
    backend/dg_context.h
    backend/shader_contract.h
    backend/draw_item.h
    backend/light_params.h
    backend/sky_params.h
    backend/material_util.h
    backend/render_path.h
    backend/modern_path.h
    backend/geometry_cache_modern.h
    backend/modern_pipeline.h
    backend/shader_loader.h
    backend/sampler_util.h
    backend/prep_pool.h
    backend/texture_cache.h
    backend/ibl_cache.h
    backend/scene_collect.h
    backend/vertex_layout.h
)

add_library(asg::scenegraph ALIAS asg)
# 导出名：install(EXPORT) 之后外部看到的是 `asg::scenegraph`（**产物名**仍是 `asg` ⇒ asg.dll /
# libasg.a —— 避免 `scenegraph.dll` 这种过于通用、易与其它库撞名的产物名）。
set_target_properties(asg PROPERTIES EXPORT_NAME scenegraph)

# C++20：**必须 PUBLIC**（随导出 target 传给消费方）。
# 实测教训（C3 干净消费方探针）：目录级 `set(CMAKE_CXX_STANDARD 20)` **不外传** ⇒ 消费方按
# 默认标准（MSVC 默认 C++14）编公开头时直接炸：`core/ref_ptr.h` 报
# `C7525: 内联变量至少需要 "/std:c++17"` + `C2061: 语法错误: 标识符"ReferenceCounted"`。
# ⇒ 「本库要求 C++20」是**接口契约**，不是本目录的编译选项。
target_compile_features(asg PUBLIC cxx_std_20)

# 图片编解码（glTF `images` 的 PNG/JPEG 字节 ⇄ `Image`）：**内部**实现，不进公共头。
# 库内自带一份 stb 实现（编进 asg.dll）；桥仓另有一份（静态库 → exe）—— 分处两个模块
# ⇒ 不会重复符号 ✓。加在这里而非上面的源文件清单，是为了让"新增 B1 相关文件"一处可读。
target_sources(asg PRIVATE io/image_codec.cpp)

# 图像**文件** I/O（公共 API：HDR 环境图读入 / PNG 落盘写出）——2026-10-12 从数据桥迁入。
# 复用上面那份 stb 实现（不新增实例化点）；迁入理由见 include/asg/io/image_file.h 头注。
target_sources(asg PRIVATE io/image_file.cpp)

# 几何压缩解码（`KHR_draco_mesh_compression` / `EXT_meshopt_compression`）——2026-10-13
# 素材库兼容性审计后补齐。同属 io 域**内部**实现、不进公共头；draco / meshoptimizer 的头
# 只在本文件对应的 .cpp 里出现（与上面 stb 同一隔离手法）。
target_sources(asg PRIVATE io/geometry_codec.cpp)

# 公共头文件目录（使用方通过 #include <asg/...> 访问）。
# BUILD_INTERFACE 供源树内使用（examples / asg_verification / tests），INSTALL_INTERFACE 供
# install(EXPORT) 导出的包使用。**不得用 ${CMAKE_SOURCE_DIR}**——那假定 asg 是顶层
# 工程，一旦 asg 被外部工程消费（find_package 或 add_subdirectory）即指向错目录。
target_include_directories(asg
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

# Diligent 头文件（PRIVATE，不泄漏给使用方）。
# DG 头文件按组件分层（master / v2.5.6 同布局），需指到 DiligentCore 子目录，
# 其下才是 Graphics/Common/... 。
# **SYSTEM**：第三方头必须标记为系统头（MSVC ⇒ `/external:I`）——
#   否则 Diligent 内部的 C4100（未引用形参）等警告会全部算进本工程的构建输出，
#   把真正属于 asg 的警告淹没掉。与根 CMakeLists 的 `/external:W0` 配合 ⇒ 第三方零噪音。
# ⚠️ 两种模式的 include 根**都要显式给**（2026-12-03 实测）：
#    DG 的 target 只传播了 `Graphics/GraphicsEngine/interface` 这类**子路径**，
#    而本库用的是 `<Common/interface/RefCntAutoPtr.hpp>` / `<Graphics/GraphicsEngine/interface/Buffer.h>`
#    这种**以 `DiligentCore/` 为根**的写法 ⇒ 不补根就会 `error C1083: 无法打开包括文件`。
if(_asg_dg_mode STREQUAL "install")
    target_include_directories(asg
        SYSTEM PRIVATE
            ${DILIGENT_INSTALL_DIR}/include/DiligentCore
    )
else()
    # FetchContent 的源码树：根就是 `<...>/_deps/diligentcore-src`（其下 `Common/` `Graphics/` `Platforms/` …）。
    target_include_directories(asg
        SYSTEM PRIVATE
            ${diligentcore_SOURCE_DIR}
    )
endif()

# ---------------------------------------------------------------------------
# GLFW（app 域窗口，PRIVATE）
#
# GLFW 上移到 asg 库：仅 app/window.cpp 使用，不泄漏给使用方。vcpkg manifest
# 已声明 glfw3 依赖，此处 find_package 后链接其导出目标 glfw。
# ---------------------------------------------------------------------------
find_package(glfw3 CONFIG REQUIRED)
target_link_libraries(asg PRIVATE glfw)

# ---------------------------------------------------------------------------
# RapidJSON（io 域 glTF `extras` JSON 桥，**PUBLIC**）
#
# D94（2026-09-22，用户拍板）：glTF 写出的 JSON 层用 rapidjson（header-only、MIT），
# 取代原"自研零依赖"口径（`planning/target_format_mapping.md` TF1）。
#
# ⚠️ **PUBLIC** 而非 PRIVATE：`include/asg/io/extras.h` 的签名带 `rapidjson::Value` ⇒
# 任何 include 它的使用方（含测试）都需要 rapidjson 的头搜索路径。它**只**经该头可见，
# core / maths / nodes / state / ui 仍零三方依赖（io 域只多这一条）。
# ---------------------------------------------------------------------------
find_package(RapidJSON CONFIG REQUIRED)
# ⚠️ 目标名以 vcpkg 端口为准（`rapidjson`，**无** `::RapidJSON` 命名空间形式；见 vcpkg usage）。
target_link_libraries(asg PUBLIC rapidjson)

# ---------------------------------------------------------------------------
# Draco + meshoptimizer（io 域几何解压，**PRIVATE**）
#
# 背景（2026-10-13 素材库兼容性审计）：`KHR_draco_mesh_compression` 与
# `EXT_meshopt_compression` 把几何 / 缓冲**整体压缩**——不实现解码就整份文件读不出，
# 不是"少一张贴图"那种可降级项 ⇒ 属 io 域读 glTF 的必要环节（补齐规范覆盖，非扩张职责）。
# 两者都**无传递依赖**，与 stb 同一处置：PRIVATE，只在 io 域内部可见，不泄漏给使用方。
#
# ⚠️ 与 v6 `C64`「桥出局」的边界：那次甩掉的是 assimp（多格式解析巨兽 + 一串传递依赖 +
# 独立 DLL 组）；这里是单编解码器、零传递依赖 ⇒ 不构成方向回退。决策见
# docs/decisions/decisions.md。图片**容器**类扩展的归属按 **D102**（判据 = **本体能否承载**，
# 2026-10-16 修订；原「是否 Khronos 注册的 Ratified 扩展」降级为排期依据）：`EXT_texture_webp` /
# `KHR_texture_basisu`（**✅ 两向均已落地**：webp `C66` / basisu `C67`，2026-10-13 —— 链接见下面
# libwebp 与 ktx 两段）与 `EXT_texture_avif` **皆归库本体**（AVIF 仅**归属**如此，实现仍按
# 「无消费者不补」等触发，`backlog.md`）。
# ---------------------------------------------------------------------------
find_package(draco CONFIG REQUIRED)
find_package(meshoptimizer CONFIG REQUIRED)
target_link_libraries(asg PRIVATE draco::draco meshoptimizer::meshoptimizer)

# ---------------------------------------------------------------------------
# libwebp（io 域图片容器扩展 `EXT_texture_webp`，**PRIVATE**）
#
# 依据 = `decisions.md` **D102**（归属判据 = **本体能否承载**，2026-10-16 修订）：
# `EXT_texture_webp` 的载体是本体现成的贴图机制 ⇒ 归 io 域。读侧认 `textures[].extensions`
# 上的**第二源**（PNG 回退照旧）；写侧由 `GltfWriteOptions::image_codec` 显式开启，**默认仍 PNG**。
#
# ⚠️ libwebp **不是 header-only**（与 stb 不同）⇒ 要链接；运行时 DLL 走
# `$<TARGET_RUNTIME_DLLS:asg>` 自动部署（本文件末尾的 DLL 部署段），导出包另需 `find_dependency`。
# ---------------------------------------------------------------------------
find_package(WebP CONFIG REQUIRED)
# `WebP::webp` = **编 + 解码**（本项目两向都要用）；`WebP::webpdecoder` 只含解码，不够用。
target_link_libraries(asg PRIVATE WebP::webp)

# ---------------------------------------------------------------------------
# ktx（io 域图片容器扩展 `KHR_texture_basisu`，**PRIVATE**）
#
# 依据 = `D102`（判据 = **本体能否承载**，2026-10-16 修订；`KHR_texture_basisu` 归 io 域）。**不需要 `basisu`
# 端口**：实测 `ktx.lib` 已含 Basis Universal（UASTC / ETC1S）的编 + 解码实现。
# ⚠️ 包名是 **`Ktx`**（大写 K，`KtxConfig.cmake`）、目标是 **`KTX::ktx`** —— 不是 `ktx::ktx`。
#
# 规范约束（`KHR_texture_basisu` README，2026-10-13 联网核实）：
#   - `image/ktx2` = 该扩展允许的 image 承载（`mimeType` / 旁路扩展名）；
#   - `KTXorientation` 必须 `rd` 或省略、`KTXswizzle` 必须 `rgba` 或省略（libktx 默认即符合）；
#   - `pixelWidth` / `pixelHeight` **必须是 4 的倍数** ⇒ 写侧对不满足者 **fail-closed**（只留 PNG 回退）；
#   - DFD 色彩空间必须与用途匹配（**色彩数据 ⇒ BT709 + SRGB；非色彩 ⇒ UNSPECIFIED + LINEAR**）
#     ⇒ 写侧按**材质槽**判定（baseColor / emissive = 色彩，normal / MR / occlusion = 非色彩）；
#   - 读侧用 `KTX_TEXTURE_CREATE_CHECK_GLTF_BASISU_BIT` 让 libktx **按该扩展规则**校验后加载。
# ---------------------------------------------------------------------------
find_package(Ktx CONFIG REQUIRED)
target_link_libraries(asg PRIVATE KTX::ktx)

# ---------------------------------------------------------------------------
# Diligent 链接：**两种模式**
#
#   install —— 逐库手工链接（install 布局：库名带 `_64d/_64r` 后缀、Dawn 产物需手工拷进来）。
#   source  —— 只写 target 名，依赖由 DG 的 CMake 自己传递（2026-12-03 实测：
#              `Diligent-GraphicsEngine*-shared` 是 transitive 的 ⇒ 上面那一长串
#              glslang / SPIRV-Cross / SPIRV-Tools / glew / volk / xxhash / nvapi / Dawn 66 个
#              **统统不需要手写**）。
# ---------------------------------------------------------------------------
if(_asg_dg_mode STREQUAL "install")
# install 产物历史上含 WebGPU（Dawn 的库需手工拷入，见下方 GLOB 段）⇒ 恒为 1，行为不变。
target_compile_definitions(asg PRIVATE ASG_HAS_DILIGENT_WEBGPU=1)
# Diligent 静态库链接（PRIVATE）。
# 说明：
#   - DiligentCore.lib 仅为核心层；各图形后端独立产出，须逐个显式链接；
#   - 后端库名含 64 位标识 + 配置后缀：Debug 为 _64d，Release 为 _64r；
#   - glslang / SPIRV-Cross 系列 Debug 带 d 后缀、Release 不带；
#   - SPIRV-Tools / glew-static 两配置同名；
#   - nvapi64 / volk / xxhash：master 基线**单独产出，须显式链接**（见列表末尾）；
#   - 使用方无需定义 DILIGENT_*_SHARED 宏（未定义即静态链接路径）；
#   - **DiligentFX 已不再链接**（2026-11-08：IBL 烘焙改自研，见 backend/ibl_cache.cpp）。
set(DILIGENT_LIB_DIR "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/$<CONFIG>")

target_link_libraries(asg
    PRIVATE
        # 核心引擎（两配置同名）
        "${DILIGENT_LIB_DIR}/DiligentCore.lib"

        # 图形后端：不合并进 DiligentCore.lib（v2.5.6 起即如此，master 同）。
        # RenderEngine 支持三后端运行时切换（D3D12 / OpenGL / Vulkan），故三个后端全部链接。
        # ⚠️ `GraphicsEngineD3D11` **已移除**（2026-11-23）：见 `backlog.md` 同日条 ——
        #    D3D11 是唯一不支持 per-draw SSBO 动态 offset 的后端，砍掉以解除 DrawItem 容量约束。
        "${DILIGENT_LIB_DIR}/GraphicsEngineD3D12_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineOpenGL_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineVk_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"

        # v8（2026-11-23）：**WebGPU 后端**（DG 的 WebGPU 实现，Windows 上走 Dawn→D3D12）。
        # ⚠️ Dawn 的两个库因 DG 构建里 `DAWN_ENABLE_INSTALL=OFF` **不会随 install 产出**，
        #    需手工从 `BUILD/_deps/dawn-build/` 拷进 `INSTALL/lib/DiligentCore/<配置>/`
        #    （同 nvapi64 / volk / xxhash 的处理；`dawn_native` 是 monolithic 静态库，28.5 MB）。
        "${DILIGENT_LIB_DIR}/GraphicsEngineWebGPU_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"

        # glslang 系列（shader 编译）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/glslang$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/GenericCodeGen$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/MachineIndependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/OSDependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/SPIRV$<$<CONFIG:Debug>:d>.lib"

        # SPIRV-Cross（HLSL2GLSL 等）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/spirv-cross-core$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/spirv-cross-glsl$<$<CONFIG:Debug>:d>.lib"

        # 其余第三方库：Debug/Release 同名
        "${DILIGENT_LIB_DIR}/SPIRV-Tools.lib"
        "${DILIGENT_LIB_DIR}/SPIRV-Tools-opt.lib"
        "${DILIGENT_LIB_DIR}/glew-static.lib"

        # master 基线单独产出、须显式链接的三个：
        #   - volk/xxhash：Vulkan 后端引用
        #   - nvapi64：D3D12 后端引用 NvAPI_*（由 DG 构建 FetchContent 拉取，
        #     已手动复制进 install lib/DiligentCore/{Debug,Release}）
        "${DILIGENT_LIB_DIR}/volk.lib"
        "${DILIGENT_LIB_DIR}/xxhash.lib"
        "${DILIGENT_LIB_DIR}/nvapi64.lib"
)
else()
    # ---- source 模式：只写 target 名 ----
    # 依赖（glslang / SPIRV-Cross / SPIRV-Tools / glew / volk / xxhash / nvapi / Dawn / Tint）
    # 全部由 DG 的 target 传递 —— 这正是把 63 个手写库名砍掉的地方。
    #
    # ⚠️ **优先 `-static`**（2026-12-03 实测）：本库代码用 `Diligent::GetEngineFactoryD3D12()`
    #    这种**命名空间内**写法，而 `-shared`（DLL）target 会定义 `DILIGENT_*_DLL` 宏
    #    ⇒ 工厂函数被展成 `extern "C"` ⇒ `error C3861: "GetEngineFactoryD3D12": 找不到标识符`。
    #    静态链接也与既有 install 模式（直接链 .lib）的语义一致。
    set(_asg_diligent_targets Diligent-BuildSettings)
    foreach(_be D3D12 OpenGL Vk)
        if(TARGET Diligent-GraphicsEngine${_be}-static)
            list(APPEND _asg_diligent_targets Diligent-GraphicsEngine${_be}-static)
        elseif(TARGET Diligent-GraphicsEngine${_be}-shared)
            list(APPEND _asg_diligent_targets Diligent-GraphicsEngine${_be}-shared)
        else()
            message(FATAL_ERROR "找不到 Diligent-GraphicsEngine${_be} 的 -static / -shared target")
        endif()
    endforeach()
    if(ASG_DILIGENT_WEBGPU)
        if(TARGET Diligent-GraphicsEngineWebGPU-static)
            list(APPEND _asg_diligent_targets Diligent-GraphicsEngineWebGPU-static)
        elseif(TARGET Diligent-GraphicsEngineWebGPU-shared)
            list(APPEND _asg_diligent_targets Diligent-GraphicsEngineWebGPU-shared)
        else()
            message(FATAL_ERROR
                "ASG_DILIGENT_WEBGPU=ON 但找不到 GraphicsEngineWebGPU 的 target。\n"
                "  检查 `DILIGENT_NO_WEBGPU` 是否被覆盖（它是真开关，默认 ON）。")
        endif()
    endif()
    # ⚠️ 这里**不能**被 install(EXPORT) 检查到 —— 所以下面的包导出段在 source 模式下整段跳过
    #    （`$<BUILD_INTERFACE:...>` 对此无效，CMake 仍会检查 SHARED 的 DLL 依赖）。
    target_link_libraries(asg PRIVATE ${_asg_diligent_targets})
    message(STATUS "Diligent 链接（source 模式）：${_asg_diligent_targets}")
    if(ASG_DILIGENT_WEBGPU)
        target_compile_definitions(asg PRIVATE ASG_HAS_DILIGENT_WEBGPU=1)
    endif()
endif()

# ---------------------------------------------------------------------------
# WebGPU 后端的 Dawn / Tint 静态库（v8，2026-11-23）
#
# `dawn_native.lib` 只含 Dawn 自身；它依赖 **Tint** 的 60+ 个细粒度静态库
#（`tint_lang_*` / `tint_utils_*` 等），DG 的 `DAWN_ENABLE_INSTALL=OFF` 不会把它们装出来，
# 只能从 `BUILD/_deps/dawn-build/` 手工拷进 `INSTALL/lib/DiligentCore/<配置>/`。
# 66 个库手工列举不可维护 ⇒ 这里用文件名 GLOB 生成列表，路径经 `DILIGENT_LIB_DIR`
#（含 `$<CONFIG>`）解析，使两配置各自命中自己的目录。
#
# ⚠️ 排除 `dawn_native_objects`（object library，与 `dawn_native` 符号重复）。
# ⚠️ MSVC 的 link.exe 对静态库做多遍解析 ⇒ 顺序不敏感。
#
# ⚠️ **仅 install 模式需要**：source 模式下 Dawn/Tint 由 `Diligent-GraphicsEngineWebGPU-shared`
#    的传递依赖带出来（2026-12-03 实测），不用手工 GLOB。
# ---------------------------------------------------------------------------
if(WIN32 AND _asg_dg_mode STREQUAL "install")
    file(GLOB _asg_dawn_libs
        "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/Release/dawn_*.lib"
        "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/Release/tint_*.lib"
        # Dawn 还依赖 abseil（39 个 `absl_*.lib`；与 DG 源码化被卡住的那个是同一套依赖）。
        "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/Release/absl_*.lib")
    set(ASG_DAWN_LINK_LIBS "")
    foreach(_lib ${_asg_dawn_libs})
        get_filename_component(_lib_name "${_lib}" NAME)
        if(NOT _lib_name MATCHES "^dawn_native_objects")
            list(APPEND ASG_DAWN_LINK_LIBS "${DILIGENT_LIB_DIR}/${_lib_name}")
        endif()
    endforeach()
    list(LENGTH ASG_DAWN_LINK_LIBS _asg_dawn_count)
    message(STATUS "WebGPU: ${_asg_dawn_count} Dawn/Tint libraries wired from INSTALL")
    target_link_libraries(asg PRIVATE ${ASG_DAWN_LINK_LIBS})
endif()

# Diligent 平台宏：之前由 Diligent-PublicBuildSettings 传播，install 后需自补
# （PlatformDefinitions.h 要求定义 PLATFORM_WIN32 / PLATFORM_LINUX 等）。
if(WIN32)
    # NOMINMAX：阻止 windows.h 定义 min/max 宏污染 std::min/std::max（如
    # maths/box.h）。Unity Build 下多个 TU 合并，宏泄漏影响面更大。
    target_compile_definitions(asg PRIVATE PLATFORM_WIN32=1 NOMINMAX)
else()
    target_compile_definitions(asg PRIVATE PLATFORM_LINUX=1)
endif()

# Windows 系统库：Diligent 各后端引用的系统符号（d3d11/dxgi/d3dcompiler/opengl32/gdi32 等）
# 由最终链接目标提供（Diligent 静态库自身不携带系统库依赖）。
if(WIN32)
    target_link_libraries(asg
        PRIVATE
            d3d11
            dxgi
            d3d12
            dxguid
            d3dcompiler
            opengl32
            gdi32
            user32
    )
endif()

# 动态库导出宏：构建时定义 ASG_BUILD_DLL；使用方定义 ASG_USE_DLL。
target_compile_definitions(asg PRIVATE ASG_BUILD_DLL)
target_compile_definitions(asg INTERFACE ASG_USE_DLL)

# Debug 产物带 d 后缀（asgd.dll / asgd.lib），与 Diligent 静态库的 d 后缀惯例一致。
set_target_properties(asg PROPERTIES DEBUG_POSTFIX "d")

# Release 也要生成 PDB：MSVC 的 Release 配置默认不带 /Zi、也不产生 PDB，
# 这里显式补上，使 Release 版 asg.dll 也带调试符号（对应 Diligent 的 RelWithDebInfo 诉求）。
if(MSVC)
    target_compile_options(asg PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(asg PRIVATE $<$<CONFIG:Release>:/DEBUG>)

    # 多核编译：单个库 40+ 个 .cpp 的编译并行度由 cl 的 /MP 决定——
    # `cmake --build -j` 只是 MSBuild **项目级**并行，本库是单项目，故项目内
    # 仍需 /MP 才能吃满多核。
    # /FS：Debug/Release 两配置共用同一 PDB（asgd.pdb），并行时必须同步写入，
    # 否则并发编译会报 "PDB 无法写入" 类错误。
    target_compile_options(asg PRIVATE /MP /FS)
endif()

# ---------------------------------------------------------------------------
# 安装规则（默认前缀为工程根 .install，见顶层 CMakeLists.txt）
#   头文件      -> include/
#   导入库/静态 -> lib/<配置>/
#   DLL + PDB   -> bin/<配置>/
# ---------------------------------------------------------------------------
# 注意：Windows DLL 目标下不要写 LIBRARY DESTINATION——CMake 3.31 会把它误用于
# 导入库（.lib 被吸到 bin/）。只写 RUNTIME + ARCHIVE，PDB 用 TARGET_PDB_FILE 单独装。
install(TARGETS asg
    EXPORT asgTargets
    RUNTIME DESTINATION bin/$<CONFIG>
    ARCHIVE DESTINATION lib/$<CONFIG>
    INCLUDES DESTINATION include
)

install(FILES $<TARGET_PDB_FILE:asg>
    DESTINATION bin/$<CONFIG>
    OPTIONAL
)

# asg.dll 自身的**运行期依赖**随库安装（Windows），使 install 产物自包含。
# 背景：vcpkg 的 glfw3 是 **DLL**（非静态），仓内运行时靠 vcpkg toolchain 的
# VCPKG_APPLOCAL_DEPS 自动把 glfw3.dll 拷到各 exe 旁；一旦消费方不使用 vcpkg
# toolchain（例如只 find_package(asg) + 拷 asg.dll），asg.dll 会在**加载期**直接
# 失败（0xC0000135 STATUS_DLL_NOT_FOUND，且**没有任何可读报错**，极难排查）。
if(WIN32)
    install(FILES $<TARGET_RUNTIME_DLLS:asg>
        DESTINATION bin/$<CONFIG>
    )
endif()

install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/
    DESTINATION include
    FILES_MATCHING PATTERN "*.h"
)

# ---------------------------------------------------------------------------
# 包导出（find_package(asg CONFIG) 支持）
#
# 安装前缀下产出的包结构：
#   include/asg/...                  公共头（上方 install(DIRECTORY)）
#   lib/cmake/asg/asg-config.cmake   包配置（本段生成）
#   lib/cmake/asg/asgTargets.cmake   导出目标 asg::scenegraph（含 ASG_USE_DLL 与头文件路径）
#   share/asg/shaders/               shader 契约资产（顶层 CMakeLists.txt 安装）
#
# 目的：让外部工程（将来的独立 examples 工程等）以 **install 产物为唯一依赖** 消费
# asg，不再依赖源码树布局（find_package(asg CONFIG REQUIRED) + asg::scenegraph）。
# ---------------------------------------------------------------------------
# ⚠️ **source 模式跳过包导出**（2026-12-03）：`asg` 是 SHARED，它对
#    `Diligent-GraphicsEngine*-shared` 的 PRIVATE 依赖会被写进 export 的
#    `IMPORTED_LINK_DEPENDENT_LIBRARIES`，而这些 target 是 FetchContent 来的、不在导出集里 ⇒
#      `install(EXPORT ...) includes target "asg" which requires target
#       "Diligent-GraphicsEngineVk-shared" that is not in any export set`
#    （试过 `$<BUILD_INTERFACE:...>` 包装，对这个检查无效）。
#    把它们一并导出也没意义 —— 使用方拿不到我们的 DG 源码树。
#    语义上 source 模式 = "源码内构建整套"（本地开发 / CI），消费方走 `add_subdirectory`；
#    `install` 模式才产出可分发的 `find_package(asg CONFIG)` 包。
if(_asg_dg_mode STREQUAL "install")
    install(EXPORT asgTargets
        NAMESPACE asg::
        DESTINATION lib/cmake/asg
    )

    include(CMakePackageConfigHelpers)

    configure_package_config_file(
        ${PROJECT_SOURCE_DIR}/cmake/asg-config.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/asg-config.cmake
        INSTALL_DESTINATION lib/cmake/asg
    )

    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/asg-config-version.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion
    )

    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/asg-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/asg-config-version.cmake
        DESTINATION lib/cmake/asg
    )
else()
    message(STATUS "source 模式：跳过 find_package 包导出（消费方走 add_subdirectory）")
endif()

# C++20 已在顶层设置。
