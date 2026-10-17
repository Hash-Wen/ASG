# io/ —— 读写/序列化

VSG `io` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| AsciiInput.h | AsciiInput.cpp | ASCII 输入 | |
| AsciiOutput.h | AsciiOutput.cpp | ASCII 输出 | |
| BinaryInput.h | BinaryInput.cpp | 二进制输入 | |
| BinaryOutput.h | BinaryOutput.cpp | 二进制输出 | |
| convert_utf.h | convert_utf.cpp | UTF 转换 | ✅已实现（convert_utf.h/cpp，阶段 1）|
| DatabasePager.h | DatabasePager.cpp | 数据库分页器 | |
| FileSystem.h | FileSystem.cpp | 文件系统 | ✅已实现（file_system.h/cpp，阶段 1）|
| glsl.h | glsl.cpp | GLSL 加载 | |
| Input.h | Input.cpp | 输入基类 | |
| json.h | json.cpp | JSON 支持 | **不迁（2026-09-22 复核：改用第三方 rapidjson，D94）** |
| JSONParser.h | JSONParser.cpp | JSON 解析器 | **不迁（同上）** |
| Logger.h | Logger.cpp | 日志 | ✅已实现（logger.h/cpp + format.h，阶段 3）|
| mem_stream.h | mem_stream.cpp | 内存流 | |
| ObjectFactory.h | ObjectFactory.cpp | 对象工厂 | ✅已实现（object_factory.h/cpp，阶段 4）|
| Options.h | Options.cpp | 选项 | ✅已实现（io_options.h/cpp，阶段 5）|
| Output.h | Output.cpp | 输出基类 | |
| Path.h | Path.cpp | 路径 | ✅已实现（path.h/path.cpp，阶段 1）|
| read_line.h | read_line.cpp | 读行 | |
| read.h | read.cpp | 读取 | |
| ReaderWriter.h | ReaderWriter.cpp | 读写器（格式插件）| |
| spirv.h | spirv.cpp | SPIR-V 加载 | |
| stream.h | stream.cpp | 流 | ✅已实现（stream.h header-only + stream.cpp 仅作编译期自检，阶段 2）|
| tile.h | tile.cpp | 瓦片 | |
| txt.h | | 文本工具 | |
| VSG.h | | VSG 集成头 | |
| write.h | write.cpp | 写入 | |

## 迁移顺序（依赖拓扑）

按「先地基、后序列化」推进，每阶段可独立编译验证。括号内为 asg 文件名。

| 阶段 | 文件 | 硬依赖 |
|------|------|--------|
| 1 地基 | `convert_utf`、`path`、`file_system` | 仅 core（object/ref_ptr） |
| 2 流 | `stream` | path + 全部 maths；砍 `core/Exception`（禁用异常）、`utils/CoordinateSpace` |
| 3 日志 | `logger` | stream（可只取 `indentation`） |
| 4 类型注册 | `object_factory` | core/object + core/type_name（注册表方案 D-2 已定：显式集中注册，见下） |
| 5 选项 | `io_options` | file_system + inherit + copy_op（+ ~~maths/transform（CoordinateConvention）~~：**`C97` 已随坐标字段删除**）；砍 `state/StateCommand`、`utils/Instrumentation`、`utils/CommandLine`（readOptions） |
| 6 序列化核心 | `input`、`output` | file_system + object_factory + maths + core/Data | ✅已实现（input.h/output.h + 回补 read/write，见下） |
| 7 读写分派 | `read`、`write`、`reader_writer` | file_system + io_options | ✅已实现（reader_writer.h + read/write + IoOptions 回补，见下） |
| 8 格式实现 | `ascii_input/output`、`binary_input/output` | input/output + io_options（+logger） | ✅已实现（4 格式类 + IoOptions::class_name 补 + ObjectFactory 剥前缀兜底，见下） |
| 9 引爆全库 | 各域补 `read`/`write` | 验收：AsciiOutput 写 → AsciiInput 读回 → 树相等（round-trip） | ✅已实现（Group/Geometry 序列化 + vec3 便捷通道回补 + type_name 规范化，见下） |

**砍掉不迁**（7 个）：`glsl`/`spirv`（asg 用 HLSL + Diligent）、`json`/`JSONParser`（无 JSON 需求）、`mem_stream`（只服务 JSON）、`tile`（OSG 遗留，依赖 `nodes/TileDatabase`）、`DatabasePager`（roadmap §3.2 已搁置，依赖 threading/utils）、`VSG.h`（集成头）、`txt.h`（按需，可不做）。

> ⚠️ **更正（2026-09-22，`decisions.md` D94）**：上条 `json`/`JSONParser` 的**依据"无 JSON 需求"已过期** —— 需求已出现（glTF `extras` 落盘，`io/extras.h`）。但结论**仍是"不迁 VSG 侧"**：改用**第三方 rapidjson**（header-only / MIT / 已在 vcpkg），而非迁移 VSG 的自研 `json.h`/`JSONParser.h`。故本行"7 个"的**取舍结论不变、理由更新**。

## 对照说明（阶段 1 已迁移）

### convert_utf（零依赖，最底层）

- **命名**：VSG 即 snake_case，无整改。
- **C++20 改进**：
  - 新增 `utf_string` 概念（`std::same_as` 组合）约束全部便捷模板——错误在调用点即报，而非深入模板内部；
  - 便捷模板加 `[[nodiscard]]`，避免"转换结果被丢弃"这类静默 bug。
- **保留原版全部 15 个重载**（2 个 extern 转换 + 同类型直传 + char8_t 族 + 单字符 + 便捷模板），无删减。
- 辅助的 `decode_utf8`/`encode_utf8`/`decode_utf16`/`encode_utf16` 四个模板移入 `.cpp` 的匿名命名空间（VSG 原版置于全局，靠 `using namespace vsg` 生效）。

### Path（值类型，非 Object 派生）

