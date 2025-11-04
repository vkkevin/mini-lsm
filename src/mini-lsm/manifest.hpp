#ifndef MINI_LSM_MANIFEST_HPP
#define MINI_LSM_MANIFEST_HPP

#include <string>
#include <fstream>
#include <mutex>

#include "mini-lsm/compact.hpp"
#include "mini-lsm/crc32.hpp"
#include "nlohmann/json.hpp"

namespace casual {

class manifest {
public:
    manifest() {}
    ~manifest() {}

    bool create(const std::string& path) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_file.open(path, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
        m_file_size = 0;
        return m_file.is_open();
    }

    std::pair<bool, std::vector<nlohmann::json>> recovery(const std::string& path) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_file.open(path, std::ios::binary | std::ios::in | std::ios::out);
        if (!m_file.is_open()) {
            return { false, {} };
        }
        m_file_size = get_file_size();
        std::vector<uint8_t> buf(m_file_size, 0);
        if (!this->read(buf.data(), 0, m_file_size)) {
            m_file.close();
            m_file_size = 0;
            return { false, {} };
        }
        std::vector<nlohmann::json> records;
        const uint8_t* buf_ptr = buf.data();
        const uint8_t* buf_end = buf.data() + buf.size();
        while ((buf_ptr + sizeof(uint64_t)) < buf_end) {
            uint64_t len = *reinterpret_cast<const uint64_t*>(buf_ptr);
            if (buf_ptr + sizeof(uint64_t) + len + sizeof(uint32_t) > buf_end) {
                break;
            }
            uint32_t checksum = *reinterpret_cast<const uint32_t*>(
                buf_ptr + sizeof(uint64_t) + len
            );
            if (checksum != calc_crc32(0, buf_ptr + sizeof(uint64_t), len)) {
                m_file.close();
                m_file_size = 0;
                return { false, {} };
            }
            records.push_back(nlohmann::json::from_bson(
                buf_ptr + sizeof(uint64_t), 
                buf_ptr + sizeof(uint64_t) + len
            ));
            buf_ptr += sizeof(uint64_t) + len + sizeof(uint32_t);
        }
        return { true, std::move(records) };
    }

    bool add_record(const nlohmann::json& record) {
        return add_record_when_init(record);
    }

    template <manifest_record _Record>
    bool add_record(const _Record& record) {
        return add_record_when_init(record.to_json());
    }

    bool add_record_when_init(const nlohmann::json& record) {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto buf = nlohmann::json::to_bson(record);
        uint64_t len = buf.size();
        if (!this->write(&len, m_file_size, sizeof(uint64_t))) {
            return false;
        }
        m_file_size += sizeof(uint64_t);
        if (!this->write(buf.data(), m_file_size, buf.size())) {
            return false;
        }
        m_file_size += len;
        uint32_t checksum = calc_crc32(0, buf.data(), len);
        if (!this->write(&checksum, m_file_size, sizeof(uint32_t))) {
            return false;
        }
        m_file_size += sizeof(uint32_t);
        return true;
    }

    template <manifest_record _Record>
    bool add_record_when_init(const _Record& record) {
        return add_record_when_init(record.to_json());
    }

private:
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

private:
    std::fstream m_file;
    std::mutex m_mutex;
    uint64_t m_file_size = 0;
};

} // namespace casual

#endif /* MINI_LSM_MANIFEST_HPP */