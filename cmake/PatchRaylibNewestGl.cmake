# Script mode, run in raylib's sources once they are fetched (everywhere): a desktop window gets the
# newest OpenGL its driver has, down to the 3.3 raylib is built for. Asked for 3.3, some drivers
# give exactly 3.3, without the compute shaders and the draws the card counts itself that the
# engine's compute tier needs (src/render/gpu_tier.hpp). A newer core OpenGL keeps everything 3.3
# has. A Mac gives 4.1 at most whatever is asked, and is asked for 3.3 as before. Set to "basic",
# REDGEM_GPU_TIER asks for 3.3 too (the basic tier, tested on a card that has more): the same
# variable and name as kTierVariable and kBasicTierName in src/render/gpu_tier.hpp. A try that
# fails, fails as its context is made, before a full-screen window takes the monitor. Running it
# twice changes nothing.
#   cmake -P PatchRaylibNewestGl.cmake      (in raylib's source folder)
set(platform_file "src/platforms/rcore_desktop_glfw.c")
set(init_platform
"int InitPlatform(void)
{
")
set(create_newest
"// (RedGem) The newest core OpenGL the driver has, down to the one asked for (see
// PatchRaylibNewestGl.cmake). A failed try is not an error: GLFW's errors are not reported for it.
static GLFWwindow *RedgemCreateWindow(int width, int height, const char *title, GLFWmonitor *monitor, GLFWwindow *share)
{
#if !defined(__APPLE__)
    const char *tier = getenv(\"REDGEM_GPU_TIER\");
    const bool basic = (tier != NULL) && (strcmp(tier, \"basic\") == 0);
    if ((rlGetVersion() == RL_OPENGL_33) && !basic)
    {
        static const int newer[][2] = { { 4, 6 }, { 4, 5 }, { 4, 4 }, { 4, 3 } };
        GLFWwindow *window = NULL;
        glfwSetErrorCallback(NULL);
        for (int i = 0; (i < (int)(sizeof(newer)/sizeof(newer[0]))) && (window == NULL); i++)
        {
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, newer[i][0]);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, newer[i][1]);
            window = glfwCreateWindow(width, height, title, monitor, share);
        }
        glfwSetErrorCallback(ErrorCallback);
        if (window != NULL) return window;
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    }
#endif
    return glfwCreateWindow(width, height, title, monitor, share);
}

${init_platform}")
set(asked "platform.handle = glfwCreateWindow(")
set(newest "platform.handle = RedgemCreateWindow(")

file(READ "${platform_file}" code)
string(REPLACE "\r\n" "\n" code "${code}")  # (as in PatchRaylibAudioClose.cmake)
string(FIND "${code}" "RedgemCreateWindow" patched)
if(patched EQUAL -1)
  string(FIND "${code}" "${init_platform}" found_init)
  string(FIND "${code}" "${asked}" found_create)
  if(found_init EQUAL -1 OR found_create EQUAL -1)
    message(FATAL_ERROR "${platform_file} is not the raylib this patch was written for: look at it again")
  endif()
  string(REPLACE "${init_platform}" "${create_newest}" code "${code}")
  string(REPLACE "${asked}" "${newest}" code "${code}")
  file(WRITE "${platform_file}" "${code}")
endif()
