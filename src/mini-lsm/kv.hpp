#ifndef MINI_LSM_KV_HPP
#define MINI_LSM_KV_HPP

#include <string>

#include "mini-lsm/bound.hpp"

namespace casual {

using lsm_key = std::string;
struct lsm_data {
    enum { DELETION, PAYLOAD } state_type;
    using payload_type = std::string;

    uint16_t state; // 对应上述枚举
    payload_type payload;

    std::size_t size() const { return sizeof(state) + payload.size(); }
    bool is_deletion() const { return state == DELETION; }
};
using lsm_kv_pair = std::pair<lsm_key, lsm_data>;

static inline const lsm_key& lsm_key_of_kv(const lsm_kv_pair& kv) {
    return kv.first;
}
static inline lsm_key& lsm_key_of_kv(lsm_kv_pair& kv) {
    return kv.first;
}
static inline const lsm_data& lsm_data_of_kv(const lsm_kv_pair& kv) {
    return kv.second;
}
static inline lsm_data& lsm_data_of_kv(lsm_kv_pair& kv) {
    return kv.second;
}

static inline uint32_t lsm_hash_key(const lsm_key& key) {
    return static_cast<uint32_t>(std::hash<lsm_key>{}(key));
}

template <typename _Key>
bool lsm_range_overlap(
    const _Key& key_begin, const _Key& key_end,
    const bound<_Key>& table_begin, const bound<_Key>& table_end
) {
    return !(
        !bound<_Key>::above(key_end, table_begin) ||
        !bound<_Key>::below(key_begin, table_end)
    );
}

template <typename _Key>
bool lsm_range_overlap(
    const _Key& key_begin, const _Key& key_end, 
    const _Key& table_begin, const _Key& table_end
) {
    return !(key_end < table_begin || key_begin > table_end);
}

template <typename _Key>
bool lsm_key_within(
    const _Key& key, 
    const bound<_Key>& table_begin, 
    const bound<_Key>& table_end
) {
    return bound<_Key>::in(key, table_begin, table_end);
}

template <typename _Key>
bool lsm_key_within(
    const _Key& key, 
    const _Key& table_begin, 
    const _Key& table_end
) {
    return table_begin <= key && key <= table_end;
}

} // namespace casual

#endif /* MINI_LSM_KV_HPP */