// ---------------------------------------------------------------------------
// 测 include/asg/io/path.h 的纯词法工具（2026-10-31 补齐）：
//   `filename`（basename 含扩展名，与 `simple_filename`=stem 互补）、
//   `is_remote`（URL 协议头）、`is_relative`（盘符/根/UNC）、
//   `is_valid`（控制字符、Windows 非法字符、保留设备名）。
//
// 这些函数**不访问文件系统**，因此测试不需要任何真实文件。
// 编码相关（argv ↔ ANSI）在 `path_util.h`，不在本文件的覆盖范围。
// ---------------------------------------------------------------------------

#include <asg/io/path.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("path::filename —— basename 含扩展名", "[io][path]")
{
    CHECK(asg::filename(asg::Path{"path/file.vsgb"}) == asg::Path{"file.vsgb"});
    CHECK(asg::filename(asg::Path{"file.vsgb"}) == asg::Path{"file.vsgb"});
    CHECK(asg::filename(asg::Path{"a/b/c.txt"}) == asg::Path{"c.txt"});

    // 末尾就是分隔符 ⇒ 没有文件名段。
    CHECK(asg::filename(asg::Path{"a/b/"}).empty());
    CHECK(asg::filename(asg::Path{}).empty());

    // 与 simple_filename（stem，不含扩展名）互补，二者不应混淆。
    CHECK(asg::simple_filename(asg::Path{"path/file.vsgb"}) == asg::Path{"file"});
}

TEST_CASE("path::is_remote —— 只认 scheme + '://'", "[io][path]")
{
    CHECK(asg::is_remote(asg::Path{"http://example.com/a.osgb"}));
    CHECK(asg::is_remote(asg::Path{"HTTPS://EXAMPLE.COM/A.OSGB"})); // scheme 大小写不敏感
    CHECK(asg::is_remote(asg::Path{"file:///C:/data/a.osgb"}));
    CHECK(asg::is_remote(asg::Path{"ftp://host/a"}));

    // 盘符路径：'C:' 后面不是 "//"，不能当协议头。
    CHECK_FALSE(asg::is_remote(asg::Path{"C:/data/a.osgb"}));
    CHECK_FALSE(asg::is_remote(asg::Path{"C:\\data\\a.osgb"}));

    // 无协议头 / scheme 为空 / scheme 含非法字符。
    CHECK_FALSE(asg::is_remote(asg::Path{"a/b"}));
    CHECK_FALSE(asg::is_remote(asg::Path{"./a"}));
    CHECK_FALSE(asg::is_remote(asg::Path{"a:b"}));
    CHECK_FALSE(asg::is_remote(asg::Path{"://host/a"}));
    CHECK_FALSE(asg::is_remote(asg::Path{"ht tp://host/a"}));
    CHECK_FALSE(asg::is_remote(asg::Path{}));
}

TEST_CASE("path::is_relative —— 盘符/根/UNC 视为绝对", "[io][path]")
{
    CHECK(asg::is_relative(asg::Path{}));
    CHECK(asg::is_relative(asg::Path{"a/b"}));
    CHECK(asg::is_relative(asg::Path{"./a"}));
    CHECK(asg::is_relative(asg::Path{"../a"}));

    CHECK_FALSE(asg::is_relative(asg::Path{"/a"}));
    CHECK_FALSE(asg::is_relative(asg::Path{"\\a"}));

#if defined(_MSC_VER) || defined(__MINGW32__)
    CHECK_FALSE(asg::is_relative(asg::Path{"C:/a"}));
    CHECK_FALSE(asg::is_relative(asg::Path{"C:\\a"}));

    // 非字母开头带冒号不是盘符 ⇒ 仍算相对（是否"合法"由 is_valid 判）。
    CHECK(asg::is_relative(asg::Path{"1:a"}));
#endif
}

TEST_CASE("path::is_valid —— 控制字符 / Windows 非法字符 / 保留设备名", "[io][path]")
{
    CHECK(asg::is_valid(asg::Path{"a/b.txt"}));
    CHECK(asg::is_valid(asg::Path{"C:/data/a.osgb"}));

    // 空路径不合法。
    CHECK_FALSE(asg::is_valid(asg::Path{}));

    // 控制字符（U+0001）。
    CHECK_FALSE(asg::is_valid(asg::Path{std::string{"a\x01"
                                                  "b"}}));

    // UTF-8 的"黄陵"（E9 BB 84 E9 99 B5）——中文路径必须合法。
    CHECK(asg::is_valid(asg::Path{std::string{"\xE9\xBB\x84\xE9\x99\xB5/Data"}}));

    // 远程路径豁免本地文件名规则：URL 里的 ':' '/' '?' 都合法。
    CHECK(asg::is_valid(asg::Path{"http://example.com/a.osgb?g=42"}));

#if defined(_MSC_VER) || defined(__MINGW32__)
    CHECK_FALSE(asg::is_valid(asg::Path{"a<b.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"a>b.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"a\"b.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"a|b.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"a?b.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"a*b.txt"}));

    // 冒号只允许在盘符位（下标 1，且下标 0 是字母）。
    CHECK_FALSE(asg::is_valid(asg::Path{"a:b"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"1:b"}));

    // 保留设备名：大小写不敏感、与扩展名无关。
    CHECK_FALSE(asg::is_valid(asg::Path{"CON"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"con.txt"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"NUL"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"aux.tar.gz"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"COM1"}));
    CHECK_FALSE(asg::is_valid(asg::Path{"lpt9.log"}));

    // 前缀相同但不是保留名 ⇒ 合法。
    CHECK(asg::is_valid(asg::Path{"CONSOLE"}));
    CHECK(asg::is_valid(asg::Path{"COM10"}));
#endif
}
