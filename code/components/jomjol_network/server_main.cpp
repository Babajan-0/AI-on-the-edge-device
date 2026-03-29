#include "server_main.h"
#include "server_file.h"

#include <string>
#include <stdio.h>
#include <netdb.h>

#include "server_help.h"
#include "ClassLogFile.h"

#include "time_sntp.h"

#include "connect_wlan.h"
#include "read_wlanini.h"

#include "../main/version.h"

#include "esp_wifi.h"

#include "MainFlowControl.h"
#include "esp_log.h"
#include "basic_auth.h"
#include "esp_chip_info.h"

#include "Helper.h"

httpd_handle_t server = NULL;
std::string starttime = "";

static const char *TAG = "MAIN SERVER";

httpd_handle_t start_webserver(void)
{
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    config.task_priority = tskIDLE_PRIORITY + 3;
    config.stack_size = 8 * 2048;
    config.core_id = 1;
    config.server_port = 80;
    config.ctrl_port = 32768;
    config.max_open_sockets = 5;
    config.max_uri_handlers = 35;
    config.max_resp_headers = 8;
    config.backlog_conn = 5;
    config.lru_purge_enable = true; // this cuts old connections if new ones are needed.
    config.recv_wait_timeout = 5;
    config.send_wait_timeout = 5;
    config.global_user_ctx = NULL;
    config.global_user_ctx_free_fn = NULL;
    config.global_transport_ctx = NULL;
    config.global_transport_ctx_free_fn = NULL;
    config.open_fn = NULL;
    config.close_fn = NULL;
    config.uri_match_fn = httpd_uri_match_wildcard;

    starttime = getCurrentTimeString("%Y%m%d-%H%M%S");

    // Start the httpd server
    ESP_LOGI(TAG, "Starting server on port: '%d'", config.server_port);
    if (httpd_start(&server, &config) == ESP_OK)
    {
        // Set URI handlers
        ESP_LOGI(TAG, "Registering URI handlers");
        return server;
    }

    ESP_LOGI(TAG, "Error starting server!");
    return NULL;
}

void stop_webserver(httpd_handle_t server)
{
    httpd_stop(server);
}

void disconnect_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    httpd_handle_t *server = (httpd_handle_t *)arg;
    if (*server)
    {
        ESP_LOGI(TAG, "Stopping webserver");
        stop_webserver(*server);
        *server = NULL;
    }
}

void connect_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    httpd_handle_t *server = (httpd_handle_t *)arg;
    if (*server == NULL)
    {
        ESP_LOGI(TAG, "Starting webserver");
        *server = start_webserver();
    }
}

