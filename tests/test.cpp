#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace df::datalog {

template <class T, std::size_t N>
using Row = std::array<T, N>;

template <class T>
struct Rel {
    std::vector<std::vector<T>> rows;

    Rel(std::initializer_list<std::initializer_list<T>> init) {
        rows.reserve(init.size());
        for (auto r : init) rows.emplace_back(r);
    }

    template <std::size_t N>
    operator std::vector<Row<T, N>>() const {
        std::vector<Row<T, N>> out;
        out.reserve(rows.size());
        for (const auto& r : rows) {
            assert(r.size() == N);
            Row<T, N> arr{};
            for (std::size_t i = 0; i < N; ++i) arr[i] = r[i];
            out.push_back(arr);
        }
        return out;
    }

    template <std::size_t N>
    friend bool operator==(const std::vector<Row<T, N>>& lhs, const Rel& rhs) {
        return lhs == static_cast<std::vector<Row<T, N>>>(rhs);
    }

    template <std::size_t N>
    friend bool operator==(const Rel& lhs, const std::vector<Row<T, N>>& rhs) {
        return static_cast<std::vector<Row<T, N>>>(lhs) == rhs;
    }
};

template <class T>
Rel<T> rel(std::initializer_list<std::initializer_list<T>> init) {
    return Rel<T>(init);
}

template <class V>
auto sorted(V v) {
    std::sort(v.begin(), v.end());
    return v;
}

struct Var {
    int id;
};

template <std::size_t N>
struct VarsPack {
    std::array<Var, N> vars;

    constexpr VarsPack() : vars{} {
        for (std::size_t i = 0; i < N; ++i) {
            vars[i] = Var{static_cast<int>(i)};
        }
    }

    template <std::size_t I>
    constexpr const Var& get() const noexcept {
        return vars[I];
    }
};

template <std::size_t N>
inline constexpr VarsPack<N> VarsV{};

} // namespace df::datalog

namespace std {

template <std::size_t N>
struct tuple_size<df::datalog::VarsPack<N>> : integral_constant<size_t, N> {};

template <std::size_t I, std::size_t N>
struct tuple_element<I, df::datalog::VarsPack<N>> {
    using type = df::datalog::Var;
};

} // namespace std

namespace df::datalog {

template <class T>
using Term = std::variant<Var, T>;

template <class T>
using Env = std::unordered_map<int, T>;

enum class OpKind { Eq, Ne, In, NotIn, NeVar };

template <class T>
struct BinOp {
    OpKind kind;
    Var lhs;
    std::vector<T> set;
    Var rhs_var{-1};

    bool check(const Env<T>& env) const {
        auto it_l = env.find(lhs.id);
        if (it_l == env.end()) return false;
        const T& a = it_l->second;
        switch (kind) {
            case OpKind::Eq:
                return !set.empty() && a == set[0];
            case OpKind::Ne:
                return !set.empty() && a != set[0];
            case OpKind::In:
                return std::find(set.begin(), set.end(), a) != set.end();
            case OpKind::NotIn:
                return std::find(set.begin(), set.end(), a) == set.end();
            case OpKind::NeVar: {
                auto it_r = env.find(rhs_var.id);
                return it_r != env.end() && a != it_r->second;
            }
        }
        return false;
    }
};

template <class T>
struct EqOp : BinOp<T> {
    EqOp(Var x, T c) : BinOp<T>{OpKind::Eq, x, {std::move(c)}, Var{-1}} {}
};

template <class T>
struct NeOp : BinOp<T> {
    NeOp(Var x, T c) : BinOp<T>{OpKind::Ne, x, {std::move(c)}, Var{-1}} {}
};

template <class T>
struct InOp : BinOp<T> {
    InOp(Var x, std::initializer_list<T> vals)
        : BinOp<T>{OpKind::In, x, std::vector<T>(vals), Var{-1}} {}
};

template <class T>
struct NotInOp : BinOp<T> {
    NotInOp(Var x, std::initializer_list<T> vals)
        : BinOp<T>{OpKind::NotIn, x, std::vector<T>(vals), Var{-1}} {}
};

template <class T>
struct NeVarOp : BinOp<T> {
    NeVarOp(Var x, Var y) : BinOp<T>{OpKind::NeVar, x, {}, y} {}
};

template <class T>
struct LambdaGuard {
    Var var;
    std::function<bool(const T&)> pred;

