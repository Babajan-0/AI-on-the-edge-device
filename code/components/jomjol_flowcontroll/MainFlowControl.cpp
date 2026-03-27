#include "MainFlowControl.h"

#include <string>
#include <vector>
#include "string.h"
#include "esp_log.h"
#include <esp_timer.h>

#include <iomanip>
#include <sstream>

#include "defines.h"
#include "Helper.h"
#include "statusled.h"

#include "esp_camera.h"
#include "time_sntp.h"
#include "ClassControlCamera.h"

#include "ClassFlowControl.h"

#include "ClassLogFile.h"
#include "server_GPIO.h"

#include "server_file.h"

#include "read_wlanini.h"
#include "connect_wlan.h"
#include "psram.h"
#include "basic_auth.h"

static const char *TAG = "MainFlowControl";

// support IDF 5.x
#ifndef portTICK_RATE_MS
#define portTICK_RATE_MS portTICK_PERIOD_MS
#endif

ClassFlowControl flowctrl;

TaskHandle_t xHandletask_autodoFlow = NULL;

bool bTaskAutoFlowCreated = false;
bool flowisrunning = false;

long auto_interval = 0;
bool autostartIsEnabled = false;

int countRounds = 0;
bool isPlannedReboot = false;

// #define DEBUG_DETAIL_ON
// #define HEAP_FRAGMENTATION_CHECK_ON

static esp_err_t send_response(httpd_req_t *req, const char *msg)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t send_response_err(httpd_req_t *req, const char *msg)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, msg);
    return ESP_ERR_NOT_FOUND;
}

void CheckIsPlannedReboot(void)
{
    FILE *pFile = fopen("/sdcard/reboot.txt", "r");
    if (pFile == NULL)
    {
        // LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Initial boot or not a planned reboot");
        isPlannedReboot = false;
    }
    else
    {
        fclose(pFile);
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Planned reboot");
        DeleteFile("/sdcard/reboot.txt"); // Prevent Boot Loop!!!
        isPlannedReboot = true;
    }
}

bool getIsPlannedReboot(void)
{
    return isPlannedReboot;
}

int getCountFlowRounds(void)
{
    return countRounds;
}

esp_err_t GetJPG(std::string _filename, httpd_req_t *req)
{
    return flowctrl.GetJPGStream(_filename, req);
}

esp_err_t GetRawJPG(httpd_req_t *req)
{
    return flowctrl.SendRawJPG(req);
}

bool isSetupModusActive(void)
{
    return flowctrl.getStatusSetupModus();
}

void DeleteMainFlowTask(void)
{
#ifdef DEBUG_DETAIL_ON
    ESP_LOGD(TAG, "DeleteMainFlowTask: xHandletask_autodoFlow: %ld", (long)xHandletask_autodoFlow);
#endif

    if (xHandletask_autodoFlow != NULL)
    {
        vTaskDelete(xHandletask_autodoFlow);
        xHandletask_autodoFlow = NULL;
    }

#ifdef DEBUG_DETAIL_ON
    ESP_LOGD(TAG, "Killed: xHandletask_autodoFlow");
#endif
}

void doInit(void)
{
#ifdef DEBUG_DETAIL_ON
    ESP_LOGD(TAG, "Start flowctrl.InitFlow(config);");
#endif
    flowctrl.InitFlow(CONFIG_FILE);
#ifdef DEBUG_DETAIL_ON
    ESP_LOGD(TAG, "Finished flowctrl.InitFlow(config);");
#endif

    /* GPIO handler has to be initialized before MQTT init to ensure proper topic subscription */
    gpio_handler_init();

#ifdef ENABLE_MQTT
    flowctrl.StartMQTTService();
#endif // ENABLE_MQTT
}

bool doflow(void)
{
    std::string zw_time = getCurrentTimeString(LOGFILE_TIME_FORMAT);
    ESP_LOGD(TAG, "doflow - start %s", zw_time.c_str());
    flowisrunning = true;
    flowctrl.doFlow(zw_time);
    flowisrunning = false;

#ifdef DEBUG_DETAIL_ON
    ESP_LOGD(TAG, "doflow - end %s", zw_time.c_str());
#endif

    return true;
}

