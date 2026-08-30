// ---------------------------------------------------------------------------
// common.h 中 extern 函数 native_long_double_bits 的实现，参考
// VulkanSceneGraph 的 src/vsg/maths/common.cpp 迁移（MIT License）。
// 通过 <cfloat> 的 LDBL_MANT_DIG / DBL_MANT_DIG 宏判断 long double 位宽。
// ---------------------------------------------------------------------------

#include <pls/maths/common.h>

#include <cfloat>

namespace pls
{

uint32_t native_long_double_bits()
{
    // long double 与 double 尾数位数相同 → 实际 64 位。
    if (LDBL_MANT_DIG == DBL_MANT_DIG) return 64;
    // 尾数位数不超过 64 → x86 扩展精度 80 位；否则为 128 位（如部分架构的
    // IEEE 754 binary128）。
    return LDBL_MANT_DIG <= 64 ? 80 : 128;
}

} // namespace pls
