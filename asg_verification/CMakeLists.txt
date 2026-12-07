cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_verification —— 质量保障资产（**第 5 仓**，`decisions.md` **D96**）
#
# 本目录**不是"示例"**，而是项目自身的质量保障资产：四端对拍回归（scene_diff）、材质参数
# 区分（material_diff）、并行录制基准（mt_stress）、后端最小验证/排障（gl_minimal）、
# DG 能力探针（dg_array_probe / ibl_probe / ddx_probe / msaa_probe / upload_probe）；
# `gpu` 门禁的注册地。目录划分对齐 VSG：
# 库仓只含 include/src，示例与集成程序在独立仓 `vsgExamples` 的 examples/ 与 tests/。
#
# ⚠️ 本文件**既是独立仓的顶层**，也可被总集以 `add_subdirectory(asg_verification)` 纳入：
#   · 独立：`cmake -S asg_verification -B build`（自带 vcpkg.json / CMakePresets.json）。
#     `asg` 经 **find_package** 从安装产物取（先构建+安装库仓，或用 `CMAKE_PREFIX_PATH` 指过去）；
#     DG 路径由 **DILIGENT_INSTALL_DIR** 提供。
#   · 总集：`asg::scenegraph` 已由库仓 `add_subdirectory` 定义 ⇒ 直接复用，**不做** find_package。
#   两条路径共用同一份定义；本文件路径一律锚 `CMAKE_CURRENT_SOURCE_DIR`（= 本目录）。
# ---------------------------------------------------------------------------
project(asg_verification
        VERSION 0.1.0
        DESCRIPTION "ASG 质量保障资产：四端对拍 / 基准 / 排障 / 探针（注册 gpu 门禁）"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8) # 与各仓同一理由：源文件与库头均含中文注释
endif()

# 运行期产物落 `bin/<配置>`（与各仓同一约定）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# CTest：独立构建时本目录即构建根 ⇒ 由本文件负责 enable_testing()；总集内重复 include 是幂等的，
# 且 `BUILD_TESTING` 由伞仓根定义（`option()` 对已存在的 CACHE 变量是 no-op）。
include(CTest)

# ---------------------------------------------------------------------------
# 依赖解析（双形态）
# ---------------------------------------------------------------------------
if(NOT TARGET asg::scenegraph)
    find_package(asg CONFIG REQUIRED)
endif()
# 数据桥已整体摘除（v6「桥出局」，2026-10-12）：`asg_data_bridge/` 只剩占位仓、不再产出任何 target。
# scene_diff 随之改为**只吃 glTF**（走库内原生 `GltfReaderWriter`），HDR 读入 / PNG 落盘走库内
# `asg::read_hdr` / `asg::write_png`（`io/image_file.h`）⇒ 本仓**不再需要 assimp / 桥目标**。

# ---------------------------------------------------------------------------
# shader 契约资产部署：`asg_verification_deploy_shaders()` 的**等价物**（伞仓那个函数本目录拿不到）。
# 目录来源优先级：源码树（总集 / 五仓并列检出）→ 包暴露（独立构建，V5.0.3 形态）。
# ---------------------------------------------------------------------------
if(DEFINED ASG_SHADER_SOURCE_DIR AND EXISTS "${ASG_SHADER_SOURCE_DIR}")
    set(_asg_shader_dir "${ASG_SHADER_SOURCE_DIR}")
elseif(DEFINED asg_SHADER_DIR AND EXISTS "${asg_SHADER_DIR}")
    set(_asg_shader_dir "${asg_SHADER_DIR}")
else()
    message(FATAL_ERROR
        "shader 契约资产目录不可得：需要 ASG_SHADER_SOURCE_DIR（总集 / 源码树）"
        "或 asg_SHADER_DIR（asg 包暴露，见 asg_scene_graph/cmake/asg-config.cmake.in）。")
endif()

function(asg_verification_deploy_shaders target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${_asg_shader_dir}"
            "$<TARGET_FILE_DIR:${target}>/shaders"
    )
endfunction()

# ---------------------------------------------------------------------------
# 验证资产根 —— **默认资产 = ToyCar**（`decisions.md` **D97**，2026-09-29 定案）
#
# 为什么是 ToyCar（实测对照见 D97）：**CC0**（许可最干净）＋ 我们引擎消费的三通道**全齐**
# （baseColor / MR / emissive）＋ **3 种材质**（车漆 / 织物 / 玻璃）＋ 4 个 glTF 扩展储备
# （clearcoat / sheen / transmission / texture_transform，供将来接能力时用）。
# 对照：DamagedHelmet 只强在 2048² 分辨率且许可含 NC 条款；FlightHelmet 14.58MB 但**缺 emissive**
# 且其 normal/AO 我们当前不消费。
#
# **V5.2.4 定案（2026-10-08）**：资产**随本仓** `assets/` —— 消费仓自带、零跨仓路径；
# 桥仓不再持资产（回归纯代码）。**缺失即跳过依赖它的用例并打印原因**（不静默）。
# ⚠️ **桥出局（2026-10-12）**：`female02`（`.obj`）已**移出** —— 其唯一消费者 `gpu_uv_tiled` 靠
# assimp 读 obj，桥摘除后失效（判据与恢复条件见本文件用例区注释 + `docs/decisions/backlog.md`）。
# 现入库资产 = `ToyCar`（glTF）+ `FlightHelmet`（glTF），两者都走库内原生读器。
#
# **v6 批次 3 步 1（2026-10-12）加 `FlightHelmet`** —— 遮蔽（`occlusionTexture`）的**真实资产**档。
# 选它的理由：① **CC0**（许可最干净，无名义务）；② **5 个材质全带 AO**（`occlusionRoughnessMetallic`
# 图的 **R 通道** = 遮蔽，G/B = roughness/metallic，glTF 标准打包）；③ AO 在皮革/织物缝隙处**肉眼明显**
# （对照：ToyCar 虽有 AO 但实测 mean 仅差 0.08/255，弱到不可见）。无 emissive（本档不需要）。
# 对照 **DamagedHelmet**：许可含 **CC-BY-NC** ⇒ **不入仓**，走 `ASG_VERIFICATION_HIFI_MODEL` 外部路径。
# ⚠️ 入库受 `asset_tracking_audit`（`cmake/check_assets_tracked.cmake`）约束：被 CMakeLists 引用的
#    源码树文件必须在 `git ls-files` 内 ⇒ 新增资产**须随提交一起入库**，否则审计判失败（不静默）。
# ---------------------------------------------------------------------------
set(ASG_VERIFICATION_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets"
    CACHE PATH "验证资产根（含 ToyCar、FlightHelmet）；缺失则跳过依赖它的用例")

# 可选：**高细节外部资产**（**不进仓**）—— 例如 Khronos DamagedHelmet（2048²、全通道；因许可含
# CC-BY-NC 条款故不提交进仓）。设了就多注册一条 `gpu_hifi` 作为**高分辨率压力档**。
set(ASG_VERIFICATION_HIFI_MODEL "" CACHE FILEPATH
    "可选：高细节外部模型路径（注册 gpu_hifi 压力用例；默认空 = 不注册）")

if(EXISTS "${ASG_VERIFICATION_ASSET_DIR}/ToyCar")
    set(_have_toycar TRUE)
else()
    set(_have_toycar FALSE)
    message(STATUS "默认验证资产 ToyCar 缺失 ⇒ 跳过依赖它的 gpu 用例（ASG_VERIFICATION_ASSET_DIR=${ASG_VERIFICATION_ASSET_DIR}）")
endif()

# ---------------------------------------------------------------------------
# Diligent 直链：`gl_minimal` / `dg_array_probe` / `ibl_probe` 等**不经 asg 封装、直链 DG**。
#
# 两种来源：
#   ① 总集内（库仓已把 DG 引入）—— DG 的 target 已存在 ⇒ 直接链 target。
#      **source 与 install 两种 DG 来源都适用**，且不需要 DILIGENT_INSTALL_DIR。
#   ② 独立构建（没有 DG target）—— 必须显式给 `DILIGENT_INSTALL_DIR`（不猜相对布局）。
# ---------------------------------------------------------------------------
if(TARGET Diligent-GraphicsEngineD3D12-static OR TARGET Diligent-GraphicsEngineD3D12-shared)
    set(ASG_DG_TARGETS_AVAILABLE TRUE)
    set(ASG_DG_INCLUDE_DIR "${ASG_DILIGENT_SOURCE_DIR}")
    set(ASG_DG_LINK_LIBS "")
    foreach(_dg_be D3D11 D3D12 Vulkan OpenGL WebGPU)
        if(TARGET Diligent-GraphicsEngine${_dg_be}-static)
            list(APPEND ASG_DG_LINK_LIBS Diligent-GraphicsEngine${_dg_be}-static)
        elseif(TARGET Diligent-GraphicsEngine${_dg_be}-shared)
            list(APPEND ASG_DG_LINK_LIBS Diligent-GraphicsEngine${_dg_be}-shared)
        endif()
    endforeach()
    message(STATUS "DG 直链探针：走 DG target（${ASG_DG_LINK_LIBS}）")
else()
    set(ASG_DG_TARGETS_AVAILABLE FALSE)
    if(NOT DILIGENT_INSTALL_DIR)
        message(FATAL_ERROR
            "asg_verification 独立构建需要 DILIGENT_INSTALL_DIR（含 include/DiligentCore 与 lib/DiligentCore）。\n"
            "  例：cmake -S asg_verification -B build -DDILIGENT_INSTALL_DIR=<...>/DiligentEngine/INSTALL\n"
            "  （在总集内构建时不需要它：库仓已经把 DG 的 target 定义好了）")
    endif()
    if(NOT EXISTS "${DILIGENT_INSTALL_DIR}")
        message(FATAL_ERROR "DILIGENT_INSTALL_DIR 不存在：${DILIGENT_INSTALL_DIR}")
    endif()
    set(ASG_DG_INCLUDE_DIR "${DILIGENT_INSTALL_DIR}/include/DiligentCore")
    set(ASG_DG_LINK_LIBS "")
    message(STATUS "DG 直链探针：走 install 产物（${DILIGENT_INSTALL_DIR}）")
endif()

find_package(glfw3 CONFIG REQUIRED) # scene_diff（GL 离屏需隐藏窗口）/ gl_minimal / 探针 需要
set(DILIGENT_LIB_DIR "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/$<CONFIG>")

# F.1 对拍基建：四端离屏渲染同一场景 → 出 PNG → 两步像素对拍（以 VK 为基准）。
# 现代三端同源档 + GL↔VK 跨实现档（容差分档），见 docs/planning/roadmap_v4.md F.1。
# glfw：仅 GL 后端离屏需要隐藏窗口提供 GL context（其余后端不需要）。
# ⚠️ 桥出局后本目标**不再依赖数据桥**：模型走库内原生 glTF 读器，HDR 读入 / PNG 落盘走库内
#    `asg::read_hdr` / `asg::write_png`（`io/image_file.h`）⇒ **无条件构建**。
add_executable(scene_diff
    scene_diff/main.cpp
)
# v7 `C26`：`--scene two_quad` 走**数据桥**读 OBJ（assimp，独立动态库）。
target_link_libraries(scene_diff PRIVATE asg::scenegraph asg_data_bridge)

# `test_2quad` 资产（§8.3 当年的最小复现：两张 quad、两张不同贴图）拷到 exe 旁。
if(EXISTS "${ASG_VERIFICATION_ASSET_DIR}/test_2quad")
    add_custom_command(TARGET scene_diff POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${ASG_VERIFICATION_ASSET_DIR}/test_2quad"
                "$<TARGET_FILE_DIR:scene_diff>/test_2quad"
        COMMENT "Deploying test_2quad assets")
else()
    message(WARNING "test_2quad 资产缺失：`--scene two_quad` 将不可用（${ASG_VERIFICATION_ASSET_DIR}/test_2quad）")
endif()
target_link_libraries(scene_diff PRIVATE glfw)
asg_verification_deploy_shaders(scene_diff)
# ToyCar 资产（对拍场景集 ①）拷到运行目录：scene_diff 默认读 ToyCar/glTF/ToyCar.gltf。
# 资产根见 ASG_VERIFICATION_ASSET_DIR（**V5.2.4 定案 = 本仓 `assets/`**；缺失则跳过并提示，不静默）。
if(EXISTS "${ASG_VERIFICATION_ASSET_DIR}/ToyCar")
    add_custom_command(TARGET scene_diff POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${ASG_VERIFICATION_ASSET_DIR}/ToyCar"
            $<TARGET_FILE_DIR:scene_diff>/ToyCar
    )
else()
    message(STATUS "验证资产缺失 ⇒ 跳过 ToyCar 部署（ASG_VERIFICATION_ASSET_DIR=${ASG_VERIFICATION_ASSET_DIR}）")
endif()

# 契约校验负例 fixture（`--expect rejected` 用例用）：**不放进 resources/shaders/**——那是随库
# 安装的契约资产（share/asg/shaders），不该混入测试用的非法文件。这里只部署到 scene_diff 的运行
# 目录，且落在 `user/`（与既有样例同级同深度，include 解析路径已验证）。
add_custom_command(TARGET scene_diff POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/scene_diff/fixtures
        $<TARGET_FILE_DIR:scene_diff>/shaders/user
)

# E3-v 材质参数区分：同一几何 × 4 个不同 base_color_factor（attribute 路线，四端一致）。
add_executable(material_diff
    material_diff/main.cpp
)
target_link_libraries(material_diff PRIVATE asg::scenegraph)
asg_verification_deploy_shaders(material_diff)

# E.1 压测：程序化大场景（--count 个独立立方体 draw），验证 deferred 并行录制
# （--threads 0/1/4）的 cpu_submit 加速比。统计需 ASG_BENCH=1。
add_executable(mt_stress
    mt_stress/main.cpp
)
target_link_libraries(mt_stress PRIVATE asg::scenegraph)
asg_verification_deploy_shaders(mt_stress)

# v6 V6.3 M1：资源上行"看得见"的载体（可观测性先行）。定位 = **唯一的数字真源**
# （p99 / 峰值 / 均值只从它出；`C82` 起 B 载体 `model_viewer --stream` 已实测否决并删除）。
# 走 asg 封装（不是直链 DG）⇒ 它测的是"asg 计得对不对"（`RenderEngine::last_upload_ms()`），
# 与 `upload_probe`（直链 DG，测"DG 能不能"）分工互补，缺一不留。
# GL 后端需要隐藏窗口提供 GL context（DG 无"无窗口建 GL 设备"API）⇒ 链接 glfw（同 scene_diff）。
# 用法：upload_stress -m d3d11|d3d12|gl|vk [--stream N] [--frames M] [--warmup W]
#       [--model FILE.gltf] [--asset-tex N] [--release] [--frame-timeline] [--expect k=v,...]
add_executable(upload_stress
    upload_stress/main.cpp
)
target_link_libraries(upload_stress PRIVATE asg::scenegraph glfw)
asg_verification_deploy_shaders(upload_stress)