- **命名整改**：成员 `_string` → `string_`。
- **`FileType` 改 `enum class`**：VSG 为无作用域枚举（`FILE_NOT_FOUND`/`REGULAR_FILE`/`DIRECTORY`）。三者是纯分类标记，无算术偏移/位运算/字符码互转需求，按 AGENTS.md 6.1-7 作用域化为 `FileType::FileNotFound`/`RegularFile`/`Directory`。
- **C++20 改进**：
  - `static const size_type npos` → `static constexpr`（C++17 起隐式 inline），免去被 ODR-used 时补类外定义的麻烦；
  - 查询类成员函数加 `[[nodiscard]]`。
- **补 VSG 缺失的 include**：`Path.h` 用了 `std::vector<Path>`（Paths）却未 include `<vector>`（依赖传递），asg 显式补上。
- `lexically_normal()` 算法照搬（`std::list<string_view>` 分段 + "."/".." 消解），未改动以规避迭代器失效风险。
- 自由函数命名 camelCase → snake_case：`filePath`→`file_path`、`fileExtension`→`file_extension`、`lowerCaseFileExtension`→`lower_case_file_extension`、`simpleFilename`→`simple_filename`、`trailingRelativePath`→`trailing_relative_path`、`removeExtension`→`remove_extension`。

### FileSystem（平台适配层）

- **命名整改**（对齐 asg「getter 不加 get_ 前缀」惯例，同 `getAuxiliary`→`auxiliary`）：`getEnv`→`env`、`getEnvPaths`→`env_paths`、`getDirectoryContents`→`directory_contents`；其余 camelCase 一并 snake_case（`fileType`→`file_type`、`fileExists`→`file_exists`、`findFile`→`find_file`、`makeDirectory`→`make_directory`、`executableFilePath`→`executable_file_path`）。
- **C++20 改进**：变参 `env_paths` 用**折叠表达式**展开，取代 VSG 的递归模板实例化。
- **平台分支**：保留 MSVC / POSIX / Apple（`_NSGetExecutablePath`）；砍 Android 与 iOS 分支（原版即 "Not currently implemented"）。补 VSG 遗漏的 `<cerrno>`、`<sys/stat.h>`（MSVC 分支下 `errno`/`_wstat64` 需要）。
- **`IoOptions` 前向声明**：`find_file(filename, options)` 只取指针，不 include `io_options.h`（后者反向依赖本文件，会成环）。

### stream（header-only，阶段 2）

- **定位**：maths/容器/智能指针类型的流（`operator<<`/`>>`）重载集中地，是 **Logger 与 Input/Output 的共同地基**（序列化文本格式由这里定义）。
- **砍掉的两项依赖**（理由见下）：`core/Exception`、`utils/CoordinateSpace`。
- **保留**：`indentation`、`make_string`、maths 全类型重载、`ref_ptr`/`pair`/`Path`/`vector`/`set`、枚举通用重载。
- **新增 Mat2 重载**：VSG 原版 `stream.h` 只给了 mat3/mat4，**漏了 mat2**（`t_mat2` 有定义却无流重载）。asg 补上，保持矩阵族一致。
- **C++20 改进**：枚举通用输出重载改用 **requires 约束**

  ```cpp
  // VSG 原版：把 T 放进 enable_if<>::type 非推导上下文，靠第二参数推导 T
  template<typename T>
  std::ostream& operator<<(typename std::enable_if<std::is_enum<T>::value, std::ostream>::type& stream, const T& e);
  ```

  ```cpp
  // asg：约束直接表达意图，错误信息更清晰
  template<typename T>
      requires std::is_enum_v<T>
  std::ostream& operator<<(std::ostream& stream, const T& e);
  ```

  该重载让 `enum class`（如 `FileType`）可直接流输出。
- **矩阵改按行输出**：asg 矩阵为列主序（`value[列][行]`）。VSG 原版逐行硬编码 `mat(0,0) mat(1,0)...`，asg 改为嵌套循环（外层行、内层列），输出与数学书写习惯一致；`operator>>` 以相反顺序读回，保证 round-trip。
- **`stream.cpp` 的作用**：`stream.h` 全为模板与 inline，不实例化就不会报错。`stream.cpp` 把所有重载**强制实例化一遍**作编译期自检，让模板体内的错误在构建期暴露，而不是等使用方实例化时才报。它不承载任何实现。
- **ref_ptr 只出不入**：指针无法从文本安全恢复，反序列化由 `ObjectFactory` 重建对象完成，故只提供 `operator<<`。

#### 为何砍掉 `core/Exception` 与 `utils/CoordinateSpace`

查证结论：两者在 `stream.h` 中都只是**给某个类型挂流重载**，且都是 VSG 生态的历史挂载物，非 stream 骨架：

| 依赖 | 在 stream.h 中的全部内容 | 砍掉理由 |
|------|-------------------------|---------|
| `core/Exception` | 6 行 `operator<<`，打印 `"Error code: result \| message"` | asg **禁用异常**（AGENTS.md 6.1-2，与 Google 风格、Diligent 一致），无 `asg::Exception` 类型，该重载失去意义 |
| `utils/CoordinateSpace` | 26 行 `operator<<`/`>>`，颜色空间枚举（`LINEAR`/`sRGB`/`NO_PREFERENCE`）与字符串互转 | asg 无 `utils` 域，且 roadmap §3.3 明确采样参数「只留最简集合」，当前无颜色空间概念 |

**补充查证**：`vsg::Exception`（`struct { std::string message; int result; }`）在 VSG 中有 **49+ 处抛出点**，但**除 Logger 外全部集中在 `vsg/vk/*`、`vsg/state/*`、`vsg/platform/*`**（Vulkan 调用失败时抛），asg 用 Diligent 托管图形 API、用 GLFW 管窗口，**这些层次在 asg 中根本不存在**。唯一受影响的是 `Logger::fatal_implementation`（VSG 会 `throw Exception`），其改造见 Logger 章节。

### Logger（阶段 3）

