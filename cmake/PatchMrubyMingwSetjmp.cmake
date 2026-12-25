# Script mode, run in mruby's sources once they are fetched (everywhere): on MinGW, mruby picks
# __builtin_setjmp/__builtin_longjmp for any compiler defining __GNUC__ 4 or more, and clang
# defines it. Clang declares __builtin_setjmp as taking a void**, while MinGW's jmp_buf is an
# array of struct _SETJMP_FLOAT128, so llvm-mingw stops in mruby-compiler's codegen.c with
# -Wincompatible-pointer-types. Casting the buffer would only move the failure: the builtin
# does not write a jmp_buf the C library's longjmp can read. Leave clang out of the builtin
# branch, as mruby already does for ARM64, so it uses setjmp/longjmp from <setjmp.h>; GCC
# keeps the builtins. Running it twice changes nothing.
#   cmake -P PatchMrubyMingwSetjmp.cmake      (in mruby's source folder)
foreach(header "include/mruby/throw.h" "mrbgems/mruby-compiler/include/mrc_throw.h")
  file(READ "${header}" code)
  string(REPLACE "\r\n" "\n" code "${code}")
  set(builtin_branch "defined(__MINGW64__) && !defined(_M_ARM64) && defined(__GNUC__) && __GNUC__ >= 4")
  set(clang_out "${builtin_branch} && !defined(__clang__)")
  string(FIND "${code}" "${clang_out}" patched)
  if(patched EQUAL -1)
    string(FIND "${code}" "${builtin_branch}" found)
    if(found EQUAL -1)
      message(FATAL_ERROR "${header} is not the mruby this patch was written for: look at it again")
    endif()
    string(REPLACE "${builtin_branch}" "${clang_out}" code "${code}")
    file(WRITE "${header}" "${code}")
  endif()
endforeach()
