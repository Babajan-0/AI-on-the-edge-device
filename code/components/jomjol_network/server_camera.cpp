#include "server_camera.h"

#include <string>
#include "string.h"

#include "esp_camera.h"
#include "ClassControlCamera.h"
#include "MainFlowControl.h"

#include "ClassLogFile.h"
#include "esp_log.h"

#include "basic_auth.h"

#include "defines.h"

static const char *TAG = "server_cam";

esp_err_t handler_flashlight(httpd_req_t *req)
{
    if (Camera.getCameraInitSuccessful())
    {
        char _query[100];
        char _status[10];
        bool status = false;

        if (httpd_req_get_url_query_str(req, _query, 100) == ESP_OK)
        {
            if (httpd_query_key_value(_query, "status", _status, 10) == ESP_OK)
            {
                std::string temp_status = std::string(_status);
                Camera.set_flash_light(alphanumericToBoolean(temp_status));
            }
        }

        return httpd_resp_send(req, status ? "flashlight on" : "flashlight off", HTTPD_RESP_USE_STRLEN);
    }
    else
    {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Camera not initialized: REST API /capture_with_flashlight not available!");
        return ESP_ERR_NOT_FOUND;
    }
}

esp_err_t handler_capture(httpd_req_t *req)
{
    if (Camera.getCameraInitSuccessful())
    {
        char _query[100];
        char _delay[10];
        int delay = 0;

        if (httpd_req_get_url_query_str(req, _query, 100) == ESP_OK)
        {
            if (httpd_query_key_value(_query, "delay", _delay, 10) == ESP_OK)
            {
                delay = atoi(_delay);
                if (delay < 0)
                {
                    delay = 0;
                }
            }
        }

        return Camera.capture_to_http(req, delay);
    }
    else
    {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Camera not initialized: REST API /capture_with_flashlight not available!");
        return ESP_ERR_NOT_FOUND;
    }
}

esp_err_t handler_capture_save_to_file(httpd_req_t *req)
{
    if (Camera.getCameraInitSuccessful())
    {
        char _query[100];
        char _delay[10];
        int delay = 0;
        char filename[100];
        std::string fn = "/sdcard/";

        if (httpd_req_get_url_query_str(req, _query, 100) == ESP_OK)
        {
            if (httpd_query_key_value(_query, "filename", filename, 100) == ESP_OK)
            {
                fn.append(filename);
            }
            else
            {
                fn.append("noname.jpg");
            }

            if (httpd_query_key_value(_query, "delay", _delay, 10) == ESP_OK)
            {
                delay = atoi(_delay);

                if (delay < 0)
                {
                    delay = 0;
                }
            }
        }
        else
        {
            fn.append("noname.jpg");
        }

        esp_err_t result = Camera.capture_to_file(fn, delay);
        httpd_resp_send(req, fn.c_str(), HTTPD_RESP_USE_STRLEN);
        return result;
    }
    else
    {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Camera not initialized: REST API /save not available!");
        return ESP_ERR_NOT_FOUND;
    }
}

void register_server_camera_uri(httpd_handle_t server)
{
    httpd_uri_t camuri = {};
    camuri.method = HTTP_GET;

    camuri.uri = "/flashlight";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_flashlight);
    camuri.user_ctx = (void *)"Flash Light";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/capture";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_capture);
    camuri.user_ctx = (void *)"Capture";
    httpd_register_uri_handler(server, &camuri);

    camuri.uri = "/save";
    camuri.handler = APPLY_BASIC_AUTH_FILTER(handler_capture_save_to_file);
    camuri.user_ctx = (void *)"Save";
    httpd_register_uri_handler(server, &camuri);

    /** when adding a new handler, make sure to increment the value for config.max_uri_handlers in `main/server_main.cpp` */
}
