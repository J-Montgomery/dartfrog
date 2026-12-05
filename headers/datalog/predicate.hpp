#pragma once

#include <algorithm>
#include <array>
#include <bit>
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

enum class SetKind { Member, NonMember };

template <class T> struct SetFilter {
    SetKind kind;
    int var;
    std::vector<T> set;

    bool check(const Env<T> &env) const {
        if (var < 0 || static_cast<std::size_t>(var) >= env.size() || !env[var])
            return false;
        const bool found = std::find(set.begin(), set.end(), *env[var]) !=
                           set.end();
        return kind == SetKind::Member ? found : !found;
    }
};

template <class V> constexpr int var_id(const V &v) {
    if constexpr (IsVarV<std::remove_cvref_t<V>>)
        return VarIdV<std::remove_cvref_t<V>>;
    else
        return v.id;
}

template <class T> struct Member : SetFilter<T> {
    template <class V>
    Member(V x, std::initializer_list<T> vals)
        : SetFilter<T>{SetKind::Member, var_id(x), std::vector<T>(vals)} {}
};

template <class T> struct NonMember : SetFilter<T> {
    template <class V>
    NonMember(V x, std::initializer_list<T> vals)
        : SetFilter<T>{SetKind::NonMember, var_id(x), std::vector<T>(vals)} {}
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

template <int IdT, class R> struct TermFilter {
    static constexpr int Id = IdT;
    Cmp op;
    R rhs;
};

template <class T> struct IsTermFilter : std::false_type {};
template <int Id, class R>
struct IsTermFilter<TermFilter<Id, R>> : std::true_type {};
template <class T>
inline constexpr bool IsTermFilterV = IsTermFilter<T>::value;

template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator<(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Lt, rhs};
}
template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator<=(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Le, rhs};
}
template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator>(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Gt, rhs};
}
template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator>=(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Ge, rhs};
}
template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator!=(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Ne, rhs};
}
template <int A, class R>
    requires(!IsVarV<std::remove_cvref_t<R>>)
auto operator==(Var<A>, const R &rhs) {
    return TermFilter<A, std::decay_t<decltype(rhs)>>{Cmp::Eq, rhs};
}

template <class T> struct ConstCmpItem {
    Cmp op;
    int var;
    T value;

    bool check(const Env<T> &env) const {
        if (var < 0 || static_cast<std::size_t>(var) >= env.size() ||
            !env[var])
            return false;
        const T &a = *env[var];
        switch (op) {
        case Cmp::Lt:
            return a < value;
        case Cmp::Le:
            return a <= value;
        case Cmp::Gt:
            return a > value;
        case Cmp::Ge:
            return a >= value;
        case Cmp::Ne:
            return a != value;
        case Cmp::Eq:
            return a == value;
        }
        return false;
    }
};