    bool check(const Env<T>& env) const {
        auto it = env.find(var.id);
        return it != env.end() && pred(it->second);
    }
};

template <class T, class PredFn>
LambdaGuard<T> where_var(Var v, PredFn fn) {
    return {v, std::function<bool(const T&)>(std::move(fn))};
}

template <class T>
struct PredView {
    void* obj = nullptr;
    void (*for_each_row)(void*, const std::function<void(const T*, std::size_t)>&) = nullptr;
    bool (*add_row)(void*, const T*, std::size_t) = nullptr;
};

template <class T>
struct AtomSpec {
    PredView<T> view;
    std::vector<Term<T>> terms;
};

template <class T>
struct PosAtom {
    AtomSpec<T> spec;
};

template <class T>
struct NegAtom {
    AtomSpec<T> spec;
};

template <class T>
using BodyItem = std::variant<PosAtom<T>, NegAtom<T>, BinOp<T>, LambdaGuard<T>>;

template <class T>
struct Rule {
    AtomSpec<T> head;
    std::vector<BodyItem<T>> body;
};

template <class T>
bool match_terms(const std::vector<Term<T>>& terms, const T* row, std::size_t n, Env<T>& env) {
    if (terms.size() != n) return false;
    for (std::size_t c = 0; c < n; ++c) {
        if (auto* v = std::get_if<Var>(&terms[c])) {
            auto [it, ins] = env.emplace(v->id, row[c]);
            if (!ins && it->second != row[c]) return false;
        } else if (std::get<T>(terms[c]) != row[c]) {
            return false;
        }
    }
    return true;
}

template <class T>
bool eval_rule(const Rule<T>& rule) {
    bool added = false;

    auto step = [&](auto& self, std::size_t i, Env<T>& env) -> void {
        if (i == rule.body.size()) {
            std::vector<T> out;
            out.reserve(rule.head.terms.size());
            for (const auto& term : rule.head.terms) {
                if (auto* v = std::get_if<Var>(&term)) {
                    auto it = env.find(v->id);
                    if (it == env.end()) return;
                    out.push_back(it->second);
                } else {
                    out.push_back(std::get<T>(term));
                }
            }
            if (rule.head.view.add_row(rule.head.view.obj, out.data(), out.size())) {
                added = true;
            }
            return;
        }

        std::visit(
            [&](const auto& item) {
                using Item = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<Item, PosAtom<T>>) {
                    item.spec.view.for_each_row(item.spec.view.obj, [&](const T* row, std::size_t n) {
                        Env<T> next = env;
                        if (match_terms(item.spec.terms, row, n, next)) {
                            self(self, i + 1, next);
                        }
                    });
                } else if constexpr (std::is_same_v<Item, NegAtom<T>>) {
                    bool matched = false;
                    item.spec.view.for_each_row(item.spec.view.obj, [&](const T* row, std::size_t n) {
                        if (matched) return;
                        Env<T> tmp = env;
                        if (match_terms(item.spec.terms, row, n, tmp)) {
                            matched = true;
                        }
                    });
                    if (!matched) {
                        self(self, i + 1, env);
                    }
                } else {
                    if (item.check(env)) {
                        self(self, i + 1, env);
                    }
                }
            },
            rule.body[i]);
    };

    Env<T> root;
    step(step, 0, root);
    return added;
}

template <class T>
struct Datalog {
    std::vector<Rule<T>> rules;

    void add_rule(Rule<T> r) {
        rules.push_back(std::move(r));
    }

    void solve() {
        for (bool ch = true; ch;) {
            ch = false;
            for (const auto& r : rules) ch |= eval_rule(r);
        }
    }
};

template <class T, std::size_t N>
struct Atom;

template <class T, std::size_t N>
struct Predicate {
    Datalog<T>& dl;
    std::set<Row<T, N>> rows;

    explicit Predicate(Datalog<T>& d) : dl(d) {}

    void insert(const std::vector<Row<T, N>>& v) {
        rows.insert(v.begin(), v.end());
    }

    bool add(const Row<T, N>& r) {
        return rows.insert(r).second;
    }

    std::vector<Row<T, N>> extract() const {
        return {rows.begin(), rows.end()};
    }

