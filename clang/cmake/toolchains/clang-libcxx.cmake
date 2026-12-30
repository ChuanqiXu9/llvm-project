set(CMAKE_C_COMPILER
    "/home/chuanqi.xcq/llvm-project-for-work/build_clang_libcxx/installed/bin/clang")
set(CMAKE_CXX_COMPILER
    "/home/chuanqi.xcq/llvm-project-for-work/build_clang_libcxx/installed/bin/clang++")
set(CMAKE_ASM_COMPILER
    "/home/chuanqi.xcq/llvm-project-for-work/build_clang_libcxx/installed/bin/clang")

set(CLANG_MODULES_LIBCXX_ROOT "/home/chuanqi.xcq/llvm-clang-modules/libcxx-install")
set(_libcxx_inc "${CLANG_MODULES_LIBCXX_ROOT}/include/c++/v1")
set(_libcxx_lib "${CLANG_MODULES_LIBCXX_ROOT}/lib")

set(CMAKE_CXX_STANDARD_LIBRARY "libc++")
set(CMAKE_CXX_FLAGS_INIT "-nostdinc++ -isystem ${_libcxx_inc}")
set(_libcxx_link_flags
    "-nostdlib++ -L${_libcxx_lib} -Wl,--disable-new-dtags -Wl,-rpath,${_libcxx_lib} -Wl,-rpath-link,${_libcxx_lib} -lc++ -lc++abi")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_libcxx_link_flags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${_libcxx_link_flags}")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "${_libcxx_link_flags}")

set(CMAKE_CXX_STDLIB_MODULES_JSON "${_libcxx_lib}/libc++.modules.json")
