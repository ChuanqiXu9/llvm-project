//===- unittests/libclang/LibclangTest.cpp --- libclang tests -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "TestUtils.h"
#include "clang-c/BuildSystem.h"
#include "clang-c/Index.h"
#include "clang-c/Rewrite.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Config/llvm-config.h"
#include "llvm/Support/Chrono.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include "gtest/gtest.h"
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#ifdef LLVM_ON_UNIX
#include <signal.h>
#endif
#define DEBUG_TYPE "libclang-test"

TEST(libclang, clang_parseTranslationUnit2_InvalidArgs) {
  EXPECT_EQ(CXError_InvalidArguments,
            clang_parseTranslationUnit2(nullptr, nullptr, nullptr, 0, nullptr,
                                        0, 0, nullptr));
}

TEST(libclang, clang_createTranslationUnit_InvalidArgs) {
  EXPECT_EQ(nullptr, clang_createTranslationUnit(nullptr, nullptr));
}

TEST(libclang, clang_createTranslationUnit2_InvalidArgs) {
  EXPECT_EQ(CXError_InvalidArguments,
            clang_createTranslationUnit2(nullptr, nullptr, nullptr));

  CXTranslationUnit TU = reinterpret_cast<CXTranslationUnit>(1);
  EXPECT_EQ(CXError_InvalidArguments,
            clang_createTranslationUnit2(nullptr, nullptr, &TU));
  EXPECT_EQ(nullptr, TU);
}

namespace {
struct TestVFO {
  const char *Contents;
  CXVirtualFileOverlay VFO;

  TestVFO(const char *Contents) : Contents(Contents) {
    VFO = clang_VirtualFileOverlay_create(0);
  }

  void map(const char *VPath, const char *RPath) {
    CXErrorCode Err = clang_VirtualFileOverlay_addFileMapping(VFO, VPath, RPath);
    EXPECT_EQ(Err, CXError_Success);
  }

  void mapError(const char *VPath, const char *RPath, CXErrorCode ExpErr) {
    CXErrorCode Err = clang_VirtualFileOverlay_addFileMapping(VFO, VPath, RPath);
    EXPECT_EQ(Err, ExpErr);
  }

  ~TestVFO() {
    if (Contents) {
      char *BufPtr;
      unsigned BufSize;
      clang_VirtualFileOverlay_writeToBuffer(VFO, 0, &BufPtr, &BufSize);
      std::string BufStr(BufPtr, BufSize);
      EXPECT_STREQ(Contents, BufStr.c_str());
      clang_free(BufPtr);
    }
    clang_VirtualFileOverlay_dispose(VFO);
  }
};
}

TEST(libclang, VirtualFileOverlay_Basic) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/virtual\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo.h\",\n"
      "          'external-contents': \"/real/foo.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/virtual/foo.h", "/real/foo.h");
}

TEST(libclang, VirtualFileOverlay_Unicode) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/\\u266B\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"\\u2602.h\",\n"
      "          'external-contents': \"/real/\\u2602.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/♫/☂.h", "/real/☂.h");
}

TEST(libclang, VirtualFileOverlay_InvalidArgs) {
  TestVFO T(nullptr);
  T.mapError("/path/./virtual/../foo.h", "/real/foo.h",
             CXError_InvalidArguments);
}

TEST(libclang, VirtualFileOverlay_RemapDirectories) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/another/dir\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo2.h\",\n"
      "          'external-contents': \"/real/foo2.h\"\n"
      "        }\n"
      "      ]\n"
      "    },\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/virtual/dir\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo1.h\",\n"
      "          'external-contents': \"/real/foo1.h\"\n"
      "        },\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo3.h\",\n"
      "          'external-contents': \"/real/foo3.h\"\n"
      "        },\n"
      "        {\n"
      "          'type': 'directory',\n"
      "          'name': \"in/subdir\",\n"
      "          'contents': [\n"
      "            {\n"
      "              'type': 'file',\n"
      "              'name': \"foo4.h\",\n"
      "              'external-contents': \"/real/foo4.h\"\n"
      "            }\n"
      "          ]\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/virtual/dir/foo1.h", "/real/foo1.h");
  T.map("/another/dir/foo2.h", "/real/foo2.h");
  T.map("/path/virtual/dir/foo3.h", "/real/foo3.h");
  T.map("/path/virtual/dir/in/subdir/foo4.h", "/real/foo4.h");
}

TEST(libclang, VirtualFileOverlay_CaseInsensitive) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'case-sensitive': 'false',\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/virtual\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo.h\",\n"
      "          'external-contents': \"/real/foo.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/virtual/foo.h", "/real/foo.h");
  clang_VirtualFileOverlay_setCaseSensitivity(T.VFO, false);
}

TEST(libclang, VirtualFileOverlay_SharedPrefix) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/foo\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"bar\",\n"
      "          'external-contents': \"/real/bar\"\n"
      "        },\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"bar.h\",\n"
      "          'external-contents': \"/real/bar.h\"\n"
      "        }\n"
      "      ]\n"
      "    },\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/foobar\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"baz.h\",\n"
      "          'external-contents': \"/real/baz.h\"\n"
      "        }\n"
      "      ]\n"
      "    },\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foobarbaz.h\",\n"
      "          'external-contents': \"/real/foobarbaz.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/foo/bar.h", "/real/bar.h");
  T.map("/path/foo/bar", "/real/bar");
  T.map("/path/foobar/baz.h", "/real/baz.h");
  T.map("/path/foobarbaz.h", "/real/foobarbaz.h");
}

TEST(libclang, VirtualFileOverlay_AdjacentDirectory) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/dir1\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo.h\",\n"
      "          'external-contents': \"/real/foo.h\"\n"
      "        },\n"
      "        {\n"
      "          'type': 'directory',\n"
      "          'name': \"subdir\",\n"
      "          'contents': [\n"
      "            {\n"
      "              'type': 'file',\n"
      "              'name': \"bar.h\",\n"
      "              'external-contents': \"/real/bar.h\"\n"
      "            }\n"
      "          ]\n"
      "        }\n"
      "      ]\n"
      "    },\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/path/dir2\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"baz.h\",\n"
      "          'external-contents': \"/real/baz.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/path/dir1/foo.h", "/real/foo.h");
  T.map("/path/dir1/subdir/bar.h", "/real/bar.h");
  T.map("/path/dir2/baz.h", "/real/baz.h");
}

TEST(libclang, VirtualFileOverlay_TopLevel) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "    {\n"
      "      'type': 'directory',\n"
      "      'name': \"/\",\n"
      "      'contents': [\n"
      "        {\n"
      "          'type': 'file',\n"
      "          'name': \"foo.h\",\n"
      "          'external-contents': \"/real/foo.h\"\n"
      "        }\n"
      "      ]\n"
      "    }\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
  T.map("/foo.h", "/real/foo.h");
}

TEST(libclang, VirtualFileOverlay_Empty) {
  const char *contents =
      "{\n"
      "  'version': 0,\n"
      "  'roots': [\n"
      "  ]\n"
      "}\n";
  TestVFO T(contents);
}

TEST(libclang, ModuleMapDescriptor) {
  const char *Contents =
    "framework module TestFrame {\n"
    "  umbrella header \"TestFrame.h\"\n"
    "\n"
    "  export *\n"
    "  module * { export * }\n"
    "}\n";

  CXModuleMapDescriptor MMD = clang_ModuleMapDescriptor_create(0);

  clang_ModuleMapDescriptor_setFrameworkModuleName(MMD, "TestFrame");
  clang_ModuleMapDescriptor_setUmbrellaHeader(MMD, "TestFrame.h");

  char *BufPtr;
  unsigned BufSize;
  clang_ModuleMapDescriptor_writeToBuffer(MMD, 0, &BufPtr, &BufSize);
  std::string BufStr(BufPtr, BufSize);
  EXPECT_STREQ(Contents, BufStr.c_str());
  clang_free(BufPtr);
  clang_ModuleMapDescriptor_dispose(MMD);
}

// Builds a fake module cache layout used by the prune tests:
//   <CacheDir>/modules.timestamp        (old, so the prune interval passes)
//   <CacheDir>/Bar.pcm                  (old access time, will be pruned)
//   <CacheDir>/ABCDEF/                  (subdir, removed when emptied)
//   <CacheDir>/ABCDEF/Foo.pcm           (old access time, will be pruned)
//   <CacheDir>/123456/                  (subdir, must survive)
//   <CacheDir>/123456/Fresh.pcm         (recent access time, must survive)
class ModuleCachePruneTest : public ::testing::Test {
protected:
  llvm::SmallString<256> CacheDir;
  llvm::SmallString<256> SubDir;
  llvm::SmallString<256> PCMFile;
  llvm::SmallString<256> RootPCMFile;
  llvm::SmallString<256> FreshSubDir;
  llvm::SmallString<256> FreshPCMFile;

  void SetUp() override {
    ASSERT_FALSE(llvm::sys::fs::createUniqueDirectory("libclang-module-cache",
                                                      CacheDir));

    SubDir = CacheDir;
    llvm::sys::path::append(SubDir, "ABCDEF");
    ASSERT_FALSE(llvm::sys::fs::create_directory(SubDir));

    PCMFile = SubDir;
    llvm::sys::path::append(PCMFile, "Foo.pcm");
    ASSERT_NO_FATAL_FAILURE(writeFileWithOldAccessTime(PCMFile));

    RootPCMFile = CacheDir;
    llvm::sys::path::append(RootPCMFile, "Bar.pcm");
    ASSERT_NO_FATAL_FAILURE(writeFileWithOldAccessTime(RootPCMFile));

    // A recently-accessed .pcm in its own subdir. Pruning must leave both the
    // file and its containing directory alone.
    FreshSubDir = CacheDir;
    llvm::sys::path::append(FreshSubDir, "123456");
    ASSERT_FALSE(llvm::sys::fs::create_directory(FreshSubDir));

    FreshPCMFile = FreshSubDir;
    llvm::sys::path::append(FreshPCMFile, "Fresh.pcm");
    ASSERT_NO_FATAL_FAILURE(writeFile(FreshPCMFile));

    llvm::SmallString<256> ModulesTimestamp(CacheDir);
    llvm::sys::path::append(ModulesTimestamp, "modules.timestamp");
    ASSERT_NO_FATAL_FAILURE(writeFileWithOldAccessTime(ModulesTimestamp));
  }

  void TearDown() override { llvm::sys::fs::remove_directories(CacheDir); }

private:
  static void writeFile(const llvm::Twine &Path) {
    std::error_code EC;
    llvm::raw_fd_ostream OS(Path.str(), EC);
    ASSERT_FALSE(EC);
  }

  static void writeFileWithOldAccessTime(const llvm::Twine &Path) {
    ASSERT_NO_FATAL_FAILURE(writeFile(Path));
    int FD;
    ASSERT_FALSE(llvm::sys::fs::openFileForReadWrite(
        Path, FD, llvm::sys::fs::CD_OpenExisting, llvm::sys::fs::OF_None));
    time_t OldTime = time(nullptr) - 86400;
    ASSERT_FALSE(llvm::sys::fs::setLastAccessAndModificationTime(
        FD, llvm::sys::toTimePoint(OldTime)));
    ::close(FD);
  }
};

