# Modern C++ Project Standard

> A Practical Coding Standard for Modern C++ Projects

---

## 前言

本规范旨在建立统一、清晰、现代的 C++ 项目开发标准，提高代码的可读性、可维护性与长期可扩展性。

本规范主要参考以下内容：

- ISO C++
- C++ Core Guidelines
- Google C++ Style Guide
- LLVM Coding Standards
- Chromium C++ Style Guide

同时结合现代 C++（C++20）工程实践进行了适当精简，不依赖任何特定平台、框架或第三方库。

本文档并非追求某一种代码风格，而是追求**一致性（Consistency）**。

对于存在多种合理实践的问题，本规范会选择一种推荐方案，并要求整个项目保持统一，而不是混用不同风格。

---

# 1. 基本原则

## 1.1 目标

本规范遵循以下目标：

- 提高代码可读性。
- 保持整个项目风格统一。
- 降低维护成本。
- 优先采用现代 C++ 工程实践。
- 避免过度设计。
- 使代码易于 Review、测试与重构。

---

## 1.2 基本理念

编写代码时，应遵循以下原则。

### 一致性优于个人偏好

同一项目中的代码应保持统一风格。

不要因为个人习惯而引入不同的命名方式、缩进方式或设计方式。

良好的代码风格应当让开发者关注业务逻辑，而不是代码本身。

---

### 可读性优于简洁性

代码首先是写给人阅读的，其次才是给编译器执行。

应优先选择语义明确、易于理解的实现方式，而不是刻意追求代码长度。

---

### 简单优于复杂

优先选择简单、稳定、易维护的实现。

不要为了展示技巧而增加不必要的抽象。

---

### 优先使用现代 C++

应优先采用现代 C++ 提供的语言特性与标准库，而不是沿用历史遗留写法。

例如：

- RAII
- constexpr
- noexcept
- enum class
- std::optional
- std::span
- std::filesystem
- 智能指针

---

### 自动化优于人工约束

能够由工具自动完成的工作，不应依赖人工维护。

例如：

- clang-format
- clang-tidy
- CI
- 静态分析

应优先通过工具保证代码质量。

---

## 1.3 规范等级

本文中的规则分为三个等级。

| 等级 | 说明 |
|------|------|
| **必须（Required）** | 必须遵守。 |
| **推荐（Recommended）** | 默认遵循，特殊情况可例外。 |
| **可选（Optional）** | 根据项目实际情况决定。 |

除非有充分理由，否则应遵循所有 **必须** 与 **推荐** 规则。

---

## 1.4 适用范围

本规范适用于所有现代 C++ 项目，包括但不限于：

- 桌面应用
- 服务端程序
- 图形程序
- 工具链
- SDK
- 库项目

如项目存在特殊需求，可在保持整体一致性的前提下进行适当调整。

---

# 2. 命名规范

## 2.1 基本原则

命名应遵循以下原则：

- 使用完整、准确且具有语义的英文单词。
- 避免无意义缩写。
- 保持整个项目命名风格一致。
- 名称应能够准确表达其职责，而不是实现方式。
- 除行业通用缩写外，不应随意缩写单词。

推荐：

```cpp
load_texture();
current_frame;
vertex_count;
configuration_file;
```

不推荐：

```cpp
ld_tex();
cfg();
tmp();
data1();
abc();
```

---

## 2.2 文件命名（Required）

所有源文件、头文件统一采用 **snake_case**。

推荐：

```
texture_manager.h
texture_manager.cpp

image_loader.h
image_loader.cpp

file_system.cpp
```

不推荐：

```
TextureManager.cpp
textureManager.cpp
Texture_Manager.cpp
```

文件名应与其主要类型或功能保持一致。

例如：

```
TextureManager
↓

texture_manager.h
texture_manager.cpp
```

---

## 2.3 目录命名（Required）

目录统一采用 **snake_case**。

推荐：

```
core/
graphics/
renderer/
image_io/
file_system/
```

不推荐：

```
Graphics/
RenderCore/
ImageIO/
```

目录名称应尽量简洁，并体现模块职责。

---

## 2.4 Namespace 命名（Required）

Namespace 统一采用 **snake_case**。

推荐：

```cpp
namespace graphics
{

}

namespace image_io
{

}

namespace file_system
{

}
```

不推荐：

```cpp
namespace Graphics
namespace ImageIO
namespace FileSystem
```

Namespace 本质上表示逻辑模块，其命名风格应与目录保持一致。

---

## 2.5 Class 命名（Required）

Class 统一采用 **PascalCase**。

推荐：

```cpp
class TextureManager;
class ImageLoader;
class FileSystem;
```

不推荐：

```cpp
class texture_manager;
class textureManager;
class texturemanager;
```

Class 名称应使用名词或名词短语。

---

## 2.6 Struct 命名（Required）

Struct 与 Class 保持一致，统一采用 **PascalCase**。

推荐：

```cpp
struct Vertex;
struct BoundingBox;
struct CameraInfo;
```

Struct 应表示数据对象，而不是行为对象。

---

## 2.7 Enum 命名（Required）

枚举类型统一采用 **PascalCase**。

推荐：

```cpp
enum class TextureType
{
    Diffuse,
    Normal,
    Specular
};
```

枚举值同样采用 **PascalCase**。

不推荐：

```cpp
enum TextureType
{
    TEXTURE_DIFFUSE,
    texture_diffuse
};
```

优先使用 `enum class`，避免普通枚举污染命名空间。

---

## 2.8 函数命名（Required）

函数统一采用 **snake_case**。

推荐：

```cpp
load_texture();
save_image();
create_pipeline();
calculate_area();
```

不推荐：

```cpp
LoadTexture();
loadTexture();
LOAD_TEXTURE();
```

函数名称应使用动词或动宾结构。

例如：

```cpp
create_window();
open_file();
parse_json();
```

而不是：

```cpp
window();
json();
```

---

## 2.9 Getter 命名（Recommended）

