#include <nabootloader/esp_idf.h>
#include <nabootloader/esp_web.h>
#include <nabootloader/esp_wifi.h>

#include "access_http.hpp"
#include "bootloader_style.hpp"
#include "firmware_hash.hpp"
#include "page.hpp"

#include <NaWServer/backends/esp_idf_tcp.h>
#include <NaWServer/backends/tcp.h>
#include <NaWServer/header_request.h>
#include <NaWServer/http_server.h>
#include <NaWServer/request.h>
#include <NaWServer/route.h>
#include <esp_app_format.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <mbedtls/sha256.h>
#include <sdkconfig.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace nb::web
{
#define NB_WEB_ROUTE(name) extern NaWServer::Route name;
#define NB_WEB_LINK(path, label)
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
}

namespace
{
    using namespace NaWServer;
    constexpr char tag[] = "nb_web";
    constexpr auto block_bytes = 1024u;
    using Digest = std::array<std::uint8_t, 32>;
    esp_timer_handle_t restart_timer;

    int hexDigit(char character)
    {
        if(character >= '0' && character <= '9') return character - '0';
        if(character >= 'a' && character <= 'f') return character - 'a' + 10;
        if(character >= 'A' && character <= 'F') return character - 'A' + 10;
        return -1;
    }

    template<class RequestType>
    bool readDigest(const RequestType &request, Digest &digest)
    {
        char value[65];
        const auto field = request.readHeader("X-Firmware-SHA256", value, sizeof(value));
        if(field.status != HeaderReadStatus::Ok || field.size != 2 * digest.size()) return false;

        for(std::size_t i = 0; i < digest.size(); ++i)
        {
            const int high = hexDigit(value[2 * i]);
            const int low = hexDigit(value[2 * i + 1]);
            if(high < 0 || low < 0) return false;
            digest[i] = static_cast<std::uint8_t>((high << 4) | low);
        }
        return true;
    }

    struct FirmwareAdmission
    {
        Result operator()(HeaderContext &context, HeaderNext &next)
        {
            if(!nb::web::requestAuthorized(context.request))
                return responseResult(context.response.text(403, "Update key rejected"));

            const auto *app = nb_esp_app_partition();
            if(!app) return responseResult(context.response.text(503, "Application partition unavailable"));
            const auto size = context.request.contentLength();
            if(size < block_bytes || size > app->size)
                return responseResult(context.response.text(400, "Invalid application image length"));
            if(context.request.header("Content-Type").value_or("") != "application/octet-stream")
                return responseResult(context.response.text(415, "Expected application/octet-stream"));

            Digest digest;
            if(!readDigest(context.request, digest))
                return responseResult(context.response.text(400, "Invalid X-Firmware-SHA256"));
            return next();
        }
    } admission;
    const auto admission_chain = makeHeaderChain(admission);

    // The caller holds the shared operation lock until reset or an error.
    esp_err_t scheduleLaunch()
    {
        const auto app = nb_esp_select_application();
        if(app != ESP_OK) return app;

        const auto scheduled = esp_timer_start_once(restart_timer, 750000);
        if(scheduled != ESP_OK)
        {
            const auto recovery = nb_esp_select_service();
            if(recovery != ESP_OK) ESP_LOGE(tag, "Service selection: %s", esp_err_to_name(recovery));
        }
        return scheduled;
    }

    class Update
    {
        const esp_partition_t *partition_{};
        esp_ota_handle_t ota_{};
        mbedtls_sha256_context hash_{};
        Digest expected_digest_{};
        std::array<std::uint8_t, block_bytes> first_{};
        std::array<std::uint8_t, block_bytes> next_{};
        std::size_t expected_bytes_{};
        std::size_t received_{};
        esp_err_t result_ = ESP_ERR_INVALID_STATE;
        bool restart_scheduled_{};

        esp_err_t open()
        {
            esp_image_header_t header;
            std::memcpy(&header, first_.data(), sizeof(header));
            if(header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
                header.segment_count == 0 || header.segment_count > ESP_IMAGE_MAX_SEGMENTS)
                return ESP_ERR_OTA_VALIDATE_FAILED;

            const auto selection = nb_esp_select_service();
            if(selection != ESP_OK) return selection;
            return esp_ota_begin(partition_, expected_bytes_, &ota_);
        }

