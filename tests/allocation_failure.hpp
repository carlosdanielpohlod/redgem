#pragma once

namespace redgem::test {

// While one of these lives, mruby's allocator has nothing left to give on this thread (it still
// takes back what it is handed). Since mruby 4.1 the allocator is the one mrb_basic_alloc_func()
// for the whole program rather than a function each state carries, so the refusal is scoped to
// the thread instead of to a state: see allocation_failure.cpp.
class AllocationFailure {
 public:
  AllocationFailure();
  ~AllocationFailure();
  AllocationFailure(const AllocationFailure&) = delete;
  AllocationFailure& operator=(const AllocationFailure&) = delete;

 private:
  bool previous_;
};

}  // namespace redgem::test
