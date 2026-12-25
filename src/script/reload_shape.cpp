#include "script/reload_shape.hpp"
#include "script/ruby_reload.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
// The AST of the pinned mruby compiler (Prism, since mruby 4.1); never infer Ruby syntax from text.
// The compiler is built for the mruby VM with its Prism arena (see mruby-compiler's mrbgem.rake), and
// mrc_ccontext's layout depends on that, so say so before including its headers.
#ifndef MRC_TARGET_MRUBY
#define MRC_TARGET_MRUBY
#endif
#ifndef MRC_PRISM_ARENA
#define MRC_PRISM_ARENA
#endif
#ifndef MRC_USE_THREAD_LOCAL
#define MRC_USE_THREAD_LOCAL  // as the compiler is built (cmake/mruby_build_config.rb)
#endif
#include <mrc_ccontext.h>

namespace redgem {
namespace {
using Node = pm_node_t;
constexpr int kLiteralDepth = 16;
constexpr int kNodeBudget = 4096;  // bound validation work independently of method bodies
constexpr const char* kUnsupported =
    "live reload needs one behaviour class with methods and literal constants; restart Play for executable setup";
bool tagged(const Node* node, pm_node_type_t type) { return node && node->type == type; }
template <class T>
const T* as(const Node* node) {
  return reinterpret_cast<const T*>(node);
}
struct Parser {
  std::unique_ptr<mrc_ccontext, decltype(&mrc_ccontext_free)> context;
  const std::string* code = nullptr;
  explicit Parser(mrb_state* state) : context(mrc_ccontext_new(state), mrc_ccontext_free) {
    if (!context) throw std::runtime_error("cannot allocate a script parser");
  }
  Parser(const Parser&) = delete;
  Parser& operator=(const Parser&) = delete;
  // The tree and everything beside it come from the context's arena and go back with it in
  // mrc_ccontext_free(), so the tree is never destroyed node by node here.
  Node* parse(const std::string& source) {
    Node* root = parse_quietly(source);
    if (const std::optional<std::string> problem = first_problem()) throw std::runtime_error(*problem);
    return root;
  }
  Node* parse_quietly(const std::string& source) {
    code = &source;
    const std::lock_guard<std::recursive_mutex> compiling(script_compile_mutex());
    pm_parser_init(context->p, reinterpret_cast<const uint8_t*>(source.data()), source.size(), nullptr);
    return pm_parse(context->p);
  }
  std::optional<std::string> first_problem() const {
    if (context->p->error_list.size == 0) return std::nullopt;
    // A missing `end` is reported where each unclosed statement opened, and once at the end of
    // the input: that last one is where the reader has to look, and the line the old parser
    // named, so it is the one said.
    if (const pm_diagnostic_t* ended = end_of_input_problem())
      return "line " + std::to_string(end_line()) + ": " + said(ended->message);
    const auto* problem = reinterpret_cast<const pm_diagnostic_t*>(context->p->error_list.head);
    return "line " + std::to_string(line(problem ? problem->location.start : nullptr)) + ": " +
           said(problem ? problem->message : nullptr);
  }
  // A diagnostic's message as the old parser said it: "syntax error, unexpected ...".
  static std::string said(const char* message) {
    if (message == nullptr || *message == '\0') return "syntax error";
    const std::string_view text(message);
    return text.rfind("syntax error", 0) == 0 ? std::string(text) : "syntax error, " + std::string(text);
  }
  const pm_diagnostic_t* end_of_input_problem() const {
    for (const pm_list_node_t* node = context->p->error_list.head; node != nullptr; node = node->next) {
      const auto* found = reinterpret_cast<const pm_diagnostic_t*>(node);
      if (at_end_of_input(found)) return found;
    }
    return nullptr;
  }
  static bool at_end_of_input(const pm_diagnostic_t* problem) {
    return problem->message != nullptr &&
           std::string_view(problem->message).find("end-of-input") != std::string_view::npos;
  }
  int end_line() const { return 1 + static_cast<int>(std::count(code->begin(), code->end(), '\n')); }
  std::string_view name(pm_constant_id_t id) const {
    if (id == PM_CONSTANT_ID_UNSET) return {};
    const pm_constant_t* constant = pm_constant_pool_id_to_constant(&context->p->constant_pool, id);
    if (!constant || !constant->start) return {};
    return {reinterpret_cast<const char*>(constant->start), constant->length};
  }
  int line(const uint8_t* start) const {
    if (!code || !start) return 1;
    const auto* begin = reinterpret_cast<const uint8_t*>(code->data());
    if (start < begin || start > begin + code->size()) return 1;
    return 1 + static_cast<int>(std::count(begin, start, static_cast<uint8_t>('\n')));
  }
};
class Shape {
 public:
  Shape(const Parser& parser, const std::string& name, const std::string& base)
      : parser_(parser), name_(name), base_(base) {}
  const std::string& problem() const { return problem_; }
  bool file(Node* root) {
    if (!tagged(root, PM_PROGRAM_NODE)) return reject(root, "expected a file scope");
    if (!statements(reinterpret_cast<Node*>(as<pm_program_node_t>(root)->statements),
                    [this](Node* node) { return declaration(node); }))
      return false;
    return classes_ == 1 || reject(root, "expected one behaviour class");
  }

