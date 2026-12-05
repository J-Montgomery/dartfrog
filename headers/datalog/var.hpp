#pragma once

#include <cstddef>
#include <tuple>
#include <type_traits>
#include <utility>

namespace df::datalog {

template <int N> struct Var {
    static_assert(N >= 0, "Var must be a non-negative index");
    static constexpr int Id = N;

    constexpr operator std::size_t() const noexcept {
        return static_cast<std::size_t>(N);
    }
};

template <class T> struct IsVar : std::false_type {};
template <int N> struct IsVar<Var<N>> : std::true_type {};
template <class T> inline constexpr bool IsVarV = IsVar<T>::value;

template <std::size_t N> static constexpr auto vars() {
    return []<std::size_t... Is>(std::index_sequence<Is...>) {
        return std::make_tuple(Var<static_cast<int>(Is)>{}...);
    }(std::make_index_sequence<N>{});
}

template <std::size_t N> inline constexpr auto VarsV = vars<N>();

template <typename T>
inline constexpr int VarIdV = std::remove_cvref_t<T>::Id;

}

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