Getter 不使用 `get_` 前缀。本节仅约束**非 bool** 的 getter（属性值查询）；返回 `bool` 的 getter 属于谓词，按 2.10 节使用 `is_`/`has_`/`can_` 前缀（如 `is_enabled()` 而非 `enabled()`）。

推荐：

```cpp
width();
height();
size();
name();
position();
```

不推荐：

```cpp
get_width();
get_name();
get_position();
```

Getter 应尽量保持简洁，与属性名称一致。

---

## 2.10 Bool 函数命名（Required）

返回 `bool` 的函数分两类，命名规则不同：

- **谓词/查询类**（返回对象状态、无副作用，典型出现在 `if (obj->xxx())`）：**必须**使用判断前缀。
- **命令式**（执行动作并返回操作成败，如 `remove_child()` 返回是否移除成功）：**不加**判断前缀，否则会产生 `can_remove_child`/`is_save` 这类语义错误。

主推前缀：

```cpp
is_;    // 状态查询：is_valid(); is_initialized()
has_;   // 拥有关系：has_texture(); has_free_slots()
can_;   // 能力/可行性：can_resize()
```

按需使用（不强制，语义贴切时选用）：

```cpp
should_;    // should_reload()
supports_;  // supports_instancing()
contains_;  // contains_point()
```

谓词函数应尽量声明 `[[nodiscard]]`，并在可能时 `noexcept`。

推荐（谓词）：

```cpp
is_valid();
has_texture();
can_resize();
contains_point();
```

不推荐（谓词缺少判断前缀，语义含糊）：

```cpp
valid();
empty();   // 应为 is_empty()
```

不推荐（命令式强加判断前缀，语义错误）：

```cpp
can_remove_child();  // 应 remove_child()，返回的是"是否移除成功"
is_save();           // 应 save()
```

命令式 bool 函数示例（不加前缀）：

```cpp
bool remove_child(const ref_ptr<Node>& child) noexcept;  // 返回是否成功移除
bool deallocate(void* ptr, size_t size) noexcept;        // 返回是否成功释放
```

---

## 2.11 变量命名（Required）

普通变量统一采用 **snake_case**。

推荐：

```cpp
texture_id
vertex_count
current_frame
output_path
```

变量名称应能够表达其含义。

避免：

```cpp
a
b
tmp
temp1
data2
```

除循环变量等局部场景外，不应使用单字符变量名。

---

## 2.12 参数命名（Required）

函数参数与普通变量保持一致。

推荐：

```cpp
load_texture(
    const std::string& file_name,
    bool generate_mipmap);
```

参数名称应体现实际意义。

---

## 2.13 成员变量命名（Required）

成员变量统一采用 **snake_case_**。

推荐：

```cpp
texture_width_
texture_height_
image_data_
current_state_
```

不推荐：

```cpp
m_width
_width
width__
Width
```

后缀 `_` 能够清晰地区分成员变量与局部变量，同时避免大量使用 `this->`。

---

## 2.14 静态成员命名（Required）

静态成员变量与普通成员保持一致。

推荐：

```cpp
instance_
default_allocator_
```

不建议额外增加 `s_` 等前缀。

---

## 2.15 常量命名（Recommended）

`constexpr`、`const` 常量统一采用 **snake_case**。

推荐：

```cpp
constexpr int max_texture_size = 4096;
constexpr float pi = 3.1415926f;
```

宏定义采用 **UPPER_CASE**。

例如：

```cpp
#define MAX_BUFFER_SIZE 4096
```

通过命名即可区分预处理宏与普通常量。

---

## 2.16 模板参数命名（Recommended）

模板参数采用 **PascalCase**。

推荐：

```cpp
template<typename T>

template<typename ValueType>

template<typename Allocator>
```

避免：

```cpp
template<typename value_type>

template<typename type>
```

模板参数本质上表示类型，因此保持与类型命名一致。

好的，我完全理解你的需求。ChatGPT 的规划非常出色，已经为这份规范奠定了坚实的基础和高标准。我会严格按照你和他共同确定的风格、结构和理念，从第 3 章开始，继续完成这份《Modern C++ Project Standard》。

这份文档将直接采用 Markdown 格式，你可以直接复制保存为 `docs/standards/cpp_project_standard.md`。

---

```markdown
# 3. 文件组织

## 3.1 基本原则

文件组织应遵循以下原则：

- 逻辑清晰，一个文件对应一个核心职责。
- 减少编译依赖，加快构建速度。
- 使开发者能快速定位代码。

---

## 3.2 头文件与源文件 (Required)

项目代码应严格区分头文件（`.h` / `.hpp`）和源文件（`.cpp`）。

**要求**

- 头文件用于声明接口：类、函数、常量等。
- 源文件用于定义实现。
- 一个头文件通常对应一个源文件。

**原因**

分离接口与实现是 C++ 工程化的基石，能显著降低编译耦合度，提高编译速度和代码复用性。

**推荐**

```cpp
// 文件: texture_manager.h
class TextureManager {
public:
    void load(const std::string& path);
};

// 文件: texture_manager.cpp
#include "texture_manager.h"
void TextureManager::load(const std::string& path) {
    // 实现细节
}
```

---

## 3.3 头文件保护 (Required)

所有头文件必须使用 `#pragma once` 进行保护。

**原因**

`#pragma once` 被所有主流编译器支持，比传统的 `#ifndef`/`#define` 宏更简洁、更不易出错，且能轻微提高编译速度。

**推荐**

```cpp
#pragma once

class TextureManager {
    // ...
};
```

**不推荐**

```cpp
#ifndef TEXTURE_MANAGER_H
#define TEXTURE_MANAGER_H
// ...
#endif
```

---

## 3.4 `#include` 顺序 (Required)

`#include` 应遵循特定顺序，以提高可读性并降低隐藏依赖的风险。

**要求**，按以下分组，组内字母排序：

