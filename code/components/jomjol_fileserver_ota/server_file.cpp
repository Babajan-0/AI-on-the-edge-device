#include "server_file.h"

#include <stdio.h>
#include <string.h>
#include <string>
#include <sys/param.h>
#include <sys/unistd.h>
#include <sys/stat.h>
#include <iostream>
#include <sys/types.h>
#include <dirent.h>
#include "esp_err.h"
#include "esp_log.h"

#include "esp_vfs.h"
#include <esp_spiffs.h>
#include <esp_http_server.h>

#include "defines.h"
#include "ClassLogFile.h"

#include "MainFlowControl.h"
#include "server_help.h"
#include "md5.h"
#ifdef ENABLE_MQTT
#include "interface_mqtt.h"
#endif // ENABLE_MQTT
#include "server_GPIO.h"

#include "Helper.h"
#include "basic_auth.h"

static const char *TAG = "SERVER FILE";

esp_err_t get_numbers_file_handler(httpd_req_t *req)
{
    std::string ret = flowctrl.getNumbersName();

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_type(req, "text/plain");

    httpd_resp_sendstr_chunk(req, ret.c_str());
    return httpd_resp_sendstr_chunk(req, NULL);
}

esp_err_t get_data_file_handler(httpd_req_t *req)
{
    const char verz_name[] = "/sdcard/log/data";
    ESP_LOGD(TAG, "Suche data files in /sdcard/log/data");

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_type(req, "text/plain");

    DIR *pDir = opendir(verz_name);
    if (!pDir)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat dir: " + std::string(verz_name) + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;

    struct dirent *entry;

    std::string _filename, _fileext;
    size_t pos = 0;

    while ((entry = readdir(pDir)) != NULL)
    {
        _filename = std::string(entry->d_name);
        ESP_LOGD(TAG, "File: %s", _filename.c_str());

        // ignore all files with starting dot (hidden files)
        if (_filename.rfind(".", 0) == 0)
        {
            continue;
        }

        _fileext = _filename;
        pos = _fileext.find_last_of(".");

        if (pos != std::string::npos)
        {
            _fileext = _fileext.erase(0, pos + 1);
        }

        ESP_LOGD(TAG, " Extension: %s", _fileext.c_str());

        if (_fileext == "csv")
        {
            _filename = _filename + "\t";
            httpd_resp_sendstr_chunk(req, _filename.c_str());
        }
    }

    closedir(pDir);
    flowctrl.sd_write_accesses--;

    return httpd_resp_sendstr_chunk(req, NULL);
}

esp_err_t get_tflite_file_handler(httpd_req_t *req)
{
    const char verz_name[] = "/sdcard/config";
    ESP_LOGD(TAG, "Suche TFLITE in /sdcard/config/");

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_type(req, "text/plain");

    DIR *pDir = opendir(verz_name);
    if (!pDir)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat dir: " + std::string(verz_name) + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;

    struct dirent *entry;

    std::string _filename, _fileext;
    size_t pos = 0;

    while ((entry = readdir(pDir)) != NULL)
    {
        _filename = std::string(entry->d_name);
        ESP_LOGD(TAG, "File: %s", _filename.c_str());

        // ignore all files with starting dot (hidden files)
        if (_filename.rfind(".", 0) == 0)
        {
            continue;
        }

        _fileext = _filename;
        pos = _fileext.find_last_of(".");

        if (pos != std::string::npos)
        {
            _fileext = _fileext.erase(0, pos + 1);
        }

        ESP_LOGD(TAG, " Extension: %s", _fileext.c_str());

        if ((_fileext == "tfl") || (_fileext == "tflite"))
        {
            _filename = "/config/" + _filename + "\t";
            httpd_resp_sendstr_chunk(req, _filename.c_str());
        }
    }

    closedir(pDir);
    flowctrl.sd_write_accesses--;

    return httpd_resp_sendstr_chunk(req, NULL);
}

