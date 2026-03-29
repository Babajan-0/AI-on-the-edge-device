FILE(GLOB_RECURSE app_sources ${CMAKE_CURRENT_SOURCE_DIR}/*.*)

idf_component_register(SRCS ${app_sources}
                    INCLUDE_DIRS "." "../../include"
                    REQUIRES esp_wifi esp_eth esp_http_server esp_netif nvs_flash wpa_supplicant jomjol_controlGPIO jomjol_helper jomjol_mqtt)