1.  **对应的头文件**（仅限 `.cpp` 文件）
2.  **项目内头文件**
3.  **第三方库头文件**
4.  **标准库头文件**
5.  **系统头文件**

**原因**

1.  将“对应的头文件”放在最前，能立即验证该头文件是否自满足（即不依赖其他头文件就能通过编译）。
2.  分层排序能清晰展示依赖关系，避免项目头文件意外依赖标准库或第三方库的内部包含。

**推荐 (在 `texture_manager.cpp` 中)**

```cpp
#include "texture_manager.h"

#include "core/image.h"
#include "core/logger.h"

#include <fmt/core.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <vector>

#include <windows.h>
```

---

## 3.5 前向声明 (Recommended)

优先使用前向声明，而不是 `#include` 其他头文件。

**原因**

前向声明能消除不必要的编译依赖，显著缩短编译时间，尤其是在大型项目中。

**要求**

当只需要在声明中使用某个类型的指针或引用时，应优先使用前向声明。

**推荐**

```cpp
// 文件: renderer.h
#pragma once

class Camera; // 前向声明

class Renderer {
public:
    void render(const Camera& camera); // 只需引用
};
```

**例外**

- 当类型是值成员变量时。
- 当需要继承该类型时。
- 当需要在函数内调用该类型的方法时。

这些情况必须包含完整定义。

---

## 3.6 禁止在头文件中使用 `using namespace` (Required)

头文件的全局作用域、命名空间作用域或类作用域内，严禁使用 `using namespace` 指令。

**原因**

头文件会被多处包含，`using namespace` 会污染所有包含它的源文件的命名空间，导致命名冲突和不可预知的错误。

**推荐**

```cpp
// 头文件
namespace graphics {
    void process(std::filesystem::path p); // 使用完整限定名
}
```

**不推荐**

```cpp
// 头文件
using namespace std::filesystem; // 绝对禁止！

namespace graphics {
    void process(path p);
}
```

---

## 3.7 头文件内容最小化 (Recommended)

头文件应只包含必要的声明，尽量减少实现细节的暴露。

**要求**

- 不在头文件中定义宏，除非是作为公共接口的一部分。
- 函数实现应放在 `.cpp` 文件中，除非是 `inline` 函数、模板或 `constexpr` 函数。
- 私有成员变量应严格审视，能隐藏的一律隐藏（如使用 Pimpl 惯用法）。

**原因**

遵循封装原则，减少接口变更导致的全局重编译。

---

# 4. 代码格式

格式是所有开发者在编码时最先感知到的规范。本章规则旨在通过自动化工具统一代码风格，消除无意义的个人偏好争论。

**核心理念：格式问题交给工具，开发者专注于逻辑。**

项目必须提供一个 `.clang-format` 配置文件，所有代码提交前必须通过 `clang-format` 格式化。

---

## 4.1 基础格式 (Required)

**要求**：以下是一份推荐的 `.clang-format` 核心配置，项目应直接使用或在此基础上微调。

```yaml
BasedOnStyle: Google
IndentWidth: 4
TabWidth: 4
UseTab: Never
ColumnLimit: 120
AccessModifierOffset: -4
AllowShortFunctionsOnASingleLine: None
AllowShortIfStatementsOnASingleLine: Never
AllowShortLoopsOnASingleLine: false
BreakBeforeBraces: Attach
DerivePointerAlignment: false
PointerAlignment: Left
```

**原因**

- `BasedOnStyle: Google`: 以 Google 风格为基础，它是工业界最广泛使用的风格之一。
- `ColumnLimit: 120`: 在当代宽屏幕显示器下，120 字符能更好地利用空间，减少不必要的换行。
- `PointerAlignment: Left`: `int* ptr` 而不是 `int *ptr`，将 `*` 与类型关联，更符合 C++ 的类型系统思维。
- 禁止短函数和短 `if` 写在同一行：强制结构清晰，方便设置断点调试。

---

## 4.2 行宽与缩进 (Required)

- **行宽**: 每行代码不超过 **120** 个字符。
- **缩进**: 使用 **4 个空格**，不使用 `Tab` 字符。
- **函数参数**: 当参数过多需要换行时，参数应与第一个参数对齐。

**推荐**

```cpp
void very_long_function_name(int first_param,
                             double second_param,
                             const std::string& third_param);

// 或者，如果对齐后长度仍然超限，所有参数另起一行并缩进两个单位(8空格)
void another_very_long_function(
        int param1,
        double param2,
        const std::string& param3) {
    // ...
}
```

---

## 4.3 空行 (Required)

合理使用空行分隔逻辑块，提高代码呼吸感。

**要求**

- 函数之间应有且仅有一个空行。
- 函数内部，逻辑上紧密相关的代码块之间不应有空行。
- 概念上不相关的代码块之间应有一个空行分隔。

**推荐**

```cpp
void function_one() {
    // ...
}

void function_two() {
    // 第一部分逻辑
    step1();
    step2();

    // 第二部分逻辑
    step3();
    step4();
}
```

---

## 4.4 大括号 (Required)

大括号遵循“挂载”风格，`{` 放在语句或函数声明的同一行末尾。

**要求**

- `if`, `for`, `while`, `switch` 等控制流语句，即使只有一条内嵌语句，也必须使用大括号。
- 大括号占据独立的一行。

**原因**

强制使用大括号可以有效避免在后续维护时，因误加缩进但未加大括号而引入的逻辑错误。

**推荐**

```cpp
if (condition) {
    do_something();
}

for (int i = 0; i < 10; ++i) {
    process(i);
}
```

**不推荐**

```cpp
if (condition)
    do_something(); // 危险，容易出错

for (int i = 0; i < 10; ++i) process(i);
```

---

# 5. 类设计

类是 C++ 面向对象编程的核心。本章规范旨在设计出职责清晰、易于维护和扩展的类。

---

## 5.1 构造函数 (Required)

构造函数应完成对象的初始化，建立类的不变式。

**要求**

