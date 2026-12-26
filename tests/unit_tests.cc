// SPDX-License-Identifier: AGPL-3.0-or-later
// Unit tests of every module of src_ClangdReady.
#include <chrono>
#include <filesystem>
#include <fstream>

#include "check.hh"
#include "clangd_ready/clangd.hh"
#include "clangd_ready/cmake.hh"
#include "clangd_ready/coverage.hh"
#include "clangd_ready/discovery.hh"
#include "clangd_ready/json.hh"
#include "clangd_ready/merge.hh"
#include "clangd_ready/state.hh"
#include "clangd_ready/util.hh"

namespace fs = std::filesystem;
using namespace cr;

namespace {
std::string scratch(const std::string& name) {
  std::string dir = std::string(CR_TEST_TMP) + "/unit_" + name;
  fs::remove_all(dir);
  fs::create_directories(dir);
  return util::resolve(dir);
}
void write(const std::string& path, const std::string& text) {
  fs::create_directories(fs::path(path).parent_path());
  std::ofstream(path) << text;
}
double seconds_since(std::chrono::steady_clock::time_point t) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
}
}  // namespace

// ---------------------------------------------------------------- json
CR_TEST(json_parse_and_types) {
  auto v = json::parse(R"({"a":1,"b":[true,null,"x"],"c":2.5,"d":{"e":"é😀"}})");
  CHECK(v && v->is_object());
  CHECK_EQ(v->find("a")->as_int(), 1);
  CHECK(v->find("a")->is_int());
  CHECK(v->find("c")->is_double());
  CHECK_EQ(v->find("b")->as_array().size(), 3u);
  CHECK(v->find("b")->as_array()[0].as_bool());
  CHECK(v->find("b")->as_array()[1].is_null());
  CHECK_EQ(v->find("d")->find("e")->as_string(), std::string("\xc3\xa9\xf0\x9f\x98\x80"));
  CHECK(v->find("missing") == nullptr);
}
CR_TEST(json_rejects_invalid) {
  for (const char* bad : {"", "{", "[1,]", "{\"a\":}", "nul", "[1] x", "\"abc", "{'a':1}"}) CHECK(!json::parse(bad));
}
CR_TEST(json_dump_matches_python_layout) {
  json::Object o{{"b", 1}, {"a", json::Array{1, 2.0, "é\n\"\\", nullptr, true}}};
  json::DumpOptions sorted;
  sorted.sort_keys = true;
  CHECK_EQ(json::dump(o, sorted), std::string("{\"a\":[1,2.0,\"\xc3\xa9\\n\\\"\\\\\",null,true],\"b\":1}"));
  CHECK_EQ(json::dump(o), std::string("{\"b\":1,\"a\":[1,2.0,\"\xc3\xa9\\n\\\"\\\\\",null,true]}"));
  json::DumpOptions indent;
  indent.indent = 2;
  CHECK_EQ(json::dump(json::Object{{"k", json::Array{1, 2}}, {"e", json::Array{}}, {"o", json::Object{}}}, indent),
           std::string("{\n  \"k\": [\n    1,\n    2\n  ],\n  \"e\": [],\n  \"o\": {}\n}"));
}
CR_TEST(json_float_repr_is_python_repr) {
  CHECK_EQ(json::python_float_repr(1.0), std::string("1.0"));
  CHECK_EQ(json::python_float_repr(0.1), std::string("0.1"));
  CHECK_EQ(json::python_float_repr(1e-05), std::string("1e-05"));
  CHECK_EQ(json::python_float_repr(1e16), std::string("1e+16"));
  CHECK_EQ(json::python_float_repr(1234567.891), std::string("1234567.891"));
  CHECK_EQ(json::python_float_repr(1766123456.123456), std::string("1766123456.123456"));
}
CR_TEST(json_roundtrip_preserves_order_and_set_replaces_in_place) {
  auto v = json::parse(R"({"z":1,"a":2})");
  v->set("z", 5);
  CHECK_EQ(json::dump(*v), std::string("{\"z\":5,\"a\":2}"));
  CHECK(v->truthy());
  CHECK(!json::Value(json::Array{}).truthy());
  CHECK(!json::Value("").truthy());
}