TEST_F(ModuleCachePruneTest, Prune) {
  clang_ModuleCache_prune(CacheDir.c_str(), /*PruneInterval=*/1,
                          /*PruneAfter=*/1);
  EXPECT_FALSE(llvm::sys::fs::exists(PCMFile));
  EXPECT_FALSE(llvm::sys::fs::exists(RootPCMFile));
  EXPECT_TRUE(llvm::sys::fs::exists(FreshPCMFile));
}

TEST_F(ModuleCachePruneTest, PruneWithCallback) {
  std::vector<std::string> Pruned;
  auto Callback = +[](const char *Path, void *UserData) {
    static_cast<std::vector<std::string> *>(UserData)->emplace_back(Path);
  };

  clang_ModuleCache_pruneWithCallback(CacheDir.c_str(), /*PruneInterval=*/1,
                                      /*PruneAfter=*/1, Callback, &Pruned);

  for (const auto &P : Pruned)
    EXPECT_TRUE(llvm::sys::path::is_absolute(P)) << P;
  auto contains = [&](llvm::StringRef Needle) {
    return llvm::is_contained(Pruned, Needle);
  };
  EXPECT_TRUE(contains(PCMFile));
  EXPECT_TRUE(contains(RootPCMFile));
  EXPECT_TRUE(contains(SubDir));

  // The recently-accessed .pcm and its directory must survive, and the
  // callback must not report them.
  EXPECT_TRUE(llvm::sys::fs::exists(FreshPCMFile));
  EXPECT_FALSE(contains(FreshPCMFile));
  EXPECT_FALSE(contains(FreshSubDir));
}

namespace {
constexpr const char EmptyRebuildSnapshot[] = R"json(
{"version":2,"serialized_asts":[],"modules":[],"decl_deps":[],"macro_deps":[]}
)json";
constexpr const char ModuleRebuildSnapshot[] = R"json(
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[],"macro_deps":[]}
)json";
constexpr const char CycleRebuildSnapshot[] = R"json(
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[{"module_unit":"A","identity":"0x1",
 "impact":"0xffffffffffffffff","kind":"class_layout",
 "display_name":"struct Widget","source":"ast"}],"macro_deps":[]}
)json";

class LibclangRebuildQueryTest : public ::testing::Test {
protected:
  std::string TestDir;
  const char *DefaultArgv[4] = {"clang", "-std=c++20", "-c", "nonexistent.cpp"};
  CXRebuildQueryOptions Options{};
  CXRebuildQueryReasons Reasons{};
  char Error[512] = {};

  void SetUp() override {
    llvm::SmallString<256> Dir;
    ASSERT_FALSE(llvm::sys::fs::createUniqueDirectory("libclang-rebuild", Dir));
    ASSERT_FALSE(llvm::sys::fs::make_absolute(Dir));
    TestDir = std::string(Dir.str());
    Options.Size = sizeof(Options);
    Options.SnapshotPath = "snapshot.json";
    Options.WorkingDirectory = TestDir.c_str();
    Options.Argv = DefaultArgv;
    Options.Argc = std::size(DefaultArgv);
    writeFile(Options.SnapshotPath, EmptyRebuildSnapshot);
  }

  void TearDown() override {
    clang_disposeRebuildQueryReasons(&Reasons);
    if (!TestDir.empty())
      EXPECT_FALSE(llvm::sys::fs::remove_directories(TestDir));
  }

  std::string path(llvm::StringRef Name) const {
    llvm::SmallString<256> Path(TestDir);
    llvm::sys::path::append(Path, Name);
    return std::string(Path.str());
  }

  void writeFile(llvm::StringRef Name, llvm::StringRef Contents) {
    std::ofstream OS(path(Name), std::ios::binary);
    ASSERT_TRUE(OS.good());
    OS << Contents.str();
    OS.close();
    ASSERT_TRUE(OS.good());
  }

  CXRebuildQueryResult query(const CXRebuildQueryOptions *Request,
                             bool Detailed) {
    clang_disposeRebuildQueryReasons(&Reasons);
    std::strcpy(Error, "stale error");
    return clang_queryModuleRebuild(Request, Error, sizeof(Error),
                                    Detailed ? &Reasons : nullptr);
  }

  CXRebuildQueryResult query(bool Detailed) {
    return query(&Options, Detailed);
  }

  void expectNoRebuild() {
    for (bool Detailed : {false, true}) {
      SCOPED_TRACE(Detailed);
      EXPECT_EQ(CXRebuildQuery_NoRebuild, query(Detailed)) << Error;
      EXPECT_STREQ("", Error);
      EXPECT_EQ(0u, Reasons.Count);
      EXPECT_EQ(nullptr, Reasons.Items);
    }
  }

  void expectUnknown(const CXRebuildQueryOptions *Request) {
    for (bool Detailed : {false, true}) {
      SCOPED_TRACE(Detailed);
      EXPECT_EQ(CXRebuildQuery_Unknown, query(Request, Detailed));
      EXPECT_NE('\0', Error[0]);
      EXPECT_STRNE("stale error", Error);
      EXPECT_TRUE(Reasons.Count == 0 || Reasons.Items != nullptr);
    }
  }
};
} // namespace

TEST_F(LibclangRebuildQueryTest, EmptySnapshot) {
  llvm::SmallString<256> Before, After;
  ASSERT_FALSE(llvm::sys::fs::current_path(Before));
  ASSERT_TRUE(llvm::sys::path::is_absolute(Options.WorkingDirectory));
  ASSERT_FALSE(llvm::sys::fs::exists(path("nonexistent.cpp")));
  expectNoRebuild();
  EXPECT_EQ(CXRebuildQuery_NoRebuild,
            clang_queryModuleRebuild(&Options, nullptr, 0, nullptr));
  ASSERT_FALSE(llvm::sys::fs::current_path(After));
  EXPECT_EQ(Before, After);
  EXPECT_FALSE(llvm::sys::fs::exists(path("nonexistent.o")));
}

#if defined(LLVM_ON_UNIX) && GTEST_HAS_DEATH_TEST
TEST_F(LibclangRebuildQueryTest, PreservesHostSegvHandler) {
  auto CheckHandler = [&] {
    clang_toggleCrashRecovery(0);
    ASSERT_EQ(0, unsetenv("LIBCLANG_DISABLE_CRASH_RECOVERY"));
    struct sigaction Host{};
    Host.sa_sigaction = [](int, siginfo_t *, void *) { std::_Exit(1); };
    Host.sa_flags = SA_SIGINFO;
    sigemptyset(&Host.sa_mask);
    ASSERT_EQ(0, sigaction(SIGSEGV, &Host, nullptr));

    ASSERT_EQ(CXRebuildQuery_NoRebuild, query(false)) << Error;

    struct sigaction After{};
    ASSERT_EQ(0, sigaction(SIGSEGV, nullptr, &After));
    ASSERT_TRUE(After.sa_flags & SA_SIGINFO);
    EXPECT_EQ(Host.sa_sigaction, After.sa_sigaction);
  };
  // Isolate the process-wide signal disposition and crash recovery setting
  // from other libclang tests.
  ASSERT_EXIT(
      {
        CheckHandler();
        // In threadsafe mode the child re-executes SetUp with its own TestDir.
        TearDown();
        std::_Exit(HasFailure() ? 1 : 0);
      },
      ::testing::ExitedWithCode(0), "");
}
#endif

TEST_F(LibclangRebuildQueryTest, InvalidSnapshots) {
  struct {
    const char *Name;
    const char *Contents;
    const char *Kind;
    const char *Detail;
  } Cases[] = {
      {"missing.json", nullptr, "query-error", "snapshot-load-failed"},
      {"corrupt.json", "{", "query-error", "snapshot-load-failed"},
      {"invalid.json", "{}", "query-error", "snapshot-load-failed"},
      {"old.json",
       R"json({"version":1,"serialized_asts":[],"modules":[],"decl_deps":[],"macro_deps":[]})json",
       "snapshot-version-mismatch", "snapshot-version-unsupported"},
      {"future.json",
       R"json({"version":999,"serialized_asts":[],"modules":[],"decl_deps":[],"macro_deps":[]})json",
       "snapshot-version-mismatch", "snapshot-version-unsupported"}};
  for (const auto &Case : Cases) {
    SCOPED_TRACE(Case.Name);
    if (Case.Contents)
      writeFile(Case.Name, Case.Contents);
    Options.SnapshotPath = Case.Name;
    expectUnknown(&Options);
    ASSERT_EQ(1u, Reasons.Count);
    ASSERT_NE(nullptr, Reasons.Items);
    EXPECT_STREQ(Case.Kind, Reasons.Items[0].Kind);
    EXPECT_STREQ(Case.Detail, Reasons.Items[0].Detail);
  }
}

TEST_F(LibclangRebuildQueryTest, InvalidOptions) {
  expectUnknown(nullptr);
  struct {
    const char *Name;
    void (*Invalidate)(CXRebuildQueryOptions &);
  } Cases[] = {
      {"zero size", [](auto &O) { O.Size = 0; }},
      {"short size", [](auto &O) { --O.Size; }},
      {"large size", [](auto &O) { ++O.Size; }},
      {"null snapshot", [](auto &O) { O.SnapshotPath = nullptr; }},
      {"empty snapshot", [](auto &O) { O.SnapshotPath = ""; }},
      {"null directory", [](auto &O) { O.WorkingDirectory = nullptr; }},
      {"empty directory", [](auto &O) { O.WorkingDirectory = ""; }},
      {"relative directory", [](auto &O) { O.WorkingDirectory = "."; }},
      {"null argv", [](auto &O) { O.Argv = nullptr; }},
      {"empty argv", [](auto &O) { O.Argc = 0; }},
      {"only executable", [](auto &O) { O.Argc = 1; }},
      {"null modules with count", [](auto &O) { O.NumModules = 1; }},
      {"null unchanged with count",
       [](auto &O) { O.NumUnchangedModules = 1; }}};
  for (const auto &Case : Cases) {
    SCOPED_TRACE(Case.Name);
    CXRebuildQueryOptions Invalid = Options;
    Case.Invalidate(Invalid);
    expectUnknown(&Invalid);
  }

  const char *BadArgv[][4] = {
      {nullptr, "-std=c++20", "-c", "nonexistent.cpp"},
      {"", "-std=c++20", "-c", "nonexistent.cpp"},
      {"clang", "-std=c++20", "-c", nullptr},
      {"clang", "-not-a-clang-option", "-c", "nonexistent.cpp"},
      {"clang", "-c", "nonexistent.cpp", "-o"},
      {"clang", "-c", "first.cpp", "second.cpp"}};
  for (const auto &Argv : BadArgv) {
    Options.Argv = Argv;
    expectUnknown(&Options);
  }
}

