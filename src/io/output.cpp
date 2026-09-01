#include <pls/io/output.h>

namespace pls
{

Output::Output() { object_id_map[nullptr] = 0; }

Output::Output(ref_ptr<const Options> in_options) : options(in_options) { object_id_map[nullptr] = 0; }

Output::~Output() = default;

} // namespace pls