esp_err_t handler_get_heap(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_get_heap - Start");
    ESP_LOGD(TAG, "handler_get_heap uri: %s", req->uri);
#endif

    std::string zw = "Heap info:<br>" + getESPHeapInfo();

#ifdef TASK_ANALYSIS_ON
    char *pcTaskList = (char *)calloc_psram_heap(std::string(TAG) + "->pcTaskList", 1, sizeof(char) * 768, MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
    if (pcTaskList)
    {
        vTaskList(pcTaskList);
        zw = zw + "<br><br>Task info:<br><pre>Name | State | Prio | Lowest stacksize | Creation order | CPU (-1=NoAffinity)<br>" + std::string(pcTaskList) + "</pre>";
        free_psram_heap(std::string(TAG) + "->pcTaskList", pcTaskList);
    }
    else
    {
        zw = zw + "<br><br>Task info:<br>ERROR - Allocation of TaskList buffer in PSRAM failed";
    }
#endif

    if (zw.length() > 0)
    {
        return send_response(req, zw.c_str());
    }
    else
    {
        return send_response(req, NULL);
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_get_heap - Done");
#endif
}

esp_err_t handler_init(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_init - Start");
    ESP_LOGD(TAG, "handler_doinit uri: %s", req->uri);
#endif

    send_response(req, "Init started<br>");

    doInit();

    return httpd_resp_send(req, "Init done<br>", HTTPD_RESP_USE_STRLEN);

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_init - Done");
#endif
}

esp_err_t handler_stream(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_stream - Start");
    ESP_LOGD(TAG, "handler_stream uri: %s", req->uri);
#endif

    char _query[50];
    char _value[10];
    bool flashlightOn = false;

    if (httpd_req_get_url_query_str(req, _query, 50) == ESP_OK)
    {
        if (httpd_query_key_value(_query, "flashlight", _value, 10) == ESP_OK)
        {
#ifdef DEBUG_DETAIL_ON
            ESP_LOGD(TAG, "flashlight is found%s", _value);
#endif
            if (strlen(_value) > 0)
            {
                flashlightOn = true;
            }
        }
    }

    return Camera.capture_to_stream(req, flashlightOn);

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_stream - Done");
#endif
}

esp_err_t handler_flow_start(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_flow_start - Start");
#endif

    ESP_LOGD(TAG, "handler_flow_start uri: %s", req->uri);

    if (autostartIsEnabled)
    {
        xTaskAbortDelay(xHandletask_autodoFlow); // Delay will be aborted if task is in blocked (waiting) state. If task is already running, no action
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Flow start triggered by REST API /flow_start");
        return send_response(req, "The flow is going to be started immediately or is already running");
    }
    else
    {
        LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Flow start triggered by REST API, but flow is not active!");
        return send_response_err(req, "Flow start triggered by REST API, but flow is not active");
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_flow_start - Done");
#endif
}

#ifdef ENABLE_MQTT
esp_err_t MQTTCtrlFlowStart(std::string _topic)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("MQTTCtrlFlowStart - Start");
#endif

    ESP_LOGD(TAG, "MQTTCtrlFlowStart: topic %s", _topic.c_str());

    if (autostartIsEnabled)
    {
        xTaskAbortDelay(xHandletask_autodoFlow); // Delay will be aborted if task is in blocked (waiting) state. If task is already running, no action
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Flow start triggered by MQTT topic " + _topic);
    }
    else
    {
        LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Flow start triggered by MQTT topic " + _topic + ", but flow is not active!");
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("MQTTCtrlFlowStart - Done");
#endif

    return ESP_OK;
}
#endif // ENABLE_MQTT

esp_err_t handler_json(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_json - Start");
#endif

    ESP_LOGD(TAG, "handler_JSON uri: %s", req->uri);

    if (bTaskAutoFlowCreated)
    {
        httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
        httpd_resp_set_type(req, "application/json");

        std::string zw = flowctrl.getJSON();
        if (zw.length() > 0)
        {
            return httpd_resp_send(req, zw.c_str(), zw.length());
        }
        else
        {
            return httpd_resp_send(req, NULL, 0);
        }
    }
    else
    {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Flow not (yet) started: REST API /json not yet available!");
        return ESP_ERR_NOT_FOUND;
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_JSON - Done");
#endif
}

/**
 * Generates a http response containing the OpenMetrics (https://openmetrics.io/) text wire format
 * according to https://github.com/OpenObservability/OpenMetrics/blob/main/specification/OpenMetrics.md#text-format.
 *
 * A MetricFamily with a Metric for each Sequence is provided. If no valid value is available, the metric is not provided.
 * MetricPoints are provided without a timestamp. Additional metrics with some device information is also provided.
 *
 * The metric name prefix is 'ai_on_the_edge_device_'.
 *
 * example configuration for Prometheus (`prometheus.yml`):
 *
 *    - job_name: watermeter
 *      static_configs:
 *        - targets: ['watermeter.fritz.box']
 *
 */
esp_err_t handler_openmetrics(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_openmetrics - Start");
#endif

    ESP_LOGD(TAG, "handler_openmetrics uri: %s", req->uri);

    if (bTaskAutoFlowCreated)
    {
        httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
        httpd_resp_set_type(req, "text/plain"); // application/openmetrics-text is not yet supported by prometheus so we use text/plain for now

        string metricNamePrefix;
        metricNamePrefix.reserve(1024); // verhindert Realloc
        metricNamePrefix = "ai_on_the_edge_device";

        // get current measurement (flow)
        string response = createSequenceMetrics(metricNamePrefix, flowctrl.getNumbers());

        // CPU Temperature
        response += createMetric(metricNamePrefix + "_cpu_temperature_celsius", "current cpu temperature in celsius", "gauge", std::to_string((int)read_tempsensor()));

        // WiFi signal strength
        response += createMetric(metricNamePrefix + "_rssi_dbm", "current WiFi signal strength in dBm", "gauge", std::to_string(get_WIFI_RSSI()));

        // memory info
        response += createMetric(metricNamePrefix + "_memory_heap_free_bytes", "available heap memory", "gauge", std::to_string(getESPHeapSize()));

        // device uptime
        response += createMetric(metricNamePrefix + "_uptime_seconds", "device uptime in seconds", "gauge", std::to_string((long)getUpTime()));

        // data aquisition round
        response += createMetric(metricNamePrefix + "_rounds_total", "data aquisition rounds since device startup", "counter", std::to_string(countRounds));

        // the response always contains at least the metadata (HELP, TYPE) for the MetricFamily so no length check is needed
        return httpd_resp_send(req, response.c_str(), response.length());
    }
    else
    {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Flow not (yet) started: REST API /metrics not yet available!");
        return ESP_ERR_NOT_FOUND;
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_openmetrics - Done");
#endif
}

esp_err_t handler_value(httpd_req_t *req)
{
    if (!bTaskAutoFlowCreated)
    {
        return send_response_err(req, "Flow not (yet) started: REST API /value not available!");
    }

    char _query[100];
    if (httpd_req_get_url_query_str(req, _query, sizeof(_query)) != ESP_OK)
    {
        // return send_response_err(req, "An incorrect query was made!");
    }

    ESP_LOGD(TAG, "handler water counter uri: %s", req->uri);

    bool _rawValue = false;
    bool _noerror = false;
    bool _all = false;

    char _type[10] = "value";
    char _size[10];

    if (httpd_query_key_value(_query, "all", _size, sizeof(_size)) == ESP_OK)
    {
        _all = true;
    }
    if (httpd_query_key_value(_query, "type", _size, sizeof(_size)) == ESP_OK)
    {
        strncpy(_type, _size, sizeof(_type));
    }
    if (httpd_query_key_value(_query, "rawvalue", _size, sizeof(_size)) == ESP_OK)
    {
        _rawValue = true;
    }
    if (httpd_query_key_value(_query, "noerror", _size, sizeof(_size)) == ESP_OK)
    {
        _noerror = true;
    }

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    // ---------------------------
    // Case: all values requested
    // ---------------------------
    if (_all)
    {
        httpd_resp_set_type(req, "text/plain");

        int _intype = READOUT_TYPE_VALUE;

        if (strcmp(_type, "prevalue") == 0)
        {
            _intype = READOUT_TYPE_PREVALUE;
        }
        else if (strcmp(_type, "raw") == 0)
        {
            _intype = READOUT_TYPE_RAWVALUE;
        }
        else if (strcmp(_type, "error") == 0)
        {
            _intype = READOUT_TYPE_ERROR;
        }

        std::string allValues = flowctrl.getReadoutAll(_intype);
        if (!allValues.empty())
        {
            return httpd_resp_send(req, allValues.c_str(), HTTPD_RESP_USE_STRLEN);
        }

        return ESP_OK;
    }

    // ---------------------------
    // Full view check
    // ---------------------------
    char buf[256];
    char valuebuf[16];
    bool isFull = (strstr(_query, "full") != NULL);

    char statusbuf[64];
    strncpy(statusbuf, flowctrl.getActStatus()->c_str(), sizeof(statusbuf) - 1);
    statusbuf[sizeof(statusbuf) - 1] = 0;

    // ---------------------------
    // Start HTML body if full requested
    // ---------------------------
    if (isFull)
    {
        httpd_resp_set_type(req, "text/html");

        httpd_resp_sendstr_chunk(req, "<!DOCTYPE html><html lang=\"en\"xml:lang=\"en\"><head><meta charset=\"UTF-8\" /></head><body style=\"font-family: arial\">");

        if ((countRounds <= 1) && (strcmp(statusbuf, "Flow finished") != 0))
        {
            snprintf(buf, sizeof(buf), "<h3>Please wait for the first round to complete!</h3><h3>Current state: %s</h3>\n", statusbuf);
            httpd_resp_sendstr_chunk(req, buf);
        }
        else
        {
            httpd_resp_sendstr_chunk(req, "<h3>Value</h3>");
        }
    }

    // ---------------------------
    // Main readout
    // ---------------------------
    std::string tempRaw = flowctrl.getReadout(_rawValue, _noerror, 0);
    if (!tempRaw.empty())
    {
        httpd_resp_sendstr_chunk(req, tempRaw.c_str());
    }
    else
    {
        // httpd_resp_sendstr_chunk(req, "NaN");
    }

    // ---------------------------
    // Full view: Digit + Analog + Image
    // ---------------------------
    if (isFull)
    {
        if ((countRounds <= 1) && (strcmp(statusbuf, "Flow finished") != 0))
        {
            httpd_resp_sendstr_chunk(req, "</body></html>");
        }
        else
        {
            // -------- Digit ROIs --------
            httpd_resp_sendstr_chunk(req, "<hr><h3>Recognized Digit ROIs (previous round)</h3>\n<table style=\"border-spacing: 5px\"><tr style=\"text-align: center; vertical-align: top;\">\n");

            auto htmlinfodig = flowctrl.GetAllDigit();
            for (auto *roi : htmlinfodig)
            {
                if ((roi->val < 0) || (roi->val >= 10))
                {
                    strcpy(valuebuf, "NaN");
                }
                else if (flowctrl.GetTypeDigit() == Digit)
                {
                    snprintf(valuebuf, sizeof(valuebuf), "%d", (int)roi->val);
                }
                else
                {
                    snprintf(valuebuf, sizeof(valuebuf), "%.1f", roi->val);
                }

                snprintf(buf, sizeof(buf), "<td style=\"width: 100px\"><h4>%s</h4><p><img src=\"/img_tmp/%s\"></p></td>\n", valuebuf, roi->filename.c_str());
                httpd_resp_sendstr_chunk(req, buf);
                delete roi;
            }
            htmlinfodig.clear();
            httpd_resp_sendstr_chunk(req, "</tr></table>\n");

            // -------- Analog ROIs --------
            httpd_resp_sendstr_chunk(req, "<hr><h3>Recognized Analog ROIs (previous round)</h3>\n<table style=\"border-spacing: 5px\"><tr style=\"text-align: center; vertical-align: top;\">\n");

            auto htmlinfoana = flowctrl.GetAllAnalog();
            for (auto *roi : htmlinfoana)
            {
                if ((roi->val < 0) || (roi->val >= 10))
                {
                    strcpy(valuebuf, "NaN");
                }
                else
                {
                    snprintf(valuebuf, sizeof(valuebuf), "%.1f", roi->val);
                }

                snprintf(buf, sizeof(buf), "<td style=\"width: 150px;\"><h4>%s</h4><p><img src=\"/img_tmp/%s\"></p></td>\n", valuebuf, roi->filename.c_str());
                httpd_resp_sendstr_chunk(req, buf);
                delete roi;
            }
            htmlinfoana.clear();
            httpd_resp_sendstr_chunk(req, "</tr></table>\n");

            // -------- Full Image --------
            httpd_resp_sendstr_chunk(req, "<hr><h3>Full Image (current round)</h3>\n");
            if ((strcmp(statusbuf, "Initialization") == 0) || (strcmp(statusbuf, "Initialization (delayed)") == 0) || (strcmp(statusbuf, "Take Image") == 0))
            {
                snprintf(buf, sizeof(buf), "<p>Current state: %s</p>\n", statusbuf);
                httpd_resp_sendstr_chunk(req, buf);
            }
            else
            {
                httpd_resp_sendstr_chunk(req, "<img src=\"/img_tmp/alg_roi.jpg\">\n");
            }

            // Close body
            httpd_resp_sendstr_chunk(req, "</body></html>");
        }
    }

    return httpd_resp_sendstr_chunk(req, NULL);
}

esp_err_t handler_editflow(httpd_req_t *req)
{
    char _query[512];
    if (httpd_req_get_url_query_str(req, _query, 512) != ESP_OK)
    {
        return send_response_err(req, "An incorrect query was made!");
    }

    char _valuechar[30];
    if (httpd_query_key_value(_query, "task", _valuechar, 30) != ESP_OK)
    {
        return send_response_err(req, "An incorrect task was made!");
    }

    std::string _task = std::string(_valuechar);

    // wird beim Erstellen eines neuen Referenzbildes aufgerufen
    std::string *sys_status = flowctrl.getActStatus();

    if (_task.compare("namenumbers") == 0)
    {
        ESP_LOGD(TAG, "Get NUMBER list");
        return get_numbers_file_handler(req);
    }

    if (_task.compare("data") == 0)
    {
        ESP_LOGD(TAG, "Get data list");
        return get_data_file_handler(req);
    }

    if (_task.compare("tflite") == 0)
    {
        ESP_LOGD(TAG, "Get tflite list");
        return get_tflite_file_handler(req);
    }

    if (_task.compare("copy") == 0)
    {
        std::string in, out;

        if (httpd_query_key_value(_query, "in", _valuechar, 30) == ESP_OK)
        {
            in = std::string(_valuechar);
        }

        if (httpd_query_key_value(_query, "out", _valuechar, 30) == ESP_OK)
        {
            out = std::string(_valuechar);
        }

        if ((in.length() <= 0) || (out.length() <= 0))
        {
            return send_response_err(req, "Incorrect or missing parameters were sent!");
        }

        in = "/sdcard" + in;
        out = "/sdcard" + out;

        CopyFile(in, out);
        return send_response(req, "Copy Done");
    }

    if (_task.compare("cutref") == 0)
    {
        if ((sys_status->c_str() == std::string("Take Image")) || (sys_status->c_str() == std::string("Aligning")))
        {
            return send_response(req, "DeviceIsBusy");
        }

        std::string in, out;
        int x = 0, y = 0, dx = 0, dy = 0;
        bool enhance = false;

        if (httpd_query_key_value(_query, "in", _valuechar, 30) == ESP_OK)
        {
            in = std::string(_valuechar);
        }

        if (httpd_query_key_value(_query, "out", _valuechar, 30) == ESP_OK)
        {
            out = std::string(_valuechar);
        }

        if (httpd_query_key_value(_query, "x", _valuechar, 30) == ESP_OK)
        {
            std::string _x = std::string(_valuechar);
            if (isStringNumeric(_x))
            {
                x = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "y", _valuechar, 30) == ESP_OK)
        {
            std::string _y = std::string(_valuechar);
            if (isStringNumeric(_y))
            {
                y = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "dx", _valuechar, 30) == ESP_OK)
        {
            std::string _dx = std::string(_valuechar);
            if (isStringNumeric(_dx))
            {
                dx = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "dy", _valuechar, 30) == ESP_OK)
        {
            std::string _dy = std::string(_valuechar);
            if (isStringNumeric(_dy))
            {
                dy = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "enhance", _valuechar, 10) == ESP_OK)
        {
            string _enhance = std::string(_valuechar);
            if (_enhance.compare("true") == 0)
            {
                enhance = true;
            }
        }

        if ((in.length() <= 0) || (out.length() <= 0) || (x < 0) || (y < 0) || (dx <= 0) || (dy <= 0))
        {
            return send_response_err(req, "Incorrect or missing parameters were sent!");
        }

        in = "/sdcard" + in;
        out = "/sdcard" + out;

        std::string out2 = out.substr(0, out.length() - 4) + "_org.jpg";

        if (psram_init_shared_memory_for_take_image_step())
        {
#ifdef HEAP_FRAGMENTATION_CHECK_ON
            heap_fragmentation_check("handler_editflow(cutref) - start");
#endif
            LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Image for Alignment Mark Update...");

            CAlignAndCutImage *caic = new CAlignAndCutImage("cutref", in);
            caic->ImageCutAndSave(out2, x, y, dx, dy);
            delete caic;

            CImageBasis *cim = new CImageBasis("cutref", out2);

            if (enhance)
            {
                // cim->Contrast(90);
                cim->PrepareBrightImageEnhanced(0.8f, -10.0f, true);
            }

            cim->ImageSaveToFile(out);
            delete cim;

            psram_deinit_shared_memory_for_take_image_step();
            return send_response(req, "CutImage Done");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
            heap_fragmentation_check("handler_editflow(cutref) - end");
#endif
        }
        else
        {
            LogFile.WriteToFile(ESP_LOG_WARN, TAG, std::string("Image for Alignment Mark not possible while device") + " is busy with a round (Current State: '" + *flowctrl.getActStatus() + "')!");
            return send_response(req, "DeviceIsBusy");
        }
    }

    if ((_task.compare("test_take") == 0) || (_task.compare("cam_settings") == 0))
    {
        if (sys_status->c_str() == std::string("Take Image"))
        {
            return send_response(req, "DeviceIsBusy");
        }

        std::string _host = "";

        // laden der aktuellen Kameraeinstellungen(CCstatus) in den Zwischenspeicher(CFstatus)
        Camera.set_camera_config_from_to(&CCstatus, &CFstatus); // CCstatus >>> CFstatus

        if (httpd_query_key_value(_query, "host", _valuechar, 30) == ESP_OK)
        {
            _host = std::string(_valuechar);
        }

        if (httpd_query_key_value(_query, "waitb", _valuechar, 30) == ESP_OK)
        {
            std::string _waitb = std::string(_valuechar);
            if (isStringNumeric(_waitb))
            {
                CFstatus.WaitBeforePicture = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "xclk", _valuechar, 30) == ESP_OK)
        {
            std::string _xclk = std::string(_valuechar);
            if (isStringNumeric(_xclk))
            {
                CFstatus.CamXclkFreqMhz = atoi(_valuechar);
            }
        }

        if (httpd_query_key_value(_query, "aecgc", _valuechar, 30) == ESP_OK)
        {
            std::string _aecgc = std::string(_valuechar);
            if (isStringNumeric(_aecgc))
            {
                switch (atoi(_valuechar))
                {
                case 1:
                    CFstatus.ImageGainceiling = GAINCEILING_4X;
                    break;
                case 2:
                    CFstatus.ImageGainceiling = GAINCEILING_8X;
                    break;
                case 3:
                    CFstatus.ImageGainceiling = GAINCEILING_16X;
                    break;
                case 4:
                    CFstatus.ImageGainceiling = GAINCEILING_32X;
                    break;
                case 5:
                    CFstatus.ImageGainceiling = GAINCEILING_64X;
                    break;
                case 6:
                    CFstatus.ImageGainceiling = GAINCEILING_128X;
                    break;
                default:
                    CFstatus.ImageGainceiling = GAINCEILING_2X;
                }
            }
            else
            {
                if (_aecgc == "X4")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_4X;
                }
                else if (_aecgc == "X8")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_8X;
                }
                else if (_aecgc == "X16")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_16X;
                }
                else if (_aecgc == "X32")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_32X;
                }
                else if (_aecgc == "X64")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_64X;
                }
                else if (_aecgc == "X128")
                {
                    CFstatus.ImageGainceiling = GAINCEILING_128X;
                }
                else
                {
                    CFstatus.ImageGainceiling = GAINCEILING_2X;
                }
            }
        }

        if (httpd_query_key_value(_query, "qual", _valuechar, 30) == ESP_OK)
        {
            std::string _qual = std::string(_valuechar);
            if (isStringNumeric(_qual))
            {
                CFstatus.ImageQuality = clipInt(atoi(_valuechar), 63, 6);
            }
        }

        if (httpd_query_key_value(_query, "bri", _valuechar, 30) == ESP_OK)
        {
            std::string _bri = std::string(_valuechar);
            if (isStringNumeric(_bri))
            {
                CFstatus.ImageBrightness = clipInt(atoi(_valuechar), 2, -2);
            }
        }

        if (httpd_query_key_value(_query, "con", _valuechar, 30) == ESP_OK)
        {
            std::string _con = std::string(_valuechar);
            if (isStringNumeric(_con))
            {
                CFstatus.ImageContrast = clipInt(atoi(_valuechar), 2, -2);
            }
        }

        if (httpd_query_key_value(_query, "sat", _valuechar, 30) == ESP_OK)
        {
            std::string _sat = std::string(_valuechar);
            if (isStringNumeric(_sat))
            {
                CFstatus.ImageSaturation = clipInt(atoi(_valuechar), 2, -2);
            }
        }

        if (httpd_query_key_value(_query, "shp", _valuechar, 30) == ESP_OK)
        {
            std::string _shp = std::string(_valuechar);
            if (isStringNumeric(_shp))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageSharpness = clipInt(atoi(_valuechar), 2, -2);
                }
                else
                {
                    CFstatus.ImageSharpness = clipInt(atoi(_valuechar), 3, -3);
                }
            }
        }

        if (httpd_query_key_value(_query, "ashp", _valuechar, 30) == ESP_OK)
        {
            std::string _ashp = std::string(_valuechar);
            CFstatus.ImageAutoSharpness = alphanumericToBoolean(_ashp);
        }

        if (httpd_query_key_value(_query, "spe", _valuechar, 30) == ESP_OK)
        {
            std::string _spe = std::string(_valuechar);
            if (isStringNumeric(_spe))
            {
                CFstatus.ImageSpecialEffect = clipInt(atoi(_valuechar), 6, 0);
            }
            else
            {
                if (_spe == "negative")
                {
                    CFstatus.ImageSpecialEffect = 1;
                }
                else if (_spe == "grayscale")
                {
                    CFstatus.ImageSpecialEffect = 2;
                }
                else if (_spe == "red")
                {
                    CFstatus.ImageSpecialEffect = 3;
                }
                else if (_spe == "green")
                {
                    CFstatus.ImageSpecialEffect = 4;
                }
                else if (_spe == "blue")
                {
                    CFstatus.ImageSpecialEffect = 5;
                }
                else if (_spe == "retro")
                {
                    CFstatus.ImageSpecialEffect = 6;
                }
                else
                {
                    CFstatus.ImageSpecialEffect = 0;
                }
            }
        }

        if (httpd_query_key_value(_query, "wbm", _valuechar, 30) == ESP_OK)
        {
            std::string _wbm = std::string(_valuechar);
            if (isStringNumeric(_wbm))
            {
                CFstatus.ImageWbMode = clipInt(atoi(_valuechar), 4, 0);
            }
            else
            {
                if (_wbm == "sunny")
                {
                    CFstatus.ImageWbMode = 1;
                }
                else if (_wbm == "cloudy")
                {
                    CFstatus.ImageWbMode = 2;
                }
                else if (_wbm == "office")
                {
                    CFstatus.ImageWbMode = 3;
                }
                else if (_wbm == "home")
                {
                    CFstatus.ImageWbMode = 4;
                }
                else
                {
                    CFstatus.ImageWbMode = 0;
                }
            }
        }

        if (httpd_query_key_value(_query, "awb", _valuechar, 30) == ESP_OK)
        {
            std::string _awb = std::string(_valuechar);
            CFstatus.ImageAwb = alphanumericToBoolean(_awb);
        }

        if (httpd_query_key_value(_query, "awbg", _valuechar, 30) == ESP_OK)
        {
            std::string _awbg = std::string(_valuechar);
            CFstatus.ImageAwbGain = alphanumericToBoolean(_awbg);
        }

        if (httpd_query_key_value(_query, "aec", _valuechar, 30) == ESP_OK)
        {
            std::string _aec = std::string(_valuechar);
            CFstatus.ImageAec = alphanumericToBoolean(_aec);
        }

        if (httpd_query_key_value(_query, "aec2", _valuechar, 30) == ESP_OK)
        {
            std::string _aec2 = std::string(_valuechar);
            CFstatus.ImageAec2 = alphanumericToBoolean(_aec2);
        }

        if (httpd_query_key_value(_query, "ael", _valuechar, 30) == ESP_OK)
        {
            std::string _ael = std::string(_valuechar);
            if (isStringNumeric(_ael))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageAeLevel = clipInt(atoi(_valuechar), 2, -2);
                }
                else
                {
                    CFstatus.ImageAeLevel = clipInt(atoi(_valuechar), 5, -5);
                }
            }
        }

        if (httpd_query_key_value(_query, "aecv", _valuechar, 30) == ESP_OK)
        {
            std::string _aecv = std::string(_valuechar);
            if (isStringNumeric(_aecv))
            {
                CFstatus.ImageAecValue = clipInt(atoi(_valuechar), 1200, 0);
            }
        }

        if (httpd_query_key_value(_query, "agc", _valuechar, 30) == ESP_OK)
        {
            std::string _agc = std::string(_valuechar);
            CFstatus.ImageAgc = alphanumericToBoolean(_agc);
        }

        if (httpd_query_key_value(_query, "agcg", _valuechar, 30) == ESP_OK)
        {
            std::string _agcg = std::string(_valuechar);
            if (isStringNumeric(_agcg))
            {
                CFstatus.ImageAgcGain = clipInt(atoi(_valuechar), 30, 0);
            }
        }

        if (httpd_query_key_value(_query, "bpc", _valuechar, 30) == ESP_OK)
        {
            std::string _bpc = std::string(_valuechar);
            CFstatus.ImageBpc = alphanumericToBoolean(_bpc);
        }

        if (httpd_query_key_value(_query, "wpc", _valuechar, 30) == ESP_OK)
        {
            std::string _wpc = std::string(_valuechar);
            CFstatus.ImageWpc = alphanumericToBoolean(_wpc);
        }

        if (httpd_query_key_value(_query, "rgma", _valuechar, 30) == ESP_OK)
        {
            std::string _rgma = std::string(_valuechar);
            CFstatus.ImageRawGma = alphanumericToBoolean(_rgma);
        }

        if (httpd_query_key_value(_query, "lenc", _valuechar, 30) == ESP_OK)
        {
            std::string _lenc = std::string(_valuechar);
            CFstatus.ImageLenc = alphanumericToBoolean(_lenc);
        }

        if (httpd_query_key_value(_query, "mirror", _valuechar, 30) == ESP_OK)
        {
            std::string _mirror = std::string(_valuechar);
            CFstatus.ImageHmirror = alphanumericToBoolean(_mirror);
        }

        if (httpd_query_key_value(_query, "flip", _valuechar, 30) == ESP_OK)
        {
            std::string _flip = std::string(_valuechar);
            CFstatus.ImageVflip = alphanumericToBoolean(_flip);
        }

        if (httpd_query_key_value(_query, "dcw", _valuechar, 30) == ESP_OK)
        {
            std::string _dcw = std::string(_valuechar);
            CFstatus.ImageDcw = alphanumericToBoolean(_dcw);
        }

        if (httpd_query_key_value(_query, "den", _valuechar, 30) == ESP_OK)
        {
            std::string _idlv = std::string(_valuechar);
            if (isStringNumeric(_idlv))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageDenoise = 0;
                }
                else
                {
                    CFstatus.ImageDenoise = clipInt(atoi(_valuechar), 8, 0);
                }
            }
        }

        if (httpd_query_key_value(_query, "zoom", _valuechar, 30) == ESP_OK)
        {
            std::string _zoom = std::string(_valuechar);
            CFstatus.ImageZoomEnabled = alphanumericToBoolean(_zoom);
        }

        if (httpd_query_key_value(_query, "zoomx", _valuechar, 30) == ESP_OK)
        {
            std::string _zoomx = std::string(_valuechar);
            if (isStringNumeric(_zoomx))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageZoomOffsetX = clipInt(atoi(_valuechar), 480, -480);
                }
                else if (Camera.CamSensorId == OV3660_PID)
                {
                    CFstatus.ImageZoomOffsetX = clipInt(atoi(_valuechar), 704, -704);
                }
                else if (Camera.CamSensorId == OV5640_PID)
                {
                    CFstatus.ImageZoomOffsetX = clipInt(atoi(_valuechar), 960, -960);
                }
            }
        }

        if (httpd_query_key_value(_query, "zoomy", _valuechar, 30) == ESP_OK)
        {
            std::string _zoomy = std::string(_valuechar);
            if (isStringNumeric(_zoomy))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageZoomOffsetY = clipInt(atoi(_valuechar), 360, -360);
                }
                else if (Camera.CamSensorId == OV3660_PID)
                {
                    CFstatus.ImageZoomOffsetY = clipInt(atoi(_valuechar), 528, -528);
                }
                else if (Camera.CamSensorId == OV5640_PID)
                {
                    CFstatus.ImageZoomOffsetY = clipInt(atoi(_valuechar), 720, -720);
                }
            }
        }

        if (httpd_query_key_value(_query, "zooms", _valuechar, 30) == ESP_OK)
        {
            std::string _zooms = std::string(_valuechar);
            if (isStringNumeric(_zooms))
            {
                if (Camera.CamSensorId == OV2640_PID)
                {
                    CFstatus.ImageZoomSize = clipInt(atoi(_valuechar), 29, 0);
                }
                else if (Camera.CamSensorId == OV3660_PID)
                {
                    CFstatus.ImageZoomSize = clipInt(atoi(_valuechar), 43, 0);
                }
                else if (Camera.CamSensorId == OV5640_PID)
                {
                    CFstatus.ImageZoomSize = clipInt(atoi(_valuechar), 59, 0);
                }
            }
        }

        if (httpd_query_key_value(_query, "ledi", _valuechar, 30) == ESP_OK)
        {
            std::string _ledi = std::string(_valuechar);
            if (isStringNumeric(_ledi))
            {
                CFstatus.ImageLedIntensity = Camera.SetLEDIntensity(atoi(_valuechar));
            }
        }

        if (_task.compare("cam_settings") == 0)
        {
            // wird aufgerufen, wenn das Referenzbild + Kameraeinstellungen gespeichert wurden
            Camera.set_camera_config_from_to(&CFstatus, &CCstatus); // CFstatus >>> CCstatus

            // Kameraeinstellungen wurden verädert
            Camera.changedCameraSettings = true;
            Camera.CamTempImage = false;

            return send_response(req, "CamSettingsSet");
        }
        else
        {
            // Kameraeinstellungen wurden verädert
            Camera.changedCameraSettings = true;
            Camera.CamTempImage = true;

            return send_response(req, flowctrl.doSingleStep("[TakeImage]", _host).c_str());
        }
    }

    if (_task.compare("test_align") == 0)
    {
        if ((sys_status->c_str() == std::string("Take Image")) || (sys_status->c_str() == std::string("Aligning")))
        {
            return send_response(req, "DeviceIsBusy");
        }

        std::string _host = "";

        if (httpd_query_key_value(_query, "host", _valuechar, 30) == ESP_OK)
        {
            _host = std::string(_valuechar);
        }

        return send_response(req, flowctrl.doSingleStep("[Alignment]", _host).c_str());
    }

    return send_response_err(req, "An incorrect task was made!");
}

