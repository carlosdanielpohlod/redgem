// The cookies of one redirect chain (see http_cookies.hpp), read as RFC 6265 reads them where
// it matters for following a redirect: Domain, Path, Secure, Max-Age and Expires.

#include "net/http/http_cookies.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <optional>

#include "core/string_helpers.hpp"
#include "net/http/http_message.hpp"

namespace redgem::net {
namespace {

constexpr const char* kSetCookieHeader = "set-cookie";  // an answer's names are in lower case
constexpr const char* kCookieHeader = "cookie";
constexpr const char* kCookieName = "Cookie";
constexpr char kPairEnd = ';';
constexpr char kNameEnd = '=';
constexpr char kPathStart = '/';
constexpr char kQueryStart = '?';
constexpr char kDomainDot = '.';
constexpr char kQuote = '"';
constexpr const char* kDomainAttribute = "domain";
constexpr const char* kPathAttribute = "path";
constexpr const char* kSecureAttribute = "secure";
constexpr const char* kMaxAgeAttribute = "max-age";
constexpr const char* kExpiresAttribute = "expires";
// A cookie name is a token: letters, digits and these, nothing that could break the header.
constexpr const char* kNameSymbols = "!#$%&'*+-.^_`|~";
constexpr const char* kThisMachine = "localhost";
constexpr const char* kThisMachineAddress = "127.0.0.1";
constexpr const char* kThisMachineAddress6 = "::1";
constexpr std::size_t kMostDomainLabels = 1;  // a Domain of one label ("com") is nobody's to set

bool is_name_letter(char letter) {
  return std::isalnum(static_cast<unsigned char>(letter)) != 0 ||
         std::string(kNameSymbols).find(letter) != std::string::npos;
}

bool is_cookie_name(const std::string& name) {
  return !name.empty() && std::all_of(name.begin(), name.end(), is_name_letter);
}

// A value as it may travel: no control letters, no semicolon (that ends the pair), no quote
// inside the quotes a server may wrap it in.
bool is_cookie_value(const std::string& value) {
  const auto travels = [](char letter) {
    return letter > ' ' && letter < '\x7f' && letter != kPairEnd && letter != kQuote;
  };
  return std::all_of(value.begin(), value.end(), travels);
}

std::string unquoted(std::string value) {
  if (value.size() >= 2 && value.front() == kQuote && value.back() == kQuote) {
    return value.substr(1, value.size() - 2);
  }
  return value;
}

bool ends_with(const std::string& text, const std::string& end) {
  return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// Whether `host` is `domain` or under it ("www.example.com" under "example.com").
bool under_domain(const std::string& host, const std::string& domain) {
  return host == domain || ends_with(host, std::string(1, kDomainDot) + domain);
}

bool is_address(const std::string& host) {
  return host.find(':') != std::string::npos ||
         std::all_of(host.begin(), host.end(), [](char letter) {
           return std::isdigit(static_cast<unsigned char>(letter)) != 0 || letter == kDomainDot;
         });
}

// The path of an address: its target without the query.
std::string path_of(const Url& url) { return url.target.substr(0, url.target.find(kQueryStart)); }

// Where a cookie set at `url` with no Path belongs: the folder of its path (RFC 6265's default).
std::string default_path(const Url& url) {
  const std::string path = path_of(url);
  const std::size_t folder = path.rfind(kPathStart);
  return folder == 0 || folder == std::string::npos ? std::string(1, kPathStart) : path.substr(0, folder);
}

// Whether a cookie for `cookie_path` goes to `path`: the same, or under it at a folder's edge.
bool path_matches(const std::string& cookie_path, const std::string& path) {
  if (path == cookie_path) return true;
  if (path.rfind(cookie_path, 0) != 0) return false;
  return cookie_path.back() == kPathStart || path[cookie_path.size()] == kPathStart;
}

bool this_machine(const std::string& host) {
  return host == kThisMachine || host == kThisMachineAddress || host == kThisMachineAddress6;
}

// The months an Expires date names, in order.
constexpr const char* kMonths[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                   "jul", "aug", "sep", "oct", "nov", "dec"};
constexpr int kMonthsInYear = 12;
constexpr int kDaysInYear = 365;
constexpr int kLeapDayEvery = 4;
constexpr int kNoLeapCentury = 100;
constexpr int kLeapEvery = 400;
constexpr int kDaysBeforeMonth[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
constexpr int kFebruary = 1;
constexpr int kSecondsInDay = 24 * 60 * 60;
constexpr int kSecondsInHour = 60 * 60;
constexpr int kSecondsInMinute = 60;
constexpr int kEpochYear = 1970;

bool leap_year(int year) {
  return year % kLeapDayEvery == 0 && (year % kNoLeapCentury != 0 || year % kLeapEvery == 0);
}

// Days from the epoch to a date, counted as the calendar counts them.
long long days_since_epoch(int year, int month, int day) {
  long long days = 0;
  for (int counted = kEpochYear; counted < year; ++counted) days += kDaysInYear + (leap_year(counted) ? 1 : 0);
  for (int counted = year; counted < kEpochYear; ++counted) days -= kDaysInYear + (leap_year(counted) ? 1 : 0);
  days += kDaysBeforeMonth[month] + (month > kFebruary && leap_year(year) ? 1 : 0) + day - 1;
  return days;
}

// The numbers of a date as Expires writes it ("Wed, 21 Oct 2026 07:28:00 GMT", its older shapes
// too): the day, the month's name and the year are found wherever they stand, then the time.
std::optional<std::time_t> expires_at(const std::string& text) {
  const std::string lowered = lowered(text);
  int month = -1;
  for (int at = 0; at < kMonthsInYear; ++at) {
    if (lowered.find(kMonths[at]) != std::string::npos) month = at;
  }
  std::vector<int> numbers;
  for (std::size_t at = 0; at < lowered.size();) {
    if (std::isdigit(static_cast<unsigned char>(lowered[at])) == 0) {
      ++at;
      continue;
    }
    int number = 0;
    while (at < lowered.size() && std::isdigit(static_cast<unsigned char>(lowered[at])) != 0) {
      number = number * 10 + (lowered[at++] - '0');
    }
    numbers.push_back(number);
  }
  // Day, year, hour, minute, second: the year is the number too large to be a day or a time.
  if (month < 0 || numbers.size() < 5) return std::nullopt;
  int year = -1;
  for (const int number : numbers) {
    if (number > kDaysInYear) year = number;
  }
  if (year < 0) return std::nullopt;
  const int day = numbers[0] == year ? numbers[1] : numbers[0];
  const std::size_t time_at = numbers.size() - 3;
  const long long seconds = days_since_epoch(year, month, day) * kSecondsInDay +
                            numbers[time_at] * kSecondsInHour + numbers[time_at + 1] * kSecondsInMinute +
                            numbers[time_at + 2];
  return static_cast<std::time_t>(seconds);
}

// A Max-Age in seconds; nothing when it is not a number.
std::optional<long long> max_age(const std::string& text) {
  const std::string value = trimmed(text);
  if (value.empty()) return std::nullopt;
  std::size_t read = 0;
  try {
    const long long seconds = std::stoll(value, &read);
    return read == value.size() ? std::optional(seconds) : std::nullopt;
  } catch (...) {
    return std::nullopt;
  }
}

// One Set-Cookie header read: the cookie it sets, and whether it is already over (which takes
// the cookie of its name, domain and path away).
struct Offered {
  std::string name;
  std::string value;
  std::string domain;
  std::string path;
  bool host_only = true;
  bool secure = false;
  bool over = false;
};

std::optional<Offered> offered_cookie(const std::string& header, const Url& from) {
  const std::size_t pair_end = header.find(kPairEnd);
  const std::string pair = trimmed(header.substr(0, pair_end));
  const std::size_t name_end = pair.find(kNameEnd);
  if (name_end == std::string::npos) return std::nullopt;
  Offered offered;
  offered.name = trimmed(pair.substr(0, name_end));
  offered.value = unquoted(trimmed(pair.substr(name_end + 1)));
  if (!is_cookie_name(offered.name) || !is_cookie_value(offered.value)) return std::nullopt;
  if (offered.name.size() + offered.value.size() > kLongestRedirectCookie) return std::nullopt;
  offered.domain = lowered(from.host);
  offered.path = default_path(from);
  std::optional<long long> age;
  std::optional<std::time_t> expires;
  std::size_t at = pair_end;
  while (at != std::string::npos) {
    const std::size_t next = header.find(kPairEnd, at + 1);
    const std::string attribute = trimmed(header.substr(at + 1, next - at - 1));
    at = next;
    const std::size_t equals = attribute.find(kNameEnd);
    const std::string name = lowered(trimmed(attribute.substr(0, equals)));
    const std::string value = equals == std::string::npos ? "" : trimmed(attribute.substr(equals + 1));
    if (name == kDomainAttribute && !value.empty()) {
      std::string domain = lowered(value);
      if (domain.front() == kDomainDot) domain.erase(domain.begin());
      // A machine sets cookies for itself or a domain above it, never for another, never for a
      // single label, and an address only for itself.
      const std::size_t labels = 1 + static_cast<std::size_t>(std::count(domain.begin(), domain.end(), kDomainDot));
      if (!under_domain(lowered(from.host), domain) || labels <= kMostDomainLabels ||
          (is_address(from.host) && domain != lowered(from.host))) {
        return std::nullopt;
      }
      offered.domain = domain;
      offered.host_only = false;
    } else if (name == kPathAttribute && !value.empty() && value.front() == kPathStart) {
      offered.path = value;
    } else if (name == kSecureAttribute) {
      offered.secure = true;
    } else if (name == kMaxAgeAttribute) {
      age = max_age(value);
    } else if (name == kExpiresAttribute) {
      expires = expires_at(value);
    }
  }
  // A Secure cookie from plain http is refused (this machine apart, as browsers allow it there):
  // a network attacker must not plant one for the https site of the same name.
  if (offered.secure && !from.secure && !this_machine(lowered(from.host))) return std::nullopt;
  offered.over = (age && *age <= 0) || (!age && expires && *expires <= std::time(nullptr));
  return offered;
}

}  // namespace

void RedirectCookies::take(const HttpResponse& answer, const Url& from) {
  for (const auto& [name, value] : answer.headers) {
    if (name != kSetCookieHeader) continue;
    const std::optional<Offered> offered = offered_cookie(value, from);
    if (!offered) continue;
    const auto same = [&offered](const Cookie& cookie) {
      return cookie.name == offered->name && cookie.domain == offered->domain && cookie.path == offered->path;
    };
    cookies_.erase(std::remove_if(cookies_.begin(), cookies_.end(), same), cookies_.end());
    if (offered->over || cookies_.size() >= kMostRedirectCookies) continue;
    cookies_.push_back(
        {offered->name, offered->value, offered->domain, offered->path, offered->host_only, offered->secure});
  }
}

void RedirectCookies::apply(HttpRequest& request, const Url& to) const {
  const std::string host = lowered(to.host);
  const std::string path = path_of(to);
  std::vector<const Cookie*> going;
  for (const Cookie& cookie : cookies_) {
    const bool machine = cookie.host_only ? host == cookie.domain : under_domain(host, cookie.domain);
    const bool scheme = !cookie.secure || to.secure || this_machine(host);
    if (machine && scheme && path_matches(cookie.path, path)) going.push_back(&cookie);
  }
  if (going.empty()) return;
  // The longest path first, as a browser sends them: the most particular cookie leads.
  std::stable_sort(going.begin(), going.end(),
                   [](const Cookie* one, const Cookie* other) { return one->path.size() > other->path.size(); });
  std::vector<std::string> pairs;
  // What the game itself sent stays, but for a name the chain set: that cookie is the newer.
  for (const auto& [name, value] : request.headers) {
    if (lowered(name) != kCookieHeader) continue;
    std::size_t at = 0;
    while (at <= value.size()) {
      const std::size_t next = value.find(kPairEnd, at);
      const std::string pair = trimmed(value.substr(at, next - at));
      at = next == std::string::npos ? value.size() + 1 : next + 1;
      const std::string pair_name = trimmed(pair.substr(0, pair.find(kNameEnd)));
      const bool replaced = std::any_of(going.begin(), going.end(),
                                        [&pair_name](const Cookie* cookie) { return cookie->name == pair_name; });
      if (!pair.empty() && !replaced) pairs.push_back(pair);
    }
  }
  for (const Cookie* cookie : going) pairs.push_back(cookie->name + kNameEnd + cookie->value);
  remove_header(request.headers, kCookieHeader);
  std::string header;
  for (const std::string& pair : pairs) header += (header.empty() ? "" : "; ") + pair;
  request.headers.emplace_back(kCookieName, header);
}

}  // namespace redgem::net