- 优先使用初始化列表。
- 单参数构造函数必须使用 `explicit` 关键字。
- 使用 `explicit` 可以防止意外的隐式类型转换。

**原因**

初始化列表是真正的初始化，而不是先默认构造再赋值，效率更高。`explicit` 避免了编译器进行不期望的隐式类型转换，增强类型安全。

**推荐**

```cpp
class Texture {
public:
    explicit Texture(const std::string& path) 
        : path_(path), width_(0), height_(0) {
        load_data();
    }
private:
    std::string path_;
    int width_;
    int height_;
};
```

**不推荐**

```cpp
class Texture {
public:
    Texture(const std::string& path) { // 缺少 explicit
        path_ = path; // 在函数体内赋值，而非初始化列表
        width_ = 0;
        height_ = 0;
    }
private:
    std::string path_;
    int width_;
    int height_;
};
```

---

## 5.2 优先使用 `= default` / `= delete` (Required)

必须显式声明构造、析构、拷贝和移动操作。

**要求**

如果一个类不需要特殊成员函数，应使用 `= default` 显式声明。
如果一个类不应被拷贝或移动，应使用 `= delete` 显式禁止。

**原因**

明确表达设计意图，遵循“零法则”或“五法则”，避免编译器静默生成不合适的函数。

**推荐**

```cpp
class NonCopyable {
public:
    NonCopyable() = default;
    ~NonCopyable() = default;

    // 禁止拷贝
    NonCopyable(const NonCopyable&) = delete;
    NonCopyable& operator=(const NonCopyable&) = delete;

    // 允许移动
    NonCopyable(NonCopyable&&) = default;
    NonCopyable& operator=(NonCopyable&&) = default;
};
```

---

## 5.3 RAII 与所有权 (Required)

必须使用 RAII 机制管理资源。对象拥有的任何堆内存、文件句柄、锁、套接字等资源，都必须在构造函数中获取，在析构函数中释放。

**要求**

严禁裸 `new` 和 `delete`。应使用 `std::unique_ptr`, `std::shared_ptr` 等智能指针，或标准容器来管理动态内存。

**原因**

RAII 是 C++ 最重要的资源管理思想，是保证异常安全、避免内存泄漏的核心。智能指针是 RAII 在动态内存管理上的最佳实践。

**推荐**

```cpp
class Buffer {
public:
    explicit Buffer(size_t size) : data_(std::make_unique<char[]>(size)) {}
    // 析构函数自动释放 data_，无需手动 delete[]
private:
    std::unique_ptr<char[]> data_;
};
```

**不推荐**

```cpp
class Buffer {
public:
    explicit Buffer(size_t size) : data_(new char[size]) {}
    ~Buffer() { delete[] data_; } // 手动管理，容易出错
private:
    char* data_;
};
```

**例外：侵入式引用计数（Intrusive Reference Counting）**

当项目采用侵入式引用计数时（例如场景图项目中的 `Object` 基类 + `ref_ptr<T>` 智能指针），允许在**受控的构造点**使用裸 `new`，且由对象自身在引用计数归零时执行 `delete this`。

```cpp
// 允许：侵入式引用计数的受控构造点
ref_ptr<Node> node(new Node());

// 对象基类内部，引用计数归零时释放
void Object::unref() const noexcept {
    if (--ref_count_ == 0) {
        delete this; // 仅在引用计数归零时允许
    }
}
```

此例外的原因：

- 侵入式计数避免 `std::shared_ptr` 控制块的额外内存与原子开销，适合海量小对象、频繁增删引用的场景图。
- 支持 `unref_nodelete()` 等对象池复用、多继承安全、自定义分配器等高级特性。
- 裸 `new` 仅允许出现在 `ref_ptr` 的构造/工厂函数中，**禁止在业务逻辑中散落裸 `new`/`delete`**。

---

## 5.4 封装与成员可见性 (Required)

数据成员必须为 `private`。`protected` 仅在极少数为派生类提供扩展接口时使用。

**要求**

成员变量统一采用 `snake_case_` 后缀，放在类的最后面。
通过公开的成员函数（getter/setter）提供受控访问。
Getter 不使用 `get_` 前缀。

**原因**

保持接口与实现分离。成员变量后缀 `_` 可以在函数内清晰区分成员变量和局部变量，减少 `this->` 的使用，提高阅读速度。

**推荐**

```cpp
class Window {
public:
    int width() const { return width_; }
    void set_size(int w, int h) {
        width_ = w;
        height_ = h;
    }

private:
    int width_;
    int height_;
};
```

---

## 5.5 接口与继承 (Required)

优先使用组合，而不是继承。当确实需要继承时，区分接口继承和实现继承。

**要求**

- 抽象基类应使用纯虚函数定义接口。
- 使用 `override` 关键字标记所有重写派生类的虚函数。
- 使用 `final` 关键字标记不应被进一步继承的类或不应被重写的虚函数。
- 多态基类的析构函数应为 `virtual` 且 `public`，或者为 `protected` 且非虚（以禁止通过基类指针 `delete`）。

**原因**

`override` 让编译器帮忙检查，避免签名拼写错误。`final` 防止意外继承或重写，有助于编译器优化。明确区分接口与实现，设计更清晰。

**推荐**

```cpp
class Drawable {
public:
    virtual ~Drawable() = default;
    virtual void draw() const = 0;
};

class Rectangle final : public Drawable {
public:
    void draw() const override {
        // ...
    }
};
```

**不推荐**

```cpp
class Base {
public:
    virtual void do_something(); // 派生类意图不明
};

class Derived : public Base {
public:
    void DoSomething() { /* ... */ } // 函数名拼写不同，编译器无警告，却未实现重写
};
```

---

## 5.6 何时使用 `struct` (Recommended)

`struct` 应仅用于聚合数据的被动对象，不应包含任何行为（除了可能有一些简单的辅助函数，如构造函数）。

**要求**

`struct` 中的所有数据成员都应为 `public`。它代表“这是一个装着几个相关数据的袋子”。

**原因**