        BodyConsumeResult consume(ByteView data)
        {
            if(result_ != ESP_OK) return BodyConsumeResult::Accepted;
            if(data.size() > expected_bytes_ - received_ ||
                mbedtls_sha256_update(&hash_, data.data(), data.size()) != 0)
            {
                result_ = ESP_FAIL;
                return BodyConsumeResult::Accepted;
            }

            std::size_t offset = 0;
            while(offset < data.size() && result_ == ESP_OK)
            {
                const auto used = received_ % block_bytes;
                const auto count = std::min(data.size() - offset, block_bytes - used);
                auto &block = received_ < block_bytes ? first_ : next_;
                std::memcpy(block.data() + used, data.data() + offset, count);
                received_ += count;
                offset += count;
                if(used + count != block_bytes) continue;

                // Keep the image header erased until the full SHA-256 matches.
                result_ = received_ == block_bytes ? open() :
                    esp_ota_write_with_offset(ota_, next_.data(), next_.size(), received_ - block_bytes);
            }
            return BodyConsumeResult::Accepted;
        }

        bool finish()
        {
            // Complete HTTP dispatch even on an update error so uploaded() can reply.
            if(result_ != ESP_OK) return true;

            Digest actual;
            if(received_ != expected_bytes_ || mbedtls_sha256_finish(&hash_, actual.data()) != 0 ||
                actual != expected_digest_)
            {
                result_ = ESP_ERR_INVALID_CRC;
                return true;
            }

            const auto tail = received_ % block_bytes;
            if(tail)
            {
                // The SDK offset writer needs 16-byte blocks on encrypted flash.
                const auto aligned = (tail + 15) & ~std::size_t{15};
                std::fill(next_.begin() + tail, next_.begin() + aligned, 0xff);
                result_ = esp_ota_write_with_offset(ota_, next_.data(), aligned, received_ - tail);
            }
            if(result_ == ESP_OK)
                result_ = esp_ota_write_with_offset(ota_, first_.data(), first_.size(), 0);
            if(result_ == ESP_OK)
            {
                result_ = esp_ota_end(ota_);
                ota_ = 0;
            }
            if(result_ == ESP_OK)
            {
                result_ = scheduleLaunch();
                restart_scheduled_ = result_ == ESP_OK;
            }
            return true;
        }

        void release()
        {
            if(ota_) (void)esp_ota_abort(ota_);
            ota_ = 0;
            mbedtls_sha256_free(&hash_);
            if(!restart_scheduled_) nb_esp_unlock();
        }

    public:
        BodyReceiver begin(HttpExchange &exchange)
        {
            if(!nb_esp_try_lock()) return {};

            partition_ = nb_esp_app_partition();
            expected_bytes_ = exchange.head().content_length;
            received_ = 0;
            restart_scheduled_ = false;
            mbedtls_sha256_init(&hash_);
            if(!partition_ || expected_bytes_ < block_bytes || expected_bytes_ > partition_->size ||
                !readDigest(exchange, expected_digest_) || mbedtls_sha256_starts(&hash_, 0) != 0)
            {
                release();
                return {};
            }
            result_ = ESP_OK;
            // The receiver calls release on both normal completion and cancellation.
            return {this,
                [](void *context, ByteView data) { return static_cast<Update *>(context)->consume(data); },
                [](void *context) { return static_cast<Update *>(context)->finish(); },
                [](void *) {},
                [](void *context) { static_cast<Update *>(context)->release(); }};
        }

        esp_err_t result() const { return result_; }
    } update;

    SendResult uploaded(Response &response)
    {
        const auto result = update.result();
        if(result == ESP_ERR_INVALID_CRC) return response.text(422, "Firmware SHA-256 mismatch");
        if(result == ESP_ERR_OTA_VALIDATE_FAILED) return response.text(422, "Invalid ESP application image");
        if(result != ESP_OK)
        {
            ESP_LOGE(tag, "Update: %s", esp_err_to_name(result));
            return response.text(500, "Firmware update failed");
        }
        return response.text(202, "Restarting application");
    }

    SendResult restart(Request &request, Response &response)
    {
        if(!nb::web::requestAuthorized(request)) return response.text(403, "Update key rejected");
        if(!nb_esp_try_lock()) return response.text(409, "Operation in progress");

        const auto result = scheduleLaunch();
        if(result == ESP_OK) return response.text(202, "Restarting application");
        nb_esp_unlock();

        if(result == ESP_ERR_NOT_FOUND || result == ESP_ERR_OTA_VALIDATE_FAILED)
            return response.text(409, "No bootable application selected");
        ESP_LOGE(tag, "Restart: %s", esp_err_to_name(result));
        return response.text(500, "Restart could not be scheduled");
    }