// ---------------------------------------------------------------- util
CR_TEST(util_shlex_split) {
  auto v = util::shlex_split("cc -DX='a b' \"c d\" e\\ f -o out.o");
  CHECK_EQ(v.size(), 6u);
  CHECK_EQ(v[1], std::string("-DX=a b"));
  CHECK_EQ(v[2], std::string("c d"));
  CHECK_EQ(v[3], std::string("e f"));
  CHECK_EQ(util::shlex_quote("a b"), std::string("'a b'"));
  CHECK_EQ(util::shlex_quote("plain-1/x"), std::string("plain-1/x"));
}
CR_TEST(util_paths) {
  CHECK_EQ(util::relpath("/a/b/c", "/a"), std::string("b/c"));
  CHECK_EQ(util::relpath("/a/x", "/a/b/c"), std::string("../../x"));
  CHECK_EQ(util::relpath("/a", "/a"), std::string("."));
  CHECK_EQ(util::parent("/a/b"), std::string("/a"));
  CHECK_EQ(util::name("/a/b.cc"), std::string("b.cc"));
  CHECK_EQ(util::suffix("/a/b.tar.gz"), std::string(".gz"));
  CHECK_EQ(util::suffix("/a/.bashrc"), std::string(""));
  CHECK(util::is_within("/a/b/c", "/a/b"));
  CHECK(!util::is_within("/a/bc", "/a/b"));
  CHECK_EQ(util::resolve("/nonexistent-cr/x/../y"), std::string("/nonexistent-cr/y"));
  auto p = util::parts("/a/b");
  CHECK_EQ(p.size(), 2u);  // the root is not a part (ancestor_depth adds 1 for it)
}
CR_TEST(util_slugify_and_hash) {
  CHECK_EQ(util::slugify("src/My Lib!"), std::string("src-My-Lib"));
  CHECK_EQ(util::slugify("!!!").size(), 12u);  // empty slug falls back to a sha1 prefix
  CHECK_EQ(util::sha256_hex("abc"), std::string("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
  CHECK_EQ(util::sha256_hex(""), std::string("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));
}
CR_TEST(util_run_captures_output_and_timeout) {
  auto r = util::run({"sh", "-c", "echo out; echo err >&2; exit 3"});
  CHECK_EQ(r.returncode, 3);
  CHECK_EQ(r.out, std::string("out\n"));
  CHECK_EQ(r.err, std::string("err\n"));
  auto t = util::run({"sh", "-c", "sleep 5"}, "", false, false, 0.2);
  CHECK(!t.ok());
  auto m = util::run({"definitely-not-a-program-cr"});
  CHECK_EQ(m.returncode, 127);
}
CR_TEST(util_atomic_write_and_walk_prunes) {
  std::string d = scratch("walk");
  write(d + "/a/x.cc", "1");
  write(d + "/skip/y.cc", "1");
  CHECK(util::atomic_write_text(d + "/out/f.txt", "hello"));
  CHECK_EQ(*util::read_file(d + "/out/f.txt"), std::string("hello"));
  std::vector<std::string> seen;
  util::walk(d, [&](const std::string& dir, std::vector<std::string>& dirs, std::vector<std::string>& files) {
    dirs.erase(std::remove(dirs.begin(), dirs.end(), "skip"), dirs.end());
    for (auto& f : files) seen.push_back(dir + "/" + f);
  });
  CHECK(std::find(seen.begin(), seen.end(), d + "/a/x.cc") != seen.end());
  CHECK(std::find(seen.begin(), seen.end(), d + "/skip/y.cc") == seen.end());
}

// ---------------------------------------------------------------- discovery
CR_TEST(discovery_classification) {
  CHECK_EQ(classify_relative("src_A"), std::string(kTopLevel));
  CHECK_EQ(classify_relative("src_A/libs/firstparty/B"), std::string(kFirstParty));
  CHECK_EQ(classify_relative("src_A/framework/B"), std::string(kFirstParty));
  CHECK_EQ(classify_relative("src_A/third_party/C"), std::string(kThirdParty));
  CHECK_EQ(classify_relative("src_A/libs/thirdparty/C"), std::string(kThirdParty));
  CHECK_EQ(classify_relative("test/x"), std::string(kTestDuplicate));
  CHECK_EQ(classify_relative("src_A/misc"), std::string(kOther));
  CHECK(is_build_name("build"));
  CHECK(is_build_name("cmake-build-debug"));
  CHECK(is_build_name("out-x"));
  CHECK(!is_build_name("src"));
  CHECK(is_prune_name(".git"));
}
CR_TEST(discovery_finds_projects_and_nested_first_party) {
  std::string ws = scratch("disc");
  write(ws + "/src_A/CMakeLists.txt", "project(a)\n");
  write(ws + "/src_A/.git/HEAD", "x");
  write(ws + "/src_A/libs/firstparty/B/CMakeLists.txt", "project(b)\n");
  write(ws + "/src_A/libs/firstparty/B/.git/HEAD", "x");
  write(ws + "/src_A/third_party/C/CMakeLists.txt", "project(c)\n");
  write(ws + "/src_A/third_party/C/.git/HEAD", "x");
  write(ws + "/src_A/android/CMakeLists.txt", "project(d)\n");
  write(ws + "/plain/CMakeLists.txt", "project(p)\n");  // no .git: not a project
  Discovery d = discover(ws);
  CHECK_EQ(d.projects.size(), 2u);
  CHECK_EQ(d.projects[0].name(), std::string("src_A"));
  CHECK_EQ(d.projects[1].name(), std::string("B"));
  CHECK_EQ(d.projects[1].kind, std::string(kFirstParty));
  CHECK_EQ(d.android.size(), 1u);
  Discovery d2 = discover(ws, true);
  CHECK_EQ(d2.projects.size(), 3u);
}

// ---------------------------------------------------------------- coverage
CR_TEST(coverage_nearest_project_is_correct_and_fast) {
  // Equivalent of the Python regression test nearest_project.py: it never touches the disk.
  const std::string base = "/nonexistent-cr-nearest";
  std::vector<Project> projects;
  for (int i = 0; i < 120; ++i) {
    Project p;
    p.root = base + "/ws" + std::to_string(i);
    p.kind = kTopLevel;
    p.cmake_root = p.root;
    projects.push_back(p);
  }
  Project nested;
  nested.root = base + "/ws7/sub";
  nested.kind = kFirstParty;
  nested.cmake_root = nested.root;
  projects.push_back(nested);
  coverage::ProjectIndex index(projects);
  auto start = std::chrono::steady_clock::now();
  for (int round = 0; round < 3; ++round)
    for (int i = 0; i < 120; ++i)
      for (int j = 0; j < 60; ++j) {
        const Project* p = index.nearest(base + "/ws" + std::to_string(i) + "/dir/f" + std::to_string(j) + ".cc");
        CHECK(p && p->name() == "ws" + std::to_string(i));
      }
  CHECK_EQ(index.nearest(base + "/ws7/sub/x.cc")->name(), std::string("sub"));
  CHECK(index.nearest(base + "/elsewhere/x.cc") == nullptr);
  CHECK(seconds_since(start) < 20.0);
}
CR_TEST(coverage_source_scan) {
  std::string ws = scratch("scan");
  for (const char* f : {"p/a.cc", "p/b.C", "p/c.h", "p/d.cu", "p/build/e.cc", "p/.git/f.cc", "p/CMakeFiles/g.cc",
                        "test/h.cc", "p/third/i.mm"})
    write(ws + "/" + f, "x");
  CHECK(coverage::is_source("a.CC"));
  CHECK(!coverage::is_source("a.hh"));
  auto files = coverage::iter_source_files(ws);
  std::sort(files.begin(), files.end());
  std::vector<std::string> expected{ws + "/p/a.cc", ws + "/p/b.C", ws + "/p/d.cu", ws + "/p/third/i.mm"};
  CHECK(files == expected);
}

// ---------------------------------------------------------------- merge
CR_TEST(merge_entries) {
  auto v = json::parse(R"({"directory":"/","file":"a.cc","command":"/usr/bin/c++ -O2 -c a.cc -o a.o"})");
  auto argv = merge::entry_argv(*v);
  CHECK_EQ(argv.size(), 6u);
  CHECK(merge::compiler_ok(argv));
  CHECK(!merge::compiler_ok({"/no/such/compiler-cr", "-c"}));
  CHECK(!merge::compiler_ok({}));
  CHECK(merge::compiler_ok({"ccache", "/usr/bin/c++"}));  // wrappers are skipped
  merge::Entry e{"/", "/a.cc", {"c++", "-g"}};
  CHECK_EQ(merge::config_rank(e), 2);
  e.arguments = {"c++", "-O2"};
  CHECK_EQ(merge::config_rank(e), 0);
  e.arguments = {"c++"};
  CHECK_EQ(merge::config_rank(e), 1);
  CHECK(merge::is_android_path("/x/android/y.cc"));
  CHECK(!merge::is_android_path("/x/androidx/y.cc"));
}
CR_TEST(merge_clone_entry_rewrites_file_and_drops_outputs) {
  merge::Entry donor{"/d", "/d/a.cc", {"c++", "-MD", "-MF", "a.d", "-c", "/d/a.cc", "-o", "a.o"}};
  merge::Entry c = merge::clone_entry(donor, "/d/b.cc");
  CHECK_EQ(c.file, std::string("/d/b.cc"));
  std::vector<std::string> expected{"c++", "-c", "/d/b.cc"};
  CHECK(c.arguments == expected);
}
CR_TEST(merge_donor_index_is_correct_and_fast) {
  // Equivalent of the Python regression test donor_index.py.
  const std::string base = "/nonexistent-cr-donor";
  std::vector<Project> projects;
  for (int i = 0; i < 80; ++i) {
    Project p;
    p.root = base + "/p" + std::to_string(i);
    p.kind = kTopLevel;
    p.cmake_root = p.root;
    projects.push_back(p);
  }
  coverage::ProjectIndex index(projects);
  merge::DonorIndex idx(index);
  DbSource src;
  src.method = "s";
  for (int i = 0; i < 80; ++i) {
    std::string pr = base + "/p" + std::to_string(i);
    for (int j = 0; j < 150; ++j)
      idx.add(merge::Entry{pr, pr + "/core/a" + std::to_string(j) + ".cc", {"c++", "id" + std::to_string(i)}}, src);
    idx.add(merge::Entry{pr, pr + "/gui/view.hh", {"c++", "id" + std::to_string(i) + "-hh"}}, src);
  }
  auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 80; ++i) {
    std::string pr = base + "/p" + std::to_string(i);
    for (int j = 0; j < 100; ++j) {
      auto got = idx.find(pr + "/core/new" + std::to_string(j) + ".cc");
      CHECK(got && got->first.arguments[1] == "id" + std::to_string(i));  // same project
    }
    auto hh = idx.find(pr + "/gui/other.hh");
    CHECK(hh && hh->first.arguments[1] == "id" + std::to_string(i) + "-hh");  // same suffix, closest directory
  }
  CHECK(idx.find(base + "/nowhere/x.cc").has_value());  // no project: any donor of the same kind
  CHECK(seconds_since(start) < 20.0);
}

// ---------------------------------------------------------------- cmake helpers
CR_TEST(cmake_filter_compdb) {
  std::string d = scratch("compdb");
  write(d + "/b.cc", "x");
  write(d + "/a.cc", "x");
  std::string text = "[{\"directory\":\"" + d + "\",\"file\":\"" + d + "/b.cc\",\"command\":\"c++ b.cc\",\"output\":\"b.o\"},"
                     "{\"directory\":\"" + d + "\",\"file\":\"" + d + "/a.cc\",\"arguments\":[\"c++\",\"a.cc\"]},"
                     "{\"directory\":\"" + d + "\",\"file\":\"" + d + "/a.cc\",\"arguments\":[\"c++\",\"a.cc\"]},"
                     "{\"directory\":\"" + d + "\",\"file\":\"" + d + "/gone.cc\",\"command\":\"c++\"},"
                     "{\"directory\":\"" + d + "\",\"file\":\".\",\"command\":\"c++\"},"
                     "{\"directory\":\"" + d + "\",\"file\":\"" + d + "/a.cc\"}, 5]";
  auto entries = cmake::filter_compdb(text);
  CHECK_EQ(entries.size(), 2u);
  CHECK_EQ(entries[0].find("file")->as_string(), d + "/a.cc");
  CHECK(cmake::filter_compdb("not json").empty());
  CHECK_EQ(cmake::verify_db(d + "/missing.json"), 0);
}

// ---------------------------------------------------------------- state
CR_TEST(state_manifest_and_freshness) {
  std::string ws = scratch("state");
  std::string cache = ws + "/.cache/bdc";
  CHECK(!state::is_current(std::nullopt, ws, cache).first);
  write(cache + "/merged/compile_commands.json", "[]\n");
  write(ws + "/.clangd", std::string(clangd::kMarker) + "\n");
  write(ws + "/in.txt", "1");
  json::Value manifest = json::Object{{"tool_version", "1.0.0"},
                                      {"workspace", ws},
                                      {"complete", true},
                                      {"database_sha256", util::sha256_file(cache + "/merged/compile_commands.json")},
                                      {"inputs", json::Array{json::Array{ws + "/in.txt", util::mtime_of(ws + "/in.txt"),
                                                                         util::size_of(ws + "/in.txt")}}}};
  state::write_manifest(cache, manifest);
  auto back = state::read_manifest(cache);
  CHECK(back.has_value());
  auto [ok, why] = state::is_current(back, ws, cache);
  CHECK(ok);
  CHECK_EQ(why, std::string("up to date"));
  write(ws + "/in.txt", "12");
  CHECK_EQ(state::is_current(back, ws, cache).second, "input changed: " + ws + "/in.txt");
  write(ws + "/in.txt", "1");
  write(cache + "/merged/compile_commands.json", "[ ]\n");
  CHECK_EQ(state::is_current(back, ws, cache).second, std::string("merged database changed on disk"));
  back->set("complete", false);
  CHECK_EQ(state::is_current(back, ws, cache).second, std::string("last run had failed projects"));
}
CR_TEST(state_lock_is_exclusive) {
  std::string d = scratch("lock");
  state::Lock first(d + "/.lock", 1.0);
  CHECK(first.ok());
  state::Lock second(d + "/.lock", 0.2);
  CHECK(!second.ok());
}

// ---------------------------------------------------------------- clangd files
CR_TEST(clangd_config_never_overwrites_foreign_file) {
  std::string ws = scratch("clangd");
  CHECK(clangd::write_clangd(ws, ws + "/.cache/bdc/merged", false, false));
  std::string text = *util::read_file(ws + "/.clangd");
  CHECK(text.find("CompilationDatabase: .cache/bdc/merged") != std::string::npos);
  CHECK(clangd::is_ours(text));
  write(ws + "/.clangd", "CompileFlags:\n  Add: [-Wall]\n");
  CHECK(!clangd::write_clangd(ws, ws + "/.cache/bdc/merged", false, false));
  CHECK_EQ(*util::read_file(ws + "/.clangd"), std::string("CompileFlags:\n  Add: [-Wall]\n"));
  CHECK(clangd::write_clangd(ws, ws + "/.cache/bdc/merged", true, false));  // --force keeps a backup
  CHECK(clangd::is_ours(*util::read_file(ws + "/.clangd")));
  int backups = 0;
  for (auto& e : fs::directory_iterator(ws))
    if (e.path().filename().string().find(".clangd.bak.") == 0) ++backups;
  CHECK_EQ(backups, 1);
  CHECK(clangd::write_clangd(ws, ws + "/x", false, true));  // dry run writes nothing new
}
CR_TEST(clangd_root_link_and_local_link) {
  std::string ws = scratch("links");
  write(ws + "/db/merged/compile_commands.json", "[]\n");
  CHECK_EQ(clangd::write_root_link(ws, ws + "/db/merged/compile_commands.json", false, false), std::string("linked"));
  CHECK(util::is_symlink(ws + "/compile_commands.json"));
  CHECK_EQ(util::resolve(ws + "/compile_commands.json"), util::resolve(ws + "/db/merged/compile_commands.json"));
  CHECK_EQ(clangd::write_root_link(ws, ws + "/db/merged/compile_commands.json", false, false), std::string("linked"));
  write(ws + "/p/compile_commands.json", "[1]");  // a regular file is never replaced without --force
  auto r = clangd::write_local_link(ws + "/p", ws + "/db/merged/compile_commands.json", false, false);
  CHECK_EQ(r.first, std::string("exists"));
  CHECK_EQ(r.second, std::string("regular file"));
}

int main(int argc, char** argv) { return crt::run_all(argc, argv); }