esp_err_t handler_statusflow(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_statusflow - Start");
#endif

    if (bTaskAutoFlowCreated)
    {
#ifdef DEBUG_DETAIL_ON
        ESP_LOGD(TAG, "handler_statusflow: %s", req->uri);
#endif
        return send_response(req, flowctrl.getActStatusWithTime()->c_str());
    }
    else
    {
        return send_response(req, "Flow task not yet created");
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_statusflow - Done");
#endif
}

esp_err_t handler_cputemp(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_cputemp - Start");
#endif

    return send_response(req, std::to_string((int)read_tempsensor()).c_str());

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_cputemp - End");
#endif
}

esp_err_t handler_rssi(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_rssi - Start");
#endif

    if (getWIFIisConnected())
    {
        return send_response(req, std::to_string(get_WIFI_RSSI()).c_str());
    }
    else
    {
        return send_response_err(req, "WIFI not (yet) connected: REST API /rssi not available!");
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_rssi - End");
#endif
}

esp_err_t handler_current_date(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_uptime - Start");
#endif

    send_response(req, getCurrentTimeString("%Y-%m-%d %H:%M:%S").c_str());

    /* Respond with an empty chunk to signal HTTP response completion */
    return httpd_resp_sendstr_chunk(req, NULL);

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_uptime - End");
#endif
}

esp_err_t handler_uptime(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_uptime - Start");
#endif

    return send_response(req, getFormatedUptime(false).c_str());

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_uptime - End");
#endif
}

esp_err_t handler_prevalue(httpd_req_t *req)
{
#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_prevalue - Start");
    ESP_LOGD(TAG, "handler_prevalue: %s", req->uri);
#endif

    // Default usage message when handler gets called without any parameter
    const std::string RESTUsageInfo =
        "00: Handler usage:<br>"
        "- To retrieve actual PreValue, please provide only a numbersname, e.g. /setPreValue?numbers=main<br>"
        "- To set PreValue to a new value, please provide a numbersname and a value, e.g. /setPreValue?numbers=main&value=1234.5678<br>"
        "NOTE:<br>"
        "value >= 0.0: Set PreValue to provided value<br>"
        "value <  0.0: Set PreValue to actual RAW value (as long RAW value is a valid number, without N)";

    // Default return error message when no return is programmed
    std::string sReturnMessage = "E90: Uninitialized";

    char _query[100];
    char _numbersname[50] = "default";
    char _value[20] = "";

    if (httpd_req_get_url_query_str(req, _query, 100) == ESP_OK)
    {
#ifdef DEBUG_DETAIL_ON
        ESP_LOGD(TAG, "Query: %s", _query);
#endif

        if (httpd_query_key_value(_query, "numbers", _numbersname, 50) != ESP_OK)
        {
            // If request is incomplete
            sReturnMessage = "E91: Query parameter incomplete or not valid!<br> "
                             "Call /setPreValue to show REST API usage info and/or check documentation";
            return send_response_err(req, sReturnMessage.c_str());
        }

        if (httpd_query_key_value(_query, "value", _value, 20) == ESP_OK)
        {
#ifdef DEBUG_DETAIL_ON
            ESP_LOGD(TAG, "Value: %s", _value);
#endif
        }
    }
    else
    {
        // if no parameter is provided, print handler usage
        return send_response(req, RESTUsageInfo.c_str());
    }

    if (strlen(_value) == 0)
    {
        // If no value is povided --> return actual PreValue
        sReturnMessage = flowctrl.GetPrevalue(std::string(_numbersname));

        if (sReturnMessage.empty())
        {
            sReturnMessage = "E92: Numbers name not found";
            return send_response_err(req, sReturnMessage.c_str());
        }
    }
    else
    {
        // New value is positive: Set PreValue to provided value and return value
        // New value is negative and actual RAW value is a valid number: Set PreValue to RAW value and return value
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "REST API handler_prevalue called: numbersname: " + std::string(_numbersname) + ", value: " + std::string(_value));

        if (!flowctrl.UpdatePrevalue(_value, _numbersname, true))
        {
            sReturnMessage = "E93: Update request rejected. Please check device logs for more details";
            return send_response_err(req, sReturnMessage.c_str());
        }

        sReturnMessage = flowctrl.GetPrevalue(std::string(_numbersname));

        if (sReturnMessage.empty())
        {
            sReturnMessage = "E94: Numbers name not found";
            return send_response_err(req, sReturnMessage.c_str());
        }
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("handler_prevalue - End");
#endif

    return send_response(req, sReturnMessage.c_str());
}

void task_autodoFlow(void *pvParameter)
{
    int64_t fr_start, fr_delta_ms;

    bTaskAutoFlowCreated = true;

    if (!isPlannedReboot && (esp_reset_reason() == ESP_RST_PANIC))
    {
        flowctrl.setActStatus("Initialization (delayed)");
        vTaskDelay(60 * 5000 / portTICK_PERIOD_MS); // Wait 5 minutes to give time to do an OTA update or fetch the log
    }

    ESP_LOGD(TAG, "task_autodoFlow: start");
    doInit();

    flowctrl.setAutoStartInterval(auto_interval);
    autostartIsEnabled = flowctrl.getIsAutoStart();

    if (isSetupModusActive())
    {
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "We are in Setup Mode -> Not starting Auto Flow!");
        autostartIsEnabled = false;
    }

    if (autostartIsEnabled)
    {
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Starting Flow...");
    }
    else
    {
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Autostart is not enabled -> Not starting Flow");
    }

    while (autostartIsEnabled)
    {
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "----------------------------------------------------------------"); // Clear separation between runs
        time_t roundStartTime = getUpTime();

        std::string _zw = "Round #" + std::to_string(++countRounds) + " started";
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, _zw);

        fr_start = esp_timer_get_time();

        if (flowisrunning)
        {
#ifdef DEBUG_DETAIL_ON
            ESP_LOGD(TAG, "Autoflow: doFlow is already running!");
#endif
        }
        else
        {
#ifdef DEBUG_DETAIL_ON
            ESP_LOGD(TAG, "Autoflow: doFlow is started");
#endif
            flowisrunning = true;
            doflow();
#ifdef DEBUG_DETAIL_ON
            ESP_LOGD(TAG, "Remove older log files");
#endif
            LogFile.RemoveOldLogFile();
            LogFile.RemoveOldDataLog();
        }

        // Round finished -> Logfile
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Round #" + std::to_string(countRounds) + " completed (" + std::to_string(getUpTime() - roundStartTime) + " seconds)");

        // CPU Temp -> Logfile
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "CPU Temperature: " + std::to_string((int)read_tempsensor()) + "°C");

        // WIFI Signal Strength (RSSI) -> Logfile
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "WIFI Signal (RSSI): " + std::to_string(get_WIFI_RSSI()) + "dBm");

        // Check if time is synchronized (if NTP is configured)
        if (getUseNtp() && !getTimeIsSet())
        {
            LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Time server is configured, but time is not yet set!");
            StatusLED(TIME_CHECK, 1, false);
        }

