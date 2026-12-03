#pragma once

#include "bootloader_brand.hpp"
#include <NaWServer/response.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

#if defined(ESP_PLATFORM)
extern "C" {
    extern const std::uint8_t nb_stylesheet_start[] asm("_binary_bootloader_css_start");
    extern const std::uint8_t nb_stylesheet_end[] asm("_binary_bootloader_css_end");
}
#else
#include "bootloader_style_data.hpp"
#endif

namespace nb::web
{
    inline NaWServer::ByteView stylesheet()
    {
#if defined(ESP_PLATFORM)
        return {nb_stylesheet_start,
            static_cast<std::size_t>(nb_stylesheet_end - nb_stylesheet_start)};
#else
        return {reinterpret_cast<const std::uint8_t *>(nb_stylesheet),
            sizeof(nb_stylesheet) - 1};
#endif
    }

    inline NaWServer::SendResult serveStylesheet(NaWServer::Response &response)
    {
        (void)response.header("Cache-Control", "no-cache");
        return response.sendImmutable(200, "text/css; charset=utf-8", stylesheet());
    }

    inline constexpr std::string_view page_head =
        "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
        "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
        "<title>" NABOOTLOADER_PROJECT_NAME "</title><link rel=\"icon\" href=\"data:,\"><style>";

    inline constexpr std::string_view page_header =
        "</style></head><body><header class=\"shell-header\"><div class=\"shell-inner\"><h1>"
        NABOOTLOADER_PROJECT_NAME "</h1>";

    // Stream the shared CSS inside the HTML response so it shares the single
    // HTTP connection without storing another copy in each page.
    inline NaWServer::SendResult serveStyledPage(NaWServer::Response &response, const std::string_view &page)
    {
        const auto length = page_head.size() + stylesheet().size() + page_header.size() + page.size();
        return response.sendOwnedSource(200, "text/html; charset=utf-8",
            {{const_cast<std::string_view *>(&page), length,
                [](void *context, std::size_t offset, std::uint8_t *output, std::size_t capacity) {
                    const auto &page = *static_cast<const std::string_view *>(context);
                    const NaWServer::ByteView parts[]{
                        {reinterpret_cast<const std::uint8_t *>(page_head.data()), page_head.size()},
                        stylesheet(),
                        {reinterpret_cast<const std::uint8_t *>(page_header.data()), page_header.size()},
                        {reinterpret_cast<const std::uint8_t *>(page.data()), page.size()}};
                    for(const auto part : parts)
                    {
                        if(offset < part.size())
                        {
                            const auto length = std::min(capacity, part.size() - offset);
                            std::memcpy(output, part.data() + offset, length);
                            return NaWServer::BodyReadResult{NaWServer::BodyReadStatus::Data, length};
                        }
                        offset -= part.size();
                    }
                    return NaWServer::BodyReadResult{NaWServer::BodyReadStatus::End, 0};
                }},
                [](void *) {}});
    }
}
