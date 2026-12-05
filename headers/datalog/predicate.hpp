#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "dartfrog/relation.hpp"
#include "datalog/var.hpp"

namespace df::datalog {

class Datalog;
template <typename V, std::size_t N> struct Predicate;

struct VarRef {
    int id;
};

template <class T> using Term = std::variant<VarRef, T>;
template <class T> using Env = std::vector<std::optional<T>>;
template <class T>
using RowCallback = std::function<void(const T *, std::size_t)>;

enum class OpKind { Eq, Ne, In, NotIn, NeVar };

template <class T> struct BinOp {
    OpKind kind;
    int lhs;
    std::vector<T> set;
    int rhs_var = -1;

    bool check(const Env<T> &env) const {
        if (lhs < 0 || static_cast<std::size_t>(lhs) >= env.size() ||
            !env[lhs])
            return false;
        const T &a = *env[lhs];
        switch (kind) {
        case OpKind::Eq:
            return !set.empty() && a == set[0];
        case OpKind::Ne:
            return !set.empty() && a != set[0];
        case OpKind::In:
            return std::find(set.begin(), set.end(), a) != set.end();
        case OpKind::NotIn:
            return std::find(set.begin(), set.end(), a) == set.end();
        case OpKind::NeVar:
            if (rhs_var < 0 || static_cast<std::size_t>(rhs_var) >= env.size() ||
                !env[rhs_var])
                return false;
            return a != *env[rhs_var];
        }
        return false;
    }
};

template <class V> constexpr int var_id(const V &v) {
    if constexpr (IsVarV<std::remove_cvref_t<V>>)
        return VarIdV<std::remove_cvref_t<V>>;
    else
        return v.id;
}

template <class T> struct EqOp : BinOp<T> {
    template <class V>
    EqOp(V x, T c) : BinOp<T>{OpKind::Eq, var_id(x), {std::move(c)}, -1} {}
};

template <class T> struct NeOp : BinOp<T> {
    template <class V>
    NeOp(V x, T c) : BinOp<T>{OpKind::Ne, var_id(x), {std::move(c)}, -1} {}
};

template <class T> struct InOp : BinOp<T> {
    template <class V>
    InOp(V x, std::initializer_list<T> vals)
        : BinOp<T>{OpKind::In, var_id(x), std::vector<T>(vals), -1} {}
};

template <class T> struct NotInOp : BinOp<T> {
    template <class V>
    NotInOp(V x, std::initializer_list<T> vals)
        : BinOp<T>{OpKind::NotIn, var_id(x), std::vector<T>(vals), -1} {}
};

template <class T> struct NeVarOp : BinOp<T> {
    template <class V, class W>
    NeVarOp(V x, W y)
        : BinOp<T>{OpKind::NeVar, var_id(x), {}, var_id(y)} {}
};

template <class T> struct LambdaGuard {
    int var;
    std::function<bool(const T &)> pred;

    bool check(const Env<T> &env) const {
        if (var < 0 || static_cast<std::size_t>(var) >= env.size() || !env[var])
            return false;
        return pred(*env[var]);
    }
};

template <class T, class V, class PredFn>
LambdaGuard<T> where_var(const V &v, PredFn fn) {
    return {var_id(v), std::function<bool(const T &)>(std::move(fn))};
}

template <class T> struct ExprGuard {
    std::vector<int> ids;
    std::function<bool(const Env<T> &)> pred;

    bool check(const Env<T> &env) const {
        for (int id : ids)
            if (id < 0 || static_cast<std::size_t>(id) >= env.size() || !env[id])
                return false;
        return pred(env);
    }
};

template <class Func, int... VarIds> struct ExpressionFilter {
    Func func;
};

template <class Func, int OutVarIdT, int ValueVarIdT, int... GroupVarIdsT>
struct AggregateFilter {
    Func func;
    static constexpr int OutVarId = OutVarIdT;
    static constexpr int ValueVarId = ValueVarIdT;
};

template <class Func, int OutVarIdT, int... GroupVarIdsT>
struct AggregateRowsFilter {
    Func func;
    static constexpr int OutVarId = OutVarIdT;
    static constexpr int ValueVarId = -1;
};

template <class T> struct IsExpressionFilter : std::false_type {};
template <class Func, int... Ids>
struct IsExpressionFilter<ExpressionFilter<Func, Ids...>> : std::true_type {};

template <class T> struct IsAggregateFilter : std::false_type {};
template <class Func, int Out, int Value, int... Groups>
struct IsAggregateFilter<AggregateFilter<Func, Out, Value, Groups...>>
    : std::true_type {};
template <class Func, int Out, int... Groups>
struct IsAggregateFilter<AggregateRowsFilter<Func, Out, Groups...>>
    : std::true_type {};

template <auto... Vars, class Func>
    requires(IsVarV<std::remove_cvref_t<decltype(Vars)>> && ...)
auto where(Func &&f) {
    using F = std::remove_cvref_t<Func>;
    return ExpressionFilter<F, VarIdV<std::remove_cvref_t<decltype(Vars)>>...>{
        std::forward<Func>(f)};
}

template <auto OutVar, auto ValueVar, auto... GroupVars, class Func>
    requires(IsVarV<std::remove_cvref_t<decltype(OutVar)>> &&
             IsVarV<std::remove_cvref_t<decltype(ValueVar)>> &&
             (IsVarV<std::remove_cvref_t<decltype(GroupVars)>> && ...))
auto group_by(Func &&func) {
    using F = std::remove_cvref_t<Func>;
    return AggregateFilter<F, VarIdV<std::remove_cvref_t<decltype(OutVar)>>,
                           VarIdV<std::remove_cvref_t<decltype(ValueVar)>>,
                           VarIdV<std::remove_cvref_t<decltype(GroupVars)>>...>{
        std::forward<Func>(func)};
}

template <auto OutVar, auto... GroupVars, class Func>
    requires(IsVarV<std::remove_cvref_t<decltype(OutVar)>> &&
             (IsVarV<std::remove_cvref_t<decltype(GroupVars)>> && ...))
auto group_by_rows(Func &&func) {
    using F = std::remove_cvref_t<Func>;
    return AggregateRowsFilter<
        F, VarIdV<std::remove_cvref_t<decltype(OutVar)>>,
        VarIdV<std::remove_cvref_t<decltype(GroupVars)>>...>{
        std::forward<Func>(func)};
}

enum class Cmp { Lt, Le, Gt, Ge, Ne, Eq };

struct CompareItem {
    Cmp op;
    int a;
    int b;

