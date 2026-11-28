#include "FieldCode.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <memory>
#include <set>
#include <unordered_map>
#include <numbers>

namespace ooidget::fields {
namespace {

// (is s one of names)
bool oneOf(const std::string& s, std::initializer_list<const char*> names)
{
    for (const char* n : names)
        if (s == n) return true;
    return false;
}

// ---- tokens
struct Tok {
    enum K { End, Num, Id, Punct, Str } k = End;
    std::string s;
    double v = 0;
    int line = 1, col = 1;
};
// (the lexer: the source, where it is in it, the tokens so far)
struct Lexer {
    const std::string& src;
    Failure& err;
    std::vector<Tok> out;
    int line = 1, col = 1;
    size_t i = 0;
    void adv(size_t n)
    {
        for (size_t k = 0; k < n; ++k) {
            if (src[i] == '\n') {
                ++line;
                col = 1;
            } else ++col;
            ++i;
        }
    }
    // (white space or a comment at i: passed - false when there is none)
    bool skip()
    {
        const char c = src[i];
        if (std::isspace((unsigned char)c)) {
            adv(1);
            return true;
        }
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') adv(1);
            return true;
        }
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '*') {
            adv(2);
            while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) adv(1);
            adv(2);
            return true;
        }
        return false;
    }
    // (a number or a name at i: t, taken - false when there is neither)
    bool word(Tok& t)
    {
        const char c = src[i];
        if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < src.size() && std::isdigit((unsigned char)src[i + 1]))) {
            size_t n = 0;
            t.v = std::stod(src.substr(i), &n);
            t.k = Tok::Num;
            t.s = src.substr(i, n);
            adv(n);
            out.push_back(t);
            return true;
        }
        if (std::isalpha((unsigned char)c) || c == '_' || c == '$') {
            size_t j = i;
            while (j < src.size() && (std::isalnum((unsigned char)src[j]) || src[j] == '_' || src[j] == '$')) ++j;
            t.k = Tok::Id;
            t.s = src.substr(i, j - i);
            adv(j - i);
            out.push_back(t);
            return true;
        }
        return false;
    }
    // (an operator or a bracket at i: t, taken - false when none matches)
    bool punct(Tok& t)
    {
        static const char* puncts[] = { "===", "!==", "**=", "=>", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "**", "(",
                                        ")",   "{",   "}",   "[",  "]",  ";",  ",",  ".",  "?",  ":",  "=",  "<",  ">",  "+",  "-",  "*",  "/",  "%",  "!" };
        for (const char* p : puncts) {
            const size_t n = std::strlen(p);
            if (src.compare(i, n, p) == 0) {
                t.k = Tok::Punct;
                t.s = p;
                adv(n);
                out.push_back(t);
                return true;
            }
        }
        return false;
    }
    // (the tokens, an End last - at the first error, those before it)
    std::vector<Tok> run()
    {
        while (i < src.size()) {
            if (skip()) continue;
            Tok t;
            t.line = line;
            t.col = col;
            if (word(t)) continue;
            const char c = src[i];
            if (c == '"' || c == '\'' || c == '`') {
                err.at("strings are not in the field subset", line, col);
                break;
            }
            if (!punct(t)) {
                err.at(std::string("unexpected '") + c + "'", line, col);
                break;
            }
        }
        Tok e;
        e.line = line;
        e.col = col;
        out.push_back(e);
        return std::move(out);
    }
};
std::vector<Tok> lex(const std::string& src, Failure& err) { return Lexer{ src, err }.run(); }

// ---- types: a number (1), a vector (2..4), a bool (5)
enum Ty { NumT = 1, V2 = 2, V3 = 3, V4 = 4, BoolT = 5 };
int width(Ty t) { return t == BoolT ? 1 : (int)t; }
std::string tyName(Ty t) { return t == NumT ? "a number" : t == BoolT ? "a bool" : "a vec" + std::to_string((int)t); }

// ---- the tree
struct Expr;
using EP = std::unique_ptr<Expr>;
struct Expr {
    enum K { Num, Var, Param, Point, Member, Call, Unary, Binary, Cond } k = Num;
    double num = 0;
    std::string name;   // (Var: the local; Param: its name; Member: the swizzle; Call: the callee; Unary/Binary: the operator)
    std::vector<EP> a;
    int line = 0, col = 0;
    Ty ty = NumT;
    int slot = -1;
    int fn = -1;   // (resolved: a local's slot; a helper's index)
};
struct Stmt;
using SP = std::unique_ptr<Stmt>;
struct Stmt {
    enum K { Decl, Assign, If, For, Return, Break, Continue, Block, Expr_ } k = Block;
    std::string name, op;
    bool mut = false, scoped = true;
    EP e, e2;
    std::vector<SP> body, other;
    int line = 0, col = 0;
    double from = 0, to = 0, step = 1;
    bool inclusive = false;
    int slot = -1;
    Ty ty = NumT;
};
struct Fn {
    std::string name;
    std::vector<std::string> params;
    std::vector<SP> body;
    int line = 0, col = 0;
    // (typed at its first call: its parameters' types, its locals, its result)
    bool typed = false, typing = false;
    std::vector<Ty> ptys;
    Ty ret = NumT;
    bool returns = false;
    int locals = 0;
    std::vector<Ty> slotTy;
};

// ---- the parser
struct Parser {
    std::vector<Tok> t;
    size_t i = 0;
    Failure* err = nullptr;
    bool bad = false;
    const Tok& cur() const { return t[i]; }
    // (after an error: at the end, everything matching - every loop ends, nothing is read past the end)
    bool is(const char* s) const { return bad || ((cur().k == Tok::Punct || cur().k == Tok::Id) && cur().s == s); }
    void fail(const std::string& w)
    {
        if (!bad) err->at(w, cur().line, cur().col);
        bad = true;
        i = t.size() - 1;
    }
    void adv()
    {
        if (i + 1 < t.size()) ++i;
    }
    const Tok& take()
    {
        const Tok& k = t[i];
        adv();
        return k;
    }
    void expect(const char* s)
    {
        if (!is(s)) fail(std::string("expected '") + s + "'");
        adv();
    }
    std::string ident()
    {
        if (bad) return "_";
        if (cur().k != Tok::Id) {
            fail("expected a name");
            return "_";
        }
        return take().s;
    }
    EP node(Expr::K k)
    {
        auto e = std::make_unique<Expr>();
        e->k = k;
        e->line = cur().line;
        e->col = cur().col;
        return e;
    }

