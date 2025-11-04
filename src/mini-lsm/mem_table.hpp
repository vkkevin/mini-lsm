#ifndef MINI_LSM_MEM_TABLE_HPP
#define MINI_LSM_MEM_TABLE_HPP

#include <cstdint>
#include <span>
#include <string>
#include <compare>
#include <cstring>
#include <atomic>
#include <utility>
#include <shared_mutex>

#include "mini-lsm/kv.hpp"
#include "mini-lsm/skip_list.hpp"
#include "mini-lsm/table/builder.hpp"
#include "mini-lsm/wal.hpp"

namespace casual {

template <typename _MemTable>
class mem_table_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _MemTable::kv_pair;
    using difference_type = std::ptrdiff_t;
    using reference = value_type&;
    using pointer = value_type*;
    using key_type = typename _MemTable::key_type;
    using data_type = typename _MemTable::data_type;
    using kv_pair = typename _MemTable::kv_pair;
    using map_type = typename _MemTable::map_type;
    using map_iterator = typename _MemTable::map_iterator;
    using self_type = mem_table_iterator;

public:
    mem_table_iterator() {}
    mem_table_iterator(const map_iterator& current): m_current(current) {}
    mem_table_iterator(map_iterator&& current): m_current(std::move(current)) {}
    mem_table_iterator(const mem_table_iterator&) = default;
    mem_table_iterator(mem_table_iterator&&) = default;
    ~mem_table_iterator() {}

    mem_table_iterator& operator=(const mem_table_iterator&) = default;
    mem_table_iterator& operator=(mem_table_iterator&&) = default;

    reference operator*() const { return *m_current; }
    pointer operator->() const { return m_current.operator->(); }

    mem_table_iterator& operator++() {
        ++m_current;
        return *this;
    }

    mem_table_iterator operator++(int) {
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
    map_iterator m_current;
};

template <typename _MemTable>
class mem_table_const_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = typename _MemTable::kv_pair;
    using difference_type = std::ptrdiff_t;
    using reference = const value_type&;
    using pointer = const value_type*;
    using key_type = typename _MemTable::key_type;
    using data_type = typename _MemTable::data_type;
    using kv_pair = typename _MemTable::kv_pair;
    using map_type = typename _MemTable::map_type;
    using map_iterator = typename _MemTable::map_const_iterator;
    using iterator = mem_table_iterator<_MemTable>;
    using self_type = mem_table_const_iterator;

public:
    mem_table_const_iterator() {}
    mem_table_const_iterator(const map_iterator& current): m_current(current) {}
    mem_table_const_iterator(map_iterator&& current): m_current(std::move(current)) {}
    mem_table_const_iterator(const mem_table_const_iterator&) = default;
    mem_table_const_iterator(mem_table_const_iterator&&) = default;
    ~mem_table_const_iterator() {}

    mem_table_const_iterator& operator=(const mem_table_const_iterator&) = default;
    mem_table_const_iterator& operator=(mem_table_const_iterator&&) = default;

    iterator get_const_cast() const {
        return iterator(static_cast<typename iterator::map_iterator>(m_current));
    }

    reference operator*() const { return *m_current; }
    pointer operator->() const { return m_current.operator->(); }

    mem_table_const_iterator& operator++() {
        ++m_current;
        return *this;
    }

    mem_table_const_iterator operator++(int) {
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
    map_iterator m_current;
};

class mem_table {
public:
    using key_type = lsm_key;
    using data_type = lsm_data;
    using kv_pair = lsm_kv_pair;
    using map_type = skip_list<key_type, data_type>;
    using map_iterator = typename map_type::iterator;
    using map_const_iterator = typename map_type::const_iterator;
    using iterator = mem_table_iterator<mem_table>;
    using const_iterator = mem_table_const_iterator<mem_table>;

public:
    static constexpr int s_skip_list_max_level = 16;

    static std::shared_ptr<mem_table> create(uint32_t id) {
        return std::make_shared<mem_table>(id);
    }

    static std::shared_ptr<mem_table>
    create_with_wal(uint32_t id, const std::string& path) {
        auto table = std::make_shared<mem_table>(id);
        if (!table->m_wal.create(path)) {
            return nullptr;
        }
        table->m_enable_wal = true;
        return table;
    }

    static std::shared_ptr<mem_table>
    recover_from_wal(uint32_t id, const std::string& path) {
        auto table = std::make_shared<mem_table>(id);
        auto res = table->m_wal.recovery(path, table->m_map);
        if (!res.first) {
            return nullptr;
        }
        table->m_enable_wal = true;
        table->m_approximate_size = res.second;
        return table;
    }

public:
    mem_table(uint32_t id): m_id(id), m_map(s_skip_list_max_level) {}
    ~mem_table() { m_map.clear(); }

    uint32_t id() const { return m_id; }
    void set_id(uint32_t id) { m_id = id; }
    bool empty() const { return m_map.empty(); }
    std::size_t size() const { return m_map.size(); }
    uint32_t approximate_size() const { 
        return m_approximate_size.load(std::memory_order_relaxed);
    }

    iterator begin() { return iterator(m_map.begin()); }
    iterator end() { return iterator(m_map.end()); }
    iterator find(const std::string& key) {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return iterator(m_map.find(key));
    }

    const_iterator cbegin() { return const_iterator(m_map.cbegin()); }
    const_iterator cend() { return const_iterator(m_map.cend()); }
    const_iterator cfind(const std::string& key) {
        std::shared_lock<std::shared_mutex> lock(m_mutex);
        return const_iterator(m_map.cfind(key));
    }

    bool put(const std::string& key, const std::string& payload) {
        return put(key, data_type{
            .state = data_type::PAYLOAD,
            .payload = payload
        });
    }

    bool remove(const std::string& key) {
        return put(key, data_type{
            .state = data_type::DELETION
        });
    }

    bool sync_wal() {
        if (m_enable_wal) {
            return m_wal.sync();
        }
        return true;
    }

    // 刷新到 SST 中
    bool flush(ss_table_builder* builder) {
        for(auto iter = m_map.cbegin(); iter != m_map.cend(); ++iter) {
            builder->add((*iter).first, (*iter).second);
        }
        return true;
    }

private:
    bool put(const key_type& key, const data_type& data) {
        if (m_enable_wal) {
            if (!m_wal.put(key, data)) {
                return false;
            }
        }
        std::lock_guard<std::shared_mutex> lock(m_mutex);
        if (auto iter = m_map.find(key); iter != m_map.end()) {
            m_approximate_size.fetch_sub(
                key.size() + (*iter).second.size(), std::memory_order_relaxed
            );
            (*iter).second = data;
        } else {
            m_map.emplace(key, std::move(data));
        }
        m_approximate_size.fetch_add(
            key.size() + data.size(), std::memory_order_relaxed
        );
        return true;
    }

private:
    uint32_t m_id = 0;
    map_type m_map;
    std::shared_mutex m_mutex;
    std::atomic<uint32_t> m_approximate_size = 0;
    bool m_enable_wal = false;
    wal<map_type> m_wal;
};

} // namespace casual

#endif /* MINI_LSM_MEM_TABLE_HPP */