- **调用形态现代化：无格式串变参 → `std::format` 格式串**。VSG 是 `info("loaded ", count, " objects")`（C++17 无 `std::format`，只能逐参 ostringstream 拼接）；asg 直接 `info("loaded {} objects", count)`，接口与底层实现一致。
- **`std::format_string` 编译期校验**：格式串与参数类型不匹配在编译期报错（如 `info("{}", 42)` 却传了两个参数），而不是运行时才发现。
- **单次格式化**：`std::format` 一次完成，替代原版「每参数一次 `operator<<`」；`logger.h` 的 `concat` 辅助随之删除。
- **输出类型**：maths 类型与 `Path` 的 formatter 特化已在阶段 2（`format.h`）就位，格式串直接可用。
- **`log(Level, fmt, args...)`**：第一个参数是级别，其后为格式串与参数，分派逻辑不变。
- **裁剪清单（逐项理由，对照 VSG 原版逐项查证）**：

  | 裁剪项 | VSG 用途 | 为什么可以砍 |
  |--------|---------|-------------|
  | `*_stream(PrintToStreamFunction)` 6 个（debug/info/warn/error/fatal/log_stream） | 线程安全地借用内部 `ostringstream` 写 | 无消费者——调用方直接传字符串即可；asg 用格式串接口后这类接口彻底多余 |
  | `redirect_std()` + `intercept_streambuf` | 把 `std::cout/cerr` 劫持进 Logger | asg 日志链路不依赖 cout/cerr（Diligent/GLFW 错误走 `return bool` + `error()`），无消费者 |
  | `ThreadLogger`（setThreadPrefix / thread::id 映射） | 线程前缀标注 | 当前单线程 + 加载线程场景不需要；将来真要标注线程再加 |
  | `NullLogger` | 全忽略 + fatal 仍抛异常 | 无消费者；`level = Off` 已等价实现「全忽略」，省一个类 |
  | `LogOutput`（indentation / enter / leave / in / out） | 缩进打印辅助 | 无需求，asg 没有 VSG 那种带缩进的层级输出场景 |
  | 非模板 string_view/string/char* 重载 | 免模板的直传 | 格式串模板天然覆盖字符串字面量（`info("msg")` 无参格式串），无需单独重载 |

  回补触发条件（未满足前不实现）：出现多线程渲染（→ ThreadLogger）、缩进层级日志（→ LogOutput）、宿主需要劫持 std 流（→ redirect_std）。

### ObjectFactory（阶段 4）

- **注册表方案（决策 D-2）＝显式集中注册**：查证 VSG 1.1.16 本地源码，旧版 `RegisterWithObjectFactoryProxy` 隐式静态注册已弃用（头文件保留但**全库零使用点**）——隐式机制依赖静态初始化顺序，且链接器 `/OPT:REF` 可能裁剪未引用翻译单元，跨 DLL 不稳。VSG 实际做法是 `ObjectFactory` 构造函数里显式集中 `add<vsg::Group>()` 等几百个类。asg 照搬：`instance()` 单例（函数内 static，与 Logger 同款），构造函数集中注册，`create(name)` 未命中 `warn` + 返回空 `ref_ptr`（不抛异常，对齐禁用异常策略）。
- **key 与 VSG 的差异**：asg 用 `type_name<T>()`（去除 `asg::` 前缀，如 `"Group"`），VSG 是完整 `"vsg::Group"`。序列化端与注册端用同一 `type_name` 生成类名，round-trip 天然一致。
- **阶段 4 注册内容**：仅 `Object` + `"nullptr"` 占位（VSG 同款，为可选空引用序列化预留）。阶段 9 随各域 `read`/`write` 落地逐个补 `add`，不预注册。
- **接口形态**：`add<T>()` 模板（`type_name<T>()` + `T::create()` 闭包）、`add(key, function)` 显式注册（扩展方用）、`create(name)`、`create_map()` 只读、`clear()`（测试隔离）。
- **跨 DLL 扩展**：未来 `asg_data_bridge` 在其初始化路径直接 `instance()->add<T>()`，显式函数调用无初始化顺序与裁剪问题。
- **裁剪**：`RegisterWithObjectFactoryProxy`（隐式注册机制，已弃用）不迁移。
- **测试**：`add<Object>`/`add<Group>`（`create` 后 `cast<T>` 取回具体类型）、未注册返回空、显式 key 注册。注意单例跨测试共享，测试内先 `clear()` 自足。

### Options → `IoOptions`（阶段 5）

- **asg 改名（v6 `V6.16` = `C6`，2026-10-16）**：类型 `Options` → **`IoOptions`**、文件 `options.h`/`options.cpp` → **`io_options.h`/`io_options.cpp`**、自由函数 `prepend_path_to_options_if_required` → **`prepend_path_to_io_options_if_required`**、`class_name()` 返回 **`"asg::IoOptions"`**（`ObjectFactory` 剥前缀 key 随之 = `"IoOptions"`）。**⚠️ 这一步与 VSG 的逐字名对照断开**（VSG = `vsg::Options` / `vsg::prependPathToOptionsIfRequired`）—— 依据 `decisions.md` **`D106`** ①：机制名让给 `Settings` 后，io 这块名字以**准确**为准（用户口径「咱们的实现已经跟 VSG 不一样了哈」）。**代价已实测 = 破坏面 0**（类名只出现在代码与文档里，仓内**零**含该类名的已落盘序列化资产）。

- **保留成员**：`check_filename_hint`、`paths`、`find_file_callback`、`file_cache`、`extension_hint`、`map_rgb_to_rgba_hint`、`scene_coordinate_convention`、`format_coordinate_conventions`（含默认表：glTF/glb/dae→YUp，stl/obj→NoPreference）。
  - ⚠️ **后续修正（v6 `V6.15` / `C97`，2026-10-16）**：其中 **4 个零消费者字段已删** —— `file_cache`、`map_rgb_to_rgba_hint`、`scene_coordinate_convention`、`format_coordinate_conventions`（**两个坐标字段成对**）。宿主 = **多格式数据桥**（`C64` 已整体摘除）或从未落地 ⇒ 纪律"**字段 = 有消费者才进**"（`AGENTS.md` §1）。**现活字段** = `check_filename_hint` / `paths` / `find_file_callback` / `extension_hint` / `reader_writers`。