 private:
  template <class Predicate>
  bool statements(Node* node, const Predicate& accepted) {
    if (!node) return true;
    if (!take()) return false;
    if (tagged(node, PM_STATEMENTS_NODE)) return each_statement(as<pm_statements_node_t>(node)->body, accepted);
    if (const std::optional<Node*> inner = grouped(node)) return statements(*inner, accepted);
    return accepted(node);
  }
  template <class Predicate>
  bool each_statement(const pm_node_list_t& body, const Predicate& accepted) {
    for (std::size_t i = 0; i < body.size; ++i)
      if (!statements(body.nodes[i], accepted)) return false;
    return true;
  }
  // A plain begin/end or a parenthesised group only groups its statements; one with a rescue,
  // else or ensure clause is executable setup and is refused by the predicate instead.
  std::optional<Node*> grouped(Node* node) const {
    if (tagged(node, PM_PARENTHESES_NODE)) return as<pm_parentheses_node_t>(node)->body;
    if (!tagged(node, PM_BEGIN_NODE)) return std::nullopt;
    const auto* group = as<pm_begin_node_t>(node);
    if (group->rescue_clause || group->else_clause || group->ensure_clause) return std::nullopt;
    return reinterpret_cast<Node*>(group->statements);
  }
  bool reject(Node* node, const char* reason) {
    problem_ = "line " + std::to_string(parser_.line(node ? node->location.start : nullptr)) + ": " + reason +
               "; restart Play";
    return false;
  }
  bool take() { return --remaining_ >= 0; }
  // A plain constant, or the same constant at the root (::Name); a namespaced path is neither.
  bool plain_constant(Node* node, const std::string& name) const {
    if (tagged(node, PM_CONSTANT_READ_NODE))
      return parser_.name(as<pm_constant_read_node_t>(node)->name) == std::string_view(name);
    if (!tagged(node, PM_CONSTANT_PATH_NODE)) return false;
    const auto* path = as<pm_constant_path_node_t>(node);
    return !path->parent && parser_.name(path->name) == std::string_view(name);
  }
  bool base(Node* node) const { return !node || plain_constant(node, base_); }
  bool declaration(Node* node) {
    if (!tagged(node, PM_CLASS_NODE)) return reject(node, "top-level executable setup");
    if (++classes_ != 1) return reject(node, "multiple class declarations");
    const auto* klass = as<pm_class_node_t>(node);
    if (!plain_constant(klass->constant_path, name_)) return reject(node, "class name or namespace changed");
    if (!base(klass->superclass)) return reject(node, "superclass expression changed");
    return statements(klass->body, [this](Node* member) { return definition(member); });
  }
  bool scalar(Node* node) const {
    constexpr pm_node_type_t types[] = {PM_INTEGER_NODE, PM_FLOAT_NODE, PM_STRING_NODE, PM_SYMBOL_NODE,
                                        PM_NIL_NODE,     PM_TRUE_NODE,  PM_FALSE_NODE};
    return std::find(std::begin(types), std::end(types), node->type) != std::end(types);
  }
  bool hash_key(Node* node) const { return tagged(node, PM_SYMBOL_NODE) || tagged(node, PM_STRING_NODE); }
  bool pair_literal(Node* pair, int depth) {
    if (!tagged(pair, PM_ASSOC_NODE)) return false;
    const auto* assoc = as<pm_assoc_node_t>(pair);
    if (!hash_key(assoc->key)) return false;
    return literal(assoc->key, depth) && literal(assoc->value, depth);
  }
  template <class Predicate>
  bool sequence(const pm_node_list_t& items, int depth, const Predicate& accepted) {
    for (std::size_t i = 0; i < items.size; ++i)
      if (!accepted(items.nodes[i], depth)) return false;
    return true;
  }
  bool numeric(Node* node) const { return tagged(node, PM_INTEGER_NODE) || tagged(node, PM_FLOAT_NODE); }
  // Prism folds the sign of -1 into the literal itself; a spaced - 1 stays a call to -@ on it.
  // Anything else called on a literal, and an interpolated or command string, is not a literal.
  bool negated(Node* node) const {
    if (!tagged(node, PM_CALL_NODE)) return false;
    const auto* call = as<pm_call_node_t>(node);
    return !call->arguments && !call->block && numeric(call->receiver) && parser_.name(call->name) == "-@";
  }
  bool container_literal(Node* node, int depth) {
    if (tagged(node, PM_ARRAY_NODE))
      return sequence(as<pm_array_node_t>(node)->elements, depth - 1,
                      [this](Node* item, int item_depth) { return literal(item, item_depth); });
    if (!tagged(node, PM_HASH_NODE)) return false;
    return sequence(as<pm_hash_node_t>(node)->elements, depth - 1,
                    [this](Node* item, int item_depth) { return pair_literal(item, item_depth); });
  }
  bool literal(Node* node, int depth = kLiteralDepth) {
    if (!node || depth == 0 || !take()) return false;
    if (scalar(node)) return true;
    if (negated(node)) return true;
    return container_literal(node, depth);
  }
  bool constant(Node* node) {
    return tagged(node, PM_CONSTANT_WRITE_NODE) && literal(as<pm_constant_write_node_t>(node)->value);
  }
  bool plain_def(Node* node) const { return tagged(node, PM_DEF_NODE) && !as<pm_def_node_t>(node)->receiver; }
  bool declaration_helper(std::string_view method) const {
    return std::find(kReloadHookNames.begin() + 1, kReloadHookNames.end(), method) != kReloadHookNames.end();
  }
  bool attributes(Node* node) {
    if (!tagged(node, PM_CALL_NODE)) return false;
    const auto* call = as<pm_call_node_t>(node);
    if (call->receiver || call->block) return false;
    const std::string_view method = parser_.name(call->name);
    if (!declaration_helper(method)) return false;
    if (!call->arguments) return true;
    const bool visibility = method == "private" || method == "protected" || method == "public";
    const pm_node_list_t& arguments =
        as<pm_arguments_node_t>(reinterpret_cast<const Node*>(call->arguments))->arguments;
    return sequence(arguments, 0, [this, visibility](Node* argument, int) {
      return take() && helper_argument(argument, visibility);
    });
  }
  bool helper_argument(Node* argument, bool visibility) const {
    if (tagged(argument, PM_SYMBOL_NODE) || tagged(argument, PM_STRING_NODE)) return true;
    return visibility && plain_def(argument);
  }
  bool assignment(Node* node) const {
    return std::find(std::begin(kAssignments), std::end(kAssignments), node->type) != std::end(kAssignments);
  }
  static constexpr pm_node_type_t kAssignments[] = {PM_CONSTANT_WRITE_NODE,
                                                    PM_CONSTANT_PATH_WRITE_NODE,
                                                    PM_CONSTANT_AND_WRITE_NODE,
                                                    PM_CONSTANT_OR_WRITE_NODE,
                                                    PM_CONSTANT_OPERATOR_WRITE_NODE,
                                                    PM_CONSTANT_PATH_AND_WRITE_NODE,
                                                    PM_CONSTANT_PATH_OR_WRITE_NODE,
                                                    PM_CONSTANT_PATH_OPERATOR_WRITE_NODE,
                                                    PM_LOCAL_VARIABLE_WRITE_NODE,
                                                    PM_INSTANCE_VARIABLE_WRITE_NODE,
                                                    PM_CLASS_VARIABLE_WRITE_NODE,
                                                    PM_GLOBAL_VARIABLE_WRITE_NODE,
                                                    PM_MULTI_WRITE_NODE,
                                                    PM_SHAREABLE_CONSTANT_NODE};
  const char* unsupported(Node* node) const {
    if (tagged(node, PM_CLASS_NODE)) return "nested class declaration";
    if (assignment(node)) return "class assignment or computed constant initializer";
    if (tagged(node, PM_CALL_NODE) && !as<pm_call_node_t>(node)->receiver) return "unsupported declaration call";
    return "executable class setup";
  }
  bool definition(Node* node) {
    if (tagged(node, PM_DEF_NODE)) return plain_def(node) || reject(node, "class method declaration");
    const bool declaration_only = constant(node) || attributes(node) || tagged(node, PM_NIL_NODE);
    if (declaration_only) return true;
    return reject(node, unsupported(node));
  }
  const Parser& parser_;
  const std::string& name_;
  const std::string& base_;
  std::string problem_ = kUnsupported;
  int classes_ = 0;
  int remaining_ = kNodeBudget;
};
}  // namespace
void require_reload_shape(mrb_state* mrb, const std::string& code, const std::string& name, const std::string& base) {
  Parser parser(mrb);
  Shape shape(parser, name, base);
  if (!shape.file(parser.parse(code))) throw std::runtime_error(shape.problem());
}
std::recursive_mutex& script_compile_mutex() {
  static std::recursive_mutex mutex;
  return mutex;
}
std::optional<std::string> syntax_error(mrb_state* mrb, const std::string& code) {
  Parser parser(mrb);
  parser.parse_quietly(code);
  return parser.first_problem();
}
}  // namespace redgem
