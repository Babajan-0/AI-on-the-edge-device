#pragma once

#ifndef SERVERFILE_H
#define SERVERFILE_H

#include <string>
#include "esp_vfs.h"
#include <esp_spiffs.h>
#include <esp_http_server.h>

#include "defines.h"

struct file_server_data
{
    /* Base path of file storage */
    char base_path[ESP_VFS_PATH_MAX + 1];

    /* Scratch buffer for temporary storage during file transfer */
    char scratch[SERVER_FILER_SCRATCH_BUFSIZE];
};

esp_err_t get_numbers_file_handler(httpd_req_t *req);
esp_err_t get_data_file_handler(httpd_req_t *req);
esp_err_t get_tflite_file_handler(httpd_req_t *req);

esp_err_t send_file(httpd_req_t *req, std::string filename);
void delete_all_in_directory(std::string _directory);

void register_server_file_uri(httpd_handle_t server, const char *base_path);

#endif // SERVERFILE_H