- **`reader_writers` 容器 + `add()` + 变参构造整体推迟到阶段 7**：`ref_ptr<ReaderWriter>` 作成员变量需**完整类型**才能编译（析构调用 `unref()`），阶段 5 无 `ReaderWriter.h` 故不保留。阶段 7 一次性局部补回（前向声明 + 容器成员 + 两个 `add` + 变参构造 + 拷贝构造/compare 各补一行），接口形态与 VSG 一致，不涉及重设计。
- **`read()`/`write()` 推迟到阶段 6**：asg `Object` 届时才增加 Input/Output 虚函数（当前基类没有，无法 override），`IoOptions` 一并回补。
- **`FindFileHint`/`FindFileCallback` 命名整改**：VSG 无作用域枚举 `CHECK_ORIGINAL_FILENAME_EXISTS_FIRST` 等 → `enum class FindFileHint` + PascalCase 值（纯分类标记，按 AGENTS.md 6.1-7）；回调类型 `FindFileCallback` 保持 PascalCase（类型）。
- **`find_file(filename, options)` 已按原版补全**（阶段 1 遗留项勾销）：callback 优先分流 → 按 `check_filename_hint` 控制「原文件名直查」在 paths 搜索前（First）/后（Last）/不直查（OnlyCheckPaths）。
- **裁剪清单（逐项理由）**：

  | 裁剪项 | VSG 用途 | 为什么可以砍 |
  |--------|---------|-------------|
  | `sharedObjects`（ref_ptr\<SharedObjects\>） | 对象去重缓存（utils 域） | asg 无 utils 域；bridge 用 assimp 无共享对象缓存需求 |
  | `operationThreads`（ref_ptr\<OperationThreads\>） | 多线程加载（threading 域） | threading 域明确不做，单线程 + 加载线程场景不需要 |
  | `shaderSets`（map\<string, ref_ptr\<ShaderSet\>\>） | shader 集预置（utils 域） | bridge 用 assimp 不产 shaderSet；asg 着色器由 backend 统一管理 |
  | `inheritedState`（StateCommands） | 继承渲染状态（state 域） | 依赖 `state/StateCommand`，阶段表明确砍；asg 状态管理走独立 state 域规划 |
  | `instrumentation`（ref_ptr\<Instrumentation\>） | 性能插桩（utils 域） | 依赖 `utils/Instrumentation`，阶段表明确砍；无性能分析需求 |
  | `findDynamicObjects` / `propagateDynamicObjects` | 动态对象体系（utils 域） | asg 无动态对象体系（场景图静态为主） |
  | `instanceNodeHint` | ReaderWriter 实例化节点提示 | 无消费者；assimp 加载有自己的实例化策略 |
  | `readOptions(CommandLine&)` | 从命令行解析参数（utils 域） | 依赖整个 `utils/CommandLine` 解析体系，asg 无；examples 用简单 argc/argv 判断 |

- **拷贝构造不复制 Auxiliary 元数据**：VSG 原版 `getAuxiliary()->userObjects = ...` 整表复制；asg 的 `Auxiliary` 元数据容器为私有且无整表拷贝接口，且 `IoOptions` 元数据无消费者，故跳过（需要时再给 Auxiliary 加 copy 接口）。**⚠️ 更正（2026-09-18，M2）**：**本限制已消除** —— 容器拆到 **`Metadata`** 后提供整表接口（`snapshot()`/`assign()`），`IoOptions` 拷贝构造**现整表复制**元数据（`tests/io/io_options_test.cpp` 有断言）。

### Data 体系（core 域，阶段 6 前置）

迁移 VSG `core/Data.h` + `core/Array.h` + `core/MipmapLayout.h` 为 asg `core/data.h` + `core/array.h` + `core/mipmap_layout.h`（`data.cpp`/`mipmap_layout.cpp` out-of-line，`Array` 为 header-only 模板）。这是 io 阶段 6（Input/Output 序列化）与里程碑 C（Geometry 分离数组 / Image 像素）的公共地基，故先于 io 落地。

> ⚠️ **`core/mipmap_layout.h` 已于 2026-09-18 删除**（`decisions.md` **D92**，零消费者 ⇒ 连类型一起删，属与 VSG 的有意偏离）。
> **本段起凡涉及 `MipmapLayout` 的条目均为历史记录**，保留以留下"当初为什么那样迁"的痕迹；现行口径见上表与 `planning/auxiliary_split.md` §4.2 / §4.3。