TEST_F(LibclangRebuildQueryTest, InvalidModuleEntries) {
  const CXRebuildQueryModule Modules[] = {
      {nullptr, "A.pcm"}, {"", "A.pcm"}, {"A", nullptr}, {"A", ""}};
  for (const auto &Module : Modules) {
    Options.Modules = &Module;
    Options.NumModules = 1;
    expectUnknown(&Options);
  }

  Options.Modules = nullptr;
  Options.NumModules = 0;
  const char *Unchanged[] = {nullptr};
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  expectUnknown(&Options);
}

TEST_F(LibclangRebuildQueryTest, ZeroCountsIgnorePointers) {
  const CXRebuildQueryModule Module{nullptr, nullptr};
  const char *Unchanged[] = {nullptr};
  Options.Modules = &Module;
  Options.UnchangedModules = Unchanged;
  expectNoRebuild();
}

TEST_F(LibclangRebuildQueryTest, ErrorBufferBounds) {
  Options.SnapshotPath = "missing.json";
  ASSERT_EQ(CXRebuildQuery_Unknown, query(false));
  ASSERT_GT(std::strlen(Error), 7u);
  std::string FullError = Error;

  char Buffer[10];
  std::memset(Buffer, '#', sizeof(Buffer));
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, Buffer + 1, 8, nullptr));
  EXPECT_EQ('#', Buffer[0]);
  EXPECT_EQ('#', Buffer[9]);
  EXPECT_EQ('\0', Buffer[8]);
  EXPECT_EQ(FullError.substr(0, 7), std::string(Buffer + 1, 7));

  std::memset(Buffer, '#', sizeof(Buffer));
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, Buffer + 1, 1, nullptr));
  EXPECT_EQ('#', Buffer[0]);
  EXPECT_EQ('\0', Buffer[1]);
  EXPECT_EQ('#', Buffer[2]);

  Buffer[1] = '#';
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, Buffer + 1, 0, nullptr));
  EXPECT_EQ('#', Buffer[0]);
  EXPECT_EQ('#', Buffer[1]);
  EXPECT_EQ('#', Buffer[2]);
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, nullptr, 0, nullptr));

  Options.SnapshotPath = "snapshot.json";
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, nullptr, 1, nullptr));
}

TEST_F(LibclangRebuildQueryTest, DisposeReasons) {
  clang_disposeRebuildQueryReasons(nullptr);
  clang_disposeRebuildQueryReasons(&Reasons);
  EXPECT_EQ(nullptr, Reasons.Items);
  EXPECT_EQ(0u, Reasons.Count);

  Options.SnapshotPath = "missing.json";
  ASSERT_EQ(CXRebuildQuery_Unknown, query(true));
  ASSERT_NE(nullptr, Reasons.Items);
  ASSERT_NE(0u, Reasons.Count);
  const auto *Items = Reasons.Items;
  size_t Count = Reasons.Count;
  Options.SnapshotPath = "snapshot.json";
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_queryModuleRebuild(&Options, Error, sizeof(Error), &Reasons));
  EXPECT_NE('\0', Error[0]);
  EXPECT_EQ(Items, Reasons.Items);
  EXPECT_EQ(Count, Reasons.Count);
  for (unsigned I = 0; I != 2; ++I) {
    clang_disposeRebuildQueryReasons(&Reasons);
    EXPECT_EQ(nullptr, Reasons.Items);
    EXPECT_EQ(0u, Reasons.Count);
  }
}

TEST_F(LibclangRebuildQueryTest, InvalidUnchangedNames) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("placeholder.pcm", "not a PCM");
  const CXRebuildQueryModule Module{"A", "placeholder.pcm"};
  Options.Modules = &Module;
  Options.NumModules = 1;
  for (const char *Name : {"NotInSnapshot", ""}) {
    SCOPED_TRACE(Name);
    const char *Unchanged[] = {"A", Name};
    Options.UnchangedModules = Unchanged;
    Options.NumUnchangedModules = std::size(Unchanged);
    expectUnknown(&Options);
    EXPECT_NE(std::string::npos,
              std::string(Error).find(std::string("'") + Name + "'"));
    ASSERT_EQ(1u, Reasons.Count);
    ASSERT_NE(nullptr, Reasons.Items);
    EXPECT_STREQ("query-error", Reasons.Items[0].Kind);
    EXPECT_STREQ(Name, Reasons.Items[0].ModuleName);
    EXPECT_STREQ("unchanged-modules-load-failed", Reasons.Items[0].Detail);
  }
}

TEST_F(LibclangRebuildQueryTest, MissingPCMWithAndWithoutHint) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  const CXRebuildQueryModule Module{"A", "missing.pcm"};
  const char *Unchanged[] = {"A"};
  Options.Modules = &Module;
  Options.NumModules = 1;
  Options.UnchangedModules = Unchanged;
  for (unsigned Count : {0u, 1u}) {
    SCOPED_TRACE(Count);
    Options.NumUnchangedModules = Count;
    expectUnknown(&Options);
    ASSERT_EQ(1u, Reasons.Count);
    ASSERT_NE(nullptr, Reasons.Items);
    EXPECT_STREQ("module-missing", Reasons.Items[0].Kind);
    EXPECT_STREQ("A", Reasons.Items[0].ModuleName);
    EXPECT_STREQ("prebuilt-module-load-failed", Reasons.Items[0].Detail);
    EXPECT_NE(std::string::npos,
              std::string(Error).find("prebuilt-module-load-failed:A"));
  }
}

TEST_F(LibclangRebuildQueryTest, WorkingDirectoryMustMatchRequest) {
  ASSERT_FALSE(llvm::sys::fs::create_directory(path("sub")));
  std::string Dot = TestDir + "/.";
  std::string Joined = "-working-directory=" + TestDir;
  std::string Sub = path("sub");
  std::string SubParent = Sub + "/..";
  const std::vector<std::vector<const char *>> Matching = {
      {"-working-directory", TestDir.c_str()},
      {"-working-directory", "."},
      {"-working-directory", Dot.c_str()},
      {"-working-directory", SubParent.c_str()},
      {Joined.c_str()},
      {"-Xclang", "-working-directory", "-Xclang", TestDir.c_str()}};
  const std::vector<std::vector<const char *>> Conflicting = {
      {"-working-directory", Sub.c_str()},
      {"-working-directory", "sub"},
      {"-working-directory", "missing"},
      {"-Xclang", "-working-directory", "-Xclang", Sub.c_str()}};
  auto MakeArgv = [&](const std::vector<const char *> &Extra) {
    std::vector<const char *> Argv(std::begin(DefaultArgv),
                                   std::end(DefaultArgv));
    Argv.insert(Argv.begin() + 1, Extra.begin(), Extra.end());
    return Argv;
  };
  for (const auto &Extra : Matching) {
    SCOPED_TRACE(Extra.back());
    auto Argv = MakeArgv(Extra);
    Options.Argv = Argv.data();
    Options.Argc = Argv.size();
    expectNoRebuild();
  }
  for (const auto &Extra : Conflicting) {
    SCOPED_TRACE(Extra.back());
    auto Argv = MakeArgv(Extra);
    Options.Argv = Argv.data();
    Options.Argc = Argv.size();
    expectUnknown(&Options);
    EXPECT_NE(std::string::npos, std::string(Error).find("-working-directory"));
  }
}

TEST_F(LibclangRebuildQueryTest, UnchangedPlaceholderAndDuplicateHints) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("placeholder.pcm", "not a PCM");
  const CXRebuildQueryModule Module{"A", "placeholder.pcm"};
  const char *Unchanged[] = {"A", "A"};
  Options.Modules = &Module;
  Options.NumModules = 1;
  Options.UnchangedModules = Unchanged;
  for (unsigned Count : {1u, 2u}) {
    SCOPED_TRACE(Count);
    Options.NumUnchangedModules = Count;
    expectNoRebuild();
  }
  Options.NumUnchangedModules = 0;
  expectUnknown(&Options);
}

TEST_F(LibclangRebuildQueryTest, CycleDoesNotMaskInvalidPCM) {
  writeFile("snapshot.json", CycleRebuildSnapshot);
  writeFile("placeholder.pcm", "not a PCM");
  const CXRebuildQueryModule Module{"A", "placeholder.pcm"};
  Options.Modules = &Module;
  Options.NumModules = 1;
  expectUnknown(&Options);
  ASSERT_EQ(1u, Reasons.Count);
  EXPECT_STREQ("module-missing", Reasons.Items[0].Kind);
  EXPECT_STREQ("prebuilt-module-load-failed", Reasons.Items[0].Detail);
}

TEST_F(LibclangRebuildQueryTest, CycleReasonsOwnTheirStrings) {
  writeFile("snapshot.json", CycleRebuildSnapshot);
  writeFile("placeholder.pcm", "not a PCM");
  {
    std::string Name = "A", PCM = "placeholder.pcm", Snapshot = "snapshot.json";
    std::string Directory = TestDir;
    const CXRebuildQueryModule Module{Name.c_str(), PCM.c_str()};
    const char *Unchanged[] = {Name.c_str()};
    const char *Argv[] = {"clang", "-std=c++20", "-c", "nonexistent.cpp"};
    CXRebuildQueryOptions Local = Options;
    Local.SnapshotPath = Snapshot.c_str();
    Local.WorkingDirectory = Directory.c_str();
    Local.Argv = Argv;
    Local.Modules = &Module;
    Local.NumModules = 1;
    Local.UnchangedModules = Unchanged;
    Local.NumUnchangedModules = std::size(Unchanged);
    EXPECT_EQ(CXRebuildQuery_Rebuild, query(&Local, false)) << Error;
    EXPECT_STREQ("", Error);
    ASSERT_EQ(CXRebuildQuery_Rebuild, query(&Local, true)) << Error;
    EXPECT_STREQ("", Error);
    Name.assign(Name.size(), 'x');
    PCM.assign(PCM.size(), 'x');
    Snapshot.assign(Snapshot.size(), 'x');
    Directory.assign(Directory.size(), 'x');
  }

  writeFile("snapshot.json", EmptyRebuildSnapshot);
  CXRebuildQueryReasons Other{};
  EXPECT_EQ(CXRebuildQuery_NoRebuild,
            clang_queryModuleRebuild(&Options, Error, sizeof(Error), &Other))
      << Error;
  clang_disposeRebuildQueryReasons(&Other);

  ASSERT_EQ(1u, Reasons.Count);
  ASSERT_NE(nullptr, Reasons.Items);
  const auto &Reason = Reasons.Items[0];
  EXPECT_STREQ("decl-impact-cycle", Reason.Kind);
  EXPECT_STREQ("A", Reason.ModuleName);
  EXPECT_STREQ("0x00000000000001", Reason.Identity);
  EXPECT_STREQ("class_layout", Reason.DeclKind);
  EXPECT_STREQ("struct Widget", Reason.DisplayName);
  EXPECT_STREQ("ast", Reason.Source);
  EXPECT_STREQ("decl-impact-cycle-detected-contact-developer", Reason.Detail);
}