    EP primary()
    {
        if (bad) return node(Expr::Num);
        if (cur().k == Tok::Num) {
            auto e = node(Expr::Num);
            e->num = cur().v;
            adv();
            return e;
        }
        if (is("(")) {
            adv();
            auto e = expr();
            expect(")");
            return e;
        }
        if (cur().k == Tok::Id) {
            static const std::set<std::string> banned = { "new",    "this", "class", "var",        "function", "async",     "await", "yield", "typeof",
                                                          "delete", "in",   "of",    "instanceof", "null",     "undefined", "true",  "false" };
            if (banned.count(cur().s)) {
                if (cur().s == "true" || cur().s == "false") {
                    auto e = node(Expr::Num);
                    e->num = cur().s == "true";
                    e->name = "bool";
                    adv();
                    return e;
                }
                fail("'" + cur().s + "' is not in the field subset");
                return node(Expr::Num);
            }
            auto e = node(Expr::Var);
            e->name = ident();
            if (e->name == "Math" && is(".")) {
                adv();
                e->name = "Math." + ident();
            }
            return e;
        }
        if (is("[")) {
            fail("arrays are not in the field subset: use vec2, vec3 or vec4");
            return node(Expr::Num);
        }
        if (is("{")) {
            fail("objects are not in the field subset");
            return node(Expr::Num);
        }
        fail("expected a value");
        return node(Expr::Num);
    }
    EP postfix()
    {
        EP e = primary();
        for (;;) {
            if (bad) return e;
            if (is("(")) {
                auto c = node(Expr::Call);
                c->line = e->line;
                c->col = e->col;
                c->name = e->name;
                if (e->k != Expr::Var) {
                    fail("only named functions can be called");
                    return e;
                }
                adv();
                while (!is(")")) {
                    c->a.push_back(expr());
                    if (!is(")")) expect(",");
                }
                adv();
                e = std::move(c);
            } else if (is(".")) {
                adv();
                auto m = node(Expr::Member);
                m->name = ident();
                m->a.push_back(std::move(e));
                e = std::move(m);
            } else if (is("[")) {
                fail("indexing is not in the field subset: use .x, .y, .z, .w");
                return e;
            } else return e;
        }
    }
    EP unary()
    {
        if (bad) return node(Expr::Num);
        if (is("-") || is("+") || is("!")) {
            auto e = node(Expr::Unary);
            e->name = take().s;
            e->a.push_back(unary());
            return e;
        }
        if (is("++") || is("--")) fail("++ and -- are only for a for loop's count");
        return postfix();
    }
    EP power()
    {
        EP b = unary();
        if (bad) return b;
        if (is("**")) {
            auto e = node(Expr::Binary);
            e->name = "**";
            adv();
            e->a.push_back(std::move(b));
            e->a.push_back(power());
            return e;
        }   // (right to left)
        return b;
    }
    EP binary(int level)
    {
        static const std::vector<std::vector<std::string>> ops = { { "||" }, { "&&" }, { "===", "!==", "==", "!=" }, { "<", ">", "<=", ">=" }, { "+", "-" }, { "*", "/", "%" } };
        if (level == (int)ops.size()) return power();
        EP l = binary(level + 1);
        for (;;) {
            if (bad) return l;
            bool hit = false;
            for (const auto& o : ops[level])
                if (is(o.c_str())) {
                    auto e = node(Expr::Binary);
                    e->name = o == "===" ? "==" : o == "!==" ? "!=" : o;
                    adv();
                    e->a.push_back(std::move(l));
                    e->a.push_back(binary(level + 1));
                    l = std::move(e);
                    hit = true;
                    break;
                }
            if (!hit) return l;
        }
    }
    EP expr()
    {
        EP c = binary(0);
        if (bad) return c;
        if (is("?")) {
            auto e = node(Expr::Cond);
            adv();
            e->a.push_back(std::move(c));
            e->a.push_back(expr());
            expect(":");
            e->a.push_back(expr());
            return e;
        }
        if (is("=") || is("+=") || is("-=") || is("*=") || is("/=")) fail("an assignment is a statement here, not a value");
        return c;
    }
    SP stmt()
    {
        auto s = std::make_unique<Stmt>();
        s->line = cur().line;
        s->col = cur().col;
        if (bad) return s;
        if (is("{")) {
            adv();
            s->k = Stmt::Block;
            while (!is("}")) s->body.push_back(stmt());
            adv();
            return s;
        }
        if (is("const") || is("let")) return decl(std::move(s));
        if (is("if")) return ifStmt(std::move(s));
        if (is("for")) return forStmt(std::move(s));
        if (is("return")) {
            adv();
            s->k = Stmt::Return;
            s->e = expr();
        } else if (is("break") || is("continue")) {
            s->k = is("break") ? Stmt::Break : Stmt::Continue;
            adv();
        } else if (atAssign()) {
            s->k = Stmt::Assign;
            s->name = ident();
            s->op = take().s;
            s->e = expr();
        } else {
            s->k = Stmt::Expr_;
            s->e = expr();
        }
        semi();
        return s;
    }
    // (a statement's ";": optional)
    void semi()
    {
        if (is(";")) adv();
    }
    // (a name and then =, +=, -=, *= or /=: an assignment)
    bool atAssign() const
    { return cur().k == Tok::Id && i + 1 < t.size() && t[i + 1].k == Tok::Punct && (t[i + 1].s == "=" || t[i + 1].s == "+=" || t[i + 1].s == "-=" || t[i + 1].s == "*=" || t[i + 1].s == "/="); }
    // (one binding, or several - "const a = 1, b = 2": in turn, in this scope; s the block of several)
    SP decl(SP s)
    {
        const bool mut = cur().s == "let";
        adv();
        SP first = binding(mut);
        if (!is(",")) {
            semi();
            return first;
        }
        s->k = Stmt::Block;
        s->scoped = false;
        s->body.push_back(std::move(first));
        while (is(",") && !bad) {
            adv();
            s->body.push_back(binding(mut));
        }
        semi();
        return s;
    }
    SP binding(bool mut)
    {
        auto d = std::make_unique<Stmt>();
        d->line = cur().line;
        d->col = cur().col;
        d->k = Stmt::Decl;
        d->mut = mut;
        d->name = ident();
        if (!is("=")) fail("a binding needs a value");
        adv();
        d->e = expr();
        return d;
    }
    SP ifStmt(SP s)
    {
        adv();
        s->k = Stmt::If;
        expect("(");
        s->e = expr();
        expect(")");
        s->body.push_back(stmt());
        if (is("else")) {
            adv();
            s->other.push_back(stmt());
        }
        return s;
    }
    // (for (let i = A; i < N; i++ | i += K): its count bounded by numbers written in it)
    SP forStmt(SP s)
    {
        adv();
        s->k = Stmt::For;
        expect("(");
        expect("let");
        s->name = ident();
        expect("=");
        s->from = loopNumber("start");
        expect(";");
        if (ident() != s->name) fail("a for loop tests its own count");
        if (is("<")) adv();
        else if (is("<=")) {
            adv();
            s->inclusive = true;
        } else fail("a for loop counts up: < or <=");
        s->to = loopNumber("end");
        expect(";");
        if (ident() != s->name) fail("a for loop steps its own count");
        if (is("++")) {
            adv();
            s->step = 1;
        } else if (is("+=")) {
            adv();
            s->step = loopNumber("step");
            if (s->step <= 0) fail("a for loop's step must be positive");
        } else fail("a for loop steps by ++ or +=");
        expect(")");
        s->body.push_back(stmt());
        return s;
    }
    // (a for loop's start, end or step: a number written in it, negative or not)
    double loopNumber(const char* what)
    {
        bool neg = false;
        if (is("-")) {
            neg = true;
            adv();
        }
        if (cur().k != Tok::Num) fail(std::string("a for loop's ") + what + " must be a number written in it");
        const double v = take().v;
        return neg ? -v : v;
    }
    // (a function's parameters and body: "(a, b) => expr", "(a, b) => { ... }", "function name(a, b) { ... }")
    void params(Fn& f)
    {
        expect("(");
        while (!is(")")) {
            f.params.push_back(ident());
            if (is("=")) fail("default values are not in the field subset");
            if (!is(")")) expect(",");
        }
        adv();
    }
    void arrowBody(Fn& f)
    {
        expect("=>");
        if (is("{")) {
            adv();
            while (!is("}")) f.body.push_back(stmt());
            adv();
        } else {
            auto r = std::make_unique<Stmt>();
            r->k = Stmt::Return;
            r->line = cur().line;
            r->col = cur().col;
            r->e = expr();
            f.body.push_back(std::move(r));
        }
    }
    std::vector<Fn> module(int& entry)
    {
        std::vector<Fn> fns;
        entry = -1;
        while (cur().k != Tok::End) {
            Fn f;
            f.line = cur().line;
            f.col = cur().col;
            if (is("export")) {
                adv();
                expect("default");
                f.name = "field";
                if (is("function")) {
                    adv();
                    if (cur().k == Tok::Id) adv();
                    params(f);
                    expect("{");
                    while (!is("}")) f.body.push_back(stmt());
                    adv();
                } else {
                    params(f);
                    arrowBody(f);
                }
                if (entry >= 0) fail("one default export");
                entry = (int)fns.size();
            } else if (is("function")) {
                adv();
                f.name = ident();
                params(f);
                expect("{");
                while (!is("}")) f.body.push_back(stmt());
                adv();
            } else if (is("const")) {
                adv();
                f.name = ident();
                expect("=");
                params(f);
                arrowBody(f);
            } else if (is("import")) fail("imports are not in the field subset: the library is there already");
            else fail("at the top: functions, and one 'export default' of the field");
            semi();
            fns.push_back(std::move(f));
        }
        if (entry < 0 && !bad) err->at("no 'export default': the field's function", 1, 1);
        return fns;
    }
};

// ---- the library's functions: their types, and their names in each language
struct Lib { int minArgs, maxArgs; };
const std::unordered_map<std::string, Lib> kLib = { { "vec2", { 1, 2 } }, { "vec3", { 1, 3 } },       { "vec4", { 1, 4 } },       { "add", { 2, 2 } },    { "sub", { 2, 2 } },
                                                    { "mul", { 2, 2 } },  { "div", { 2, 2 } },        { "dot", { 2, 2 } },        { "length", { 1, 1 } }, { "normalize", { 1, 1 } },
                                                    { "mix", { 3, 3 } },  { "clamp", { 3, 3 } },      { "smoothstep", { 3, 3 } }, { "fract", { 1, 1 } },  { "noise", { 2, 3 } },
                                                    { "fbm", { 2, 6 } },  { "turbulence", { 2, 6 } }, { "cellular", { 2, 4 } } };