- **`format` 用 `uint32_t` 存 Vulkan VkFormat 数值**（0 = `VK_FORMAT_UNDEFINED`）：core 域零外部依赖，不引 `vk/vulkan.h`；backend 域负责与 VkFormat 互转（AGENTS.md 数学约定 5 同款）。C2 Image 落地时再评估是否建 asg 格式枚举。
- **`imageViewType` 改 `enum class ImageViewType : int8_t`**（值对齐 VkImageViewType：Undefined=-1, Type1D=0…CubeArray=6）：`face_depth_and_count` 用枚举分支而非 Vulkan 宏，backend 互转 1:1 数值映射。
- **`Origin`/`DataVariance` 改 `enum class`**（AGENTS.md 6.1-7 纯分类标记约定）：值保留 VSG 数值（TopLeft=0, BottomLeft=2；StaticData=0…），序列化兼容。
- **不迁移 `operator new`/`delete`**：VSG Data 用 `vsg::allocate` 定制分配；asg Object 无自定义 operator new，保持一致性（简单分配 + 显式 allocator_type 三态策略在 `Array::_allocate/_delete`）。
- **`_copy` 不复制 Auxiliary 元数据**（含 mipmap 布局引用）：同 `IoOptions` 先例，asg Auxiliary 无整表拷贝接口且元数据无消费者。**⚠️ 更正（2026-09-18，D92/M2）**：① `MipmapLayout` 已整件删除（D92）；② 容器 = **`Metadata`**，已提供整表接口 ⇒ "不复制"**是语义选择而非接口限制**（`data.cpp` 注释同）。
- **`read()`/`write()` 推迟到 io 阶段 6**：Data/Array 的序列化虚函数届时回补（Input/Output 落地后，同 `IoOptions` 先例）。
- ~~**`MipmapLayout` 用自定 `Mipmap { x, y, z }` 结构**~~：**该类型已于 2026-09-18 删除**（D92）—— 本条为历史记录（VSG 用 `vsg::uivec4`，当年 asg 裁掉 w 分量）。
- **`class_name()` 用函数内 static 缓存 `type_name`**：asg `type_name<T>()` 是运行时 demangle（返回 `std::string` 临时量），不能直接返回 c_str()。序列化类名形如 `"Array<vec3>"`（去 `asg::` 前缀），与 `ObjectFactory::add<T>()` 的注册 key 同源，round-trip 一致。
- **`Array::accept` 派发到 `Visitor::apply(Data&)` 兜底重载**：asg Visitor/ConstVisitor 各补一个 `apply(Data&)`/`apply(const Data&)`（数组元素类型不参与双重派发，数据访问者以 Data 基类统一处理）；不迁移 VSG Visitor.h 的逐数组类型模板重载机制。
- **数组别名 PascalCase + 仅 asg maths 现有类型**：`Vec3Array` 等 18 个别名；砍 VSG 的 dvec/bvec/ivec 等 asg 无对应类型的变体。
- **嵌套 `Properties` 单独标 `ASG_API`**：`compare`/`operator=` 为 out-of-line（data.cpp），跨 DLL 需显式导出（构建期抓出，测试链接失败暴露）。
- **分配三态**：`Array::_allocate`/`_delete` 按 `allocator_type` 分流——NewDelete（new[]/delete[]）、MallocFree（malloc/free）、VsgAllocator（`asg::allocate(Data)`/`asg::deallocate`）、NoDelete（分配但不释放，静态数据）。
- **`face_depth_and_count` 的 Cube 面数分支**（`depth()/6`）语义留待 Array2D/Image（C2）验证：1D Array 的 `depth()` 恒 1。
- **`Array2D`/`Array3D` 同范式扩展（C5 / 2026-09「完整 core」第三项）**：`Array2D<T>`（dimensions()=2，棋盘格等 2D 像素容器）与 `Array3D<T>`（dimensions()=3，体素等 3D 数据容器）与 Array 同构，差异约定全部一致（accept 类内派发兜底 / class_name static 缓存 / clone 无默认参数 / read/write 简化不搬 VSG storage 分支 / 别名照 asg 现有类型）。注意 `block64`/`block128` 为纯字节 struct（无 `==`/`<`），其数组/2D/3D 变体的 `compare()` 逐元素比较无法实例化（与 Array 相同，库测试不实例化 block 变体）。
- **测试**：25 用例覆盖创建/访问/迭代（stride_iterator）、拷贝/clone/赋值、assign（外部内存 + storage 子区间）、data_release、分配策略、compare、修改计数（dirty/get_modified_count）、元素计数（含 mip 级）、pixel_extents、face_depth_and_count、class_name 与 ObjectFactory 注册。注意 `Vec3{1,2,3}` 字面量会推导为 `Vec3<int>`，测试须用 `vec3`（`Vec3<float>` 别名）。

### Input/Output（阶段 6）

迁移 VSG `io/Input.h` + `io/Output.h` 为 asg `io/input.h` + `io/output.h`（`input.cpp`/`output.cpp` out-of-line）。这是序列化核心：具体格式（阶段 8 ascii/binary）派生实现纯虚通道族。

- **Input/Output 是独立抽象基类，不继承 Visitor**：与 VSG 原版一致（VSG 的 Input/Output 各自独立，对象派发走 `Object::read(Input&)`/`write(Output&)` 虚函数而非 accept/apply）。asg 的 `Visitor/ConstVisitor` 的 `apply(Data&)` 兜底与序列化无关。
- **机制**：纯虚函数族定义每种基础类型的批量读写通道（int8…double/string/Path）；模板族 `read_value`/`write_value`（W→T 窄化/放宽，枚举互转）、`read_object`/`write_object`（`ObjectFactory` 按类名创建 + `cast<T>`）、可变参数 `read`/`write`（fold 展开，属性名匹配成功才读写）；`objectIDMap`/`object_id_map` 去重（0 号 ID 保留给 nullptr，VSG 同款）——同一对象多次引用只创建/写盘一次。
- **回调链**：读端 `read_object` → `read()` 纯虚（阶段 8 实现）→ `ObjectFactory::create(class_name)` → `object->read(*this)`；写端 `write_object` → `write(const Object*)` 纯虚 → `object->write(*this)`。
- **回补 `read`/`write` 虚函数**（本阶段核心动作）：
  - `Object`（object.h）：`read(Input&)`/`write(Output&) const` **新增虚函数，空默认实现**（Object 自身无序列化状态；VSG 默认读 userObjects，asg Auxiliary 元数据无消费者故跳过）。**⚠️ 更正（2026-09-18）**：容器现为 **`Metadata`**；`Object::read/write` **至今仍为空** —— 元数据落盘 = **M5** 的 glTF `extras` 工作（`planning/auxiliary_split.md` §6）。core 公共头仅**前向声明** io 类型，保持零依赖。
  - `Data`（data.cpp）：覆写读写 9 个 Properties 字段（format/stride/mip_levels/block_width/block_height/block_depth/origin/image_view_type/data_variance）。**无 VSG 的 0.6.1 版本分支**（asg 无历史版本）；allocator_type 为分配策略不落盘（VSG 同款）。
  - `Array<T>`（array.h，模板 header）：Data 元数据后读写 `count` + 实际存储元素（mipmap 由 properties 承载，读回后 `compute_value_count_including_mipmaps` 恢复语义）。元素走模板 `read(size_t, T*)`：POD（vec3 等）按原始字节，自定义结构体（有 read/write 成员）逐元素。
  - `IoOptions`（`io_options.cpp`）：只序列化 `extension_hint`（对齐 VSG 只写 extension_hints 的先例，其余成员为运行时配置不落盘）。
  - ~~`MipmapLayout` **未回补**~~：**该类型已于 2026-09-18 删除**（D92，零消费者 ⇒ 连类型一起删，不再是"未回补"）。
