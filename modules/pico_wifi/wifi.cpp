#include "wifi.hpp"

#include "board_layout.h"
#include "nabootloader/nvs.h"
#include "nabootloader/rp2350.h"
#include <NaWFstore/detail/Nwf1.hpp>
#include "pico/cyw43_arch.h"
#include "pico/time.h"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace nb::wifi
{
    namespace
    {
        using namespace NaWFstore;

        class Store final : public IProfileStore
        {
        public:
            LoadResult load(Config &config, std::string &error) override
            {
                const nb_span protection[] = {
                    {0, NB_NVS_OFFSET},
                    {NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE,
                     PICO_FLASH_SIZE_BYTES - (NB_NVS_INTENT_OFFSET + NB_NVS_INTENT_SIZE)}
                };
                nb_flash flash;
                nb_nvs *store = nullptr;
                if(nb_rp2350_flash_init(&flash, protection, 2) != NB_OK ||
                   nb_nvs_mount(&flash, {NB_NVS_OFFSET, NB_NVS_SIZE}, NB_NVS_INTENT_OFFSET, &store) != NB_NVS_OK)
                {
                    error = "nvs_mount_failed";
                    return LoadResult::error;
                }
                uint64_t selected = 0;
                using namespace NaWFstore::detail::nwf1;
                std::vector<uint8_t> blob(max_blob);
                for(const auto *key : keys)
                {
                    size_t size = max_blob;
                    if(nb_nvs_get(store, "nawfstore", key, blob.data(), &size) != NB_NVS_OK)
                        continue;
                    blob.resize(size);
                    uint64_t generation = 0;
                    Config candidate;
                    if(decode(blob, candidate, generation) && generation > selected)
                    {
                        selected = generation;
                        config = std::move(candidate);
                    }
                    blob.resize(max_blob);
                }
                volatile uint8_t *bytes = blob.data();
                for(size_t i = 0; i < max_blob; ++i)
                    bytes[i] = 0;
                nb_nvs_unmount(store);
                if(selected == 0)
                {
                    error = "nawfstore_no_valid_profile_record";
                    return LoadResult::error;
                }
                if constexpr(NABOOTLOADER_PICO_WIFI_PROFILE != 0)
                {
                    auto &list = config.profiles;
                    list.erase(std::remove_if(list.begin(), list.end(), [](const Profile &profile)
                    {
                        return !profile.enabled || profile.id != NABOOTLOADER_PICO_WIFI_PROFILE;
                    }), list.end());
                    if(list.empty())
                    {
                        error = "nawfstore_profile_unavailable";
                        return LoadResult::error;
                    }
                }
                return LoadResult::loaded;
            }

            bool save(const Config &, std::string &error) override
            {
                error = "profiles_read_only";
                return false;
            }
        };

        class Driver final : public IWifiDriver
        {
        public:
            bool set_station(bool enabled, std::string &) override
            {
                if(enabled)
                {
                    cyw43_arch_enable_sta_mode();
                    (void)cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);
                }
                else
                    cyw43_arch_disable_sta_mode();
                started_ = enabled;
                return true;
            }

            bool connect(const Profile &profile, std::string &) override
            {
                const auto auth = profile.password.empty() ? CYW43_AUTH_OPEN :
                    CYW43_AUTH_WPA3_WPA2_AES_PSK;
                return cyw43_arch_wifi_connect_async(profile.ssid.c_str(),
                    profile.password.empty() ? nullptr : profile.password.c_str(), auth) == 0;
            }

            bool disconnect(std::string &) override
            {
                return cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA) == 0;
            }

            bool start_ap(const ApConfig &, std::string &error) override
            {
                error = "station_only";
                return false;
            }

            bool stop_ap(std::string &) override { return true; }

            DriverStatus snapshot() override
            {
                DriverStatus status;
                status.station_started = started_;
                const int link = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
                status.connected = link == CYW43_LINK_UP;
                if(link < 0)
                    status.last_reason = static_cast<uint32_t>(-link);
                return status;
            }

        private:
            bool started_ = false;
        };

        class Clock final : public IClock
        {
        public:
            uint64_t milliseconds() const override { return time_us_64() / 1000; }
        };

        Store store;
        Driver driver;
        Clock clock;
        Manager profiles(store, driver, clock, StartupPolicy::application, {30000, 250, 5000});
    }

    bool start()
    {
        std::string error;
        if(!profiles.initialize({}, error))
        {
            std::printf("WIFI NaWFstore startup=%s\n", error.empty() ? "failed" : error.c_str());
            return false;
        }
        std::printf("WIFI NaWFstore profiles=%u\n", static_cast<unsigned>(profiles.config().profiles.size()));
        return true;
    }

    void report()
    {
        const auto status = profiles.status();
        const auto &list = profiles.config().profiles;
        for(const auto &profile : list)
        {
            if(profile.id == status.current_profile)
            {
                uint8_t bssid[6]{};
                int32_t rssi = 0;
                if(status.driver.connected)
                {
                    (void)cyw43_wifi_get_bssid(&cyw43_state, bssid);
                    (void)cyw43_wifi_get_rssi(&cyw43_state, &rssi);
                }
                std::printf("WIFI NaWFstore id=%lu ssid=%s BSSID=%02x:%02x:%02x:%02x:%02x:%02x RSSI=%ld\n",
                    static_cast<unsigned long>(profile.id), profile.ssid.c_str(),
                    bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], static_cast<long>(rssi));
                return;
            }
        }
    }

    bool online()
    {
        profiles.poll();
        return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;
    }
}
