#include "partitions.hpp"
#include "access.hpp"
#include "board_layout.h"

#include "nabootloader/rp2350.h"
#include "boot/picobin.h"
#include "pico/sha256.h"

#include <NaWServer/request.h>
#include <NaWServer/response.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace nb::web
{
    namespace
    {
        using namespace NaWServer;
        constexpr unsigned sector = 4096;
        constexpr nb_span protected_ranges[]{{0, NB_APP_OFFSET}};
        nb_flash flash;
        nb_span reading;
        std::atomic<bool> active{false}, committed{false}, reload{false};
        bool available = false;

        int number(std::string_view text)
        {
            if(text.empty() || text.size() > 2) return -1;
            int value = 0;
            for(const char c : text)
            {
                if(c < '0' || c > '9') return -1;
                value = value * 10 + c - '0';
            }
            return value < NB_RP2350_MAX_PARTITIONS ? value : -1;
        }

        bool partition(int index, nb_rp2350_partition &entry)
        {
            return available && !reload && index >= 0 && nb_rp2350_partition_read(static_cast<unsigned>(index), &entry) == NB_OK;
        }

        bool authorize(Request &request)
        {
            return authorized(request.header(key_header).value_or(""));
        }

        SendResult list(Request &request, Response &response)
        {
            if(!authorize(request)) return response.text(403, "Update key rejected");
            const int count = available && !reload ? nb_rp2350_partition_count() : -1;
            if(count < 0) return response.text(503, "Partition table unavailable");
            static char output[4096];
            std::size_t pos = 0;
            output[pos++] = '[';
            for(int i = 0; i < count; ++i)
            {
                nb_rp2350_partition entry{};
                if(!partition(i, entry)) return response.text(500, "Partition table changed");
                const auto n = std::snprintf(output + pos, sizeof(output) - pos,
                    "%s{\"id\":%d,\"name\":\"%s\",\"offset\":%lu,\"bytes\":%lu,\"writable\":%s}",
                    i ? "," : "", i, entry.name, static_cast<unsigned long>(entry.span.offset),
                    static_cast<unsigned long>(entry.span.size),
                    i >= 4 && (entry.flags & PICOBIN_PARTITION_PERMISSION_S_W_BITS) ? "true" : "false");
                if(n < 0 || static_cast<std::size_t>(n) >= sizeof(output) - pos - 1)
                    return response.text(500, "Partition list too large");
                pos += n;
            }
            output[pos++] = ']';
            return response.send(200, "application/json", {reinterpret_cast<const uint8_t *>(output), pos});
        }

        BodyReadResult readPart(void *, std::size_t offset, uint8_t *bytes, std::size_t capacity)
        {
            if(offset > reading.size) return {BodyReadStatus::TransportError, 0};
            const auto count = std::min<std::size_t>(capacity, reading.size - offset);
            if(!count) return {BodyReadStatus::End, 0};
            alignas(4) uint8_t page[1024];
            const auto length = static_cast<uint32_t>(std::min<std::size_t>(count, sizeof(page)));
            if(nb_flash_read(&flash, {reading.offset + static_cast<uint32_t>(offset), length}, page) != NB_OK)
                return {BodyReadStatus::TransportError, 0};
            std::memcpy(bytes, page, length);
            return {BodyReadStatus::Data, length};
        }

        SendResult downloadSpan(Response &response, nb_span span)
        {
            if(active.exchange(true)) return response.text(409, "Partition operation in progress");
            reading = span;
            return response.sendOwnedSource(200, "application/octet-stream",
                {{&reading, reading.size, readPart}, [](void *) { active = false; }});
        }

        SendResult downloadLayout(Request &request, Response &response)
        {
            if(!authorize(request)) return response.text(403, "Update key rejected");
            if(!available || reload) return response.text(503, "Partition table unavailable");
            return downloadSpan(response, {0, sector});
        }

        SendResult download(Request &request, Response &response)
        {
            if(!authorize(request)) return response.text(403, "Update key rejected");
            nb_rp2350_partition entry{};
            if(!partition(number(request.parameter("id").value_or("")), entry))
                return response.text(404, "Partition not found");
            return downloadSpan(response, entry.span);
        }

        SendResult erase(Request &request, Response &response)
        {
            if(!authorize(request)) return response.text(403, "Update key rejected");
            const int id = number(request.parameter("id").value_or(""));
            nb_rp2350_partition entry{};
            if(id < 4 || !partition(id, entry) || !(entry.flags & PICOBIN_PARTITION_PERMISSION_S_W_BITS))
                return response.text(403, "Partition is protected");
            if(active.exchange(true)) return response.text(409, "Partition operation in progress");
            const auto result = nb_flash_erase(&flash, entry.span);
            active = false;
            return response.text(result == NB_OK ? 200 : 500, result == NB_OK ? "Erased" : "Partition erase failed");
        }

        int hex(char c)
        {
            if(c >= '0' && c <= '9') return c - '0';
            if(c >= 'a' && c <= 'f') return c - 'a' + 10;
            if(c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }

        class Receiver
        {
        public:
            BodyReceiver begin(HttpExchange &exchange, bool layout)
            {
                char key[64], hash[65], index[4];
                const auto token = exchange.readHeader(key_header, key, sizeof(key));
                const auto digest = exchange.readHeader("X-Firmware-SHA256", hash, sizeof(hash));
                if(!available || reload || token.status != HeaderReadStatus::Ok || !authorized({key, token.size}) ||
                   digest.status != HeaderReadStatus::Ok || digest.size != 64) return {};
                nb_span target{0, sector};
                if(!layout)
                {
                    const auto value = exchange.readHeader("X-Partition-Id", index, sizeof(index));
                    const int id = value.status == HeaderReadStatus::Ok ? number({index, value.size}) : -1;
                    nb_rp2350_partition entry{};
                    if(id < 4 || !partition(id, entry) || !(entry.flags & PICOBIN_PARTITION_PERMISSION_S_W_BITS))
                        return {};
                    target = entry.span;
                }
                if(exchange.head().content_length != target.size || active.exchange(true)) return {};
                for(std::size_t i = 0; i < expected_.size(); ++i)
                {
                    const int a = hex(hash[2 * i]), b = hex(hash[2 * i + 1]);
                    if(a < 0 || b < 0) { active = false; return {}; }
                    expected_[i] = static_cast<uint8_t>((a << 4) | b);
                }
                if(pico_sha256_try_start(&hash_, SHA256_BIG_ENDIAN, false) != PICO_OK)
                {
                    active = false;
                    return {};
                }
                layout_ = layout;
                hashing_ = true;
                target_ = target;
                offset_ = used_ = 0;
                committed = false;
                return {this,
                    [](void *self, ByteView bytes) { return static_cast<Receiver *>(self)->consume(bytes); },
                    [](void *self) { return static_cast<Receiver *>(self)->finish(); },
                    [](void *self) { static_cast<Receiver *>(self)->cancel(); },
                    [](void *) { active = false; }};
            }

        private:
            bool layout_ = false, hashing_ = false;
            pico_sha256_state_t hash_{};
            nb_span target_{};
            uint32_t offset_ = 0, used_ = 0;
            std::array<uint8_t, 32> expected_{};
            alignas(4) std::array<uint8_t, sector> data_{};
            alignas(4) std::array<uint8_t, 2 * sector> scratch_{};

            bool write()
            {
                const nb_span part{target_.offset + offset_, sector};
                if(nb_flash_erase(&flash, part) != NB_OK ||
                   nb_flash_program(&flash, part, data_.data()) != NB_OK ||
                   nb_flash_read(&flash, part, scratch_.data()) != NB_OK ||
                   std::memcmp(data_.data(), scratch_.data(), sector)) return false;
                offset_ += sector;
                used_ = 0;
                return true;
            }

            BodyConsumeResult consume(ByteView bytes)
            {
                if(!hashing_ || bytes.size() > target_.size - offset_ - used_)
                    return BodyConsumeResult::Error;
                pico_sha256_update_blocking(&hash_, bytes.data(), bytes.size());
                while(!bytes.empty())
                {
                    const auto count = std::min<std::size_t>(bytes.size(), sector - used_);
                    std::memcpy(data_.data() + used_, bytes.data(), count);
                    used_ += count;
                    bytes = {bytes.data() + count, bytes.size() - count};
                    if(used_ == sector && !layout_ && !write()) return BodyConsumeResult::Error;
                }
                return BodyConsumeResult::Accepted;
            }

            bool finish()
            {
                if(!hashing_ || offset_ + used_ != target_.size) return false;
                sha256_result_t result;
                pico_sha256_finish(&hash_, &result);
                hashing_ = false;
                if(std::memcmp(result.bytes, expected_.data(), expected_.size())) return false;
                if(layout_ && nb_rp2350_partition_publish(data_.data(), used_, scratch_.data(), scratch_.size()) != NB_OK)
                    return false;
                committed = true;
                if(layout_) reload = true;
                return true;
            }

            void cancel()
            {
                if(hashing_) pico_sha256_cleanup(&hash_);
                hashing_ = false;
            }
        } receiver;

        SendResult written(Response &response)
        {
            return committed.exchange(false) ? response.text(200, "Partition written") :
                response.text(400, "Partition write rejected");
        }


        SendResult apply(Response &response)
        {
            if(!committed.exchange(false)) return response.text(400, "Invalid partition table");
            return response.text(202, "Partition table published; restarting service");
        }
    }

    bool startPartitions()
    {
        available = nb_rp2350_flash_init(&flash, protected_ranges, 1) == NB_OK;
        return available;
    }

    Route partition_list("/api/bootloader/partitions", HttpMethod::Get, list);
    Route partition_download("/api/bootloader/partition", HttpMethod::Get, download);
    Route partition_write("/api/bootloader/partition", HttpMethod::Post, written, {}, {}, {}, {},
        {BodyMode::Stream, PICO_FLASH_SIZE_BYTES, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return receiver.begin(exchange, false); }});
    Route partition_erase("/api/bootloader/partition/erase", HttpMethod::Post, erase);
    bool partitionOperationBusy() { return active || reload; }
    bool partitionLayoutPublished() { return reload; }

    Route layout_download("/api/bootloader/layout", HttpMethod::Get, downloadLayout);
    Route layout_write("/api/bootloader/layout", HttpMethod::Post, apply, {}, {}, {}, {},
        {BodyMode::Stream, sector, 1024, nullptr,
            [](void *, HttpExchange &exchange) { return receiver.begin(exchange, true); }});
}