template <class T> struct PredView {
    void *obj = nullptr;
    std::size_t arity = 0;
    void (*for_each_row)(void *, const RowCallback<T> &) = nullptr;
    bool (*add_row)(void *, const T *, std::size_t) = nullptr;
    void (*for_each_matching)(void *, const int *, std::size_t, const T *,
                              const RowCallback<T> &) = nullptr;
    bool (*flush)(void *) = nullptr;
    bool (*has_recent)(void *) = nullptr;
    void (*for_each_recent)(void *, const RowCallback<T> &) = nullptr;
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
    std::variant<PosAtom<T>, NegAtom<T>, SetFilter<T>, LambdaGuard<T>, ExprGuard<T>,
                 CompareItem, ConstCmpItem<T>>;

template <class T> struct Rule {
    std::vector<AtomSpec<T>> heads;
    std::vector<BodyItem<T>> body;
    std::optional<AggregateSpec<T>> aggregate;
    std::size_t num_vars = 0;
    std::vector<std::size_t> full_order;
    std::vector<std::vector<std::size_t>> delta_orders;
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
                      std::is_base_of_v<SetFilter<T>, N> ||
                      std::is_same_v<N, LambdaGuard<T>> ||
                      std::is_same_v<N, CompareItem> || IsTermFilterV<N>,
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
    } else if constexpr (std::is_base_of_v<SetFilter<T>, N>) {
        rule.body.push_back(SetFilter<T>(std::move(next)));
    } else if constexpr (IsTermFilterV<N>) {
        rule.body.push_back(ConstCmpItem<T>{next.op, N::Id,
                                            static_cast<T>(next.rhs)});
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
    using Batch = std::vector<Row>;

    struct Index;

    std::vector<Batch> stable;
    std::vector<Row> recent;
    std::vector<Row> pending;
    mutable std::vector<std::unique_ptr<Index>> indexes;
    mutable std::vector<V> lookup;
    mutable std::size_t version = 0;

    Predicate() = default;
    explicit Predicate(Datalog &dl);
    Predicate(const Predicate &other)
        : stable(other.stable), recent(other.recent), pending(other.pending),
          version(other.version) {}
    Predicate &operator=(const Predicate &other) {
        stable = other.stable;
        recent = other.recent;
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
            &Predicate::flush_impl,
            &Predicate::has_recent_impl,
            &Predicate::for_each_recent_impl};
    }

    struct Index {
        std::vector<int> cols;
        std::unordered_map<std::vector<V>, std::vector<const Row *>,
                           VectorHash<V>>
            map;
        std::vector<V> scratch;
        std::size_t built = static_cast<std::size_t>(-1);
    };

    static void index_row(Index &index, const Row &row) {
        auto &key = index.scratch;
        key.clear();
        for (int col : index.cols)
            key.push_back(row[static_cast<std::size_t>(col)]);
        index.map[key].push_back(&row);
    }

    void rebuild_index(Index &index) const {
        index.map.clear();
        auto &key = index.scratch;
        key.reserve(index.cols.size());
        for (const auto &batch : stable) {
            for (const auto &row : batch) {
                key.clear();
                for (int col : index.cols)
                    key.push_back(row[static_cast<std::size_t>(col)]);
                index.map[key].push_back(&row);
            }
        }
        index.built = version;
    }

    void append_to_indexes(const std::vector<const Row *> &added,
                           std::size_t old_version) {
        for (const auto &index : indexes) {
            if (index->built != old_version)
                continue;
            for (const Row *row : added)
                index_row(*index, *row);
            index->built = version;
        }
    }

    bool stable_contains(const Row &row) const {
        for (const auto &batch : stable)
            if (std::binary_search(batch.begin(), batch.end(), row))
                return true;
        return false;
    }

    void dedup_stable(std::vector<Row> &incoming) const {
        if (stable.empty() || incoming.empty())
            return;
        std::size_t stable_size = 0;
        std::size_t binary_cost = 0;
        for (const auto &batch : stable) {
            stable_size += batch.size();
            if (!batch.empty())
                binary_cost += incoming.size() *
                               std::bit_width(batch.size());
        }
        if (binary_cost < stable_size) {
            std::erase_if(incoming, [&](const Row &row) {
                for (const auto &batch : stable)
                    if (std::binary_search(batch.begin(), batch.end(), row))
                        return true;
                return false;
            });
            return;
        }
        std::vector<std::size_t> pos(stable.size(), 0);
        const Row &first = incoming.front();
        for (std::size_t i = 0; i < stable.size(); ++i)
            pos[i] = static_cast<std::size_t>(
                std::lower_bound(stable[i].begin(), stable[i].end(), first) -
                stable[i].begin());
        std::erase_if(incoming, [&](const Row &row) {
            for (std::size_t i = 0; i < stable.size(); ++i) {
                const auto &batch = stable[i];
                while (pos[i] < batch.size() && batch[pos[i]] < row)
                    ++pos[i];
                if (pos[i] < batch.size() && batch[pos[i]] == row)
                    return true;
            }
            return false;
        });
    }

    std::vector<const Row *> append_batch(std::vector<Row> &&batch) {
        stable.push_back(std::move(batch));
        const auto &stored = stable.back();
        std::vector<const Row *> added;
        added.reserve(stored.size());
        for (const auto &row : stored)
            added.push_back(&row);
        return added;
    }

    void insert(df::Relation<Row> rel) {
        auto &incoming = rel.elements;
        std::sort(incoming.begin(), incoming.end());
        incoming.erase(std::unique(incoming.begin(), incoming.end()),
                       incoming.end());
        dedup_stable(incoming);
        if (incoming.empty())
            return;
        const std::size_t old_version = version;
        ++version;
        auto added = append_batch(std::move(incoming));
        append_to_indexes(added, old_version);
    }

    bool add(const Row &row) {
        if (stable_contains(row))
            return false;
        std::vector<Row> batch{row};
        const std::size_t old_version = version;
        ++version;
        auto added = append_batch(std::move(batch));
        append_to_indexes(added, old_version);
        return true;
    }

    bool stage(const Row &row) {
        pending.push_back(row);
        return true;
    }

    static bool flush_impl(void *obj) {
        auto *self = static_cast<Predicate *>(obj);
        self->recent.clear();
        if (self->pending.empty())
            return false;
        auto &pending = self->pending;
        std::sort(pending.begin(), pending.end());
        pending.erase(std::unique(pending.begin(), pending.end()),
                      pending.end());
        self->dedup_stable(pending);
        if (pending.empty())
            return false;
        const std::size_t old_version = self->version;
        ++self->version;
        auto added = self->append_batch(std::move(pending));
        pending.clear();
        self->recent.reserve(added.size());
        for (const Row *row : added)
            self->recent.push_back(*row);
        self->append_to_indexes(added, old_version);
        return true;
    }

    void commit() {}

    std::vector<Row> peek() const {
        std::vector<Row> result;
        std::size_t total = 0;
        for (const auto &batch : stable)
            total += batch.size();
        result.reserve(total);
        for (const auto &batch : stable)
            result.insert(result.end(), batch.begin(), batch.end());
        std::sort(result.begin(), result.end());
        return result;
    }

    std::vector<Row> extract() const { return peek(); }

    template <class... Args> Atom<V, N> operator()(Args... args) const {
        static_assert(sizeof...(Args) == N);
        return Atom<V, N>{view(), {make_term<V>(args)...}, false};
    }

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
        if (found->built != version)
            rebuild_index(*found);
        return *found;
    }

    static void for_each_row_impl(void *obj, const RowCallback<V> &fn) {
        auto *self = static_cast<Predicate *>(obj);
        for (const auto &batch : self->stable)
            for (const auto &row : batch)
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
        auto &lookup = self->lookup;
        lookup.assign(key, key + ncols);
        auto it = index.map.find(lookup);
        if (it == index.map.end())
            return;
        for (const Row *row : it->second)
            fn(row->data(), N);
    }

    static bool has_recent_impl(void *obj) {
        return !static_cast<Predicate *>(obj)->recent.empty();
    }

    static void for_each_recent_impl(void *obj, const RowCallback<V> &fn) {
        auto *self = static_cast<Predicate *>(obj);
        for (const auto &row : self->recent)
            fn(row.data(), N);
    }
};

