#pragma once

// ---------------------------------------------------------------------------
// AssimpReaderWriter：基于 assimp 的模型加载插件（对齐 vsgXchange::assimp）。
//
// 继承 asg::ReaderWriter，read() 内用 asg::compatible_extension 按扩展名判定
// （.obj/.gltf/.glb/.fbx 等 assimp 支持格式），命中后调 assimp 的 aiImportFile
// 解析。PIMPL 隐藏 assimp 头文件（assimp 头重、且仅内部使用，不泄漏到接口）。
//
// D2 阶段（骨架）：实现扩展名分派 + assimp 导入入口，read() 先返回空
// （仅验证工程编译/assimp 链接/加载链路）；D3 完善 aiScene → asg::Node 转换。
// 命名空间 asg::db::，不并入 asg::。
// ---------------------------------------------------------------------------

#include <asg/io/options.h>
#include <asg/io/reader_writer.h>

namespace asg::db
{

// assimp 模型加载器：把 assimp 支持的模型文件读成 asg::Node（D3 实现转换）。
class AssimpReaderWriter : public asg::ReaderWriter
{
public:
    AssimpReaderWriter();

    // 工厂：侵入式引用计数的受控构造点。
    static asg::ref_ptr<AssimpReaderWriter> create()
    {
        return asg::ref_ptr<AssimpReaderWriter>{new AssimpReaderWriter()};
    }

    // 读取文件：支持该扩展名且导入成功 → Ok(asg::Node)；不支持 → NotSupported；
    // assimp 导入失败 → ParseError（消息含 assimp 错误描述）。
    asg::Result<asg::ref_ptr<asg::Object>> read(const asg::Path& filename, asg::ref_ptr<const asg::Options> options) const override;

protected:
    ~AssimpReaderWriter() override;

private:
    class Implementation;
    Implementation* _implementation;  // PIMPL：隐藏 assimp 头与实现细节
};

} // namespace asg::db