# 多后端最小验证：对照 DG 官方 Tutorial01，独立于 asg backend 验证 Diligent 在
# D3D11/D3D12/OpenGL/Vulkan 四后端下的程序化三角形绘制链路（用于排查各后端不显示问题）。
# 直接链接 DG 四后端库 + glfw，不走 asg 的 DgContext 封装。
# 用法：gl_minimal [-m d3d11|d3d12|gl|vk]，默认 OpenGL。
add_executable(gl_minimal
    gl_minimal/main.cpp
)
target_link_libraries(gl_minimal PRIVATE glfw)
target_include_directories(gl_minimal PRIVATE ${ASG_DG_INCLUDE_DIR})
if(ASG_DG_TARGETS_AVAILABLE)
    # 总集内：DG 的 target 自带 glslang / SPIRV-Cross / SPIRV-Tools / glew / volk / xxhash / nvapi。
    target_link_libraries(gl_minimal PRIVATE ${ASG_DG_LINK_LIBS})
else()
target_link_libraries(gl_minimal
    PRIVATE
        # 核心引擎（两配置同名）
        "${DILIGENT_LIB_DIR}/DiligentCore.lib"

        # 图形后端：v2.5.6 起不再合并进 DiligentCore.lib，四后端独立产出，须逐个链接。
        # gl_minimal 支持运行时切换后端（-m d3d11/d3d12/gl/vk），故四个全部链接。
        "${DILIGENT_LIB_DIR}/GraphicsEngineD3D11_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineD3D12_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineOpenGL_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineVk_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"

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

        # master 分支需额外链接：volk/xxhash（Vulkan 后端引用）、nvapi64（D3D 后端引用
        # NvAPI，构建时由 FetchContent 拉取，已手动复制进 install lib/DiligentCore）。
        "${DILIGENT_LIB_DIR}/volk.lib"
        "${DILIGENT_LIB_DIR}/xxhash.lib"
        "${DILIGENT_LIB_DIR}/nvapi64.lib"
)
endif()
if(WIN32)
    target_compile_definitions(gl_minimal PRIVATE PLATFORM_WIN32=1)
    # Windows 系统库：Diligent 各后端引用的系统符号（d3d11/dxgi/d3d12/d3dcompiler 等）
    # 由最终链接目标提供（Diligent 静态库自身不携带系统库依赖），与 asg 库一致。
    target_link_libraries(gl_minimal PRIVATE opengl32 gdi32 user32 d3d11 dxgi d3d12 dxguid d3dcompiler)
endif()