esp_err_t send_file(httpd_req_t *req, std::string filename)
{
    std::string _filename_old = filename;
    struct stat file_stat;
    bool _gz_file_exists = false;

    ESP_LOGD(TAG, "old filename: %s", filename.c_str());
    std::string _filename_temp = std::string(filename) + ".gz";

    // Checks whether the file is available as .gz
    if (stat(_filename_temp.c_str(), &file_stat) == 0)
    {
        filename = _filename_temp;

        ESP_LOGD(TAG, "new filename: %s", filename.c_str());
        _gz_file_exists = true;
    }

    FILE *pFile = fopen(filename.c_str(), "r");
    if (!pFile)
    {
        ESP_LOGE(TAG, "Failed to read file: %s", filename.c_str());
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    ESP_LOGD(TAG, "Sending file: %s ...", filename.c_str());

    /* For all files with the following file extention tell the webbrowser to cache them for 12h */
    if (endsWith(filename, ".html") ||
        endsWith(filename, ".htm") ||
        endsWith(filename, ".xml") ||
        endsWith(filename, ".css") ||
        endsWith(filename, ".js") ||
        endsWith(filename, ".map") ||
        endsWith(filename, ".jpg") ||
        endsWith(filename, ".jpeg") ||
        endsWith(filename, ".ico") ||
        endsWith(filename, ".png") ||
        endsWith(filename, ".gif") ||
        // endsWith(filename, ".zip") ||
        endsWith(filename, ".gz"))
    {
        if (filename == "/sdcard/html/setup.html")
        {
            httpd_resp_set_hdr(req, "Clear-Site-Data", "\"*\"");
            set_content_type_from_file(req, filename.c_str());
        }
        else if (_gz_file_exists)
        {
            httpd_resp_set_hdr(req, "Cache-Control", "max-age=43200");
            httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
            set_content_type_from_file(req, _filename_old.c_str());
        }
        else
        {
            httpd_resp_set_hdr(req, "Cache-Control", "max-age=43200");
            set_content_type_from_file(req, filename.c_str());
        }
    }
    else
    {
        set_content_type_from_file(req, filename.c_str());
    }

    /* Retrieve the pointer to scratch buffer for temporary storage */
    char *chunk = ((struct file_server_data *)req->user_ctx)->scratch;
    size_t chunksize;

    do
    {
        /* Read file in chunks into the scratch buffer */
        chunksize = fread(chunk, 1, SERVER_HELPER_SCRATCH_BUFSIZE, pFile);

        /* Send the buffer contents as HTTP response chunk */
        if (httpd_resp_send_chunk(req, chunk, chunksize) != ESP_OK)
        {
            fclose(pFile);
            flowctrl.sd_write_accesses--;
            ESP_LOGE(TAG, "File sending failed: %s!", filename.c_str());

            /* Abort sending file */
            httpd_resp_sendstr_chunk(req, NULL);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to send file");
        }
    } while (chunksize != 0);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
    ESP_LOGD(TAG, "File sending complete");

    return ESP_OK;
}

static esp_err_t send_datafile(httpd_req_t *req, bool send_full_file)
{
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "data_get_last_part_handler");
    ESP_LOGD(TAG, "uri: %s", req->uri);

    std::string currentfilename = LogFile.GetCurrentFileNameData();

    ESP_LOGD(TAG, "uri: %s, filename: %s, filepath: %s", req->uri, currentfilename.c_str(), currentfilename.c_str());

    FILE *pFile = fopen(currentfilename.c_str(), "r");
    if (!pFile)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to read file: " + currentfilename + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_FILER_SCRATCH_BUFSIZE);

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    set_content_type_from_file(req, currentfilename.c_str());

    if (!send_full_file)
    {
        // Send only last part of file
        ESP_LOGD(TAG, "Sending last %d bytes of the actual datafile!", LOGFILE_LAST_PART_BYTES);

        if (fseek(pFile, 0, SEEK_END))
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to get to end of file!");

            fclose(pFile);
            flowctrl.sd_write_accesses--;
            return ESP_FAIL;
        }
        else
        {
            long pos = ftell(pFile); // Number of bytes in the file
            ESP_LOGI(TAG, "File contains %ld bytes", pos);

            if (fseek(pFile, pos - std::min((long)LOGFILE_LAST_PART_BYTES, pos), SEEK_SET))
            {
                // Go LOGFILE_LAST_PART_BYTES bytes back from EOF
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to go back " + to_string(std::min((long)LOGFILE_LAST_PART_BYTES, pos)) + " bytes within the file!");

                fclose(pFile);
                flowctrl.sd_write_accesses--;
                return ESP_FAIL;
            }
        }

        /* Find end of line */
        while (1)
        {
            if (fgetc(pFile) == '\n')
            {
                break;
            }
        }
    }

    /* Retrieve the pointer to scratch buffer for temporary storage */
    char *chunk = ((struct file_server_data *)req->user_ctx)->scratch;
    size_t chunksize;
    do
    {
        /* Read file in chunks into the scratch buffer */
        chunksize = fread(chunk, 1, SERVER_FILER_SCRATCH_BUFSIZE, pFile);

        /* Send the buffer contents as HTTP response chunk */
        if (httpd_resp_send_chunk(req, chunk, chunksize) != ESP_OK)
        {
            fclose(pFile);
            flowctrl.sd_write_accesses--;

            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "DataFile sending failed: " + std::string(currentfilename) + "!");
            httpd_resp_sendstr_chunk(req, NULL);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to send file");
        }
    } while (chunksize != 0);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
    ESP_LOGI(TAG, "File sending complete");

    /* Respond with an empty chunk to signal HTTP response completion */
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t datafileact_get_full_handler(httpd_req_t *req)
{
    return send_datafile(req, true);
}