#if (defined WLAN_USE_MESH_ROAMING && defined WLAN_USE_MESH_ROAMING_ACTIVATE_CLIENT_TRIGGERED_QUERIES)
        wifiRoamingQuery();
#endif

// Scan channels and check if an AP with better RSSI is available, then disconnect and try to reconnect to AP with better RSSI
// NOTE: Keep this direct before the following task delay, because scan is done in blocking mode and this takes ca. 1,5 - 2s.
#ifdef WLAN_USE_ROAMING_BY_SCANNING
        wifiRoamByScanning();
#endif

        fr_delta_ms = (esp_timer_get_time() - fr_start) / 1000;

        if (auto_interval > fr_delta_ms)
        {
            const TickType_t xDelay = (auto_interval - fr_delta_ms) / portTICK_PERIOD_MS;
            ESP_LOGD(TAG, "Autoflow: sleep for: %ldms", (long)xDelay);
            vTaskDelay(xDelay);
        }
    }

    while (1)
    {
        // Keep flow task running to handle necessary sub tasks like reboot handler, etc..
        vTaskDelay(2000 / portTICK_PERIOD_MS);
    }

    vTaskDelete(NULL); // Delete this task if it exits from the loop above
    xHandletask_autodoFlow = NULL;

    ESP_LOGD(TAG, "task_autodoFlow: end");
}

