#include <pls/core/asset.h>

#include <pls/core/copy_op.h>
#include <pls/core/data.h> // snapshot() 返回 map<string, ref_ptr<Data>> ⇒ 需 Data 完整
#include <pls/core/metadata.h>

#include <utility>

namespace pls
{

Asset::Asset() = default;

Asset::Asset(const Asset& rhs, const CopyOp& copyop) :
    Inherit<Object, Asset>(rhs, copyop)
{
    // 元数据：**深拷贝**（容器不共享）。`unique_ptr` 已使"共享"在编译期不可能 ⇒
    // 这里只需复制**内容**：取源表快照（持锁）→ 交 `copyop` 处理值对象（保持图内共享）
    // → 整表写入本对象的新容器。
    // ⚠️ 与拆分前 `Object(rhs, copyop)` 的差别：那套"仅当附加对象为宿主独有才复制"的
    //    守卫是为 `ObserverHook` 的 `connected_object` 断链态准备的，容器无该状态。
    if (rhs.metadata_)
    {
        auto entries = rhs.metadata_->snapshot();
        if (copyop.duplicate_)
        {
            for (auto& entry : entries)
            {
                entry.second = copyop(entry.second);
            }
        }
        get_or_create_metadata()->assign(std::move(entries));
    }
}

Asset& Asset::operator=(const Asset& rhs)
{
    if (this != &rhs)
    {
        Object::operator=(rhs);
        // 整表**替换**（含清掉目标侧原有键）；源无容器则清空本侧（与"拷贝赋值同步
        // 元数据"的语义一致 —— 源为空即目标为空）。
        if (rhs.metadata_)
        {
            get_or_create_metadata()->assign(rhs.metadata_->snapshot());
        }
        else if (metadata_)
        {
            metadata_->clear();
        }
    }
    return *this;
}

Asset::~Asset() = default;

Metadata* Asset::get_or_create_metadata()
{
    // `make_unique` 即受控构造点（符合"业务裸 new 禁区"）；**惰性**：不写元数据不分配。
    if (!metadata_)
    {
        metadata_ = std::make_unique<Metadata>();
    }
    return metadata_.get();
}

} // namespace pls