esp_err_t main_handler(httpd_req_t *req)
{
    char *base_path = (char *)req->user_ctx;
    std::string filetosend(base_path);

    char filepath[50];
    const char *filename = get_path_from_uri(filepath, base_path, req->uri - 1, sizeof(filepath));
    ESP_LOGD(TAG, "1 uri: %s, filename: %s, filepath: %s", req->uri, filename, filepath);

    int _pos;

    if ((strcmp(req->uri, "/") == 0))
    {
        {
            filetosend = filetosend + "/html/index.html";
        }
    }
    else
    {
        filetosend = filetosend + "/html" + std::string(req->uri);
        _pos = filetosend.find("?");
        if (_pos > -1)
        {
            filetosend = filetosend.substr(0, _pos);
        }
    }

    if (filetosend == "/sdcard/html/index.html")
    {
        // Initialization failed with crritical errors!
        if (isSetSystemStatusFlag(SYSTEM_STATUS_PSRAM_BAD) ||
            isSetSystemStatusFlag(SYSTEM_STATUS_CAM_BAD) ||
            isSetSystemStatusFlag(SYSTEM_STATUS_SDCARD_CHECK_BAD) ||
            isSetSystemStatusFlag(SYSTEM_STATUS_FOLDER_CHECK_BAD))
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "We have a critical error, not serving main page!");

            std::string message;
            message.reserve(2048); // verhindert Realloc
            message = "<h1>AI on the Edge Device</h1><b>We have one or more critical errors:</b><br>";

            char buf[20];
            for (int i = 0; i < 32; i++)
            {
                if (isSetSystemStatusFlag((SystemStatusFlag_t)(1 << i)))
                {
                    snprintf(buf, sizeof(buf), "0x%08X", 1 << i);
                    message += std::string(buf) + "<br>";
                }
            }

            message += "<br>Please check logs with log viewer and/or <a href=\"https://jomjol.github.io/AI-on-the-edge-device-docs/Error-Codes\" target=_blank>jomjol.github.io/AI-on-the-edge-device-docs/Error-Codes</a> for more information!";
            message += "<br><br><button onclick=\"window.location.href='/reboot';\">Reboot</button>";
            message += "&nbsp;<button onclick=\"window.open('/ota_page.html');\">OTA Update</button>";
            message += "&nbsp;<button onclick=\"window.open('/log.html');\">Log Viewer</button>";
            message += "&nbsp;<button onclick=\"window.open('/info.html');\">Show System Info</button>";
            return httpd_resp_send(req, message.c_str(), message.length());
        }
        else if (isSetupModusActive())
        {
            ESP_LOGD(TAG, "System is in setup mode --> index.html --> setup.html");
            filetosend = "/sdcard/html/setup.html";
        }
    }

    ESP_LOGD(TAG, "Filename: %s", filename);
    ESP_LOGD(TAG, "File requested: %s", filetosend.c_str());

    if (!filename)
    {
        ESP_LOGE(TAG, "Filename is too long");
        return httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG, "Filename too long");
    }

    return send_file(req, filetosend);
}

esp_err_t starttime_get_handler(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, starttime.c_str(), starttime.length());
}

esp_err_t sysinfo_handler(httpd_req_t *req)
{
    char buffer[512];
    int len = snprintf(buffer, sizeof(buffer),
                       "[{"
                       "\"firmware\": \"%s\","
                       "\"buildtime\": \"%s\","
                       "\"gitbranch\": \"%s\","
                       "\"gittag\": \"%s\","
                       "\"gitrevision\": \"%s\","
                       "\"htmlversion\": \"%s\","
                       "\"cputemp\": \"%d\","
                       "\"hostname\": \"%s\","
                       "\"IPv4\": \"%s\","
                       "\"freeHeapMem\": \"%lu\""
                       "}]",
                       libfive_git_version(),
                       build_time(),
                       libfive_git_branch(),
                       libfive_git_version(),
                       libfive_git_revision(),
                       getHTMLversion().c_str(),
                       (int)read_tempsensor(),
                       wlan_config.hostname.c_str(),
                       wlan_config.ipaddress.c_str(),
                       (unsigned long)getESPHeapSize());

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buffer, len);
}