    template <class T> bool check(const Env<T> &env) const {
        if (a < 0 || b < 0 || static_cast<std::size_t>(a) >= env.size() ||
            static_cast<std::size_t>(b) >= env.size() || !env[a] || !env[b])
            return false;
        const T &x = *env[a];
        const T &y = *env[b];
        switch (op) {
        case Cmp::Lt:
            return x < y;
        case Cmp::Le:
            return x <= y;
        case Cmp::Gt:
            return x > y;
        case Cmp::Ge:
            return x >= y;
        case Cmp::Ne:
            return x != y;
        case Cmp::Eq:
            return x == y;
        }
        return false;
    }
};

template <int A, int B> auto operator<(Var<A>, Var<B>) {
    return CompareItem{Cmp::Lt, A, B};
}
template <int A, int B> auto operator>(Var<A>, Var<B>) {
    return CompareItem{Cmp::Gt, A, B};
}
template <int A, int B> auto operator<=(Var<A>, Var<B>) {
    return CompareItem{Cmp::Le, A, B};
}
template <int A, int B> auto operator>=(Var<A>, Var<B>) {
    return CompareItem{Cmp::Ge, A, B};
}
template <int A, int B> auto operator!=(Var<A>, Var<B>) {
    return CompareItem{Cmp::Ne, A, B};
}
template <int A, int B> auto operator==(Var<A>, Var<B>) {
    return CompareItem{Cmp::Eq, A, B};
}

template <class T> struct PredView {
    void *obj = nullptr;
    std::size_t arity = 0;
    void (*for_each_row)(void *, const RowCallback<T> &) = nullptr;
    bool (*add_row)(void *, const T *, std::size_t) = nullptr;
    void (*for_each_matching)(void *, const int *, std::size_t, const T *,
                              const RowCallback<T> &) = nullptr;
    bool (*flush)(void *) = nullptr;
};

template <class T> struct AtomSpec {
    PredView<T> view;
    std::vector<Term<T>> terms;
};

template <class T> struct PosAtom {
    AtomSpec<T> spec;
};

template <class T> struct NegAtom {
    AtomSpec<T> spec;
};

template <class T> struct AggregateSpec {
    int out_var = -1;
    int value_var = -1;
    std::vector<int> group_vars;
    std::function<T(const std::vector<std::vector<T>> &)> reduce;
};

template <class T>
using BodyItem =
    std::variant<PosAtom<T>, NegAtom<T>, BinOp<T>, LambdaGuard<T>, ExprGuard<T>,
                 CompareItem>;

template <class T> struct Rule {
    std::vector<AtomSpec<T>> heads;
    std::vector<BodyItem<T>> body;
    std::optional<AggregateSpec<T>> aggregate;
    std::size_t num_vars = 0;
};

template <class T, class Next>
void append_rule_item(Rule<T> &rule, Next next);

template <class T, class A> Term<T> make_term(const A &arg);

template <class T, std::size_t N> struct Atom {
    using value_type = T;
    static constexpr std::size_t arity = N;

    PredView<T> view;
    std::array<Term<T>, N> terms;
    bool neg = false;

    Atom operator!() const {
        Atom copy = *this;
        copy.neg = !copy.neg;
        return copy;
    }

    AtomSpec<T> spec() const {
        return AtomSpec<T>{view, std::vector<Term<T>>(terms.begin(),
                                                      terms.end())};
    }

    template <class First> Rule<T> operator<=(First first) const {
        Rule<T> rule;
        rule.heads.push_back(spec());
        append_rule_item(rule, std::move(first));
        return rule;
    }
};

template <class T> struct MultiHead {
    std::vector<AtomSpec<T>> heads;

    template <class Body> Rule<T> operator<=(Body body) const {
        Rule<T> rule;
        rule.heads = heads;
        append_rule_item(rule, std::move(body));
        return rule;
    }
};

template <class T> struct IsAtom : std::false_type {};
template <class T, std::size_t N> struct IsAtom<Atom<T, N>> : std::true_type {};

template <class T, class Func, int... Ids>
ExprGuard<T> make_expr_guard(ExpressionFilter<Func, Ids...> &&f) {
    Func fn = std::move(f.func);
    return ExprGuard<T>{
        std::vector<int>{Ids...},
        [fn = std::move(fn)](const Env<T> &env) { return fn(*env[Ids]...); }};
}

template <class> struct FirstArgument;

template <class R, class C, class A>
struct FirstArgument<R (C::*)(A) const> {
    using type = A;
};

template <class R, class C, class A> struct FirstArgument<R (C::*)(A)> {
    using type = A;
};

template <class> struct SpanArrayWidth;

template <class T, std::size_t W, std::size_t E>
struct SpanArrayWidth<std::span<const std::array<T, W>, E>>
    : std::integral_constant<std::size_t, W> {};

template <class T, class Func, int Out, int Value, int... Groups>
AggregateSpec<T>
make_aggregate(AggregateFilter<Func, Out, Value, Groups...> &&f) {
    Func fn = std::move(f.func);
    AggregateSpec<T> spec;
    spec.out_var = Out;
    spec.value_var = Value;
    spec.group_vars = {Groups...};
    spec.reduce = [fn = std::move(fn)](
                      const std::vector<std::vector<T>> &rows) -> T {
        std::vector<T> values;
        values.reserve(rows.size());
        for (const auto &row : rows)
            if (static_cast<std::size_t>(Value) < row.size())
                values.push_back(row[Value]);
        return static_cast<T>(fn(std::span<const T>(values.data(),
                                                    values.size())));
    };
    return spec;
}

template <class T, class Func, int Out, int... Groups>
AggregateSpec<T>
make_aggregate(AggregateRowsFilter<Func, Out, Groups...> &&f) {
    using Arg = std::remove_cvref_t<
        typename FirstArgument<decltype(&Func::operator())>::type>;
    constexpr std::size_t W = SpanArrayWidth<Arg>::value;
    Func fn = std::move(f.func);
    AggregateSpec<T> spec;
    spec.out_var = Out;
    spec.group_vars = {Groups...};
    spec.reduce = [fn = std::move(fn)](
                      const std::vector<std::vector<T>> &rows) -> T {
        std::vector<std::array<T, W>> converted;
        converted.reserve(rows.size());
        for (const auto &row : rows) {
            std::array<T, W> out{};
            for (std::size_t i = 0; i < W; ++i)
                if (i < row.size())
                    out[i] = row[i];
            converted.push_back(std::move(out));
        }
        return static_cast<T>(fn(std::span<const std::array<T, W>>(
            converted.data(), converted.size())));
    };
    return spec;
}

template <class T, class Next>
void append_rule_item(Rule<T> &rule, Next next) {
    using N = std::remove_cvref_t<Next>;
    static_assert(IsAtom<N>::value || IsAggregateFilter<N>::value ||
                      IsExpressionFilter<N>::value ||
                      std::is_base_of_v<BinOp<T>, N> ||
                      std::is_same_v<N, LambdaGuard<T>> ||
                      std::is_same_v<N, CompareItem>,
                  "unsupported rule body item");
    if constexpr (IsAtom<N>::value) {
        static_assert(std::is_same_v<typename N::value_type, T>);
        if (next.neg)
            rule.body.push_back(NegAtom<T>{next.spec()});
        else
            rule.body.push_back(PosAtom<T>{next.spec()});
    } else if constexpr (IsAggregateFilter<N>::value) {
        rule.aggregate = make_aggregate<T>(std::move(next));
    } else if constexpr (IsExpressionFilter<N>::value) {
        rule.body.push_back(make_expr_guard<T>(std::move(next)));
    } else if constexpr (std::is_base_of_v<BinOp<T>, N>) {
        rule.body.push_back(BinOp<T>(std::move(next)));
    } else {
        rule.body.push_back(std::move(next));
    }
}

template <class T, class Next>
Rule<T> operator,(Rule<T> rule, Next next) {
    append_rule_item(rule, std::move(next));
    return rule;
}

template <class T, std::size_t A, std::size_t B>
MultiHead<T> operator,(Atom<T, A> a, Atom<T, B> b) {
    return MultiHead<T>{{a.spec(), b.spec()}};
}

template <class T, std::size_t B>
MultiHead<T> operator,(MultiHead<T> head, Atom<T, B> b) {
    head.heads.push_back(b.spec());
    return head;
}

template <class T> struct VectorHash {
    std::size_t operator()(const std::vector<T> &v) const {
        std::size_t seed = v.size();
        for (const auto &x : v)
            seed ^= std::hash<T>{}(x) + 0x9e3779b97f4a7c15ULL + (seed << 6) +
                    (seed >> 2);
        return seed;
    }
};

template <class V, std::size_t N> struct Predicate {
    using Row = std::array<V, N>;

    struct Index;

    std::set<Row> rows;
    std::set<Row> pending;
    mutable std::vector<std::unique_ptr<Index>> indexes;
    mutable std::size_t version = 0;

    Predicate() = default;
    explicit Predicate(Datalog &dl);
    Predicate(const Predicate &other)
        : rows(other.rows), pending(other.pending), version(other.version) {}
    Predicate &operator=(const Predicate &other) {
        rows = other.rows;
        pending = other.pending;
        version = other.version;
        indexes.clear();
        return *this;
    }
    Predicate(Predicate &&) noexcept = default;
    Predicate &operator=(Predicate &&) noexcept = default;

    PredView<V> view() const {
        return PredView<V>{
            const_cast<Predicate *>(this),
            N,
            &Predicate::for_each_row_impl,
            &Predicate::add_row_impl,
            &Predicate::for_each_matching_impl,
            &Predicate::flush_impl};
    }

    void insert(df::Relation<Row> rel) {
        const std::size_t before = rows.size();
        rows.insert(rel.begin(), rel.end());
        if (rows.size() != before)
            ++version;
    }

    bool add(const Row &row) {
        if (!rows.insert(row).second)
            return false;
        ++version;
        return true;
    }

    bool stage(const Row &row) {
        if (rows.contains(row))
            return false;
        return pending.insert(row).second;
    }

    static bool flush_impl(void *obj) {
        auto *self = static_cast<Predicate *>(obj);
        if (self->pending.empty())
            return false;
        const std::size_t before = self->rows.size();
        for (const auto &row : self->pending)
            self->rows.insert(row);
        self->pending.clear();
        if (self->rows.size() == before)
            return false;
        ++self->version;
        return true;
    }

    void commit() {}

    bool stable_contains(const Row &row) const { return rows.contains(row); }

    std::vector<Row> peek() const {
        return std::vector<Row>(rows.begin(), rows.end());
    }

    std::vector<Row> extract() const { return peek(); }

    template <class... Args> Atom<V, N> operator()(Args... args) const {
        static_assert(sizeof...(Args) == N);
        return Atom<V, N>{view(), {make_term<V>(args)...}, false};
    }

    struct Index {
        std::vector<int> cols;
        std::unordered_map<std::vector<V>, std::vector<const Row *>,
                           VectorHash<V>>
            map;
        std::size_t built = static_cast<std::size_t>(-1);
    };

    Index &ensure_index(const int *cols, std::size_t ncols) const {
        Index *found = nullptr;
        for (const auto &index : indexes) {
            if (index->cols.size() == ncols &&
                std::equal(index->cols.begin(), index->cols.end(), cols)) {
                found = index.get();
                break;
            }
        }
        if (found == nullptr) {
            auto created = std::make_unique<Index>();
            created->cols.assign(cols, cols + ncols);
            found = created.get();
            indexes.push_back(std::move(created));
        }
        if (found->built != version) {
            found->map.clear();
            for (const auto &row : rows) {
                std::vector<V> key;
                key.reserve(ncols);
                for (std::size_t i = 0; i < ncols; ++i)
                    key.push_back(row[static_cast<std::size_t>(cols[i])]);
                found->map[std::move(key)].push_back(&row);
            }
            found->built = version;
        }
        return *found;
    }

    static void for_each_row_impl(void *obj, const RowCallback<V> &fn) {
        auto *self = static_cast<Predicate *>(obj);
        for (const auto &row : self->rows)
            fn(row.data(), N);
    }

    static bool add_row_impl(void *obj, const V *data, std::size_t n) {
        if (n != N)
            return false;
        auto *self = static_cast<Predicate *>(obj);
        Row row{};
        for (std::size_t i = 0; i < N; ++i)
            row[i] = data[i];
        return self->stage(row);
    }

    static void for_each_matching_impl(void *obj, const int *cols,
                                       std::size_t ncols, const V *key,
                                       const RowCallback<V> &fn) {
        auto *self = static_cast<Predicate *>(obj);
        if (ncols == 0) {
            for_each_row_impl(obj, fn);
            return;
        }
        const Index &index = self->ensure_index(cols, ncols);
        std::vector<V> lookup(key, key + ncols);
        auto it = index.map.find(lookup);
        if (it == index.map.end())
            return;
        for (const Row *row : it->second)
            fn(row->data(), N);
    }
};

template <class T, class A> Term<T> make_term(const A &arg) {
    if constexpr (IsVarV<std::remove_cvref_t<A>>)
        return VarRef{VarIdV<std::remove_cvref_t<A>>};
    else
        return Term<T>{static_cast<T>(arg)};
}

template <class T>
bool unify_terms(const std::vector<Term<T>> &terms, const T *row,
                 std::size_t n, Env<T> &env) {
    if (terms.size() != n)
        return false;
    for (std::size_t c = 0; c < n; ++c) {
        if (const auto *var = std::get_if<VarRef>(&terms[c])) {
            if (var->id < 0 || static_cast<std::size_t>(var->id) >= env.size())
                return false;
            if (env[var->id]) {
                if (*env[var->id] != row[c])
                    return false;
            } else {
                env[var->id] = row[c];
            }
        } else if (std::get<T>(terms[c]) != row[c]) {
            return false;
        }
    }
    return true;
}

template <class T>
void build_key(const AtomSpec<T> &spec, const Env<T> &env,
               std::vector<int> &cols, std::vector<T> &key) {
    for (std::size_t c = 0; c < spec.terms.size(); ++c) {
        if (const auto *var = std::get_if<VarRef>(&spec.terms[c])) {
            if (var->id >= 0 && static_cast<std::size_t>(var->id) < env.size() &&
                env[var->id]) {
                cols.push_back(static_cast<int>(c));
                key.push_back(*env[var->id]);
            }
        } else {
            cols.push_back(static_cast<int>(c));
            key.push_back(std::get<T>(spec.terms[c]));
        }
    }
}

template <class T, class Emit>
void walk_body(const Rule<T> &rule, std::size_t item, Env<T> &env,
               const Emit &emit) {
    if (item == rule.body.size()) {
        emit(env);
        return;
    }

    std::visit(
        [&](const auto &entry) {
            using E = std::remove_cvref_t<decltype(entry)>;
            if constexpr (std::is_same_v<E, PosAtom<T>>) {
                std::vector<int> cols;
                std::vector<T> key;
                build_key(entry.spec, env, cols, key);
                entry.spec.view.for_each_matching(
                    entry.spec.view.obj, cols.data(), cols.size(), key.data(),
                    [&](const T *row, std::size_t n) {
                        Env<T> next = env;
                        if (unify_terms(entry.spec.terms, row, n, next))
                            walk_body(rule, item + 1, next, emit);
                    });
            } else if constexpr (std::is_same_v<E, NegAtom<T>>) {
                std::vector<int> cols;
                std::vector<T> key;
                build_key(entry.spec, env, cols, key);
                bool matched = false;
                entry.spec.view.for_each_matching(
                    entry.spec.view.obj, cols.data(), cols.size(), key.data(),
                    [&](const T *row, std::size_t n) {
                        if (matched)
                            return;
                        Env<T> next = env;
                        if (unify_terms(entry.spec.terms, row, n, next))
                            matched = true;
                    });
                if (!matched)
                    walk_body(rule, item + 1, env, emit);
            } else if constexpr (std::is_same_v<E, CompareItem>) {
                if (entry.template check<T>(env))
                    walk_body(rule, item + 1, env, emit);
            } else {
                if (entry.check(env))
                    walk_body(rule, item + 1, env, emit);
            }
        },
        rule.body[item]);
}

template <class T>
bool emit_heads(const Rule<T> &rule, const Env<T> &env) {
    bool added = false;
    for (const auto &head : rule.heads) {
        std::vector<T> out;
        out.reserve(head.terms.size());
        bool complete = true;
        for (const auto &term : head.terms) {
            if (const auto *var = std::get_if<VarRef>(&term)) {
                if (var->id < 0 ||
                    static_cast<std::size_t>(var->id) >= env.size() ||
                    !env[var->id]) {
                    complete = false;
                    break;
                }
                out.push_back(*env[var->id]);
            } else {
                out.push_back(std::get<T>(term));
            }
        }
        if (complete)
            added |= head.view.add_row(head.view.obj, out.data(), out.size());
    }
    return added;
}

template <class T> std::vector<T> full_row(const Env<T> &env) {
    std::vector<T> row(env.size());
    for (std::size_t i = 0; i < env.size(); ++i)
        if (env[i])
            row[i] = *env[i];
    return row;
}

template <class T> bool eval_rule(const Rule<T> &rule) {
    bool added = false;
    Env<T> root(rule.num_vars);

    if (rule.aggregate) {
        std::map<std::vector<T>, std::vector<std::vector<T>>> groups;
        walk_body(rule, 0, root, [&](const Env<T> &env) {
            std::vector<T> key;
            key.reserve(rule.aggregate->group_vars.size());
            for (int var : rule.aggregate->group_vars)
                key.push_back(var >= 0 &&
                                      static_cast<std::size_t>(var) < env.size() &&
                                      env[var]
                                  ? *env[var]
                                  : T{});
            groups[std::move(key)].push_back(full_row(env));
        });
        for (const auto &[key, rows] : groups) {
            const T value = rule.aggregate->reduce(rows);
            Env<T> out(rule.num_vars);
            for (std::size_t i = 0; i < rule.aggregate->group_vars.size(); ++i)
                out[rule.aggregate->group_vars[i]] = key[i];
            if (rule.aggregate->out_var >= 0 &&
                static_cast<std::size_t>(rule.aggregate->out_var) < out.size())
                out[rule.aggregate->out_var] = value;
            added |= emit_heads(rule, out);
        }
        return added;
    }

    walk_body(rule, 0, root, [&](const Env<T> &env) {
        added |= emit_heads(rule, env);
    });
    return added;
}

template <class T>
void note_term_vars(const AtomSpec<T> &spec, int &max_var) {
    for (const auto &term : spec.terms)
        if (const auto *var = std::get_if<VarRef>(&term))
            max_var = std::max(max_var, var->id);
}

template <class T> std::size_t compute_num_vars(const Rule<T> &rule) {
    int max_var = -1;
    for (const auto &head : rule.heads)
        note_term_vars(head, max_var);
    for (const auto &item : rule.body) {
        std::visit(
            [&](const auto &entry) {
                using E = std::remove_cvref_t<decltype(entry)>;
                if constexpr (std::is_same_v<E, PosAtom<T>> ||
                              std::is_same_v<E, NegAtom<T>>) {
                    note_term_vars(entry.spec, max_var);
                } else if constexpr (std::is_same_v<E, BinOp<T>>) {
                    max_var = std::max(max_var, entry.lhs);
                    max_var = std::max(max_var, entry.rhs_var);
                } else if constexpr (std::is_same_v<E, LambdaGuard<T>>) {
                    max_var = std::max(max_var, entry.var);
                } else if constexpr (std::is_same_v<E, ExprGuard<T>>) {
                    for (int id : entry.ids)
                        max_var = std::max(max_var, id);
                } else if constexpr (std::is_same_v<E, CompareItem>) {
                    max_var = std::max(max_var, entry.a);
                    max_var = std::max(max_var, entry.b);
                }
            },
            item);
    }
    if (rule.aggregate) {
        max_var = std::max(max_var, rule.aggregate->out_var);
        max_var = std::max(max_var, rule.aggregate->value_var);
        for (int id : rule.aggregate->group_vars)
            max_var = std::max(max_var, id);
    }
    return max_var < 0 ? 0 : static_cast<std::size_t>(max_var + 1);
}

class Datalog {
  public:
    Datalog() = default;
    explicit Datalog(std::size_t) {}