static esp_err_t datafileact_get_last_part_handler(httpd_req_t *req)
{
    return send_datafile(req, false);
}

static esp_err_t send_logfile(httpd_req_t *req, bool send_full_file)
{
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "log_get_last_part_handler");
    ESP_LOGI(TAG, "uri: %s", req->uri);

    const char *filename = "";
    std::string currentfilename = LogFile.GetCurrentFileName();

    ESP_LOGD(TAG, "uri: %s, filename: %s, filepath: %s", req->uri, filename, currentfilename.c_str());

    FILE *pFile = fopen(currentfilename.c_str(), "r");
    if (!pFile)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to read file: " + currentfilename + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_FILER_SCRATCH_BUFSIZE);

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    set_content_type_from_file(req, filename);

    if (!send_full_file)
    {
        // Send only last part of file
        ESP_LOGD(TAG, "Sending last %d bytes of the actual logfile!", LOGFILE_LAST_PART_BYTES);

        /* Adapted from https://www.geeksforgeeks.org/implement-your-own-tail-read-last-n-lines-of-a-huge-file/ */
        if (fseek(pFile, 0, SEEK_END))
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to get to end of file!");

            fclose(pFile);
            flowctrl.sd_write_accesses--;
            return ESP_FAIL;
        }
        else
        {
            long pos = ftell(pFile); // Number of bytes in the file
            ESP_LOGI(TAG, "File contains %ld bytes", pos);

            if (fseek(pFile, pos - std::min((long)LOGFILE_LAST_PART_BYTES, pos), SEEK_SET))
            {
                // Go LOGFILE_LAST_PART_BYTES bytes back from EOF
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to go back " + to_string(std::min((long)LOGFILE_LAST_PART_BYTES, pos)) + " bytes within the file!");

                fclose(pFile);
                flowctrl.sd_write_accesses--;
                return ESP_FAIL;
            }
        }

        /* Find end of line */
        while (1)
        {
            if (fgetc(pFile) == '\n')
            {
                break;
            }
        }
    }

    /* Retrieve the pointer to scratch buffer for temporary storage */
    char *chunk = ((struct file_server_data *)req->user_ctx)->scratch;
    size_t chunksize;
    do
    {
        /* Read file in chunks into the scratch buffer */
        chunksize = fread(chunk, 1, SERVER_FILER_SCRATCH_BUFSIZE, pFile);

        /* Send the buffer contents as HTTP response chunk */
        if (httpd_resp_send_chunk(req, chunk, chunksize) != ESP_OK)
        {
            fclose(pFile);
            flowctrl.sd_write_accesses--;

            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "LogFile sending failed: " + std::string(currentfilename) + "!");
            httpd_resp_sendstr_chunk(req, NULL);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to send file");
        }
    } while (chunksize != 0);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
    ESP_LOGD(TAG, "File sending complete");

    /* Respond with an empty chunk to signal HTTP response completion */
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t logfileact_get_full_handler(httpd_req_t *req)
{
    return send_logfile(req, true);
}

static esp_err_t logfileact_get_last_part_handler(httpd_req_t *req)
{
    return send_logfile(req, false);
}

