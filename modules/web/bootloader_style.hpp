#pragma once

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

    struct StyledPage
    {
        std::string_view head, tail;

        constexpr explicit StyledPage(std::string_view html)
            : head(html.substr(0, html.find("</style>"))), tail(html.substr(head.size())) {}
    };

    // Stream the shared CSS inside the HTML response so it shares the single
    // HTTP connection without storing another copy in each page.
    inline NaWServer::SendResult serveStyledPage(NaWServer::Response &response, const StyledPage &page)
    {
        return response.sendOwnedSource(200, "text/html; charset=utf-8",
            {{const_cast<StyledPage *>(&page), page.head.size() + stylesheet().size() + page.tail.size(),
                [](void *context, std::size_t offset, std::uint8_t *output, std::size_t capacity) {
                    const auto &page = *static_cast<const StyledPage *>(context);
                    const NaWServer::ByteView parts[]{
                        {reinterpret_cast<const std::uint8_t *>(page.head.data()), page.head.size()},
                        stylesheet(),
                        {reinterpret_cast<const std::uint8_t *>(page.tail.data()), page.tail.size()}};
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