const std::unordered_map<std::string, int> kMath = { // (Math's functions: their argument counts, -1 any from 2)
                                                     { "abs", 1 },  { "sign", 1 }, { "floor", 1 }, { "ceil", 1 },  { "round", 1 }, { "trunc", 1 }, { "sqrt", 1 }, { "cbrt", 1 },  { "exp", 1 },
                                                     { "log", 1 },  { "log2", 1 }, { "log10", 1 }, { "sin", 1 },   { "cos", 1 },   { "tan", 1 },   { "asin", 1 }, { "acos", 1 },  { "atan", 1 },
                                                     { "sinh", 1 }, { "cosh", 1 }, { "tanh", 1 },  { "atan2", 2 }, { "pow", 2 },   { "min", -1 },  { "max", -1 }, { "hypot", -1 }
};
const std::unordered_map<std::string, double> kConst = { { "PI", std::numbers::pi },      { "E", 2.718281828459045 },       { "LN2", 0.6931471805599453 },   { "LN10", 2.302585092994046 },
                                                         { "LOG2E", 1.4426950408889634 }, { "LOG10E", 0.4342944819032518 }, { "SQRT2", 1.4142135623730951 }, { "SQRT1_2", 0.7071067811865476 } };

// ---- the checker: names to slots, types to every node
struct Scope { std::vector<std::unordered_map<std::string, std::pair<int, bool>>> frames; };   // (name: slot, mutable)
#define CHK_FAIL(w, l, c)                                                                                                                                                                              \
    do {                                                                                                                                                                                               \
        fail(w, l, c);                                                                                                                                                                                 \
        return;                                                                                                                                                                                        \
    } while (0)
struct Checker {
    std::vector<Fn>& fns;
    const std::vector<Param>& params;
    Failure& err;
    Checker(std::vector<Fn>& f, const std::vector<Param>& p, Failure& e) : fns(f), params(p), err(e) {}
    void fail(const std::string& w, int l, int c) { err.at(w, l, c); }
    int fnIndex(const std::string& n) const
    {
        for (size_t k = 0; k < fns.size(); ++k)
            if (fns[k].name == n) return (int)k;
        return -1;
    }

    // (a function's own scope: its parameters, in slots 0 on)
    static Scope topScope(const Fn& f)
    {
        Scope sc;
        sc.frames.emplace_back();
        for (size_t k = 0; k < f.params.size(); ++k) sc.frames.back()[f.params[k]] = { (int)k, false };
        return sc;
    }
    void typeFn(Fn& f, const std::vector<Ty>& args, int line, int col)
    {
        if (f.typing) CHK_FAIL("recursion is not in the field subset", line, col);
        if (f.typed) {
            for (size_t k = 0; k < args.size(); ++k)
                if (args[k] != f.ptys[k]) CHK_FAIL(f.name + "'s parameter " + f.params[k] + " was " + tyName(f.ptys[k]) + ", here " + tyName(args[k]), line, col);
            return;
        }
        if (args.size() != f.params.size()) CHK_FAIL(f.name + " takes " + std::to_string(f.params.size()) + " arguments", line, col);
        f.typing = true;
        f.ptys = args;
        f.slotTy = args;
        f.locals = (int)args.size();
        Scope sc = topScope(f);
        f.returns = false;
        for (auto& s : f.body) stmt(f, sc, *s);
        if (!f.returns) CHK_FAIL(f.name + " returns nothing", f.line, f.col);
        f.typing = false;
        f.typed = true;
    }
    // (the field's own function: the point (slot 0) and the parameters (slot 1), named as the source names them - false when it fails)
    bool typeEntry(Fn& f)
    {
        f.typing = true;
        f.locals = (int)f.params.size();
        f.slotTy.assign(f.params.size(), V3);
        Scope sc = topScope(f);
        for (auto& s : f.body) stmt(f, sc, *s);
        if (err.set()) return false;
        if (!f.returns) {
            err.at("the field returns nothing", f.line, f.col);
            return false;
        }
        if (f.ret == V2) {
            err.at("a field returns a number, a vec3 (a colour, opaque) or a vec4 (a colour)", f.line, f.col);
            return false;
        }
        f.typing = false;
        f.typed = true;
        return true;
    }
    int lookup(Scope& sc, const std::string& n, bool& mut)
    {
        for (auto it = sc.frames.rbegin(); it != sc.frames.rend(); ++it) {
            auto h = it->find(n);
            if (h != it->end()) {
                mut = h->second.second;
                return h->second.first;
            }
        }
        return -1;
    }

    // ---- statements
    void stmt(Fn& f, Scope& sc, Stmt& s)
    {
        if (err.set()) return;
        switch (s.k) {
        case Stmt::Block: block(f, sc, s); break;
        case Stmt::Decl: decl(f, sc, s); break;
        case Stmt::Assign: assign(f, sc, s); break;
        case Stmt::If: ifStmt(f, sc, s); break;
        case Stmt::For: forStmt(f, sc, s); break;
        case Stmt::Return: ret(f, sc, s); break;
        case Stmt::Break:
        case Stmt::Continue: break;
        case Stmt::Expr_: CHK_FAIL("a statement that does nothing", s.line, s.col);
        }
    }
    void block(Fn& f, Scope& sc, Stmt& s)
    {
        if (s.scoped) sc.frames.emplace_back();
        for (auto& b : s.body) stmt(f, sc, *b);
        if (s.scoped) sc.frames.pop_back();
    }
    void decl(Fn& f, Scope& sc, Stmt& s)
    {
        expr(f, sc, *s.e);
        s.ty = s.e->ty;
        s.slot = f.locals++;
        f.slotTy.push_back(s.ty);
        if (sc.frames.back().count(s.name)) CHK_FAIL(s.name + " is bound already", s.line, s.col);
        sc.frames.back()[s.name] = { s.slot, s.mut };
    }
    void assign(Fn& f, Scope& sc, Stmt& s)
    {
        bool mut = false;
        s.slot = lookup(sc, s.name, mut);
        if (s.slot < 0) CHK_FAIL(s.name + " is not bound", s.line, s.col);
        if (!mut) CHK_FAIL(s.name + " is a const", s.line, s.col);
        expr(f, sc, *s.e);
        s.ty = f.slotTy[s.slot];
        if (s.e->ty != s.ty && !(s.op != "=" && s.e->ty == NumT && s.ty != BoolT)) CHK_FAIL(s.name + " is " + tyName(s.ty) + ", not " + tyName(s.e->ty), s.line, s.col);
        if (s.ty == BoolT && s.op != "=") CHK_FAIL("arithmetic on a bool", s.line, s.col);
    }
    void ifStmt(Fn& f, Scope& sc, Stmt& s)
    {
        expr(f, sc, *s.e);
        if (s.e->ty != BoolT) CHK_FAIL("an if tests a bool (a comparison)", s.line, s.col);
        for (auto& b : s.body) stmt(f, sc, *b);
        for (auto& b : s.other) stmt(f, sc, *b);
    }
    void forStmt(Fn& f, Scope& sc, Stmt& s)
    {
        if (std::abs(s.to - s.from) / s.step > 4096) CHK_FAIL("a for loop of more than 4096 turns", s.line, s.col);
        sc.frames.emplace_back();
        s.slot = f.locals++;
        f.slotTy.push_back(NumT);
        sc.frames.back()[s.name] = { s.slot, false };
        for (auto& b : s.body) stmt(f, sc, *b);
        sc.frames.pop_back();
    }
    void ret(Fn& f, Scope& sc, Stmt& s)
    {
        expr(f, sc, *s.e);
        Ty t = s.e->ty;
        if (t == BoolT) CHK_FAIL("a field returns a number or a vector", s.line, s.col);
        if (f.returns && t != f.ret) CHK_FAIL(f.name + " returned " + tyName(f.ret) + " before, here " + tyName(t), s.line, s.col);
        f.ret = t;
        f.returns = true;
    }