    void register_predicate(void *predicate, bool (*flush)(void *)) {
        get_or_add_pred(predicate);
        add_flush(predicate, flush);
    }

    template <class T> void add_rule(Rule<T> rule) {
        rule.num_vars = compute_num_vars(rule);

        std::vector<std::size_t> head_ids;
        head_ids.reserve(rule.heads.size());
        for (const auto &head : rule.heads) {
            head_ids.push_back(get_or_add_pred(head.view.obj));
            add_flush(head.view.obj, head.view.flush);
        }

        for (std::size_t head : head_ids) {
            for (const auto &item : rule.body) {
                std::visit(
                    [&](const auto &entry) {
                        using E = std::remove_cvref_t<decltype(entry)>;
                        if constexpr (std::is_same_v<E, PosAtom<T>>) {
                            add_dep(get_or_add_pred(entry.spec.view.obj), head,
                                    false);
                        } else if constexpr (std::is_same_v<E, NegAtom<T>>) {
                            add_dep(get_or_add_pred(entry.spec.view.obj), head,
                                    true);
                        }
                    },
                    item);
            }
        }

        for (std::size_t i = 1; i < head_ids.size(); ++i) {
            add_dep(head_ids[0], head_ids[i], false);
            add_dep(head_ids[i], head_ids[0], false);
        }

        eval_head_idx.push_back(head_ids.empty() ? 0 : head_ids[0]);
        rules.push_back(
            {[r = std::move(rule)]() mutable { return eval_rule(r); }});
    }

