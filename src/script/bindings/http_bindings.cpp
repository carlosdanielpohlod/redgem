// HTTP natives: a game's web requests, and JSON in and out of them.

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/hash.h>
#include <mruby/string.h>

#include <optional>

#include "net/http/http_client.hpp"
#include "script/bindings/binding_helpers.hpp"
#include "script/bindings/bindings.hpp"
#include "script/bindings/message_values.hpp"

namespace redgem {
namespace {

using namespace binding;

constexpr const char* kUnavailable = "HTTP is only available while a game runs";
// How deep an answer's JSON may nest for a game to read it (each level a Ruby value inside another).
constexpr int kMaxAnswerDepth = 64;
constexpr int kCompact = -1;  // nlohmann's "no indentation"

net::HttpClient& http(mrb_state* mrb) { return required(mrb, context(mrb).http, kUnavailable); }

std::string text_of(mrb_value text) { return {RSTRING_PTR(text), static_cast<std::size_t>(RSTRING_LEN(text))}; }

// The headers as the prelude hands them: a Hash of Strings.
net::HttpHeaders headers_from(mrb_state* mrb, mrb_value hash) {
  net::HttpHeaders headers;
  const mrb_value names = mrb_hash_keys(mrb, hash);
  for (mrb_int i = 0; i < RARRAY_LEN(names); ++i) {
    const mrb_value name = mrb_ary_entry(names, i);
    headers.emplace_back(text_of(mrb_obj_as_string(mrb, name)),
                         text_of(mrb_obj_as_string(mrb, mrb_hash_get(mrb, hash, name))));
  }
  return headers;
}

// HTTP.__start's arguments as they come.
struct StartArgs {
  const char* method = nullptr;
  const char* url = nullptr;
  mrb_value headers{};
  mrb_value body{};
  mrb_float timeout = 0.0;
  mrb_int redirects = net::kDefaultHttpRedirects;
  mrb_bool keep_cookies = FALSE;
};

// The request a script's HTTP.__start arguments describe.
// An ArgumentError for a negative timeout.
net::HttpRequest request_from_args(mrb_state* mrb) {
  StartArgs args;
  mrb_get_args(mrb, "zzHSfib", &args.method, &args.url, &args.headers, &args.body, &args.timeout, &args.redirects,
               &args.keep_cookies);
  const mrb_float timeout = at_least(mrb, args.timeout, 0.0, "a web request's timeout");
  return net::HttpRequest{args.method,
                          args.url,
                          headers_from(mrb, args.headers),
                          text_of(args.body),
                          static_cast<float>(timeout),
                          static_cast<int>(args.redirects),
                          args.keep_cookies != FALSE};
}

// HTTP.__start(method, url, headers, body, timeout, redirects, keep_cookies): the number its
// answer comes under. redirects is how many are followed, as the prelude read it (true, false or a
// whole number); keep_cookies, whether it goes with the game's cookie jar.
// An ArgumentError, saying why, for a request that cannot go as it is.
mrb_value http_start(mrb_state* mrb, mrb_value) {
  std::string error;
  const int id = http(mrb).start(request_from_args(mrb), error);
  if (id == 0) mrb_raisef(mrb, E_ARGUMENT_ERROR, "HTTP: %s", error.c_str());
  return mrb_int_value(mrb, id);
}

// HTTP.cookies_for(url): the cookies the game's jar would send there now, a Hash of names to
// values.
mrb_value http_cookies_for(mrb_state* mrb, mrb_value) {
  const char* url = nullptr;
  mrb_get_args(mrb, "z", &url);
  const mrb_value cookies = mrb_hash_new(mrb);
  for (const auto& [name, value] : http(mrb).cookies_for(url)) {
    const mrb_value key = text_value(mrb, name);
    // (The first of a name is the one with the longest path: the most particular.)
    if (!mrb_hash_key_p(mrb, cookies, key)) mrb_hash_set(mrb, cookies, key, text_value(mrb, value));
  }
  return cookies;
}

// HTTP.forget_cookies: empties the game's cookie jar.
mrb_value http_forget_cookies(mrb_state* mrb, mrb_value) {
  http(mrb).forget_cookies();
  return mrb_nil_value();
}

// HTTP.__json(value): what a request's json: becomes, as text.
mrb_value http_json(mrb_state* mrb, mrb_value) {
  const nlohmann::json json = json_from(mrb, single_arg(mrb), kJsonHolder);
  return text_value(mrb, json.dump(kCompact, ' ', false, nlohmann::json::error_handler_t::replace));
}

// An answer's body read as JSON, when it is JSON a game can take.
std::optional<nlohmann::json> answer_json(const std::string& text) {
  bool too_deep = false;
  const auto watch_depth = [&too_deep](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
    too_deep = too_deep || depth > kMaxAnswerDepth;
    return !too_deep;
  };
  nlohmann::json json = nlohmann::json::parse(text, watch_depth, false);
  const bool readable = !too_deep && !json.is_discarded();
  if (!readable) return std::nullopt;
  return json;
}

// HTTP.__parse_json(text): the value, or nil when the text is not JSON (or nests too deep).
mrb_value http_parse_json(mrb_state* mrb, mrb_value) {
  mrb_value text;
  mrb_get_args(mrb, "S", &text);
  const auto json = answer_json(text_of(text));
  return json ? value_from(mrb, *json) : mrb_nil_value();
}

}  // namespace

void install_http_bindings(mrb_state* mrb) {
  RClass* http_module = mrb_define_module(mrb, "HTTP");
  mrb_define_module_function(mrb, http_module, "__start", http_start, MRB_ARGS_REQ(7));
  mrb_define_module_function(mrb, http_module, "cookies_for", http_cookies_for, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, http_module, "forget_cookies", http_forget_cookies, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, http_module, "__json", http_json, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, http_module, "__parse_json", http_parse_json, MRB_ARGS_REQ(1));
}

}  // namespace redgem
