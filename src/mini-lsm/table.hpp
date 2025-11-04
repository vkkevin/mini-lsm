#ifndef MINI_LSM_SS_TABLE_HPP
#define MINI_LSM_SS_TABLE_HPP

#include <vector>
#include <string>
#include <fstream>
#include <span>
#include <memory>
#include <cassert>

#include "mini-lsm/block.hpp"
#include "mini-lsm/block/builder.hpp"
#include "mini-lsm/table/iterator.hpp"
#include "mini-lsm/table/bloom.hpp"
#include "mini-lsm/lru_cache.hpp"

namespace casual {

struct block_meta {
    uint32_t offset;
    std::string first_key;
    std::string last_key;

    static std::vector<uint8_t> encode(const std::vector<block_meta>& block_metas) {
        uint32_t estimated_size = sizeof(uint32_t);
        for (auto&& meta: block_metas) {
            estimated_size += sizeof(uint32_t);
            estimated_size += sizeof(uint16_t);
            estimated_size += meta.first_key.size();
            estimated_size += sizeof(uint16_t);
            estimated_size += meta.last_key.size();
        }

        std::vector<uint8_t> buf(estimated_size);
        auto buf_ptr = buf.data();
        uint32_t count = block_metas.size();
        ::memcpy(buf_ptr, &count, sizeof(uint32_t)); buf_ptr += sizeof(uint32_t);
        for (auto&& meta: block_metas) {
            ::memcpy(buf_ptr, &meta.offset, sizeof(uint32_t)); buf_ptr += sizeof(uint32_t);
            uint16_t size = meta.first_key.size();
            ::memcpy(buf_ptr, &size, sizeof(uint16_t)); buf_ptr += sizeof(uint16_t);
            ::memcpy(buf_ptr, meta.first_key.data(), size); buf_ptr += size;
            size = meta.last_key.size();
            ::memcpy(buf_ptr, &size, sizeof(uint16_t)); buf_ptr += sizeof(uint16_t);
            ::memcpy(buf_ptr, meta.last_key.data(), size); buf_ptr += size;
        }
        return buf;
    }

    static std::vector<block_meta> decode(const std::vector<uint8_t>& buf) {
        auto buf_ptr = buf.data();
        uint32_t count = 0;
        ::memcpy(&count, buf_ptr, sizeof(uint32_t)); buf_ptr += sizeof(uint32_t);

        std::vector<block_meta> block_metas(count);
        for (auto&& meta: block_metas) {
            ::memcpy(&meta.offset, buf_ptr, sizeof(uint32_t)); buf_ptr += sizeof(uint32_t);
            uint16_t size = 0;
            ::memcpy(&size, buf_ptr, sizeof(uint16_t)); buf_ptr += sizeof(uint16_t);
            meta.first_key.resize(size);
            ::memcpy(meta.first_key.data(), buf_ptr, size); buf_ptr += size;
            ::memcpy(&size, buf_ptr, sizeof(uint16_t)); buf_ptr += sizeof(uint16_t);
            meta.last_key.resize(size);
            ::memcpy(meta.last_key.data(), buf_ptr, size); buf_ptr += size;
        }
        return block_metas;
    }
};

class ss_table: public std::enable_shared_from_this<ss_table> {
    friend class ss_table_builder;
public:
    using block_type = block;
    using key_type = typename block_type::key_type;
    using data_type = typename block_type::data_type;
    using kv_pair = typename block_type::kv_pair;
    using value_type = typename block_type::kv_pair;
    using const_iterator = ss_table_const_iterator<ss_table>;
    using block_const_iterator = typename block_type::const_iterator;
    using block_cache_type = lru_cache_t<uint64_t, std::shared_ptr<block_type>>;

public:
    static std::shared_ptr<ss_table> create(
        uint32_t id, block_cache_type* block_cache, const std::string& filepath, const std::vector<uint8_t>& data
    ) {
        {
            std::fstream file(filepath, std::ios::out | std::ios::binary | std::ios::trunc);
            if (!file.is_open()) return nullptr;
            if (!file.write(reinterpret_cast<const char*>(data.data()), data.size()).good()) {
                return nullptr;
            }
            file.flush();
        }
        return ss_table::open(id, block_cache, filepath);
    }

    static std::shared_ptr<ss_table> open(uint32_t id, block_cache_type* block_cache, const std::string& filepath) {
        std::fstream file(filepath, std::ios::in | std::ios::binary);
        if (file.is_open() && file.seekg(0).good()) {
            auto sstable = std::make_shared<ss_table>(id, block_cache, std::move(file));
            if (sstable->load()) {
                return sstable;
            }
        }
        return nullptr;
    }

public:
    ss_table(uint32_t id, block_cache_type* block_cache)
        : m_id(id), m_block_cache(block_cache) {}
    ss_table(uint32_t id, block_cache_type* block_cache, std::fstream&& file)
        : m_id(id), m_file(std::move(file)), m_block_cache(block_cache) {
        assert(m_file.is_open());
        m_file_size = get_file_size();
    }
    ~ss_table() {
        if (m_file.is_open()) {
            m_file.close();
        }
    }