    void solve() {
        for (const auto &stratum : compute_strata()) {
            bool changed = true;
            while (changed) {
                for (std::size_t rule : stratum)
                    rules[rule].eval();
                changed = false;
                for (const auto &entry : flush_entries)
                    changed = entry.flush(entry.predicate) || changed;
            }
        }
    }

    template <class V> void make_symmetric(Predicate<V, 2> &pred);

    template <int... Cols, class V, std::size_t N>
        requires(sizeof...(Cols) == N)
    void make_reindexed(Predicate<V, N> &source, Predicate<V, N> &target);

  private:
    struct DepEdge {
        std::size_t to;
        bool negative;
    };

    struct RuleEntry {
        std::function<bool()> eval;
    };

    struct FlushEntry {
        void *predicate;
        bool (*flush)(void *);
    };

    void add_flush(void *predicate, bool (*flush)(void *)) {
        if (flush == nullptr || flush_set.contains(predicate))
            return;
        flush_set.insert(predicate);
        flush_entries.push_back({predicate, flush});
    }

    std::size_t get_or_add_pred(const void *predicate) {
        auto [it, inserted] = pred_to_idx.emplace(predicate, next_idx);
        if (inserted) {
            ++next_idx;
            dep_edges.emplace_back();
        }
        return it->second;
    }

