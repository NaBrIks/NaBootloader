#include <nabootloader/esp_wifi.h>

#include <NaWFstore/EspIdfWifiDriver.hpp>
#include <NaWFstore/NvsProfileStore.hpp>
#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace
{
    constexpr char tag[] = "nb_wifi";
    std::atomic<unsigned> profile_count{};
    std::atomic<unsigned> enabled_count{};

    void run(void *context)
    {
        auto &manager = *static_cast<NaWFstore::Manager *>(context);
        std::string previous_ip;
        for(;;)
        {
            manager.poll();
            const auto state = manager.status().driver;
            if(state.ip != previous_ip)
            {
                if(state.connected)
                    ESP_LOGI(tag, "Station IPv4 %s", state.ip.c_str());
                else
                    ESP_LOGI(tag, "Station disconnected");
                previous_ip = state.ip;
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

esp_err_t nb_esp_wifi_start(void)
{
    static NaWFstore::NvsProfileStore store;
    static NaWFstore::EspIdfWifiDriver driver;
    static NaWFstore::EspClock clock;
    static NaWFstore::Manager manager(store, driver, clock);

    const auto nvs = nvs_flash_init();
    if(nvs != ESP_OK) return nvs;

    const auto loop = esp_event_loop_create_default();
    if(loop != ESP_OK) return loop;

    std::string error;
    if(!driver.initialize(error)) return ESP_FAIL;

    // Read the common profiles without changing the application's startup policy.
    // Enable the station only after checking that a profile can be attempted.
    NaWFstore::Config service;
    service.startup_enabled = false;
    if(!manager.initialize(service, error)) return ESP_ERR_INVALID_STATE;

    const auto &profiles = manager.config().profiles;
    const auto enabled = std::count_if(profiles.begin(), profiles.end(),
        [](const auto &profile) { return profile.enabled; });
    profile_count = static_cast<unsigned>(profiles.size());
    enabled_count = static_cast<unsigned>(enabled);
    ESP_LOGI(tag, "Shared Wi-Fi profiles: %u loaded, %u enabled",
        profile_count.load(), enabled_count.load());
    if(!enabled) return ESP_ERR_NOT_FOUND;
    if(!manager.enable(0, error)) return ESP_FAIL;

    if(xTaskCreate(run, "nb_wifi", 4096, &manager, 4, nullptr) == pdPASS) return ESP_OK;
    (void)manager.disable(error);
    return ESP_ERR_NO_MEM;
}

void nb_esp_wifi_print_status(void)
{
    char ipv4[16] = "-";
    auto *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info{};
    if(station && esp_netif_is_netif_up(station) && esp_netif_get_ip_info(station, &info) == ESP_OK && info.ip.addr)
        std::snprintf(ipv4, sizeof(ipv4), IPSTR, IP2STR(&info.ip));
    std::printf("Wi-Fi profiles=%u enabled=%u IPv4=%s\n", profile_count.load(), enabled_count.load(), ipv4);
}
