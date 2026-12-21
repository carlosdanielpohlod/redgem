// The editor's system test, with the texts of the editor, the project hub and the games they play
// (in English, whatever the machine's language: the test reads them), and a user folder of its own
// (the editor's preferences start as a new user's, and nothing the test does reaches the real one).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <iostream>

#include "app/game_texts.hpp"
#include "core/platform.hpp"
#include "editor/editor_texts.hpp"
#include "project/project_texts.hpp"
#include "temp_dirs.hpp"

namespace {

// Names each test case as it starts, on the error stream at once: a test that hangs on a machine
// (a slow software renderer) is then the last one named in the log, not a silent wait.
struct StartedTests : doctest::IReporter {
  explicit StartedTests(const doctest::ContextOptions& /*options*/) {}
  void test_case_start(const doctest::TestCaseData& test) override {
    std::cerr << "[test] " << test.m_name << std::endl;  // (flushed: the log must have it before a hang)
  }
  void report_query(const doctest::QueryData& /*data*/) override {}
  void test_run_start() override {}
  void test_run_end(const doctest::TestRunStats& /*stats*/) override {}
  void test_case_reenter(const doctest::TestCaseData& /*test*/) override {}
  void test_case_end(const doctest::CurrentTestCaseStats& /*stats*/) override {}
  void test_case_exception(const doctest::TestCaseException& /*exception*/) override {}
  void subcase_start(const doctest::SubcaseSignature& /*signature*/) override {}
  void subcase_end() override {}
  void log_assert(const doctest::AssertData& /*data*/) override {}
  void log_message(const doctest::MessageData& /*data*/) override {}
  void test_case_skipped(const doctest::TestCaseData& /*test*/) override {}
};

}  // namespace

DOCTEST_REGISTER_LISTENER("started_tests", 1, StartedTests);

int main(int argc, char** argv) {
  redgem::add_game_texts();
  redgem::add_editor_texts();
  redgem::add_project_texts();
  redgem::platform::set_user_data_dir(redgem::test::temp_root() / "redgem_editor_user_data");
  return doctest::Context(argc, argv).run();
}
