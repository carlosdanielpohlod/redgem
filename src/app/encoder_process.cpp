#include "app/encoder_process.hpp"

#include "app/recording.hpp"

// (A phone has no encoder program to start, and Android before API 28 has no posix_spawn: there
// a recording cannot start.)
#if defined(__ANDROID__)
namespace redgem {

EncoderProcess start_process(const std::vector<std::string>& /*arguments*/) { return {}; }

bool finish_process(EncoderProcess& process) {
  process.input = nullptr;
  return false;
}

bool runs(const std::vector<std::string>& /*arguments*/) { return false; }

ProcessEnd run_to_end(const std::vector<std::string>& /*arguments*/, const std::filesystem::path& /*output*/) {
  return {};
}

ProcessEnd run_to_end(const std::vector<std::string>& /*arguments*/, const std::filesystem::path& /*output*/,
                      const std::filesystem::path& /*errors*/) {
  return {};
}

ProcessEnd run_within(const std::vector<std::string>& /*arguments*/, const std::filesystem::path& /*output*/,
                      std::chrono::milliseconds /*limit*/, Clock& /*clock*/) {
  return {};
}

ProcessEnd run_within(const std::vector<std::string>& /*arguments*/, const std::filesystem::path& /*output*/,
                      const std::optional<std::filesystem::path>& /*errors*/, std::chrono::milliseconds /*limit*/,
                      Clock& /*clock*/) {
  return {};
}

}  // namespace redgem
#else
#ifdef _WIN32
#include <windows.h>

#include <cstdlib>
#else
#include <array>
#include <optional>

#include <cerrno>

#include <signal.h>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;  // NOLINT(readability-redundant-declaration): what the encoder inherits
#endif