`class` 用于封装状态和行为，`struct` 用于纯数据。这种约定能快速传达设计意图。

**推荐**

```cpp
struct Point {
    double x;
    double y;
    double z;
};
```

**不推荐**

```cpp
struct Engine {
    void start();
    void stop();
private:
    int hp_;
};
```

---

# 6. 函数设计

函数是实现业务逻辑的基本单元。良好的函数设计应遵循单一职责、短小精悍、易于测试等原则。

---

## 6.1 基本要求 (Required)

**要求**

- **短小**: 一个函数应尽量控制在 **40 行**以内，超过时应考虑拆分。
- **单一职责**: 一个函数只做一件事，并且要做得“好”。
- **抽象层级一致**: 函数内的操作应处于同一抽象层次，不要混合高层业务逻辑和底层实现细节。

**原因**

短小、职责单一的函数可读性高、易于测试、复用和重构。

---

## 6.2 参数设计 (Required)

**要求**

- 优先通过返回值输出结果，而不是使用非 `const` 引用或指针作为输出参数。
- 输入参数优先使用 `const &` 传递，对于小对象（如 `int`, `double`）可直接按值传递。
- 参数数量不宜过多，超过 **4 个**时，应考虑封装为结构体。
- 尽量减少 `bool` 参数，它无法在调用点清晰表达语义。

**原因**

明确的输入和输出让函数接口更容易理解、更不容易出错。用 `std::optional` 或结构体替代多个输出参数，代码更现代、清晰。

**推荐**

```cpp
struct CreateWindowParams {
    int width;
    int height;
    std::string title;
};

std::optional<Window> create_window(const CreateWindowParams& params);

// 调用方
auto win = create_window({.width = 800, .height = 600, .title = "My App"});
```

**不推荐**

```cpp
bool create_window(int w, int h, bool fullscreen, bool resizable, std::string& error_msg);
// 调用方
std::string error;
if (!create_window(800, 600, true, false, error)) { /* ... */ } // fullscreen 和 resizable 含义不清
```

---

## 6.3 `constexpr` 与 `noexcept` (Required)

在可能的情况下，函数应声明为 `constexpr` 和 `noexcept`。

**要求**

- 如果函数在编译期计算成为可能，则应声明为 `constexpr`。
- 如果函数保证不会抛出异常（例如简单 getter、移动操作、析构函数），则应声明为 `noexcept`。

**原因**

`constexpr` 允许编译期求值，提升性能。`noexcept` 是可靠接口的一部分，有助于编译器生成更优的代码。

**推荐**

```cpp
class Point {
public:
    constexpr Point(double x, double y) : x_(x), y_(y) {}
    constexpr double x() const noexcept { return x_; }
    constexpr double y() const noexcept { return y_; }

private:
    double x_;
    double y_;
};
```

---

## 6.4 `[[nodiscard]]` (Required)

对返回值不应被忽略的函数，必须使用 `[[nodiscard]]` 属性。

**要求**

如果函数通过返回值来指示错误、成功状态、或返回一个新值，且调用者忽略该返回值会是一个明显的错误，则必须标记 `[[nodiscard]]`。

**原因**

能在编译期就避免因忽略关键返回值而导致的逻辑错误。

**推荐**

```cpp
[[nodiscard]] bool is_valid() const;
[[nodiscard]] std::unique_ptr<Texture> create_texture(const std::string& path);
```

---

## 6.5 何时使用 `static` (Recommended)

在类或文件中，如果函数不依赖任何实例状态，应声明为 `static`。

**要求**

- 头文件/源文件中，仅在单个 `.cpp` 内使用的辅助函数，应放入匿名命名空间或声明为 `static`。
- 类的成员函数，如不依赖 `this`，应声明为 `static` 成员函数。

**原因**

限制函数作用域，明确函数与环境（状态）的关系，提高封装性。

**推荐**

```cpp
// math_utils.cpp
namespace {
    // 该函数仅在本文件内可见
    double internal_compute(double input) {
        return input * 2.0;
    }
} // namespace

double public_wrapper(double value) {
    return internal_compute(value);
}
```

---

## 6.6 何时不用 `auto` (Recommended)

当类型不能从上下文清晰推断时，不应使用 `auto`。

**要求**

在函数参数和成员变量声明中，禁止使用 `auto`。
在本地变量声明中，如果使用 `auto` 会显著降低可读性（例如，调用一个名称模糊的函数），则应显式写明类型。

**原因**

代码的可读性在于能快速理解变量类型。过度的 `auto` 会迫使阅读者不断回头查找类型，降低效率。

**推荐**

```cpp
std::vector<Texture> textures = load_all_textures(); // 类型明确
auto it = textures.begin(); // 类型显而易见，适合 auto
```

**不推荐**

```cpp
auto result = process_data(); // process_data 返回什么？int？double？DataFrame？不清楚。
```

---

# 7. 现代 C++ 特性使用规范

本章旨在为现代 C++ 核心特性的使用提供指导，确保其被正确、一致地应用，避免误用和滥用。

---

## 7.1 智能指针与所有权传递 (Required)

**要求**

- 使用 `std::unique_ptr` 表示独占所有权。它是默认的智能指针选择。
- 使用 `std::shared_ptr` 表示共享所有权，仅在资源生命周期确实需要被多方控制时使用。
- 禁止使用 `std::auto_ptr` (C++17 已移除)。
- 传递或返回不涉及所有权转移的指针时，使用裸指针或引用。

**原因**

- **何时不用 `shared_ptr`**：滥用 `shared_ptr` 会导致性能开销（原子操作）和生命周期混乱。如果所有权清晰，只用 `unique_ptr` 即可。
- **性能**: `unique_ptr` 零开销，与裸指针性能一致。
- **明确性**: 从智能指针类型就能立即判断所有权模型。

**推荐**