    uint32_t num_of_blocks() const { return m_block_meta.size(); }
    std::string first_key() const { return m_first_key; }
    std::string last_key() const { return m_last_key; }
    uint64_t table_size() const { return m_file_size; }
    uint32_t sst_id() const { return m_id; }
    // uint64_t max_ts() const {}

    const_iterator cbegin() {
        if (auto block = read_block_cached(0); block != nullptr) {
            return const_iterator(
                weak_from_this(), 0, block->cbegin(), block->cend()
            );
        }
        return this->cend();
    }
    const_iterator cend() {
        return const_iterator(
            weak_from_this(), m_block_meta.size(),
            block_const_iterator(), block_const_iterator()
        );
    }
    const_iterator cfind(const key_type& key) {
        if (auto res = find_block_idx(key); res.has_value()) {
            if (auto blk = read_block_cached(res.value()); blk != nullptr) {
                if (auto iter = blk->cfind(key); iter != blk->cend()) {
                    return const_iterator(
                        weak_from_this(), res.value(), iter, blk->cend()
                    );
                }
            }
        }
        return this->cend();
    }

    bool may_contain(const key_type& key) {
        return m_bloom.may_contain(lsm_hash_key(key));
    }

    std::shared_ptr<block_type> read_block(uint32_t block_idx) {
        if (block_idx >= m_block_meta.size()) {
            return nullptr;
        }
        uint32_t begin_offset = m_block_meta[block_idx].offset;
        uint32_t size = 0;
        if ((block_idx + 1) < m_block_meta.size()) {
            size = m_block_meta[block_idx + 1].offset - begin_offset;
        } else {
            size = m_block_meta_offset - begin_offset;
        }

        std::vector<uint8_t> buf(size);
        if (this->read(buf.data(), begin_offset, size)) {
            return block_type::decode(buf);
        }
        return nullptr;
    }

    std::shared_ptr<block_type> read_block_cached(uint32_t block_idx) {
        return m_block_cache->get_with(block_cache_key(block_idx), 
            [this](uint32_t block_idx) -> std::optional<std::shared_ptr<block_type>> {
                if (auto blk = read_block(block_idx); blk != nullptr) {
                    return { blk };
                }
                return std::nullopt;
            }
        ).value_or(nullptr);
    }

    std::optional<uint32_t> find_block_idx(const key_type& key) {
        auto iter = std::lower_bound(m_block_meta.begin(), m_block_meta.end(), key, 
            [](auto&& meta, auto&& key) { return meta.last_key < key; }
        );
        if (iter != m_block_meta.end()) {
            if ((*iter).first_key <= key && key <= (*iter).last_key) {
                return { std::distance(m_block_meta.begin(), iter) };
            }
        }
        return std::nullopt;
    }

private:
    uint64_t block_cache_key(uint32_t block_idx) const {
        return (static_cast<uint64_t>(m_id) << 32) | block_idx;
    }

    uint64_t get_file_size() {
        if (m_file.seekg(0, std::ios::end).good()) {
            return m_file.tellg();
        }
        return 0;
    }

    bool read(void* buf, uint64_t offset, uint64_t size) {
        if (m_file.seekg(offset).good()) {
            return m_file.read(static_cast<char*>(buf), size).good();
        }
        return false;
    }

    bool write(const void* buf, uint64_t offset, uint64_t size) {
        if (m_file.seekp(offset).good()) {
            return m_file.write(static_cast<const char*>(buf), size).good();
        }
        return false;
    }

    bool load() {
        uint32_t bloom_offset = 0;
        if (!this->read(&bloom_offset, m_file_size - sizeof(uint32_t), sizeof(uint32_t))) {
            return false;
        }
        std::vector<uint8_t> buf(m_file_size - sizeof(uint32_t) - bloom_offset);
        if (!this->read(buf.data(), bloom_offset, buf.size())) {
            return false;
        }
        if (!m_bloom.decode(buf)) {
            return false;
        }
        if (!this->read(&m_block_meta_offset, bloom_offset - sizeof(uint32_t), sizeof(uint32_t))) {
            return false;
        }
        if (m_block_meta_offset >= (bloom_offset - sizeof(uint32_t))) {
            return false;
        }
        buf.resize(bloom_offset - sizeof(uint32_t) - m_block_meta_offset);
        if (!this->read(buf.data(), m_block_meta_offset, buf.size())) {
            return false;
        }
        m_block_meta = std::move(block_meta::decode(buf));
        m_first_key = m_block_meta.front().first_key;
        m_last_key = m_block_meta.back().last_key;
        return true;
    }

private:
    uint32_t m_id = 0;
    std::fstream m_file;
    uint64_t m_file_size = 0;
    std::vector<block_meta> m_block_meta;
    uint32_t m_block_meta_offset = 0;
    key_type m_first_key;
    key_type m_last_key;
    block_cache_type* m_block_cache = nullptr;
    ss_table_bloom m_bloom;
};

} // namespace casual

#endif /* MINI_LSM_SS_TABLE_HPP */