namespace redgem {
namespace {

constexpr int kSucceeded = 0;

#ifdef _WIN32
constexpr const char* kWriteBinary = "wb";
constexpr const char* kNowhere = " > NUL 2>&1";
// cmd.exe takes off the first and last quotes of a line that starts with one: they are doubled.
std::string for_the_shell(const std::string& command) { return "\"" + command + "\""; }
constexpr const char* kReadNothingWriteTo = " < NUL > ";
constexpr const char* kErrorsWithOutput = " 2>&1";
constexpr const char* kErrorsTo = " 2> ";
constexpr const char* kErrorsNowhere = " 2> NUL";

// Runs `arguments` through the shell reading nothing, its output to `output` and its errors where
// `errors_to` sends them.
ProcessEnd run_in_shell(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                        const std::string& errors_to) {
  const std::string command =
      for_the_shell(shell_command(arguments) + kReadNothingWriteTo + shell_command({output.string()}) + errors_to);
  const int code = std::system(command.c_str());  // NOLINT(bugprone-command-processor)
  return {true, true, code, false};
}

constexpr const char* kShellLine = "cmd.exe /d /s /c ";
constexpr UINT kKilledCode = 1;

// A job that ends what is in it when it is closed: the shell, the program, and what that started.
HANDLE killing_job() {
  HANDLE job = CreateJobObjectA(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (job != nullptr) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
  return job;
}

constexpr const char* kKillTree = "taskkill /F /T /PID ";

// Ends the shell and all it started: through its job, or (without one) by its process id.
void kill_tree(HANDLE job, const PROCESS_INFORMATION& started) {
  if (job != nullptr && TerminateJobObject(job, kKilledCode)) return;
  const std::string command = kKillTree + std::to_string(started.dwProcessId) + kNowhere;
  std::system(command.c_str());  // NOLINT(bugprone-command-processor)
  TerminateProcess(started.hProcess, kKilledCode);
}

// How the shell, waited on for at most `limit`, ended.
ProcessEnd waited(HANDLE job, const PROCESS_INFORMATION& started, std::chrono::milliseconds limit) {
  const bool in_time = WaitForSingleObject(started.hProcess, static_cast<DWORD>(limit.count())) == WAIT_OBJECT_0;
  if (!in_time) kill_tree(job, started);
  WaitForSingleObject(started.hProcess, INFINITE);
  DWORD code = 0;
  GetExitCodeProcess(started.hProcess, &code);
  return {true, true, static_cast<int>(code), !in_time};
}

// The shell started on `line`, inside `job` when it takes it (else `job` is closed and null:
// kill_tree then ends it by its process id). False when it could not start.
bool start_in_job(std::string& line, HANDLE& job, PROCESS_INFORMATION& started) {
  STARTUPINFOA startup{};
  startup.cb = sizeof(startup);
  if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &startup,
                      &started))
    return false;
  if (job != nullptr && !AssignProcessToJobObject(job, started.hProcess)) {
    CloseHandle(job);
    job = nullptr;
  }
  ResumeThread(started.hThread);
  return true;
}

// Runs a shell line inside a job, ended with all it started once it ran for `limit`.
ProcessEnd run_shell_within(const std::string& command, std::chrono::milliseconds limit) {
  std::string line = kShellLine + for_the_shell(command);
  PROCESS_INFORMATION started{};
  HANDLE job = killing_job();
  const bool running = start_in_job(line, job, started);
  const ProcessEnd end = running ? waited(job, started, limit) : ProcessEnd{};
  for (HANDLE handle : {started.hThread, started.hProcess, job})
    if (handle != nullptr) CloseHandle(handle);
  return end;
}
#else
constexpr const char* kWrite = "w";
constexpr const char* kNowhere = "/dev/null";
constexpr int kReadEnd = 0;
constexpr int kWriteEnd = 1;
constexpr std::size_t kPipeEnds = 2;
constexpr int kNoPermissions = 0;
constexpr mode_t kOwnerReadWrite = 0600;  // a run's output is its caller's alone

// The arguments as the system takes them: a list of strings, ending with null.
struct ArgumentList {
  explicit ArgumentList(const std::vector<std::string>& arguments) : copies(arguments) {
    for (std::string& copy : copies) pointers.push_back(copy.data());
    pointers.push_back(nullptr);
  }
  std::vector<std::string> copies;
  std::vector<char*> pointers;
};

// Starts `arguments` with what `actions` set up; 0 when it cannot.
pid_t spawn(const std::vector<std::string>& arguments, const posix_spawn_file_actions_t& actions) {
  ArgumentList list(arguments);
  pid_t process = 0;
  const int failed = posix_spawnp(&process, list.pointers.front(), &actions, nullptr, list.pointers.data(), environ);
  return failed == kSucceeded ? process : 0;
}

ProcessEnd end_from(int status) {
  if (WIFEXITED(status)) return {true, true, WEXITSTATUS(status), false};
  return {true, false, WIFSIGNALED(status) ? WTERMSIG(status) : 0, false};
}

ProcessEnd end_of(pid_t process) {
  int status = 0;
  if (waitpid(process, &status, 0) != process) return {true, false, 0, false};
  return end_from(status);
}

// How often a run with a time limit is looked at: often enough that its end is seen at once.
constexpr std::chrono::milliseconds kPollInterval{20};

// Whether waitpid saw nothing yet: the process still runs, or a signal cut the wait short.
bool still_running(pid_t seen) { return seen == 0 || (seen < 0 && errno == EINTR); }

// Its end, when it ended; nothing while it runs (or while it cannot be told: it is then waited
// for to the limit, and killed).
std::optional<ProcessEnd> ended(pid_t process) {
  int status = 0;
  const pid_t seen = waitpid(process, &status, WNOHANG);
  if (still_running(seen) || seen != process) return std::nullopt;
  return end_from(status);
}

// Waits for it to end, for at most `limit`; then kills its process group: it, and what it
// started (a recording's encoder).
ProcessEnd end_within(pid_t process, std::chrono::milliseconds limit, Clock& clock) {
  const double deadline = clock.now() + std::chrono::duration<double>(limit).count();
  while (clock.now() < deadline) {
    if (const auto end = ended(process)) return *end;
    clock.sleep(std::chrono::duration<double>(kPollInterval).count());
  }
  kill(-process, SIGKILL);
  ProcessEnd end = end_of(process);
  end.timed_out = true;
  return end;
}

// Starts `arguments` as `actions` set them up, in a process group of its own (see end_within).
pid_t spawn_in_group(const std::vector<std::string>& arguments, const posix_spawn_file_actions_t& actions) {
  posix_spawnattr_t attributes;
  posix_spawnattr_init(&attributes);
  posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
  posix_spawnattr_setpgroup(&attributes, 0);  // (its own id names the group)
  ArgumentList list(arguments);
  pid_t process = 0;
  const int failed =
      posix_spawnp(&process, list.pointers.front(), &actions, &attributes, list.pointers.data(), environ);
  posix_spawnattr_destroy(&attributes);
  return failed == kSucceeded ? process : 0;
}

constexpr int kWriteAnew = O_WRONLY | O_CREAT | O_TRUNC;

// Sets `actions` up for a run that reads nothing and writes its output to `output`.
void read_nothing_write_to(posix_spawn_file_actions_t& actions, const std::filesystem::path& output) {
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, kNowhere, O_RDONLY, kNoPermissions);
  posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, output.c_str(), kWriteAnew, kOwnerReadWrite);
}

// Runs `arguments` as `actions` set them up (which are done with then) to their end.
ProcessEnd run_with(const std::vector<std::string>& arguments, posix_spawn_file_actions_t& actions) {
  const pid_t process = spawn(arguments, actions);
  posix_spawn_file_actions_destroy(&actions);
  return process == 0 ? ProcessEnd{} : end_of(process);
}

