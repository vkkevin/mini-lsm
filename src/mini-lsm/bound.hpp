#ifndef MINI_LSM_BOUND_HPP
#define MINI_LSM_BOUND_HPP

#include <compare>
#include <string>

namespace casual {

template <typename T>
struct bound_compare {
    std::strong_ordering operator() (const T& x, const T& y) const {
        return x <=> y;
    }
};

template <typename T, typename _Compare = bound_compare<T>>
struct bound {
    using value_type = T;
    using compare_type = _Compare;
    enum kind_type { UNBOUNDED, INCLUDED, EXCLUDED };

    kind_type kind;
    value_type value;

    explicit bound(kind_type _kind): kind(_kind), value() {}
    bound(kind_type _kind, const value_type& _value)
        : kind(_kind), value(_value) {}
    bound(const bound&) = default;
    bound(bound&&) = default;
    bound& operator=(const bound&) = default;
    bound& operator=(bound&&) = default;

    static inline bool above(const value_type& value, const bound& lower) {
        auto res = compare_type()(value, lower.value);
        switch (lower.kind) {
        case bound::INCLUDED: if (res == std::strong_ordering::less) return false;
        case bound::EXCLUDED: if (res != std::strong_ordering::greater) return false;
        }
        return true;
    }

    static inline bool below(const value_type& value, const bound& upper) {
        auto res = compare_type()(value, upper.value);
        switch (upper.kind) {
        case bound::INCLUDED: if (res == std::strong_ordering::greater) return false;
        case bound::EXCLUDED: if (res != std::strong_ordering::less) return false;
        }
        return true;
    }

    static inline bool in(const value_type& value, const bound& lower, const bound& upper) {
        return above(value, lower) && below(value, upper);
    }
};

using lsm_bound = bound<std::string>;

} // namespace casual

#endif /* MINI_LSM_BOUND_HPP */