- **裁剪项**：`long double`/`wstring` 通道（asg 无消费者）；`VsgVersion`/`version_less`/`version_greater_equal`（无历史版本包袱，AGENTS.md「不保留向后兼容」）；vec/mat/quat/box/plane/sphere 显式便捷重载（模板 `read(size_t, T*)` 原始字节通道对 POD 覆盖同等效果，`HasReadWrite` 检测分发；⚠️ **阶段 9 已回补 vec3**——Geometry 顶点 / `Array<vec3>` 逐分量读写、ascii 坐标可读，其余 vec2/vec4/mat/quat/box/plane/sphere 无消费者仍裁，见「引爆全库（阶段 9）」）；`readValues`/`readObjects` 容器模板（Group 显式循环替代，未回补容器模板本身）；拷贝构造/赋值（delete，VSG 同款）。
- **`HasReadWrite<T>` trait 在 input.h 唯一定义**（检测成员 read(Input&)/write(Output&)），output.h include input.h 复用——两文件各自定义会在同 TU 重复定义（构建期抓出）。
- **域间唯一反向依赖（核心架构决策）**：`Array<T>::read/write` 是模板，必须 header 定义且需完整 Input/Output 类型 → `core/array.h` include `asg/io/input.h`/`output.h`（VSG 原版 Array.h 同款做法）。`Data`/`IoOptions` 的 read/write 定义在各自 cpp（include io 头），公共头仅前向声明，core 公共头保持零依赖。
- **测试**：极简内存格式 stub（`StubInput`/`StubOutput`，实现全部纯虚通道，string/Path 空实现占位）验证：基类构造与 0 号 ID 去重映射、`read_value`/`write_value` 数值透传、`HasReadWrite` 静态断言（vec3/int false，Array true）、`Data`/`Array`/`IoOptions` 序列化回调链（属性名按序 + 字节数）。round-trip 真值测试留待阶段 8（真实格式落地）。

### 读写分派（阶段 7）

迁移 VSG `io/read.h`/`io/write.h`/`io/ReaderWriter.h`（+ 对应 cpp）为 asg `io/read.h`/`io/write.h`/`io/reader_writer.h`（`read.cpp`/`write.cpp`/`reader_writer.cpp` out-of-line）。这是格式无关的分派层：`IoOptions::reader_writers` 插件列表按注册顺序遍历，首个「支持并成功」的插件负责实际读写。

- **`ReaderWriter` 插件基类（不继承 Inherit）**：虚函数表仅两个——`read(const Path&, ref_ptr<const IoOptions>)`（返回 `Result<ref_ptr<Object>>`）与 `write(const Object*, const Path&, ref_ptr<const IoOptions>)`（bool），默认 read 返回 NotSupported、write 返回 false。**直接继承 `Object` 而非 `Inherit<Object, ReaderWriter>`**：asg `Visitor` 的 `apply` 是虚函数具体重载、**无模板兜底**，`Inherit::accept` 的 `visitor.apply(Derived&)` 会因无对应重载编译失败；ReaderWriter 非场景图节点，不参与 accept/apply 派发，故 create()/protected 析构自备（VSG 用 Inherit 是因为其 Visitor 有模板兜底）。用 `using Object::read;`/`using Object::write;` 引入阶段 6 的序列化虚函数，防同名重载隐藏。
- **`read` 返回 `Result`（2026-09 完整 core 目标，废弃 VSG 的 ReadError）**：错误处理统一到 Status/Result 值类型体系（见 01_core_mapping.md「Status/Result」）。三态映射为两态 + 错误码：`Ok(ref_ptr)` = 成功；`Err(NotSupported)` = 插件不处理该格式（分发层据此 continue）；`Err(其他码 + 消息)` = 识别格式但解析出错（分发层停止透传）。原 VSG 的 ReadError 对象错误被废弃。
- **`read`/`write` 便捷函数**：`read(filename, options)` → `Result<ref_ptr<Object>>`，`write(object, filename, options)` → `bool`。options 为空直接返回 NotSupported/false（无插件可分派）。文件字节级 I/O 不在本层，留阶段 8 插件内部用 `file_system`。
- **`IoOptions` 回补（兑现阶段 5 TODO）**：`reader_writers` 容器成员（单线程无互斥锁，VSG 的 readerWriterMutex 裁）、`add(ref_ptr<ReaderWriter>)`/`add(ReaderWriter*)` 重载（空指针忽略）、变参便捷构造 `IoOptions(Args&&...)`（对齐 VSG）、拷贝构造浅拷贝共享插件实例、`compare` 补逐元素三态比较（对齐 VSG compare_pointer_container：指针相同→相等；空指针最小；否则按内容）。
- **变参构造 SFINAE 约束（构建期实测抓出）**：`IoOptions(Args&&...)` 若不加约束，会以完美匹配抢走拷贝构造/默认构造（`IoOptions<IoOptions&>` 实例化后 add 无法转换）。约束为「所有参数可转 `ReaderWriter*` 或 `ref_ptr<ReaderWriter>`」（双条件：asg ref_ptr 无 `operator T*`，仅指针可转条件会误杀 ref_ptr 参数）。
- **裁剪项**：istream/ostream/memory 重载（无流式消费者，阶段 8 插件直接 fopen）、多文件 `read(Paths)` 并行加载（无消费者）、`read_cast<T>` 便捷模板（无消费者，阶段 9 按需）、`readOptions(Options&, CommandLine&)`（asg 无 CommandLine/utils 域）、`getFeatures`/`FeatureMask`（插件自行用 `compatible_extension` 判定扩展名，无查询消费者）、互斥锁（单线程）。
- **`write` 实现细节**：`ReaderWriter::write` 参数为 `const Object*`，调用侧 `ref_ptr` 需显式 `.get()`（asg ref_ptr 无隐式 `operator T*`）。
- **测试**：stub 插件（支持 `.stub`）与 ErrorReaderWriter（`.bad` 返回 ParseError）验证：变参构造注册、`add` ×2（ref_ptr/裸指针/空指针忽略）、分发命中与未命中（NotSupported）、错误透传（ParseError + message）、write 布尔语义、`IoOptions` 拷贝（共享插件实例）与 compare（插件数/内容差异）。

### 格式实现（阶段 8）