static esp_err_t http_resp_dir_html(httpd_req_t *req, const char *dirpath, const char *uripath, bool readonly)
{
    char entrypath[FILE_PATH_MAX];
    char entrysize[16];
    const char *entrytype;

    struct dirent *entry;
    struct stat entry_stat;

    char dirpath_corrected[FILE_PATH_MAX];
    strcpy(dirpath_corrected, dirpath);

    file_server_data *server_data = (file_server_data *)req->user_ctx;

    if ((strlen(dirpath_corrected) - 1) > strlen(server_data->base_path))
    {
        // if dirpath is not mountpoint, the last "\" needs to be removed
        dirpath_corrected[strlen(dirpath_corrected) - 1] = '\0';
    }

    const size_t dirpath_len = strlen(dirpath);
    ESP_LOGD(TAG, "Dirpath: <%s>, Pathlength: %d", dirpath, dirpath_len);

    // Retrieve the base path of file storage to construct the full path
    strlcpy(entrypath, dirpath, sizeof(entrypath));
    ESP_LOGD(TAG, "entrypath: <%s>", entrypath);

    DIR *pDir = opendir(dirpath_corrected);
    if (!pDir)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat dir: " + std::string(dirpath) + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    // Send HTML file header
    httpd_resp_sendstr_chunk(req, "<!DOCTYPE html><html lang=\"en\" xml:lang=\"en\"><head>");
    httpd_resp_sendstr_chunk(req, "<link href=\"/file_server.css\" rel=\"stylesheet\">");
    httpd_resp_sendstr_chunk(req, "<link href=\"/firework.css\" rel=\"stylesheet\">");
    httpd_resp_sendstr_chunk(req, "<script type=\"text/javascript\" src=\"/jquery-3.6.0.min.js\"></script>");
    httpd_resp_sendstr_chunk(req, "<script type=\"text/javascript\" src=\"/firework.js\"></script></head>");

    httpd_resp_sendstr_chunk(req, "<body>");

    httpd_resp_sendstr_chunk(req, "<table class=\"fixed\" border=\"0\" width=100% style=\"font-family: arial\">");
    httpd_resp_sendstr_chunk(req, "<tr><td style=\"vertical-align: top;width: 300px;\"><h2>Fileserver</h2></td>"
                                  "<td rowspan=\"2\"><table border=\"0\" style=\"width:100%\"><tr><td style=\"width:80px\">"
                                  "<label for=\"newfile\">Source</label></td><td colspan=\"2\">"
                                  "<input id=\"newfile\" type=\"file\" onchange=\"setpath()\" style=\"width:100%;\"></td></tr>"
                                  "<tr><td><label for=\"filepath\">Destination</label></td><td>"
                                  "<input id=\"filepath\" type=\"text\" style=\"width:94%;\"></td><td>"
                                  "<button id=\"upload\" type=\"button\" class=\"button\" onclick=\"upload()\">Upload</button></td></tr>"
                                  "</table></td></tr><tr></tr><tr><td colspan=\"2\">"
                                  "<button style=\"font-size:16px; padding: 5px 10px\" id=\"dirup\" type=\"button\" onclick=\"dirup()\""
                                  "disabled>&#129145; Directory up</button><span style=\"padding-left:15px\" id=\"currentpath\">"
                                  "</span></td></tr>");
    httpd_resp_sendstr_chunk(req, "</table>");

    httpd_resp_sendstr_chunk(req, "<script type=\"text/javascript\" src=\"/file_server.js\"></script>");
    httpd_resp_sendstr_chunk(req, "<script type=\"text/javascript\">initFileServer();</script>");

    std::string temp_string = std::string(dirpath);
    temp_string = temp_string.substr(8, temp_string.length() - 8);
    temp_string = "/delete/" + temp_string + "?task=deldircontent";

    // Send file-list table definition and column labels
    httpd_resp_sendstr_chunk(req, "<table id=\"files_table\">"
                                  "<col width=\"800px\"><col width=\"300px\"><col width=\"300px\"><col width=\"100px\">"
                                  "<thead><tr><th>Name</th><th>Type</th><th>Size</th>");

    if (!readonly)
    {
        httpd_resp_sendstr_chunk(req, "<th><form method=\"post\" action=\"");
        httpd_resp_sendstr_chunk(req, temp_string.c_str());
        httpd_resp_sendstr_chunk(req, "\"><button type=\"submit\">DELETE ALL!</button></form></th></tr>");
    }

    httpd_resp_sendstr_chunk(req, "</thead><tbody>\n");

    // Iterate over all files / folders and fetch their names and sizes
    while ((entry = readdir(pDir)) != NULL)
    {
        // wlan.ini soll nicht angezeigt werden!
        if (strcmp("wlan.ini", entry->d_name) != 0)
        {
            entrytype = (entry->d_type == DT_DIR ? "directory" : "file");

            strlcpy(entrypath + dirpath_len, entry->d_name, sizeof(entrypath) - dirpath_len);
            ESP_LOGD(TAG, "Entrypath: %s", entrypath);

            if (stat(entrypath, &entry_stat) == -1)
            {
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat " + std::string(entrytype) + ": " + std::string(entry->d_name));
                continue;
            }

            if (entry->d_type == DT_DIR)
            {
                strcpy(entrysize, "-\0");
            }
            else
            {
                if (entry_stat.st_size >= 1024)
                {
                    sprintf(entrysize, "%ld KiB", entry_stat.st_size / 1024); // kBytes
                }
                else
                {
                    sprintf(entrysize, "%ld B", entry_stat.st_size); // Bytes
                }
            }

            ESP_LOGD(TAG, "Found %s: %s (%s bytes)", entrytype, entry->d_name, entrysize);

            // Send chunk of HTML file containing table entries with file name and size
            httpd_resp_sendstr_chunk(req, "<tr><td><a href=\"");
            httpd_resp_sendstr_chunk(req, "/fileserver");
            httpd_resp_sendstr_chunk(req, uripath);
            httpd_resp_sendstr_chunk(req, entry->d_name);

            if (entry->d_type == DT_DIR)
            {
                httpd_resp_sendstr_chunk(req, "/");
            }

            httpd_resp_sendstr_chunk(req, "\">");
            httpd_resp_sendstr_chunk(req, entry->d_name);
            httpd_resp_sendstr_chunk(req, "</a></td><td>");
            httpd_resp_sendstr_chunk(req, entrytype);
            httpd_resp_sendstr_chunk(req, "</td><td>");
            httpd_resp_sendstr_chunk(req, entrysize);

            if (!readonly)
            {
                httpd_resp_sendstr_chunk(req, "</td><td>");
                httpd_resp_sendstr_chunk(req, "<form method=\"post\" action=\"/delete");
                httpd_resp_sendstr_chunk(req, uripath);
                httpd_resp_sendstr_chunk(req, entry->d_name);
                httpd_resp_sendstr_chunk(req, "\"><button type=\"submit\">Delete</button></form>");
            }

            httpd_resp_sendstr_chunk(req, "</td></tr>\n");
        }
    }

    closedir(pDir);
    flowctrl.sd_write_accesses--;

    // Finish the file list table
    httpd_resp_sendstr_chunk(req, "</tbody></table>");

    // Send remaining chunk of HTML file to complete it
    httpd_resp_sendstr_chunk(req, "</body></html>");

    // Send empty chunk to signal HTTP response completion
    return httpd_resp_sendstr_chunk(req, NULL);
}