    SendResult index(Response &response)
    {
        static constexpr nb::web::StyledPage page(nb_esp_web_page);
        static_assert(!page.tail.empty());
        return nb::web::serveStyledPage(response, page);
    }

    SendResult status(Response &response)
    {
        (void)response.header("Cache-Control", "no-store");
        return response.text(200, "NaBootloader");
    }

    SendResult changeKey(Request &request, Response &response, bool clear)
    {
        const bool locked = nb_esp_try_lock();
        const auto result = nb::web::changeAccessKey(request, response, clear, !locked);
        if(locked) nb_esp_unlock();
        return result;
    }

    SendResult hashModule(Response &response)
    {
        return response.sendImmutable(200, "text/javascript; charset=utf-8",
            {reinterpret_cast<const std::uint8_t *>(firmware_hash), sizeof(firmware_hash) - 1});
    }

    Route home("/", HttpMethod::Get, index);
    Route page("/bootloader", HttpMethod::Get, index);
    Route stylesheet("/bootloader.css", HttpMethod::Get, nb::web::serveStylesheet);
    Route hash("/bootloader-sha256.mjs", HttpMethod::Get, hashModule);
    Route state(nb::web::status_path, HttpMethod::Get, status);
    Route access_state(nb::web::access_path, HttpMethod::Get, nb::web::accessStatus);
    Route access_set(nb::web::access_path, HttpMethod::Put, +[](Request &request, Response &response) {
        return changeKey(request, response, false);
    });
    Route access_clear(nb::web::access_path, HttpMethod::Delete, +[](Request &request, Response &response) {
        return changeKey(request, response, true);
    });
    Route boot("/api/bootloader/restart", HttpMethod::Post, restart, {}, {}, {}, {}, {BodyMode::None});
    Route firmware("/api/bootloader/firmware", HttpMethod::Post, uploaded, {}, {}, {}, admission_chain,
        {BodyMode::Stream, std::numeric_limits<std::uint32_t>::max(), block_bytes, nullptr,
            [](void *, HttpExchange &exchange) { return update.begin(exchange); }});
    HandlerBase *const routes[]{&home, &page, &stylesheet, &hash, &state, &access_state, &access_set, &access_clear, &boot, &firmware,
#define NB_WEB_ROUTE(name) &nb::web::name,
#define NB_WEB_LINK(path, label)
#define NB_WEB_BUSY(name)
#include "web_modules.inc"
#undef NB_WEB_ROUTE
#undef NB_WEB_LINK
#undef NB_WEB_BUSY
    };

    TcpOptions tcpOptions()
    {
        TcpOptions options;
        options.bind_address = "0.0.0.0";
        options.port = 80;
        options.backlog = 1;
        options.no_progress_timeout_ms = 15000;
        options.http_memory.enabled = true;
        options.http_memory.initial_requests = 1;
        options.http_memory.maximum_requests = 1;
        options.managed.header_bytes = 2048;
        return options;
    }

    HttpLimits httpLimits()
    {
        HttpLimits limits;
        limits.max_connections = 1;
        limits.max_header_bytes = 2048;
        limits.max_body_size = block_bytes;
        limits.exchange_timeout_ms = 120000;
        return limits;
    }

    tcp::IdfTransport transport;
    TcpHttpBackend backend(transport, tcpOptions());
    HttpServer server(backend, routes, httpLimits());
}

esp_err_t nb_esp_web_start(void)
{
    auto result = nb_esp_wifi_start();
    if(result != ESP_OK) return result;
    if(!nb::web::initializeAccessKey()) return ESP_FAIL;

    esp_timer_create_args_t timer{};
    timer.callback = [](void *) { esp_restart(); };
    timer.name = "nb_restart";
    result = esp_timer_create(&timer, &restart_timer);
    if(result != ESP_OK) return result;

    if(transport.start().status != tcp::Status::Ok || server.begin() != HttpError::Ok)
    {
        (void)transport.stop();
        (void)esp_timer_delete(restart_timer);
        return ESP_FAIL;
    }
    ESP_LOGI(tag, "HTTP ready on port 80");
    return ESP_OK;
}
