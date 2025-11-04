#ifndef MINI_LSM_MERGE_ITERATOR_HPP
#define MINI_LSM_MERGE_ITERATOR_HPP

#include <queue>
#include <vector>

#include "mini-lsm/iterators.hpp"

namespace casual {

template <typename _Iterator>
class merge_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _Iterator::value_type;
    using difference_type = typename _Iterator::difference_type;
    using reference = typename _Iterator::reference;
    using pointer = typename _Iterator::pointer;
    using key_type = typename _Iterator::key_type;
    using data_type = typename _Iterator::data_type;
    using kv_pair = typename _Iterator::kv_pair;
    using inner_iterator = _Iterator;
    struct compare_item {
        inner_iterator current;
        inner_iterator end;
        uint32_t idx = 0;
        compare_item() {}
        compare_item(
            const inner_iterator &_current, 
            const inner_iterator &_end, uint32_t _idx
        ): current(_current), end(_end), idx(_idx) {}
        bool operator>(const compare_item& other) const {
            auto res = (*current).first <=> (*other.current).first;
            if (res == std::strong_ordering::equal) {
                return idx > other.idx;
            }
            return res == std::strong_ordering::greater;
        }
        bool operator==(const compare_item& other) const {
            return current == other.current && idx == other.idx;
        }
        bool operator!=(const compare_item& other) const {
            return current != other.current || idx != other.idx;
        }
        const key_type& key() const { return (*current).first; }
        const data_type& data() const { return (*current).second; }
        bool is_valid() const {
            if constexpr (is_storage_iterator<inner_iterator>) {
                return current.is_valid();
            } else {
                return current != end;
            }
        }
        void next() { ++current; }
    };
    using self_type = merge_iterator;
    using heap_type = std::priority_queue<
        compare_item, std::vector<compare_item>, std::greater<compare_item>
    >;

public:
    merge_iterator() = default;
    merge_iterator(
        const std::vector<inner_iterator>& iters
    ) {
        for (uint32_t i = 0; i < iters.size(); ++i) {
            if (iters[i].is_valid()) {
                m_heap.emplace(iters[i], inner_iterator(), i);
            }
        }
        if (!m_heap.empty()) {
            m_current = m_heap.top(); m_heap.pop();
        }
    }
    merge_iterator(
        const std::vector<std::pair<inner_iterator, inner_iterator>>& iters
    ) {
        for (uint32_t i = 0; i < iters.size(); ++i) {
            if (iters[i].first != iters[i].second) {
                m_heap.emplace(iters[i].first, iters[i].second, i);
            }
        }
        if (!m_heap.empty()) {
            m_current = m_heap.top(); m_heap.pop();
        }
    }
    merge_iterator(const merge_iterator&) = default;
    merge_iterator(merge_iterator&&) = default;
    ~merge_iterator() {}

    merge_iterator& operator=(const merge_iterator&) = default;
    merge_iterator& operator=(merge_iterator&&) = default;

    bool is_valid() const {
        return m_current.is_valid() || !m_heap.empty();
    }

    reference operator*() const {
        return *(m_current.current);
    }
    pointer operator->() const {
        return m_current.current.operator->();
    }

    merge_iterator& operator++() {
        next();
        return *this;
    }

    merge_iterator operator++(int) {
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
    void next() {
        while (!m_heap.empty() && m_current.key() == m_heap.top().key()) {
            auto& item = const_cast<compare_item&>(m_heap.top());
            item.next();
            if (item.is_valid()) {
                auto tmp = m_heap.top(); m_heap.pop();
                m_heap.push(tmp);
            } else {
                m_heap.pop();
            }
        }
        m_current.next();
        if (!m_current.is_valid()) {
            if (m_heap.empty()) {
                m_current = compare_item();
            } else {
                m_current = m_heap.top(); m_heap.pop();
            }
        } else {
            if (m_current.is_valid() && m_current.key() > m_heap.top().key()) {
                m_heap.push(m_current);
                m_current = m_heap.top(); m_heap.pop();
            }
        }
    }

private:
    heap_type m_heap;
    compare_item m_current;
};

} // namespace casual

#endif /* MINI_LSM_MERGE_ITERATOR_HPP */