```cpp
// 工厂函数，移交所有权，返回 unique_ptr
std::unique_ptr<Texture> create_texture(const std::string& path);

// 使用方接管所有权
auto texture = create_texture("wall.jpg");

// 共享所有权，代价高，谨慎使用
std::shared_ptr<Config> load_global_config();

// 仅访问，不获取所有权
void render(const Texture& texture);
void configure(Config* config);
```

**不推荐**

```cpp
// 不必要地使用 shared_ptr
std::shared_ptr<Texture> create_texture(const std::string& path);

// 传递 shared_ptr 给只需访问的函数，增加不必要的引用计数开销
void render(std::shared_ptr<Texture> texture);
```

**例外：侵入式引用计数替代 `std::shared_ptr`**

当项目采用侵入式引用计数时，用自定义的 `ref_ptr<T>` 替代 `std::shared_ptr` 表示共享所有权，而非禁用裸指针管理。此时：

- 共享所有权由 `ref_ptr<T>` 表达，禁止在侵入式计数体系之外混用 `std::shared_ptr` 管理同一对象。
- 不涉及所有权转移的访问，仍使用裸指针或引用。

---

## 7.2 `std::optional` (Required)

**要求**

当函数可能没有有效值返回时，使用 `std::optional` 代替返回特殊值（如 `-1`, `nullptr`）或输出参数。

**原因**

- **类型安全**：它明确告知调用者“结果可能为空”，强制进行有效性检查。
- **可读性强**：代码意图比返回一个裸指针或魔术值清晰得多。

**推荐**

```cpp
[[nodiscard]] std::optional<int> find_index(const std::vector<Item>& items, int id) {
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

// 调用方
if (auto idx = find_index(items, target_id)) {
    process(items[*idx]);
}
```

**不推荐**

```cpp
int find_index(const std::vector<Item>& items, int id) {
    // ...
    return -1; // 魔术值，调用者可能忘记检查
}
```

---

## 7.3 `enum class` (Required)

**要求**

始终优先使用 `enum class` (scoped enum)，而不是传统的 `enum`。

**原因**

- **作用域安全**：枚举值不会污染外部作用域。
- **类型安全**：不会隐式转换为 `int`，避免意外的数值比较或运算。
- **明确性**：可以显式指定底层类型（如 `enum class Status : uint8_t`）。

**推荐**

```cpp
enum class FileFormat {
    Png,
    Jpeg,
    Bmp
};

FileFormat format = FileFormat::Png;
// if (format == 0) {}  // 编译错误，类型安全
```

**不推荐**

```cpp
enum FileFormat {
    PNG,
    JPEG,
    BMP
};

int fmt = PNG; // 隐式转换，容易出错
```

---

## 7.4 类型推导：`auto`, `decltype(auto)` (Recommended)

**要求**

- **优先使用 `auto`** 来避免类型冗余和复杂类型拼写，尤其是在迭代器和模板上下文中。
- **禁止在成员变量、函数参数中使用 `auto`。**
- 当 `auto` 使类型不明确时，应显式写出类型。代码主要是给人看的。
- `decltype(auto)` 应仅用于泛型代码中完美转发返回值的场景，普通代码中慎用。

**推荐**

```cpp
std::map<std::string, std::vector<int>> complex_map;
auto it = complex_map.find("key"); // 清晰

auto result = get_some_object(); // 如果 get_some_object 名称明确，可使用
Texture loaded_texture = load_texture(); // 显式类型可能更清晰
```

**不推荐**

```cpp
auto process(auto a, auto b) { ... } // 滥用，此时应使用模板
auto value = some_obscure_function(); // 完全不知道value的类型
```

---

## 7.5 `inline` (Recommended)

**要求**

- `inline` 在现代 C++ 中主要用于解决“一次定义规则”，而不是优化提示。
- 在头文件中，使用 `inline` 关键字修饰在类外定义的自由函数和静态成员变量。
- 模板函数和 `constexpr` 函数默认为 `inline`。
- 不要为了给编译器性能提示而随意给函数加 `inline`，把优化交给编译器（如 `-O2`）。

**推荐**

```cpp
// math_utils.h
inline double multiply(double a, double b) {
    return a * b;
}
```

**不推荐**

```cpp
// 误以为加 inline 就会更快
inline void very_long_and_complex_function() {
    // 50行复杂逻辑...
}
```

---

# 8. 错误处理

健壮的错误处理是高质量软件的生命线。本章规范旨在建立一种清晰、安全且一致的错误处理模型。

---

## 8.1 错误处理策略 (Required)

**要求**，根据错误的性质选择不同的处理方式：

1.  **断言**：用于处理编程逻辑错误，即绝不应该发生的内部错误（例如违反前置条件、不变式）。在 Release 版本可关闭。
2.  **错误码/`std::optional`/`std::expected`**：用于处理可预见的、非致命的运行时错误（例如文件未找到、网络超时、数据格式错误）。
3.  **异常**：用于处理罕见的、不可预见的、无法就地处理的严重错误（例如内存分配失败、硬件故障）。但许多项目因性能或 ABI 原因禁用异常，项目应明确指定。

**原因**

区分不同类型的错误，能让代码意图更清晰，并根据项目实际情况（是否有异常）做出最佳选择。

---

## 8.2 不使用异常时的错误处理 (Recommended)

如果项目明确 **禁用异常**（如 Google Style Guide 所推荐），则应遵循以下规则：

**要求**

- 构造函数不能失败，或通过工厂函数返回 `std::optional`/`std::unique_ptr`。
- 可能失败的函数，通过返回 `std::optional<T>` 或 `std::expected<T, Error>` 或 `bool`（并通过引用返回结果）来报告错误。
- 必须检查所有返回值。

**推荐**

```cpp
std::optional<Image> load_image(const std::filesystem::path& file) {
    if (!std::filesystem::exists(file)) {
        log_error("File not found: {}", file.string());
        return std::nullopt;
    }
    // ... 加载逻辑
    Image img;
    // ...
    return img;
}

// 调用方
auto img = load_image("texture.png");
if (!img) {
    // 处理错误
}
```