迁移 VSG `io/AsciiInput.h`/`AsciiOutput.h`/`BinaryInput.h`/`BinaryOutput.h`（+ 对应 cpp）为 asg 同名 snake_case 文件（4 个格式类，各 h+cpp，out-of-line）。这是序列化**格式层**：吃 `std::istream`/`std::ostream`，实现 Input/Output 的纯虚通道；文件字节级 I/O 不在此层（阶段 9 插件用 file_system fopen 打开流后交给格式类）。

- **AsciiInput/AsciiOutput（文本格式）**：属性名 token 显式写出/匹配（`match_property_name`）；数值经 `istream>>`/流输出，**每行最多 12 个**（对齐 VSG `_maximumNumbersPerLine`）；**float 精度 6 / double 精度 12**（对齐 VSG），**NaN/Inf 兜底写 0.0**（防读端解析失败）；**int8/uint8 经 int16/uint16 中转**（防 istream 按字符处理，读写对称）；字符串**引号包裹，仅转义 `"`**（读端 `_read` 仅还原 `\"`，其余字符含真实换行/反斜杠逐字符原样，round-trip 自洽）；对象头 `id=N 类名` + `{ ... }` 嵌套块，**缩进 2 空格/层、封顶 24 空格**（对齐 VSG）。读端对象流程：`id=N` → 查 `object_id_map`（命中即引用去重）→ 类名 → `ObjectFactory::create` → `match("{")` → `object->read` → `match("}")`；**先入 map 再填充**（对象自引用时内层 read 能取回外层，对齐 VSG）。`_read_object_id` 用 `std::from_chars`（不抛异常，asg 禁用异常；VSG 用 stringstream>> 语义等价）。
- **BinaryInput/BinaryOutput（二进制格式）**：`match_property_name` 恒 true、`write_property_name`/`write_end_of_line` 空操作（不写盘）；数值**内存原样字节**（原生字节序，同机 round-trip；跨端字节序问题与 VSG 一致不处理）；字符串 **uint32 长度前缀 + 原始字节**；对象：uint32 ID + 类名字符串。
- **引用去重（两端对称）**：Output 构造预置 `object_id_map[nullptr] = 0`；首次写对象分配自增 ID 写全文，已见对象只写 ID 引用；读端 `object_id_map[id]` 命中直接返回已建实例（0 号即 nullptr）。nullptr 写读往返为空。
- **类名体系对齐（构建期实测抓出，根因在 class_name）**：`Inherit` **不提供** `class_name()`（inherit.h 约定派生类自备），`IoOptions` 此前未 override → 写盘类名错为 `"asg::Object"`，读端 create 到 Object 实例、`Object::read` 空实现不消费属性 → round-trip 全部错位。修复：`IoOptions::class_name()` override 返回 `"asg::IoOptions"`（对齐 Group 模式）。
- **ObjectFactory 剥前缀兜底（随阶段 8 引入）**：`class_name()` 约定返回完整名（`"asg::IoOptions"`，Group/ui 事件同款），而注册 key 是 `type_name<T>()` 去前缀名（`"IoOptions"`）——`create()` 未命中时剥离 `"asg::"` 前缀再查一次（兼容 ui 域等完整名 class_name 的序列化，见 13_ui_mapping）。**注意**：`create()` 仅命中 ObjectFactory 注册的类型，测试/阶段 9 需自行 `add<T>()` 注册可序列化类型。
- **格式类析构 public（有意差异）**：VSG 原版格式类继承 `Inherit`（protected 析构），asg 的格式类非 ref_ptr 侵入式管理对象，析构放 public 允许栈上/裸使用（与 StubInput 测试模式一致）。
- **裁剪项**：wstring/long double 通道（asg Input/Output 无）、`objectID()` 虚函数（asg 无版本协商与跨 DSO 查询消费者，改格式类私有辅助）、AsciiOutput 可调 precision 成员（常量硬编码，无外部消费者）。
- **已知限制（阶段 9 已决策）**：asg Input/Output 的通用模板 `read/write(num, T*)` 对无 `read/write` 成员的自定义 POD 走**逐字节**通道（reinterpret 到 uint8_t）。阶段 9 回补 vec3 便捷通道后，坐标类数据（Geometry 顶点、`Array<vec3>`）走逐分量可读路径；**其余 POD（如自定 struct 数组）仍走逐字节**——ascii 下膨胀为 0-255 字节数字、跨平台依赖 sizeof/字节序一致。当前无此类消费者，遇真实需求时按需补便捷重载（见「引爆全库（阶段 9）」）。
- **测试**（9 用例 27 断言）：`IoOptions` round-trip（ascii/binary）、共享引用去重（写同一对象两次 + nullptr → 读回同一实例）、字符串转义（含引号/反斜杠/真实换行逐字符往返）、数值通道 + NaN 兜底（读回 0.0）、未注册类名 → 空、AsciiOutput 文本形态锚点断言。

### 引爆全库（阶段 9）

各域为序列化补 `read`/`write`/`compare`,树级 round-trip 验收:AsciiOutput 写树 → AsciiInput 读回 → compare 相等(binary 同)。这是 io 域收尾——阶段 8 记录的「vec 数组序列化决策点」在此落定。

