#ifndef MINI_LSM_LSM_ITERATOR_HPP
#define MINI_LSM_LSM_ITERATOR_HPP

#include "mini-lsm/iterators/binary_merge_iterator.hpp"
#include "mini-lsm/iterators/merge_iterator.hpp"
#include "mini-lsm/iterators/concat_iterator.hpp"
#include "mini-lsm/mem_table.hpp"
#include "mini-lsm/table.hpp"

namespace casual {

using lsm_const_iterator_inner = binary_merge_iterator<
    binary_merge_iterator<
        merge_iterator<typename mem_table::const_iterator>, 
        merge_iterator<typename ss_table::const_iterator>
    >,
    merge_iterator<concat_iterator>
>;

class lsm_const_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename lsm_const_iterator_inner::value_type;
    using difference_type = typename lsm_const_iterator_inner::difference_type;
    using reference = typename lsm_const_iterator_inner::reference;
    using pointer = typename lsm_const_iterator_inner::pointer;
    using key_type = typename lsm_const_iterator_inner::key_type;
    using data_type = typename lsm_const_iterator_inner::data_type;
    using kv_pair = typename lsm_const_iterator_inner::kv_pair;
    using self_type = lsm_const_iterator;

public:
    lsm_const_iterator() = default;
    lsm_const_iterator(const lsm_const_iterator_inner& current)
        : m_current(current) {}
    lsm_const_iterator(lsm_const_iterator_inner&& current)
        : m_current(std::move(current)) {}
    lsm_const_iterator(const lsm_const_iterator&) = default;
    lsm_const_iterator(lsm_const_iterator&&) = default;
    ~lsm_const_iterator() {}

    lsm_const_iterator& operator=(const lsm_const_iterator&) = default;
    lsm_const_iterator& operator=(lsm_const_iterator&&) = default;

    bool is_valid() const { return m_current.is_valid(); }
    
    reference operator*() const { return *m_current; }
    pointer operator->() const { return m_current.operator->(); }

    lsm_const_iterator& operator++() {
        ++m_current;
        skip_deletion();
        return *this;
    }

    lsm_const_iterator operator++(int) {
        auto tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_current == y.m_current;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_current != y.m_current;
    }

private:
    void skip_deletion() {
        while (m_current.is_valid() && (*m_current).second.is_deletion()) {
            ++m_current;
        }
    }

private:
    lsm_const_iterator_inner m_current;
};

} // namespace casual

#endif /* MINI_LSM_LSM_ITERATOR_HPP */