template <class T, class A> Term<T> make_term(const A &arg) {
    if constexpr (IsVarV<std::remove_cvref_t<A>>)
        return VarRef{VarIdV<std::remove_cvref_t<A>>};
    else
        return Term<T>{static_cast<T>(arg)};
}

template <class T>
void rollback(Env<T> &env, std::vector<int> &trail, std::size_t mark) {
    while (trail.size() > mark) {
        env[trail.back()].reset();
        trail.pop_back();
    }
}

template <class T>
bool bind_terms(const std::vector<Term<T>> &terms, const T *row, std::size_t n,
                Env<T> &env, std::vector<int> &trail) {
    if (terms.size() != n)
        return false;
    const std::size_t mark = trail.size();
    for (std::size_t c = 0; c < n; ++c) {
        if (const auto *var = std::get_if<VarRef>(&terms[c])) {
            if (var->id < 0 || static_cast<std::size_t>(var->id) >= env.size()) {
                rollback(env, trail, mark);
                return false;
            }
            if (env[var->id]) {
                if (*env[var->id] != row[c]) {
                    rollback(env, trail, mark);
                    return false;
                }
            } else {
                env[var->id] = row[c];
                trail.push_back(var->id);
            }
        } else if (std::get<T>(terms[c]) != row[c]) {
            rollback(env, trail, mark);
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
void walk_body(const Rule<T> &rule, const std::vector<std::size_t> &order,
               std::size_t step, Env<T> &env, std::vector<int> &trail,
               std::vector<std::vector<int>> &cols_stack,
               std::vector<std::vector<T>> &key_stack, std::size_t source,
               bool delta, const Emit &emit) {
    if (step == order.size()) {
        emit(env);
        return;
    }
    const std::size_t item = order[step];

    std::visit(
        [&](const auto &entry) {
            using E = std::remove_cvref_t<decltype(entry)>;
            if constexpr (std::is_same_v<E, PosAtom<T>>) {
                if (delta && item == source) {
                    entry.spec.view.for_each_recent(
                        entry.spec.view.obj,
                        [&](const T *row, std::size_t n) {
                            const std::size_t mark = trail.size();
                            if (bind_terms(entry.spec.terms, row, n, env, trail))
                                walk_body(rule, order, step + 1, env, trail, cols_stack,
                                          key_stack, source, delta, emit);
                            rollback(env, trail, mark);
                        });
                    return;
                }
                auto &cols = cols_stack[step];
                auto &key = key_stack[step];
                cols.clear();
                key.clear();
                build_key(entry.spec, env, cols, key);
                entry.spec.view.for_each_matching(
                    entry.spec.view.obj, cols.data(), cols.size(), key.data(),
                    [&](const T *row, std::size_t n) {
                        const std::size_t mark = trail.size();
                        if (bind_terms(entry.spec.terms, row, n, env, trail))
                            walk_body(rule, order, step + 1, env, trail, cols_stack,
                                      key_stack, source, delta, emit);
                        rollback(env, trail, mark);
                    });
            } else if constexpr (std::is_same_v<E, NegAtom<T>>) {
                auto &cols = cols_stack[step];
                auto &key = key_stack[step];
                cols.clear();
                key.clear();
                build_key(entry.spec, env, cols, key);
                bool matched = false;
                entry.spec.view.for_each_matching(
                    entry.spec.view.obj, cols.data(), cols.size(), key.data(),
                    [&](const T *row, std::size_t n) {
                        if (matched)
                            return;
                        const std::size_t mark = trail.size();
                        if (bind_terms(entry.spec.terms, row, n, env, trail))
                            matched = true;
                        rollback(env, trail, mark);
                    });
                if (!matched)
                    walk_body(rule, order, step + 1, env, trail, cols_stack,
                              key_stack, source, delta, emit);
            } else if constexpr (std::is_same_v<E, CompareItem>) {
                if (entry.template check<T>(env))
                    walk_body(rule, order, step + 1, env, trail, cols_stack,
                              key_stack, source, delta, emit);
            } else {
                if (entry.check(env))
                    walk_body(rule, order, step + 1, env, trail, cols_stack,
                              key_stack, source, delta, emit);
            }
        },
        rule.body[item]);
}

template <class T>
bool emit_heads(const Rule<T> &rule, const Env<T> &env, std::vector<T> &out) {
    bool added = false;
    for (const auto &head : rule.heads) {
        out.clear();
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

template <class T> bool eval_rule(const Rule<T> &rule, bool delta) {
    bool added = false;
    Env<T> root(rule.num_vars);
    std::vector<int> trail;
    trail.reserve(rule.num_vars);
    std::vector<T> head_out;
    head_out.reserve(8);
    std::vector<std::vector<int>> cols_stack(rule.body.size());
    std::vector<std::vector<T>> key_stack(rule.body.size());

    if (rule.aggregate) {
        std::map<std::vector<T>, std::vector<std::vector<T>>> groups;
        walk_body(rule, rule.full_order, 0, root, trail, cols_stack,
                  key_stack, 0, false, [&](const Env<T> &env) {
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
            added |= emit_heads(rule, out, head_out);
        }
        return added;
    }

    auto emit = [&](const Env<T> &env) {
        added |= emit_heads(rule, env, head_out);
    };
    if (!delta) {
        walk_body(rule, rule.full_order, 0, root, trail, cols_stack,
                  key_stack, 0, false, emit);
        return added;
    }

    for (std::size_t i = 0; i < rule.body.size(); ++i) {
        const auto *atom = std::get_if<PosAtom<T>>(&rule.body[i]);
        if (atom == nullptr || !atom->spec.view.has_recent(atom->spec.view.obj))
            continue;
        walk_body(rule, rule.delta_orders[i], 0, root, trail, cols_stack,
                  key_stack, i, true, emit);
    }
    return added;
}

template <class T>
void note_term_vars(const AtomSpec<T> &spec, int &max_var) {
    for (const auto &term : spec.terms)
        if (const auto *var = std::get_if<VarRef>(&term))
            max_var = std::max(max_var, var->id);
}

template <class T>
void note_spec_vars(const AtomSpec<T> &spec, std::vector<char> &bound) {
    for (const auto &term : spec.terms)
        if (const auto *var = std::get_if<VarRef>(&term))
            if (var->id >= 0 && static_cast<std::size_t>(var->id) < bound.size())
                bound[var->id] = 1;
}

inline bool var_is_bound(int id, const std::vector<char> &bound) {
    return id < 0 || (static_cast<std::size_t>(id) < bound.size() && bound[id]);
}

template <class T>
bool item_is_ready(const BodyItem<T> &item, const std::vector<char> &bound) {
    return std::visit(
        [&](const auto &entry) {
            using E = std::remove_cvref_t<decltype(entry)>;
            if constexpr (std::is_same_v<E, PosAtom<T>>) {
                return false;
            } else if constexpr (std::is_same_v<E, NegAtom<T>>) {
                for (const auto &term : entry.spec.terms)
                    if (const auto *var = std::get_if<VarRef>(&term))
                        if (!var_is_bound(var->id, bound))
                            return false;
                return true;
            } else if constexpr (std::is_same_v<E, SetFilter<T>>) {
                return var_is_bound(entry.var, bound);
            } else if constexpr (std::is_same_v<E, LambdaGuard<T>>) {
                return var_is_bound(entry.var, bound);
            } else if constexpr (std::is_same_v<E, ExprGuard<T>>) {
                for (int id : entry.ids)
                    if (!var_is_bound(id, bound))
                        return false;
                return true;
            } else if constexpr (std::is_same_v<E, CompareItem>) {
                return var_is_bound(entry.a, bound) &&
                       var_is_bound(entry.b, bound);
            } else if constexpr (std::is_same_v<E, ConstCmpItem<T>>) {
                return var_is_bound(entry.var, bound);
            }
            return false;
        },
        item);
}

template <class T>
int positive_score(const AtomSpec<T> &spec, const std::vector<char> &bound) {
    int score = 0;
    for (const auto &term : spec.terms)
        if (const auto *var = std::get_if<VarRef>(&term))
            if (var_is_bound(var->id, bound) && var->id >= 0)
                ++score;
    return score;
}

template <class T>
std::vector<std::size_t> build_order(const Rule<T> &rule, std::size_t source,
                                     bool has_source) {
    std::vector<char> bound(rule.num_vars, 0);
    std::vector<char> used(rule.body.size(), 0);
    std::vector<std::size_t> order;
    order.reserve(rule.body.size());

    if (has_source) {
        order.push_back(source);
        used[source] = 1;
        if (const auto *atom = std::get_if<PosAtom<T>>(&rule.body[source]))
            note_spec_vars(atom->spec, bound);
    }

    while (order.size() < rule.body.size()) {
        bool added = false;
        for (std::size_t i = 0; i < rule.body.size(); ++i) {
            if (used[i] || std::holds_alternative<PosAtom<T>>(rule.body[i]))
                continue;
            if (item_is_ready(rule.body[i], bound)) {
                order.push_back(i);
                used[i] = 1;
                added = true;
            }
        }
        if (added)
            continue;

        int best = -1;
        int best_score = -1;
        for (std::size_t i = 0; i < rule.body.size(); ++i) {
            if (used[i])
                continue;
            const auto *atom = std::get_if<PosAtom<T>>(&rule.body[i]);
            if (atom == nullptr)
                continue;
            const int score = positive_score(atom->spec, bound);
            if (score > best_score) {
                best_score = score;
                best = static_cast<int>(i);
            }
        }
        if (best >= 0) {
            order.push_back(static_cast<std::size_t>(best));
            used[static_cast<std::size_t>(best)] = 1;
            note_spec_vars(
                std::get<PosAtom<T>>(rule.body[static_cast<std::size_t>(best)])
                    .spec,
                bound);
            continue;
        }

        for (std::size_t i = 0; i < rule.body.size(); ++i) {
            if (used[i])
                continue;
            order.push_back(i);
            used[i] = 1;
        }
    }
    return order;
}

template <class T> void build_orders(Rule<T> &rule) {
    rule.full_order = build_order(rule, 0, false);
    rule.delta_orders.assign(rule.body.size(), {});
    for (std::size_t i = 0; i < rule.body.size(); ++i)
        if (std::holds_alternative<PosAtom<T>>(rule.body[i]))
            rule.delta_orders[i] = build_order(rule, i, true);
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
                } else if constexpr (std::is_same_v<E, SetFilter<T>>) {
                    max_var = std::max(max_var, entry.var);
                } else if constexpr (std::is_same_v<E, LambdaGuard<T>>) {
                    max_var = std::max(max_var, entry.var);
                } else if constexpr (std::is_same_v<E, ExprGuard<T>>) {
                    for (int id : entry.ids)
                        max_var = std::max(max_var, id);
                } else if constexpr (std::is_same_v<E, CompareItem>) {
                    max_var = std::max(max_var, entry.a);
                    max_var = std::max(max_var, entry.b);
                } else if constexpr (std::is_same_v<E, ConstCmpItem<T>>) {
                    max_var = std::max(max_var, entry.var);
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
        build_orders(rule);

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
        auto stored = std::make_shared<Rule<T>>(std::move(rule));
        rules.push_back({[stored] { return eval_rule(*stored, false); },
                         [stored] { return eval_rule(*stored, true); }});
    }

    void solve() {
        for (const auto &stratum : compute_strata()) {
            for (const auto &entry : flush_entries)
                entry.flush(entry.predicate);

            for (std::size_t rule : stratum)
                rules[rule].full();

            bool changed = false;
            for (const auto &entry : flush_entries)
                changed = entry.flush(entry.predicate) || changed;

            while (changed) {
                for (std::size_t rule : stratum)
                    rules[rule].delta();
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
        std::function<bool()> full;
        std::function<bool()> delta;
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