# DG 资源数组 / descriptor indexing 支持度**实测探针**：`shader_contract.md` §13.4 把
# "先实测 Diligent 的 descriptor indexing / 资源数组支持度"定为将来任何「很多纹理」路线的
# **唯一入口**（`roadmap_v4.md` §3 MD2「bindless 后置」/ `decisions.md` D82）。
# 与 gl_minimal 同分类：不经 asg 封装、直链 DG 四后端。只测、不改 asg。
# 用法：dg_array_probe -m d3d11|d3d12|gl|vk [--runtime-arrays] [--expect L0=ok,L1=ok,...]
add_executable(dg_array_probe
    dg_array_probe/main.cpp
)
target_link_libraries(dg_array_probe PRIVATE glfw)
target_include_directories(dg_array_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
# 复用 gl_minimal 已配置好的 DG 库清单，避免把 40 行清单抄第二遍（同一 DG install，同一配置）。
get_target_property(_gl_minimal_dg_libs gl_minimal LINK_LIBRARIES)
target_link_libraries(dg_array_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(dg_array_probe PRIVATE PLATFORM_WIN32=1)
endif()

# `ddx / ddy` 导数约定**实测探针**（v6 批次 3 步 2「法线贴图（B 路线）」的**唯一硬前置**，
# 见 `docs/planning/normal_ao.md` §3）。要回答的是**只能实测、不能推断**的一件事：
# HLSL 的 `ddx / ddy` 经 DG 转译到四后端后**符号约定是否一致** —— D3D11/D3D12 直接吃 HLSL，
# VK 走 glslang，**GL 走 glslang→SPIRV-Cross（`ddy` → `dFdy`）**，而 GL 的窗口 y 方向与
# D3D/VK 相反 ⇒ 若转译未做符号补偿，`ddx/ddy` 推出的 TBN 基向量在 GL 上整体反向。
# 与 dg_array_probe / ibl_probe 同分类：不经 asg 封装、直链 DG 四后端。只测、不改 asg。
# 用法：ddx_probe -m d3d11|d3d12|gl|vk [--msaa 4] [--expect P0-ddx-world=ok,P3-ydown=ok,...]
add_executable(ddx_probe
    ddx_probe/main.cpp
)
target_link_libraries(ddx_probe PRIVATE glfw)
target_include_directories(ddx_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(ddx_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(ddx_probe PRIVATE PLATFORM_WIN32=1)
endif()

# MSAA 语义**实测探针**（v6 `V6.4`，见 `docs/planning/msaa.md` §4 的 `P1` / `P2`）。只测、不改 asg：
#   P1   `RGBA8_UNORM_SRGB` 靶上的 MSAA resolve **在哪个空间平均**（线性 / 编码）？四端是否一致？
#        —— 清黑 + 画"左下三角" ⇒ 斜边像素部分覆盖 ⇒ resolve 必出中间值；判据**位置无关**
#           （"非 0/255 像素的均值" vs 阈值 158：sRGB 为凹函数 ⇒ 线性侧恒更高，Jensen 不等式）。
#   P2   多采样**深度靶 + DSV** 四端能否建出，且 MSAA 下深度测试是否生效？
#        —— 同三角形**先近后远**（顺序敏感是判别力所在）⇒ 正常应"全红"。
#   P3   窗口路径（默认 FBO / 交换链后备缓冲）上的 sRGB + MSAA resolve —— 与 P1 同判据，但 resolve
#        目的地是后备缓冲（GL 端即默认 FBO 0）。**只有 `--window` 才跑**（需要真实窗口 + 交换链）。
# 与 ddx_probe / dg_array_probe / ibl_probe 同分类：不经 asg 封装、直链 DG 四后端。
# 用法：
#   msaa_probe -m d3d11|d3d12|gl|vk [--msaa 4] [--expect P1-resolve-linear=ok,...]        # P1 / P2（离屏）
#   msaa_probe --window -m d3d11|d3d12|gl|vk [--msaa 4] [--expect ...] [--hold N]         # P3（窗口路径）
add_executable(msaa_probe
    msaa_probe/main.cpp
)

# 实例化语义探针（v6 `V6.5` 的 `I0` 硬前置，见 `docs/planning/instancing.md` §11）：回答**只能实测**
# 的五件事 —— ① 逐实例元素（`PER_INSTANCE`，两个逐实例槽）+ `DrawIndexed(NumInstances=3)` 四端能否
# 真跑通且像素级正确；② **GL 专项**：同 PSO 连续两次实例化 draw、各自换实例缓冲，第二次是否生效
#    （即 §8.3 那条"GL 不按 draw 重放"的限制**是否也覆盖顶点缓冲** —— 直接决定 GL 旁路的粒度）；
# ③ 带逐实例元素的 PSO 能否用于非实例化绘制；④ 含 / 不含逐实例元素的两种布局可各自建 PSO 并共存
#    （⇒ "逐实例元素属 PSO 维度、不是乘性膨胀"）；⑤ 逐实例元素用**归一化整型**（`VT_UINT8` +
#    `IsNormalized`）传值是否正确。
# 与 ddx_probe / msaa_probe / upload_probe 同分类：不经 asg 封装、直链 DG 四后端。只测、不改 asg。
# 用法：instancing_probe -m d3d11|d3d12|gl|vk [--expect P1-instance-attrs=ok,...]
add_executable(instancing_probe
    instancing_probe/main.cpp
)
target_link_libraries(instancing_probe PRIVATE glfw)
target_include_directories(instancing_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(instancing_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(instancing_probe PRIVATE PLATFORM_WIN32=1)
endif()

# v7 V7.7：glTF 读器 **便携变异 fuzzer**（非 libFuzzer：主用 MSVC，读器无需 GPU）。
# 种子 = 写出器程序化产物；变异只动 `.gltf` JSON。崩溃 ⇒ 进程异常退出 ⇒ ctest 判失败。
# 建议配合 ASAN 构建跑（`-DASG_SANITIZE=address`）；普通构建也能抓解析崩溃。
# 用法：gltf_fuzz [--iterations N] [--dir TMP]
add_executable(gltf_fuzz
    gltf_fuzz/main.cpp
)
target_link_libraries(gltf_fuzz PRIVATE asg::scenegraph)
if(BUILD_TESTING)
    add_test(NAME gltf_fuzz COMMAND gltf_fuzz --iterations 300)
    set_tests_properties(gltf_fuzz PROPERTIES TIMEOUT 300)
endif()

# v7 V7.1：compute shader **语义探针**（`S0` 硬前置）。
# 验 P1（compute PSO + `DispatchCompute` + UAV 读回，四端数值正确）与 P2（同 PSO 连续 dispatch，
# GL 是否不重放 UAV 绑定）。与 ddx_probe / msaa_probe / instancing_probe 同分类：不经 asg 封装、直链 DG。
# 用法：compute_probe -m d3d11|d3d12|gl|vk [--expect P1=ok,P2=ok]
add_executable(compute_probe
    compute_probe/main.cpp
)
target_link_libraries(compute_probe PRIVATE glfw)
target_include_directories(compute_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(compute_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(compute_probe PRIVATE PLATFORM_WIN32=1)
endif()

# v7 `V7.4`：DG **OpenGL per-draw 状态不重放**的最小复现探针（`S0` 硬前置；也是上游 PR 的必需品）。
# 验 P1：同一 PSO 两次 draw、只改 per-draw cbuffer 的 offset —— 第二次是否生效（期望生效）。
# ⚠️ 判据是**方向相反**的：现代三端 `P1=ok`、**GL 预期 `P1=fail`**（复现 bug）⇒ `--expect` 按端分别传。
add_executable(dg_gl_replay_probe
    dg_gl_replay_probe/main.cpp
)
target_link_libraries(dg_gl_replay_probe PRIVATE glfw)
target_include_directories(dg_gl_replay_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(dg_gl_replay_probe PRIVATE ${_gl_minimal_dg_libs})

# v7 `M7`：**mip 专用探针**（只回答"带 mip 的纹理能不能取到第 N 层"）。
# 单独一个可执行的理由：`dg_gl_replay_probe` 已叠 8 代探针，主 shader 源里混着多代声明，
# GL 后端会把 PSO 未声明的资源判为 STATIC 并中止进程 ⇒ P8 在 GL 上跑不到。
add_executable(mip_probe
    mip_probe/main.cpp
)
target_link_libraries(mip_probe PRIVATE glfw)
target_include_directories(mip_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(mip_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(mip_probe PRIVATE PLATFORM_WIN32=1)
endif()
if(WIN32)
    target_compile_definitions(dg_gl_replay_probe PRIVATE PLATFORM_WIN32=1)
endif()
target_link_libraries(msaa_probe PRIVATE glfw)
target_include_directories(msaa_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(msaa_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(msaa_probe PRIVATE PLATFORM_WIN32=1)
endif()

# 资源上行**线程安全 + 成本**实测探针（v6 `V6.3`「多线程资源上行」的 `P0` 硬前置）。
# 要回答的是**只能实测、不能推断**的一件事：`IRenderDevice::CreateBuffer` / `CreateTexture`
# 能否在**多个工作线程**上并发调用？（DG 的接口文档从不承诺线程安全，只保证 deferred context
# 用于「命令录制」）—— 这正是"路线 A（只并行 CPU 侧准备）/ 路线 B（连创建也放到 worker）"的
# 分水岭。四问：
#   P1  并发创建：无崩溃 + 句柄全非空 + 计数相符（IMMUTABLE 与 DEFAULT+初始数据两档分开测）。
#   P2  **真读回**校验并发创建的产物（缓冲逐字节 / 纹理逐像素）—— 只看"没崩"不算过。
#   P3  成本拆分 + 并行加速比：CPU 侧准备（interleave + box-filter mip）vs GPU 侧创建。
#   P4  deferred context 录制上传命令 → immediate 提交 → 读回（GL 无 deferred ⇒ 跳过并说明）。
# ⚠️ 结论边界：P1/P2 只是**下限判据**，不是"DG 线程安全"的证明。
# 与 ddx_probe / msaa_probe / ibl_probe 同分类：不经 asg 封装、直链 DG 四后端。只测、不改 asg。
# 用法：upload_probe -m d3d11|d3d12|gl|vk [--threads 4] [--ops 16] [--speedup-floor 1.5] [--expect ...]
add_executable(upload_probe
    upload_probe/main.cpp
)

# v7 阴影 `S0` 探针（`docs/planning/shadows.md` §10）：可采样深度靶 / 比较采样器 / DSV↔SRV 复用。
add_executable(shadow_probe
    shadow_probe/main.cpp
)
target_link_libraries(shadow_probe PRIVATE glfw)
target_include_directories(shadow_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(shadow_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(shadow_probe PRIVATE PLATFORM_WIN32=1)
endif()

# v7 阴影 `S0` 门禁：三条探针必须全 ok（P1 深度靶无颜色靶 / P2 比较采样 / P3 DSV↔SRV 复用）。
# ⚠️ GL 端暂未纳入：探针脚手架在 Windows 上要"先建 GL 上下文再交给 DG"，
#    这是**探针自身**的窗口时序问题（与阴影机制无关），后续单独修（见 planning/shadows.md §10）。
foreach(_b vk d3d11 d3d12)
    add_test(NAME shadow_probe_${_b} COMMAND shadow_probe -m ${_b})
    set_tests_properties(shadow_probe_${_b} PROPERTIES LABELS "gpu;shadow" TIMEOUT 120)
endforeach()
target_link_libraries(upload_probe PRIVATE glfw)
target_include_directories(upload_probe PRIVATE ${ASG_DG_INCLUDE_DIR})
target_link_libraries(upload_probe PRIVATE ${_gl_minimal_dg_libs})
if(WIN32)
    target_compile_definitions(upload_probe PRIVATE PLATFORM_WIN32=1)
endif()

# ⚠️ DiligentFX **只有 install 产物里有**（库仓的 FetchContent 只拉 DiligentCore）。
#    ⇒ source 模式（clone 即构建）下本探针跳过；它验的是 DG 的 IBL 支持度，
#    而 asg 自 2026-11-08 起 IBL 已自研、不再链接 DiligentFX，故这条门禁在源码模式下无意义。
if(ASG_DG_TARGETS_AVAILABLE)
    set(ASG_DG_HAVE_FX FALSE)
else()
    set(ASG_DG_HAVE_FX TRUE)
endif()
if(NOT ASG_DG_HAVE_FX)
    message(STATUS "跳过 ibl_probe：本次构建没有 DiligentFX（该探针仅 install 模式可用）")
else()

# DiligentFX / IBL 支持度**实跑探针**（v5 G2 收尾，`decisions.md` D89）：
# 把 D89 当时只有"静态源码判定"的两条**未核**变成实测事实：
#   ① cube render target（RESOURCE_DIM_TEX_CUBE + RT + SRV）四端能否创建；
#   ② FX 的 IBL 预计算（BRDF LUT / ComputeIrradianceMap.psh / PrefilterEnvMap.psh）在四端
#      （尤其 GL）能否实跑、且**输出数值正确**（每级都有像素级断言，不是"没崩就算过"）。
# 与 dg_array_probe 同分类：不经 asg 封装、直链 DG 四后端 + DiligentFX。只测、不改 asg。
# 用法：ibl_probe -m d3d11|d3d12|gl|vk [--expect P0-renderer=ok,P1-brdf-lut=ok,...]
add_executable(ibl_probe
    ibl_probe/main.cpp
)
target_link_libraries(ibl_probe PRIVATE glfw)
target_include_directories(ibl_probe PRIVATE
    ${ASG_DG_INCLUDE_DIR}
    ${DILIGENT_INSTALL_DIR}/include/DiligentFX
)
# 复用 gl_minimal 已配置好的 DG 库清单（同一 DG install、同一配置）。
get_target_property(_gl_minimal_dg_libs_for_ibl gl_minimal LINK_LIBRARIES)
target_link_libraries(ibl_probe PRIVATE ${_gl_minimal_dg_libs_for_ibl})
# DiligentFX 静态库：install 布局 lib/DiligentFX/<配置>/，两配置同名（无 d 后缀）。
target_link_libraries(ibl_probe PRIVATE
    "${DILIGENT_INSTALL_DIR}/lib/DiligentFX/$<CONFIG>/DiligentFX.lib"
)
if(WIN32)
    target_compile_definitions(ibl_probe PRIVATE PLATFORM_WIN32=1)
endif()

endif() # ASG_DG_HAVE_FX

# ---------------------------------------------------------------------------
# 集成用例注册（CTest，label = gpu）
#
# 为何注册在这里而非 tests/：这些用例跑的是 scene_diff 这个**工具**，属集成/回归验证；与
# tests/ 的 Catch2 单元测试（零依赖纯逻辑、毫秒级）是两类东西（见 tests/README.md §1）。
# 前置：顶层 CMakeLists 已 include(CTest) → enable_testing() 在**源码根**生效（CMake 官方要求；
# 此前只在 tests/ 调用，靠它恰好是最后一个子目录才碰巧可用）。
#
# 跑法：
#   ctest -C Debug -L gpu     # 只跑本组（GPU 集成与回归）
#   ctest -C Debug -LE gpu    # 跳过本组（只跑单元测试，快）
#   ctest -C Debug            # 全部
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    # 产物落构建目录（工具的输出属临时验证产物，见 AGENTS §7.8）。
    set(_scene_diff_out "${CMAKE_BINARY_DIR}/.ai_scratch/ctest")
    set(_gpu_tests "")

    # ⚠️ 下面这一整块用例（直到 `set_tests_properties(${_asg_will_fail} ...)`）**全部**跑 `scene_diff`，
    # 即**四端像素对拍**这一整类判据（本项目的质量线主干，含 t1/t1mr/alpha/ao/normal/rg/hifi）。
    # 桥出局后 scene_diff 不再依赖数据桥 ⇒ 原先"桥关时整块跳过"的分支已取消。

    # ⚠️ 每条用例都**显式**追加 `--views ${_sd_gate_views}`（严格模式：绕焦点水平环 N 个方位，
    # 每方位各跑一轮完整四端对拍）。**这一个变量 = 全部门禁的视角环单一真源**。
    # 原因：`scene_diff` 的**默认**是简单模式（`--views 1`，只比正面）——那是给人日常迭代看的（快，
    # 配合人眼看落盘 PNG），**不适合当门禁**：单张正面会让**只在特定角度可见**的缺陷假绿（实测代价：
    # GL 不剔除背面 ⇒ 人物头发发黑，正脸看不到、侧面一眼可见，而当时门禁全绿）。
    # ⇒ 门禁强度**不随默认值变化而降低**，在此写死（只此一处）。
    #
    # 环分辨率 **6 → 3**（2026-10-13）：3 个方位 = 0° / 120° / 240°，仍是完整一环，渲染时间**减半**。
    #   取舍依据：① 6 方位的**边际收益递减**；② "只在某个角度可见"的缺陷，**任一非正面方位**即可暴露
    #   —— 两次实测翻车（GL 背面不剔除 ⇒ 头发发黑、GL 侧 T1 多轮偏移）都出现在 view 1..5 的**任意**
    #   侧后视角上，而非某一个特定角度；③ 真正的兜底是**人眼看落盘 PNG**（图名 `_vN` 与日志偏航角一一对应）。
    #   ⚠️ 视角数变少 ⇒ 只可能**变松**、不会假红；但改完仍应跑一次全量 `-L gpu` 确认全绿 + 记录新耗时。
    #   想更强：改回 6（或 4 = 0/90/180/270 的正交四方位）；想更省：改 2（正面 + 背面，仍能抓背面剔除）。
    set(_sd_gate_views 3)

    # 定向排障：手跑 `scene_diff --views ${_sd_gate_views} --view-list i`（i = 第 i 个方位，日志会打偏航角），
    # 或 `--views 1` 只比正面快速确认为哪一类问题。
    macro(gpu_case name)
        add_test(NAME ${name}
                 COMMAND $<TARGET_FILE:scene_diff> ${ARGN} --views ${_sd_gate_views})
        list(APPEND _gpu_tests ${name})
    endmacro()

    # 正例：T1 四端通用 + T2 两轨。每条都含「用户 shader 落地断言」→ "被静默拒绝后回退内置"
    # 无法再蒙混过关（这正是 ⑤ 补上的判据，也是本组有意义的前提）。
    gpu_case(gpu_t1    --scene t1 --out ${_scene_diff_out}/t1)
    gpu_case(gpu_t1_mt --scene t1 --threads 4 --out ${_scene_diff_out}/t1-mt)
    # T1 × **真实 MR 贴图**（2026-09-14，D86）：ToyCar（glTF 带 metallicRoughnessTexture）+ T1 材质
    # → 覆盖 `asg_sample_mr` 的**真贴图路径**（`gpu_t1` 的程序化几何无 MR 贴图，只覆盖白层兜底分支）。
    # 含 GL 端：第三张 array 与 ATTRIB9 折入路径一并纳入四端逐位对拍。
    if(_have_toycar)
        gpu_case(gpu_t1mr --scene t1mr --out ${_scene_diff_out}/t1mr)
    endif()
    gpu_case(gpu_t2a   --scene custom   --backends vk,d3d12 --out ${_scene_diff_out}/t2a)
    gpu_case(gpu_t2b   --scene customvs --backends vk,d3d12 --out ${_scene_diff_out}/t2b)

    # 负例：`--expect rejected` 断言"被契约拒绝"——**未被拒绝即判失败**。
    gpu_case(gpu_neg_typo --scene custom --shader user/_bad_typo.hlsl --backends vk
             --expect rejected --out ${_scene_diff_out}/neg-typo)
    gpu_case(gpu_neg_forbidden --scene custom --shader user/_bad_forbidden.hlsl --backends vk
             --expect rejected --out ${_scene_diff_out}/neg-forbidden)

    # 预期失败：GL 显式拒绝 T2 轨是其**既定行为**（reference/shader_contract.md §8）。用 WILL_FAIL
    # 把它变成断言——若哪天 GL 不再拒绝（或工具不再判失败），本用例报警，提示回来核对口径。
    # v7 `M7`：GL 改走现代路径后**已支持 T2 自定义着色程序** ⇒ 原先「GL 必须拒绝 T2」的期望作废，
    # 本用例改为**正向断言**（GL 与三端一样 active）。
    gpu_case(gpu_gl_accepts_t2 --scene custom --out ${_scene_diff_out}/gl-accepts-t2)

    # v4 F.4 收尾（验证实例，shader_contract.md §13）：自定义 uniform 的 **A/B 双向**断言。
    #   A：改参数 → 副本必须与内置**不同**（证明参数真的送达 shader；四端皆然，含 GL 折入路径）
    gpu_case(gpu_t1_params_set --scene t1 --params 0.8,1,1,1 --expect-replica differ
             --out ${_scene_diff_out}/t1-params-set)
    #   B（元断言）：默认恒等 → 副本必然逐位相同 → `--expect-replica differ` **必须判失败**。
    #   它保证 A 的判据不是空转（否则 differ 检查一旦退化成恒真，A 仍会通过而毫无察觉）。
    gpu_case(gpu_t1_params_identity --scene t1 --expect-replica differ
             --out ${_scene_diff_out}/t1-params-identity)

    # 多光源（v5 G2 收尾）：与 `materials` 同几何，额外挂 2 平行光 + 3 点光 + 2 聚光。
    # 判据 = 四端一致（含 GL 的 LightArray cbuffer 布局）——**若某端 cbuffer 布局漂移，
    # 本用例会立刻报警**（这正是本组用例的价值：布局是"改了不报错、只是画面悄悄不同"的典型）。
    gpu_case(gpu_lights --scene lights --out ${_scene_diff_out}/lights)
    # 「**灯随变换确实生效**」的 A/B 断言（v5 G2 收尾）：主视图的 7 盏灯挂在 `MatrixTransform`
    # 之下，基线版把它们直接挂 View（单位变换）→ 二者**必须不同**；相同即说明收集期把世界矩阵
    # 丢了（灯不再跟随变换）——那种回归只会让四端一致性测试**照过**，必须靠本用例钉住。
    gpu_case(gpu_lights_ab --scene lights --expect-replica differ --out ${_scene_diff_out}/lights-ab)

    # v6 批次 1「半透明 · MASK 档」：程序化的 alpha 棋盘三联对照（见 `scene_diff/main.cpp` 注释）。
    #   - `gpu_alpha_mask`：中块 `MASK` + 阈值 0.5 ⇒ 四端一致 + 画面**有可见孔洞**；
    #   - `gpu_alpha_mask_identity`：中块阈值 0.0 ⇒ 与 OPAQUE 基线**逐位相同**（零扰动判据）；
    #   - `gpu_alpha_mask_cut`：与 OPAQUE 基线比较 ⇒ 必须**不同**（裁剪确实改变了画面）。
    gpu_case(gpu_alpha_mask --scene alphamask --out ${_scene_diff_out}/alpha-mask)
    gpu_case(gpu_alpha_mask_identity --scene alphamask0 --out ${_scene_diff_out}/alpha-mask0)
    gpu_case(gpu_alpha_mask_cut --scene alphamask --expect-replica differ
            --out ${_scene_diff_out}/alpha-mask-cut)
    # 步骤 2（BLEND）：三片半透明叠在背景板前（屏幕上部分重叠 ⇒ 顺序敏感）。
    #   - `gpu_alpha_blend`：alpha 0.5 ⇒ 与 OPAQUE 基线**必须不同**（混合确实生效）；
    #   - `gpu_alpha_blend_identity`：alpha 1.0 ⇒ 与基线**逐位相同**（`src.a=1` 时混合恒等
    #     ⇒ "开了混合但没真半透"不动任何像素，是既有不透明场景零扰动的反证）。
    # ⚠️ 判据边界：四端一致判不了**顺序本身**（顺序错时四端会同错）⇒ 顺序靠本场景的
    #    重叠区在落盘图上肉眼可验；若要机器判需 CPU 侧参考色（记 backlog）。
    gpu_case(gpu_alpha_blend --scene alphablend --out ${_scene_diff_out}/alpha-blend)
    gpu_case(gpu_alpha_blend_identity --scene alphablend1 --out ${_scene_diff_out}/alpha-blend1)
    gpu_case(gpu_alpha_blend_diff --scene alphablend --expect-replica differ
            --out ${_scene_diff_out}/alpha-blend-diff)

    # 步骤 1（遮蔽 / occlusionTexture，v6 批次 3）：三块面板挂**程序化遮蔽贴图**（R = 0 全遮蔽），
    #   基线同几何 / 相机 / 灯光但不挂 ⇒ 两版**必须不同**。
    #   这是唯一能抓住「遮蔽在四端**共同静默失效**」的判据 —— 那种情况下跨端依旧一致、
    #   既有全部场景都会绿（见 docs/planning/normal_ao.md §7 判据 ②）。
    #   `--env-intensity 1`：遮蔽只作用在环境 / 间接光项上，抬高空项占比 ⇒ 判据更稳。
    gpu_case(gpu_ao_diff --scene ao --env-intensity 1 --expect-replica differ
            --out ${_scene_diff_out}/ao-diff)

    # 遮蔽的**真实资产档**（v6 批次 3 步 1）：FlightHelmet（**CC0**，5 材质全带 AO）——
    #   覆盖"遮蔽贴图经 glTF 读入 → 材质字段 → 现代端独立纹理 / GL 端第 4 条 array + ATTRIB11 折入
    #   → PS 乘环境项"的**端到端真实资产路径**（与 `gpu_ao_diff` 分工：那边用程序化 R=0 贴图判
    #   "遮蔽是否生效"，这边判"真实资产四端一致"；两者互补，缺一不可）。
    #   ⚠️ 本档 AO 效果弱于程序化档（FlightHelmet 遮蔽图平均偏亮），故**不加** `--expect-replica differ`
    #      —— 差异量不足以做稳定断言（真实资产做 A/B 需"剥掉遮蔽"的副本，记 backlog）。
    #   资产缺失 ⇒ 跳过并打印原因，不静默变绿。
    set(_asg_ao_asset "${ASG_VERIFICATION_ASSET_DIR}/FlightHelmet/glTF/FlightHelmet.gltf")
    if(EXISTS "${_asg_ao_asset}")
        gpu_case(gpu_ao_asset --scene toycar --model "${_asg_ao_asset}"
                 --out ${_scene_diff_out}/ao-asset)
    else()
        message(STATUS "验证资产缺失 ⇒ 跳过 gpu_ao_asset（${_asg_ao_asset}）")
    endif()

    # 步骤 2（法线 / normalTexture，v6 批次 3）：三块面板挂**程序化法线贴图**（均匀 32° 扰动），
    #   基线同几何 / 相机 / 灯光但不挂 ⇒ 两版**必须不同**。
    #   同 gpu_ao_diff：唯一能抓住「法线扰动在四端**共同静默失效**」的判据（那种情况下跨端依旧
    #   一致、既有全部场景都会绿，见 docs/planning/normal_ao.md §7 判据 ② / §3）。
    #   ⚠️ 本档**同时**是 GL `ddy` 符号约定的回归断言：TBN 走屏幕导数（`B` 路线），GL 若漏了对
    #      `ddy` 取反 ⇒ T/B 反向 ⇒ 扰动镜像 ⇒ 与其余三端**像素不同**（本档自带的四端对拍即判失败，
    #      见 docs/verification/ddx_convention.md）。
    gpu_case(gpu_normal_diff --scene normal --expect-replica differ
            --out ${_scene_diff_out}/normal-diff)

    # v6 `V6.6`「单面剔除」判别用例（2026-10-14）—— 补上 `backlog.md` P2-7 "遗留（可选）" 与
    # `planning/target_format_mapping.md` §3.12 登记的那条缺口：**"剔除确实生效"此前没有判别力**。
    #   场景 = 两块**水平开放面片**（一块正面朝上、一块背面朝上，着色法线都朝上）+ 轨道相机
    #   （仰角恒为正、只绕世界 Y 轴转 ⇒ 三视角都在面片上方）。主场景 `double_sided=false`
    #   （背面那块**必然整块消失**）/ 基线 `double_sided=true` ⇒ 两版**必须不同**，且差值 =
    #   一整块面片的面积。
    #   ⚠️ 为什么不用封闭体：封闭体上"背面被正面挡住"⇒ 剔除前后**逐位相同**、**零判别力**
    #   （2026-09-15 实测教训，`troubleshooting/gl_backend.md` §8.10）。
    #   ⚠️ 为什么它**不可被四端一致性替代**：若剔除在四端**同时**静默失效（`CullMode` 被写回
    #   `NONE` / GL 的 `SV_IsFrontFace` 变体选错 / PSO 变体键丢了 `double_sided` 维度），
    #   四端会一起退回"双面"画面 ⇒ 跨端照旧一致、**一条告警都没有**。本用例是唯一能抓住它的。
    gpu_case(gpu_backface_diff --scene backface --expect-replica differ
            --out ${_scene_diff_out}/backface-diff)
    # **元断言**（同 `gpu_t1_params_identity` 的套路，应登记进 `_asg_will_fail`）：A/B 塌缩成
    # "两侧都双面" ⇒ 二者**必然逐位相同** ⇒ `--expect-replica differ` **必须判失败**。
    # 它保证上面那条不是空转：differ 检查一旦退化成恒真（或 `double_sided` 维度从 PSO 变体键里
    # 掉了 ⇒ 两侧都拿到双面 PSO），本用例会**意外通过**而报警。
    gpu_case(gpu_backface_identity --scene backfacebase --expect-replica differ
            --out ${_scene_diff_out}/backface-identity)

    # v6 `V6.5` 步 2「实例化」（2026-10-16，判据 = planning/instancing.md §7-2/§7-3）——
    #   场景 = 同一份逐实例 `T`/`R`/`S` 的两种落法：主档 = `InstancingNode`（现代三端
    #   `DrawIndexed(NumInstances = N)` **一次提交**画 N 个）× 基线档 = N 个 `MatrixTransform`
    #   （既有通道）⇒ 两侧在同一端内**逐像素 ≤1**（CPU 矩阵式 vs GPU 向量式，浮点次序不同）。
    #   ⚠️ **四端**（步 3 起 GL 也有旁路）：GL 的实例化形态与前三个后端**不同**（顶点不折入 world +
    #      逐实例矩阵整槽 + 惰性 PSO，见 `record_vs_gl_instanced.hlsl`），正是"跨端一致"最需要被检验
    #      的一端；GL 侧同端 replica 对拍从此**有判别力**（不再是恒真档）。
    #   ⚠️ 它**不可**被"四端一致性"替代：若实例化档在四端**同时**静默失效（槽 1 未绑 / 逐实例步进率
    #      丢失 / 合成次序反了 / 逐实例属性没送进 shader），四端会一起错成同一幅画面 ⇒ 跨端照旧一致、
    #      **一条告警都没有**。本用例是唯一能抓住它的判据 —— 逐实例值刻意**逐维互不相同** ⇒
    #      "只画第一个实例 / N 个共用同一矩阵 / 缩放或旋转没生效"必然偏离基线。
    gpu_case(gpu_instancing_diff --scene instanced --backends vk,d3d12,gl
             --expect-draws 1 --out ${_scene_diff_out}/instancing-diff)
    # **元断言**（同 `gpu_t1_params_identity` / `gpu_backface_identity` 的手法，进 `_asg_will_fail`）：
    #   主 / 基线**两侧都是展开档** ⇒ 二者必然逐位相同 ⇒ 配 `--expect-replica differ` **必须判失败**。
    #   它保证上面那条不是空转（match 判据一旦退化成恒真，本用例会意外通过而**报警**）。
    #   `--expect-draws 8` 顺带把展开档的**结构**钉住（8 个 `MatrixTransform` = 8 次提交 ⇒ 与上面那条的
    #   `1` 形成同一场景下"落法不同 ⇒ 提交数不同"的对照）。
    gpu_case(gpu_instancing_diff_meta --scene instancedbase --backends vk,d3d12
             --expect-replica differ --expect-draws 8
             --out ${_scene_diff_out}/instancing-diff-meta)
    # GL 的**跨实现**档：GL 实例化形态与前三个后端不同（顶点不折入 world + 矩阵整槽 + 另一支 VS，
    #   矩阵在 CPU 预乘）⇒ `gl vs vk` 的容差档（`gl_tol`）是"两种实现算出同一幅画面"的判据 ——
    #   它在 GL 侧同端 replica 之外，额外覆盖"GL 的整槽矩阵 + 伴随矩阵法线"这条自家路径。
    gpu_case(gpu_instancing_diff_gl --scene instanced --backends vk,gl
             --out ${_scene_diff_out}/instancing-diff-gl)

    # v7 `M6` 安全带：**嵌套实例化**（父级 = 平移 + 绕 Y 旋转 + 非均匀缩放）。
    #   存在的理由：GL 现在把父级 `world` **烘进实例矩阵**；`M6-b` 要改成走 per-draw cbuffer，
    #   那是**全新路径**。根节点下的 `instanced`（父级=单位阵）对此**毫无判别力** ⇒ 必须单列一条。
    gpu_case(gpu_instancing_nested_gl --scene instanced_nested --backends vk,gl --views 2
             --out ${_scene_diff_out}/instancing-nested-gl)

    # v7 `V7.2`/`M3`「GPU 剔除」—— **四端都走** compute cull + `DrawIndexedIndirect` + SSBO 驱动 VS
    #   （GL 自 `M3` 起也真剔除，见 `docs/planning/gl_unify.md`）。
    #   ⇒ 这里的跨端逐像素对拍是**四端剔除结果一致性**的判据：剔除判据写错（误剔 / 漏剔 /
    #   可见索引错位 / args 没写对）都会让某端偏离基线。
    #   ⚠️ 不开本开关的**同场景回归**由上面的 `gpu_instancing_diff` 覆盖（= 恒等表 + 属性/索引槽路径），两条互补。
    gpu_case(gpu_cull_diff --scene instanced --backends vk,d3d12,gl
             --expect-draws 1 --views 3 --gpu-cull
             --out ${_scene_diff_out}/gpu-cull-diff)

    # v7 `C26`「两张贴图」（2026-10-20）—— §8.3 当年的最小复现场景（两张 quad / 两张不同贴图）。
    #   两层判据：① 场景构建期的**元断言**（必须挂到 2 张不同 Image；否则两个 quad 会被采样成同一张）；
    #            ② 渲染期 `vk vs gl` 逐像素对拍（GL 采样错层 / 纹理数组 slice 错位会暴露）。
    #   ⚠️ 本场景走**数据桥**（OBJ / assimp）⇒ 同时是"桥 → 渲染"整条链路的回归。
    gpu_case(gpu_two_textures --scene two_quad --backends vk,gl --views 2
             --out ${_scene_diff_out}/two-textures)

    # 标准回归：场景 × 线程 0/4（无自定义 shader → 不触发落地断言，纯图像对拍回归）。
    # `toycar` 场景读**默认资产 ToyCar**（D97）⇒ 资产缺失时不注册（避免假红）。
    set(_rg_scenes materials transform grid)
    if(_have_toycar)
        list(APPEND _rg_scenes toycar)
    endif()
    foreach(_scene IN LISTS _rg_scenes)
        foreach(_threads 0 4)
            gpu_case(gpu_rg_${_scene}_t${_threads} --scene ${_scene} --threads ${_threads}
                     --out ${_scene_diff_out}/rg-${_scene}-t${_threads})
    endforeach()
    endforeach()

    # --- v6 `V6.4`（MSAA）**生产路径**判据（2026-10-13）-------------------------------------
    # 与下面 `msaa_probe` 那组（**DG 层**探针：resolve 在哪个空间平均 / 多采样深度靶 / 窗口路径）
    # **分工不同**：这里考的是**生产路径端到端** —— `initialize_offscreen(sample_count=4)` +
    # `render_to_image`：靶与 PSO 采样数同源、resolve 插在 `CopyTexture` 之前、读回正确。
    # ⚠️ **为什么不是 `planning/msaa.md` §6 原文的"半黑白边界 → 中间值落线性侧"**（实测定论）：
    #   ① 生产路径**造不出** 0/255 平台值 —— 清屏色固定 `{0.1,0.15,0.3}` 且天空盒**每帧无条件绘制**
    #      （背景是程序化天空 / HDR），几何都是着色过的立方体；
    #   ② 更根本：**覆盖率 `t` 未知 ⇒ 逐像素不可判别** —— "线性平均"与"编码平均"的取值区间在
    #      `(P_lo,P_hi)` 内重叠（同一 `t` 下线性恒 ≥ 编码，但每个像素的 `t` 我们不知道）。
    #   该色彩空间属性**已由 DG 层探针逐端钉死**（`gpu_msaa_*` 的 `P1-resolve-linear`，同一 DG API）。
    # ⇒ 改为两条**可判定**的判据：**互拍不劣化**（占比上限，沿用跨实现档 2%）+ **"差异非零"指纹**
    #   （占比下限 `--require-cross-over`）。后者成立的理由：4× 档四端采样点布局不同（GL `1/4+3/4`
    #   vs D3D/VK `1/2`，见 `verification/msaa.md` §2）⇒ 边缘取值**结构性不同**；而 1× 档四端
    #   **逐位一致**（`gpu_rg_*` 已证）⇒ 某端 MSAA 若静默未生效（靶/PSO 没按 N× 建、resolve 没执行），
    #   它与另三端的差异会**塌回 ≈0** ⇒ 下限判据当场报警（与既有 `--expect-replica differ` 同类）。
    gpu_case(gpu_msaa_diff_materials --scene materials --msaa 4
             --out ${_scene_diff_out}/msaa-diff-materials)
    if(_have_toycar)
        # ⚠️ `--modern-tol 8`（2026-12-07）：4× MSAA 下 vk vs d3d12 实测有**个别像素**会在
        #    resolve 后差到 6/255（实测 over(3)=0.0001% = 1 个像素）。这不是渲染缺陷 —— 4× 档
        #    四端采样点布局本就不同（`verification/msaa.md` §2），边缘像素落点是结构性的。
        #    严档 tol=3 对 MSAA 接近门槛，属"偶发红"，故该用例单独放宽到 8；1× 档的逐位一致
        #    仍由 `gpu_rg_*` 守住，MSAA 是否真生效仍由 `gpu_msaa_resolve` 的下限指纹守住。
        gpu_case(gpu_msaa_diff_toycar --scene toycar --msaa 4 --modern-tol 8
                 --out ${_scene_diff_out}/msaa-diff-toycar)
    endif()
    # 指纹档用 `--views 1`：该判据与视角无关（采样点布局差异是结构性的），单视角即可，省一半时间。
    # ⚠️ 测得的占比（2026-10-13，1280×720）：materials `0.1341%` / toycar `0.1388%`，门限 0.02%
    #    ⇒ 余量 ≈6.7×；门限若被测得的量级打穿，先怀疑"某端 MSAA 没生效"而不是调门限。
    add_test(NAME gpu_msaa_resolve
             COMMAND $<TARGET_FILE:scene_diff> --scene materials --msaa 4 --views 1
                     --require-cross-over 0.02 --out ${_scene_diff_out}/msaa-resolve)
    list(APPEND _gpu_tests gpu_msaa_resolve)
    # **元断言**（同 `gpu_t1_params_identity` 的套路）：下限判据必须**有牙齿** —— 把下限设成远超实测
    # 差异（`1%` » 实测 `0.1341%`）⇒ **必须判 FAIL**。若哪天判据退化成恒真（或下限被绕过、占比被算成
    # 别的量），本用例会**意外通过**而报警，而不是留一条"看着还在工作"的空判据。
    gpu_case(gpu_msaa_resolve_floor_meta --scene materials --msaa 4 --require-cross-over 1.0
             --out ${_scene_diff_out}/msaa-resolve-floor-meta)


    # 「平铺 UV」（UV 超出 [0,1]）用例 —— ⚠️ **已注销（桥出局，2026-10-12）**。判据与代价**保留**如下，
    # 待找到"带超出 [0,1] UV 的 **glTF** 资产"后恢复（已记 `docs/decisions/backlog.md`）：
    #   本档补的是一条**门禁结构性盲区**：上面所有场景的 UV 都在 [0,1] 内，那里 **CLAMP ≡ REPEAT 恒等**
    #   ⇒「GL 材质阵列采样器写死 CLAMP、而材质是 Repeat」这个不一致**在门禁里不可见**。实测代价：
    #   female02（原入库资产，**头发 UV 达 110** = 平铺头发贴图）在 GL 端整片发黑，六视角 `vk vs gl`
    #   全 FAIL（`maxblob` 1222~3884），而当时门禁全绿。
    #   ⇒ 恢复时**资产必须带超出 [0,1] 的 UV**；否则本用例退化成恒真的摆设。
    # 失效原因：原资产 `female02` 是 `.obj`，库内原生读器只吃 glTF，桥（assimp）已整体摘除。

    # 元断言（**成片度判据的正例**，2026-09-15）：往 `gl` 的读回图中央注入一块 48×48（= 2304 px =
    # 0.25% 全图）的**确定性**差异（每通道 +128，与画面内容无关）⇒ `vk vs gl` **必须判 FAIL**，
    # 且**只应**由 `max_blob` 判据触发（`over(8)` 0.25% « 跨实现档 2% 门限；`max_blob` 0.25% > 0.1%）。
    # 用 `WILL_FAIL` 把"失败"变成断言 —— **若判据哪天退化成恒真（或门限被误放大），本用例会意外通过而报警**。
    # 同一次运行里 `vk vs d3d12/d3d11` 仍 PASS ⇒ 反向证明"失败确实由注入引起"，不是整体崩坏。
    # ⚠️ 本用例的**特异性**依赖"同一场景在无注入时全绿"（`gpu_rg_toycar_*`）—— 若那边也红了，
    #    这里的"失败"可能来自别的原因，须先修那边再看本用例。
    if(_have_toycar)
        gpu_case(gpu_blob_criterion --scene toycar --inject-blob gl:48x48
                 --out ${_scene_diff_out}/blob-positive)
    endif()

    # **高细节压力档（可选，不进仓）**：外部资产路径（如 Khronos DamagedHelmet，2048² 全通道）。
    # 默认不注册；`-DASG_VERIFICATION_HIFI_MODEL=<path>` 后多跑一条（toycar 场景 + 该模型，四端 6 视角）。
    if(ASG_VERIFICATION_HIFI_MODEL)
        if(EXISTS "${ASG_VERIFICATION_HIFI_MODEL}")
            gpu_case(gpu_hifi --scene toycar --model "${ASG_VERIFICATION_HIFI_MODEL}"
                     --out ${_scene_diff_out}/hifi)
        else()
            message(STATUS "ASG_VERIFICATION_HIFI_MODEL 指向的文件不存在 ⇒ 跳过 gpu_hifi：${ASG_VERIFICATION_HIFI_MODEL}")
        endif()
    endif()

    set_tests_properties(${_gpu_tests} PROPERTIES LABELS gpu TIMEOUT 600)

    # v8 `K-2`（`open_issues.md` §1-2）：**多后端同时占卡会互相干扰** ⇒ 整组并行跑偶发红、
    # 单条跑必绿（实测 `gpu_rg_*` 尤其明显：四端 × 多线程，峰值显存/队列压力叠加）。
    # 处置 = 用 CTest 的 `RESOURCE_LOCK` 把本组串行化（同一把锁 = 互斥）。
    # 代价：整组墙钟时间变长（原来并行 ≈600 s）。想吃满卡再开并行用：
    #   cmake -DASG_GPU_TESTS_PARALLEL=ON …
    option(ASG_GPU_TESTS_PARALLEL "Allow GPU verification tests to run in parallel (may flake: GPU contention)" OFF)
    if(NOT ASG_GPU_TESTS_PARALLEL AND _gpu_tests)
        set_tests_properties(${_gpu_tests} PROPERTIES RESOURCE_LOCK asg_gpu_device)
    endif()
    # WILL_FAIL 元断言清单：`gpu_blob_criterion` 依赖 toycar 场景 ⇒ 与资产一起注册/一起设属性
    #（`set_tests_properties` 对不存在的用例名行为不稳，故显式构造清单）。
        # v7 `V7.3`：**绘制顺序门禁** —— 断言「不透明全在透明之前 / 段内 bin 单调 / 同 bin 透明远→近」。
    # 为什么必须专门测：顺序错时**四端会一致地错**（同一份 CPU 排序），像素对拍永远发现不了
    # （`CMakeLists.txt:524` 早已写明这个盲区）。
    # 判定来源：`record_traversal.cpp::dump_draw_order` 的自检输出 `violations=N`
    # （`ASG_DUMP_DRAW_ORDER=1` 时打印；环境变量是因为该函数在库内部，CLI 参数到不了）。
    add_test(NAME gpu_draw_order
             COMMAND ${CMAKE_COMMAND} -E env ASG_DUMP_DRAW_ORDER=1
                     $<TARGET_FILE:scene_diff> --scene alphablend --backends vk --views 1
                     --out ${_scene_diff_out}/draw-order)
    set_tests_properties(gpu_draw_order PROPERTIES
                         LABELS gpu
                         TIMEOUT 120
                         PASS_REGULAR_EXPRESSION "draw-order\\] total=[0-9]+ opaque=[0-9]+ transparent=[0-9]+ violations=0")

    # v7 `V7.3`：**分桶有可见效果**的判据（半透明三盒：混合不可交换 ⇒ 改 bin 画面必变）。
    #   `bins` = 远/中/近 bin 0/5/10；`bins_swap` = 只把**中间**那个改成 bin 20。
    # `compare_files` 在两图**不同**时返回非 0 ⇒ 配 `WILL_FAIL` 即"必须不同"；
    # 若哪天 bin 被静默忽略（两张图相同），本用例会**失败**——这就是它的牙齿。
    add_test(NAME gpu_bins_render_a
             COMMAND $<TARGET_FILE:scene_diff> --scene bins --backends vk --views 1
                     --out ${_scene_diff_out}/bins-a)
    add_test(NAME gpu_bins_render_b
             COMMAND $<TARGET_FILE:scene_diff> --scene bins_swap --backends vk --views 1
                     --out ${_scene_diff_out}/bins-b)
    add_test(NAME gpu_bins_bin_has_effect
             COMMAND ${CMAKE_COMMAND} -E compare_files
                     ${_scene_diff_out}/bins-a/bins_vk.png
                     ${_scene_diff_out}/bins-b/bins_swap_vk.png)
    set_tests_properties(gpu_bins_render_a gpu_bins_render_b gpu_bins_bin_has_effect
                         PROPERTIES LABELS gpu TIMEOUT 120)
    set_tests_properties(gpu_bins_bin_has_effect PROPERTIES
                         WILL_FAIL TRUE
                         DEPENDS "gpu_bins_render_a;gpu_bins_render_b")

    # 分桶场景的四端一致性（应当逐像素一致：排序在 CPU 侧、四端共用）。
    gpu_case(gpu_bins_diff --scene bins --out ${_scene_diff_out}/bins-diff)

    # v7 `V7.5`：**动画确实在动**的判据（Khronos `InterpolationTest`，纯节点 TRS）。
    # 两张图必须不同；若解析/求值/绑定任一环节坏掉（例如动画写进了另一份场景图），
    # 两帧会逐字节相同 ⇒ 本用例失败。这就是它的牙齿。
    # ⚠️ 用 `CMAKE_CURRENT_SOURCE_DIR`（= 本文件所在仓）：`CMAKE_SOURCE_DIR` 是伞仓根 ⇒ 触发 R1；
    # `PROJECT_SOURCE_DIR` 在本子仓有自己的 `project()` 时也不对（会多一层目录）。
    set(_anim_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/InterpolationTest/glTF/InterpolationTest.gltf")
    add_test(NAME gpu_anim_render_t0
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_anim_asset}
                     --backends vk --views 1 --time 0 --out ${_scene_diff_out}/anim-t0)
    add_test(NAME gpu_anim_render_t1
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_anim_asset}
                     --backends vk --views 1 --time 1 --out ${_scene_diff_out}/anim-t1)
    add_test(NAME gpu_anim_moves
             COMMAND ${CMAKE_COMMAND} -E compare_files
                     ${_scene_diff_out}/anim-t0/toycar_vk.png
                     ${_scene_diff_out}/anim-t1/toycar_vk.png)
    set_tests_properties(gpu_anim_render_t0 gpu_anim_render_t1 gpu_anim_moves
                         PROPERTIES LABELS gpu TIMEOUT 120)
    set_tests_properties(gpu_anim_moves PROPERTIES
                         WILL_FAIL TRUE
                         DEPENDS "gpu_anim_render_t0;gpu_anim_render_t1")

    # v7 `V7.5`：**四端一致性** —— 动画求值在 CPU 侧、四端共用同一份节点矩阵
    # ⇒ 同一 `--time` 下四端应当逐像素一致（任何一端不同都说明"求值结果没被四端同等消费"）。
    add_test(NAME gpu_anim_diff
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_anim_asset}
                     --backends vk,d3d12,gl --views 1 --time 1
                     --out ${_scene_diff_out}/anim-diff)
    set_tests_properties(gpu_anim_diff PROPERTIES LABELS gpu TIMEOUT 180)

    # v7 `V7.5`：**蒙皮正确性**两条判据（CesiumMan，19 关节）。
    #   ① 绑定姿态恒等：`--time 0` 下"开蒙皮"必须 ≈ "关蒙皮"（`ASG_NO_SKIN=1`）。
    #      因为绑定姿态下 `M_j = inv(mesh)·joint·IBM = I` ⇒ 任何转置/顺序错都会在这里炸出来。
    #      ⚠️ 判据是**像素差阈值**（实测 max=1），不是逐位相同 —— 所以用 `compare_png.ps1`。
    #   ② 动画确实在变形：`--time 1` 与 `--time 0` 的差异面积必须 > 1%（证明蒙皮作用到了顶点，
    #      而不是只有节点 TRS 在动）。
    set(_skin_asset "${CMAKE_CURRENT_SOURCE_DIR}/assets/CesiumMan/glTF/CesiumMan.gltf")
    add_test(NAME gpu_skin_render_t0
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_skin_asset}
                     --backends vk --views 1 --time 0 --out ${_scene_diff_out}/skin-t0)
    add_test(NAME gpu_skin_render_t0_noskin
             COMMAND ${CMAKE_COMMAND} -E env ASG_NO_SKIN=1
                     $<TARGET_FILE:scene_diff> --scene toycar --model ${_skin_asset}
                     --backends vk --views 1 --time 0 --out ${_scene_diff_out}/skin-t0-off)
    add_test(NAME gpu_skin_render_t1
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_skin_asset}
                     --backends vk --views 1 --time 1 --out ${_scene_diff_out}/skin-t1)
    add_test(NAME gpu_skin_bind_pose
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/skin-t0/toycar_vk.png
                     -B ${_scene_diff_out}/skin-t0-off/toycar_vk.png
                     -MaxDiff 2)
    add_test(NAME gpu_skin_animates
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/skin-t1/toycar_vk.png
                     -B ${_scene_diff_out}/skin-t0/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 1)
    set_tests_properties(gpu_skin_render_t0 gpu_skin_render_t0_noskin gpu_skin_render_t1
                         PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_skin_bind_pose PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_skin_render_t0;gpu_skin_render_t0_noskin")
    set_tests_properties(gpu_skin_animates PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_skin_render_t1;gpu_skin_render_t0")

    # ③ 四端一致性：蒙皮矩阵在 **CPU 侧**算（`skin_matrices`）⇒ 四端必须逐像素一致。
    # 这条能防止"以后有人把矩阵计算挪进 shader"导致的跨端漂移。
    add_test(NAME gpu_skin_diff
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_skin_asset}
                     --backends vk,d3d12,gl --views 1 --time 1
                     --out ${_scene_diff_out}/skin-diff)
    set_tests_properties(gpu_skin_diff PROPERTIES LABELS gpu TIMEOUT 240)

    # ⚠️ **v7 的 unlit / sheen「生效性」门禁已删除**（2026-12-07，`gpu_unlit_*` / `gpu_sheen_*`）。
    #   它们靠 `ASG_UNLIT_ALL` / `ASG_SHEEN_ALL` 这两个**视觉诊断环境变量**造出 A/B 差异，
    #   而那两个变量已于 2026-11-24（`5282ffc`「删除视觉诊断类环境变量」）按"不保留诊断开关"
    #   的决定移除 ⇒ `_on` 与 `_off` 渲染结果**逐位相同**（实测 `max=0 big=0.00%`），
    #   `_changes` 必然红 —— 且空转已久（此后没人跑过 Debug 全量 gpu 组）。
    #   覆盖缺口：`KHR_materials_unlit` / sheen 的**着色分支**暂无独立门禁；四端一致性仍由
    #   `gpu_t1mr`（ToyCar 自带 sheen）间接覆盖。补法见 `docs/decisions/backlog.md` 2026-12-07 条
    #   （建议加 `scene_diff` 的**命令行**开关，而不是恢复环境变量）。

    # v7 阴影 `S5`：**生效性 + 现代端一致**两条判据（`--scene shadow` = 地板 4x4 + 悬空片 1x1 + 斜射有向光）。
    #   ① 开/关必须**明显不同**（影子是一块实面积；若采样没接上，两帧一模一样）。
    #      阈值 0.05% 是按当前机位实测的 0.10% 定的：影子只占画面一小块、但幅度很大（max=172），
    #      **占比小 + 幅度大**是阴影的正常形态，不能按 sheen 那种整屏生效的 1% 来卡。
    #   ② VK / D3D11 两端**必须一致**（`scene_diff` 内部做跨端对拍，非 0 退出即红）。
    # ⚠️ 判据刻意**不**要求"开档逐位稳定"：PCF 核的位置/精度在两端不同（同 MSAA 的教训），
    #    跨端只能走阈值档 —— 这里用默认 `--gl-over`/`modern-tol` 口径即可。
    add_test(NAME gpu_shadow_off
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk --views 1
                     --out ${_scene_diff_out}/shadow-off)
    add_test(NAME gpu_shadow_on
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk --views 1
                     --shadow-map 1024 --out ${_scene_diff_out}/shadow-on)
    add_test(NAME gpu_shadow_changes
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/shadow-off/shadow_vk.png
                     -B ${_scene_diff_out}/shadow-on/shadow_vk.png
                     -MaxDiff 255 -MinBigPct 0.05)
    add_test(NAME gpu_shadow_modern
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk --views 1
                     --shadow-map 1024 --out ${_scene_diff_out}/shadow-modern)
    # GL 与 VK 的跨实现对拍（**阈值档**：GL 走 gl_tol/gl_over 口径）。
    # 锁住"GL 手写比较"这条修复：此前 GL 的影子只有一层浅灰，本用例会红。
    add_test(NAME gpu_shadow_gl
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk,gl --views 1
                     --shadow-map 1024 --out ${_scene_diff_out}/shadow-gl)

    # **GPU 调试标记**（v7 `V7.8` profiler markers）两条判据：
    #   ① 开关必须**零像素影响**（markers 只是命令流里的标签，不该改画面）；
    #   ② 开启时**确实发出了标签** —— 用一次性日志做 `PASS_REGULAR_EXPRESSION`
    #      （本机无 RenderDoc，这是"能不能自动化验证"的替代：路径没执行到就会红）。
    add_test(NAME gpu_markers_off
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk --views 1
                     --shadow-map 1024 --out ${_scene_diff_out}/markers-off)
    add_test(NAME gpu_markers_on
             COMMAND $<TARGET_FILE:scene_diff> --scene shadow --backends vk --views 1
                     --shadow-map 1024 --gpu-markers --out ${_scene_diff_out}/markers-on)
    set_tests_properties(gpu_markers_on PROPERTIES
                         PASS_REGULAR_EXPRESSION "GPU debug labels enabled")
    add_test(NAME gpu_markers_no_pixel_change
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/markers-off/shadow_vk.png
                     -B ${_scene_diff_out}/markers-on/shadow_vk.png
                     -MaxDiff 0)
    set_tests_properties(gpu_markers_off gpu_markers_on PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_markers_no_pixel_change PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_markers_off;gpu_markers_on")

    # **换环境生效性**（`MaterialKey` 含三张 IBL SRV 的判据；见 `decisions/backlog.md` 2026-10-22）。
    # 判据设计：用 `--scene toycar`（天空不可见）⇒ 两次渲染的差异**只能来自材质 IBL**；
    # 若 `MaterialKey` 漏了 IBL SRV，材质的 SRB 复用旧纹理 ⇒ 两张图**逐位相同**。
    # 环境图用仓库内已有的两张贴图（`read_hdr` 走 `stbi_loadf`，PNG 可直接当环境图）。
    set(_env_a "${CMAKE_CURRENT_SOURCE_DIR}/assets/ToyCar/glTF/ToyCar_basecolor.png")
    # ⚠️ 大小写必须与磁盘/索引一致（`Fabric_baseColor.png`）：Windows 上写错也能跑，
    #    Linux / CI 上会直接找不到文件 —— `asset_tracking_audit` 就是为抓这类问题加的。
    set(_env_b "${CMAKE_CURRENT_SOURCE_DIR}/assets/ToyCar/glTF/Fabric_baseColor.png")
    add_test(NAME gpu_env_switch
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk --views 1
                     --env ${_env_a} --env-alt ${_env_b} --env-intensity 1
                     --out ${_scene_diff_out}/env-switch)
    add_test(NAME gpu_env_switch_changes
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/env-switch/toycar_vk.png
                     -B ${_scene_diff_out}/env-switch/toycar_vk_envb.png
                     -MaxDiff 255 -MinBigPct 1)
    # 元断言：把"环境 A vs 环境 A"喂给同一比较器必须判失败（防判据退化）。
    add_test(NAME gpu_env_switch_meta_assert
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/env-switch/toycar_vk.png
                     -B ${_scene_diff_out}/env-switch/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 1)
    # **色调映射**（v7 `V7.10`）三条判据：
    #   ① 开（ACES）与关必须**明显不同**（若开关没接进 PS，两张图逐位相同）；
    #   ② 四端一致（同一段 shader 代码，任何一端不同说明参数没送达）；
    #   ③ 白点生效（Reinhard `w=3` vs `w=8` 必须不同 ⇒ 白点参数真的进了 shader）。
    # 关闭档"逐位零扰动"由 shader 里的**早退分支**保证（同 `asg_shadow_factor` 手法），
    # 判据是 CPU 单测 `[tonemap]` 里那条"None 必须逐位原样返回"。
    add_test(NAME gpu_tonemap_off
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk --views 1
                     --out ${_scene_diff_out}/tonemap-off)
    add_test(NAME gpu_tonemap_aces
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk --views 1
                     --tonemap aces --out ${_scene_diff_out}/tonemap-aces)
    add_test(NAME gpu_tonemap_changes
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/tonemap-off/toycar_vk.png
                     -B ${_scene_diff_out}/tonemap-aces/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 5)
    # **恒等门**（比"白点差异"强得多的判据）：`reinhard` 在 `white_point = 1` 时数学上是
    # **恒等**（`x(1+x/1)/(1+x) = x`）⇒ 它的输出必须与"关闭档"**逐位相同**。
    # 这一条同时证明了两件事：①曲线在 w=1 处确实恒等；②参数通路（cbuffer 读取 / 分支 /
    # `× exposure(=1)`）不扰动任何像素（实测 max=0）。
    add_test(NAME gpu_tonemap_identity
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk --views 1
                     --tonemap reinhard --white-point 1
                     --out ${_scene_diff_out}/tonemap-identity)
    add_test(NAME gpu_tonemap_identity_check
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/tonemap-off/toycar_vk.png
                     -B ${_scene_diff_out}/tonemap-identity/toycar_vk.png
                     -MaxDiff 0)
    set_tests_properties(gpu_tonemap_identity PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_tonemap_identity_check PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_tonemap_off;gpu_tonemap_identity")

    # 白点差异在本场景只有 max≈18~26（低于判据的 64 阈值）⇒ **图像判据测不出白点**，
    # 白点语义改由 CPU 单测保证（[tonemap] 里断言 	one_map(w) == 1 对 w∈{1,3,8} 成立）。
    add_test(NAME gpu_tonemap_reinhard_changes
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/tonemap-off/toycar_vk.png
                     -B ${_scene_diff_out}/tonemap-reinhard3/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 0.5)
    add_test(NAME gpu_tonemap_reinhard3
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk --views 1
                     --tonemap reinhard --white-point 3 --out ${_scene_diff_out}/tonemap-reinhard3)
    add_test(NAME gpu_tonemap_modern
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --backends vk,d3d12,gl --views 1
                     --tonemap aces --out ${_scene_diff_out}/tonemap-modern)
    set_tests_properties(gpu_tonemap_off gpu_tonemap_aces gpu_tonemap_reinhard3
                         gpu_tonemap_modern
                         PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_tonemap_changes PROPERTIES
                         LABELS gpu TIMEOUT 120 DEPENDS "gpu_tonemap_off;gpu_tonemap_aces")
    set_tests_properties(gpu_tonemap_reinhard_changes PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_tonemap_off;gpu_tonemap_reinhard3")

    set_tests_properties(gpu_env_switch PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_env_switch_changes gpu_env_switch_meta_assert PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS gpu_env_switch)
    set_tests_properties(gpu_env_switch_meta_assert PROPERTIES WILL_FAIL TRUE)
    set_tests_properties(gpu_shadow_off gpu_shadow_on gpu_shadow_modern gpu_shadow_gl
                         PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_shadow_changes PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_shadow_off;gpu_shadow_on")

    # **元断言**（防判据退化）：把"关 vs 关"（同一张图）喂给同一个比较器，它**必须判失败**。
    # 若这里反而通过 ⇒ 说明 `gpu_shadow_changes` 恒真（例如阈值被写成 0），那条门禁就失去意义。
    # 同一课来自 `gpu_backface_identity`：判据本身也要有判据。
    add_test(NAME gpu_shadow_meta_assert
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/shadow-off/shadow_vk.png
                     -B ${_scene_diff_out}/shadow-off/shadow_vk.png
                     -MaxDiff 255 -MinBigPct 0.05)
    set_tests_properties(gpu_shadow_meta_assert PROPERTIES
                         LABELS gpu TIMEOUT 120 WILL_FAIL TRUE
                         DEPENDS "gpu_shadow_off")

    # v7 `V7.5` P2：**morph（静态权重，CPU 展开）**的三条判据。
    #   ① 恒等门：权重全 0 的资产（AnimatedMorphCube 缺省 0,0）⇒ 开/关 morph **必须逐位相同**
    #      （实测 max=0，构造性零扰动 —— 因为全 0 时 `apply_morph` 直接返回 nullptr）。
    #   ② 真生效门：SimpleMorph 缺省权重 0.5/0.5 ⇒ 开/关 morph **必须明显不同**。
    #   ③ 四端一致：混合在 CPU 侧做 ⇒ 四端同源。
    set(_morph_zero "${CMAKE_CURRENT_SOURCE_DIR}/assets/AnimatedMorphCube/glTF/AnimatedMorphCube.gltf")
    set(_morph_active "${CMAKE_CURRENT_SOURCE_DIR}/assets/SimpleMorph/glTF/SimpleMorph.gltf")
    add_test(NAME gpu_morph_render_zero_on
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_zero}
                     --backends vk --views 1 --out ${_scene_diff_out}/morph-zero-on)
    add_test(NAME gpu_morph_render_zero_off
             COMMAND ${CMAKE_COMMAND} -E env ASG_NO_MORPH=1
                     $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_zero}
                     --backends vk --views 1 --out ${_scene_diff_out}/morph-zero-off)
    add_test(NAME gpu_morph_identity
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/morph-zero-on/toycar_vk.png
                     -B ${_scene_diff_out}/morph-zero-off/toycar_vk.png
                     -MaxDiff 2)
    add_test(NAME gpu_morph_render_on
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_active}
                     --backends vk --views 1 --out ${_scene_diff_out}/morph-on)
    add_test(NAME gpu_morph_render_off
             COMMAND ${CMAKE_COMMAND} -E env ASG_NO_MORPH=1
                     $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_active}
                     --backends vk --views 1 --out ${_scene_diff_out}/morph-off)
    add_test(NAME gpu_morph_changes
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/morph-on/toycar_vk.png
                     -B ${_scene_diff_out}/morph-off/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 1)
    add_test(NAME gpu_morph_diff
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_active}
                     --backends vk,d3d12,gl --views 1 --out ${_scene_diff_out}/morph-diff)
    set_tests_properties(gpu_morph_render_zero_on gpu_morph_render_zero_off
                         gpu_morph_render_on gpu_morph_render_off
                         PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_morph_identity PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_morph_render_zero_on;gpu_morph_render_zero_off")
    set_tests_properties(gpu_morph_changes PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_morph_render_on;gpu_morph_render_off")
    set_tests_properties(gpu_morph_diff PROPERTIES LABELS gpu TIMEOUT 240)

    # v7 `V7.5` P3b-2：**动态权重**（`weights` 通道）必须真的改变顶点 ——
    # AnimatedMorphCube 的缺省权重是 0/0，只有 `--time` 非 0 时才有非零权重 ⇒
    # 两帧**必须不同**；若"权重写回了但顶点没重传"，两帧会一模一样。
    add_test(NAME gpu_morph_anim_t0
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_zero}
                     --backends vk --views 1 --time 0 --out ${_scene_diff_out}/morph-anim-t0)
    add_test(NAME gpu_morph_anim_t1
             COMMAND $<TARGET_FILE:scene_diff> --scene toycar --model ${_morph_zero}
                     --backends vk --views 1 --time 1 --out ${_scene_diff_out}/morph-anim-t1)
    add_test(NAME gpu_morph_animates
             COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                     -File ${CMAKE_CURRENT_SOURCE_DIR}/compare_png.ps1
                     -A ${_scene_diff_out}/morph-anim-t0/toycar_vk.png
                     -B ${_scene_diff_out}/morph-anim-t1/toycar_vk.png
                     -MaxDiff 255 -MinBigPct 1)
    set_tests_properties(gpu_morph_anim_t0 gpu_morph_anim_t1
                         PROPERTIES LABELS gpu TIMEOUT 180)
    set_tests_properties(gpu_morph_animates PROPERTIES
                         LABELS gpu TIMEOUT 120
                         DEPENDS "gpu_morph_anim_t0;gpu_morph_anim_t1")

set(_asg_will_fail gpu_t1_params_identity gpu_msaa_resolve_floor_meta
                       gpu_backface_identity gpu_instancing_diff_meta)
    if(_have_toycar)
        list(APPEND _asg_will_fail gpu_blob_criterion)
    endif()
    set_tests_properties(${_asg_will_fail} PROPERTIES WILL_FAIL TRUE)

    # --- DG 资源数组 / descriptor indexing 支持度：把**实测能力表**固化成断言 ---------
    # 数据来源与判读见 docs/verification/dg_resource_arrays.md（2026-09-11，四后端 × 5 量级）。
    # 量级：L0 单纹理（对照，四端必须 ok）/ L1 定长数组+均匀索引 / L2 逐像素索引 /
    #       L2n +NonUniformResourceIndex（真 descriptor indexing 语义）/ L3 运行时尺寸（无界）数组。
    # 每条都带 `--expect`：若将来 DG 升级或后端行为变化（例如 VK 的 glslang 补上
    # NonUniformResourceIndex、或运行时尺寸数组真能建出 SRB），这些用例会**主动报警**，
    # 提示回来复核 roadmap_v4.md MD2 的「bindless 后置」结论。这是本组用例的长期价值所在。
    add_test(NAME gpu_dgarrays_d3d11
             COMMAND $<TARGET_FILE:dg_array_probe> -m d3d11
                     --expect L0-single=ok,L1-static-uniform=fail,L2-static-perpixel=fail,L2n-static-nonuniform=fail,L3-runtime-sized=fail)
    add_test(NAME gpu_dgarrays_d3d12
             COMMAND $<TARGET_FILE:dg_array_probe> -m d3d12
                     --expect L0-single=ok,L1-static-uniform=ok,L2-static-perpixel=ok,L2n-static-nonuniform=ok,L3-runtime-sized=fail)
    add_test(NAME gpu_dgarrays_vk
             COMMAND $<TARGET_FILE:dg_array_probe> -m vk
                     --expect L0-single=ok,L1-static-uniform=ok,L2-static-perpixel=ok,L2n-static-nonuniform=fail,L3-runtime-sized=fail)
    # 对照：显式请求 ShaderResourceRuntimeArrays（DG 的 VK 工厂只在看到该特性时才启用
    # VK_EXT_descriptor_indexing）。断言"opt-in 只改设备能力、不改这五级结果"，
    # 以免将来误以为"开了 opt-in 就能用"。
    add_test(NAME gpu_dgarrays_vk_runtime_arrays
             COMMAND $<TARGET_FILE:dg_array_probe> -m vk --runtime-arrays
                     --expect L0-single=ok,L1-static-uniform=ok,L2-static-perpixel=ok,L2n-static-nonuniform=fail,L3-runtime-sized=fail)
    add_test(NAME gpu_dgarrays_gl
             COMMAND $<TARGET_FILE:dg_array_probe> -m gl
                     --expect L0-single=ok,L1-static-uniform=ok,L2-static-perpixel=fail,L2n-static-nonuniform=fail,L3-runtime-sized=fail)

    set_tests_properties(gpu_dgarrays_d3d11 gpu_dgarrays_d3d12 gpu_dgarrays_vk
                         gpu_dgarrays_vk_runtime_arrays gpu_dgarrays_gl
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- DG per-draw 状态**重放**（v7 `V7.4` 的 `S0` 探针，2026-10-19）---------------------
    # 背景：`gl_backend.md` §8.3 长期记着"DG 的 GL 后端不按 draw 重放 per-draw 状态"，
    #   asg 因此把逐实例矩阵折进顶点属性（烧掉 3 个属性槽）。本探针把该结论**逐项实测**：
    #     P1 同 PSO、只改 per-draw cbuffer offset；P2 切换 PSO；P3 换绑纹理（两个 SRB）。
    # ⚠️ **实测结论（四端全 ok）**：这三项在 **GL 上也都正常** ⇒ 旧结论对**graphics 路径不成立**
    #   （compute 的 UAV 换绑仍异常，见 `compute_probe` 的 P2）。
    #   这些用例的价值 = **把这个事实钉住**：哪天某端退化成"不重放"，这里会主动报警。
    foreach(_replay_backend d3d11 d3d12 gl vk)
        add_test(NAME gpu_dg_replay_${_replay_backend}
                 COMMAND $<TARGET_FILE:dg_gl_replay_probe> -m ${_replay_backend}
                         --expect P1=ok,P2=ok,P3=ok,P4=ok)
    endforeach()
    set_tests_properties(gpu_dg_replay_d3d11 gpu_dg_replay_d3d12 gpu_dg_replay_gl gpu_dg_replay_vk
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- DiligentFX IBL 四端**实跑**（v5 G2 收尾，`decisions.md` **D89**）---------
    # 数据来源与判读见 docs/verification/diligentfx_ibl.md（2026-09-14：四端 6/6）。
    # 这组用例是 D89 的**地基断言**：D89 决定"接入 FX 用其 IBL"时只有静态源码判定，
    # 实测把两条未核（cube RT 四端支持度 / FX 预计算在 GL 能否跑）钉成了事实。
    # 每条都带 `--expect`：DG/FX 升级、驱动变化、GL 后端行为漂移都会**主动报警**，
    # 提示回来复核"FX 能否作为 IBL 依赖"这个前提（而不是等主线接入后才发现）。
    if(ASG_DG_HAVE_FX)
    foreach(_ibl_backend d3d11 d3d12 gl vk)
        add_test(NAME gpu_ibl_${_ibl_backend}
                 COMMAND $<TARGET_FILE:ibl_probe> -m ${_ibl_backend}
                         --expect P0-renderer=ok,P1-brdf-lut=ok,P2-cube-rt=ok,P3-precompute=ok,P4-irradiance=ok,P5-prefilter=ok)
    endforeach()
    set_tests_properties(gpu_ibl_d3d11 gpu_ibl_d3d12 gpu_ibl_gl gpu_ibl_vk
                         PROPERTIES LABELS gpu TIMEOUT 300)
    endif()

    # --- `ddx / ddy` 导数约定：把**实测事实表**固化成断言 -----------------------------
    # 数据来源与判读见 docs/verification/ddx_convention.md（2026-10-12，四后端）。
    # 事实（v6 批次 3 步 2「法线贴图（B 路线）」的硬前置，`planning/normal_ao.md` §3）：
    #   D3D11 / D3D12 / Vulkan 的 `ddy` = 沿屏幕 y **向下**（HLSL 语义）；
    #   **OpenGL 的 `ddy` 整体取反**（DG 的 GL 后端（glslang→SPIRV-Cross）把 `ddy` 译成 `dFdy`，
    #   而 GL 窗口 y 向上、DG 侧 `NDC.YtoVScale` 也是 +0.5 而非 −0.5）⇒ 由 `ddx/ddy` 推出的
    #   T / B 两个基向量在 GL 上**同时反向**（切线空间扰动镜像）。
    #   ⇒ 步 2 落 TBN 时 **GL 变体必须对 `ddy` 取反**（见 normal_ao.md §3 的处置）。
    #   MSAA 4× 与 1× 在四端**逐值一致**（P5）⇒ 将来上 MSAA（V6.4）不影响该结论。
    # 这组用例的长期价值：DG 升级 / 转译器更换 / GL 后端补上符号补偿，都会**主动报警**，
    # 提示回来复核"GL 是否需要取反"这个前提（而不是等法线贴图在 GL 上镜像了才发现）。
    set(_ddx_ydown_expect "P0-ddx-world=ok,P1-duvdx=ok,P2-tbn-orthonormal=ok,P3-ydown=ok,P4-yup=fail")
    set(_ddx_yup_expect   "P0-ddx-world=ok,P1-duvdx=ok,P2-tbn-orthonormal=ok,P3-ydown=fail,P4-yup=ok")
    foreach(_ddx_backend d3d11 d3d12 vk)
        add_test(NAME gpu_ddx_${_ddx_backend}
                 COMMAND $<TARGET_FILE:ddx_probe> -m ${_ddx_backend} --expect ${_ddx_ydown_expect})
    endforeach()
    add_test(NAME gpu_ddx_gl
             COMMAND $<TARGET_FILE:ddx_probe> -m gl --expect ${_ddx_yup_expect})
    set_tests_properties(gpu_ddx_d3d11 gpu_ddx_d3d12 gpu_ddx_vk gpu_ddx_gl
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # MSAA 4× 与非 MSAA 逐值一致（GL 是 §3 明确点名要测的那一端；VK 顺带作为现代端对照）。
    add_test(NAME gpu_ddx_gl_msaa4
             COMMAND $<TARGET_FILE:ddx_probe> -m gl --msaa 4
                     --expect ${_ddx_yup_expect},P5-msaa4-identical=ok)
    add_test(NAME gpu_ddx_vk_msaa4
             COMMAND $<TARGET_FILE:ddx_probe> -m vk --msaa 4
                     --expect ${_ddx_ydown_expect},P5-msaa4-identical=ok)
    set_tests_properties(gpu_ddx_gl_msaa4 gpu_ddx_vk_msaa4
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- MSAA 语义：把**实测事实表**固化成断言（v6 `V6.4`，见 `docs/planning/msaa.md` §4） -------
    # 事实（2026-10-13 实测，四后端，msaa=4）：
    #   P1  `RGBA8_UNORM_SRGB` 靶上的 MSAA resolve **四端都在线性空间**（D3D11/D3D12/VK 一致：中间值
    #       全为 188 共 128 个；GL 均值 181）⇒ `P1-resolve-linear=ok` + `P1-resolve-encoded=fail`。
    #       ⚠️ **但 GL 的 MSAA 采样点布局与 D3D/VK 不同**：GL 出 1/4 与 3/4 两种覆盖率（137 / 225 各
    #       64 个），D3D/VK 全是 1/2 覆盖率（188 共 128 个）⇒ MSAA 档的四端像素差异是**结构性**的，
    #       **逐像素 max=0 不可能**，只能走"超限占比"阈值（这也是 `M2`/判据设计的关键输入）。
    #   P2  多采样深度靶 + DSV 四端**均能创建**，且 MSAA 下深度测试**正确生效**（先近后远 ⇒ 全红）。
    #   P4  读回口径：`1×` 直渲 vs `4×` resolve 后读回，**非边缘区域逐位相同**（差异只在几何边缘
    #       ~2 px 带内 + 占比 ≤ 2%）⇒ 上 MSAA **不需要重建**既有对拍基线（`P4-interior-identical`）。
    # 这组用例的长期价值：任一端若把 resolve 挪到编码空间（或 GL 的 `FRAMEBUFFER_SRGB` 失效）、
    # 或某端不再支持多采样深度靶、或 resolve 开始污染内部像素，都会**主动报警**
    # （而不是等到画面发灰/穿插/对拍基线莫名其妙红了才发现）。
    set(_msaa_expect "P1-intermediate-pixels=ok,P1-resolve-linear=ok,P1-resolve-encoded=fail,P2-base-occlusion=ok,P2-msaa-depth-create=ok,P2-msaa-depth-occlusion=ok,P4-interior-identical=ok,P4-edge-only=ok")
    foreach(_msaa_backend d3d11 d3d12 gl vk)
        add_test(NAME gpu_msaa_${_msaa_backend}
                 COMMAND $<TARGET_FILE:msaa_probe> -m ${_msaa_backend} --msaa 4
                         --expect ${_msaa_expect})
    endforeach()
    set_tests_properties(gpu_msaa_d3d11 gpu_msaa_d3d12 gpu_msaa_gl gpu_msaa_vk
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- 实例化：把**实测事实表**固化成断言（v6 `V6.5` 的 `I0` 硬前置，2026-10-16 四后端）-----
    # 数据与判读见 docs/verification/instancing.md；设计见 planning/instancing.md §11。
    # 事实（四端**全绿**）：
    #   P1  逐实例元素（两个 `PER_INSTANCE` 槽）+ `DrawIndexed(NumInstances=3)` ⇒ 四端**像素级正确**
    #       （每色恰 256 px = 16×16 整数块，x 重心 15.5 / 31.5 / 47.5 ⇒ 位置也对）。
    #   P2  ⭐ **同 PSO 连续两次实例化 draw、各自换实例缓冲，四端都按 draw 生效** —— **含 GL**。
    #       即 `troubleshooting/gl_backend.md` §8.3 那条"GL 不按 draw 重放"的限制**不含顶点缓冲**
    #       ⇒ GL 旁路的粒度**不必**退化成"每 draw 一个 PSO"（本条最有价值的结论）。
    #   P3  带逐实例元素的 PSO 用于 `NumInstances=1` 同样正确 ⇒ 实例化与非实例化几何可共享同一 PSO。
    #   P4  含 / 不含逐实例元素的两种 InputLayout 可各自建 PSO 并共存 ⇒ "逐实例元素属 PSO 维度"
    #       （换布局只是**多一份** PSO，不随实例数增长）。
    #   P5  逐实例色用 `VT_UINT8` + `IsNormalized`（R8G8B8A8_UNORM 语义）传值正确 ⇒ 规范允许的
    #       ROTATION 紧凑整型形态（BYTE / SHORT normalized）四端可用。
    # 长期价值：任一端丢掉逐实例元素、GL 的缓冲重放行为变化、归一化整型属性被错解释，
    # 都会主动报警（而不是等实例化绘制在某一端悄悄画错才发现）。
    #   P7  16 个输入属性**顶格**（GL 上限）+ 逐实例**矩阵整槽**（3 × float4）建 PSO 并正确绘制
    #       —— v6 `V6.5` **步 3** 的硬前置：GL 无 per-draw uniform 通道、属性只剩 3 个余量 ⇒
    #       GL 端唯一可行形态 = "CPU 预乘 `parent·T·R·S` 后按 3 个 float4 整槽传下来"（§6 / §7 未测项）。
    #   P8  **非归一化** `VT_UINT8`（HLSL `uint4`）逐实例属性四端正确 ⇒ v7 `V7.5` 蒙皮
    #       `JOINTS_0` 的格式定案依据（此前唯一先例是 normalized 档，整型输入路径未验证）。
    set(_instancing_expect "P1-instance-attrs=ok,P2-instance-rebind=ok,P3-instanced-pso-noninstanced=ok,P4-dual-layout-pso=ok,P5-normalized-instance-attr=ok,P7-matrix-slot-16-attrs=ok,P8-non-normalized-uint-attr=ok")
    foreach(_inst_backend d3d11 d3d12 gl vk)
        add_test(NAME gpu_instancing_${_inst_backend}
                 COMMAND $<TARGET_FILE:instancing_probe> -m ${_inst_backend} --expect ${_instancing_expect})
    endforeach()
    set_tests_properties(gpu_instancing_d3d11 gpu_instancing_d3d12 gpu_instancing_gl gpu_instancing_vk
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- MSAA 语义（P3，窗口路径）：默认 FBO / 交换链后备缓冲上的 sRGB resolve -------------------
    # 事实（2026-10-13 实测，四后端，msaa=4）：窗口路径 resolve 到后备缓冲**同样是线性空间**，
    #   与离屏（P1）结论一致（D3D11/D3D12/VK 中间值全为 188；GL 均值 182，覆盖率谱同 P1）。
    #   ⇒ DG 自认的"默认 FBO 的 sRGB 控制坏区"（issue #124）在这条路径上**未**表现为色彩空间错。
    # ⚠️ 探针为此暴露的两条硬约束（生产实现必须照做，见 docs/planning/msaa.md §5）：
    #   ① D3D 的交换链图像**本身不是 sRGB**（sRGB 只在 RTV 视图上）⇒ 多采样颜色靶必须建 **typeless**
    #      + 显式 sRGB RTV 视图，且 resolve 时必须**显式指定 sRGB 格式**（否则 DG 退化为按 UNORM
    #      解析 ⇒ 编码空间平均 ⇒ 中间值变 128）；VK / GL 的交换链图像本就是 sRGB，无需 typeless。
    #   ② 读回 staging 的格式必须与后备缓冲**纹理**格式一致（D3D = `RGBA8_UNORM`，GL / VK = SRGB）。
    # 这组用例的长期价值：DG 若改动默认 FBO 的 sRGB 处理、或某端交换链图像格式变化，会**主动报警**。
    #
    # 同一条用例的**第二重断言 = `P4-window-*`（窗口路径的读回口径）**：`1×` 直渲读回 vs `N×`
    #   resolve 后读回 ⇒ **非边缘逐位相同** + 占比 ≤ 2%（与离屏 `P4` 同判据、同几何）。
    #   与离屏 `P4` 的唯一区别是 **resolve 目的地**：离屏 → 普通纹理；窗口 → **交换链后备缓冲**
    #   （即上面那条"DG 自认坏区"的路）。**复用 `P3` 已有的 1× 读回 + 同一次开窗运行**，
    #   ⇒ **零额外渲染开销**、**不新增门禁用例**（只加固既有 4 条 `*_window` 的 `--expect`）。
    #   长期价值：某端在后备缓冲这条路上多做一次 sRGB 编码、或 resolve 开始污染内部像素
    #   （= 对拍基线口径被打破），会**主动报警**，而不是等窗口里画面发灰才发现。
    set(_msaa_window_expect
        "P3-window-base=ok,P3-window-intermediate-pixels=ok,P3-window-resolve-linear=ok,P3-window-resolve-encoded=fail,P4-window-interior-identical=ok,P4-window-edge-only=ok")
    foreach(_msaa_backend d3d11 d3d12 gl vk)
        add_test(NAME gpu_msaa_${_msaa_backend}_window
                 COMMAND $<TARGET_FILE:msaa_probe> --window -m ${_msaa_backend} --msaa 4
                         --expect ${_msaa_window_expect})
    endforeach()
    set_tests_properties(gpu_msaa_d3d11_window gpu_msaa_d3d12_window gpu_msaa_gl_window gpu_msaa_vk_window
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # --- 资源上行（线程安全 / 成本）：v6 `V6.3` 的 `P0` 硬前置 -----------------------------
    # 数据来源与判读见 docs/verification/upload_probe.md（2026-10-13，四后端）。
    # 事实：
    #   P1/P2  D3D11 / D3D12 / Vulkan：**并发创建可行** —— IMMUTABLE 与 DEFAULT+初始数据两档，
    #          4 线程 × 16 op，句柄 64/64 且读回内容逐字节/逐像素正确 ⇒ 路线 B（连资源创建也放
    #          worker）在这三端**有实测依据**（⚠️ 这是**下限判据**：没崩不等于 DG 线程安全的证明）。
    #          ⚠️ **OpenGL 结构性不可行**：GL 的 context 只对"使它 current 的线程"有效 ⇒ 工作线程
    #          创建 GL 对象无效，DG 断言 `Failed to initialize GL object`（实测）⇒ GL **只走
    #          路线 A**。探针在 GL 上**跳过** B 档并打印原因 ⇒ GL 的 `--expect` **不含**
    #          P1/P2/P3-B/P4 四键（"缺失即跳过并打印原因"，与资产缺失同约定）。
    #   P3     同工作量三档的加速比：路线 A（准备并行 / 创建串行）实测 **1.28~2.64x**（下限 1.2）；
    #          路线 B（准备 + 创建都并行）实测 **1.75~3.68x**（下限 1.5）。
    #          ⚠️ 门限按**实测跨批次方差**定：D3D12 的路线 A 在 1.35/1.48/1.62 之间抖过 ⇒ 单一
    #          1.5 门限会把判据变成随机红绿，故两条路线分设门限（`--speedup-floor[-a]`）。
    #          ⚠️ D3D12 是路线 A 收益最小的一端（其资源创建本身占串行总时间 ~60%，且**不被**
    #          路线 A 并行化）⇒ 选路线时不能只看 CPU 侧占比。
    #   P4     deferred context 录制上传命令 → immediate 提交 → 读回正确（三端）。两个实测踩坑：
    #          deferred context 必须先 `Begin(0)`（不调则 VK 断言 "Queue type is UNKNOWN"）；
    #          staging 缓冲只能 `MAP_FLAG_NONE`（`MAP_FLAG_DISCARD` 被 D3D11 断言拒绝）。
    # 长期价值：DG 若在某端把资源创建改成依赖 context / 全局锁，或 GL 的 context 语义变化，
    # 这组用例会**主动报警**（而不是等 V6.3 落地后偶尔崩一次才发现）。
    set(_upload_expect
        "P1-serial-baseline=ok,P2-serial-content=ok,P1-concurrent-create=ok,P2-content-intact=ok,P3-routeA-speedup=ok,P3-routeB-speedup=ok,P4-deferred-upload=ok,P9-vb-updatebuffer=ok")
    foreach(_up_backend d3d11 d3d12 vk)
        add_test(NAME gpu_upload_${_up_backend}
                 COMMAND $<TARGET_FILE:upload_probe> -m ${_up_backend} --expect ${_upload_expect})
    endforeach()
    add_test(NAME gpu_upload_gl
             COMMAND $<TARGET_FILE:upload_probe> -m gl
                     --expect "P1-serial-baseline=ok,P2-serial-content=ok,P3-routeA-speedup=ok,P9-vb-updatebuffer=ok")
    set_tests_properties(gpu_upload_d3d11 gpu_upload_d3d12 gpu_upload_vk gpu_upload_gl
                         PROPERTIES LABELS gpu TIMEOUT 300)

    # **元断言**（同 `gpu_msaa_resolve_floor_meta` / `gpu_t1_params_identity` 的套路）：加速比门限
    # 必须**有牙齿** —— 把两条下限都设成远超实测（100x）⇒ `--expect` 必然不符 ⇒ **必须判失败**。
    # 若判据哪天退化成恒真（或"加速比"被算成别的量），本用例会**意外通过**而报警，而不是留一条
    # 看着还在工作的空判据。
    add_test(NAME gpu_upload_floor_meta
             COMMAND $<TARGET_FILE:upload_probe> -m d3d11 --speedup-floor 100 --speedup-floor-a 100
                     --expect "P3-routeA-speedup=ok,P3-routeB-speedup=ok")
    set_tests_properties(gpu_upload_floor_meta
                         PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)

    # v6 V6.3 M1（可观测性先行）：`upload_stress` 的**构造性**判据 —— `--stream 0`（不注入新资产）
    # 时预热后每帧 `upload_ms` 必须**恒 0**（没有新资产就没有上行）。这一条同时钉住两件事：
    #   ① 计时口径没串台（命中缓存不该被计成上行）；
    #   ② 新增的计时**没有引入帧间状态泄漏**（上一帧的累加值不许漏到下一帧）。
    # 帧数刻意小（60 帧 + 10 预热）：本用例判的是**口径**而非性能 ⇒ 跑多了只浪费时间。
    # 四端都跑：GL 走的是**另一条**缓存实现（geometry_cache / texture_array），必须单独覆盖。
    foreach(_us_backend d3d12 vk gl)
        add_test(NAME gpu_upload_stress_${_us_backend}
                 COMMAND $<TARGET_FILE:upload_stress> -m ${_us_backend} --stream 0 --frames 60 --warmup 10
                         --expect "clean=ok,zero-perturb=ok")
        set_tests_properties(gpu_upload_stress_${_us_backend} PROPERTIES LABELS gpu TIMEOUT 300)
    endforeach()

    # **元断言**（同 `gpu_upload_floor_meta` / `gpu_msaa_resolve_floor_meta` 的套路）：`zero-perturb`
    # 必须**有牙齿** —— `--stream 1`（确实在注入）时这条判据**本身不成立**，故必须判失败。
    # 若哪天它退化成恒真（或"注入"被静默丢掉），本用例会**意外通过**而报警，而不是留一条看着
    # 还在工作的空判据。⚠️ 它同时是"注入确实发生了"的反证：若注入完全失效，`upload_ms` 恒 0 ⇒
    # `zero-perturb` 会意外**通过** ⇒ 本用例红。
    add_test(NAME gpu_upload_stress_meta
             COMMAND $<TARGET_FILE:upload_stress> -m vk --stream 1 --frames 20 --warmup 5
                     --expect "zero-perturb=ok")
    set_tests_properties(gpu_upload_stress_meta PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)

    # v6 V6.3 M2（生命周期契约）：`upload_stress --release` 的**上游 release 模式**（悬垂用例）——
    # 每帧渲染后把注入资产的上游引用丢掉（缓存成为唯一持有者），并抽查"渲染后几何引用计数严格
    # 增大" = 缓存确实持源对象强引用。缓存只存裸指针时这一条必红 ⇒ 保活被**机器判**。
    # 四端都跑：GL 走 `geometry_cache` + `texture_array`，现代三端走 `geometry_cache_modern` +
    # `texture_cache` —— 两套缓存实现各自的保活都要被覆盖（单跑一端会漏掉另一半）。
    # ⚠️ **d3d12 不注册**（2026-12-07，与 `budget` / `prep` 两组的处置一致）：`--stream 2` 每帧注入
    #    新贴图会撞 D3D12 的 GPU 可见 sampler 描述符堆
    #    （`Failed to allocate N GPU-visible Sampler descriptor(s)`），这是**已登记的既有缺陷**
    #    （`backlog.md` 2026-10-14「D3D12 GPU 可见 sampler 描述符堆会被新材质组合吃光」），
    #    与保活判据无关 —— 留一条常年红的用例只会掩盖真回归。
    foreach(_us_backend vk gl)
        add_test(NAME gpu_upload_stress_release_${_us_backend}
                 COMMAND $<TARGET_FILE:upload_stress> -m ${_us_backend} --stream 2 --frames 40 --warmup 5
                         --release --expect "clean=ok,keepalive=ok")
        set_tests_properties(gpu_upload_stress_release_${_us_backend} PROPERTIES LABELS gpu TIMEOUT 300)
    endforeach()

    # **元断言**：`keepalive` 必须**有牙齿** —— 不带 `--release` 时这条判据本身不成立（没有上游
    # 释放这回事）⇒ 必须判失败。若哪天它退化成恒真，本用例会**意外通过**而报警。
    add_test(NAME gpu_upload_stress_release_meta
             COMMAND $<TARGET_FILE:upload_stress> -m vk --stream 2 --frames 10 --warmup 2
                     --expect "keepalive=ok")
    set_tests_properties(gpu_upload_stress_release_meta PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)

    # v6 V6.3 M3a（**收益判据**）：`--prep-bench` 顺序跑两次自身（串行档 / 自动并行档），比较
    # `upload_ms`。⚠️ 本组与上面所有 `upload_stress` 用例**性质不同**：那些是"构造性"判据
    #（零扰动 / 保活 —— 错了就是错了），本组是**性能判据** —— 判"并行档确实更快"。
    #
    # 口径（为什么两端取不同的统计量）：
    #   - 现代三端（d3d11 / vk）取 **p50**：每帧都在准备新贴图 ⇒ 帧帧有上行，p50 是稳定量。
    #     实测 run-to-run 抖动 ±3%；而 **p99 不可用** —— 它在串行档自己就从 1.7 跳到 8.9 ms
    #     （5 倍噪声，见 `docs/planning/mt_upload.md` §5.3 判据 `4` 的实测定标）。
    #   - GL 端取 **peak**：它走 `TextureBank`，只在 dirty 时重建**整个** array ⇒ 绝大多数帧
    #     `upload_ms ≈ 0`（实测 p50 恒 1.7 ms、比值 0.80x = 完全无意义），收益全压在重建那一帧。
    #
    # 阈值 1.15 = **保守下限**，实测：d3d11 1.54~1.63x / vk 1.36~1.64x / gl(peak) 1.31~1.60x。
    # ⚠️ d3d12 **不注册**：注入 ≥4 张新贴图会撞 D3D12 的 GPU 可见 sampler 描述符堆
    #   （`Failed to allocate 8 GPU-visible Sampler descriptor(s)`）—— 既有缺陷，且它挡的正是
    #   "d3d12 上量收益"这件事，见 `backlog.md`「D3D12 sampler 描述符堆」。
    # ⚠️ GL 的 peak 实测在 403~488 ms 之间摆动（比 p50 粗一档）⇒ 落地后**确实偶发红**（2026-10-14
    #   实测 4 次里 1 次 0.961x）⇒ 已按当时的处置办成"**交替多轮取中位**"（`C87`：两档**交替**各跑
    #   **3** 轮、各取 p50 / peak 的中位 —— 交替是为了让"测量窗口之间的机器漂移"摊到两档上），
    #   **不是**下调阈值（下调只会把判据变成摆设）。
    #   ⚠️ 落地后实测（GL，**12 次**）：1.217~1.868x、**零失败**（改前单轮：4 次里 1 次 0.961x）。
    #   余量仍不算宽（最差 1.217x vs 阈值 1.15）—— 根因是 GL 的 `peak` 本身样本太少（一次跑只有
    #   2~3 个重建帧）。**若再偶发红，升级路径 = 提高轮数（`k_prep_bench_rounds` 3 → 5）**，
    #   仍**不是**下调阈值；不要去拉长 `--frames`（GL 的 `TextureBank` 每帧整张重建 ⇒ 帧数上去是
    #   平方级代价，实测 120 帧直接把子进程跑死）。
    #
    # 成本：每条 = **3 轮 × 2 档** = 六次完整运行 + 六次进程启动（因为要"干净设备 + 空缓存"才可比）。
    # frames 刻意取小：判的是**比值**，不是绝对值。
    foreach(_us_backend vk)
        add_test(NAME gpu_upload_stress_prep_${_us_backend}
                 COMMAND $<TARGET_FILE:upload_stress> -m ${_us_backend} --stream 20 --frames 40 --warmup 5
                         --asset-tex 256 --prep-bench --expect "prep-speedup=1.15")
        set_tests_properties(gpu_upload_stress_prep_${_us_backend} PROPERTIES LABELS gpu TIMEOUT 300)
    endforeach()
    add_test(NAME gpu_upload_stress_prep_gl
             COMMAND $<TARGET_FILE:upload_stress> -m gl --stream 20 --frames 40 --warmup 5
                     --asset-tex 256 --prep-bench --expect "prep-speedup-peak=1.15")
    set_tests_properties(gpu_upload_stress_prep_gl PROPERTIES LABELS gpu TIMEOUT 300)

    # **元断言**（同 `gpu_upload_stress_meta` 的套路）：`prep-speedup` 必须**有牙齿** —— 门槛抬到
    # 100x 时它必须判失败。若哪天它退化成恒真（或并行被静默关掉、比值恒 1.0），本用例会**意外通过**
    # 而报警，而不是留一条看着还在工作的空判据。
    add_test(NAME gpu_upload_stress_prep_meta
             COMMAND $<TARGET_FILE:upload_stress> -m vk --stream 20 --frames 40 --warmup 5
                     --asset-tex 256 --prep-bench --expect "prep-speedup=100")
    set_tests_properties(gpu_upload_stress_prep_meta PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)

    # v6 V6.3 M3b（**跨帧摊开 + 分帧额度** `U4`）：判据分两层 ——
    #   ① **构造性**判据（确定性，实测四端逐位可复现）：`--budget N` 小于"每帧新增资源数"（= 2N
    #      个：每资产 1 贴图 + 1 顶点缓冲）时**必然**有资源被挡住 ⇒ 判据键 `budget=ok`（有资源被挡住
    #      **且**有 draw 因此被跳过）；再加 `deferred-at-least=N` 量化下限，防"只挡住 1 个就绿"。
    #      ⚠️ GL 端**显式忽略**额度（贴图走整张 `Texture2DArray` 重建 ⇒ 剪细分批只会让"重建整张"
    #      发生更多次，是净负收益；GL 侧剩余成本归 `M5`）⇒ 同一开关在 GL 上必须表现为
    #      `budget=ignored`（零扰动口径不变）。两端各自钉住自己的口径，互为反证。
    #   ② **收益**判据（性能，同 `M3a` 的 `--prep-bench` 套路）：`--budget-bench` 顺序跑不限档 /
    #      限额档各一次（干净设备 + 空缓存才可比），比 `upload_ms` 的 **p50**。
    #      ⚠️ 判 p50 而**不**判 peak（与 `M3a` 对 p99 的结论同源）：peak 是单帧极值，实测同参数
    #      run-to-run 抖动达 **4 倍**（1.5x~6.2x），拿它当门槛只会得到一条偶发红的判据；p50 稳定在
    #      4~6x（实测 d3d11 4.25x / vk 6.13x），阈值 2.0 留足余量。
    foreach(_us_backend d3d12 vk)
        add_test(NAME gpu_upload_stress_budget_${_us_backend}
                 COMMAND $<TARGET_FILE:upload_stress> -m ${_us_backend} --stream 2 --frames 40 --warmup 5
                         --budget 1 --expect "clean=ok,budget=ok,deferred-at-least=100")
        set_tests_properties(gpu_upload_stress_budget_${_us_backend} PROPERTIES LABELS gpu TIMEOUT 300)
    endforeach()
    # GL 与其余三端走同一条 `ModernPath`（v7 `M7`），额度对它**同样生效**。
    # （旧注释说的「GL 显式忽略额度」随 `GlCompatPath` 一起作废，2026-10-23 清理。）
    add_test(NAME gpu_upload_stress_budget_gl
             COMMAND $<TARGET_FILE:upload_stress> -m gl --stream 4 --frames 40 --warmup 10
                     --budget 1 --expect "clean=ok,budget=ok")
    set_tests_properties(gpu_upload_stress_budget_gl PROPERTIES LABELS gpu TIMEOUT 300)

    # **元断言**（同 `zero-perturb` / `keepalive` 的套路）：`budget` 判据必须**有牙齿** ——
    # 非 GL 端判 `budget=ignored` 必须失败（额度确实生效了，不可能"被忽略"）。若哪天额度被静默
    # 关掉（或 `--budget` 被吞掉），本用例会**意外通过**而报警。
    add_test(NAME gpu_upload_stress_budget_meta
             COMMAND $<TARGET_FILE:upload_stress> -m vk --stream 4 --frames 20 --warmup 5
                     --budget 1 --expect "budget=ignored")
    set_tests_properties(gpu_upload_stress_budget_meta PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)

    # 收益判据（性能）。⚠️ d3d12 **不注册**：`--asset-tex 256` + 每帧 20 张新贴图会撞它的 GPU 可见
    # sampler 描述符堆（既有缺陷，见 `backlog.md`「D3D12 sampler 描述符堆」，`M3a` 同款理由）。
    foreach(_us_backend vk)
        add_test(NAME gpu_upload_stress_budget_bench_${_us_backend}
                 COMMAND $<TARGET_FILE:upload_stress> -m ${_us_backend} --stream 20 --frames 40 --warmup 5
                         --asset-tex 256 --budget 4 --budget-bench --expect "budget-speedup=2.0")
        set_tests_properties(gpu_upload_stress_budget_bench_${_us_backend} PROPERTIES LABELS gpu TIMEOUT 300)
    endforeach()

    # **元断言**：`budget-speedup` 同样要有牙齿 —— 门槛抬到 100x 时必须判失败。
    add_test(NAME gpu_upload_stress_budget_bench_meta
             COMMAND $<TARGET_FILE:upload_stress> -m vk --stream 20 --frames 40 --warmup 5
                     --asset-tex 256 --budget 4 --budget-bench --expect "budget-speedup=100")
    set_tests_properties(gpu_upload_stress_budget_bench_meta PROPERTIES LABELS gpu TIMEOUT 300 WILL_FAIL TRUE)
endif()

# ---------------------------------------------------------------------------
# v7 清理（2026-10-23）：**性能判据**类用例统一打 `perf` 标签 + 串行执行。
#
# 依据（实测，不是猜测）：全量 `ctest -j2` 时这 8 条会因 GPU/CPU 争用而红
#（`prep-speedup=1.15` / `--speedup-floor` 这类比值判据对负载极敏感），
# 串行复跑 **100% 通过**。把它们标出来有两个好处：
#   ① 日常用 `ctest -LE perf` 可跳过，回归不再被假失败打扰；
#   ② `RUN_SERIAL` 保证它们不会与别的用例抢 GPU。
# ---------------------------------------------------------------------------
set(_asg_perf_tests
    gpu_upload_stress_prep_d3d11 gpu_upload_stress_prep_vk
    gpu_upload_stress_prep_gl gpu_upload_stress_prep_meta
    gpu_upload_stress_budget_bench_d3d11 gpu_upload_stress_budget_bench_vk
    gpu_upload_stress_budget_bench_meta
    gpu_upload_floor_meta)
foreach(_t IN LISTS _asg_perf_tests)
    if(TEST ${_t})
        set_tests_properties(${_t} PROPERTIES LABELS "gpu;perf" RUN_SERIAL TRUE)
    endif()
endforeach()
# ---------------------------------------------------------------------------
# fast 标签：**结构性判据**的快速档（实测约 100 秒），日常迭代用它；
# 提交/发布前仍应跑全量 `-L gpu`。
# ---------------------------------------------------------------------------
# 选入标准（刻意从严）：
#   · 覆盖"错了就一定画不对"的结构性口径：ABI 逐位对拍（t1 系列）、阴影生效性/跨端一致（shadow 系列）、
#     双面语义（backface 系列）；
#   · 单条耗时都在 ~20s 以内，整套实测约 100 秒（不建议 `-j`：GPU 争用会让 `rg_*` 那类偶发）；
#   · 不含 perf 档与 `rg_*`（后者并行跑偶发、不适合做日常快速反馈）。
set(_asg_fast_tests
    asg_io
    gpu_t1 gpu_t1_mt gpu_t1mr gpu_t1_params_set gpu_t1_params_identity
    gpu_backface_diff gpu_backface_identity
    gpu_shadow_off gpu_shadow_on gpu_shadow_changes gpu_shadow_modern gpu_shadow_gl
    gpu_shadow_meta_assert
    gpu_env_switch gpu_env_switch_changes gpu_env_switch_meta_assert
    gpu_tonemap_off gpu_tonemap_aces gpu_tonemap_changes gpu_tonemap_identity
    gpu_tonemap_identity_check gpu_tonemap_modern)
foreach(_t IN LISTS _asg_fast_tests)
    if(TEST ${_t})
        # 保留原有 `gpu` 标签（`-L gpu` 全量口径不受影响），额外加 `fast`
        set_tests_properties(${_t} PROPERTIES LABELS "gpu;fast")
    endif()
endforeach()