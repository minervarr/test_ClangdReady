// SPDX-License-Identifier: AGPL-3.0-or-later
// Command line tests: smoke, behavior on a tiny project, end-to-end conformance on the fixture
// workspace (the expected numbers were taken from the original Python implementation, which was
// verified byte for byte against this port before it was retired).
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "check.hh"
#include "clangd_ready/json.hh"
#include "clangd_ready/util.hh"

namespace fs = std::filesystem;
using namespace cr;

namespace {
const std::string kExe = CR_EXE;
const std::string kFixtures = CR_FIXTURES;
const std::string kTmp = CR_TEST_TMP;

util::CommandResult exe(const std::vector<std::string>& args) {
  std::vector<std::string> cmd{kExe};
  cmd.insert(cmd.end(), args.begin(), args.end());
  return util::run(cmd, "", false, false, 300);
}
std::string fresh(const std::string& name) {
  std::string d = kTmp + "/cli_" + name;
  fs::remove_all(d);
  fs::create_directories(d);
  return util::resolve(d);
}
void write(const std::string& path, const std::string& text) {
  fs::create_directories(fs::path(path).parent_path());
  std::ofstream(path) << text;
}
bool has(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }

// Copies the fixture workspace and creates the (empty) .git folders discovery needs.
std::string fixture_workspace(const std::string& name) {
  std::string ws = fresh(name);
  fs::copy(kFixtures + "/workspace", ws, fs::copy_options::recursive);
  for (const char* g : {"src_Alpha", "test_Alpha", "src_Beta", "src_Beta/libs/firstparty/Delta"})
    fs::create_directories(ws + "/" + g + "/.git");
  return ws;
}
std::string replace_all(std::string s, const std::string& from, const std::string& to) {
  for (std::size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
  return s;
}
}  // namespace

CR_TEST(cli_smoke_help_version_empty_workspace) {
  auto r = exe({"--help"});
  CHECK(r.ok() && has(r.out, "usage: clangd-ready"));
  r = exe({"--version"});
  CHECK(r.ok() && r.out.rfind("clangd-ready ", 0) == 0);
  r = exe({"--bogus"});
  CHECK_EQ(r.returncode, 2);
  r = exe({"nonsense"});
  CHECK_EQ(r.returncode, 2);
  std::string ws = fresh("empty");
  r = exe({"-w", ws, "--dry-run", "up"});
  CHECK_EQ(r.returncode, 1);
  CHECK(has(r.out + r.err, "no CMake projects found"));
  CHECK(!fs::exists(ws + "/.clangd") && !fs::exists(ws + "/compile_commands.json"));
  r = exe({"-w", ws, "check"});
  CHECK_EQ(r.returncode, 1);
  CHECK(has(r.out + r.err, "no manifest"));
  r = exe({"-w", ws, "diagnose"});
  CHECK_EQ(r.returncode, 2);
}

CR_TEST(cli_behavior_up_check_status_on_a_tiny_project) {
  std::string ws = fresh("behavior");
  fs::create_directories(ws + "/proj/.git");
  write(ws + "/proj/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(p CXX)\nadd_executable(a a.cc)\n");
  write(ws + "/proj/a.cc", "int main() { return 0; }\n");
  auto r = exe({"-w", ws, "up", "-j2", "--no-android"});
  CHECK_EQ(r.returncode, 0);
  std::string db = ws + "/.cache/bdc/merged/compile_commands.json";
  CHECK(fs::exists(db));
  auto parsed = json::parse(util::read_file(db).value_or(""));
  CHECK(parsed && parsed->is_array() && parsed->as_array().size() == 1);
  CHECK(has(parsed->as_array()[0].find("file")->as_string(), "a.cc"));
  CHECK(fs::exists(ws + "/.clangd"));
  CHECK(fs::is_symlink(ws + "/compile_commands.json"));
  r = exe({"-w", ws, "check"});
  CHECK_EQ(r.returncode, 0);
  CHECK(has(r.out, "coverage: 1/1 covered"));
  r = exe({"-w", ws, "--json", "status"});
  auto st = json::parse(r.out);
  CHECK(st && st->find("current")->as_bool() && st->find("entries")->as_int() == 1);
  r = exe({"-w", ws, "ensure"});
  CHECK_EQ(r.returncode, 0);
  CHECK(has(r.err, "up to date"));
  // A change of an input makes ensure regenerate.
  write(ws + "/proj/CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(p CXX)\nadd_executable(a a.cc)\n# x\n");
  r = exe({"-w", ws, "-v", "ensure"});
  CHECK(has(r.err, "regenerating: input changed"));
  // A broken link makes check fail.
  fs::remove(ws + "/compile_commands.json");
  CHECK_EQ(exe({"-w", ws, "check"}).returncode, 1);
}

CR_TEST(cli_conformance_on_fixture_workspace) {
  // Numbers produced by the Python oracle on the same fixture.
  std::string ws = fixture_workspace("conf");
  auto r = exe({"-w", ws, "up", "-j4", "--no-android"});
  CHECK_EQ(r.returncode, 0);
  CHECK(has(r.out, "(9 entries, 44.4% covered, 5 synthesized, 0 uncovered)"));
  r = exe({"-w", ws, "check", "--strict"});
  CHECK_EQ(r.returncode, 0);
  CHECK(has(r.out, "coverage: 4/9 covered, 5 synthesized, 0 uncovered"));
  CHECK(has(*util::read_file(ws + "/.clangd"), "CompilationDatabase: .cache/bdc/merged"));
  auto st = json::parse(exe({"-w", ws, "--json", "status"}).out);
  CHECK(st && st->find("projects")->as_array().size() == 4);
  // Dry run writes nothing.
  std::string ws2 = fixture_workspace("conf_dry");
  CHECK_EQ(exe({"-w", ws2, "--dry-run", "up", "--no-android"}).returncode, 0);
  CHECK(!fs::exists(ws2 + "/.clangd") && !fs::exists(ws2 + "/.cache/bdc/merged"));
  // A foreign .clangd is never overwritten without --force.
  std::string ws3 = fixture_workspace("conf_foreign");
  write(ws3 + "/.clangd", "CompileFlags:\n  Add: [-Wall]\n");
  CHECK_EQ(exe({"-w", ws3, "up", "--no-android"}).returncode, 0);
  CHECK_EQ(*util::read_file(ws3 + "/.clangd"), std::string("CompileFlags:\n  Add: [-Wall]\n"));
  CHECK_EQ(exe({"-w", ws3, "check"}).returncode, 1);
}

int main(int argc, char** argv) { return crt::run_all(argc, argv); }
