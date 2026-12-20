#include "input/windows_ime.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI  // nothing here draws with GDI
#include <windows.h>
#include <imm.h>  // after windows.h, which it builds on

#include <cstddef>
#include <vector>

namespace redgem::windows_ime {
namespace {

// The one window composition is read from, and the window procedure that read it before.
struct State {
  HWND window = nullptr;
  WNDPROC previous = nullptr;
  CompositionTracker tracker;
};
State& state() {
  static State held;
  return held;
}

std::string utf8_of(const wchar_t* wide, int length) {
  if (length <= 0) return {};
  const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide, length, nullptr, 0, nullptr, nullptr);
  if (bytes <= 0) return {};
  std::string text(static_cast<std::size_t>(bytes), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide, length, text.data(), bytes, nullptr, nullptr);
  return text;
}

// One of the composition's strings (GCS_COMPSTR, GCS_RESULTSTR), as wide characters.
std::vector<wchar_t> composition_letters(HIMC context, DWORD which) {
  const LONG bytes = ImmGetCompositionStringW(context, which, nullptr, 0);
  if (bytes <= 0) return {};
  std::vector<wchar_t> wide(static_cast<std::size_t>(bytes) / sizeof(wchar_t));
  ImmGetCompositionStringW(context, which, wide.data(), static_cast<DWORD>(bytes));
  return wide;
}

std::string composition_string(HIMC context, DWORD which) {
  const std::vector<wchar_t> wide = composition_letters(context, which);
  return utf8_of(wide.data(), static_cast<int>(wide.size()));
}

// The pre-edit text's cursor as a byte offset in its UTF-8: the system counts wide characters.
std::size_t cursor_bytes(HIMC context) {
  const LONG cursor = ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0);
  if (cursor <= 0) return 0;
  const std::vector<wchar_t> wide = composition_letters(context, GCS_COMPSTR);
  const int before = cursor < static_cast<LONG>(wide.size()) ? static_cast<int>(cursor) : static_cast<int>(wide.size());
  return utf8_of(wide.data(), before).size();
}

void read_composition(HWND window, LPARAM changes) {
  const HIMC context = ImmGetContext(window);
  if (context == nullptr) return;
  if ((changes & GCS_RESULTSTR) != 0) state().tracker.commit(composition_string(context, GCS_RESULTSTR));
  if ((changes & GCS_COMPSTR) != 0) {
    const std::string preedit = composition_string(context, GCS_COMPSTR);
    state().tracker.update(preedit, cursor_bytes(context));
  }
  ImmReleaseContext(window, context);
}

LRESULT pass_on(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  const WNDPROC previous = state().previous;
  if (previous == nullptr) return DefWindowProcW(window, message, wparam, lparam);
  return CallWindowProcW(previous, window, message, wparam, lparam);
}

LRESULT CALLBACK ime_wnd_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
  switch (message) {
    case WM_IME_SETCONTEXT:  // the field draws the pre-edit text, not the system's window
      return pass_on(window, message, wparam, lparam & ~ISC_SHOWUICOMPOSITIONWINDOW);
    case WM_IME_STARTCOMPOSITION:
      return 0;
    case WM_IME_COMPOSITION:
      read_composition(window, lparam);
      return 0;
    case WM_IME_ENDCOMPOSITION:
      state().tracker.end();
      return pass_on(window, message, wparam, lparam);
    default:
      return pass_on(window, message, wparam, lparam);
  }
}

bool reading_from(HWND window) {
  return state().window == window && reinterpret_cast<WNDPROC>(GetWindowLongPtrW(window, GWLP_WNDPROC)) == ime_wnd_proc;
}

void stop_reading() {
  State& held = state();
  if (held.window != nullptr && IsWindow(held.window) && reading_from(held.window))
    SetWindowLongPtrW(held.window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(held.previous));
  held.window = nullptr;
  held.previous = nullptr;
  held.tracker.end();
  held.tracker.take_committed();
}

void start_reading(HWND window) {
  if (reading_from(window)) return;
  stop_reading();
  State& held = state();
  held.previous = reinterpret_cast<WNDPROC>(
      SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(reinterpret_cast<void*>(&ime_wnd_proc))));
  held.window = window;
}

// The candidate window (and the composition's own, were it shown) by the field's caret.
void place_candidate_window(HWND window, int caret_x, int caret_y) {
  const HIMC context = ImmGetContext(window);
  if (context == nullptr) return;
  COMPOSITIONFORM composition{};
  composition.dwStyle = CFS_POINT;
  composition.ptCurrentPos = {caret_x, caret_y};
  ImmSetCompositionWindow(context, &composition);
  CANDIDATEFORM candidate{};
  candidate.dwStyle = CFS_CANDIDATEPOS;
  candidate.ptCurrentPos = {caret_x, caret_y};
  ImmSetCandidateWindow(context, &candidate);
  ImmReleaseContext(window, context);
}

}  // namespace

void field_shown(bool shown, bool has_caret, int caret_x, int caret_y, void* window) {
  const HWND handle = static_cast<HWND>(window);
  if (!shown || handle == nullptr) {
    stop_reading();
    return;
  }
  start_reading(handle);
  if (has_caret) place_candidate_window(handle, caret_x, caret_y);
}

TextComposition composition() { return state().tracker.current(); }

std::string take_committed() { return state().tracker.take_committed(); }

}  // namespace redgem::windows_ime

#else

namespace redgem::windows_ime {

void field_shown(bool, bool, int, int, void*) {}
TextComposition composition() { return {}; }
std::string take_committed() { return {}; }

}  // namespace redgem::windows_ime

#endif
