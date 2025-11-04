#ifndef LRU_CACHE_HPP
#define LRU_CACHE_HPP

#include <cstdint>
#include <unordered_map>
#include <deque>
#include <list>
#include <memory>
#include <functional>
#include <optional>

namespace casual
{

template <typename _Key, typename _Value>
class lru_cache_t
{
public:
    using key_type = _Key;
    using value_type = _Value;
    using take_value_func = std::function<std::optional<value_type>(key_type)>;

private:
    using queue_type = std::list<std::pair<key_type, value_type>>;
    using map_type = std::unordered_map<key_type, typename queue_type::iterator>;

public:
    lru_cache_t(std::size_t capacity): m_capacity(capacity) {}
    ~lru_cache_t() {}

    std::optional<value_type> get(const key_type& key) {
        auto iter = m_iter_map.find(key);
        if (iter != m_iter_map.end()) {
            m_que.splice(m_que.begin(), m_que, iter->second);
            return { (iter->second)->second };
        }
        return std::nullopt;
    }

    void put(const key_type& key, const value_type& value) {
        auto iter = m_iter_map.find(key);
        if (iter != m_iter_map.end()) {
            m_que.splice(m_que.begin(), m_que, iter->second);
            return;
        }

        if (m_que.size() >= m_capacity) {
            m_iter_map.erase(m_que.back().first);
            m_que.pop_back();
        }
        m_que.emplace_front(std::make_pair(key, value));
        m_iter_map[key] = m_que.begin();
    }

    std::optional<value_type> get_with(const key_type& key, const take_value_func& take_value) {
        auto res = this->get(key);
        if (res) {
            return res;
        }
        res = take_value(key);
        if (res) {
            this->put(key, res.value());
            return res;
        }
        return std::nullopt;
    }

    void clear() {
        map_type().swap(m_iter_map);
        queue_type().swap(m_que);
    }

private:
    queue_type m_que;
    map_type m_iter_map;
    std::size_t m_capacity;
};

template <typename _Key, typename _Value>
class io_lru_cache_t
{
public:
    using key_type = _Key;
    using value_type = _Value;
    using take_value_func = std::function<std::optional<value_type>(key_type)>;

private:
    using lru_type = lru_cache_t<key_type, value_type>;

public:
    io_lru_cache_t(): m_lru(0), m_take_value(nullptr) {}
    io_lru_cache_t(std::size_t capacity, const take_value_func& take_value)
        : m_lru(capacity), m_take_value(take_value) {}
    ~io_lru_cache_t() {}

    std::optional<value_type> get(key_type pos) {
        return m_lru.get_with(pos, m_take_value);
    }

    void clear() { m_lru.clear(); }

private:
    lru_type m_lru;
    take_value_func m_take_value;
};

};

#endif /* LRU_CACHE_HPP */