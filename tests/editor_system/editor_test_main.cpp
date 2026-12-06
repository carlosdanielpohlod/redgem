// The editor's system test, with the texts of the editor, the project hub and the games they play
// (in English, whatever the machine's language: the test reads them), and a user folder of its own
// (the editor's preferences start as a new user's, and nothing the test does reaches the real one).
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "app/game_texts.hpp"
#include "core/platform.hpp"
#include "editor/editor_texts.hpp"
#include "project/project_texts.hpp"
#include "temp_dirs.hpp"

int main(int argc, char** argv) {
  redgem::add_game_texts();
  redgem::add_editor_texts();
  redgem::add_project_texts();
  redgem::platform::set_user_data_dir(redgem::test::temp_root() / "redgem_editor_user_data");
  return doctest::Context(argc, argv).run();
}
