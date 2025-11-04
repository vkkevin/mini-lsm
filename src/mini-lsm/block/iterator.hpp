#ifndef MINI_LSM_BLOCK_ITERATOR_HPP
#define MINI_LSM_BLOCK_ITERATOR_HPP

#include <cstdint>
#include <vector>
#include <span>
#include <memory>

namespace casual {

template <typename _Block>
class block_const_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _Block::value_type;
    using difference_type = std::ptrdiff_t;
    using reference = const value_type&;
    using pointer = const value_type*;
    using key_type = typename _Block::key_type;
    using kv_pair = typename _Block::kv_pair;
    using data_type = typename _Block::data_type;
    using block_type = _Block;
    using self_type = block_const_iterator;

    block_const_iterator() = default;
    block_const_iterator(const std::weak_ptr<block_type>& blk, uint32_t idx)
        : m_block(blk), m_idx(idx) {}
    block_const_iterator(const block_const_iterator&) = default;
    block_const_iterator(block_const_iterator&&) = default;
    ~block_const_iterator() {}

    block_const_iterator& operator=(const block_const_iterator&) = default;
    block_const_iterator& operator=(block_const_iterator&&) = default;

    reference operator*() const {
        if (!m_loaded) {
            const_cast<self_type*>(this)->load();
        }
        return m_kv;
    }
    pointer operator->() const {
        if (!m_loaded) {
            const_cast<self_type*>(this)->load();
        }
        return &m_kv;
    }

    block_const_iterator& operator++() {
        ++m_idx;
        return *this;
    }

    block_const_iterator operator++(int) {
        auto tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_block.lock() == y.m_block.lock() && x.m_idx == y.m_idx;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_block.lock() != y.m_block.lock() || x.m_idx != y.m_idx;
    }

private:
    void load() {
        if (auto blk = m_block.lock(); !blk->load(m_idx, m_kv)) {
            m_loaded = false;
            m_kv = value_type();
        }
    }

private:
    std::weak_ptr<block_type> m_block;
    uint32_t m_idx = 0; // 当前的 kv 索引
    bool m_loaded = false;
    value_type m_kv;
};

} // namespace casual

#endif /* MINI_LSM_BLOCK_ITERATOR_HPP */