esp_err_t sysinfo_json_handler(httpd_req_t *req)
{
    esp_chip_info_t chipInfo;
    esp_chip_info(&chipInfo);

    HeapInfo heap = getESPHeapInfoAll();

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    httpd_resp_sendstr_chunk(req, "{");

    // Hilfsfunktion für String-Felder
#define send_json_field(key, value, last)                                                 \
    do                                                                                    \
    {                                                                                     \
        char tmp[256];                                                                    \
        json_escape(tmp, sizeof(tmp), value);                                             \
        char buf[300];                                                                    \
        int l = snprintf(buf, sizeof(buf), "\"%s\":\"%s\"%s", key, tmp, last ? "" : ","); \
        httpd_resp_sendstr_chunk(req, buf);                                               \
    } while (0)

    // Hilfsfunktion für numerische Felder
#define send_json_num(key, value, last)                                                                 \
    do                                                                                                  \
    {                                                                                                   \
        char buf[64];                                                                                   \
        int l = snprintf(buf, sizeof(buf), "\"%s\":%lu%s", key, (unsigned long)value, last ? "" : ","); \
        httpd_resp_sendstr_chunk(req, buf);                                                             \
    } while (0)

    // Hilfsfunktion für Heap-Felder in Bytes + MB + Prozent
#define send_json_heap_mb(key, value, last)                                   \
    do                                                                        \
    {                                                                         \
        char buf[128];                                                        \
        double mb = (double)(value) / 1048576.0;                              \
        int l = snprintf(buf, sizeof(buf), "\"%s\":\"%lu byte (%.2f MB)\"%s", \
                         key, (unsigned long)value, mb, last ? "" : ",");     \
        httpd_resp_sendstr_chunk(req, buf);                                   \
    } while (0)

    // ==== System ====
    send_json_field("Date", getCurrentTimeString("%Y-%m-%d %H:%M:%S").c_str(), 0);
    send_json_field("Starttime", starttime.c_str(), 0);
    send_json_field("Uptime", getFormatedUptime(false).c_str(), 0);

    send_json_field("FlowStatus", flowctrl.getActStatusWithTime()->c_str(), 0);
    send_json_num("Round", getCountFlowRounds(), 0);
    send_json_num("CpuTemp", (int)read_tempsensor(), 0);

    // ==== Build ====
    send_json_field("FirmwareVersion", libfive_git_version(), 0);
    send_json_field("BuildTime", build_time(), 0);
    send_json_field("HTMLVersion", getHTMLversion().c_str(), 0);

    // ==== Chip ====
    send_json_num("ChipCores", chipInfo.cores, 0);
    send_json_num("ChipRevision", chipInfo.revision, 0);
    send_json_num("ChipFeatures", chipInfo.features, 0);

    // ==== Network ====
    send_json_field("Hostname", wlan_config.hostname.c_str(), 0);
    send_json_field("IP", wlan_config.ipaddress.c_str(), 0);
    send_json_field("SSID", wlan_config.ssid.c_str(), 0);
    send_json_field("RSSI", std::to_string(get_WIFI_RSSI()).c_str(), 0);

    // ==== SD Card ====
    send_json_field("SDCardManufacturer", getSDCardManufacturer().c_str(), 0);
    send_json_field("SDCardName", getSDCardName().c_str(), 0);

    // SD Card Kapazität zusätzlich in MB
    char sdCapBuf[64];
    snprintf(sdCapBuf, sizeof(sdCapBuf), "%s MB", getSDCardCapacity().c_str());
    send_json_field("SDCardCapacity", sdCapBuf, 0);

    snprintf(sdCapBuf, sizeof(sdCapBuf), "%s byte", getSDCardSectorSize().c_str());
    send_json_field("SDCardSectorSize", sdCapBuf, 0);

    snprintf(sdCapBuf, sizeof(sdCapBuf), "%s MB", getSDCardPartitionSize().c_str());
    send_json_field("SDCardPartitionSize", sdCapBuf, 0);

    snprintf(sdCapBuf, sizeof(sdCapBuf), "%s MB", getSDCardFreePartitionSpace().c_str());
    send_json_field("SDCardFreePartitionSpace", sdCapBuf, 0);

    snprintf(sdCapBuf, sizeof(sdCapBuf), "%s byte", getSDCardPartitionAllocationSize().c_str());
    send_json_field("SDCardPartitionAllocationSize", sdCapBuf, 0);

    // ==== Heap Info (Bytes + MB + Prozent) ====
    send_json_heap_mb("RAMTotalFree", heap.RAMTotalFree, 0);
    send_json_heap_mb("RAMTotalLargestFree", heap.RAMTotalLargestFree, 0);
    send_json_heap_mb("RAMTotalMinFree", heap.RAMTotalMinFree, 0);
    send_json_heap_mb("ExtRAMFree", heap.ExtRAMFree, 0);
    send_json_heap_mb("ExtRAMLargestFree", heap.ExtRAMLargestFree, 0);
    send_json_heap_mb("ExtRAMMinFree", heap.ExtRAMMinFree, 0);
    send_json_heap_mb("IntRAMFree", heap.IntRAMFree, 0);
    send_json_heap_mb("IntRAMLargestFree", heap.IntRAMLargestFree, 0);
    send_json_heap_mb("IntRAMMinFree", heap.IntRAMMinFree, 1);

    httpd_resp_sendstr_chunk(req, "}");
    httpd_resp_sendstr_chunk(req, NULL);

    return ESP_OK;
}

