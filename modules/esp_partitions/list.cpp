#include <nabootloader/esp_partitions.hpp>

#include "access.hpp"
#include <NaWServer/request.h>
#include <NaWServer/response.h>
#include <esp_partition.h>
#include <sdkconfig.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace nb::web
{
    namespace
    {
        using namespace NaWServer;

        std::array<char, 6 * 16 + 1> escapedLabel(const char *label)
        {
            constexpr char hex[] = "0123456789abcdef";
            std::array<char, 6 * 16 + 1> result{};
            auto *next = result.data();
            for(std::size_t i = 0; i < 16 && label[i]; ++i)
            {
                const auto value = static_cast<unsigned char>(label[i]);
                if(value < 0x20 || value >= 0x7f)
                {
                    *next++ = '\\';
                    *next++ = 'u';
                    *next++ = '0';
                    *next++ = '0';
                    *next++ = hex[value >> 4];
                    *next++ = hex[value & 0x0f];
                }
                else
                {
                    if(value == '"' || value == '\\') *next++ = '\\';
                    *next++ = static_cast<char>(value);
                }
            }
            return result;
        }

        SendResult list(Request &request, Response &response)
        {
            if(!authorized(request.header(key_header).value_or("")))
                return response.text(403, "Update key rejected");

            constexpr std::size_t capacity = CONFIG_NAWSERVER_TCP_MANAGED_RESPONSE_BYTES;
            const std::unique_ptr<char, decltype(&std::free)> output(
                static_cast<char *>(std::malloc(capacity)), std::free);
            if(!output) return response.text(503, "Partition list buffer unavailable");

            auto iterator = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, nullptr);
            if(!iterator) return response.text(503, "Partition table unavailable");

            std::size_t used = 0;
            output.get()[used++] = '[';
            unsigned index = 0;
            for(; iterator; iterator = esp_partition_next(iterator), ++index)
            {
                const auto *part = esp_partition_get(iterator);
                const auto name = escapedLabel(part->label);
                const auto length = std::snprintf(output.get() + used, capacity - used,
                    "%s{\"id\":%u,\"name\":\"%s\",\"offset\":%lu,\"bytes\":%lu,\"writable\":false}",
                    index ? "," : "", index, name.data(), static_cast<unsigned long>(part->address),
                    static_cast<unsigned long>(part->size));
                if(length < 0 || static_cast<std::size_t>(length) >= capacity - used)
                {
                    esp_partition_iterator_release(iterator);
                    return response.text(500, "Partition list exceeds response capacity");
                }
                used += static_cast<std::size_t>(length);
            }
            output.get()[used++] = ']';
            (void)response.header("Cache-Control", "no-store");
            return response.send(200, "application/json",
                {reinterpret_cast<const std::uint8_t *>(output.get()), used});
        }
    }

    NaWServer::Route partition_list("/api/bootloader/partitions", NaWServer::HttpMethod::Get, list);
}