    // ---- expressions
    void expr(Fn& f, Scope& sc, Expr& e)
    {
        if (err.set()) return;
        switch (e.k) {
        case Expr::Num: e.ty = e.name == "bool" ? BoolT : NumT; break;
        case Expr::Var: var(f, sc, e); break;
        case Expr::Member: member(f, sc, e); break;
        case Expr::Unary: unary(f, sc, e); break;
        case Expr::Binary: binary(f, sc, e); break;
        case Expr::Cond: cond(f, sc, e); break;
        case Expr::Call: call(f, sc, e); break;
        default: break;
        }
    }
    // (x of type t - or the error: what needs it; the check goes on)
    void need(const Expr& x, Ty t, const std::string& what)
    {
        if (x.ty != t) CHK_FAIL(what + " needs " + tyName(t) + ", not " + tyName(x.ty), x.line, x.col);
    }
    // (a name: a constant of Math, the point, or a local)
    void var(Fn& f, Scope& sc, Expr& e)
    {
        if (e.name.rfind("Math.", 0) == 0) {
            const auto c = kConst.find(e.name.substr(5));
            if (c == kConst.end()) CHK_FAIL(e.name + " is not a constant of Math", e.line, e.col);
            e.k = Expr::Num;
            e.num = c->second;
            e.ty = NumT;
            return;
        }
        bool mut = false;
        e.slot = lookup(sc, e.name, mut);
        if (e.slot < 0) CHK_FAIL(e.name + " is not bound", e.line, e.col);
        if (f.name == "field" && e.slot == 0 && f.params.size() >= 1 && e.name == f.params[0]) {
            e.k = Expr::Point;
            e.ty = V3;
            return;
        }   // (the point itself)
        if (f.name == "field" && e.slot == 1 && f.params.size() >= 2 && e.name == f.params[1]) CHK_FAIL(e.name + ": the parameters are read through their names (" + e.name + ".k)", e.line, e.col);
        e.ty = f.slotTy[e.slot];
    }
    // (the point's, the parameters', a vector's members)
    void member(Fn& f, Scope& sc, Expr& e)
    {
        Expr& o = *e.a[0];
        if (entryParam(f, sc, o, 0)) {
            o.k = Expr::Point;
            o.ty = V3;
        } else if (entryParam(f, sc, o, 1)) {
            param(e);
            return;
        } else expr(f, sc, o);
        if (o.ty == NumT || o.ty == BoolT) CHK_FAIL("a number has no members", e.line, e.col);
        if (e.name.empty() || e.name.size() > 4) CHK_FAIL("a swizzle of 1 to 4 of x, y, z, w", e.line, e.col);
        for (char c : e.name) {
            const int k = std::string("xyzw").find(c) != std::string::npos ? (int)std::string("xyzw").find(c) : (int)std::string("rgba").find(c);
            if (k < 0 || k >= width(o.ty)) CHK_FAIL(std::string("no member ") + c + " of " + tyName(o.ty), e.line, e.col);
        }
        e.ty = (Ty)e.name.size();
    }
    // (is o, in the field's own function, its parameter k by its name)
    bool entryParam(const Fn& f, Scope& sc, const Expr& o, int k)
    { return o.k == Expr::Var && f.name == "field" && f.params.size() >= (size_t)k + 1 && o.name == f.params[k] && lookupIsParam(sc, o.name, k); }
    // (a member of the parameters: the parameter of its name)
    void param(Expr& e)
    {
        for (const Param& p : params)
            if (p.name == e.name) {
                e.k = Expr::Param;
                e.ty = (Ty)p.size;
                e.a.clear();
                return;
            }
        CHK_FAIL("no parameter " + e.name, e.line, e.col);
    }
    void unary(Fn& f, Scope& sc, Expr& e)
    {
        expr(f, sc, *e.a[0]);
        if (e.name == "!") {
            need(*e.a[0], BoolT, "!");
            e.ty = BoolT;
        } else {
            need(*e.a[0], NumT, e.name);
            e.ty = NumT;
        }
    }
    void binary(Fn& f, Scope& sc, Expr& e)
    {
        expr(f, sc, *e.a[0]);
        expr(f, sc, *e.a[1]);
        if (err.set()) return;
        const std::string& op = e.name;
        if (op == "&&" || op == "||") {
            need(*e.a[0], BoolT, op);
            need(*e.a[1], BoolT, op);
            e.ty = BoolT;
        } else if (op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") {
            need(*e.a[0], NumT, op);
            need(*e.a[1], NumT, op);
            e.ty = BoolT;
        } else {
            need(*e.a[0], NumT, op + " (vectors: add, sub, mul, div)");
            need(*e.a[1], NumT, op + " (vectors: add, sub, mul, div)");
            e.ty = NumT;
        }
    }
    void cond(Fn& f, Scope& sc, Expr& e)
    {
        expr(f, sc, *e.a[0]);
        need(*e.a[0], BoolT, "?:");
        expr(f, sc, *e.a[1]);
        expr(f, sc, *e.a[2]);
        if (e.a[1]->ty != e.a[2]->ty) CHK_FAIL("?: of " + tyName(e.a[1]->ty) + " and " + tyName(e.a[2]->ty), e.line, e.col);
        e.ty = e.a[1]->ty;
    }

    // ---- calls: of Math, of the library, of the module's own functions
    void call(Fn& f, Scope& sc, Expr& e)
    {
        std::vector<Ty> ts;
        for (auto& x : e.a) {
            expr(f, sc, *x);
            ts.push_back(x->ty);
        }
        if (err.set()) return;
        const std::string& c = e.name;
        if (c.rfind("Math.", 0) == 0) {
            callMath(e, (int)ts.size());
            return;
        }
        if (const auto l = kLib.find(c); l != kLib.end()) {
            callLib(e, ts, l->second);
            return;
        }
        const int k = fnIndex(c);
        if (k < 0) CHK_FAIL(c + " is not a function here", e.line, e.col);
        if (fns[k].name == "field") CHK_FAIL("the field's own function cannot be called", e.line, e.col);
        typeFn(fns[k], ts, e.line, e.col);
        if (err.set()) return;
        e.fn = k;
        e.ty = fns[k].ret;
    }
    // (Math's: of n numbers)
    void callMath(Expr& e, int n)
    {
        const std::string& c = e.name;
        const auto m = kMath.find(c.substr(5));
        if (m == kMath.end()) CHK_FAIL(c + " is not in the field subset", e.line, e.col);
        if (m->second > 0 && n != m->second) CHK_FAIL(c + " takes " + std::to_string(m->second), e.line, e.col);
        if (m->second < 0 && n < 2) CHK_FAIL(c + " takes 2 or more here", e.line, e.col);
        for (auto& x : e.a) need(*x, NumT, c);
        e.ty = NumT;
    }
    // (the library's: ts its arguments' types)
    void callLib(Expr& e, const std::vector<Ty>& ts, const Lib& l)
    {
        const std::string& c = e.name;
        const int n = (int)ts.size();
        if (n < l.minArgs || n > l.maxArgs) CHK_FAIL(c + " takes " + std::to_string(l.minArgs) + " to " + std::to_string(l.maxArgs) + " arguments", e.line, e.col);
        if (oneOf(c, { "vec2", "vec3", "vec4" })) libVec(e, ts);
        else if (oneOf(c, { "add", "sub", "mul", "div", "dot" })) libArith(e, ts);
        else if (oneOf(c, { "length", "normalize", "fract" })) libOne(e, ts);
        else if (oneOf(c, { "mix", "clamp", "smoothstep" })) libBlend(e, ts);
        else {
            for (auto& x : e.a) need(*x, NumT, c);
            e.ty = NumT;
        }   // (the noises)
    }
    // (vec2, vec3, vec4: of numbers and vectors, their widths in all its own - or of one number)
    void libVec(Expr& e, const std::vector<Ty>& ts)
    {
        const std::string& c = e.name;
        const int w = c[3] - '0';
        int sum = 0;
        for (Ty t : ts) {
            if (t == BoolT) CHK_FAIL(c + " of a bool", e.line, e.col);
            sum += width(t);
        }
        if (!(sum == w || (ts.size() == 1 && ts[0] == NumT))) CHK_FAIL(c + " needs " + std::to_string(w) + " numbers in all", e.line, e.col);
        e.ty = (Ty)w;
    }
    // (add, sub, mul, div: of one type, or a vector and a number; dot: of two vectors of one size)
    void libArith(Expr& e, const std::vector<Ty>& ts)
    {
        const std::string& c = e.name;
        if (c == "dot") {
            if (ts[0] != ts[1] || ts[0] < V2 || ts[0] > V4) CHK_FAIL("dot of two vectors of one size", e.line, e.col);
            e.ty = NumT;
            return;
        }
        if (ts[0] == BoolT || ts[1] == BoolT) CHK_FAIL(c + " of a bool", e.line, e.col);
        if (ts[0] != ts[1] && ts[0] != NumT && ts[1] != NumT) CHK_FAIL(c + " of " + tyName(ts[0]) + " and " + tyName(ts[1]), e.line, e.col);
        e.ty = ts[0] == NumT ? ts[1] : ts[0];
    }
    // (length: a number; normalize, fract: of its argument's type)
    void libOne(Expr& e, const std::vector<Ty>& ts)
    {
        const std::string& c = e.name;
        if (ts[0] == BoolT) CHK_FAIL(c + " of a bool", e.line, e.col);
        e.ty = c == "length" ? NumT : ts[0];
    }
    // (mix, clamp: of their first argument's type; smoothstep: of its third's)
    void libBlend(Expr& e, const std::vector<Ty>& ts)
    {
        const std::string& c = e.name;
        if (c == "mix") {
            if (ts[0] != ts[1] || ts[0] == BoolT) CHK_FAIL("mix of two values of one type", e.line, e.col);
            need(*e.a[2], NumT, "mix's t");
            e.ty = ts[0];
        } else if (c == "clamp") {
            if (ts[0] == BoolT) CHK_FAIL("clamp of a bool", e.line, e.col);
            need(*e.a[1], NumT, "clamp's lo");
            need(*e.a[2], NumT, "clamp's hi");
            e.ty = ts[0];
        } else {
            need(*e.a[0], NumT, "smoothstep's lo");
            need(*e.a[1], NumT, "smoothstep's hi");
            if (ts[2] == BoolT) CHK_FAIL("smoothstep of a bool", e.line, e.col);
            e.ty = ts[2];
        }
    }
    // (is name, at the entry function's top, its own parameter k - not a local of that name)
    bool lookupIsParam(Scope& sc, const std::string& name, int k)
    {
        bool mut = false;
        return lookup(sc, name, mut) == k;
    }
};

