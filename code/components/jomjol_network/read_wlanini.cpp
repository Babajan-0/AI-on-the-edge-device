#include "read_wlanini.h"

#include "defines.h"
#include "Helper.h"

#include "connect_wlan.h"

#include <fstream>
#include <string>
#include <vector>
#include <sstream>
#include <iostream>
#include <string.h>
#include "esp_log.h"

#include "MainFlowControl.h"
#include "ClassLogFile.h"

static const char *TAG = "WLANINI";

struct wlan_config wlan_config = {};

std::vector<string> ZerlegeZeileWLAN(std::string input, std::string _delimiter = "")
{
    std::vector<string> Output;
    std::string delimiter = " =,";
    if (_delimiter.length() > 0)
    {
        delimiter = _delimiter;
    }

    input = trim(input, delimiter);
    size_t pos = findDelimiterPos(input, delimiter);
    std::string token;
    if (pos != std::string::npos) // splitted only up to first equal sign !!! Special case for WLAN.ini
    {
        token = input.substr(0, pos);
        token = trim(token, delimiter);
        Output.push_back(token);
        input.erase(0, pos + 1);
        input = trim(input, delimiter);
    }
    Output.push_back(input);

    return Output;
}

int LoadWlanFromFile(std::string _filename)
{
    _filename = FormatFileName(_filename);

    FILE *pFile = fopen(_filename.c_str(), "r");
    if (pFile == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Unable to open file (read). Device init aborted!");
        return -1;
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);
    ESP_LOGD(TAG, "LoadWlanFromFile: wlan.ini opened");

    std::string line = "";
    char zw[256];

    if (fgets(zw, sizeof(zw), pFile) == NULL)
    {
        line = "";
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "file opened, but empty or content not readable. Device init aborted!");
        fclose(pFile);
        flowctrl.sd_write_accesses--;
        return -1;
    }
    else
    {
        line = std::string(zw);
    }

    std::vector<string> splitted;

    while ((line.size() > 0) || !(feof(pFile)))
    {
        if (line[0] != ';')
        {
            splitted = ZerlegeZeileWLAN(line, "=");
            splitted[0] = trim(splitted[0], " ");
            if (splitted.size() > 1)
            {
                std::string _param = toUpper(splitted[0]);
                std::string _value = splitted[1];
                std::string _value_trim = trim(splitted[1]);

                if (_param == "SSID")
                {
                    if ((_value_trim[0] == '"') && (_value_trim[_value_trim.length() - 1] == '"'))
                    {
                        _value_trim = _value_trim.substr(1, _value_trim.length() - 2);
                    }
                    wlan_config.ssid = _value_trim;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "SSID: " + wlan_config.ssid);
                }

                else if (_param == "PASSWORD")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.password = _value;
#ifndef __HIDE_PASSWORD
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Password: " + wlan_config.password);
#else
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Password: XXXXXXXX");
#endif
                }

                else if (_param == "HOSTNAME")
                {
                    if ((_value_trim[0] == '"') && (_value_trim[_value_trim.length() - 1] == '"'))
                    {
                        _value_trim = _value_trim.substr(1, _value_trim.length() - 2);
                    }
                    wlan_config.hostname = _value_trim;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Hostname: " + wlan_config.hostname);
                }

                else if (_param == "IP")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.ipaddress = _value;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "IP-Address: " + wlan_config.ipaddress);
                }

                else if (_param == "GATEWAY")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.gateway = _value;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Gateway: " + wlan_config.gateway);
                }

                else if (_param == "NETMASK")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.netmask = _value;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Netmask: " + wlan_config.netmask);
                }

                else if (_param == "DNS")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.dns = _value;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "DNS: " + wlan_config.dns);
                }

                else if (_param == "HTTP_USERNAME")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.http_username = _value;
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "HTTP_USERNAME: " + wlan_config.http_username);
                }

                else if (_param == "HTTP_PASSWORD")
                {
                    if ((_value[0] == '"') && (_value[_value.length() - 1] == '"'))
                    {
                        _value = _value.substr(1, _value.length() - 2);
                    }
                    wlan_config.http_password = _value;
#ifndef __HIDE_PASSWORD
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "HTTP_PASSWORD: " + wlan_config.http_password);
#else
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "HTTP_PASSWORD: XXXXXXXX");
#endif
                }

