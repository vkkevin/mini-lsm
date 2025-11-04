#ifndef MINI_LSM_CONCAT_ITERATOR_HPP
#define MINI_LSM_CONCAT_ITERATOR_HPP

#include <queue>
#include <vector>

#include "mini-lsm/iterators.hpp"
#include "mini-lsm/table.hpp"

namespace casual {

class concat_iterator {
public:
    using inner_iterator = typename ss_table::const_iterator;
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename inner_iterator::value_type;
    using difference_type = typename inner_iterator::difference_type;
    using reference = typename inner_iterator::reference;
    using pointer = typename inner_iterator::pointer;
    using key_type = typename inner_iterator::key_type;
    using data_type = typename inner_iterator::data_type;
    using kv_pair = typename inner_iterator::kv_pair;
    using self_type = concat_iterator;

    concat_iterator() = default;
    concat_iterator(
        const std::vector<std::shared_ptr<ss_table>>& tables, std::size_t idx
    ): m_tables(tables), m_idx(idx) {
        m_idx = std::min(m_idx, m_tables.size());
        if (!m_tables.empty()) {
            m_current = m_tables[idx]->cbegin();
            m_end = m_tables[idx]->cend();
            move_until_valid();
        }
    }
    concat_iterator(
        std::vector<std::shared_ptr<ss_table>>&& tables, std::size_t idx
    ): m_tables(std::move(tables)), m_idx(idx) {
        m_idx = std::min(m_idx, m_tables.size());
        if (!m_tables.empty()) {
            m_current = m_tables[idx]->cbegin();
            m_end = m_tables[idx]->cend();
            move_until_valid();
        }
    }
    concat_iterator(
        const std::vector<std::shared_ptr<ss_table>>& tables, 
        std::size_t idx, const inner_iterator& current, 
        const inner_iterator& end = inner_iterator()
    ): m_tables(tables), m_idx(idx), m_current(current), m_end(end) {
        m_idx = std::min(m_idx, m_tables.size());
        move_until_valid();
    }
    concat_iterator(
        std::vector<std::shared_ptr<ss_table>>&& tables, 
        std::size_t idx, const inner_iterator& current, 
        const inner_iterator& end = inner_iterator()
    ): m_tables(std::move(tables)), m_idx(idx), 
        m_current(current), m_end(end) {
        m_idx = std::min(m_idx, m_tables.size());
        move_until_valid();
    }
    concat_iterator(const concat_iterator&) = default;
    concat_iterator(concat_iterator&&) = default;
    ~concat_iterator() {}

    concat_iterator& operator=(const concat_iterator&) = default;
    concat_iterator& operator=(concat_iterator&&) = default;

    bool is_valid() const {
        return m_current != m_end;
    }

    reference operator*() const { return *m_current; }
    pointer operator->() const { return m_current.operator->(); }

    concat_iterator& operator++() {
        ++m_current;
        move_until_valid();
        return *this;
    }

    concat_iterator operator++(int) {
        auto tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_idx == y.m_idx && x.m_current == y.m_current;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_idx != y.m_idx || x.m_current != y.m_current;
    }

private:
    void move_until_valid() {
        while (m_current == m_end && (m_idx + 1) < m_tables.size()) {
            ++m_idx;
            m_current = m_tables[m_idx]->cbegin();
            m_end = m_tables[m_idx]->cend();
        }
    }

private:
    std::vector<std::shared_ptr<ss_table>> m_tables;
    std::size_t m_idx = 0;
    inner_iterator m_current;
    inner_iterator m_end;
};

} // namespace casual

#endif /* MINI_LSM_CONCAT_ITERATOR_HPP */