TEST_F(LibclangRebuildQueryTest, OverridesStaleModulePaths) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("placeholder.pcm", "not a PCM");
  const CXRebuildQueryModule Module{"A", "placeholder.pcm"};
  const char *Unchanged[] = {"A"};
  const char *Argv[] = {"clang",
                        "-std=c++20",
                        "-c",
                        "nonexistent.cpp",
                        "-fmodule-file=A=stale.pcm",
                        "-fmodule-file=stale.pcm",
                        "-fprebuilt-module-path=missing-directory"};
  Options.Argv = Argv;
  Options.Argc = std::size(Argv);
  Options.Modules = &Module;
  Options.NumModules = 1;
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  expectNoRebuild();
}

TEST_F(LibclangRebuildQueryTest, DiscardsUnrequestedModulePaths) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("A.pcm", "not a PCM");
  const char *Unchanged[] = {"A"};
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  for (const char *OldPath :
       {"-fmodule-file=A=A.pcm", "-fprebuilt-module-path=."}) {
    SCOPED_TRACE(OldPath);
    const char *Argv[] = {"clang", "-std=c++20", "-c", "nonexistent.cpp",
                          OldPath};
    Options.Argv = Argv;
    Options.Argc = std::size(Argv);
    expectUnknown(&Options);
    ASSERT_EQ(1u, Reasons.Count);
    ASSERT_NE(nullptr, Reasons.Items);
    EXPECT_STREQ("module-missing", Reasons.Items[0].Kind);
    EXPECT_STREQ("A", Reasons.Items[0].ModuleName);
    EXPECT_STREQ("module-file-not-found-for:A", Reasons.Items[0].Detail);
  }
}

TEST_F(LibclangRebuildQueryTest, DoesNotOverwriteOldOutputs) {
  const char *Outputs[] = {"old.o",   "old.d",          "old.commands.json",
                           "old.dia", "old.trace.json", "old.snapshot.json"};
  for (const char *Output : Outputs)
    writeFile(Output, "do not overwrite\n");
  std::vector<std::string> Args = {
      "clang",
      "-std=c++20",
      "-c",
      "nonexistent.cpp",
      "-o",
      path("old.o"),
      "-MD",
      "-MF",
      path("old.d"),
      "-MJ",
      path("old.commands.json"),
      "--serialize-diagnostics",
      path("old.dia"),
      "-ftime-trace=" + path("old.trace.json"),
      "-ftu-snapshot-output=" + path("old.snapshot.json"),
      "-Xclang",
      "-fmodule-rebuild-query-snapshot=stale.json",
      "-Xclang",
      "-fmodule-rebuild-query-unchanged-modules=stale-hints.json",
      "-Xclang",
      "-fmodule-rebuild-query-reasons"};
  std::vector<const char *> Argv;
  for (const std::string &Arg : Args)
    Argv.push_back(Arg.c_str());
  Options.Argv = Argv.data();
  Options.Argc = Argv.size();
  expectNoRebuild();
  Options.SnapshotPath = "missing.json";
  expectUnknown(&Options);

  for (const char *Output : Outputs) {
    SCOPED_TRACE(Output);
    auto Contents = llvm::MemoryBuffer::getFile(path(Output));
    ASSERT_TRUE(Contents);
    EXPECT_EQ("do not overwrite\n", (*Contents)->getBuffer());
  }
}

TEST_F(LibclangRebuildQueryTest, DoesNotPrintDiagnostics) {
  const char *Argv[] = {"clang", "-std=c++20", "-Werror", "-v", "-c",
                        "nonexistent.cpp"};
  Options.Argv = Argv;
  Options.Argc = std::size(Argv);
  testing::internal::CaptureStdout();
  testing::internal::CaptureStderr();
  EXPECT_EQ(CXRebuildQuery_NoRebuild, query(false)) << Error;
  Options.SnapshotPath = "missing.json";
  EXPECT_EQ(CXRebuildQuery_Unknown, query(true));
  std::string Stdout = testing::internal::GetCapturedStdout();
  std::string Stderr = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(Stdout.empty()) << Stdout;
  EXPECT_TRUE(Stderr.empty()) << Stderr;
}

TEST_F(LibclangRebuildQueryTest, SilentDiagnosticFormatsAndFrontendVerbosity) {
  const std::vector<const char *> ExtraArgs[] = {
      {"-fdiagnostics-format=sarif"}, {"-Xclang", "-v"}};
  for (const auto &Extra : ExtraArgs) {
    SCOPED_TRACE(Extra.front());
    std::vector<const char *> Argv(std::begin(DefaultArgv), std::end(DefaultArgv));
    Argv.insert(Argv.end(), Extra.begin(), Extra.end());
    Options.Argv = Argv.data();
    Options.Argc = Argv.size();
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    expectNoRebuild();
    std::string Stdout = testing::internal::GetCapturedStdout();
    std::string Stderr = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(Stdout.empty()) << Stdout;
    EXPECT_TRUE(Stderr.empty()) << Stderr;
  }
}

TEST_F(LibclangRebuildQueryTest, RejectsDriverSideEffects) {
  writeFile("sentinel.json", "do not overwrite\n");
  const std::string MJ = "-MJ" + path("sentinel.json");
  const std::vector<const char *> ExtraArgs[] = {
      {"-Xarch_host", MJ.c_str()}, {"-no-integrated-cpp"},
      {"-ccc-print-phases"},      {"-ccc-print-bindings"},
      {"--autocomplete=-std"}};
  for (const auto &Extra : ExtraArgs) {
    SCOPED_TRACE(Extra.front());
    std::vector<const char *> Argv(std::begin(DefaultArgv), std::end(DefaultArgv));
    Argv.insert(Argv.end(), Extra.begin(), Extra.end());
    Options.Argv = Argv.data();
    Options.Argc = Argv.size();
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    expectUnknown(&Options);
    std::string Stdout = testing::internal::GetCapturedStdout();
    std::string Stderr = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(Stdout.empty()) << Stdout;
    EXPECT_TRUE(Stderr.empty()) << Stderr;
    auto Contents = llvm::MemoryBuffer::getFile(path("sentinel.json"));
    ASSERT_TRUE(Contents);
    EXPECT_EQ("do not overwrite\n", (*Contents)->getBuffer());
  }
}

TEST_F(LibclangRebuildQueryTest, RejectsExplicitAndImplicitPCH) {
  writeFile("header.h", "");
  writeFile("header.h.pch", "not a PCH");
  const char *Includes[][2] = {
      {"-include-pch", "header.h.pch"}, {"-include", "header.h"}};
  for (const auto &Include : Includes) {
    SCOPED_TRACE(Include[0]);
    const char *Argv[] = {"clang", "-std=c++20", "-c", "nonexistent.cpp",
                          Include[0], Include[1]};
    Options.Argv = Argv;
    Options.Argc = std::size(Argv);
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    expectUnknown(&Options);
    std::string Stdout = testing::internal::GetCapturedStdout();
    std::string Stderr = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(Stdout.empty()) << Stdout;
    EXPECT_TRUE(Stderr.empty()) << Stderr;
  }
}

TEST_F(LibclangRebuildQueryTest, AppliesVFSOverlays) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("real.pcm", "not a PCM");
  const std::string VirtualPCM = path("virtual.pcm");
  ASSERT_FALSE(llvm::sys::fs::exists(VirtualPCM));
  writeFile("overlay.yaml", "version: 0\nroots:\n  - type: file\n    name: '" +
                                VirtualPCM + "'\n    external-contents: '" +
                                path("real.pcm") + "'\n");
  const CXRebuildQueryModule Module{"A", VirtualPCM.c_str()};
  const char *Unchanged[] = {"A"};
  Options.Modules = &Module;
  Options.NumModules = 1;
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  const std::string OverlayPath = path("overlay.yaml");
  const char *Argv[] = {"clang", "-std=c++20", "-c", "nonexistent.cpp",
                        "-ivfsoverlay", OverlayPath.c_str()};
  Options.Argv = Argv;
  Options.Argc = std::size(Argv);
  testing::internal::CaptureStdout();
  testing::internal::CaptureStderr();
  expectNoRebuild();
  std::string Stdout = testing::internal::GetCapturedStdout();
  std::string Stderr = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(Stdout.empty()) << Stdout;
  EXPECT_TRUE(Stderr.empty()) << Stderr;
}

TEST_F(LibclangRebuildQueryTest, SilentlyRejectsInvalidVFSOverlays) {
  writeFile("corrupt.yaml", "version: 0\nroots: [\n");
  // An empty snapshot ensures failure is not just a missing module file.
  for (const char *Overlay : {"corrupt.yaml", "missing.yaml"}) {
    SCOPED_TRACE(Overlay);
    const std::string OverlayPath = path(Overlay);
    const char *Argv[] = {"clang", "-std=c++20", "-c", "nonexistent.cpp",
                          "-ivfsoverlay", OverlayPath.c_str()};
    Options.Argv = Argv;
    Options.Argc = std::size(Argv);
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    expectUnknown(&Options);
    std::string Stdout = testing::internal::GetCapturedStdout();
    std::string Stderr = testing::internal::GetCapturedStderr();
    EXPECT_TRUE(Stdout.empty()) << Stdout;
    EXPECT_TRUE(Stderr.empty()) << Stderr;
  }
}

TEST_F(LibclangRebuildQueryTest, RejectsConflictingModuleMappings) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("first.pcm", "not a PCM");
  writeFile("second.pcm", "not a PCM");
  const CXRebuildQueryModule Modules[] = {
      {"A", "first.pcm"}, {"A", "second.pcm"}};
  const char *Unchanged[] = {"A"};
  Options.Modules = Modules;
  Options.NumModules = 1;
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  expectNoRebuild();
  Options.NumModules = std::size(Modules);
  expectUnknown(&Options);
}

TEST_F(LibclangRebuildQueryTest, AcceptsNormalizedDuplicateModuleMappings) {
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  writeFile("first.pcm", "not a PCM");
  const CXRebuildQueryModule Modules[] = {
      {"A", "./first.pcm"}, {"A", "first.pcm"}};
  const char *Unchanged[] = {"A"};
  Options.Modules = Modules;
  Options.NumModules = std::size(Modules);
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = std::size(Unchanged);
  expectNoRebuild();
}

#ifdef LLVM_ON_UNIX
TEST_F(LibclangRebuildQueryTest, ParentOfSymlinkUsesPhysicalDirectory) {
  ASSERT_FALSE(llvm::sys::fs::create_directories(path("other/sub")));
  ASSERT_FALSE(llvm::sys::fs::create_link(path("other/sub"), path("link")));
  writeFile("other/snapshot.json", ModuleRebuildSnapshot);
  // The root snapshot has no dependencies. The one in other/ requires A.
  Options.SnapshotPath = "link/../snapshot.json";
  expectUnknown(&Options);
}
#endif

