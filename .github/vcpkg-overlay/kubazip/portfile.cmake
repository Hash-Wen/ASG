vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO kuba--/zip
    REF "v${VERSION}"
    # ⚠️ overlay：hash 由本仓 `vcpkg.json` 的 baseline（4493042c）改为 **CI 实测值**。
    # GitHub 归档打包在 2026-12 变更后，baseline 里的旧 SHA512 不再匹配
    # （CI 实测：Expected e35df05d… / Actual 626d1dbc…，两次不同镜像结果一致 ⇒ 是上游 tarball 变了）。
    # 上游 vcpkg 修好后，删掉整个 `.github/vcpkg-overlay/kubazip` 与 ci.yml 里的 `VCPKG_OVERLAY_PORTS` 即可。
    SHA512 626d1dbc67e797b21980019931f098969761d69eea88aed881882a832d10c28e782e9c0c2445dcc8485b84744286a029fd64da25e570e47af19d74135e2919b1
    HEAD_REF master
    PATCHES
        fix-name-conflict.diff
        disable-werror.patch
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DCMAKE_DISABLE_TESTING=ON
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH "lib/cmake/zip" PACKAGE_NAME "zip-kuba--")

if(VCPKG_LIBRARY_LINKAGE STREQUAL "dynamic")
    vcpkg_replace_string("${CURRENT_PACKAGES_DIR}/include/kubazip/zip/zip.h" "#ifndef ZIP_SHARED" "#if 0")
endif()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

# legacy polyfill
file(INSTALL "${CURRENT_PORT_DIR}/kubazipConfig.cmake" "${CURRENT_PORT_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.txt")