// ---- the CPU's closures
struct Val { std::array<double, 4> c{}; };
struct Frame {
    std::vector<Val> slot;
    Val ret;
    const Point* p = nullptr;
    const std::vector<Param>* params = nullptr;
};
using EF = std::function<Val(Frame&)>;
using SF = std::function<int(Frame&)>;   // (0 on, 1 break, 2 continue, 3 return)
struct Cpu {
    const std::vector<Fn>& fns;
    std::vector<std::shared_ptr<SF>> bodies;
    explicit Cpu(const std::vector<Fn>& f) : fns(f)
    {
        for (size_t k = 0; k < f.size(); ++k) bodies.push_back(std::make_shared<SF>());
    }
    void build()
    {
        for (size_t k = 0; k < fns.size(); ++k)
            if (fns[k].typed) *bodies[k] = block(fns[k].body);
    }
    SF block(const std::vector<SP>& ss)
    {
        std::vector<SF> v;
        for (auto& s : ss) v.push_back(stmt(*s));
        return [v](Frame& fr) {
            for (auto& s : v) {
                const int r = s(fr);
                if (r) return r;
            }
            return 0;
        };
    }
    SF stmt(const Stmt& s)
    {
        switch (s.k) {
        case Stmt::Block: return block(s.body);
        case Stmt::Decl: {
            auto e = expr(*s.e);
            const int sl = s.slot;
            return [e, sl](Frame& fr) {
                fr.slot[sl] = e(fr);
                return 0;
            };
        }
        case Stmt::Assign: return assign(s);
        case Stmt::If: {
            auto c = expr(*s.e);
            auto t = block(s.body);
            SF o = s.other.empty() ? SF([](Frame&) { return 0; }) : block(s.other);
            return [c, t, o](Frame& fr) { return c(fr).c[0] != 0 ? t(fr) : o(fr); };
        }
        case Stmt::For: return forStmt(s);
        case Stmt::Return: {
            auto e = expr(*s.e);
            return [e](Frame& fr) {
                fr.ret = e(fr);
                return 3;
            };
        }
        case Stmt::Break: return [](Frame&) { return 1; };
        case Stmt::Continue: return [](Frame&) { return 2; };
        default: return [](Frame&) { return 0; };
        }
    }
    SF assign(const Stmt& s)
    {
        auto e = expr(*s.e);
        const int sl = s.slot, w = width(s.ty);
        const char op = s.op[0];
        return [e, sl, w, op](Frame& fr) {
            const Val v = e(fr);
            Val& d = fr.slot[sl];
            for (int q = 0; q < w; ++q) {
                if (op == '=') d.c[q] = v.c[q];
                else if (op == '+') d.c[q] += (w == 1 ? v.c[0] : v.c[q]);
                else if (op == '-') d.c[q] -= (w == 1 ? v.c[0] : v.c[q]);
                else if (op == '*') d.c[q] *= (w == 1 ? v.c[0] : v.c[q]);
                else d.c[q] /= (w == 1 ? v.c[0] : v.c[q]);
            }
            return 0;
        };
    }
    SF forStmt(const Stmt& s)
    {
        auto b = block(s.body);
        const int sl = s.slot;
        const double from = s.from, to = s.to, st = s.step;
        const bool inc = s.inclusive;
        return [b, sl, from, to, st, inc](Frame& fr) {
            for (double i = from; inc ? i <= to : i < to; i += st) {
                fr.slot[sl].c[0] = i;
                const int r = b(fr);
                if (r == 1) break;
                if (r == 3) return 3;
            }
            return 0;
        };
    }
    static Val num(double v)
    {
        Val r;
        r.c = { v, v, v, v };
        return r;
    }

    // ---- expressions
    EF expr(const Expr& e)
    {
        switch (e.k) {
        case Expr::Num: {
            const Val v = num(e.num);
            return [v](Frame&) { return v; };
        }
        case Expr::Var: {
            const int sl = e.slot;
            return [sl](Frame& fr) { return fr.slot[sl]; };
        }
        case Expr::Point:
            return [](Frame& fr) {
                Val v;
                v.c = { (*fr.p)[0], (*fr.p)[1], (*fr.p)[2], 0 };
                return v;
            };
        case Expr::Param: return param(e);
        case Expr::Member: return member(e);
        case Expr::Unary: return unary(e);
        case Expr::Binary: return binary(e);
        case Expr::Cond: {
            auto c = expr(*e.a[0]), t = expr(*e.a[1]), o = expr(*e.a[2]);
            return [c, t, o](Frame& fr) { return c(fr).c[0] != 0 ? t(fr) : o(fr); };
        }
        case Expr::Call: return call(e);
        default: return [](Frame&) { return Val{}; };
        }
    }
    static EF param(const Expr& e)
    {
        const std::string n = e.name;
        return [n](Frame& fr) {
            for (const Param& p : *fr.params)
                if (p.name == n) {
                    Val v;
                    v.c = p.value;
                    if (p.size == 1) v = num(p.value[0]);
                    return v;
                }
            return Val{};
        };
    }
    EF member(const Expr& e)
    {
        auto o = expr(*e.a[0]);
        std::array<int, 4> idx{};
        const int n = (int)e.name.size();
        for (int q = 0; q < n; ++q) {
            const char c = e.name[q];
            const size_t k = std::string("xyzw").find(c);
            idx[q] = k != std::string::npos ? (int)k : (int)std::string("rgba").find(c);
        }
        return [o, idx, n](Frame& fr) {
            const Val v = o(fr);
            Val r;
            for (int q = 0; q < n; ++q) r.c[q] = v.c[idx[q]];
            if (n == 1) r = num(r.c[0]);
            return r;
        };
    }
    EF unary(const Expr& e)
    {
        auto a = expr(*e.a[0]);
        const char op = e.name[0];
        return [a, op](Frame& fr) {
            const double v = a(fr).c[0];
            return num(op == '-' ? -v : op == '!' ? (v == 0 ? 1 : 0) : v);
        };
    }
    using Op2 = double (*)(double, double);
    EF binary(const Expr& e)
    {
        auto a = expr(*e.a[0]), b = expr(*e.a[1]);
        const std::string op = e.name;
        if (op == "&&") return [a, b](Frame& fr) { return num(a(fr).c[0] != 0 && b(fr).c[0] != 0); };
        if (op == "||") return [a, b](Frame& fr) { return num(a(fr).c[0] != 0 || b(fr).c[0] != 0); };
        const Op2 f = oneOf(op, { "+", "-", "*", "/", "%", "**" }) ? arith(op) : compare(op);
        return [a, b, f](Frame& fr) { return num(f(a(fr).c[0], b(fr).c[0])); };
    }
    // (+, -, *, /, %, **)
    static Op2 arith(const std::string& op)
    {
        if (op == "+") return [](double x, double y) { return x + y; };
        if (op == "-") return [](double x, double y) { return x - y; };
        if (op == "*") return [](double x, double y) { return x * y; };
        if (op == "/") return [](double x, double y) { return x / y; };
        if (op == "%") return [](double x, double y) { return std::fmod(x, y); };
        return [](double x, double y) { return std::pow(x, y); };
    }
    // (==, !=, <, >, <=, >=: 1 or 0)
    static Op2 compare(const std::string& op)
    {
        if (op == "==") return [](double x, double y) { return x == y ? 1.0 : 0.0; };
        if (op == "!=") return [](double x, double y) { return x != y ? 1.0 : 0.0; };
        if (op == "<") return [](double x, double y) { return x < y ? 1.0 : 0.0; };
        if (op == ">") return [](double x, double y) { return x > y ? 1.0 : 0.0; };
        if (op == "<=") return [](double x, double y) { return x <= y ? 1.0 : 0.0; };
        return [](double x, double y) { return x >= y ? 1.0 : 0.0; };
    }

