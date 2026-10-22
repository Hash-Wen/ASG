# ---------------------------------------------------------------------------
# 单元测试
#
# 使用 Catch2 v3（vcpkg manifest），Catch2WithMain 自带 main 入口。
# 组织与 tag/命名规范详见本目录 README.md（新增测试文件前先读）。
#
# 源文件按 tests/<域>/*.cpp 收集（一级子目录 = 被测域）：
#   - 目录 = 被测域（core/maths/nodes/state/io/ui/app）；backend 域依赖 DG
#     设备/窗口环境，不设单测（走 examples/manual 验证）。
#   - 文件 = 被测头文件面，命名 <被测文件>_test.cpp。
#   - 起步阶段每个文件先实现一个代表性用例（TEST_CASE），随深化按需增补。
#   - 如日后新增 helpers/ 公共测试工具目录（非纯测试 TU），请改为显式源列表
#     或把工具实现放进 helper 头文件，避免被 GLOB 误收进测试二进制。
# ---------------------------------------------------------------------------

find_package(Catch2 CONFIG REQUIRED)

file(GLOB test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/*.cpp")

add_executable(asg_tests ${test_sources})

# v7 `V7.5`：单测要读真实 glTF 资产（动画/往返判据）⇒ 把资产根目录注入为编译期常量。
# 只给测试目标，不进库；路径用 `CMAKE_SOURCE_DIR` 保证从任意构建目录跑都对。
# 测试资产**随本仓自带**（`tests/assets/`）⇒ 不跨仓引用（`R2` 审计）；
# 路径锚点用 `CMAKE_CURRENT_SOURCE_DIR`（`R1` 审计：不得用伞仓根的 `CMAKE_SOURCE_DIR`）。
target_compile_definitions(asg_tests PRIVATE ASG_TEST_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")

target_link_libraries(asg_tests PRIVATE
    asg::scenegraph
    Catch2::Catch2WithMain
)

# 多核编译（说明见 src/CMakeLists.txt）：25+ 个测试 TU 并行编译 + /FS 同步写 PDB。
if(MSVC)
    target_compile_options(asg_tests PRIVATE /MP /FS)
endif()

# 集成 CTest：同一 exe 以不同 Catch2 过滤参数注册分组（TestSpec 按 tag）：
#   asg_all  全量
#   asg_core 仅 [core]（后续模块按 [io] / [nodes] 等类推增补对应组）
# 用 ctest -R <组名> / ctest -N 挑选运行；也可直接运行
# asg_tests.exe "[core]" 等（TestSpec 语法见 README.md）。
#
# 注意：add_test 的 COMMAND 必须用生成器表达式 $<TARGET_FILE:...>，裸名在
# 多配置生成器（Visual Studio）下无法定位实际产物（产物在 bin/<配置>/）。
include(CTest)
if(BUILD_TESTING)
    add_test(NAME asg_all COMMAND $<TARGET_FILE:asg_tests>)
    add_test(NAME asg_core COMMAND $<TARGET_FILE:asg_tests> "[core]")
    add_test(NAME asg_io COMMAND $<TARGET_FILE:asg_tests> "[io]") # 首个 io 域测试（object_factory）
    add_test(NAME asg_nodes COMMAND $<TARGET_FILE:asg_tests> "[nodes]") # 首个 nodes 域测试（compute_bounds）
    add_test(NAME asg_app COMMAND $<TARGET_FILE:asg_tests> "[app]") # 首个 app 域测试（camera 的缩放投影重算）
    add_test(NAME asg_config COMMAND $<TARGET_FILE:asg_tests> "[config]") # 首个 config 域测试（settings 的链/派生）
    set_tests_properties(asg_all asg_core asg_io asg_nodes asg_app asg_config PROPERTIES TIMEOUT 30)

    # --- 外部校验：官方 Khronos glTF-Validator（门禁；仅 configure 时找到它才注册）--------
    # 对应 `docs/planning/gltf_export_modes.md` §8 验收项 2「**可被第三方读**（唯一真判据）」：
    # 产物由**独立第三方实现**判卷 —— 自己写的解析断言再严，也只是自己给自己判卷。
    # 注册开关 / 路径指定见顶层 CMakeLists 的 ASG_GLTF_VALIDATOR（找不到 ⇒ 本用例不存在，
    # 无此工具的机器照常 `ctest` 全绿）。
    #
    # 跑法：ctest --preset default -L external        （只跑本组）
    #       ctest --preset default -LE external       （跳过本组）
    # 流程（cmake/validate_gltf.cmake）：清工作目录 → 跑 [io][gltf]（靠 `ASG_TEST_OUTPUT_DIR`
    # 让测试**保留**产物）→ 断言产物存在 → 校验器断言 `numErrors == 0`（解析报告，不只信退出码）。
    if(ASG_GLTF_VALIDATOR)
        set(_gltf_ext_common
            -DVALIDATOR=${ASG_GLTF_VALIDATOR}
            -DTEST_EXE=$<TARGET_FILE:asg_tests>)
        # 正例 ①`.gltf`（`{Compat, External}`）：产物**必须** 0 error
        add_test(NAME gltf_external_validate
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_test.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ②`.glb`（`{Compat, Binary}` / GLB v2，单文件容器）：同一官方校验器同样校
        # GLBv2 容器本身（头 / chunk / 载荷）⇒「已落地的两档都在第三方判卷下」。
        add_test(NAME gltf_external_validate_glb
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_test.glb
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-glb
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ③灯样本（`KHR_lights_punctual`）：根级扩展 `lights[]` 资源 + 节点 `light` 索引 +
        # 由灯参数反解的节点 TRS ⇒ 覆盖"扩展声明与实际用法一致"这条（**缺 `extensionsUsed`
        # 实测报 2 个 error**，故本用例正是那条约束的常驻证据）。
        add_test(NAME gltf_external_validate_lights
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_lights.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-lights
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ④纹理样本：`images`/`samplers`/`textures` 三件套 + 材质引用 + **旁路 PNG**。
        # 覆盖两条只有第三方才能判的点：① `samplers` 的枚举数值写对（**校验器不校验枚举** ⇒
        # 写错只能靠这条人工判据之外的单测兜 ✓）；② 图片**字节真能被解码**（实测校验器会真解码，
        # 半截字节必然报错）⇒ 这条用例是"我们写出的 PNG 是合法图片"的常驻证据。
        add_test(NAME gltf_external_validate_textures
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_tex.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-textures
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ④WebP（`EXT_texture_webp`，归属见 `decisions.md` D102）：同图双出档（PNG 回退 + WebP
        # 第二源）交给**第三方**判卷 —— 覆盖本次新增里唯一"自己判不了"的点：**我们写出的 WebP 字节
        # 是不是合法图片**（实测校验器会真解码图片载荷，半截/坏字节必然报错）。同时覆盖
        # `extensionsUsed` 声明与实际用法一致（该扩展进 used、**不进** required）。
        add_test(NAME gltf_external_validate_texture_webp
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_texwebp.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-texture-webp
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 元用例：**故意写坏**（POSITION 索引越界）⇒ 校验器**必须报错** ⇒ 反证判据非空转。
        # 若判据哪天退化成恒真（校验器没真跑 / 报告解析恒真），本用例会主动报警 ——
        # 与仓内 `gpu_t1_params_identity`（用"应当失败"的输入反证）同一思路。
        # ⚠️ 变异只做在**纯文本** `.gltf` 上：GLB 里直接改 JSON 文本会破坏 chunk 长度，
        #    要变异 GLB 得重算容器（收益低，故不做）。
        add_test(NAME gltf_external_validate_negative
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_test.gltf
                         -DMUTATE=BOGUS_POSITION
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-neg
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ④Embedded（`{Compat, Embedded}`：载荷 base64 内联成 Data URI ⇒ **单文件自足**）
        # ⇒ 校验器会**解码 Data URI 并校资源**（`byteLength` 与解码字节数不一致即 1 error，已实测）。
        add_test(NAME gltf_external_validate_embedded
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_embedded.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-embedded
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑤相机（glTF **核心** `cameras[]`：投影参数 + 节点位姿；无扩展 ⇒ 校验器原生覆盖）
        add_test(NAME gltf_external_validate_camera
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_camera.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-camera
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑥节点可见性（`KHR_node_visibility`）：节点级 `visible` 扩展 + `extensionsUsed`。
        # 与灯样本同款：覆盖"**扩展声明与实际用法一致**"这条（缺 `extensionsUsed` 实测报 2 个
        # error）⇒ 本用例是那条约束在第二个扩展上的常驻证据。
        add_test(NAME gltf_external_validate_visibility
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_visibility.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-visibility
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑦自发光强度（`KHR_materials_emissive_strength`，glTF **2.1 合规必需**，v6 批次 2）：
        # **材质级**扩展的第一个样本（此前只有根级灯 / 节点级可见性）⇒ 覆盖"扩展声明与实际
        # 用法一致"这条在**材质**上的形态。
        add_test(NAME gltf_external_validate_emissive
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_emissive.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-emissive
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑧遮蔽贴图（`occlusionTexture`，glTF **核心键**、非扩展；v6 批次 3 步 1）：
        # 与纹理样本同款，但走**核心材质键** + `strength`（挂在 `occlusionTexture` 内部）⇒
        # 覆盖"我们写出的 `occlusionTexture.{index,strength}` 形态被官方校验器接受"。
        add_test(NAME gltf_external_validate_occlusion
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_occlusion.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-occlusion
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑨法线贴图（`normalTexture`，glTF **核心键**；v6 批次 3 步 2）：
        # 同遮蔽的形态，但 `scale` **无下限**（负值合法）⇒ 覆盖"我们写出的
        # `normalTexture.{index,scale}` 形态（含负值路径）被官方校验器接受"。
        add_test(NAME gltf_external_validate_normal
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_normal.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-normal
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        # 正例 ⑩实例化（`EXT_mesh_gpu_instancing`，v6 `V6.5` 步 1；归属见 D102 修订后的判据）：
        # **节点级**扩展的第二个样本（此前只有可见性）+ 覆盖本步唯一"自己判不了"的点 ——
        # 逐实例属性写成 `accessor.bufferView` 里的 `VEC3` / `VEC4` 数据：校验器会校
        # 「`attributes` 的属性名 / 类型与 accessor 匹配」「该扩展进 `extensionsUsed`」这两条。
        # ⚠️ 该扩展**不在** `extensionsRequired`（口径待重拍，见 planning/instancing.md §14.4）。
        add_test(NAME gltf_external_validate_instancing
                 COMMAND ${CMAKE_COMMAND} ${_gltf_ext_common}
                         -DASSET=asg_gltf_instancing.gltf
                         -DWORK_DIR=${CMAKE_BINARY_DIR}/.ai_scratch/ctest/gltf-external-instancing
                         -P ${PROJECT_SOURCE_DIR}/cmake/validate_gltf.cmake)
        set_tests_properties(gltf_external_validate gltf_external_validate_glb
                             gltf_external_validate_lights
                             gltf_external_validate_textures
                             gltf_external_validate_texture_webp
                             gltf_external_validate_embedded
                             gltf_external_validate_camera
                             gltf_external_validate_visibility
                             gltf_external_validate_emissive
                             gltf_external_validate_occlusion
                             gltf_external_validate_normal
                             gltf_external_validate_instancing
                             gltf_external_validate_negative
                             PROPERTIES LABELS external TIMEOUT 120)
    endif()
endif()