    void add_dep(std::size_t from, std::size_t to, bool negative) {
        dep_edges[from].push_back({to, negative});
    }

    std::vector<std::vector<std::size_t>> compute_strata() const {
        const std::size_t predicate_count = next_idx;
        std::vector<int> strata(predicate_count, 0);
        for (std::size_t round = 0; round <= predicate_count; ++round) {
            bool changed = false;
            for (std::size_t from = 0; from < predicate_count; ++from) {
                for (const auto &edge : dep_edges[from]) {
                    const int next = strata[from] + (edge.negative ? 1 : 0);
                    if (next > strata[edge.to]) {
                        strata[edge.to] = next;
                        changed = true;
                    }
                }
            }
            if (!changed)
                break;
            if (round == predicate_count)
                throw std::logic_error(
                    "Datalog program is not stratifiable: "
                    "negation cycle detected in predicate dependency graph.");
        }
        int max_stratum = 0;
        for (int value : strata)
            max_stratum = std::max(max_stratum, value);
        std::vector<std::vector<std::size_t>> result(
            static_cast<std::size_t>(max_stratum) + 1);
        for (std::size_t i = 0; i < rules.size(); ++i)
            result[static_cast<std::size_t>(strata[eval_head_idx[i]])]
                .push_back(i);
        return result;
    }