/* Handler to download a file kept on the server */
static esp_err_t download_get_handler(httpd_req_t *req)
{
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "download_get_handler");
    char filepath[FILE_PATH_MAX];
    struct stat file_stat;
    ESP_LOGD(TAG, "uri: %s", req->uri);

    const char *filename = get_path_from_uri(filepath, ((struct file_server_data *)req->user_ctx)->base_path, req->uri + sizeof("/fileserver") - 1, sizeof(filepath));

    ESP_LOGD(TAG, "uri: %s, filename: %s, filepath: %s", req->uri, filename, filepath);

    if (!filename)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Filename is too long");
        return httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG, "Filename too long");
    }

    /* If name has trailing '/', respond with directory contents */
    if (filename[strlen(filename) - 1] == '/')
    {
        bool readonly = false;
        size_t buf_len = httpd_req_get_url_query_len(req) + 1;
        if (buf_len > 1)
        {
            char buf[buf_len];
            if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK)
            {
                ESP_LOGI(TAG, "Found URL query => %s", buf);
                char param[32];
                /* Get value of expected key from query string */
                if (httpd_query_key_value(buf, "readonly", param, sizeof(param)) == ESP_OK)
                {
                    ESP_LOGI(TAG, "Found URL query parameter => readonly=%s", param);
                    readonly = (strcmp(param, "true") == 0);
                }
            }
        }

        ESP_LOGD(TAG, "uri: %s, filename: %s, filepath: %s", req->uri, filename, filepath);
        return http_resp_dir_html(req, filepath, filename, readonly);
    }

    std::string testwlan = toUpper(std::string(filename));

    if ((stat(filepath, &file_stat) == -1) || (testwlan.compare("/WLAN.INI") == 0))
    {
        // wlan.ini soll nicht angezeigt werden!
        /* If file not present on SPIFFS check if URI corresponds to one of the hardcoded paths */
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat file: " + std::string(filepath) + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }

    FILE *pFile = fopen(filepath, "r");
    if (!pFile)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to read file: " + std::string(filepath) + "!");
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, get404());
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_FILER_SCRATCH_BUFSIZE);

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    ESP_LOGD(TAG, "Sending file: %s (%ld bytes)...", filename, file_stat.st_size);
    set_content_type_from_file(req, filename);

    /* Retrieve the pointer to scratch buffer for temporary storage */
    char *chunk = ((struct file_server_data *)req->user_ctx)->scratch;
    size_t chunksize;

    do
    {
        /* Read file in chunks into the scratch buffer */
        chunksize = fread(chunk, 1, SERVER_FILER_SCRATCH_BUFSIZE, pFile);

        /* Send buffer contents as HTTP chunk. If empty this functions as a
         * last-chunk message, signaling end-of-response, to the HTTP client.
         * See RFC 2616, section 3.6.1 for details on Chunked Transfer Encoding. */
        if (httpd_resp_send_chunk(req, chunk, chunksize) != ESP_OK)
        {
            fclose(pFile);
            flowctrl.sd_write_accesses--;

            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File sending failed: " + std::string(filepath) + "!");
            httpd_resp_sendstr_chunk(req, NULL);
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to send file!");
        }
    } while (chunksize != 0);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
    ESP_LOGD(TAG, "File successfully sent");

    return ESP_OK;
}