- **vec3 便捷通道回补(决策点落定)**：Input/Output 各加纯虚 `read(size_t, vec3*)`/`write(size_t, const vec3*)`,4 个格式类实现。**ascii 逐分量走 float 通道**(每分量一值、precision 6、每行 12 值换行计数、NaN 兜底全部复用);**binary 逐字节**(vec3 是 3×float 连续无 padding,与 float 连续布局等价,直接 `_read`/`_write`)。理由:① ascii 格式的可读设计目标(阶段 8 投入)对坐标数据必须成立——逐字节通道下顶点坐标膨胀为 0-255 数字、完全不可读;② 对齐 VSG 已验证模式;③ 里程碑 C 的 Geometry 分离数组(`Array<vec3>`)必然需要,现在补为 C 铺路。**只补 vec3**(当前唯一消费者:Geometry position/color + `Vec3Array`);vec2/vec4/mat/quat/box/plane/sphere 无消费者仍裁。
- **Group 序列化 + 三态 compare**：`read`/`write` 显式循环(`child_count` + 逐个 `read_object<Node>("child")`/`write_object`),**未回补 readObjects/writeObjects 容器模板**(显式循环最简,语义等价 VSG 容器版,见「Input/Output（阶段 6）」裁剪项)。`compare`:Node::compare(类型 + 元数据)后比较子节点容器——数量三态优先,逐元素 ref_ptr 解引用递归 compare(双空/一空/内容差异,对齐 VSG `compare_pointer_container` 语义;asg compare.h 的 `compare_pointer` 是 bool 语义不同,故内联实现)。
- **Geometry 序列化 + 三态 compare**：交错 Vertex 当前布局(`vertex_count` + 逐顶点 `position`/`color` 经 `read_value<vec3>`/`write_value<vec3>` 便捷通道)。`compare`:顶点数量 + 逐顶点逐分量**精确比较**(`==`)。注意:**浮点精确比较仅对 round-trip 逐位一致的值成立**——binary 天然满足,ascii 6 位精度下测试须选用可精确表示的值(整数/二分值);真实数据经 ascii 有微误差时需容差比较(compare.h 的 `compare_value` 已备),当前无此消费者。
- **`ObjectFactory` 库内注册公共类型**：`add<Group>()`/`add<Geometry>()`/`add<Vec3Array>()`(构造函数集中注册,对齐 VSG 模式);io 内部类 `IoOptions` 由消费方按需注册(测试自足注册)。**注意**:测试的 `register_io_round_trip_types()` 会 `clear()` 后重建,须自行补注册库内类型。
- **修复 `Input::read_object` 裸指针转换(阶段 6 潜伏,阶段 9 首用暴露)**：`Object::cast<T>()` 返回裸指针 `T*`(object.h,VSG 同款),`arg = obj->cast<T>()` 赋给 `ref_ptr<T>&` 编译失败(explicit 构造)。阶段 6 无 read_object 消费者,模板懒实例化未暴露;Group 首个使用触发。改 `arg = ref_ptr<T>(obj->cast<T>())`。
- **修复 `type_name` 的 MSVC 嵌套模板空格(构建期抓出,根因在类型名规范化)**：MSVC `typeid` 名对嵌套模板产生 `> >`(带空格),`type_name<Array<Vec3<float>>>()` 返回 `Array<Vec3<float> >`(内部含空格)——ascii 格式按 `istream >>` 分词把类名截断成 `Array<Vec3<float>`,ObjectFactory::create 未命中(binary 长度前缀无此问题,仅 ascii 失败)。修复:`strip_qualifiers` 规范化 `> >` → `>>`(对 GCC/Clang demangle 幂等安全)。这是**平台可移植性陷阱**:模板类序列化类名必须是无空格 token。
- **Node 零改动**：无成员,read/write 走 Object 空实现、compare 走 Object 类型比较。
- **裁剪记录**：~~`MipmapLayout` read/write 仍裁~~（**已随类型删除**，2026-09-18 D92）(Data::read/write 不碰 auxiliary);app 域(View/Camera/LookAt 等)序列化裁(场景持久化无消费者,属里程碑 D 决策点);ui 事件类不序列化(纯事件数据,见 13_ui_mapping);vec2/vec4/Quat/Mat 便捷重载裁(无消费者,里程碑 C 按需)。
- **测试**（5 用例 27 断言）：vec3 便捷通道 round-trip（ascii/binary 逐位一致）、Ascii 树级 round-trip（Group{Geometry, Geometry, Group{共享 Geometry}} → compare 相等 + 共享引用去重读回同一实例）、Binary 树级 round-trip、树 compare 内容差异（顶点内容 / 子节点数量）、`Vec3Array` 真格式 round-trip（阶段 6 只以 Stub 验证回调链,这里用 ascii/binary 真格式验证 Data + count + 逐元素 vec3 通道完整往返）。

## 阶段 1 遗留待补（依赖后续阶段）

| 项 | 阻塞于 | 说明 |
|----|--------|------|
| ~~`find_file(filename, options)` 的 options 分支~~ | ~~阶段 5（Options 域）~~ | ✅ 已补（阶段 5 落地时按原版实现 callback 分流、paths 搜索、check_filename_hint 顺序控制） |
| ~~`make_directory` 的失败日志~~ | ~~阶段 3（Logger）~~ | ✅ 已补（阶段 3 落地时接入 `asg::debug`，输出路径与 errno） |

## Logger 的 fatal 语义决策（已定）

VSG 的 `StdLogger::fatal_implementation` 是「输出 + `throw vsg::Exception`」，依赖调用方 try/catch。asg 禁用异常，**必须重定义 fatal 语义**。四个候选与结论：

| 方案 | 行为 | 结论 |
|------|------|------|
| `abort()` | 全配置终止进程 | ❌ **否决**：asg 是 SHARED 库，不得擅自终止宿主进程 |
| `assert(false)` | Debug 终止，Release 因 `NDEBUG` 失效 | ❌ 语义分裂：Release 下 fatal 退化为普通 error |
| **仅输出，不终止** | 永不终止 | ✅ **采纳** |
| 仅输出 + 可配置 fatal handler | 默认安全，宿主可安装 `abort` | ➖ 演进选项，当前无需求 |

**采纳「仅输出」的理由**：

1. **库不得终止宿主进程**——Google Style Guide 明令禁止库调用 `exit`/`abort`。fatal 是**运行时路径**，与 `assert`（Debug 暴露程序员 bug、Release 自动关闭）性质不同，不能借用它。
2. **与 asg 既有错误处理一致**——`backend/render_engine.cpp` 全用 `return false`（14 处，零 assert/throw）。logger 用 `fatal` **告知严重性**，处置权始终在调用方。
3. **fatal 仍有独立价值**：级别过滤（`LOGGER_FATAL` 高于 `LOGGER_ERROR`）+ 专属前缀。三方使用者看到 fatal 即知「库认为事态严重」，可自行选择优雅退出、切换后端或保存数据。
4. 符合 AGENTS.md 准则 2（不为将来需求引入 `std::function` handler）。

**阶段 3 实现 Logger 时按此执行**：`fatal_implementation` 只输出，不抛异常、不终止。
