#include <asg/core/external.h>

#include <asg/io/input.h>
#include <asg/io/io_options.h>
#include <asg/io/output.h>
#include <asg/io/read.h>
#include <asg/io/write.h>

#include <map>
#include <unordered_map>

namespace asg
{

namespace
{

// 对象 ID 收集器（对齐 VSG External.cpp 的 CollectIDs）：遍历对象子树，
// 为每个未登记的 const Object* 分配自增 object_id，供 External 序列化时登记
// 外链对象的 ID 区间——主场景流对同一对象的引用点写同一个 ID，读回后经
// input.object_id_map 重新解析到同一实例。
class CollectIDs : public ConstVisitor
{
public:
    void apply(const Object& object) override
    {
        auto itr = object_id_map_.find(&object);
        if (itr == object_id_map_.end())
        {
            ObjectID id = object_id_++;
            object_id_map_[&object] = id;
            object.traverse(*this);
        }
    }

    using ObjectID = uint32_t;
    using ObjectIDMap = std::unordered_map<const Object*, ObjectID>;

    // 自增对象 ID 游标（对齐 VSG：写端从 output.object_id 起步，读端每条目
    // 重置为表内记录区间起点后再收集）。
    ObjectID object_id_ = 0;
    ObjectIDMap object_id_map_;

    // 外链对象子树占用的 ID 区间：[start_id, end_id)（写端登记后推高主计数）。
    struct ObjectIDRange
    {
        const Object* object = nullptr;
        ObjectID start_id = 0;
        ObjectID end_id = 0;
    };

    using ObjectIDRangeMap = std::map<Path, ObjectIDRange>;
    ObjectIDRangeMap object_id_range_map;
};

} // namespace

External::External()
{
}

External::External(const PathObjects& in_entries) :
    entries(in_entries)
{
}

External::External(const Path& filename, ref_ptr<Object> object) :
    entries{{filename, object}}
{
}

External::~External()
{
}

void External::traverse(Visitor& visitor)
{
    for (auto itr = entries.begin(); itr != entries.end(); ++itr)
    {
        if (itr->second) itr->second->accept(visitor);
    }
}

void External::traverse(ConstVisitor& visitor) const
{
    for (auto itr = entries.begin(); itr != entries.end(); ++itr)
    {
        if (itr->second) itr->second->accept(visitor);
    }
}

void External::read(Input& input)
{
    entries.clear();

    Object::read(input);

    input.read_object("options", options);

    CollectIDs collect_ids;

    // 读出「ID 区间 + filename」元数据表（对象本体不在主场景流内）。
    uint32_t count = input.read_value<uint32_t>("NumEntries");
    Paths filenames(count);
    for (auto& filename : filenames)
    {
        CollectIDs::ObjectIDRange object_id_range;
        input.read("StartID_EndID_Filename", object_id_range.start_id, object_id_range.end_id, filename);
        collect_ids.object_id_range_map[filename] = object_id_range;
    }

    // 按文件名经 ReaderWriter 插件加载对象（空文件名条目仅占位不加载；
    // 失败条目置空对象，与 VSG read(Paths) 的逐文件空条目语义一致）。
    ref_ptr<const IoOptions> load_options = options;
    if (!load_options) load_options = input.options;
    for (const auto& filename : filenames)
    {
        if (!filename)
        {
            entries[filename] = nullptr;
            continue;
        }
        if (auto result = asg::read(filename, load_options); result.is_ok())
        {
            entries[filename] = *result;
        }
        else
        {
            entries[filename] = nullptr;
        }
    }

    // 为读回对象重新分配 ID 区间并登记到 input.object_id_map：主场景流后续
    // 按 ID 引用这些对象时 find 命中即返回同一实例。
    for (auto& [filename, external_object] : entries)
    {
        const auto& object_id_range = collect_ids.object_id_range_map[filename];
        collect_ids.object_id_ = object_id_range.start_id;
        if (external_object)
        {
            external_object->accept(collect_ids);
        }
        else
        {
            // 空对象（读取失败 / 写端空占位）：把该区间整体置空引用。
            for (uint32_t object_id = object_id_range.start_id; object_id <= object_id_range.end_id; ++object_id)
            {
                input.object_id_map[object_id] = nullptr;
            }
        }
    }

    for (const auto& [object, object_id] : collect_ids.object_id_map_)
    {
        input.object_id_map[object_id] = ref_ptr<Object>{const_cast<Object*>(object)};
    }
}

void External::write(Output& output) const
{
    Object::write(output);

    output.write("options", options.get());

    // 从主输出流的当前 ID 游标起，为每个外链对象子树分配 ID 区间并登记。
    CollectIDs collect_ids;
    collect_ids.object_id_ = output.object_id;

    for (auto& [filename, external_object] : entries)
    {
        if (filename && external_object)
        {
            auto start_object_id = collect_ids.object_id_;
            external_object->accept(collect_ids);
            collect_ids.object_id_range_map[filename] = CollectIDs::ObjectIDRange{external_object.get(), start_object_id, collect_ids.object_id_};
        }
        else
        {
            // 空条目（空文件名 / 空对象占位）：登记零宽区间，不占 ID 不写文件。
            collect_ids.object_id_range_map[filename] = CollectIDs::ObjectIDRange{nullptr, collect_ids.object_id_, collect_ids.object_id_};
        }
    }
    // 推高主输出流的 ID 游标，并把对象→ID 登记到 object_id_map：
    // 主场景流后续引用外链对象时只写 ID（对象本体已由外链文件承载）。
    uint32_t id_end = collect_ids.object_id_;
    output.object_id = id_end;
    for (const auto& [object, object_id] : collect_ids.object_id_map_)
    {
        output.object_id_map[object] = object_id;
    }

    // 主场景流只写「ID 区间 + filename」元数据表。
    output.write_value<uint32_t>("NumEntries", static_cast<uint32_t>(entries.size()));
    for (auto itr = entries.begin(); itr != entries.end(); ++itr)
    {
        const auto& object_id_range = collect_ids.object_id_range_map[itr->first];
        Path filename = itr->first;
        uint32_t start = object_id_range.start_id;
        uint32_t end = object_id_range.end_id;
        output.write("StartID_EndID_Filename", start, end, filename);
    }

    // 外链对象本体经 ReaderWriter 插件写盘（独立于主场景流，各有 id 空间）。
    for (auto& [filename, external_object] : entries)
    {
        if (filename && external_object)
        {
            asg::write(external_object, filename, output.options);
        }
    }
}

const char* External::class_name() const noexcept
{
    return "asg::External";
}

} // namespace asg