    // ---- calls: of the module's own functions, of Math, of the library
    // (a library call's arguments: their closures and widths; its result's width)
    struct Args {
        std::vector<EF> a;
        std::vector<int> w;
        int out = 0;
    };
    EF call(const Expr& e)
    {
        Args k;
        for (auto& x : e.a) {
            k.a.push_back(expr(*x));
            k.w.push_back(width(x->ty));
        }
        const std::string& c = e.name;
        k.out = width(e.ty);
        if (e.fn >= 0) return callFn(e.fn, k.a);
        if (c.rfind("Math.", 0) == 0) return callMath(c.substr(5), k.a);
        if (oneOf(c, { "vec2", "vec3", "vec4" })) return vecCall(k);
        if (oneOf(c, { "add", "sub", "mul", "div" })) return arithCall(c[0], k);
        if (oneOf(c, { "dot", "length", "normalize" })) return measureCall(c, k);
        if (oneOf(c, { "fract", "mix", "clamp", "smoothstep" })) return blendCall(c, k.a);
        return noiseCall(c, k.a);
    }
    // (the module's function k: a frame of its own, its arguments its first slots)
    EF callFn(int k, const std::vector<EF>& a)
    {
        auto body = bodies[k];
        const int locals = fns[k].locals;
        return [a, body, locals](Frame& fr) {
            Frame g;
            g.p = fr.p;
            g.params = fr.params;
            g.slot.resize(locals);
            for (size_t q = 0; q < a.size(); ++q) g.slot[q] = a[q](fr);
            (*body)(g);
            return g.ret;
        };
    }
    // (Math's function m)
    static EF callMath(const std::string& m, const std::vector<EF>& a)
    {
        if (oneOf(m, { "min", "max", "hypot" })) return fold(m, a);
        if (m == "atan2") return [a](Frame& fr) { return num(std::atan2(a[0](fr).c[0], a[1](fr).c[0])); };
        if (m == "pow") return [a](Frame& fr) { return num(std::pow(a[0](fr).c[0], a[1](fr).c[0])); };
        static const std::unordered_map<std::string, double (*)(double)> f1 = {
            { "abs", [](double x) { return std::abs(x); } },          { "sign", [](double x) { return (double)((x > 0) - (x < 0)); } },
            { "floor", [](double x) { return std::floor(x); } },      { "ceil", [](double x) { return std::ceil(x); } },
            { "round", [](double x) { return std::floor(x + .5); } }, { "trunc", [](double x) { return std::trunc(x); } },
            { "sqrt", [](double x) { return std::sqrt(x); } },        { "cbrt", [](double x) { return std::cbrt(x); } },
            { "exp", [](double x) { return std::exp(x); } },          { "log", [](double x) { return std::log(x); } },
            { "log2", [](double x) { return std::log2(x); } },        { "log10", [](double x) { return std::log10(x); } },
            { "sin", [](double x) { return std::sin(x); } },          { "cos", [](double x) { return std::cos(x); } },
            { "tan", [](double x) { return std::tan(x); } },          { "asin", [](double x) { return std::asin(x); } },
            { "acos", [](double x) { return std::acos(x); } },        { "atan", [](double x) { return std::atan(x); } },
            { "sinh", [](double x) { return std::sinh(x); } },        { "cosh", [](double x) { return std::cosh(x); } },
            { "tanh", [](double x) { return std::tanh(x); } }
        };
        auto x = a[0];
        auto g = f1.at(m);
        return [x, g](Frame& fr) { return num(g(x(fr).c[0])); };
    }
    // (min, max, hypot: of any count)
    static EF fold(const std::string& m, const std::vector<EF>& a)
    {
        const int kind = m == "min" ? 0 : m == "max" ? 1 : 2;
        return [a, kind](Frame& fr) {
            double r = kind == 0 ? 1e300 : kind == 1 ? -1e300 : 0;
            for (auto& x : a) {
                const double v = x(fr).c[0];
                r = kind == 0 ? std::min(r, v) : kind == 1 ? std::max(r, v) : r + v * v;
            }
            return num(kind == 2 ? std::sqrt(r) : r);
        };
    }
    // (vec2, vec3, vec4: their arguments' channels in turn - or one number in each)
    static EF vecCall(const Args& args)
    {
        const auto& a = args.a;
        const auto& w = args.w;
        const int out = args.out;
        return [a, w, out](Frame& fr) {
            Val r;
            int at = 0;
            if (a.size() == 1 && w[0] == 1) {
                const double v = a[0](fr).c[0];
                for (int q = 0; q < out; ++q) r.c[q] = v;
                return r;
            }
            for (size_t k = 0; k < a.size(); ++k) {
                const Val v = a[k](fr);
                for (int q = 0; q < w[k]; ++q) r.c[at++] = v.c[q];
            }
            return r;
        };
    }
    // (add, sub, mul, div - op their first letter: channel by channel, a number in every channel)
    static EF arithCall(char op, const Args& args)
    {
        const auto& a = args.a;
        const int w0 = args.w[0], w1 = args.w[1], out = args.out;
        return [a, op, w0, w1, out](Frame& fr) {
            const Val x = a[0](fr), y = a[1](fr);
            Val r;
            for (int q = 0; q < 4; ++q) {
                const double u = x.c[w0 == 1 ? 0 : q], v = y.c[w1 == 1 ? 0 : q];
                r.c[q] = op == 'a' ? u + v : op == 's' ? u - v : op == 'm' ? u * v : u / v;
            }
            if (out == 1) r = num(r.c[0]);
            return r;
        };
    }
    // (dot, length, normalize: over their first argument's width)
    static EF measureCall(const std::string& c, const Args& args)
    {
        const auto& a = args.a;
        const int n = args.w[0];
        if (c == "dot")
            return [a, n](Frame& fr) {
                const Val x = a[0](fr), y = a[1](fr);
                double s = 0;
                for (int q = 0; q < n; ++q) s += x.c[q] * y.c[q];
                return num(s);
            };
        if (c == "length")
            return [a, n](Frame& fr) {
                const Val x = a[0](fr);
                double s = 0;
                for (int q = 0; q < n; ++q) s += x.c[q] * x.c[q];
                return num(std::sqrt(s));
            };
        return [a, n](Frame& fr) {
            Val x = a[0](fr);
            double s = 0;
            for (int q = 0; q < n; ++q) s += x.c[q] * x.c[q];
            s = std::sqrt(s);
            for (int q = 0; q < n; ++q) x.c[q] /= s;
            if (n == 1) x = num(x.c[0]);
            return x;
        };
    }
    // (f of each channel of x)
    static EF each(const EF& x, double (*f)(double))
    {
        return [x, f](Frame& fr) {
            Val v = x(fr);
            for (int q = 0; q < 4; ++q) v.c[q] = f(v.c[q]);
            return v;
        };
    }
    // (fract, mix, clamp, smoothstep: channel by channel)
    static EF blendCall(const std::string& c, const std::vector<EF>& a)
    {
        if (c == "fract") return each(a[0], [](double x) { return x - std::floor(x); });
        if (c == "mix")
            return [a](Frame& fr) {
                const Val x = a[0](fr), y = a[1](fr);
                const double t = a[2](fr).c[0];
                Val r;
                for (int q = 0; q < 4; ++q) r.c[q] = x.c[q] + (y.c[q] - x.c[q]) * t;
                return r;
            };
        if (c == "clamp")
            return [a](Frame& fr) {
                Val x = a[0](fr);
                const double lo = a[1](fr).c[0], hi = a[2](fr).c[0];
                for (double& v : x.c) v = std::min(std::max(v, lo), hi);
                return x;
            };
        return [a](Frame& fr) {
            const double lo = a[0](fr).c[0], hi = a[1](fr).c[0];
            Val x = a[2](fr);
            for (double& v : x.c) {
                const double t = std::min(std::max((v - lo) / (hi - lo), 0.0), 1.0);
                v = t * t * (3 - 2 * t);
            }
            return x;
        };
    }
    // (noise, fbm, turbulence, cellular: their omitted arguments the defaults)
    static EF noiseCall(const std::string& c, const std::vector<EF>& a)
    {
        if (c == "noise") return [a](Frame& fr) { return num(noise(a[0](fr).c[0], a[1](fr).c[0], a.size() > 2 ? a[2](fr).c[0] : 0)); };
        if (c == "fbm" || c == "turbulence") return octaves(a, c == "turbulence");
        if (c == "cellular")
            return [a](Frame& fr) {
                const int r = a.size() > 3 ? (int)a[3](fr).c[0] : 0;
                return num(cellular(a[0](fr).c[0], a[1](fr).c[0], a.size() > 2 ? a[2](fr).c[0] : 0, r == 1 ? Cell::F2 : r == 2 ? Cell::F2MinusF1 : Cell::F1));
            };
        return [](Frame&) { return Val{}; };
    }
    // (fbm, or turbulence when t)
    static EF octaves(const std::vector<EF>& a, bool t)
    {
        return [a, t](Frame& fr) {
            const double x = a[0](fr).c[0], y = a[1](fr).c[0], z = a.size() > 2 ? a[2](fr).c[0] : 0;
            const int o = a.size() > 3 ? (int)a[3](fr).c[0] : 5;
            const double l = a.size() > 4 ? a[4](fr).c[0] : 2, g = a.size() > 5 ? a[5](fr).c[0] : .5;
            return num(t ? turbulence(x, y, z, o, l, g) : fbm(x, y, z, o, l, g));
        };
    }
};