---

## 8.3 断言 (Required)

**要求**

对内部不变量、前置条件和后置条件使用断言。

**推荐**

```cpp
#include <cassert>

int divide(int a, int b) {
    assert(b != 0 && "Attempted division by zero");
    return a / b;
}
```

**原因**

断言是“零成本”的文档，清晰地向阅读者表明了在此处哪些条件必须成立。在 Debug 构建中能快速捕获逻辑 Bug。

---

# 9. 并发规范

并发编程复杂性高，出错代价大。本章规范侧重于使用高层抽象，避免底层陷阱。

---

## 9.1 基本原则 (Required)

**要求**

1.  **优先使用任务，而不是线程**：使用 `std::async` 或线程池（如 `BS::thread_pool`）来执行异步任务，而不是直接管理 `std::thread`。
2.  **使用消息传递，而不是共享内存**：优先通过值传递、`std::future`、通道等方式在不同执行单元间传递数据，而不是使用带锁的共享状态。
3.  **用 RAII 管理锁**：使用 `std::lock_guard`, `std::unique_lock`, `std::scoped_lock` 管理互斥量，禁止裸调用 `mutex.lock()` 和 `mutex.unlock()`。
4.  **最小化锁的范围和粒度**：避免在持有锁时调用未知代码、进行 I/O 操作或长时间运行的计算。

**原因**

高层抽象显著降低死锁、竞态条件和生命周期管理等常见并发 Bug 的风险。

**推荐**

```cpp
// 使用 std::async 启动任务
auto future = std::async(std::launch::async, load_texture, "image.png");
// 做其他事情...
auto texture = future.get();

// 使用 std::scoped_lock 安全地锁定多个互斥量
std::mutex m1, m2;
{
    std::scoped_lock lock(m1, m2); // C++17 起，自动推导锁定顺序，避免死锁
    // ... 访问共享数据
}
```

**不推荐**

```cpp
std::thread t(&load_texture, "image.png"); // 需要手动 join/detach，容易出错
t.join();

std::mutex mtx;
mtx.lock();
// ... 如果这里抛出异常，mtx 将永远不会解锁
mtx.unlock();
```

---

# 10. STL 使用规范

标准库是现代 C++ 的基石。应优先使用它，而不是重新发明轮子或依赖平台特定 API。

---

## 10.1 通用原则 (Required)

- 优先使用标准库提供的容器、算法和工具类。
- 了解标准库的时间/空间复杂度，并做出明智选择。
- 使用 `std::string` 和 `std::string_view` 而不是 C 风格字符串。
- 使用 `std::span` (C++20) 替代 `(pointer, size)` 对。
- 使用 `std::filesystem` 进行文件和路径操作。

---

## 10.2 算法 vs. 手写循环 (Required)

**优先使用标准库算法，而不是显式手写 `for`/`while` 循环。**

**原因**

标准库算法名称直接表达了意图（`find`, `sort`, `copy`, `transform`），代码更简洁、更不易出错（例如，边界错误），并且未来可以利用并行执行策略获得性能提升。

**推荐**

```cpp
std::vector<int> data = {5, 2, 8};
auto it = std::find(data.begin(), data.end(), 8);
std::sort(data.begin(), data.end());
```

**不推荐**

```cpp
std::vector<int> data = {5, 2, 8};
bool found = false;
for (size_t i = 0; i < data.size(); ++i) {
    if (data[i] == 8) {
        found = true;
        break;
    }
}
```

---

## 10.3 字符串与视图 (Required)

**要求**

- 存储字符串使用 `std::string`。
- 作为只读参数传递时，使用 `std::string_view`，它可以高效接受 `const char*`, `std::string` 等。
- 注意 `std::string_view` 不拥有数据，要确保其引用源的生命周期。

**推荐**

```cpp
bool starts_with(std::string_view str, std::string_view prefix) {
    return str.size() >= prefix.size() && str.substr(0, prefix.size()) == prefix;
}

std::string name = "example.txt";
auto result = starts_with(name, "ex"); // 传递 string 给 string_view，高效
```

---

## 10.4 `using namespace std` (Recommended)

**要求**

- **严格禁止在头文件中使用** `using namespace std;`。
- 在 `.cpp` 文件内，可以在局部作用域内审慎使用，或者仅使用 `using` 声明引入特定的名字，避免全局污染。

**推荐**

```cpp
// 在 .cpp 文件函数内部
void process() {
    using std::string;
    using std::vector;

    vector<string> lines;
    // ...
}
```

**不推荐**

```cpp
// 在头文件或 .cpp 文件最顶端
using namespace std; // 糟糕，污染了整个命名空间
```

---

# 11. 工程规范

代码不仅需要逻辑正确，更需要工程可靠。本章涵盖构建系统与静态分析等工程化实践。

---

## 11.1 构建系统：CMake (Required)

**要求**

项目使用 **CMake** 作为构建系统，最低版本建议 **3.16** 或更高，以利用现代 CMake 特性。

- 使用 `target_*` 命令（`target_include_directories`, `target_link_libraries`）管理依赖，而不是全局命令（`include_directories`, `link_libraries`）。
- 库和可执行文件必须明确 `PRIVATE`, `PUBLIC`, `INTERFACE` 依赖关系。
- 使用现代 `find_package` 方式导入第三方库。

**推荐**

```cmake
cmake_minimum_required(VERSION 3.20)
project(MyModernApp VERSION 1.0.0 LANGUAGES CXX)

add_library(core STATIC
    core/texture_manager.cpp
    core/logger.cpp
)
target_include_directories(core PUBLIC include)
target_link_libraries(core PRIVATE fmt::fmt)
target_compile_features(core PUBLIC cxx_std_20)
```

---

## 11.2 代码格式化：clang-format (Required)

**要求**

- 项目根目录必须提供 `.clang-format` 配置文件（参考第 4 章）。
- 所有代码提交前必须通过 `clang-format` 格式化。建议将其集成到 CI 或 Git pre-commit hook 中。