    PredView<T> view() {
        return PredView<T>{
            this,
            [](void* obj, const std::function<void(const T*, std::size_t)>& fn) {
                auto* self = static_cast<Predicate*>(obj);
                for (const auto& r : self->rows) fn(r.data(), N);
            },
            [](void* obj, const T* data, std::size_t n) -> bool {
                if (n != N) return false;
                auto* self = static_cast<Predicate*>(obj);
                Row<T, N> arr{};
                for (std::size_t k = 0; k < N; ++k) arr[k] = data[k];
                return self->add(arr);
            }};
    }

    template <class... Args>
    Atom<T, N> operator()(Args... args) {
        static_assert(sizeof...(Args) == N);
        return {*this, {Term<T>(args)...}, false};
    }
};

template <class T, class Next>
void append_body_item(std::vector<BodyItem<T>>& body, Next next) {
    if constexpr (requires { next.pred; next.terms; next.neg; }) {
        AtomSpec<T> spec{next.pred.view(), std::vector<Term<T>>(next.terms.begin(), next.terms.end())};
        if (next.neg) {
            body.push_back(NegAtom<T>{std::move(spec)});
        } else {
            body.push_back(PosAtom<T>{std::move(spec)});
        }
    } else if constexpr (std::is_same_v<std::decay_t<Next>, PosAtom<T>> ||
                         std::is_same_v<std::decay_t<Next>, NegAtom<T>> ||
                         std::is_same_v<std::decay_t<Next>, BinOp<T>> ||
                         std::is_same_v<std::decay_t<Next>, LambdaGuard<T>>) {
        body.push_back(std::move(next));
    } else {
        body.push_back(BodyItem<T>(std::move(next)));
    }
}

template <class T, class Next>
Rule<T> operator,(Rule<T> r, Next next) {
    append_body_item<T>(r.body, std::move(next));
    return r;
}

template <class T, std::size_t N>
struct Atom {
    static constexpr std::size_t arity = N;
    Predicate<T, N>& pred;
    std::array<Term<T>, N> terms;
    bool neg = false;

    Atom operator!() const { return {pred, terms, !neg}; }

    template <class First>
    Rule<T> operator<=(First first) {
        Rule<T> r{AtomSpec<T>{pred.view(), std::vector<Term<T>>(terms.begin(), terms.end())}, {}};
        append_body_item<T>(r.body, std::move(first));
        return r;
    }
};

} // namespace df::datalog

#define DT_DL_NARG(...) DT_DL_NARG_IMPL(__VA_ARGS__, DT_DL_RSEQ_N())
#define DT_DL_NARG_IMPL(...) DT_DL_ARG_N(__VA_ARGS__)
#define DT_DL_ARG_N(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13,    \
                    _14, _15, _16, N, ...)                                     \
    N
#define DT_DL_RSEQ_N() 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0

#define DL_VARS(...)                                                           \
    auto const &[__VA_ARGS__] = ::df::datalog::VarsV<DT_DL_NARG(__VA_ARGS__)>

#define DT_DL_UNPAREN(...) __VA_ARGS__
#define DT_DL_DECLARE_VARS(...)                                                \
    auto const &[__VA_ARGS__] =                                                \
        ::df::datalog::VarsV<DT_DL_NARG(__VA_ARGS__)>

#define RULE(dl, ...) (dl).add_rule((__VA_ARGS__))

#define DL_RULE(dl, vars, ...)                                                 \
    do {                                                                       \
        DT_DL_DECLARE_VARS(DT_DL_UNPAREN vars);                                \
        (dl).add_rule((__VA_ARGS__));                                          \
    } while (false)

struct Interner {
    std::vector<std::string> table;

    int intern(std::string s) {
        for (int i = 0; i < static_cast<int>(table.size()); ++i) {
            if (table[i] == s) return i;
        }
        table.push_back(std::move(s));
        return static_cast<int>(table.size()) - 1;
    }

    std::string_view lookup(int sym) const {
        return table.at(static_cast<std::size_t>(sym));
    }
};

