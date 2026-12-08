# Build

## Requirements

The supported local build uses Windows x64, CMake 3.21 or newer, and the Visual Studio 2022 C++ workload. Pinned Protobuf and Abseil sources are included under `Miliastra++/Vendor`, so configuration does not download dependencies.

Use Visual Studio's CMake Open Folder workflow or configure from a terminal. In Visual Studio, open the repository root and select the `windows-vs2022` configure preset. If the preset list is empty, enable CMake preset integration under **Tools → Options → CMake → General** and reopen the folder.

From the repository root:

```powershell
cmake --preset windows-vs2022

cmake --build --preset windows-debug --parallel 1
ctest --preset windows-debug

cmake --build --preset windows-release --parallel 1
ctest --preset windows-release

cmake --build --preset windows-dist --parallel 1
ctest --preset windows-dist
```

The test suite has 30 tests with the optional compiler disabled and 31 with it enabled. CMake configuration, generated project files, and build outputs stay under `Build/`.

## Optional source compiler

`mppc` uses the official [LLVM/Clang 23.1.7 release](https://github.com/llvm/llvm-project/releases/tag/llvmorg-23.1.7) Windows x64 MSVC SDK and static zlib 1.4 and zstd 1.6.0 packages. The SDK archive is `clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.xz`, SHA-256 `3e54d03209f260e806a303304766ce1c8451b931f846fbfb94938416c632eac0`. The source archives are `zlib-1.4.tar.gz`, SHA-256 `02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584`, and `zstd-1.6.0.tar.gz`, SHA-256 `2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8`.

LLVM's exported libraries use `/MT` and `_ITERATOR_DEBUG_LEVEL=0`. The frontend DLL uses those settings in Debug, Release, and Dist; the CLI and engine keep the project's existing runtime settings. The frontend communicates through a versioned C ABI. Keep the SDK and static dependencies in local directories; the core build does not need them.

Build and install the static dependency packages from their extracted source archives. Set `ZLIB_SOURCE` and `ZSTD_SOURCE` to the extracted roots and `DEPS_PREFIX` to a local install directory:

```powershell
cmake -S $ZLIB_SOURCE -B Build/Toolchains/zlib -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded `
  -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON -DZLIB_BUILD_TESTING=OFF `
  -DZLIB_BUILD_TESTZLIB=OFF -DZLIB_BUILD_ZLIB1_DLL=OFF
cmake --build Build/Toolchains/zlib --config Release --target install --parallel 1

cmake -S "$ZSTD_SOURCE/build/cmake" -B Build/Toolchains/zstd -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_INSTALL_PREFIX="$DEPS_PREFIX" -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded `
  -DZSTD_BUILD_SHARED=OFF -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_PROGRAMS=OFF `
  -DZSTD_BUILD_TESTS=OFF -DZSTD_BUILD_DEPRECATED=OFF -DZSTD_USE_STATIC_RUNTIME=ON `
  -DACTIVATE_MULTITHREADED_COMPILATION=OFF
cmake --build Build/Toolchains/zstd --config Release --target install --parallel 1
```

The zstd setting disables its automatic `/MP` compiler flag. Unpack LLVM separately, then configure with the local package paths:

```powershell
cmake -S . -B Build/Compiler -G "Visual Studio 17 2022" -A x64 `
  -DMILIASTRA_BUILD_COMPILER=ON `
  -DLLVM_DIR="<LLVM_ROOT>/lib/cmake/llvm" `
  -DClang_DIR="<LLVM_ROOT>/lib/cmake/clang" `
  -DCMAKE_PREFIX_PATH="<STATIC_DEPENDENCIES_PREFIX>"

cmake --build Build/Compiler --config Debug --target MiliastraPlusPlusCompiler --parallel 1
ctest --test-dir Build/Compiler -C Debug -R '^Phase9Milestone2Tests$' --parallel 1 --output-on-failure
```

The SDK must contain the `clangTooling` CMake target, Clang resource headers, and matching x64 MSVC static libraries. CMake checks that they are present and does not install them. The compiler build stages the resource headers and authoring header beside the CLI and frontend DLL.

The core-only build can omit tests and the compiler:

```powershell
cmake -S . -B Build/Core -G "Visual Studio 17 2022" -A x64 `
  -DBUILD_TESTING=OFF -DMILIASTRA_BUILD_COMPILER=OFF
cmake --build Build/Core --config Release --target Miliastra++ --parallel 1
```
