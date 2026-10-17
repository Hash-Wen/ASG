#include <asg/io/input.h>

namespace asg
{

Input::Input(ref_ptr<ObjectFactory> in_object_factory, ref_ptr<const IoOptions> in_options) :
    object_factory(in_object_factory), options(in_options)
{
    object_id_map[0] = nullptr; // 0 号 ID 保留给空对象（nullptr 引用）
}

Input::~Input() = default;

} // namespace asg