TEST_F(LibclangRebuildQueryTest, ModuleRebuildSessionReuseAcrossQueries) {
  EXPECT_EQ(nullptr, clang_ModuleRebuildSession_create(1));
  CXModuleRebuildSession Session = clang_ModuleRebuildSession_create(0);
  ASSERT_NE(nullptr, Session);

  // Invalid session or request must fail safely.
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_ModuleRebuildSession_query(nullptr, &Options, Error,
                                             sizeof(Error), nullptr));
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_ModuleRebuildSession_query(Session, nullptr, Error,
                                             sizeof(Error), nullptr));

  // Query multiple TUs sharing identical compiler flags (reusing cached
  // CompilerInvocation) and verify consistent results in boolean & detailed
  // modes.
  const char *Argv1[] = {"clang", "-std=c++20", "-c", "tu1.cpp"};
  const char *Argv2[] = {"clang", "-std=c++20", "-c", "tu2.cpp"};
  for (int Iter = 0; Iter < 3; ++Iter) {
    Options.Argv = (Iter % 2 == 0) ? Argv1 : Argv2;
    Options.Argc = 4;
    clang_disposeRebuildQueryReasons(&Reasons);
    std::strcpy(Error, "stale error");
    EXPECT_EQ(CXRebuildQuery_NoRebuild,
              clang_ModuleRebuildSession_query(Session, &Options, Error,
                                               sizeof(Error),
                                               Iter == 2 ? &Reasons : nullptr))
        << Error;
    EXPECT_STREQ("", Error);
    EXPECT_EQ(0u, Reasons.Count);
  }

  // Reusing the session with a changed snapshot still reflects the new state.
  writeFile("snapshot.json", ModuleRebuildSnapshot);
  const CXRebuildQueryModule MissingModules[] = {{"A", "missing.pcm"}};
  Options.Modules = MissingModules;
  Options.NumModules = 1;
  clang_disposeRebuildQueryReasons(&Reasons);
  EXPECT_EQ(CXRebuildQuery_Unknown,
            clang_ModuleRebuildSession_query(Session, &Options, Error,
                                             sizeof(Error), &Reasons));
  EXPECT_NE('\0', Error[0]);

  // Marking an existing PCM unchanged reuses the session cleanly and succeeds.
  writeFile("a.pcm", "not a PCM");
  const CXRebuildQueryModule ExistingModules[] = {{"A", "a.pcm"}};
  Options.Modules = ExistingModules;
  Options.NumModules = 1;
  const char *Unchanged[] = {"A"};
  Options.UnchangedModules = Unchanged;
  Options.NumUnchangedModules = 1;
  clang_disposeRebuildQueryReasons(&Reasons);
  EXPECT_EQ(CXRebuildQuery_NoRebuild,
            clang_ModuleRebuildSession_query(Session, &Options, Error,
                                             sizeof(Error), &Reasons))
      << Error;
  EXPECT_STREQ("", Error);

  clang_ModuleRebuildSession_dispose(Session);
  clang_ModuleRebuildSession_dispose(nullptr);
}

TEST_F(LibclangParseTest, GlobalOptions) {
  EXPECT_EQ(clang_CXIndex_getGlobalOptions(Index), CXGlobalOpt_None);
}

class LibclangIndexOptionsTest : public LibclangParseTest {
  virtual void AdjustOptions(CXIndexOptions &Opts) {}

protected:
  void CreateIndex() override {
    CXIndexOptions Opts;
    memset(&Opts, 0, sizeof(Opts));
    Opts.Size = sizeof(CXIndexOptions);
    AdjustOptions(Opts);
    Index = clang_createIndexWithOptions(&Opts);
    ASSERT_TRUE(Index);
  }
};

TEST_F(LibclangIndexOptionsTest, GlobalOptions) {
  EXPECT_EQ(clang_CXIndex_getGlobalOptions(Index), CXGlobalOpt_None);
}

class LibclangIndexingEnabledIndexOptionsTest
    : public LibclangIndexOptionsTest {
  void AdjustOptions(CXIndexOptions &Opts) override {
    Opts.ThreadBackgroundPriorityForIndexing = CXChoice_Enabled;
  }
};

TEST_F(LibclangIndexingEnabledIndexOptionsTest, GlobalOptions) {
  EXPECT_EQ(clang_CXIndex_getGlobalOptions(Index),
            CXGlobalOpt_ThreadBackgroundPriorityForIndexing);
}

class LibclangIndexingDisabledEditingEnabledIndexOptionsTest
    : public LibclangIndexOptionsTest {
  void AdjustOptions(CXIndexOptions &Opts) override {
    Opts.ThreadBackgroundPriorityForIndexing = CXChoice_Disabled;
    Opts.ThreadBackgroundPriorityForEditing = CXChoice_Enabled;
  }
};

TEST_F(LibclangIndexingDisabledEditingEnabledIndexOptionsTest, GlobalOptions) {
  EXPECT_EQ(clang_CXIndex_getGlobalOptions(Index),
            CXGlobalOpt_ThreadBackgroundPriorityForEditing);
}

class LibclangBothEnabledIndexOptionsTest : public LibclangIndexOptionsTest {
  void AdjustOptions(CXIndexOptions &Opts) override {
    Opts.ThreadBackgroundPriorityForIndexing = CXChoice_Enabled;
    Opts.ThreadBackgroundPriorityForEditing = CXChoice_Enabled;
  }
};

TEST_F(LibclangBothEnabledIndexOptionsTest, GlobalOptions) {
  EXPECT_EQ(clang_CXIndex_getGlobalOptions(Index),
            CXGlobalOpt_ThreadBackgroundPriorityForAll);
}

class LibclangPreambleStorageTest : public LibclangParseTest {
  std::string Main = "main.cpp";

protected:
  std::string PreambleDir;
  void InitializePreambleDir() {
    llvm::SmallString<128> PathBuffer(TestDir);
    llvm::sys::path::append(PathBuffer, "preambles");
    namespace fs = llvm::sys::fs;
    ASSERT_FALSE(fs::create_directory(PathBuffer, false, fs::perms::owner_all));

    PreambleDir = static_cast<std::string>(PathBuffer);
    FilesAndDirsToRemove.insert(PreambleDir);
  }

public:
  void CountPreamblesInPreambleDir(int PreambleCount) {
    // For some reason, the preamble is not created without '\n' before `int`.
    WriteFile(Main, "\nint main() {}");

    TUFlags |= CXTranslationUnit_CreatePreambleOnFirstParse;
    ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0,
                                         nullptr, 0, TUFlags);

    int FileCount = 0;

    namespace fs = llvm::sys::fs;
    std::error_code EC;
    for (fs::directory_iterator File(PreambleDir, EC), FileEnd;
         File != FileEnd && !EC; File.increment(EC)) {
      ++FileCount;

      EXPECT_EQ(File->type(), fs::file_type::regular_file);

      const auto Filename = llvm::sys::path::filename(File->path());
      EXPECT_EQ(Filename.size(), std::strlen("preamble-%%%%%%.pch"));
      EXPECT_TRUE(Filename.starts_with("preamble-"));
      EXPECT_TRUE(Filename.ends_with(".pch"));

      const auto Status = File->status();
      ASSERT_TRUE(Status);
      if (false) {
        // The permissions assertion below fails, because the .pch.tmp file is
        // created with default permissions and replaces the .pch file along
        // with its permissions. Therefore the permissions set in
        // TempPCHFile::create() don't matter in the end.
        EXPECT_EQ(Status->permissions(), fs::owner_read | fs::owner_write);
      }
    }

    EXPECT_EQ(FileCount, PreambleCount);
  }
};

class LibclangNotOverriddenPreambleStoragePathTest
    : public LibclangPreambleStorageTest {
protected:
  void CreateIndex() override {
    InitializePreambleDir();
    LibclangPreambleStorageTest::CreateIndex();
  }
};

class LibclangSetPreambleStoragePathTest : public LibclangPreambleStorageTest {
  virtual bool StorePreamblesInMemory() { return false; }
  virtual const char *PreambleStoragePath() = 0;

protected:
  void CreateIndex() override {
    InitializePreambleDir();

    CXIndexOptions Opts{};
    Opts.Size = sizeof(CXIndexOptions);
    Opts.StorePreamblesInMemory = StorePreamblesInMemory();
    Opts.PreambleStoragePath = PreambleStoragePath();
    Index = clang_createIndexWithOptions(&Opts);
    ASSERT_TRUE(Index);
  }
};

class LibclangNullPreambleStoragePathTest
    : public LibclangSetPreambleStoragePathTest {
  const char *PreambleStoragePath() override { return nullptr; }
};
class LibclangEmptyPreambleStoragePathTest
    : public LibclangSetPreambleStoragePathTest {
  const char *PreambleStoragePath() override { return ""; }
};
class LibclangPreambleDirPreambleStoragePathTest
    : public LibclangSetPreambleStoragePathTest {
  const char *PreambleStoragePath() override { return PreambleDir.c_str(); }
};

class LibclangStoreInMemoryNullPreambleStoragePathTest
    : public LibclangNullPreambleStoragePathTest {
  bool StorePreamblesInMemory() override { return true; }
};
class LibclangStoreInMemoryEmptyPreambleStoragePathTest
    : public LibclangEmptyPreambleStoragePathTest {
  bool StorePreamblesInMemory() override { return true; }
};
class LibclangStoreInMemoryPreambleDirPreambleStoragePathTest
    : public LibclangPreambleDirPreambleStoragePathTest {
  bool StorePreamblesInMemory() override { return true; }
};

TEST_F(LibclangNotOverriddenPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(0);
}
TEST_F(LibclangNullPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(0);
}
TEST_F(LibclangEmptyPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(0);
}
TEST_F(LibclangPreambleDirPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(1);
}
TEST_F(LibclangStoreInMemoryNullPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(0);
}
TEST_F(LibclangStoreInMemoryEmptyPreambleStoragePathTest, CountPreambles) {
  CountPreamblesInPreambleDir(0);
}
TEST_F(LibclangStoreInMemoryPreambleDirPreambleStoragePathTest,
       CountPreambles) {
  CountPreamblesInPreambleDir(0);
}

TEST_F(LibclangParseTest, AllSkippedRanges) {
  std::string Header = "header.h", Main = "main.cpp";
  WriteFile(Header,
    "#ifdef MANGOS\n"
    "printf(\"mmm\");\n"
    "#endif");
  WriteFile(Main,
    "#include \"header.h\"\n"
    "#ifdef KIWIS\n"
    "printf(\"mmm!!\");\n"
    "#endif");

  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0,
                                       nullptr, 0, TUFlags);

  CXSourceRangeList *Ranges = clang_getAllSkippedRanges(ClangTU);
  EXPECT_EQ(2U, Ranges->count);
  
  CXSourceLocation cxl;
  unsigned line;
  cxl = clang_getRangeStart(Ranges->ranges[0]);
  clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
  EXPECT_EQ(1U, line);
  cxl = clang_getRangeEnd(Ranges->ranges[0]);
  clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
  EXPECT_EQ(3U, line);

  cxl = clang_getRangeStart(Ranges->ranges[1]);
  clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
  EXPECT_EQ(2U, line);
  cxl = clang_getRangeEnd(Ranges->ranges[1]);
  clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
  EXPECT_EQ(4U, line);

  clang_disposeSourceRangeList(Ranges);
}

