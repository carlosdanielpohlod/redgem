#include "allocation_failure.hpp"

#include <cstddef>
#include <cstdlib>

namespace {
thread_local bool allocation_fails = false;
}  // namespace

// The allocator mruby 4.1 asks the program for: every allocation it makes goes through here, and
// defining it in this test program replaces libmruby's own (which does the same realloc/free).
extern "C" void* mrb_basic_alloc_func(void* block, std::size_t size) {
  if (size == 0) {
    std::free(block);
    return nullptr;
  }
  if (allocation_fails) return nullptr;
  return std::realloc(block, size);
}

namespace redgem::test {

AllocationFailure::AllocationFailure() : previous_(allocation_fails) { allocation_fails = true; }
AllocationFailure::~AllocationFailure() { allocation_fails = previous_; }

}  // namespace redgem::test