    std::unordered_map<const void *, std::size_t> pred_to_idx;
    std::size_t next_idx = 0;
    std::vector<std::vector<DepEdge>> dep_edges;
    std::vector<RuleEntry> rules;
    std::vector<std::size_t> eval_head_idx;
    std::vector<FlushEntry> flush_entries;
    std::set<const void *> flush_set;
};

template <class V, std::size_t N>
Predicate<V, N>::Predicate(Datalog &dl) {
    dl.register_predicate(this, &Predicate::flush_impl);
}

template <class V> void Datalog::make_symmetric(Predicate<V, 2> &pred) {
    add_rule(pred(Var<1>{}, Var<0>{}) <= pred(Var<0>{}, Var<1>{}));
}

template <int... Cols, class V, std::size_t N>
    requires(sizeof...(Cols) == N)
void Datalog::make_reindexed(Predicate<V, N> &source,
                             Predicate<V, N> &target) {
    [&]<std::size_t... Js>(std::index_sequence<Js...>) {
        add_rule(target(Var<Cols>{}...) <= source(Var<static_cast<int>(Js)>{}...));
    }(std::make_index_sequence<N>{});
}

template <class V, std::size_t N>
Predicate<V, N> &Const(std::vector<std::array<V, N>> data) {
    using Entry = std::pair<std::vector<std::array<V, N>>, Predicate<V, N>>;
    static std::vector<std::unique_ptr<Entry>> cache;

    for (auto &entry : cache)
        if (entry->first == data)
            return entry->second;

    auto &created =
        *cache.emplace_back(std::make_unique<Entry>(std::move(data),
                                                   Predicate<V, N>{}));
    created.second.insert(df::Relation<std::array<V, N>>::from_vec(
        std::vector<std::array<V, N>>(created.first)));
    return created.second;
}

template <class V> Predicate<V, 1> &Const(std::initializer_list<V> values) {
    std::vector<std::array<V, 1>> data;
    data.reserve(values.size());
    for (const auto &value : values)
        data.push_back({value});
    return Const<V, 1>(std::move(data));
}

}
