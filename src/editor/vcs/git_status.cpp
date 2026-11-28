#include "editor/vcs/git_status.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <sstream>
#include <utility>

namespace redgem::vcs {
namespace {

constexpr char kRecordEnd = '\0';
constexpr char kFieldSeparator = '\x1f';
constexpr char kNoChange = '.';
// How many space-separated fields come before the path, by record kind (see git-status(1)).
constexpr int kOrdinaryFields = 8;
constexpr int kRenamedFields = 9;
constexpr int kUnmergedFields = 10;
constexpr int kUntrackedFields = 1;
constexpr std::size_t kLogFields = 4;
constexpr int kDecimal = 10;
constexpr const char* kBranchHead = "# branch.head ";
constexpr const char* kBranchUpstream = "# branch.upstream ";
constexpr const char* kBranchAheadBehind = "# branch.ab ";
constexpr const char* kDetachedHead = "(detached)";

// The parts of `text` between separators, empty ones too ("a\x1f\x1f" is "a", "", "").
std::vector<std::string> split(const std::string& text, char separator) {
  std::vector<std::string> parts;
  std::size_t from = 0;
  for (std::size_t at = text.find(separator); at != std::string::npos; at = text.find(separator, from)) {
    parts.push_back(text.substr(from, at - from));
    from = at + 1;
  }
  parts.push_back(text.substr(from));
  return parts;
}

bool starts_with(const std::string& text, const std::string& start) { return text.rfind(start, 0) == 0; }

// What follows the first `fields` spaces of a record: its path, which may have spaces in it.
std::string path_after(const std::string& record, int fields) {
  std::size_t at = 0;
  for (int field = 0; field < fields && at != std::string::npos; ++field) {
    at = record.find(' ', at);
    if (at != std::string::npos) ++at;
  }
  return at == std::string::npos ? "" : record.substr(at);
}

FileChange change_of(char code) {
  switch (code) {
    case 'A':
      return FileChange::Added;
    case 'D':
      return FileChange::Deleted;
    case 'R':
    case 'C':
      return FileChange::Renamed;
    default:
      return FileChange::Modified;
  }
}

// A record's XY: the work tree's change (Y) when there is one, else the staged one (X).
FileChange change_of_codes(const std::string& record) {
  const char staged = record.size() > 2 ? record[2] : kNoChange;
  const char working = record.size() > 3 ? record[3] : kNoChange;
  return change_of(working != kNoChange ? working : staged);
}

void read_branch(const std::string& record, RepoStatus& status) {
  if (starts_with(record, kBranchHead)) {
    const std::string head = record.substr(std::string(kBranchHead).size());
    status.branch = head == kDetachedHead ? "" : head;
  } else if (starts_with(record, kBranchUpstream)) {
    status.upstream = record.substr(std::string(kBranchUpstream).size());
  } else if (starts_with(record, kBranchAheadBehind)) {
    std::istringstream numbers(record.substr(std::string(kBranchAheadBehind).size()));
    numbers >> status.ahead >> status.behind;  // "+2 -3": the signs are read with the numbers
    status.behind = -status.behind;
  }
}

void add_file(RepoStatus& status, std::string path, FileChange change) {
  if (!path.empty()) status.files.push_back({std::move(path), "", change});
}

// One record of the status; a rename's record also takes the next one (its old name).
void read_record(const std::vector<std::string>& records, std::size_t& at, RepoStatus& status) {
  const std::string& record = records[at];
  if (record.empty()) return;
  switch (record[0]) {
    case '#':
      return read_branch(record, status);
    case '1':
      return add_file(status, path_after(record, kOrdinaryFields), change_of_codes(record));
    case '2':
      add_file(status, path_after(record, kRenamedFields), FileChange::Renamed);
      if (++at < records.size() && !status.files.empty()) status.files.back().old_path = records[at];
      return;
    case 'u':
      return add_file(status, path_after(record, kUnmergedFields), FileChange::Conflicted);
    case '?':
      return add_file(status, path_after(record, kUntrackedFields), FileChange::Untracked);
    default:
      return;  // ignored files ('!') and what a newer git adds
  }
}

}  // namespace

bool RepoStatus::has_conflicts() const {
  return std::any_of(files.begin(), files.end(),
                     [](const ChangedFile& file) { return file.change == FileChange::Conflicted; });
}

RepoStatus parse_status(const std::string& output) {
  RepoStatus status;
  const std::vector<std::string> records = split(output, kRecordEnd);
  for (std::size_t at = 0; at < records.size(); ++at) read_record(records, at, status);
  return status;
}

std::vector<Version> parse_history(const std::string& output) {
  std::vector<Version> versions;
  for (const std::string& record : split(output, kRecordEnd)) {
    std::vector<std::string> fields = split(record, kFieldSeparator);
    if (fields.size() < kLogFields || fields[0].empty()) continue;
    Version version{fields[0], fields[1], std::strtoll(fields[2].c_str(), nullptr, kDecimal), fields[3]};
    versions.push_back(std::move(version));
  }
  return versions;
}

}  // namespace redgem::vcs