int main() {
    using namespace df::datalog;
    using Sym = int;

    {
        Datalog<int> dl;
        Predicate<int, 2> edge(dl);
        Predicate<int, 3> tri(dl);

        edge.insert(rel<int>({{1, 2}, {2, 3}, {3, 1}, {2, 4}, {4, 5}, {5, 2}}));

        DL_RULE(dl, (x, y, z), tri(x, y, z) <= edge(x, y), edge(y, z), edge(z, x));
        dl.solve();

        std::vector<std::array<int, 3>> expected{
            {1, 2, 3}, {2, 3, 1}, {2, 4, 5}, {3, 1, 2}, {4, 5, 2}, {5, 2, 4}};
        assert(sorted(tri.extract()) == expected);
    }

    {
        Interner interner;
        const Sym sys_sym = interner.intern("system");
        const Sym user_sym = interner.intern("user");
        const Sym role_owner = interner.intern("owner");
        const Sym role_borrow = interner.intern("borrow");
        const Sym role_mut_borrow = interner.intern("mut_borrow");
        const Sym idx_0 = interner.intern("0");
        const Sym idx_len = interner.intern("len");

        auto is_dynamic_index = [&interner](Sym index) {
            const std::string text(interner.lookup(index));
            return text.empty() ||
                   std::any_of(text.begin(), text.end(), [](unsigned char c) {
                       return std::isdigit(c) == 0;
                   });
        };

        Datalog<Sym> dl;
        Predicate<Sym, 2> decl_prov(dl);
        Predicate<Sym, 1> user_decl(dl);
        Predicate<Sym, 2> ptr_role(dl);
        Predicate<Sym, 1> safe_owner(dl);
        Predicate<Sym, 2> pair_role(dl);
        Predicate<Sym, 1> diff_pair(dl);
        Predicate<Sym, 2> access_idx(dl);
        Predicate<Sym, 1> dyn_access(dl);

        decl_prov.insert(rel<Sym>({{10, user_sym}, {20, sys_sym}, {30, user_sym}}));
        ptr_role.insert(rel<Sym>({{10, role_owner}, {20, role_owner}, {30, role_borrow}, {30, role_mut_borrow}}));
        pair_role.insert(rel<Sym>({{10, role_owner}, {10, role_borrow}, {20, role_owner}}));
        access_idx.insert(rel<Sym>({{10, idx_0}, {30, idx_len}}));

        {
            DL_VARS(e, p);
            RULE(dl, user_decl(e) <= decl_prov(e, p), NeOp<Sym>(p, sys_sym));
        }

        DL_RULE(dl, (e, r),
                safe_owner(e) <= user_decl(e), ptr_role(e, r),
                InOp<Sym>(r, {role_owner, role_borrow}),
                NotInOp<Sym>(r, {role_mut_borrow}),
                !pair_role(e, role_borrow));

        DL_RULE(dl, (e, r1, r2),
                diff_pair(e) <= pair_role(e, r1), pair_role(e, r2), NeVarOp<Sym>(r1, r2));

        DL_RULE(dl, (e, ix),
                dyn_access(e) <= access_idx(e, ix), where_var<Sym>(ix, is_dynamic_index));

        dl.solve();

        assert(sorted(user_decl.extract()) == rel<Sym>({{10}, {30}}));
        assert(sorted(safe_owner.extract()) == rel<Sym>({{30}}));
        assert(sorted(diff_pair.extract()) == rel<Sym>({{10}}));
        assert(sorted(dyn_access.extract()) == rel<Sym>({{30}}));
    }

    {
        Datalog<int> dl;
        Predicate<int, 3> link(dl);
        Predicate<int, 2> self_tagged(dl);
        Predicate<int, 2> two_hop(dl);

        const int k_loop = 1;
        const int k_step = 2;
        const int hub = 20;

        link.insert(rel<int>({
            {10, k_loop, 10},
            {10, k_loop, 99},
            {10, k_step, hub},
            {hub, k_step, 30},
            {10, k_step, 40},
            {40, k_step, 50},
        }));

        DL_RULE(dl, (x, k), self_tagged(x, k) <= link(x, k, x));
        DL_RULE(dl, (x, k1, k2, y), two_hop(x, y) <= link(x, k1, hub), link(hub, k2, y));

        dl.solve();

        assert(sorted(self_tagged.extract()) == rel<int>({{10, k_loop}}));
        assert(sorted(two_hop.extract()) == rel<int>({{10, 30}}));
    }

    std::cout << "All assertions passed.\n";
    return 0;
}