// ---- GLSL and WGSL
std::string lit(double v)
{
    char b[48];
    std::snprintf(b, sizeof b, "%.9g", v);
    std::string s = b;
    if (s.find_first_of(".eEn") == std::string::npos) s += ".0";
    return s;
}
struct Emit {
    const std::vector<Fn>& fns;
    bool wgsl;
    Emit(const std::vector<Fn>& f, bool w) : fns(f), wgsl(w) {}
    std::string ty(Ty t) const
    {
        if (t == BoolT) return "bool";
        if (t == NumT) return wgsl ? "f32" : "float";
        return wgsl ? "vec" + std::to_string((int)t) + "f" : "vec" + std::to_string((int)t);
    }
    std::string local(const Fn& f, int slot) const
    {
        return "l" + std::to_string(slot);
        (void)f;
    }
    std::string expr(const Fn& f, const Expr& e) const
    {
        switch (e.k) {
        case Expr::Num: return e.ty == BoolT ? (e.num != 0 ? "true" : "false") : lit(e.num);
        case Expr::Var: return local(f, e.slot);
        case Expr::Point: return "p";
        case Expr::Param: return "u.p_" + e.name;
        case Expr::Member: return member(f, e);
        case Expr::Unary: return e.name == "+" ? expr(f, *e.a[0]) : "(" + e.name + expr(f, *e.a[0]) + ")";
        case Expr::Binary: return binary(f, e);
        case Expr::Cond: return cond(f, e);
        case Expr::Call: return call(f, e);
        default: return "0.0";
        }
    }
    // (a swizzle: rgba as xyzw)
    std::string member(const Fn& f, const Expr& e) const
    {
        std::string s;
        for (char c : e.name) {
            const size_t k = std::string("rgba").find(c);
            s += k != std::string::npos ? "xyzw"[k] : c;
        }
        return "(" + expr(f, *e.a[0]) + ")." + s;
    }
    std::string binary(const Fn& f, const Expr& e) const
    {
        const std::string a = expr(f, *e.a[0]), b = expr(f, *e.a[1]);
        if (e.name == "**") return "pow(" + a + ", " + b + ")";
        if (e.name == "%") return wgsl ? "(" + a + " % " + b + ")" : "fields_rem(" + a + ", " + b + ")";   // (ECMAScript's remainder: truncated)
        return "(" + a + " " + e.name + " " + b + ")";
    }
    std::string cond(const Fn& f, const Expr& e) const
    { return wgsl ? "select(" + expr(f, *e.a[2]) + ", " + expr(f, *e.a[1]) + ", " + expr(f, *e.a[0]) + ")" : "(" + expr(f, *e.a[0]) + " ? " + expr(f, *e.a[1]) + " : " + expr(f, *e.a[2]) + ")"; }
    std::string args(const Fn& f, const Expr& e, size_t from = 0) const
    {
        std::string s;
        for (size_t k = from; k < e.a.size(); ++k) {
            if (k > from) s += ", ";
            s += expr(f, *e.a[k]);
        }
        return s;
    }
    std::string call(const Fn& f, const Expr& e) const
    {
        const std::string& c = e.name;
        if (e.fn >= 0) return "f_" + fns[e.fn].name + "(" + args(f, e) + ")";
        if (c.rfind("Math.", 0) == 0) return math(f, e, c.substr(5));
        if (oneOf(c, { "vec2", "vec3", "vec4" })) return (wgsl ? c + "f" : c) + "(" + args(f, e) + ")";
        if (oneOf(c, { "add", "sub", "mul", "div" })) {
            const char* op = c == "add" ? "+" : c == "sub" ? "-" : c == "mul" ? "*" : "/";
            return "(" + expr(f, *e.a[0]) + " " + op + " " + expr(f, *e.a[1]) + ")";
        }
        if (c == "mix") return "mix(" + args(f, e) + ")";
        if (oneOf(c, { "clamp", "smoothstep", "dot", "length", "normalize", "fract" })) return c + "(" + args(f, e) + ")";
        return noise(f, e);
    }
    // (Math's function m: as the shading language's, or in its terms)
    std::string math(const Fn& f, const Expr& e, const std::string& m) const
    {
        auto chain = [&](const char* fnn) {
            std::string s = expr(f, *e.a[0]);
            for (size_t k = 1; k < e.a.size(); ++k) s = std::string(fnn) + "(" + s + ", " + expr(f, *e.a[k]) + ")";
            return s;
        };
        if (m == "min" || m == "max") return chain(m.c_str());
        if (m == "hypot") {
            std::string s = "0.0";
            for (auto& x : e.a) s = "(" + s + " + " + expr(f, *x) + " * " + expr(f, *x) + ")";
            return "sqrt(" + s + ")";
        }
        if (m == "atan2") return wgsl ? "atan2(" + args(f, e) + ")" : "atan(" + args(f, e) + ")";
        if (m == "round") return "floor(" + expr(f, *e.a[0]) + " + 0.5)";
        if (m == "cbrt") {
            const std::string x = expr(f, *e.a[0]);
            return "(sign(" + x + ") * pow(abs(" + x + "), 1.0 / 3.0))";
        }
        if (m == "log10") return "(log(" + expr(f, *e.a[0]) + ") * 0.4342944819032518)";
        return m + "(" + args(f, e) + ")";
    }
    // (the noises: their omitted arguments the defaults)
    std::string noise(const Fn& f, const Expr& e) const
    {
        const std::string& c = e.name;
        std::vector<std::string> v;
        for (auto& x : e.a) v.push_back(expr(f, *x));
        if (v.size() < 3) v.push_back("0.0");
        if (c == "noise") return "noise(" + v[0] + ", " + v[1] + ", " + v[2] + ")";
        const std::string toInt = wgsl ? "i32" : "int";
        if (c == "cellular") return "cellular(" + v[0] + ", " + v[1] + ", " + v[2] + ", " + (v.size() > 3 ? toInt + "(" + v[3] + ")" : "0") + ")";
        while (v.size() < 6) v.push_back(v.size() == 3 ? "5.0" : v.size() == 4 ? "2.0" : "0.5");
        return c + "(" + v[0] + ", " + v[1] + ", " + v[2] + ", " + toInt + "(" + v[3] + "), " + v[4] + ", " + v[5] + ")";
    }
    void stmt(const Fn& f, const Stmt& s, std::string& o, const std::string& in) const
    {
        switch (s.k) {
        case Stmt::Block: block(f, s, o, in); break;
        case Stmt::Decl: o += in + (wgsl ? std::string(s.mut ? "var " : "let ") + local(f, s.slot) + ": " + ty(s.ty) : ty(s.ty) + " " + local(f, s.slot)) + " = " + expr(f, *s.e) + ";\n"; break;
        case Stmt::Assign: o += in + local(f, s.slot) + " " + s.op + " " + expr(f, *s.e) + ";\n"; break;
        case Stmt::If: ifStmt(f, s, o, in); break;
        case Stmt::For: forStmt(f, s, o, in); break;
        case Stmt::Return: o += in + "return " + expr(f, *s.e) + ";\n"; break;
        case Stmt::Break: o += in + "break;\n"; break;
        case Stmt::Continue: o += in + "continue;\n"; break;
        default: break;
        }
    }
    // (statements a level in)
    void nested(const Fn& f, const std::vector<SP>& ss, std::string& o, const std::string& in) const
    {
        for (auto& b : ss) stmt(f, *b, o, in + "    ");
    }
    void block(const Fn& f, const Stmt& s, std::string& o, const std::string& in) const
    {
        if (!s.scoped) {
            for (auto& b : s.body) stmt(f, *b, o, in);
            return;
        }   // (several bindings: in this scope)
        o += in + "{\n";
        nested(f, s.body, o, in);
        o += in + "}\n";
    }
    void ifStmt(const Fn& f, const Stmt& s, std::string& o, const std::string& in) const
    {
        o += in + "if (" + expr(f, *s.e) + ") {\n";
        nested(f, s.body, o, in);
        o += in + "}";
        if (!s.other.empty()) {
            o += " else {\n";
            nested(f, s.other, o, in);
            o += in + "}";
        }
        o += "\n";
    }
    void forStmt(const Fn& f, const Stmt& s, std::string& o, const std::string& in) const
    {
        const std::string v = local(f, s.slot), cmp = s.inclusive ? " <= " : " < ";
        o += in + (wgsl ? "for (var " + v + ": f32 = " : "for (float " + v + " = ") + lit(s.from) + "; " + v + cmp + lit(s.to) + "; " + v + " += " + lit(s.step) + ") {\n";
        nested(f, s.body, o, in);
        o += in + "}\n";
    }
    std::string fn(const Fn& f, int entry) const
    {
        std::string o, sig;
        if ((int)(&f - &fns[0]) == entry) {   // (the field: its point p; its parameters u - as globals the uniform block gives)
            sig = wgsl ? "fn field_value(p: vec3f) -> " + ty(f.ret) : ty(f.ret) + " field_value(vec3 p)";
            o += sig + " {\n";
            for (size_t k = 0; k < f.params.size(); ++k) (void)k;   // (p and u are not locals)
        } else {
            sig = wgsl ? "fn f_" + f.name + "(" : ty(f.ret) + " f_" + f.name + "(";
            for (size_t k = 0; k < f.params.size(); ++k) {
                if (k) sig += ", ";
                sig += wgsl ? local(f, (int)k) + ": " + ty(f.ptys[k]) : ty(f.ptys[k]) + " " + local(f, (int)k);
            }
            sig += wgsl ? ") -> " + ty(f.ret) : ")";
            o += sig + " {\n";
        }
        for (auto& s : f.body) stmt(f, *s, o, "    ");
        o += "}\n";
        return o;
    }
};