/* Handler to upload a file onto the server */
static esp_err_t upload_post_handler(httpd_req_t *req)
{
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "upload_post_handler");
    char filepath[FILE_PATH_MAX];
    struct stat file_stat;

    ESP_LOGI(TAG, "uri: %s", req->uri);

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    /* Skip leading "/upload" from URI to get filename */
    /* Note sizeof() counts NULL termination hence the -1 */
    const char *filename = get_path_from_uri(filepath, ((struct file_server_data *)req->user_ctx)->base_path, req->uri + sizeof("/upload") - 1, sizeof(filepath));
    if (!filename)
    {
        return httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG, "Filename too long");
    }

    /* Filename cannot have a trailing '/' */
    if (filename[strlen(filename) - 1] == '/')
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Invalid filename: " + string(filename));
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid filename");
    }

    if (stat(filepath, &file_stat) == 0)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File already exists: " + string(filepath));
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File already exists");
    }

    /* File cannot be larger than a limit */
    if (req->content_len > MAX_FILE_SIZE)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File too large: " + to_string(req->content_len) + " bytes");
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "File size must be less than " MAX_FILE_SIZE_STR "!");
    }

    FILE *pFile = fopen(filepath, "w");
    if (!pFile)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to create file: " + string(filepath));
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to create file");
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_FILER_SCRATCH_BUFSIZE);

    ESP_LOGI(TAG, "Receiving file: %s...", filename);

    /* Content length of the request gives the size of the file being uploaded */
    int remaining = req->content_len;

    /* Retrieve the pointer to scratch buffer for temporary storage */
    char *chunk = ((struct file_server_data *)req->user_ctx)->scratch;
    size_t chunksize;

    while (remaining > 0)
    {
        ESP_LOGI(TAG, "Remaining size: %d", remaining);
        /* Receive the file part by part into a buffer */
        if ((chunksize = httpd_req_recv(req, chunk, MIN(remaining, SERVER_FILER_SCRATCH_BUFSIZE))) <= 0)
        {
            if (chunksize == HTTPD_SOCK_ERR_TIMEOUT)
            {
                /* Retry if timeout occurred */
                continue;
            }

            /* In case of unrecoverable error, close and delete the unfinished file*/
            fclose(pFile);
            unlink(filepath);
            flowctrl.sd_write_accesses--;

            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File reception failed!");
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to receive file");
        }

        /* Write buffer content to file on storage */
        if (chunksize && (chunksize != fwrite(chunk, 1, chunksize, pFile)))
        {
            /* Couldn't write everything to file! Storage may be full? */
            fclose(pFile);
            unlink(filepath);
            flowctrl.sd_write_accesses--;

            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "File write failed!");
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to write file to storage");
        }

        /* Keep track of remaining size of the file left to be uploaded */
        remaining -= chunksize;
    }

    /* Close file upon upload completion */
    fclose(pFile);
    flowctrl.sd_write_accesses--;

    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "File saved: " + string(filename));
    ESP_LOGI(TAG, "File reception completed");

    std::string s = req->uri;
    if (isInString(s, "?md5"))
    {
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Calculate and return MD5 sum...");

        pFile = fopen(filepath, "r");
        if (!pFile)
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to open file for reading: " + string(filepath));
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to open file for reading");
        }
        flowctrl.sd_write_accesses++;
        setvbuf(pFile, NULL, _IOFBF, SERVER_FILER_SCRATCH_BUFSIZE);

        uint8_t result[16];
        string md5hex = "";
        string response = "{\"md5\":";
        char hex[3];

        md5File(pFile, result);
        fclose(pFile);
        flowctrl.sd_write_accesses--;

        for (int i = 0; i < sizeof(result); i++)
        {
            snprintf(hex, sizeof(hex), "%02x", result[i]);
            md5hex.append(hex);
        }

        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "MD5 of " + string(filepath) + ": " + md5hex);
        response.append("\"" + md5hex + "\"");
        response.append("}");

        return httpd_resp_sendstr(req, response.c_str());
    }
    else
    {
        // Return file server page
        std::string directory = std::string(filepath);
        size_t zw = directory.find("/");
        size_t found = zw;
        while (zw != std::string::npos)
        {
            zw = directory.find("/", found + 1);
            if (zw != std::string::npos)
            {
                found = zw;
            }
        }

        int start_fn = strlen(((struct file_server_data *)req->user_ctx)->base_path);
        ESP_LOGD(TAG, "Directory: %s, start_fn: %d, found: %d", directory.c_str(), start_fn, found);
        directory = directory.substr(start_fn, found - start_fn + 1);
        directory = "/fileserver" + directory;

        /* Redirect onto root to see the updated file list */
        if (strcmp(filename, "/config/config.ini") == 0 ||
            strcmp(filename, "/config/ref0.jpg") == 0 ||
            strcmp(filename, "/config/ref0_org.jpg") == 0 ||
            strcmp(filename, "/config/ref1.jpg") == 0 ||
            strcmp(filename, "/config/ref1_org.jpg") == 0 ||
            strcmp(filename, "/config/reference.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref0.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref0_org.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref1.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref1_org.jpg") == 0 ||
            strcmp(filename, "/img_tmp/reference.jpg") == 0)
        {
            httpd_resp_set_status(req, HTTPD_200); // Avoid reloading of folder content
        }
        else
        {
            httpd_resp_set_status(req, "303 See Other"); // Reload folder content after upload
        }

        httpd_resp_set_hdr(req, "Location", directory.c_str());
        return httpd_resp_sendstr(req, "File uploaded successfully");
    }
}

