#ifndef MINI_LSM_SS_TABLE_ITERATOR_HPP
#define MINI_LSM_SS_TABLE_ITERATOR_HPP

#include <cstdint>
#include <vector>
#include <span>
#include <memory>

namespace casual {

template <typename _SsTable>
class ss_table_const_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _SsTable::value_type;
    using difference_type = std::ptrdiff_t;
    using reference = const value_type&;
    using pointer = const value_type*;
    using key_type = typename _SsTable::key_type;
    using kv_pair = typename _SsTable::kv_pair;
    using data_type = typename _SsTable::data_type;
    using block_type = typename _SsTable::block_type;
    using block_const_iterator = typename _SsTable::block_const_iterator;
    using table_type = _SsTable;
    using self_type = ss_table_const_iterator;

    ss_table_const_iterator() = default;
    ss_table_const_iterator(
        const std::weak_ptr<table_type>& table, uint32_t idx, 
        block_const_iterator current, block_const_iterator end
    ): m_table(table), m_idx(idx), m_current(current), m_end(end) {}
    ss_table_const_iterator(const ss_table_const_iterator&) = default;
    ss_table_const_iterator(ss_table_const_iterator&&) = default;
    ~ss_table_const_iterator() {}

    ss_table_const_iterator& operator=(const ss_table_const_iterator&) = default;
    ss_table_const_iterator& operator=(ss_table_const_iterator&&) = default;

    reference operator*() const { return *m_current; }
    pointer operator->() const { return m_current.operator->(); }

    ss_table_const_iterator& operator++() {
        if (++m_current == m_end) {
            ++m_idx;
            auto table = m_table.lock();
            if (auto blk = table->read_block_cached(m_idx); blk != nullptr) {
                m_current = blk->cbegin();
                m_end = blk->cend();
            } else {
                m_current = block_const_iterator();
                m_end = block_const_iterator();
            }
        }
        return *this;
    }

    ss_table_const_iterator operator++(int) {
        auto tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_table.lock() == y.m_table.lock() && 
            x.m_idx == y.m_idx && x.m_current == y.m_current;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_table.lock() != y.m_table.lock() || 
            x.m_idx != y.m_idx || x.m_current != y.m_current;
    }

private:
    std::weak_ptr<table_type> m_table;
    uint32_t m_idx = 0;
    block_const_iterator m_current;
    block_const_iterator m_end;
};

} // namespace casual

#endif /* MINI_LSM_SS_TABLE_ITERATOR_HPP */