#if (defined WLAN_USE_ROAMING_BY_SCANNING || (defined WLAN_USE_MESH_ROAMING && defined WLAN_USE_MESH_ROAMING_ACTIVATE_CLIENT_TRIGGERED_QUERIES))
                else if (_param == "RSSITHRESHOLD")
                {
                    if ((_value_trim[0] == '"') && (_value_trim[_value_trim.length() - 1] == '"'))
                    {
                        _value_trim = _value_trim.substr(1, _value_trim.length() - 2);
                    }
                    wlan_config.rssi_threshold = atoi(_value_trim.c_str());
                    LogFile.WriteToFile(ESP_LOG_INFO, TAG, "RSSIThreshold: " + std::to_string(wlan_config.rssi_threshold));
                }
#endif
            }
        }

        /* read next line */
        if (fgets(zw, sizeof(zw), pFile) == NULL)
        {
            line = "";
        }
        else
        {
            line = std::string(zw);
        }
    }
    fclose(pFile);
    flowctrl.sd_write_accesses--;

    /* Check if SSID is empty (mandatory parameter) */
    if (wlan_config.ssid.empty())
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "SSID empty. Device init aborted!");
        return -2;
    }

    return 0;
}

bool ChangeHostName(std::string _filename, std::string _newhostname)
{
    if (_newhostname == wlan_config.hostname)
    {
        return false;
    }

    _filename = FormatFileName(_filename);

    FILE *pFile = fopen(_filename.c_str(), "r");
    if (pFile == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeHostName: Unable to open file wlan.ini (read)");
        return false;
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    ESP_LOGD(TAG, "ChangeHostName: wlan.ini opened");

    std::string line = "";
    char zw[256];
    if (fgets(zw, sizeof(zw), pFile) == NULL)
    {
        line = "";
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeHostName: File opened, but empty or content not readable");
        fclose(pFile);
        flowctrl.sd_write_accesses--;
        return false;
    }
    else
    {
        line = std::string(zw);
    }

    std::vector<string> splitted;
    std::vector<string> neuesfile;
    bool found = false;

    while ((line.size() > 0) || !(feof(pFile)))
    {
        splitted = ZerlegeZeileWLAN(line, "=");
        splitted[0] = trim(splitted[0], " ");

        if ((splitted.size() > 1) && ((toUpper(splitted[0]) == "HOSTNAME") || (toUpper(splitted[0]) == ";HOSTNAME")))
        {
            line = "hostname = \"" + _newhostname + "\"\n";
            found = true;
        }

        neuesfile.push_back(line);

        if (fgets(zw, sizeof(zw), pFile) == NULL)
        {
            line = "";
        }
        else
        {
            line = std::string(zw);
        }
    }

    if (!found)
    {
        line = "\n;++++++++++++++++++++++++++++++++++\n";
        line += "; Hostname: Name of device in network\n";
        line += "; This parameter can be configured via WebUI configuration\n";
        line += "; Default: \"watermeter\", if nothing is configured\n\n";
        line = "hostname = \"" + _newhostname + "\"\n";
        neuesfile.push_back(line);
    }
    fclose(pFile);
    flowctrl.sd_write_accesses--;

    pFile = fopen(_filename.c_str(), "w+");
    if (pFile == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeHostName: Unable to open file wlan.ini (write)");
        return false;
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    for (int i = 0; i < neuesfile.size(); ++i)
    {
        fputs(neuesfile[i].c_str(), pFile);
    }
    fclose(pFile);
    flowctrl.sd_write_accesses--;

    ESP_LOGD(TAG, "ChangeHostName done");

    return true;
}

#if (defined WLAN_USE_ROAMING_BY_SCANNING || (defined WLAN_USE_MESH_ROAMING && defined WLAN_USE_MESH_ROAMING_ACTIVATE_CLIENT_TRIGGERED_QUERIES))
bool ChangeRSSIThreshold(std::string _filename, int _newrssithreshold)
{
    if (wlan_config.rssi_threshold == _newrssithreshold)
    {
        return false;
    }

    _filename = FormatFileName(_filename);

    FILE *pFile = fopen(_filename.c_str(), "r");
    if (pFile == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeRSSIThreshold: Unable to open file wlan.ini (read)");
        return false;
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    std::string line = "";
    std::vector<string> splitted;
    std::vector<string> neuesfile;
    bool found = false;

    ESP_LOGD(TAG, "ChangeRSSIThreshold: wlan.ini opened");

    char zw[256];
    if (fgets(zw, sizeof(zw), pFile) == NULL)
    {
        line = "";
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeRSSIThreshold: File opened, but empty or content not readable");
        fclose(pFile);
        flowctrl.sd_write_accesses--;
        return false;
    }
    else
    {
        line = std::string(zw);
    }

    while ((line.size() > 0) || !(feof(pFile)))
    {
        ESP_LOGD(TAG, "%s", line.c_str());
        splitted = ZerlegeZeileWLAN(line, "=");
        splitted[0] = trim(splitted[0], " ");

        /* Workaround to eliminate line with typo "RSSIThreashold" or "rssi" if existing */
        if (((splitted.size() > 1) && (toUpper(splitted[0]) == "RSSITHREASHOLD")) ||
            ((splitted.size() > 1) && (toUpper(splitted[0]) == ";RSSITHREASHOLD")) ||
            ((splitted.size() > 1) && (toUpper(splitted[0]) == "RSSI")) ||
            ((splitted.size() > 1) && (toUpper(splitted[0]) == ";RSSI")))
        {
            if (fgets(zw, sizeof(zw), pFile) == NULL)
            {
                line = "";
            }
            else
            {
                line = std::string(zw);
            }
            continue;
        }

        if ((splitted.size() > 1) && ((toUpper(splitted[0]) == "RSSITHRESHOLD") || (toUpper(splitted[0]) == ";RSSITHRESHOLD")))
        {
            line = "RSSIThreshold = " + to_string(_newrssithreshold) + "\n";
            found = true;
        }

        neuesfile.push_back(line);

        if (fgets(zw, sizeof(zw), pFile) == NULL)
        {
            line = "";
        }
        else
        {
            line = std::string(zw);
        }
    }

    if (!found)
    {
        line = "\n;++++++++++++++++++++++++++++++++++\n";
        line += "; WIFI Roaming:\n";
        line += "; Network assisted roaming protocol is activated by default\n";
        line += "; AP / mesh system needs to support roaming protocol 802.11k/v\n";
        line += ";\n";
        line += "; Optional feature (usually not neccessary):\n";
        line += "; RSSI Threshold for client requested roaming query (RSSI < RSSIThreshold)\n";
        line += "; Note: This parameter can be configured via WebUI configuration\n";
        line += "; Default: 0 = Disable client requested roaming query\n\n";
        line += "RSSIThreshold = " + to_string(_newrssithreshold) + "\n";
        neuesfile.push_back(line);
    }
    fclose(pFile);
    flowctrl.sd_write_accesses--;

    pFile = fopen(_filename.c_str(), "w+");
    if (pFile == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ChangeRSSIThreshold: Unable to open file wlan.ini (write)");
        return false;
    }
    flowctrl.sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    for (int i = 0; i < neuesfile.size(); ++i)
    {
        fputs(neuesfile[i].c_str(), pFile);
    }

    fclose(pFile);
    flowctrl.sd_write_accesses--;

    ESP_LOGD(TAG, "ChangeRSSIThreshold done");

    return true;
}
#endif