/* Handler to delete a file from the server */
static esp_err_t delete_post_handler(httpd_req_t *req)
{
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "delete_post_handler");
    char filepath[FILE_PATH_MAX];
    struct stat file_stat;

    char _query[200];
    char _valuechar[30];
    std::string fn = "/sdcard/firmware/";
    std::string _task;
    std::string directory;
    std::string zw;

    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

    if (httpd_req_get_url_query_str(req, _query, 200) == ESP_OK)
    {
        ESP_LOGD(TAG, "Query: %s", _query);

        if (httpd_query_key_value(_query, "task", _valuechar, 30) == ESP_OK)
        {
            LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "task is found: " + string(_valuechar));
            _task = std::string(_valuechar);
        }
    }

    if (_task.compare("deldircontent") == 0)
    {
        /* Skip leading "/delete" from URI to get filename */
        /* Note sizeof() counts NULL termination hence the -1 */
        const char *filename = get_path_from_uri(filepath, ((struct file_server_data *)req->user_ctx)->base_path, req->uri + sizeof("/delete") - 1, sizeof(filepath));
        if (!filename)
        {
            return httpd_resp_send_err(req, HTTPD_414_URI_TOO_LONG, "Filename too long");
        }
        zw = std::string(filename);
        zw = zw.substr(0, zw.length() - 1);
        directory = "/fileserver" + zw + "/";
        zw = "/sdcard" + zw;
        ESP_LOGD(TAG, "Directory to delete: %s", zw.c_str());

        delete_all_in_directory(zw);
        ESP_LOGD(TAG, "Location after delete directory content: %s", directory.c_str());
    }
    else
    {
        /* Skip leading "/delete" from URI to get filename */
        /* Note sizeof() counts NULL termination hence the -1 */
        const char *filename = get_path_from_uri(filepath, ((struct file_server_data *)req->user_ctx)->base_path, req->uri + sizeof("/delete") - 1, sizeof(filepath));
        if (!filename)
        {
            return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Filename too long");
        }

        /* Filename cannot have a trailing '/' */
        if (filename[strlen(filename) - 1] == '/')
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Invalid filename: " + string(filename));
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid filename");
        }

        if (strcmp(filename, "wlan.ini") == 0)
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to delete protected file : " + string(filename));
            return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Not allowed to delete wlan.ini");
        }

        if (stat(filepath, &file_stat) == -1)
        {
            // File does not exist
            /* This is ok, we would delete it anyway */
            LogFile.WriteToFile(ESP_LOG_INFO, TAG, "File does not exist: " + string(filename));
        }

        /* Delete file */
        unlink(filepath);
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "File deleted: " + string(filename));
        ESP_LOGI(TAG, "File deletion completed");

        directory = std::string(filepath);
        size_t zw = directory.find("/");
        size_t found = zw;
        while (zw != std::string::npos)
        {
            zw = directory.find("/", found + 1);
            if (zw != std::string::npos)
            {
                found = zw;
            }
        }

        int start_fn = strlen(((struct file_server_data *)req->user_ctx)->base_path);
        ESP_LOGD(TAG, "Directory: %s, start_fn: %d, found: %d", directory.c_str(), start_fn, found);
        directory = directory.substr(start_fn, found - start_fn + 1);
        directory = "/fileserver" + directory;
        ESP_LOGD(TAG, "Directory danach 4: %s", directory.c_str());

        //////////////////////////////////////////////////////////////

        /* Redirect onto root to see the updated file list */
        if (strcmp(filename, "/config/config.ini") == 0 ||
            strcmp(filename, "/config/ref0.jpg") == 0 ||
            strcmp(filename, "/config/ref0_org.jpg") == 0 ||
            strcmp(filename, "/config/ref1.jpg") == 0 ||
            strcmp(filename, "/config/ref1_org.jpg") == 0 ||
            strcmp(filename, "/config/reference.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref0.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref0_org.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref1.jpg") == 0 ||
            strcmp(filename, "/img_tmp/ref1_org.jpg") == 0 ||
            strcmp(filename, "/img_tmp/reference.jpg") == 0)
        {
            httpd_resp_set_status(req, HTTPD_200); // Avoid reloading of folder content
        }
        else
        {
            httpd_resp_set_status(req, "303 See Other"); // Reload folder content after upload
        }
    }

    httpd_resp_set_hdr(req, "Location", directory.c_str());
    return httpd_resp_sendstr(req, "File successfully deleted");
}