// ---- compiling
// (the parameters: a number, 2 to 4 numbers, or a colour each, into out - false at the first that is none, its error out's)
bool readParams(const nlohmann::json& params, Compiled& out)
{
    if (params.is_object())
        for (const auto& [k, v] : params.items()) {
            Param p;
            p.name = k;
            if (v.is_number()) {
                p.size = 1;
                p.value = { v.get<double>(), v.get<double>(), v.get<double>(), v.get<double>() };
            } else if (v.is_array() && v.size() >= 2 && v.size() <= 4) {
                p.size = (int)v.size();
                for (size_t q = 0; q < v.size(); ++q) p.value[q] = v[q].get<double>();
            } else if (v.is_string() && parseColour(v.get<std::string>(), p.value)) p.size = 4;
            else {
                out.error.at("parameter " + k + ": a number, 2 to 4 numbers, or a colour", 1, 1);
                return false;
            }
            out.params.push_back(p);
        }
    return true;
}
// (GLSL, or WGSL when w: the helpers first, each once typed; then the field's value; then "field", its colour)
void emitShader(const std::vector<Fn>& fns, int entry, bool w, Compiled& out)
{
    const Fn& main = fns[entry];
    Emit em(fns, w);
    std::string s;
    for (size_t k = 0; k < fns.size(); ++k)
        if ((int)k != entry && fns[k].typed) s += em.fn(fns[k], entry);
    s += em.fn(main, entry);
    const std::string r = main.ret == NumT ? (w ? "vec4f(v, v, v, 1.0)" : "vec4(v, v, v, 1.0)") : main.ret == V3 ? (w ? "vec4f(v, 1.0)" : "vec4(v, 1.0)") : "v";
    s += w ? "fn field(p: vec3f) -> vec4f { let v = field_value(p); return " + r + "; }\n" : "vec4 field(vec3 p) { " + em.ty(main.ret) + " v = field_value(p); return " + r + "; }\n";
    std::string block;
    for (const Param& p : out.params) block += w ? "    p_" + p.name + ": " + em.ty((Ty)p.size) + ",\n" : "    " + em.ty((Ty)p.size) + " p_" + p.name + ";\n";
    if (w) {
        out.wgsl = s;
        out.wgslParams = block;
    } else {
        out.glsl = "float fields_rem(float a, float b) { return a - b * trunc(a / b); }\n" + s;
        out.glslParams = block;
    }
}
// (the CPU's: the entry function's closures, at a point)
struct CodeField : Field {
    std::shared_ptr<Cpu> cpu;
    std::vector<Fn> fns;
    std::vector<Param> params;
    int entry = 0, locals = 0;
    Ty ret = NumT;
    Value at(const Point& p) const override
    {
        Frame fr;
        fr.p = &p;
        fr.params = &params;
        fr.slot.resize(locals);
        (*cpu->bodies[entry])(fr);
        Value v;
        v.colour = ret != NumT;
        v.c = fr.ret.c;
        if (ret == V3) v.c[3] = 1;
        if (ret == NumT) v = Value::number(fr.ret.c[0]);
        return v;
    }
};
// (the CPU's closures of the typed functions - the functions kept with them)
FieldPtr codeField(std::vector<Fn>& fns, int entry, const std::vector<Param>& params)
{
    auto cpu = std::make_shared<Cpu>(fns);
    cpu->build();
    auto cf = std::make_shared<CodeField>();
    cf->cpu = std::move(cpu);
    cf->params = params;
    cf->entry = entry;
    cf->locals = fns[entry].locals;
    cf->ret = fns[entry].ret;
    // (the closures refer to the functions' nodes: kept with them)
    cf->fns = std::move(fns);
    return cf;
}

}   // namespace

Compiled compileJs(const std::string& source, const nlohmann::json& params)
{
    Compiled out;
    if (!readParams(params, out)) return out;
    Parser ps;
    ps.err = &out.error;
    ps.t = lex(source, out.error);
    if (out.error.set()) return out;
    int entry = -1;
    std::vector<Fn> fns = ps.module(entry);
    if (out.error.set()) return out;
    Fn& main = fns[entry];
    if (main.params.size() > 2) {
        out.error.at("the field takes the point and the parameters: (p, u)", main.line, main.col);
        return out;
    }
    Checker ck(fns, out.params, out.error);
    if (!ck.typeEntry(main)) return out;
    out.colour = main.ret != NumT;
    for (bool w : { false, true }) emitShader(fns, entry, w, out);
    out.cpu = codeField(fns, entry, out.params);
    return out;
}

void addCode(Registry& r)
{
    r.add("code", [](const nlohmann::json& d, const Registry&) -> FieldPtr {
        const std::string lang = d.value("lang", "js");
        if (lang != "js") FIELDS_THROW(std::runtime_error("code: lang " + lang + " runs on the GPU only (its shader); here: js"));
        Compiled k = compileJs(d.value("source", ""), d.value("params", nlohmann::json::object()));
        if (k.error.set()) FIELDS_THROW(CodeError(k.error.what, k.error.line, k.error.column));
        return k.cpu;
    });
}

}
