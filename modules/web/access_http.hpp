#pragma once

#include "access.hpp"
#include <NaWServer/header_request.h>
#include <NaWServer/request.h>
#include <NaWServer/response.h>
#include <cstdint>

namespace nb::web
{
    template<class HeaderReader>
    bool requestAuthorized(const HeaderReader &request)
    {
        char value[access_key_limit + 1];
        const auto field = request.readHeader(key_header, value, sizeof(value));
        return field.status == NaWServer::HeaderReadStatus::NotFound ? authorized({}) :
            field.status == NaWServer::HeaderReadStatus::Ok && authorized({value, field.size});
    }

    struct RequireAccessKey
    {
        NaWServer::Result operator()(NaWServer::HeaderContext &context, NaWServer::HeaderNext &next)
        {
            if(!requestAuthorized(context.request))
                return NaWServer::responseResult(context.response.text(403, "Update key rejected"));
            return next();
        }
    };

    inline NaWServer::SendResult accessStatus(NaWServer::Response &response)
    {
        const std::string_view json = accessKeyRequired() ? R"({"required":true})" : R"({"required":false})";
        (void)response.header("Cache-Control", "no-store");
        return response.sendImmutable(200, "application/json", {reinterpret_cast<const std::uint8_t *>(json.data()), json.size()});
    }

    inline NaWServer::SendResult changeAccessKey(NaWServer::Request &request, NaWServer::Response &response,
                                                 bool clear, bool busy = false)
    {
        if(!requestAuthorized(request)) return response.text(403, "Update key rejected");
        if(busy) return response.text(409, "Operation in progress");

        char value[access_key_limit + 1];
        std::string_view next;
        if(!clear)
        {
            const auto field = request.readHeader("X-New-Update-Key", value, sizeof(value));
            if(field.status != NaWServer::HeaderReadStatus::Ok || !field.size)
                return response.text(400, "Enter 1–63 printable ASCII characters without spaces");
            next = {value, field.size};
        }

        switch(setAccessKey(next))
        {
        case AccessKeyResult::ok: return response.empty();
        case AccessKeyResult::invalid: return response.text(400, "Enter 1–63 printable ASCII characters without spaces");
        case AccessKeyResult::busy: return response.text(409, "Operation in progress");
        case AccessKeyResult::storage_error: return response.text(503, "Access key could not be saved");
        }
        return response.text(503, "Access key could not be saved");
    }
}