void delete_all_in_directory(std::string _directory)
{
    DIR *pDir = opendir(_directory.c_str());
    if (!pDir)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to stat dir: " + _directory);
        return;
    }
    flowctrl.sd_write_accesses++;

    struct dirent *entry;
    std::string filename;

    /* Iterate over all files / folders and fetch their names and sizes */
    while ((entry = readdir(pDir)) != NULL)
    {
        if (!(entry->d_type == DT_DIR))
        {
            if (strcmp("wlan.ini", entry->d_name) != 0)
            {
                // auf wlan.ini soll nicht zugegriffen werden !!!
                filename = _directory + "/" + std::string(entry->d_name);
                LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Deleting file: " + filename);
                unlink(filename.c_str());
            }
        }
    }

    closedir(pDir);
    flowctrl.sd_write_accesses--;
}

void register_server_file_uri(httpd_handle_t server, const char *base_path)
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

    httpd_uri_t file_download = {
        .uri = "/fileserver*",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(download_get_handler),
        .user_ctx = server_data, // Pass server data as context
    };
    httpd_register_uri_handler(server, &file_download);

    httpd_uri_t file_datafileact = {
        .uri = "/datafileact",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(datafileact_get_full_handler),
        .user_ctx = server_data, // Pass server data as context
    };
    httpd_register_uri_handler(server, &file_datafileact);

    httpd_uri_t file_datafile_last_part_handle = {
        .uri = "/data",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(datafileact_get_last_part_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &file_datafile_last_part_handle);

    httpd_uri_t file_logfileact = {
        .uri = "/logfileact",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(logfileact_get_full_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &file_logfileact);

    httpd_uri_t file_logfile_last_part_handle = {
        .uri = "/log",
        .method = HTTP_GET,
        .handler = APPLY_BASIC_AUTH_FILTER(logfileact_get_last_part_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &file_logfile_last_part_handle);

    /* URI handler for uploading files to server */
    httpd_uri_t file_upload = {
        .uri = "/upload/*",
        .method = HTTP_POST,
        .handler = APPLY_BASIC_AUTH_FILTER(upload_post_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &file_upload);

    /* URI handler for deleting files from server */
    httpd_uri_t file_delete = {
        .uri = "/delete/*",
        .method = HTTP_POST,
        .handler = APPLY_BASIC_AUTH_FILTER(delete_post_handler),
        .user_ctx = server_data,
    };
    httpd_register_uri_handler(server, &file_delete);

    /** when adding a new handler, make sure to increment the value for config.max_uri_handlers in `main/server_main.cpp` */
}
