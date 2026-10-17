#include <asg/io/output.h>

namespace asg
{

Output::Output() { object_id_map[nullptr] = 0; }

Output::Output(ref_ptr<const IoOptions> in_options) : options(in_options) { object_id_map[nullptr] = 0; }

Output::~Output() = default;

} // namespace asg
