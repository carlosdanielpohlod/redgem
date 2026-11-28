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
// Where each part of a history record is (kLogFormat's order).
constexpr std::size_t kIdField = 0;
constexpr std::size_t kAuthorField = 1;
constexpr std::size_t kTimeField = 2;
constexpr std::size_t kMessageField = 3;
// Where a status record's XY codes are: "1 XY ...".
constexpr std::size_t kStagedCode = 2;
constexpr std::size_t kWorkingCode = 3;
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
  const char staged = record.size() > kStagedCode ? record[kStagedCode] : kNoChange;
  const char working = record.size() > kWorkingCode ? record[kWorkingCode] : kNoChange;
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

// A rename's record, and the next one: the name it had.
void read_rename(const std::vector<std::string>& records, std::size_t& at, RepoStatus& status) {
  const std::size_t listed = status.files.size();
  add_file(status, path_after(records[at], kRenamedFields), FileChange::Renamed);
  ++at;
  if (at < records.size() && status.files.size() > listed) status.files.back().old_path = records[at];
}

// The records that name a file and nothing else to read: an unmerged one, an untracked one.
struct FileRecord {
  char kind;
  int fields;  // before its path
  FileChange change;
};
constexpr FileRecord kFileRecords[] = {{'u', kUnmergedFields, FileChange::Conflicted},
                                       {'?', kUntrackedFields, FileChange::Untracked}};

// A changed, unmerged or untracked file's record.
void read_file_record(const std::string& record, RepoStatus& status) {
  if (record[0] == '1') return add_file(status, path_after(record, kOrdinaryFields), change_of_codes(record));
  for (const FileRecord& kind : kFileRecords) {
    if (record[0] == kind.kind) add_file(status, path_after(record, kind.fields), kind.change);
  }
}

// One record of the status; a rename's record also takes the next one (its old name). Ignored
// files ('!') and what a newer git adds are skipped.
void read_record(const std::vector<std::string>& records, std::size_t& at, RepoStatus& status) {
  const std::string& record = records[at];
  if (record.empty()) return;
  if (record[0] == '#') return read_branch(record, status);
  if (record[0] == '2') return read_rename(records, at, status);
  read_file_record(record, status);
}

bool fits_a_version(const std::vector<std::string>& fields) {
  return fields.size() >= kLogFields && !fields[kIdField].empty();
}

// By FileChange, in its order.
constexpr const char* kChangeWords[] = {"added", "changed", "deleted", "renamed", "new", "conflict"};
constexpr const char* kChangeLetters[] = {"A", "M", "D", "R", "+", "!"};

}  // namespace

const char* change_word(FileChange change) { return kChangeWords[static_cast<std::size_t>(change)]; }
const char* change_letter(FileChange change) { return kChangeLetters[static_cast<std::size_t>(change)]; }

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
    const std::vector<std::string> fields = split(record, kFieldSeparator);
    if (!fits_a_version(fields)) continue;
    versions.push_back({fields[kIdField], fields[kAuthorField],
                        std::strtoll(fields[kTimeField].c_str(), nullptr, kDecimal), fields[kMessageField]});
  }
  return versions;
}

}  // namespace redgem::vcs