/* An HTTP GET handler */
esp_err_t info_get_handler(httpd_req_t *req)
{
    char _query[200];
    if (httpd_req_get_url_query_str(req, _query, 200) != ESP_OK)
    {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid query string");
    }

    char _valuechar[30];
    if (httpd_query_key_value(_query, "type", _valuechar, 30) != ESP_OK)
    {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing or invalid 'type' query parameter (too long value?)");
    }

    std::string _task = std::string(_valuechar);

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    if (_task.compare("FlowStatus") == 0)
    {
        return httpd_resp_sendstr(req, flowctrl.getActStatusWithTime()->c_str());
    }
    else if (_task.compare("CpuTemp") == 0)
    {
        return httpd_resp_sendstr(req, std::to_string((int)read_tempsensor()).c_str());
    }
    else if (_task.compare("Round") == 0)
    {
        char formated[10] = "";
        snprintf(formated, sizeof(formated), "%d", getCountFlowRounds());
        return httpd_resp_sendstr(req, formated);
    }
    else if (_task.compare("Uptime") == 0)
    {
        return httpd_resp_sendstr(req, getFormatedUptime(false).c_str());
    }
    else if (_task.compare("Date") == 0)
    {
        return httpd_resp_sendstr(req, getCurrentTimeString("%Y-%m-%d %H:%M:%S").c_str());
    }
    else if (_task.compare("Hostname") == 0)
    {
        return httpd_resp_sendstr(req, wlan_config.hostname.c_str());
    }
    else if (_task.compare("IP") == 0)
    {
        return httpd_resp_sendstr(req, getIPAddress()->c_str());
    }
    else if (_task.compare("SSID") == 0)
    {
        return httpd_resp_sendstr(req, getSSID()->c_str());
    }
    else if (_task.compare("RSSI") == 0)
    {
        return httpd_resp_sendstr(req, std::to_string(get_WIFI_RSSI()).c_str());
    }
    else if (_task.compare("GitBranch") == 0)
    {
        return httpd_resp_sendstr(req, libfive_git_branch());
    }
    else if (_task.compare("GitTag") == 0)
    {
        return httpd_resp_sendstr(req, libfive_git_version());
    }
    else if (_task.compare("GitRevision") == 0)
    {
        return httpd_resp_sendstr(req, libfive_git_revision());
    }
    else if (_task.compare("BuildTime") == 0)
    {
        return httpd_resp_sendstr(req, build_time());
    }
    else if (_task.compare("FirmwareVersion") == 0)
    {
        return httpd_resp_sendstr(req, getFwVersion().c_str());
    }
    else if (_task.compare("HTMLVersion") == 0)
    {
        return httpd_resp_sendstr(req, getHTMLversion().c_str());
    }
    else if (_task.compare("SDCardPartitionSize") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardPartitionSize().c_str());
    }
    else if (_task.compare("SDCardFreePartitionSpace") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardFreePartitionSpace().c_str());
    }
    else if (_task.compare("SDCardPartitionAllocationSize") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardPartitionAllocationSize().c_str());
    }
    else if (_task.compare("SDCardManufacturer") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardManufacturer().c_str());
    }
    else if (_task.compare("SDCardName") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardName().c_str());
    }
    else if (_task.compare("SDCardCapacity") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardCapacity().c_str());
    }
    else if (_task.compare("SDCardSectorSize") == 0)
    {
        return httpd_resp_sendstr(req, getSDCardSectorSize().c_str());
    }
    else if (_task.compare("ChipCores") == 0)
    {
        esp_chip_info_t chipInfo;
        esp_chip_info(&chipInfo);
        return httpd_resp_sendstr(req, to_string(chipInfo.cores).c_str());
    }
    else if (_task.compare("ChipRevision") == 0)
    {
        esp_chip_info_t chipInfo;
        esp_chip_info(&chipInfo);
        return httpd_resp_sendstr(req, to_string(chipInfo.revision).c_str());
    }
    else if (_task.compare("ChipFeatures") == 0)
    {
        esp_chip_info_t chipInfo;
        esp_chip_info(&chipInfo);
        return httpd_resp_sendstr(req, to_string(chipInfo.features).c_str());
    }
    else
    {
        char formatted[256];
        snprintf(formatted, sizeof(formatted), "Unknown value for parameter info 'type': '%s'\n", _task.c_str());
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, formatted);
    }
}

