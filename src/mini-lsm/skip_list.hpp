#ifndef MINI_LSM_SKIP_LIST_HPP
#define MINI_LSM_SKIP_LIST_HPP

#include <random>
#include <algorithm>
#include <optional>
#include <memory>

namespace casual {

template <typename _Value>
struct skip_list_node {
    _Value value;
    int level = 0;
    skip_list_node<_Value>* forward[1];

    skip_list_node(int _level): level(_level) { init_forward(); }
    skip_list_node(const _Value& _value, int _level)
        : value(_value), level(_level) { init_forward(); }
    skip_list_node(_Value&& _value, int _level)
        : value(std::move(_value)), level(_level) { init_forward(); }

private:
    void init_forward() {
        for (int i = 0; i < level; ++i) {
            forward[i] = nullptr;
        }
    }
};

template <typename _Value>
class skip_list_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = _Value;
    using difference_type = std::ptrdiff_t;
    using reference = value_type&;
    using pointer = value_type*;
    using node_type = skip_list_node<_Value>;
    using self_type = skip_list_iterator;

public:
    skip_list_iterator(): m_node(nullptr) {}
    skip_list_iterator(node_type* node): m_node(node) {}
    skip_list_iterator(const skip_list_iterator&) = default;
    skip_list_iterator(skip_list_iterator&&) = default;
    ~skip_list_iterator() {}

    skip_list_iterator& operator=(const skip_list_iterator&) = default;
    skip_list_iterator& operator=(skip_list_iterator&&) = default;

    int level() { return m_node->level; }

    reference operator*() { return m_node->value; }
    pointer operator->() { return &m_node->value; }

    self_type& operator++() {
        if (m_node) m_node = m_node->forward[0];
        return *this;
    }

    self_type& operator++(int) {
        self_type tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_node == y.m_node;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_node != y.m_node;
    }

private:
    node_type* m_node;
};

template <typename _Value>
class skip_list_const_iterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = _Value;
    using difference_type = std::ptrdiff_t;
    using reference = const value_type&;
    using pointer = const value_type*;
    using node_type = skip_list_node<_Value>;
    using self_type = skip_list_const_iterator;
    using iterator = skip_list_iterator<_Value>;

public:
    skip_list_const_iterator(): m_node(nullptr) {}
    skip_list_const_iterator(node_type* node): m_node(node) {}
    skip_list_const_iterator(const skip_list_const_iterator&) = default;
    skip_list_const_iterator(skip_list_const_iterator&&) = default;
    ~skip_list_const_iterator() {}

    skip_list_const_iterator& operator=(const skip_list_const_iterator&) = default;
    skip_list_const_iterator& operator=(skip_list_const_iterator&&) = default;

    int level() const { return m_node->level; }

    iterator get_const_cast() {
        return iterator(static_cast<typename iterator::node_type*>(m_node));
    }

    reference operator*() const { return m_node->value; }
    pointer operator->() const { return &m_node->value; }

    self_type& operator++() {
        if (m_node) m_node = m_node->forward[0];
        return *this;
    }

    self_type& operator++(int) {
        self_type tmp = *this;
        ++(*this);
        return tmp;
    }

    friend bool operator==(const self_type& x, const self_type& y) {
        return x.m_node == y.m_node;
    }

    friend bool operator!=(const self_type& x, const self_type& y) {
        return x.m_node != y.m_node;
    }

private:
    node_type* m_node;
};

template <typename _Key, typename _Tp, typename _Compare = std::less<_Key>>
class skip_list {
public:
    using key_type = _Key;
    using value_type = std::pair<_Key, _Tp>;
    using key_compare = _Compare;
    using data_type = _Tp;
    using mapped_type = _Tp;
    using node_type = skip_list_node<value_type>;
    using iterator = skip_list_iterator<value_type>;
    using const_iterator = skip_list_const_iterator<value_type>;
    struct key_of_value {
        key_type& operator()(value_type& value) const {
            return value.first;
        }
        const key_type& operator()(const value_type& value) const {
            return value.first;
        }
    };
    struct value_compare {
        key_compare comp;
        bool operator()(const value_type& value1, const value_type& value2) const {
            return comp(key_of_value()(value1), key_of_value()(value2));
        }
    };

public:
    skip_list(int max_level): m_max_level(max_level) {
        m_head = create_node(max_level);
    }
    ~skip_list() {
        clear();
        destroy_node(m_head);
    }

    iterator begin() { return iterator(m_head->forward[0]); }
    iterator end() { return iterator(); }
    const_iterator cbegin() const { return const_iterator(m_head->forward[0]); }
    const_iterator cend() const { return const_iterator(); }

    bool empty() const { return m_count == 0; }

    std::size_t size() const { return m_count; }