void InitializeFlowTask(void)
{
    BaseType_t xReturned;

    ESP_LOGD(TAG, "getESPHeapInfo: %s", getESPHeapInfo().c_str());

    uint32_t stackSize = 16 * 1024;
    xReturned = xTaskCreatePinnedToCore(&task_autodoFlow, "task_autodoFlow", stackSize, NULL, tskIDLE_PRIORITY + 2, &xHandletask_autodoFlow, 0);

    if (xReturned != pdPASS)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Creation task_autodoFlow failed. Requested stack size:" + std::to_string(stackSize));
        LogFile.WriteHeapInfo("Creation task_autodoFlow failed");
    }

    ESP_LOGD(TAG, "getESPHeapInfo: %s", getESPHeapInfo().c_str());
}

void register_server_main_flow_task_uri(httpd_handle_t server)
{
    ESP_LOGI(TAG, "server_main_flow_task - Registering URI handlers");

    httpd_uri_t camuri = {};
    camuri.method = HTTP_GET;

    camuri.uri = "/doinit";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_init);
    camuri.user_ctx = (void *)"Light On";
    httpd_register_uri_handler(server, &camuri);

    // Legacy API => New: "/setPreValue"
    camuri.uri = "/setPreValue.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_prevalue);
    camuri.user_ctx = (void *)"Prevalue";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/setPreValue";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_prevalue);
    camuri.user_ctx = (void *)"Prevalue";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/flow_start";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_flow_start);
    camuri.user_ctx = (void *)"Flow Start";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/statusflow.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_statusflow);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/statusflow";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_statusflow);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    // Legacy API => New: "/cpu_temperature"
    camuri.uri = "/cputemp.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_cputemp);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/cpu_temperature";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_cputemp);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    // Legacy API => New: "/rssi"
    camuri.uri = "/rssi.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_rssi);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/rssi";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_rssi);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/date";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_current_date);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/uptime";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_uptime);
    camuri.user_ctx = (void *)"Light Off";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/editflow";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_editflow);
    camuri.user_ctx = (void *)"EditFlow";
    httpd_register_uri_handler(server, &camuri);

    // Legacy API => New: "/value"
    camuri.uri = "/value.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_value);
    camuri.user_ctx = (void *)"Value";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/value";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_value);
    camuri.user_ctx = (void *)"Value";
    httpd_register_uri_handler(server, &camuri);

    // Legacy API => New: "/value"
    camuri.uri = "/wasserzaehler.html";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_value);
    camuri.user_ctx = (void *)"Wasserzaehler";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/json";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_json);
    camuri.user_ctx = (void *)"JSON";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/heap";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_get_heap);
    camuri.user_ctx = (void *)"Heap";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/stream";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_stream);
    camuri.user_ctx = (void *)"stream";
    httpd_register_uri_handler(server, &camuri);

    /** will handle metrics requests */
    camuri.uri = "/metrics";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_openmetrics);
    camuri.user_ctx = (void *)"metrics";
    httpd_register_uri_handler(server, &camuri);

    /** when adding a new handler, make sure to increment the value for config.max_uri_handlers in `main/server_main.cpp` */
}
