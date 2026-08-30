# io/ —— 读写/序列化

VSG `io` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| AsciiInput.h | AsciiInput.cpp | ASCII 输入 | |
| AsciiOutput.h | AsciiOutput.cpp | ASCII 输出 | |
| BinaryInput.h | BinaryInput.cpp | 二进制输入 | |
| BinaryOutput.h | BinaryOutput.cpp | 二进制输出 | |
| convert_utf.h | convert_utf.cpp | UTF 转换 | |
| DatabasePager.h | DatabasePager.cpp | 数据库分页器 | |
| FileSystem.h | FileSystem.cpp | 文件系统 | |
| glsl.h | glsl.cpp | GLSL 加载 | |
| Input.h | Input.cpp | 输入基类 | |
| json.h | json.cpp | JSON 支持 | |
| JSONParser.h | JSONParser.cpp | JSON 解析器 | |
| Logger.h | Logger.cpp | 日志 | |
| mem_stream.h | mem_stream.cpp | 内存流 | |
| ObjectFactory.h | ObjectFactory.cpp | 对象工厂 | |
| Options.h | Options.cpp | 选项 | |
| Output.h | Output.cpp | 输出基类 | |
| Path.h | Path.cpp | 路径 | |
| read_line.h | read_line.cpp | 读行 | |
| read.h | read.cpp | 读取 | |
| ReaderWriter.h | ReaderWriter.cpp | 读写器（格式插件）| |
| spirv.h | spirv.cpp | SPIR-V 加载 | |
| stream.h | stream.cpp | 流 | |
| tile.h | tile.cpp | 瓦片 | |
| txt.h | | 文本工具 | |
| VSG.h | | VSG 集成头 | |
| write.h | write.cpp | 写入 | |