esp_err_t img_tmp_handler(httpd_req_t *req)
{
    ESP_LOGD(TAG, "uri: %s", req->uri);

    char *base_path = (char *)req->user_ctx;
    std::string filetosend(base_path);

    char filepath[50];
    const char *filename = get_path_from_uri(filepath, base_path, req->uri + sizeof("/img_tmp/") - 1, sizeof(filepath));
    ESP_LOGD(TAG, "1 uri: %s, filename: %s, filepath: %s", req->uri, filename, filepath);

    filetosend = filetosend + "/img_tmp/" + std::string(filename);
    ESP_LOGD(TAG, "File to upload: %s", filetosend.c_str());

    return send_file(req, filetosend);
}

esp_err_t img_tmp_virtual_handler(httpd_req_t *req)
{
    ESP_LOGD(TAG, "uri: %s", req->uri);

    char *base_path = (char *)req->user_ctx;
    std::string filetosend(base_path);

    char filepath[50];
    const char *filename = get_path_from_uri(filepath, base_path, req->uri + sizeof("/img_tmp/") - 1, sizeof(filepath));
    ESP_LOGD(TAG, "1 uri: %s, filename: %s, filepath: %s", req->uri, filename, filepath);

    filetosend = std::string(filename);
    ESP_LOGD(TAG, "File to upload: %s", filetosend.c_str());

    // Serve raw.jpg
    if (filetosend == "raw.jpg")
    {
        return GetRawJPG(req);
    }

    // Serve alg.jpg, alg_roi.jpg or digit and analog ROIs
    if (ESP_OK == GetJPG(req, filetosend))
    {
        return ESP_OK;
    }

    // File was not served already --> serve with img_tmp_handler
    return img_tmp_handler(req);
}

void register_server_main_uri(httpd_handle_t server, const char *base_path)
{
    static struct file_server_data *server_data = NULL;

    /* Validate file storage base path */
    if (!base_path)
    {
        base_path = MOUNT_POINT;
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File server base_path not set");
    }

    if (server_data)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File server already started");
    }

    /* Allocate memory for server data */
    server_data = (file_server_data *)calloc(1, sizeof(struct file_server_data));
    if (!server_data)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to allocate memory for server data");
    }
    strlcpy(server_data->base_path, base_path, sizeof(server_data->base_path));

    httpd_uri_t info_get_handle = {
        .uri = "/info",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(info_get_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &info_get_handle);

    httpd_uri_t sysinfo_handle = {
        .uri = "/sysinfo",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(sysinfo_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &sysinfo_handle);

    httpd_uri_t sysinfo_json_handle = {
        .uri = "/sysinfojson",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(sysinfo_json_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &sysinfo_json_handle);

    httpd_uri_t starttime_tmp_handle = {
        .uri = "/starttime",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(starttime_get_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &starttime_tmp_handle);

    httpd_uri_t img_tmp_handle = {
        .uri = "/img_tmp/*",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(img_tmp_virtual_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &img_tmp_handle);

    httpd_uri_t main_rest_handle = {
        .uri = "/*",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(main_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &main_rest_handle);

    /** when adding a new handler, make sure to increment the value for config.max_uri_handlers in `main/server_main.cpp` */
}