TEST_F(LibclangParseTest, EvaluateChildExpression) {
  std::string Main = "main.m";
  WriteFile(Main, "#define kFOO @\"foo\"\n"
                  "void foobar(void) {\n"
                  " {kFOO;}\n"
                  "}\n");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_FunctionDecl) {
          int numberedStmt = 0;
          clang_visitChildren(
              cursor,
              [](CXCursor cursor, CXCursor parent,
                 CXClientData client_data) -> CXChildVisitResult {
                int &numberedStmt = *((int *)client_data);
                if (clang_getCursorKind(cursor) == CXCursor_CompoundStmt) {
                  if (numberedStmt) {
                    CXEvalResult RE = clang_Cursor_Evaluate(cursor);
                    EXPECT_NE(RE, nullptr);
                    EXPECT_EQ(clang_EvalResult_getKind(RE),
                              CXEval_ObjCStrLiteral);
                    clang_EvalResult_dispose(RE);
                    return CXChildVisit_Break;
                  }
                  numberedStmt++;
                }
                return CXChildVisit_Recurse;
              },
              &numberedStmt);
          EXPECT_EQ(numberedStmt, 1);
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

class LibclangReparseTest : public LibclangParseTest {
public:
  void DisplayDiagnostics() {
    unsigned NumDiagnostics = clang_getNumDiagnostics(ClangTU);
    for (unsigned i = 0; i < NumDiagnostics; ++i) {
      auto Diag = clang_getDiagnostic(ClangTU, i);
      LLVM_DEBUG(llvm::dbgs()
                 << clang_getCString(clang_formatDiagnostic(
                        Diag, clang_defaultDiagnosticDisplayOptions()))
                 << "\n");
      clang_disposeDiagnostic(Diag);
    }
  }
  bool ReparseTU(unsigned num_unsaved_files, CXUnsavedFile* unsaved_files) {
    if (clang_reparseTranslationUnit(ClangTU, num_unsaved_files, unsaved_files,
                                     clang_defaultReparseOptions(ClangTU))) {
      LLVM_DEBUG(llvm::dbgs() << "Reparse failed\n");
      return false;
    }
    DisplayDiagnostics();
    return true;
  }
};

TEST_F(LibclangReparseTest, FileName) {
  std::string CppName = "main.cpp";
  WriteFile(CppName, "int main() {}");
  ClangTU = clang_parseTranslationUnit(Index, CppName.c_str(), nullptr, 0,
                                       nullptr, 0, TUFlags);
  CXFile cxf = clang_getFile(ClangTU, CppName.c_str());

  CXString cxname = clang_getFileName(cxf);
  ASSERT_STREQ(clang_getCString(cxname), CppName.c_str());
  clang_disposeString(cxname);

  cxname = clang_File_tryGetRealPathName(cxf);
  ASSERT_TRUE(llvm::StringRef(clang_getCString(cxname)).ends_with("main.cpp"));
  clang_disposeString(cxname);
}

TEST_F(LibclangReparseTest, Reparse) {
  const char *HeaderTop = "#ifndef H\n#define H\nstruct Foo { int bar;";
  const char *HeaderBottom = "\n};\n#endif\n";
  const char *CppFile = "#include \"HeaderFile.h\"\nint main() {"
                         " Foo foo; foo.bar = 7; foo.baz = 8; }\n";
  std::string HeaderName = "HeaderFile.h";
  std::string CppName = "CppFile.cpp";
  WriteFile(CppName, CppFile);
  WriteFile(HeaderName, std::string(HeaderTop) + HeaderBottom);

  ClangTU = clang_parseTranslationUnit(Index, CppName.c_str(), nullptr, 0,
                                       nullptr, 0, TUFlags);
  EXPECT_EQ(1U, clang_getNumDiagnostics(ClangTU));
  DisplayDiagnostics();

  // Immedaitely reparse.
  ASSERT_TRUE(ReparseTU(0, nullptr /* No unsaved files. */));
  EXPECT_EQ(1U, clang_getNumDiagnostics(ClangTU));

  std::string NewHeaderContents =
      std::string(HeaderTop) + "int baz;" + HeaderBottom;
  WriteFile(HeaderName, NewHeaderContents);

  // Reparse after fix.
  ASSERT_TRUE(ReparseTU(0, nullptr /* No unsaved files. */));
  EXPECT_EQ(0U, clang_getNumDiagnostics(ClangTU));
}

TEST_F(LibclangReparseTest, ReparseWithModule) {
  const char *HeaderTop = "#ifndef H\n#define H\nstruct Foo { int bar;";
  const char *HeaderBottom = "\n};\n#endif\n";
  const char *MFile = "#include \"HeaderFile.h\"\nint main() {"
                         " struct Foo foo; foo.bar = 7; foo.baz = 8; }\n";
  const char *ModFile = "module A { header \"HeaderFile.h\" }\n";
  std::string HeaderName = "HeaderFile.h";
  std::string MName = "MFile.m";
  std::string ModName = "module.modulemap";
  WriteFile(MName, MFile);
  WriteFile(HeaderName, std::string(HeaderTop) + HeaderBottom);
  WriteFile(ModName, ModFile);

  // Removing recursively is necessary to delete the module cache.
  RemoveTestDirRecursivelyDuringTeardown = true;
  std::string ModulesCache = std::string("-fmodules-cache-path=") + TestDir;
  const char *Args[] = { "-fmodules", ModulesCache.c_str(),
                         "-I", TestDir.c_str() };
  int NumArgs = std::size(Args);
  ClangTU = clang_parseTranslationUnit(Index, MName.c_str(), Args, NumArgs,
                                       nullptr, 0, TUFlags);
  EXPECT_EQ(1U, clang_getNumDiagnostics(ClangTU));
  DisplayDiagnostics();

  // Immedaitely reparse.
  ASSERT_TRUE(ReparseTU(0, nullptr /* No unsaved files. */));
  EXPECT_EQ(1U, clang_getNumDiagnostics(ClangTU));

  std::string NewHeaderContents =
      std::string(HeaderTop) + "int baz;" + HeaderBottom;
  WriteFile(HeaderName, NewHeaderContents);

  // Reparse after fix.
  ASSERT_TRUE(ReparseTU(0, nullptr /* No unsaved files. */));
  EXPECT_EQ(0U, clang_getNumDiagnostics(ClangTU));
}

TEST_F(LibclangReparseTest, clang_parseTranslationUnit2FullArgv) {
  // Provide a fake GCC 99.9.9 standard library that always overrides any local
  // GCC installation.
  std::string EmptyFiles[] = {"lib/gcc/arm-linux-gnueabi/99.9.9/crtbegin.o",
                              "include/arm-linux-gnueabi/.keep",
                              "include/c++/99.9.9/vector"};

  for (auto &Name : EmptyFiles)
    WriteFile(Name, "\n");

  std::string Filename = "test.cc";
  WriteFile(Filename, "#include <vector>\n");

  std::string Clang = "bin/clang";
  WriteFile(Clang, "");

  const char *Argv[] = {Clang.c_str(), "-target", "arm-linux-gnueabi",
                        "-stdlib=libstdc++", "--gcc-toolchain="};

  EXPECT_EQ(CXError_Success,
            clang_parseTranslationUnit2FullArgv(Index, Filename.c_str(), Argv,
                                                std::size(Argv),
                                                nullptr, 0, TUFlags, &ClangTU));
  EXPECT_EQ(0U, clang_getNumDiagnostics(ClangTU));
  DisplayDiagnostics();
}

class LibclangPrintingPolicyTest : public LibclangParseTest {
public:
  CXPrintingPolicy Policy = nullptr;

  void SetUp() override {
    LibclangParseTest::SetUp();
    std::string File = "file.cpp";
    WriteFile(File, "int i;\n");
    ClangTU = clang_parseTranslationUnit(Index, File.c_str(), nullptr, 0,
                                         nullptr, 0, TUFlags);
    CXCursor TUCursor = clang_getTranslationUnitCursor(ClangTU);
    Policy = clang_getCursorPrintingPolicy(TUCursor);
  }
  void TearDown() override {
    clang_PrintingPolicy_dispose(Policy);
    LibclangParseTest::TearDown();
  }
};

TEST_F(LibclangPrintingPolicyTest, SetAndGetProperties) {
  for (unsigned Value = 0; Value < 2; ++Value) {
    for (int I = 0; I < CXPrintingPolicy_LastProperty; ++I) {
      auto Property = static_cast<enum CXPrintingPolicyProperty>(I);

      clang_PrintingPolicy_setProperty(Policy, Property, Value);
      EXPECT_EQ(Value, clang_PrintingPolicy_getProperty(Policy, Property));
    }
  }
}

TEST_F(LibclangReparseTest, PreprocessorSkippedRanges) {
  std::string Header = "header.h", Main = "main.cpp";
  WriteFile(Header,
    "#ifdef MANGOS\n"
    "printf(\"mmm\");\n"
    "#endif");
  WriteFile(Main,
    "#include \"header.h\"\n"
    "#ifdef GUAVA\n"
    "#endif\n"
    "#ifdef KIWIS\n"
    "printf(\"mmm!!\");\n"
    "#endif");

  for (int i = 0; i != 3; ++i) {
    unsigned flags = TUFlags | CXTranslationUnit_PrecompiledPreamble;
    if (i == 2)
      flags |= CXTranslationUnit_CreatePreambleOnFirstParse;

    if (i != 0)
       clang_disposeTranslationUnit(ClangTU);  // dispose from previous iter

    // parse once
    ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0,
                                         nullptr, 0, flags);
    if (i != 0) {
      // reparse
      ASSERT_TRUE(ReparseTU(0, nullptr /* No unsaved files. */));
    }

    // Check all ranges are there
    CXSourceRangeList *Ranges = clang_getAllSkippedRanges(ClangTU);
    EXPECT_EQ(3U, Ranges->count);

    CXSourceLocation cxl;
    unsigned line;
    cxl = clang_getRangeStart(Ranges->ranges[0]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(1U, line);
    cxl = clang_getRangeEnd(Ranges->ranges[0]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(3U, line);

    cxl = clang_getRangeStart(Ranges->ranges[1]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(2U, line);
    cxl = clang_getRangeEnd(Ranges->ranges[1]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(3U, line);

    cxl = clang_getRangeStart(Ranges->ranges[2]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(4U, line);
    cxl = clang_getRangeEnd(Ranges->ranges[2]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(6U, line);

    clang_disposeSourceRangeList(Ranges);

    // Check obtaining ranges by each file works
    CXFile cxf = clang_getFile(ClangTU, Header.c_str());
    Ranges = clang_getSkippedRanges(ClangTU, cxf);
    EXPECT_EQ(1U, Ranges->count);
    cxl = clang_getRangeStart(Ranges->ranges[0]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(1U, line);
    clang_disposeSourceRangeList(Ranges);

    cxf = clang_getFile(ClangTU, Main.c_str());
    Ranges = clang_getSkippedRanges(ClangTU, cxf);
    EXPECT_EQ(2U, Ranges->count);
    cxl = clang_getRangeStart(Ranges->ranges[0]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(2U, line);
    cxl = clang_getRangeStart(Ranges->ranges[1]);
    clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
    EXPECT_EQ(4U, line);
    clang_disposeSourceRangeList(Ranges);
  }
}

class LibclangSerializationTest : public LibclangParseTest {
public:
  bool SaveAndLoadTU(const std::string &Filename) {
    unsigned options = clang_defaultSaveOptions(ClangTU);
    if (clang_saveTranslationUnit(ClangTU, Filename.c_str(), options) !=
        CXSaveError_None) {
      LLVM_DEBUG(llvm::dbgs() << "Saving failed\n");
      return false;
    }

    clang_disposeTranslationUnit(ClangTU);

    ClangTU = clang_createTranslationUnit(Index, Filename.c_str());

    if (!ClangTU) {
      LLVM_DEBUG(llvm::dbgs() << "Loading failed\n");
      return false;
    }

    return true;
  }
};

TEST_F(LibclangSerializationTest, TokenKindsAreCorrectAfterLoading) {
  // Ensure that "class" is recognized as a keyword token after serializing
  // and reloading the AST, as it is not a keyword for the default LangOptions.
  std::string HeaderName = "test.h";
  WriteFile(HeaderName, "enum class Something {};");

  const char *Argv[] = {"-xc++-header", "-std=c++11"};

  ClangTU = clang_parseTranslationUnit(Index, HeaderName.c_str(), Argv,
                                       std::size(Argv), nullptr,
                                       0, TUFlags);

  auto CheckTokenKinds = [=]() {
    CXSourceRange Range =
        clang_getCursorExtent(clang_getTranslationUnitCursor(ClangTU));

    CXToken *Tokens;
    unsigned int NumTokens;
    clang_tokenize(ClangTU, Range, &Tokens, &NumTokens);

    ASSERT_EQ(6u, NumTokens);
    EXPECT_EQ(CXToken_Keyword, clang_getTokenKind(Tokens[0]));
    EXPECT_EQ(CXToken_Keyword, clang_getTokenKind(Tokens[1]));
    EXPECT_EQ(CXToken_Identifier, clang_getTokenKind(Tokens[2]));
    EXPECT_EQ(CXToken_Punctuation, clang_getTokenKind(Tokens[3]));
    EXPECT_EQ(CXToken_Punctuation, clang_getTokenKind(Tokens[4]));
    EXPECT_EQ(CXToken_Punctuation, clang_getTokenKind(Tokens[5]));

    clang_disposeTokens(ClangTU, Tokens, NumTokens);
  };

  CheckTokenKinds();

  std::string ASTName = "test.ast";
  WriteFile(ASTName, "");

  ASSERT_TRUE(SaveAndLoadTU(ASTName));

  CheckTokenKinds();
}

TEST_F(LibclangParseTest, clang_getVarDeclInitializer) {
  std::string Main = "main.cpp";
  WriteFile(Main, "int foo() { return 5; }; const int a = foo();");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_VarDecl) {
          const CXCursor Initializer = clang_Cursor_getVarDeclInitializer(cursor);
          EXPECT_FALSE(clang_Cursor_isNull(Initializer));
          CXString Spelling = clang_getCursorSpelling(Initializer);
          const char* const SpellingCSstr = clang_getCString(Spelling);
          EXPECT_TRUE(SpellingCSstr);
          EXPECT_EQ(std::string(SpellingCSstr), std::string("foo"));
          clang_disposeString(Spelling);
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

TEST_F(LibclangParseTest, clang_hasVarDeclGlobalStorageFalse) {
  std::string Main = "main.cpp";
  WriteFile(Main, "void foo() { int a; }");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_VarDecl) {
          EXPECT_FALSE(clang_Cursor_hasVarDeclGlobalStorage(cursor));
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

TEST_F(LibclangParseTest, clang_Cursor_hasVarDeclGlobalStorageTrue) {
  std::string Main = "main.cpp";
  WriteFile(Main, "int a;");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_VarDecl) {
          EXPECT_TRUE(clang_Cursor_hasVarDeclGlobalStorage(cursor));
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

TEST_F(LibclangParseTest, clang_Cursor_hasVarDeclExternalStorageFalse) {
  std::string Main = "main.cpp";
  WriteFile(Main, "int a;");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_VarDecl) {
          EXPECT_FALSE(clang_Cursor_hasVarDeclExternalStorage(cursor));
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

TEST_F(LibclangParseTest, clang_Cursor_hasVarDeclExternalStorageTrue) {
  std::string Main = "main.cpp";
  WriteFile(Main, "extern int a;");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXCursor C = clang_getTranslationUnitCursor(ClangTU);
  clang_visitChildren(
      C,
      [](CXCursor cursor, CXCursor parent,
         CXClientData client_data) -> CXChildVisitResult {
        if (clang_getCursorKind(cursor) == CXCursor_VarDecl) {
          EXPECT_TRUE(clang_Cursor_hasVarDeclExternalStorage(cursor));
          return CXChildVisit_Break;
        }
        return CXChildVisit_Continue;
      },
      nullptr);
}

TEST_F(LibclangParseTest, clang_getUnqualifiedTypeRemovesQualifiers) {
  std::string Header = "header.h";
  WriteFile(Header, "void foo1(const int);\n"
                    "void foo2(volatile int);\n"
                    "void foo3(const volatile int);\n"
                    "void foo4(int* const);\n"
                    "void foo5(int* volatile);\n"
                    "void foo6(int* restrict);\n"
                    "void foo7(int* const volatile);\n"
                    "void foo8(int* volatile restrict);\n"
                    "void foo9(int* const restrict);\n"
                    "void foo10(int* const volatile restrict);\n");

  auto is_qualified = [](CXType type) -> bool {
    return clang_isConstQualifiedType(type) ||
           clang_isVolatileQualifiedType(type) ||
           clang_isRestrictQualifiedType(type);
  };

  ClangTU = clang_parseTranslationUnit(Index, Header.c_str(), nullptr, 0,
                                       nullptr, 0, TUFlags);

  Traverse([&is_qualified](CXCursor cursor, CXCursor) {
    if (clang_getCursorKind(cursor) == CXCursor_FunctionDecl) {
      CXType arg_type = clang_getArgType(clang_getCursorType(cursor), 0);
      EXPECT_TRUE(is_qualified(arg_type))
          << "Input data '" << fromCXString(clang_getCursorSpelling(cursor))
          << "' first argument does not have a qualified type.";

      CXType unqualified_arg_type = clang_getUnqualifiedType(arg_type);
      EXPECT_FALSE(is_qualified(unqualified_arg_type))
          << "The type '" << fromCXString(clang_getTypeSpelling(arg_type))
          << "' was not unqualified after a call to clang_getUnqualifiedType.";
    }

    return CXChildVisit_Continue;
  });
}

TEST_F(LibclangParseTest, clang_getNonReferenceTypeRemovesRefQualifiers) {
  std::string Header = "header.h";
  WriteFile(Header, "void foo1(int&);\n"
                    "void foo2(int&&);\n");

  auto is_ref_qualified = [](CXType type) -> bool {
    return (type.kind == CXType_LValueReference) ||
           (type.kind == CXType_RValueReference);
  };

  const char *Args[] = {"-xc++"};
  ClangTU = clang_parseTranslationUnit(Index, Header.c_str(), Args, 1, nullptr,
                                       0, TUFlags);

  Traverse([&is_ref_qualified](CXCursor cursor, CXCursor) {
    if (clang_getCursorKind(cursor) == CXCursor_FunctionDecl) {
      CXType arg_type = clang_getArgType(clang_getCursorType(cursor), 0);
      EXPECT_TRUE(is_ref_qualified(arg_type))
          << "Input data '" << fromCXString(clang_getCursorSpelling(cursor))
          << "' first argument does not have a ref-qualified type.";

      CXType non_reference_arg_type = clang_getNonReferenceType(arg_type);
      EXPECT_FALSE(is_ref_qualified(non_reference_arg_type))
          << "The type '" << fromCXString(clang_getTypeSpelling(arg_type))
          << "' ref-qualifier was not removed after a call to "
             "clang_getNonReferenceType.";
    }

    return CXChildVisit_Continue;
  });
}

TEST_F(LibclangParseTest, VisitUsingTypeLoc) {
  const char testSource[] = R"cpp(
namespace ns1 {
class Class1
{
    void fun();
};
}

using ns1::Class1;

void Class1::fun() {}
)cpp";
  std::string fileName = "main.cpp";
  WriteFile(fileName, testSource);
  const char *Args[] = {"-xc++"};
  ClangTU = clang_parseTranslationUnit(Index, fileName.c_str(), Args, 1,
                                       nullptr, 0, TUFlags);

  std::optional<CXCursor> typeRefCsr;
  Traverse([&](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_TypeRef) {
      typeRefCsr.emplace(cursor);
    }
    return CXChildVisit_Recurse;
  });
  ASSERT_TRUE(typeRefCsr.has_value());
  EXPECT_EQ(fromCXString(clang_getCursorSpelling(*typeRefCsr)),
            "class ns1::Class1");
}

TEST_F(LibclangParseTest, BinaryOperator) {
  std::string Main = "main.cpp";
  WriteFile(Main, "int foo() { return 5 + 9; }");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  Traverse([](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_BinaryOperator) {
      EXPECT_EQ(clang_getCursorBinaryOperatorKind(cursor),
                CXBinaryOperator_Add);
      return CXChildVisit_Break;
    }

    return CXChildVisit_Recurse;
  });
}

TEST_F(LibclangParseTest, UnaryOperator) {
  std::string Main = "main.cpp";
  WriteFile(Main, "int foo() { int a = 5; return a++; }");
  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  Traverse([](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_UnaryOperator) {
      EXPECT_EQ(clang_getCursorUnaryOperatorKind(cursor),
                CXUnaryOperator_PostInc);
      return CXChildVisit_Break;
    }

    return CXChildVisit_Recurse;
  });
}

TEST_F(LibclangParseTest, VisitStaticAssertDecl_noMessage) {
  const char testSource[] = R"cpp(static_assert(true))cpp";
  std::string fileName = "main.cpp";
  WriteFile(fileName, testSource);
  const char *Args[] = {"-xc++"};
  ClangTU = clang_parseTranslationUnit(Index, fileName.c_str(), Args, 1,
                                       nullptr, 0, TUFlags);

  std::optional<CXCursor> staticAssertCsr;
  Traverse([&](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_StaticAssert) {
      staticAssertCsr.emplace(cursor);
      return CXChildVisit_Break;
    }
    return CXChildVisit_Recurse;
  });
  ASSERT_TRUE(staticAssertCsr.has_value());
  Traverse(*staticAssertCsr, [](CXCursor cursor, CXCursor parent) {
    EXPECT_EQ(cursor.kind, CXCursor_CXXBoolLiteralExpr);
    return CXChildVisit_Break;
  });
  EXPECT_EQ(fromCXString(clang_getCursorSpelling(*staticAssertCsr)), "");
}

TEST_F(LibclangParseTest, VisitStaticAssertDecl_exprMessage) {
  const char testSource[] = R"cpp(
template <unsigned s>
constexpr unsigned size(const char (&)[s])
{
    return s - 1;
}

struct Message {
    static constexpr char message[] = "Hello World!";
    constexpr const char* data() const { return message;}
    constexpr unsigned size() const
    {
        return ::size(message);
    }
};
Message message;
static_assert(true, message);
)cpp";
  std::string fileName = "main.cpp";
  WriteFile(fileName, testSource);
  const char *Args[] = {"-xc++", "-std=c++26"};
  ClangTU = clang_parseTranslationUnit(Index, fileName.c_str(), Args,
                                       std::size(Args), nullptr, 0, TUFlags);
  ASSERT_EQ(clang_getNumDiagnostics(ClangTU), 0u);
  std::optional<CXCursor> staticAssertCsr;
  Traverse([&](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_StaticAssert) {
      staticAssertCsr.emplace(cursor);
    }
    return CXChildVisit_Continue;
  });
  ASSERT_TRUE(staticAssertCsr.has_value());
  int argCnt = 0;
  Traverse(*staticAssertCsr, [&argCnt](CXCursor cursor, CXCursor parent) {
    switch (argCnt) {
    case 0:
      EXPECT_EQ(cursor.kind, CXCursor_CXXBoolLiteralExpr);
      break;
    case 1:
      EXPECT_EQ(cursor.kind, CXCursor_DeclRefExpr);
      break;
    }
    ++argCnt;
    return CXChildVisit_Continue;
  });
  ASSERT_EQ(argCnt, 2);
  EXPECT_EQ(fromCXString(clang_getCursorSpelling(*staticAssertCsr)), "");
}

TEST_F(LibclangParseTest, ExposesAnnotateArgs) {
  const char testSource[] = R"cpp(
[[clang::annotate("category", 42)]]
void func() {}
)cpp";
  std::string fileName = "main.cpp";
  WriteFile(fileName, testSource);

  const char *Args[] = {"-xc++"};
  ClangTU = clang_parseTranslationUnit(Index, fileName.c_str(), Args, 1,
                                       nullptr, 0, TUFlags);

  int attrCount = 0;

  Traverse(
      [&attrCount](CXCursor cursor, CXCursor parent) -> CXChildVisitResult {
        if (cursor.kind == CXCursor_AnnotateAttr) {
          int childCount = 0;
          clang_visitChildren(
              cursor,
              [](CXCursor child, CXCursor,
                 CXClientData data) -> CXChildVisitResult {
                int *pcount = static_cast<int *>(data);

                // we only expect one argument here, so bail otherwise
                EXPECT_EQ(*pcount, 0);

                auto *result = clang_Cursor_Evaluate(child);
                EXPECT_NE(result, nullptr);
                EXPECT_EQ(clang_EvalResult_getAsInt(result), 42);
                clang_EvalResult_dispose(result);

                ++*pcount;

                return CXChildVisit_Recurse;
              },
              &childCount);
          attrCount++;
          return CXChildVisit_Continue;
        }
        return CXChildVisit_Recurse;
      });

  EXPECT_EQ(attrCount, 1);
}

TEST_F(LibclangParseTest, clang_getSpellingLocation) {
  std::string fileName = "main.c";
  WriteFile(fileName, "#define X(value) int x = value;\nX(42)\n");

  ClangTU = clang_parseTranslationUnit(Index, fileName.c_str(), nullptr, 0,
                                       nullptr, 0, TUFlags);

  int declarationCount = 0;
  Traverse([&declarationCount](CXCursor cursor,
                               CXCursor parent) -> CXChildVisitResult {
    if (cursor.kind == CXCursor_VarDecl) {
      declarationCount++;

      CXSourceLocation cxl = clang_getCursorLocation(cursor);
      unsigned line;

      // We expect clang_getFileLocation to return the expansion location,
      // whereas clang_getSpellingLocation should resolve the macro expansion
      // and return the location of the macro definition.
      clang_getFileLocation(cxl, nullptr, &line, nullptr, nullptr);
      EXPECT_EQ(line, 2U);
      clang_getSpellingLocation(cxl, nullptr, &line, nullptr, nullptr);
      EXPECT_EQ(line, 1U);
    }

    return CXChildVisit_Recurse;
  });

  EXPECT_EQ(declarationCount, 1);
}

class LibclangRewriteTest : public LibclangParseTest {
public:
  CXRewriter Rew = nullptr;
  std::string Filename;
  CXFile File = nullptr;

  void SetUp() override {
    LibclangParseTest::SetUp();
    Filename = "file.cpp";
    WriteFile(Filename, "int main() { return 0; }");
    ClangTU = clang_parseTranslationUnit(Index, Filename.c_str(), nullptr, 0,
                                         nullptr, 0, TUFlags);
    Rew = clang_CXRewriter_create(ClangTU);
    File = clang_getFile(ClangTU, Filename.c_str());
  }
  void TearDown() override {
    clang_CXRewriter_dispose(Rew);
    LibclangParseTest::TearDown();
  }
};

static std::string getFileContent(const std::string& Filename) {
  std::ifstream RewrittenFile(Filename);
  std::string RewrittenFileContent;
  std::string Line;
  while (std::getline(RewrittenFile, Line)) {
    if (RewrittenFileContent.empty())
      RewrittenFileContent = Line;
    else {
      RewrittenFileContent += "\n" + Line;
    }
  }
  return RewrittenFileContent;
}

TEST_F(LibclangRewriteTest, RewriteReplace) {
  CXSourceLocation B = clang_getLocation(ClangTU, File, 1, 5);
  CXSourceLocation E = clang_getLocation(ClangTU, File, 1, 9);
  CXSourceRange Rng	= clang_getRange(B, E);

  clang_CXRewriter_replaceText(Rew, Rng, "MAIN");

  ASSERT_EQ(clang_CXRewriter_overwriteChangedFiles(Rew), 0);
  EXPECT_EQ(getFileContent(Filename), "int MAIN() { return 0; }");
}

TEST_F(LibclangRewriteTest, RewriteReplaceShorter) {
  CXSourceLocation B = clang_getLocation(ClangTU, File, 1, 5);
  CXSourceLocation E = clang_getLocation(ClangTU, File, 1, 9);
  CXSourceRange Rng	= clang_getRange(B, E);

  clang_CXRewriter_replaceText(Rew, Rng, "foo");

  ASSERT_EQ(clang_CXRewriter_overwriteChangedFiles(Rew), 0);
  EXPECT_EQ(getFileContent(Filename), "int foo() { return 0; }");
}

TEST_F(LibclangRewriteTest, RewriteReplaceLonger) {
  CXSourceLocation B = clang_getLocation(ClangTU, File, 1, 5);
  CXSourceLocation E = clang_getLocation(ClangTU, File, 1, 9);
  CXSourceRange Rng	= clang_getRange(B, E);

  clang_CXRewriter_replaceText(Rew, Rng, "patatino");

  ASSERT_EQ(clang_CXRewriter_overwriteChangedFiles(Rew), 0);
  EXPECT_EQ(getFileContent(Filename), "int patatino() { return 0; }");
}

TEST_F(LibclangRewriteTest, RewriteInsert) {
  CXSourceLocation Loc = clang_getLocation(ClangTU, File, 1, 5);

  clang_CXRewriter_insertTextBefore(Rew, Loc, "ro");

  ASSERT_EQ(clang_CXRewriter_overwriteChangedFiles(Rew), 0);
  EXPECT_EQ(getFileContent(Filename), "int romain() { return 0; }");
}

TEST_F(LibclangRewriteTest, RewriteRemove) {
  CXSourceLocation B = clang_getLocation(ClangTU, File, 1, 5);
  CXSourceLocation E = clang_getLocation(ClangTU, File, 1, 9);
  CXSourceRange Rng	= clang_getRange(B, E);

  clang_CXRewriter_removeText(Rew, Rng);

  ASSERT_EQ(clang_CXRewriter_overwriteChangedFiles(Rew), 0);
  EXPECT_EQ(getFileContent(Filename), "int () { return 0; }");
}

TEST_F(LibclangParseTest, FileEqual) {
  std::string AInc = "a.inc", BInc = "b.inc", Main = "main.cpp";
  WriteFile(Main, "int a[] = {\n"
                  "    #include \"a.inc\"\n"
                  "};\n"
                  "int b[] = {\n"
                  "    #include \"b.inc\"\n"
                  "};");
  WriteFile(AInc, "1,2,3");
  WriteFile(BInc, "1,2,3");

  ClangTU = clang_parseTranslationUnit(Index, Main.c_str(), nullptr, 0, nullptr,
                                       0, TUFlags);

  CXFile AFile = clang_getFile(ClangTU, AInc.c_str()),
         AFile2 = clang_getFile(ClangTU, AInc.c_str()),
         BFile = clang_getFile(ClangTU, BInc.c_str()),
         MainFile = clang_getFile(ClangTU, Main.c_str());

  ASSERT_FALSE(clang_File_isEqual(MainFile, AFile));
  ASSERT_FALSE(clang_File_isEqual(AFile, BFile));
  ASSERT_TRUE(clang_File_isEqual(AFile, AFile2));
}

TEST_F(LibclangParseTest, FileEqualInMemory) {
  std::string AInc = "a.inc", BInc = "b.inc", Main = "main.cpp";
  MapUnsavedFile(Main, "int a[] = {\n"
                       "    #include \"a.inc\"\n"
                       "};\n"
                       "int b[] = {\n"
                       "    #include \"b.inc\"\n"
                       "};");
  MapUnsavedFile(AInc, "1,2,3");
  MapUnsavedFile(BInc, "1,2,3");

  ClangTU = clang_parseTranslationUnit(Index, UnsavedFiles[0].Filename, nullptr,
                                       0, &UnsavedFiles.front(),
                                       UnsavedFiles.size(), TUFlags);

  CXFile AFile = clang_getFile(ClangTU, UnsavedFiles[1].Filename),
         AFile2 = clang_getFile(ClangTU, UnsavedFiles[1].Filename),
         BFile = clang_getFile(ClangTU, UnsavedFiles[2].Filename),
         MainFile = clang_getFile(ClangTU, UnsavedFiles[0].Filename);

  ASSERT_FALSE(clang_File_isEqual(MainFile, AFile));
  ASSERT_FALSE(clang_File_isEqual(AFile, BFile));
  ASSERT_TRUE(clang_File_isEqual(AFile, AFile2));
}
