#ifndef MINI_LSM_BINARY_MERGE_ITERATOR_HPP
#define MINI_LSM_BINARY_MERGE_ITERATOR_HPP

#include "mini-lsm/iterators.hpp"

namespace casual {

template <typename _Iterator1, typename _Iterator2>
class binary_merge_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _Iterator1::value_type;
    using difference_type = typename _Iterator1::difference_type;
    using reference = typename _Iterator1::reference;
    using pointer = typename _Iterator1::pointer;
    using key_type = typename _Iterator1::key_type;
    using data_type = typename _Iterator1::data_type;
    using kv_pair = typename _Iterator1::kv_pair;
    using inner_iterator1 = _Iterator1;
    using inner_iterator2 = _Iterator2;
    using self_type = binary_merge_iterator;
    
    static_assert(std::is_same_v<typename inner_iterator1::key_type, typename inner_iterator2::key_type>);
    static_assert(std::is_same_v<typename inner_iterator1::value_type, typename inner_iterator2::value_type>);
    static_assert(std::is_same_v<typename inner_iterator1::kv_pair, typename inner_iterator2::kv_pair>);

public:
    binary_merge_iterator() = default;
    binary_merge_iterator(
        const inner_iterator1& iter1_current, const inner_iterator2& iter2_current
    ): m_iter1_current(iter1_current), m_iter2_current(iter2_current) {
        skip_inner_iterator2();
        m_first_iter = next_is_first();
    }
    binary_merge_iterator(
        inner_iterator1&& iter1_current, inner_iterator2&& iter2_current
    ): m_iter1_current(std::move(iter1_current)), m_iter2_current(std::move(iter2_current)) {
        skip_inner_iterator2();
        m_first_iter = next_is_first();
    }
    binary_merge_iterator(
        const inner_iterator1& iter1_current, const inner_iterator1& iter1_end,
        const inner_iterator2& iter2_current, const inner_iterator2& iter2_end
    ): m_iter1_current(iter1_current), m_iter1_end(iter1_end),
        m_iter2_current(iter2_current), m_iter2_end(iter2_end) {
        skip_inner_iterator2();
        m_first_iter = next_is_first();
    }
    binary_merge_iterator(
        inner_iterator1&& iter1_current, inner_iterator1&& iter1_end, 
        inner_iterator2&& iter2_current, inner_iterator2&& iter2_end
    ): m_iter1_current(std::move(iter1_current)), m_iter1_end(std::move(iter1_end)),
        m_iter2_current(std::move(iter2_current)), m_iter2_end(std::move(iter2_end)) {
        skip_inner_iterator2();
        m_first_iter = next_is_first();
    }
    binary_merge_iterator(const binary_merge_iterator&) = default;
    binary_merge_iterator(binary_merge_iterator&&) = default;
    ~binary_merge_iterator() {}

    binary_merge_iterator& operator=(const binary_merge_iterator&) = default;
    binary_merge_iterator& operator=(binary_merge_iterator&&) = default;

    bool is_valid() const {
        return iter1_is_valid() || iter2_is_valid();
    }

    reference operator*() const {
        return m_first_iter ? *m_iter1_current : *m_iter2_current;
    }
    pointer operator->() const {
        return m_first_iter ? m_iter1_current.operator->() : m_iter2_current.operator->();
    }

    binary_merge_iterator& operator++() {
        if (m_first_iter) {
            ++m_iter1_current;
        } else {
            ++m_iter2_current;
        }
        skip_inner_iterator2();
        m_first_iter = next_is_first();
        return *this;
    }

    binary_merge_iterator operator++(int) {
        auto tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_iter1_current == y.m_iter1_current && 
            x.m_iter2_current == y.m_iter2_current && 
            x.m_first_iter == y.m_first_iter;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_iter1_current != y.m_iter1_current || 
            x.m_iter2_current != y.m_iter2_current || 
            x.m_first_iter != y.m_first_iter;
    }

private:
    bool iter1_is_valid() const {
        if constexpr (is_storage_iterator<inner_iterator1>) {
            return m_iter1_current.is_valid();
        } else {
            return m_iter1_current != m_iter1_end;
        }
    }

    bool iter2_is_valid() const {
        if constexpr (is_storage_iterator<inner_iterator2>) {
            return m_iter2_current.is_valid();
        } else {
            return m_iter2_current != m_iter2_end;
        }
    }

    void skip_inner_iterator2() {
        if (
            iter1_is_valid() && iter2_is_valid() && 
            (*m_iter1_current).first == (*m_iter2_current).first
        ) {
            ++m_iter2_current;
        }
    }

    bool next_is_first() {
        if (!iter1_is_valid()) return false;
        if (!iter2_is_valid()) return true;
        return (*m_iter1_current).first < (*m_iter2_current).first;
    }

private:
    inner_iterator1 m_iter1_current;
    inner_iterator1 m_iter1_end;
    inner_iterator2 m_iter2_current;
    inner_iterator2 m_iter2_end;
    bool m_first_iter = true;
};

template <typename _Iterator1, typename _Iterator2>
binary_merge_iterator(const _Iterator1&, const _Iterator2&) -> binary_merge_iterator<_Iterator1, _Iterator2>;

template <typename _Iterator1, typename _Iterator2>
binary_merge_iterator(_Iterator1&&, _Iterator2&&) -> binary_merge_iterator<_Iterator1, _Iterator2>;

} // namespace casual

#endif /* MINI_LSM_BINARY_MERGE_ITERATOR_HPP */