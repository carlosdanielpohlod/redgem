// Cookies kept as a browser keeps them (see http_cookies.hpp), read as RFC 6265 reads them where it
// matters: Domain, Path, Secure, Max-Age and Expires.

#include "net/http/http_cookies.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <limits>
#include <optional>
#include <string_view>

#include "core/string_helpers.hpp"
#include "net/http/http_message.hpp"

namespace redgem::net {
namespace {

constexpr const char* kSetCookieHeader = "set-cookie";  // an answer's names are in lower case
constexpr const char* kCookieHeader = "cookie";
constexpr const char* kCookieName = "Cookie";
constexpr char kPairEnd = ';';
constexpr char kNameEnd = '=';
constexpr std::string_view kPairJoin = "; ";  // between the pairs of a Cookie header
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

std::string unquoted(const std::string& value) {
  constexpr std::size_t kBothQuotes = 2;
  if (value.size() >= kBothQuotes && value.front() == kQuote && value.back() == kQuote) {
    return value.substr(1, value.size() - kBothQuotes);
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
  return host.find(':') != std::string::npos || std::all_of(host.begin(), host.end(), [](char letter) {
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
constexpr const char* kMonths[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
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

bool leap_year(int year) { return year % kLeapDayEvery == 0 && (year % kNoLeapCentury != 0 || year % kLeapEvery == 0); }

// Days from the epoch to a date, counted as the calendar counts them.
long long days_since_epoch(int year, int month, int day) {
  long long days = 0;
  for (int counted = kEpochYear; counted < year; ++counted) days += kDaysInYear + (leap_year(counted) ? 1 : 0);
  for (int counted = year; counted < kEpochYear; ++counted) days -= kDaysInYear + (leap_year(counted) ? 1 : 0);
  days += kDaysBeforeMonth[month] + (month > kFebruary && leap_year(year) ? 1 : 0) + day - 1;
  return days;
}

// The month a date names, or -1 when it names none.
int month_in(const std::string& small) {
  int month = -1;
  for (int at = 0; at < kMonthsInYear; ++at) {
    if (small.find(kMonths[at]) != std::string::npos) month = at;
  }
  return month;
}

// The numbers of a text, in order.
std::vector<int> numbers_in(const std::string& small) {
  constexpr int kDecimalBase = 10;
  std::vector<int> numbers;
  for (std::size_t at = 0; at < small.size();) {
    if (std::isdigit(static_cast<unsigned char>(small[at])) == 0) {
      ++at;
      continue;
    }
    int number = 0;
    while (at < small.size() && std::isdigit(static_cast<unsigned char>(small[at])) != 0) {
      number = number * kDecimalBase + (small[at++] - '0');
    }
    numbers.push_back(number);
  }
  return numbers;
}

// The year among a date's numbers: the one too large to be a day or a time, or -1.
int year_in(const std::vector<int>& numbers) {
  int year = -1;
  for (const int number : numbers) {
    if (number > kDaysInYear) year = number;
  }
  return year;
}

long long date_seconds(int year, int month, const std::vector<int>& numbers) {
  constexpr std::size_t kTimeNumbers = 3;
  constexpr std::size_t kSecondAt = 2;
  const int day = numbers[0] == year ? numbers[1] : numbers[0];
  const std::size_t time_at = numbers.size() - kTimeNumbers;
  return days_since_epoch(year, month, day) * kSecondsInDay + numbers[time_at] * kSecondsInHour +
         numbers[time_at + 1] * kSecondsInMinute + numbers[time_at + kSecondAt];
}

// A date as Expires writes it ("Wed, 21 Oct 2026 07:28:00 GMT", its older shapes too): the
// day, the month's name and the year are found wherever they stand, then the time.
std::optional<std::time_t> expires_at(const std::string& text) {
  constexpr std::size_t kDateNumbers = 5;  // day, year, hour, minute, second
  const std::string small = lowered(text);
  const int month = month_in(small);
  const std::vector<int> numbers = numbers_in(small);
  if (month < 0 || numbers.size() < kDateNumbers) return std::nullopt;
  const int year = year_in(numbers);
  if (year < 0) return std::nullopt;
  return static_cast<std::time_t>(date_seconds(year, month, numbers));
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

using Offered = CookieJar::Offered;

// How long an offered cookie lives, as its attributes say.
struct Lifetime {
  std::optional<long long> age;
  std::optional<std::time_t> expires;
};

// Whether a Domain attribute may stand: a machine sets cookies for itself or a domain above
// it, never for another, never for a single label, and an address only for itself.
bool domain_may_stand(const std::string& domain, const Url& from) {
  const std::string host = lowered(from.host);
  const std::size_t labels = 1 + static_cast<std::size_t>(std::count(domain.begin(), domain.end(), kDomainDot));
  return under_domain(host, domain) && labels > kMostDomainLabels && (!is_address(from.host) || domain == host);
}

// A Domain attribute taken into the offered cookie; false when it refuses the whole cookie.
bool read_domain(const std::string& value, const Url& from, Offered& offered) {
  std::string domain = lowered(value);
  if (domain.front() == kDomainDot) domain.erase(domain.begin());
  if (!domain_may_stand(domain, from)) return false;
  offered.domain = domain;
  offered.host_only = false;
  return true;
}

// An attribute that is not Domain, taken into the offered cookie and its lifetime.
void read_other_attribute(const std::string& name, const std::string& value, Offered& offered, Lifetime& lifetime) {
  if (name == kPathAttribute && !value.empty() && value.front() == kPathStart) {
    offered.path = value;
  } else if (name == kSecureAttribute) {
    offered.secure = true;
  } else if (name == kMaxAgeAttribute) {
    lifetime.age = max_age(value);
  } else if (name == kExpiresAttribute) {
    lifetime.expires = expires_at(value);
  }
}

// One attribute of a Set-Cookie header, taken into the offered cookie; false when the whole
// cookie is refused for it.
bool read_attribute(const std::string& attribute, const Url& from, Offered& offered, Lifetime& lifetime) {
  const std::size_t equals = attribute.find(kNameEnd);
  const std::string name = lowered(trimmed(attribute.substr(0, equals)));
  const std::string value = equals == std::string::npos ? "" : trimmed(attribute.substr(equals + 1));
  if (name == kDomainAttribute && !value.empty()) return read_domain(value, from, offered);
  read_other_attribute(name, value, offered, lifetime);
  return true;
}

// The attributes after the pair; false when one of them refuses the whole cookie.
bool read_attributes(const std::string& header, std::size_t at, const Url& from, Offered& offered, Lifetime& lifetime) {
  while (at != std::string::npos) {
    const std::size_t next = header.find(kPairEnd, at + 1);
    const std::string attribute = trimmed(header.substr(at + 1, next - at - 1));
    at = next;
    if (!read_attribute(attribute, from, offered, lifetime)) return false;
  }
  return true;
}

// The pair a Set-Cookie header opens with, as a cookie of the machine and folder it came
// from; nothing when the pair is not a cookie that may travel.
std::optional<Offered> offered_pair(const std::string& header, std::size_t pair_end, const Url& from) {
  const std::string pair = trimmed(header.substr(0, pair_end));
  const std::size_t name_end = pair.find(kNameEnd);
  if (name_end == std::string::npos) return std::nullopt;
  Offered offered;
  offered.name = trimmed(pair.substr(0, name_end));
  offered.value = unquoted(trimmed(pair.substr(name_end + 1)));
  if (!is_cookie_name(offered.name) || !is_cookie_value(offered.value)) return std::nullopt;
  if (offered.name.size() + offered.value.size() > kLongestCookie) return std::nullopt;
  offered.domain = lowered(from.host);
  offered.path = default_path(from);
  return offered;
}

// When a cookie is over, as its lifetime says it from `now`: Max-Age before Expires, as RFC 6265
// has it.
// (An age past the last moment a time can say lasts until then.)
std::optional<std::time_t> over_at(const Lifetime& lifetime, std::time_t now) {
  constexpr std::time_t kLastMoment = std::numeric_limits<std::time_t>::max();
  if (!lifetime.age) return lifetime.expires;
  const long long age = std::max(*lifetime.age, 0LL);
  return age > kLastMoment - now ? kLastMoment : now + static_cast<std::time_t>(age);
}

bool over_by(const std::optional<std::time_t>& expires, std::time_t now) { return expires && *expires <= now; }

// Whether an offered cookie may stand once its attributes are read, and whether it is over.
bool finish_offered(Offered& offered, const Lifetime& lifetime, const Url& from, std::time_t now) {
  // A Secure cookie from plain http is refused (this machine apart, as browsers allow it there):
  // a network attacker must not plant one for the https site of the same name.
  if (offered.secure && !from.secure && !this_machine(lowered(from.host))) return false;
  offered.expires = over_at(lifetime, now);
  offered.over = over_by(offered.expires, now);
  return true;
}

std::optional<Offered> offered_cookie(const std::string& header, const Url& from, std::time_t now) {
  const std::size_t pair_end = header.find(kPairEnd);
  std::optional<Offered> offered = offered_pair(header, pair_end, from);
  if (!offered) return std::nullopt;
  Lifetime lifetime;
  if (!read_attributes(header, pair_end, from, *offered, lifetime)) return std::nullopt;
  if (!finish_offered(*offered, lifetime, from, now)) return std::nullopt;
  return offered;
}

}  // namespace

void CookieJar::take(const HttpResponse& answer, const Url& from, std::time_t now) {
  for (const auto& [name, value] : answer.headers) {
    if (name == kSetCookieHeader) take_header(value, from, now);
  }
}

void CookieJar::take_header(const std::string& set_cookie, const Url& from, std::time_t now) {
  keep(offered_cookie(set_cookie, from, now), now);
}

// (The cookies already over go first, making room; in a jar still full, the oldest gives way.)
void CookieJar::keep(const std::optional<Offered>& offered, std::time_t now) {
  if (!offered) return;
  const auto gone = [&offered, now](const Cookie& cookie) {
    const bool same = cookie.name == offered->name && cookie.domain == offered->domain && cookie.path == offered->path;
    return same || over_by(cookie.expires, now);
  };
  cookies_.erase(std::remove_if(cookies_.begin(), cookies_.end(), gone), cookies_.end());
  if (offered->over) return;
  if (cookies_.size() >= kMostCookies) cookies_.erase(cookies_.begin());
  cookies_.push_back({offered->name, offered->value, offered->domain, offered->path, offered->host_only,
                      offered->secure, offered->expires});
}

// The cookies that belong at an address: its machine, its path, https for a Secure one, the
// longest path first as a browser sends them (the most particular cookie leads).
std::vector<const CookieJar::Cookie*> CookieJar::going_to(const Url& to, std::time_t now) const {
  const std::string host = lowered(to.host);
  const std::string path = path_of(to);
  std::vector<const Cookie*> going;
  for (const Cookie& cookie : cookies_) {
    const bool machine = cookie.host_only ? host == cookie.domain : under_domain(host, cookie.domain);
    const bool scheme = !cookie.secure || to.secure || this_machine(host);
    const bool goes = machine && scheme && !over_by(cookie.expires, now);
    if (goes && path_matches(cookie.path, path)) going.push_back(&cookie);
  }
  std::stable_sort(going.begin(), going.end(),
                   [](const Cookie* one, const Cookie* other) { return one->path.size() > other->path.size(); });
  return going;
}

namespace {

// The pairs of a Cookie header the game itself sent, but for a name the chain set: that
// cookie is the newer of the two.
void kept_pairs(const std::string& value, const std::vector<std::string>& replaced, std::vector<std::string>& pairs) {
  std::size_t at = 0;
  while (at <= value.size()) {
    const std::size_t next = value.find(kPairEnd, at);
    const std::string pair = trimmed(value.substr(at, next - at));
    at = next == std::string::npos ? value.size() + 1 : next + 1;
    const std::string pair_name = trimmed(pair.substr(0, pair.find(kNameEnd)));
    const bool is_replaced = std::find(replaced.begin(), replaced.end(), pair_name) != replaced.end();
    if (!pair.empty() && !is_replaced) pairs.push_back(pair);
  }
}

std::string joined_pairs(const std::vector<std::string>& pairs) {
  std::string header;
  for (const std::string& pair : pairs) {
    if (!header.empty()) header += kPairJoin;
    header += pair;
  }
  return header;
}

// What the game itself sent, beside what the chain set.
std::vector<std::string> kept_header_pairs(const HttpRequest& request, const std::vector<std::string>& replaced) {
  std::vector<std::string> pairs;
  for (const auto& [name, value] : request.headers) {
    if (lowered(name) == kCookieHeader) kept_pairs(value, replaced, pairs);
  }
  return pairs;
}

}  // namespace

namespace {

std::size_t header_length(const std::vector<std::string>& pairs) {
  std::size_t length = 0;
  for (const std::string& pair : pairs) length += pair.size() + kPairJoin.size();
  return length;
}

}  // namespace

// (The most particular lead: the cookies past what a header may hold are the least particular.)
void CookieJar::add_fitting(const std::vector<const Cookie*>& going, std::vector<std::string>& pairs) {
  std::size_t length = header_length(pairs);
  for (const Cookie* cookie : going) {
    std::string pair = cookie->name + kNameEnd + cookie->value;
    if (length + pair.size() > kMaxHttpHeaderValueBytes) continue;
    length += pair.size() + kPairJoin.size();
    pairs.push_back(std::move(pair));
  }
}

std::vector<std::pair<std::string, std::string>> CookieJar::going(const Url& to, std::time_t now) const {
  std::vector<std::pair<std::string, std::string>> pairs;
  for (const Cookie* cookie : going_to(to, now)) pairs.emplace_back(cookie->name, cookie->value);
  return pairs;
}

void CookieJar::apply(HttpRequest& request, const Url& to, std::time_t now) const {
  const std::vector<const Cookie*> going = going_to(to, now);
  if (going.empty()) return;
  std::vector<std::string> replaced;
  replaced.reserve(going.size());
  for (const Cookie* cookie : going) replaced.push_back(cookie->name);
  std::vector<std::string> pairs = kept_header_pairs(request, replaced);
  add_fitting(going, pairs);
  remove_header(request.headers, kCookieHeader);
  request.headers.emplace_back(kCookieName, joined_pairs(pairs));
}

}  // namespace redgem::net
