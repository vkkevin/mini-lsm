#ifndef MINI_LSM_ITERATORS_HPP
#define MINI_LSM_ITERATORS_HPP

#include <concepts>
#include <string>

#include "mini-lsm/kv.hpp"

namespace casual {

template <typename _Iterator>
concept is_storage_iterator = requires(_Iterator iter, _Iterator iter2) {
    { iter.is_valid() } -> std::same_as<bool>;
    { iter.operator*() } -> std::same_as<typename _Iterator::reference>;
    { iter.operator->() } -> std::same_as<typename _Iterator::pointer>;
    { iter.operator++() } -> std::same_as<_Iterator&>;
    { iter.operator++(0) } -> std::same_as<_Iterator>;
    { iter == iter2 } -> std::same_as<bool>;
    { iter != iter2 } -> std::same_as<bool>;
};

template <typename _Iterator>
concept storage_iterator = is_storage_iterator<_Iterator>;

} // namespace casual

#endif /* MINI_LSM_ITERATORS_HPP */