---

## 11.3 静态分析：clang-tidy (Required)

**要求**

- 项目应启用 `clang-tidy` 进行静态检查。
- 项目根目录提供一个 `.clang-tidy` 文件，开启一组核心检查规则。
- 所有代码提交应尽量通过 `clang-tidy` 检查，不应有严重警告。

**推荐：一份现代 `.clang-tidy` 基础配置**

```yaml
Checks: >
  -*,
  bugprone-*,
  modernize-*,
  performance-*,
  readability-*,
  -modernize-use-trailing-return-type,
  -readability-identifier-length

WarningsAsErrors: '*'
HeaderFilterRegex: '.*'
UseColor: true
```

**原因**

自动化工具是保证代码质量最可靠的方式，能将大量常见错误消灭在萌芽阶段。

---

# 12. 注释规范

好的代码是自我解释的，但实现意图、原理和注意事项需要注释来传达。

---

## 12.1 基本原则 (Required)

- **注释为什么，而不是什么**：代码清晰地说明了“做了什么”，注释应侧重于“为什么这么做”、“为什么不采用另一种方法”。
- **保持注释与代码同步**：代码更新时注释必须同步更新，过时的注释比没有注释更糟糕。
- **使用完整的句子**：注释应是可读的英文或中文语句，遵守语法规则。

---

## 12.2 文件注释 (Required)

每个头文件和源文件都应包含简短的版权声明和文件用途描述。

**推荐**

```cpp
// Copyright (c) 2024 YourCompany
// 
// 文件：texture_manager.h
// 描述：负责纹理资源的加载、管理和生命周期。
```

---

## 12.3 类注释 (Required)

每个重要的类都应包含其职责、主要用法和关键注意事项。

**推荐**

```cpp
// 代表一个不可变的、已加载到内存的图像纹理。
// 支持从多种文件格式（PNG, JPG）加载。
// 此类是线程安全的。
class Texture {
    // ...
};
```

---

## 12.4 函数注释 (Required)

公开 API 的函数必须注释其行为、参数、返回值和可能抛出的异常。

**推荐**

```cpp
// 从指定文件路径加载图像。
//
// 参数:
//   file_path: 图像文件的路径。
//
// 返回:
//   若成功，返回 Image 对象；若文件不存在或格式不支持，返回 std::nullopt。
[[nodiscard]] std::optional<Image> load_image(const std::filesystem::path& file_path);
```

---

## 12.5 实现注释 (Recommended)

对于复杂的、非显而易见的算法或逻辑，应在实现内部添加注释进行解释。

**推荐**

```cpp
// 使用双线性插值来平滑缩放图像。
// 该算法的详细解释见：https://en.wikipedia.org/wiki/Bilinear_interpolation
void bilinear_scale(Image& img, float factor) {
    // ...
}
```

---

# 13. 项目目录结构建议

一个清晰、一致的项目结构能极大降低新成员的上手成本。以下是推荐的目录布局。

```text
project_root/
├── .clang-format          # 代码格式化配置
├── .clang-tidy            # 静态分析配置
├── .gitignore
├── CMakeLists.txt         # 顶层构建文件
├── LICENSE
├── README.md
├── docs/                  # 项目文档
│   ├── cpp_project_standard.md  # 本规范
│   └── architecture.md
├── src/                   # 源代码
│   ├── core/              # 核心基础库 (日志, 数学, 容器等)
│   │   ├── CMakeLists.txt
│   │   ├── logger.h
│   │   └── logger.cpp
│   └── graphics/          # 图形模块
│       ├── CMakeLists.txt
│       ├── texture.h
│       └── texture.cpp
├── include/               # 对外公开的头文件 (如果项目是库)
│   └── project_name/
│       └── core/
│           └── logger.h
├── third_party/           # 第三方依赖
├── tests/                 # 单元测试
│   ├── CMakeLists.txt
│   └── core/
│       └── logger_test.cpp
├── examples/              # 示例程序
└── tools/                 # 辅助工具和脚本
```

---

# 14. 常见反例

本章通过对比“反例”和“正例”，直观地展示本规范所禁止的典型错误模式。

| 反例 | 问题 | 正例 |
| :--- | :--- | :--- |
| `class my_class {};` | 类命名违反 PascalCase | `class MyClass {};` |
| `int GetValue();` | 函数命名违反 snake_case | `int get_value();` |
| `int m_width;` | 成员变量应使用 `_` 后缀 | `int width_;` |
| `using namespace std;` (在头文件) | 污染全局命名空间 | `using std::string;` |
| `int* p = new int; delete p;` | 裸 new/delete，非 RAII | `auto p = std::make_unique<int>();` |
| `class A { int a; } a, b;` | 一行声明多个变量 | `int a;` 换行 `int b;` |
| `if (ptr) ptr->call();` | 隐藏的空指针检查，不明确 | `if (ptr != nullptr) ptr->call();` |
| `float x, y, z;` | 意义不明的变量名 | `float position_x, position_y, position_z;` |
| `#define MAX 1024` | 应优先用 constexpr 常量 | `constexpr int kMaxSize = 1024;` |
| `std::vector<int> v;` 遍历使用 `for(size_t i=0;... )` | 手写循环，易出错 | 使用 `for(const auto& e : v)` 或 `std::for_each` |

---

# 附录 A: 参考资源

- [ISO C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
- [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html)
- [LLVM Coding Standards](https://llvm.org/docs/CodingStandards.html)
- [Chromium C++ Style Guide](https://chromium.googlesource.com/chromium/src/+/main/styleguide/styleguide.md)
- [CppCon Back to Basics Talks](https://www.youtube.com/playlist?list=PLHTh1InhhwT4TJaHBVWzvBOYhp27UO7mI)

---

# 附录 B: 版本历史

| 版本 | 日期         | 变更说明 |
| :--- |:-----------| :--- |
| 1.0 | 2026-07-24 | 初始版本，包含核心规范。 |