#include <asg/io/shader_path.h>

#include <mutex>

namespace asg
{

namespace
{
// 进程级单值（`set` 只在引擎初始化期写、`get` 任意线程读）⇒ 用最小互斥保护，不引入原子字符串。
std::mutex g_shader_root_mutex;
std::string g_shader_root;
} // namespace

void set_shader_root(std::string dir)
{
    const std::lock_guard<std::mutex> lock(g_shader_root_mutex);
    g_shader_root = std::move(dir);
}

std::string shader_root()
{
    const std::lock_guard<std::mutex> lock(g_shader_root_mutex);
    return g_shader_root;
}

} // namespace asg