    std::pair<iterator, bool> insert(const value_type& value) {
        return _insert(std::forward<value_type>(value));
    }

    std::pair<iterator, bool> insert(value_type&& value) {
        return _insert(std::forward<value_type>(value));
    }

    template <typename... _Args>
    std::pair<iterator, bool> emplace(_Args&&... _args) {
        if constexpr (sizeof...(_args) == 2) {
            return _insert(std::make_pair(std::forward<_Args>(_args)...));
        } else {
            return _insert(std::forward<_Args>(_args)...);
        }
    }

    iterator erase(const key_type& key) {
        node_type* remove_node = nullptr;
        node_type* cur = m_head;
        for (int i = m_max_level - 1; i >= 0; --i) {
            while (cur->forward[i] && m_compare(key_of_value()(cur->forward[i]->value), key)) {
                cur = cur->forward[i];
            }
            if (cur->forward[i] && !m_compare(key, key_of_value()(cur->forward[i]->value))) {
                remove_node = cur->forward[i];
                cur->forward[i] = cur->forward[i]->forward[i];
            }
        }
        if (remove_node != nullptr) {
            destroy_node(remove_node);
            --m_count;
        }
        return iterator(cur->forward[0]);
    }

    iterator find(const key_type& key) {
        return this->cfind(key).get_const_cast();
    }

    const_iterator cfind(const key_type& key) const {
        node_type* cur = m_head;
        for (int i = m_max_level - 1; i >= 0; --i) {
            while (cur->forward[i] && m_compare(key_of_value()(cur->forward[i]->value), key)) {
                cur = cur->forward[i];
            }
            if (cur->forward[i] && !m_compare(key, key_of_value()(cur->forward[i]->value))) {
                return const_iterator(cur->forward[i]);
            }
        }
        return this->cend();
    }

    value_type& operator[](const key_type& key) {
        if (iterator iter = find(key); iter != end()) {
            return *iter;
        }
        return *(insert(key, value_type()).first);
    }

    value_type& at(const key_type& key) {
        iterator iter = find(key);
        if (iter == end()) {
            std::out_of_range(__N("skip_list::at"));
        }
        return *iter;
    }

    void clear() {
        while (m_head->forward[0]) {
            node_type* tmp = m_head->forward[0];
            m_head->forward[0] = m_head->forward[0]->forward[0];
            destroy_node(tmp);
        }
        for (int i = m_max_level - 1; i >= 0; --i) {
            m_head->forward[i] = nullptr;
        }
        m_count = 0;
    }

private:
    node_type* alloc_node(int level) {
        return static_cast<node_type*>(
            ::malloc(sizeof(node_type) + (level - 1) * sizeof(node_type*))
        );
    }

    node_type* create_node(int level) {
        node_type* node = alloc_node(level);
        return std::construct_at((node), level);
    }

    template <typename _Value1>
    node_type* create_node(_Value1&& value, int level) {
        node_type* node = alloc_node(level);
        return std::construct_at(
            node, std::forward<_Value1>(value), level
        );
    }

    void destroy_node(node_type* node) {
        std::destroy_at(node);
        ::free(node);
    }

    int gen_level() const {
        static std::random_device rd;
        static std::mt19937 gen(rd());
        static std::uniform_int_distribution<> distrib(1, m_max_level - 1);
        return distrib(gen);
    }

    template <typename _Value1>
    std::pair<iterator, bool> _insert(_Value1&& value) {
        const key_type& key = key_of_value()(value);
        int level = gen_level();
        node_type* node = nullptr;
        if (m_head->forward[0] == nullptr) {
            node = create_node(std::forward<_Value1>(value), level);
            for (int i = 0; i < level; ++i) {
                m_head->forward[i] = node;
            }
        } else {
            node_type** update = new node_type*[m_max_level];
            node_type* cur = m_head;
            for (int i = m_max_level - 1; i >= 0; --i) {
                while (cur->forward[i] && m_compare(key_of_value()(cur->forward[i]->value), key)) {
                    cur = cur->forward[i];
                }
                update[i] = cur;
            }
            if (cur->forward[0] && !m_compare(key, key_of_value()(cur->forward[0]->value))) {
                delete[] update;
                return { end(), false };
            }
            
            node = create_node(std::forward<_Value1>(value), level);
            for (int i = level - 1; i >= 0; --i) {
                node->forward[i] = update[i]->forward[i];
                update[i]->forward[i] = node;
            }
            delete[] update;
        }
        ++m_count;
        return { iterator(node), true };
    }

private:
    node_type* m_head = nullptr;
    int m_max_level = 0;
    std::size_t m_count = 0;
    key_compare m_compare;
};

} // namespace casual

#endif /* MINI_LSM_SKIP_LIST_HPP */