bool ended_well(pid_t process) {
  int status = 0;
  if (waitpid(process, &status, 0) != process) return false;
  return WIFEXITED(status) && WEXITSTATUS(status) == kSucceeded;
}
#endif

}  // namespace

#ifdef _WIN32
EncoderProcess start_process(const std::vector<std::string>& arguments) {
  return {_popen(for_the_shell(shell_command(arguments)).c_str(), kWriteBinary),
          0};  // NOLINT(bugprone-command-processor)
}

bool finish_process(EncoderProcess& process) {
  const int status = _pclose(process.input);
  process.input = nullptr;
  return status == kSucceeded;
}

bool runs(const std::vector<std::string>& arguments) {
  const std::string command = for_the_shell(shell_command(arguments) + kNowhere);
  return std::system(command.c_str()) == kSucceeded;  // NOLINT(bugprone-command-processor)
}

// (Windows says a crash with an exit code of its own, such as 0xC0000005: it reads as an exit.)
ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output) {
  return run_in_shell(arguments, output, kErrorsWithOutput);
}

ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::filesystem::path& errors) {
  return run_in_shell(arguments, output, kErrorsTo + shell_command({errors.string()}));
}

ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      std::chrono::milliseconds limit, Clock& /*clock*/) {
  const std::string command =
      shell_command(arguments) + kReadNothingWriteTo + shell_command({output.string()}) + kErrorsWithOutput;
  return run_shell_within(command, limit);
}

ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::optional<std::filesystem::path>& errors, std::chrono::milliseconds limit,
                      Clock& /*clock*/) {
  const std::string errors_to = errors ? kErrorsTo + shell_command({errors->string()}) : kErrorsNowhere;
  const std::string command =
      shell_command(arguments) + kReadNothingWriteTo + shell_command({output.string()}) + errors_to;
  return run_shell_within(command, limit);
}
#else
EncoderProcess start_process(const std::vector<std::string>& arguments) {
  std::array<int, kPipeEnds> ends{};
  if (pipe(ends.data()) != kSucceeded) return {};
  fcntl(ends[kWriteEnd], F_SETFD, FD_CLOEXEC);  // (the encoder must not hold its own input open)
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, ends[kReadEnd], STDIN_FILENO);
  const pid_t process = spawn(arguments, actions);
  posix_spawn_file_actions_destroy(&actions);
  close(ends[kReadEnd]);
  if (process == 0) {
    close(ends[kWriteEnd]);
    return {};
  }
  return {fdopen(ends[kWriteEnd], kWrite), process};
}

bool finish_process(EncoderProcess& process) {
  std::fclose(process.input);
  process.input = nullptr;
  return ended_well(static_cast<pid_t>(process.id));
}

bool runs(const std::vector<std::string>& arguments) {
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  for (const int stream : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
    posix_spawn_file_actions_addopen(&actions, stream, kNowhere, stream == STDIN_FILENO ? O_RDONLY : O_WRONLY,
                                     kNoPermissions);
  }
  const pid_t process = spawn(arguments, actions);
  posix_spawn_file_actions_destroy(&actions);
  return process != 0 && ended_well(process);
}

ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output) {
  posix_spawn_file_actions_t actions;
  read_nothing_write_to(actions, output);
  posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
  return run_with(arguments, actions);
}

ProcessEnd run_to_end(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::filesystem::path& errors) {
  posix_spawn_file_actions_t actions;
  read_nothing_write_to(actions, output);
  posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errors.c_str(), kWriteAnew, kOwnerReadWrite);
  return run_with(arguments, actions);
}

ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      std::chrono::milliseconds limit, Clock& clock) {
  posix_spawn_file_actions_t actions;
  read_nothing_write_to(actions, output);
  posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
  const pid_t process = spawn_in_group(arguments, actions);
  posix_spawn_file_actions_destroy(&actions);
  return process == 0 ? ProcessEnd{} : end_within(process, limit, clock);
}

ProcessEnd run_within(const std::vector<std::string>& arguments, const std::filesystem::path& output,
                      const std::optional<std::filesystem::path>& errors, std::chrono::milliseconds limit,
                      Clock& clock) {
  posix_spawn_file_actions_t actions;
  read_nothing_write_to(actions, output);
  if (errors) {
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errors->c_str(), kWriteAnew, kOwnerReadWrite);
  } else {
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, kNowhere, O_WRONLY, kNoPermissions);
  }
  const pid_t process = spawn_in_group(arguments, actions);
  posix_spawn_file_actions_destroy(&actions);
  return process == 0 ? ProcessEnd{} : end_within(process, limit, clock);
}
#endif

}  // namespace redgem
#endif
