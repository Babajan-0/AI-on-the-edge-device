#include "ClassFlowControl.h"

#include "connect_wlan.h"
#include "read_wlanini.h"

#include "freertos/task.h"

#include <sys/stat.h>
#include <dirent.h>
#include "ClassLogFile.h"
#include "time_sntp.h"
#include "Helper.h"
#include "server_ota.h"
#ifdef ENABLE_MQTT
#include "interface_mqtt.h"
#include "server_mqtt.h"
#endif // ENABLE_MQTT

#include "sdcard_check.h"
#include "server_file.h"
#include "server_help.h"
#include "MainFlowControl.h"
#include "basic_auth.h"
#include "defines.h"

static const char *TAG = "ClassFlowControl";

// #define DEBUG_DETAIL_ON

void ClassFlowControl::SetInitialParameter(void)
{
    AutoStart = true;
    SetupModeActive = false;
    AutoInterval = 5.0f; // Minutes

    flowpostprocessing = nullptr;
    flowalignment = nullptr;
    flowanalog = nullptr;
    flowdigit = nullptr;
    flowtakeimage = nullptr;

    aktRunNr = 0;
    aktstatus = "Flow task not yet created";
    aktstatusWithTime = aktstatus;

    disabled = false;
}

void ClassFlowControl::InitFlow(std::string config)
{
    aktstatus = "Initialization";
    aktstatusWithTime = aktstatus;
    config = FormatFileName(config);

    FILE *pFile = fopen(config.c_str(), "r");
    if (!pFile)
    {
        ESP_LOGE(TAG, "Cannot open file: %s", config.c_str());
        return;
    }
    sd_write_accesses++;
    setvbuf(pFile, NULL, _IOFBF, SERVER_HELPER_SCRATCH_BUFSIZE);

    char temp_char[256];
    std::string line = "";

    // Erste Zeile lesen
    if (fgets(temp_char, sizeof(temp_char), pFile) != nullptr)
    {
        line = std::string(temp_char);
    }

    ClassFlow *cfc = NULL;

    while (!feof(pFile) && !line.empty())
    {
        cfc = CreateClassFlow(line);
        if (cfc)
        {
            ESP_LOGI(TAG, "Start ReadParameter (%s)", line.c_str());
            cfc->ReadParameter(pFile, line);
        }
        else
        {
            line.clear();
            if (fgets(temp_char, sizeof(temp_char), pFile) != nullptr)
            {
                line = std::string(temp_char);
            }
        }
    }

    fclose(pFile);
    sd_write_accesses--;
}

bool ClassFlowControl::doFlow(string time)
{
    bool result = true;
    std::string temp_time;
    int repeat = 0;
    int qos = 1;

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("ClassFlowControl::doFlow - Start");
#endif

    for (int i = 0; i < FlowControl.size(); ++i)
    {
        temp_time = getCurrentTimeString("%H:%M:%S");
        aktstatus = TranslateAktstatus(FlowControl[i]->name());
        aktstatusWithTime = aktstatus + " (" + temp_time + ")";
        LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Status: " + aktstatusWithTime);

#ifdef ENABLE_MQTT
        MQTTPublish(mqttServer_getMainTopic() + "/" + "status", aktstatus, qos, false);
#endif // ENABLE_MQTT

#ifdef DEBUG_DETAIL_ON
        string zw = "FlowControl.doFlow - " + FlowControl[i]->name();
        LogFile.WriteHeapInfo(zw);
#endif

        if (!FlowControl[i]->doFlow(time))
        {
            repeat++;
            LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Fehler im vorheriger Schritt - wird zum " + to_string(repeat) + ". Mal wiederholt");

            if (i)
            {
                i -= 1;
            } // vPrevious step must be repeated (probably take pictures)

            result = false;

            if (repeat > 5)
            {
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Wiederholung 5x nicht erfolgreich --> reboot");
                doReboot();
                // Step was repeated 5x --> reboot
            }
        }
        else
        {
            result = true;
        }

#ifdef DEBUG_DETAIL_ON
        LogFile.WriteHeapInfo("ClassFlowControl::doFlow");
#endif
    }

    temp_time = getCurrentTimeString("%H:%M:%S");
    aktstatus = "Flow finished";
    aktstatusWithTime = aktstatus + " (" + temp_time + ")";

#ifdef ENABLE_MQTT
    MQTTPublish(mqttServer_getMainTopic() + "/" + "status", aktstatus, qos, false);
#endif // ENABLE_MQTT

    return result;
}

bool ClassFlowControl::ReadParameter(FILE *pfile, string &aktparamgraph)
{
    aktparamgraph = trim(aktparamgraph);
    if (aktparamgraph.size() == 0)
    {
        if (!GetNextParagraph(pfile, aktparamgraph))
        {
            return false;
        }
    }

    std::string up = toUpper(aktparamgraph);
    if ((up.compare("[AUTOTIMER]") != 0) && (up.compare("[DEBUG]") != 0) &&
        (up.compare("[SYSTEM]") != 0 && (up.compare("[DATALOGGING]") != 0)))
    {
        // Paragraph passt nicht zu Debug oder DataLogging
        return false;
    }

    std::vector<string> splitted;

    while (getNextLine(pfile, &aktparamgraph) && !isNewParagraph(aktparamgraph))
    {
        splitted = SplitLine(aktparamgraph, " =");
        if (splitted.size() > 1)
        {
            std::string _param = toUpper(splitted[0]);
            std::string _value = splitted[1];

            if (_param == "INTERVAL")
            {
                if (isStringNumeric(_value))
                {
                    AutoInterval = std::stof(_value);
                }
            }

            else if (_param == "DATALOGACTIVE")
            {
                LogFile.SetDataLogToSD(alphanumericToBoolean(_value));
            }

            else if (_param == "DATAFILESRETENTION")
            {
                if (isStringNumeric(_value))
                {
                    LogFile.SetDataLogRetention(std::stoi(_value));
                }
            }

            else if (_param == "LOGLEVEL")
            {
                /* matches esp_log_level_t */
                _value = toUpper(_value);
                if ((_value == "TRUE") || (_value == "2"))
                {
                    LogFile.setLogLevel(ESP_LOG_WARN);
                }
                else if ((_value == "FALSE") || (_value == "0") || (_value == "1"))
                {
                    LogFile.setLogLevel(ESP_LOG_ERROR);
                }
                else if (_value == "3")
                {
                    LogFile.setLogLevel(ESP_LOG_INFO);
                }
                else if (_value == "4")
                {
                    LogFile.setLogLevel(ESP_LOG_DEBUG);
                }

                /* If system reboot was not triggered by user and reboot was caused by execption -> keep log level to DEBUG */
                if (!getIsPlannedReboot() && (esp_reset_reason() == ESP_RST_PANIC))
                {
                    LogFile.setLogLevel(ESP_LOG_DEBUG);
                }
            }

            else if (_param == "LOGFILESRETENTION")
            {
                if (isStringNumeric(_value))
                {
                    LogFile.SetLogFileRetention(std::stoi(_value));
                }
            }

            /* TimeServer and TimeZone got already read from the config, see setupTime () */

#if (defined WLAN_USE_ROAMING_BY_SCANNING || (defined WLAN_USE_MESH_ROAMING && defined WLAN_USE_MESH_ROAMING_ACTIVATE_CLIENT_TRIGGERED_QUERIES))
            else if (_param == "RSSITHRESHOLD")
            {
                if (isStringNumeric(_value))
                {
                    int RSSIThresholdTMP = std::stoi(_value);
                    RSSIThresholdTMP = min(0, max(-100, RSSIThresholdTMP)); // Verify input limits (-100 - 0)

                    if (ChangeRSSIThreshold(WLAN_CONFIG_FILE, RSSIThresholdTMP))
                    {
                        fclose(pfile);
                        LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Rebooting to activate new RSSITHRESHOLD ...");
                        // reboot necessary so that the new wlan.ini is also used !!!
                        doReboot();
                    }
                }
            }
#endif

            else if (_param == "HOSTNAME")
            {
                if (ChangeHostName(WLAN_CONFIG_FILE, _value))
                {
                    fclose(pfile);
                    LogFile.WriteToFile(ESP_LOG_WARN, TAG, "Rebooting to activate new HOSTNAME...");
                    // reboot necessary so that the new wlan.ini is also used !!!
                    doReboot();
                }
            }

            else if (_param == "SETUPMODE")
            {
                SetupModeActive = alphanumericToBoolean(_value);
            }
        }
    }
    return true;
}

ClassFlow *ClassFlowControl::CreateClassFlow(std::string _type)
{
    ClassFlow *cfc = NULL;
    _type = toUpper(trim(_type));

    if (_type.compare("[TAKEIMAGE]") == 0)
    {
        cfc = new ClassFlowTakeImage(&FlowControl);
        flowtakeimage = (ClassFlowTakeImage *)cfc;
    }
    else if (_type.compare("[ALIGNMENT]") == 0)
    {
        cfc = new ClassFlowAlignment(&FlowControl);
        flowalignment = (ClassFlowAlignment *)cfc;
    }
    else if (_type.compare("[ANALOG]") == 0)
    {
        cfc = new ClassFlowCNNGeneral(flowalignment);
        flowanalog = (ClassFlowCNNGeneral *)cfc;
    }
    else if (_type.compare(0, 7, "[DIGITS") == 0)
    {
        cfc = new ClassFlowCNNGeneral(flowalignment);
        flowdigit = (ClassFlowCNNGeneral *)cfc;
    }
#ifdef ENABLE_MQTT
    else if (_type.compare("[MQTT]") == 0)
    {
        cfc = new ClassFlowMQTT(&FlowControl);
    }
#endif // ENABLE_MQTT
#ifdef ENABLE_INFLUXDB
    else if (_type.compare("[INFLUXDB]") == 0)
    {
        cfc = new ClassFlowInfluxDB(&FlowControl);
    }
    else if (_type.compare("[INFLUXDBV2]") == 0)
    {
        cfc = new ClassFlowInfluxDBv2(&FlowControl);
    }
#endif // ENABLE_INFLUXDB
#ifdef ENABLE_WEBHOOK
    else if (_type.compare("[WEBHOOK]") == 0)
    {
        cfc = new ClassFlowWebhook(&FlowControl);
    }
#endif // ENABLE_WEBHOOK
    else if (_type.compare("[POSTPROCESSING]") == 0)
    {
        cfc = new ClassFlowPostProcessing(&FlowControl, flowanalog, flowdigit);
        flowpostprocessing = (ClassFlowPostProcessing *)cfc;
    }

    if (cfc)
    {
        // Attached only if it is not [AutoTimer], because this is for FlowControl
        FlowControl.push_back(cfc);
    }

    if ((_type.compare("[AUTOTIMER]") == 0) ||
        (_type.compare("[DATALOGGING]") == 0) ||
        (_type.compare("[DEBUG]") == 0) ||
        (_type.compare("[SYSTEM]") == 0))
    {
        cfc = this;
    }

    return cfc;
}

std::string ClassFlowControl::doSingleStep(std::string _stepname, std::string _host)
{
    std::string _classname = "";
    std::string result = "";

    ESP_LOGD(TAG, "Step %s start", _stepname.c_str());
    _stepname = toUpper(_stepname);

    if ((_stepname.compare("[TAKEIMAGE]") == 0) || (_stepname.compare(";[TAKEIMAGE]") == 0))
    {
        _classname = "ClassFlowTakeImage";
    }

    else if ((_stepname.compare("[ALIGNMENT]") == 0) || (_stepname.compare(";[ALIGNMENT]") == 0))
    {
        _classname = "ClassFlowAlignment";
    }

    else if ((_stepname.compare("[DIGITS]") == 0) || (_stepname.compare(";[DIGITS]") == 0))
    {
        _classname = "ClassFlowCNNGeneral";
    }

    else if ((_stepname.compare("[ANALOG]") == 0) || (_stepname.compare(";[ANALOG]") == 0))
    {
        _classname = "ClassFlowCNNGeneral";
    }

#ifdef ENABLE_MQTT
    else if ((_stepname.compare("[MQTT]") == 0) || (_stepname.compare(";[MQTT]") == 0))
    {
        _classname = "ClassFlowMQTT";
    }
#endif // ENABLE_MQTT

#ifdef ENABLE_INFLUXDB
    else if ((_stepname.compare("[INFLUXDB]") == 0) || (_stepname.compare(";[INFLUXDB]") == 0))
    {
        _classname = "ClassFlowInfluxDB";
    }

    else if ((_stepname.compare("[INFLUXDBV2]") == 0) || (_stepname.compare(";[INFLUXDBV2]") == 0))
    {
        _classname = "ClassFlowInfluxDBv2";
    }
#endif // ENABLE_INFLUXDB

#ifdef ENABLE_WEBHOOK
    else if ((_stepname.compare("[WEBHOOK]") == 0) || (_stepname.compare(";[WEBHOOK]") == 0))
    {
        _classname = "ClassFlowWebhook";
    }
#endif // ENABLE_WEBHOOK

    for (int i = 0; i < FlowControl.size(); ++i)
    {
        if (FlowControl[i]->name().compare(_classname) == 0)
        {
            if (!(FlowControl[i]->name().compare("ClassFlowTakeImage") == 0))
            {
                // if it is a TakeImage, the image does not need to be included, this happens automatically with the html query.
                FlowControl[i]->doFlow("");
            }

            result = FlowControl[i]->getHTMLSingleStep(_host);
        }
    }

    ESP_LOGD(TAG, "Step %s end", _stepname.c_str());

    return result;
}

std::string ClassFlowControl::TranslateAktstatus(std::string _input)
{
    if (_input.compare("ClassFlowTakeImage") == 0)
    {
        return ("Take Image");
    }

    if (_input.compare("ClassFlowAlignment") == 0)
    {
        return ("Aligning");
    }

    if (_input.compare("ClassFlowCNNGeneral") == 0)
    {
        return ("Digitization of ROIs");
    }

#ifdef ENABLE_MQTT
    if (_input.compare("ClassFlowMQTT") == 0)
    {
        return ("Sending MQTT");
    }
#endif // ENABLE_MQTT

#ifdef ENABLE_INFLUXDB
    if (_input.compare("ClassFlowInfluxDB") == 0)
    {
        return ("Sending InfluxDB");
    }

    if (_input.compare("ClassFlowInfluxDBv2") == 0)
    {
        return ("Sending InfluxDBv2");
    }
#endif // ENABLE_INFLUXDB

#ifdef ENABLE_WEBHOOK
    if (_input.compare("ClassFlowWebhook") == 0)
    {
        return ("Sending Webhook");
    }
#endif // ENABLE_WEBHOOK

    if (_input.compare("ClassFlowPostProcessing") == 0)
    {
        return ("Post-Processing");
    }

    return "Unkown Status";
}

std::vector<HTMLInfo *> ClassFlowControl::GetAllDigit()
{
    if (flowdigit)
    {
        ESP_LOGD(TAG, "ClassFlowControl::GetAllDigit - flowdigit != NULL");
        return flowdigit->GetHTMLInfo();
    }

    std::vector<HTMLInfo *> empty;
    return empty;
}

std::vector<HTMLInfo *> ClassFlowControl::GetAllAnalog()
{
    if (flowanalog)
    {
        return flowanalog->GetHTMLInfo();
    }

    std::vector<HTMLInfo *> empty;
    return empty;
}

t_CNNType ClassFlowControl::GetTypeDigit()
{
    if (flowdigit)
    {
        return flowdigit->getCNNType();
    }

    return t_CNNType::None;
}

t_CNNType ClassFlowControl::GetTypeAnalog()
{
    if (flowanalog)
    {
        return flowanalog->getCNNType();
    }

    return t_CNNType::None;
}

#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
void ClassFlowControl::DigitDrawROI(CImageBasis *_zw)
{
    if (flowdigit)
    {
        flowdigit->DrawROI(_zw);
    }
}

void ClassFlowControl::AnalogDrawROI(CImageBasis *_zw)
{
    if (flowanalog)
    {
        flowanalog->DrawROI(_zw);
    }
}
#endif

#ifdef ENABLE_MQTT
bool ClassFlowControl::StartMQTTService()
{
    /* Start the MQTT service */
    for (int i = 0; i < FlowControl.size(); ++i)
    {
        if (FlowControl[i]->name().compare("ClassFlowMQTT") == 0)
        {
            return ((ClassFlowMQTT *)(FlowControl[i]))->Start(AutoInterval);
        }
    }
    return false;
}
#endif // ENABLE_MQTT

bool ClassFlowControl::getIsAutoStart(void)
{
    // return AutoStart;
    return true; // Flow must always be enabled, else the manual trigger (REST, MQTT) will not work!
}

void ClassFlowControl::setAutoStartInterval(long &_interval)
{
    _interval = AutoInterval * 60 * 1000; // AutoInterval: minutes -> ms
}

std::string *ClassFlowControl::getActStatusWithTime()
{
    return &aktstatusWithTime;
}

std::string *ClassFlowControl::getActStatus()
{
    return &aktstatus;
}

void ClassFlowControl::setActStatus(std::string _aktstatus)
{
    aktstatus = _aktstatus;
    aktstatusWithTime = aktstatus;
}

void ClassFlowControl::doFlowTakeImageOnly(string time)
{
    std::string zw_time;

    for (int i = 0; i < FlowControl.size(); ++i)
    {
        if (FlowControl[i]->name() == "ClassFlowTakeImage")
        {
            zw_time = getCurrentTimeString("%H:%M:%S");
            aktstatus = TranslateAktstatus(FlowControl[i]->name());
            aktstatusWithTime = aktstatus + " (" + zw_time + ")";

#ifdef ENABLE_MQTT
            MQTTPublish(mqttServer_getMainTopic() + "/" + "status", aktstatus, 1, false);
#endif // ENABLE_MQTT

            FlowControl[i]->doFlow(time);
        }
    }
}

string ClassFlowControl::getReadoutAll(int _type)
{
    std::string out = "";

    if (flowpostprocessing)
    {
        std::vector<NumberPost *> *numbers = flowpostprocessing->GetNumbers();

        for (int i = 0; i < (*numbers).size(); ++i)
        {
            out = out + (*numbers)[i]->name + "\t";

            switch (_type)
            {
            case READOUT_TYPE_VALUE:
                out = out + (*numbers)[i]->ReturnValue;
                break;
            case READOUT_TYPE_PREVALUE:
                if (flowpostprocessing->PreValueUse)
                {
                    if ((*numbers)[i]->PreValueOkay)
                    {
                        out = out + (*numbers)[i]->ReturnPreValue;
                    }
                    else
                    {
                        out = out + "PreValue too old";
                    }
                }
                else
                {
                    out = out + "PreValue deactivated";
                }
                break;
            case READOUT_TYPE_RAWVALUE:
                out = out + (*numbers)[i]->ReturnRawValue;
                break;
            case READOUT_TYPE_ERROR:
                out = out + (*numbers)[i]->ErrorMessageText;
                break;
            }

            if (i < (*numbers).size() - 1)
            {
                out = out + "\r\n";
            }
        }
    }

    return out;
}

string ClassFlowControl::getReadout(bool _rawvalue = false, bool _noerror = false, int _number = 0)
{
    if (flowpostprocessing)
    {
        return flowpostprocessing->getReadoutParam(_rawvalue, _noerror, _number);
    }

    return std::string("");
}

string ClassFlowControl::GetPrevalue(std::string _number)
{
    if (flowpostprocessing)
    {
        return flowpostprocessing->GetPreValue(_number);
    }

    return std::string("");
}

bool ClassFlowControl::UpdatePrevalue(std::string _newvalue, std::string _numbers, bool _extern)
{
    double newvalueAsDouble;
    char *p;

    _newvalue = trim(_newvalue);
    if (_newvalue.substr(0, 8).compare("0.000000") == 0 || _newvalue.compare("0.0") == 0 || _newvalue.compare("0") == 0)
    {
        newvalueAsDouble = 0; // preset to value = 0
    }
    else
    {
        newvalueAsDouble = strtod(_newvalue.c_str(), &p);
        if (newvalueAsDouble == 0)
        {
            LogFile.WriteToFile(ESP_LOG_WARN, TAG, "UpdatePrevalue: No valid value for processing: " + _newvalue);
            return false;
        }
    }

    if (flowpostprocessing)
    {
        if (flowpostprocessing->SetPreValue(newvalueAsDouble, _numbers, _extern))
        {
            return true;
        }
        else
        {
            return false;
        }
    }
    else
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "UpdatePrevalue: ERROR - Class Post-Processing not initialized");
        return false;
    }
}

int ClassFlowControl::CleanTempFolder()
{
    ESP_LOGD(TAG, "Clean up temporary folder to avoid damage of sdcard sectors: /sdcard/img_tmp");

    DIR *pDir = opendir("/sdcard/img_tmp");
    if (!pDir)
    {
        ESP_LOGE(TAG, "Failed to stat dir: /sdcard/img_tmp");
        return -1;
    }
    flowctrl.sd_write_accesses++;

    struct dirent *entry;
    int deleted = 0;

    while ((entry = readdir(pDir)) != NULL)
    {
        char path[512];
        snprintf(path, sizeof(path), "/sdcard/img_tmp/%s", entry->d_name);
        if (entry->d_type == DT_REG)
        {
            if (unlink(path) == 0)
            {
                deleted++;
            }
            else
            {
                ESP_LOGE(TAG, "can't delete file: %s", path);
            }
        }
        else if (entry->d_type == DT_DIR)
        {
            deleted += removeFolder(path, TAG);
        }
    }

    closedir(pDir);
    flowctrl.sd_write_accesses--;
    ESP_LOGD(TAG, "%d files deleted", deleted);

    return 0;
}

esp_err_t ClassFlowControl::SendRawJPG(httpd_req_t *req)
{
    return flowtakeimage != NULL ? flowtakeimage->SendRawJPG(req) : ESP_FAIL;
}

esp_err_t ClassFlowControl::GetJPGStream(httpd_req_t *req, std::string _filename)
{
    ESP_LOGD(TAG, "ClassFlowControl::GetJPGStream %s", _filename.c_str());

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("ClassFlowControl::GetJPGStream - Start");
#endif

    CImageBasis *_send = NULL;
    esp_err_t result = ESP_FAIL;
    bool _sendDelete = false;

    if (_filename == "alg.jpg")
    {
        if (flowalignment && flowalignment->ImageBasis->ImageOkay())
        {
            _send = flowalignment->ImageBasis;
        }
        else
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ClassFlowControl::GetJPGStream: alg.jpg cannot be served");
            return ESP_FAIL;
        }
    }
    else if (_filename == "alg_roi.jpg")
    {
#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG // no CImageBasis needed to create alg_roi.jpg (ca. 790kB less RAM)
        if (aktstatus.find("Initialization (delayed)") != -1)
        {
            std::string filename = "/sdcard/html/Flowstate_initialization_delayed.jpg";
            result = send_file(req, filename);
        }
        else if (aktstatus.find("Initialization") != -1)
        {
            std::string filename = "/sdcard/html/Flowstate_initialization.jpg";
            result = send_file(req, filename);
        }
        else if (aktstatus.find("Take Image") != -1)
        {
            if (flowalignment && flowalignment->AlgROI)
            {
                std::string filename = "/sdcard/html/Flowstate_take_image.jpg";
                result = send_file(req, filename);
            }
            else
            {
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ClassFlowControl::GetJPGStream: alg_roi.jpg cannot be served -> alg.jpg is going to be served!");
                if (flowalignment && flowalignment->ImageBasis->ImageOkay())
                {
                    _send = flowalignment->ImageBasis;
                }
                else
                {
                    httpd_resp_send(req, NULL, 0);
                    return ESP_OK;
                }
            }
        }
        else
        {
            if (flowalignment && flowalignment->AlgROI)
            {
                httpd_resp_set_type(req, "image/jpeg");
                result = httpd_resp_send(req, (const char *)flowalignment->AlgROI->data, flowalignment->AlgROI->size);
            }
            else
            {
                LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "ClassFlowControl::GetJPGStream: alg_roi.jpg cannot be served -> alg.jpg is going to be served!");
                if (flowalignment && flowalignment->ImageBasis->ImageOkay())
                {
                    _send = flowalignment->ImageBasis;
                }
                else
                {
                    httpd_resp_send(req, NULL, 0);
                    return ESP_OK;
                }
            }
        }
#else
        if (!flowalignment)
        {
            ESP_LOGD(TAG, "ClassFloDControl::GetJPGStream: FlowAlignment is not (yet) initialized. Interrupt serving!");
            httpd_resp_send(req, NULL, 0);
            return ESP_FAIL;
        }

        _send = new CImageBasis("alg_roi", flowalignment->ImageBasis);

        if (_send->ImageOkay())
        {
            if (flowalignment)
            {
                flowalignment->DrawRef(_send);
            }
            if (flowdigit)
            {
                flowdigit->DrawROI(_send);
            }
            if (flowanalog)
            {
                flowanalog->DrawROI(_send);
            }
            _sendDelete = true; // delete temporary _send element after sending
        }
        else
        {
            LogFile.WriteToFile(ESP_LOG_WARN, TAG, "ClassFlowControl::GetJPGStream: Not enough memory to create alg_roi.jpg -> alg.jpg is going to be served!");

            if (flowalignment && flowalignment->ImageBasis->ImageOkay())
            {
                _send = flowalignment->ImageBasis;
            }
            else
            {
                httpd_resp_send(req, NULL, 0);
                return ESP_OK;
            }
        }
#endif
    }
    else
    {
        std::vector<HTMLInfo *> htmlinfo;

        htmlinfo = GetAllDigit();
        ESP_LOGD(TAG, "After getClassFlowControl::GetAllDigit");

        for (int i = 0; i < htmlinfo.size(); ++i)
        {
            if (_filename == htmlinfo[i]->filename)
            {
                if (htmlinfo[i]->image)
                {
                    _send = htmlinfo[i]->image;
                }
            }

            if (_filename == htmlinfo[i]->filename_org)
            {
                if (htmlinfo[i]->image_org)
                {
                    _send = htmlinfo[i]->image_org;
                }
            }
            delete htmlinfo[i];
        }
        htmlinfo.clear();

        if (!_send)
        {
            htmlinfo = GetAllAnalog();
            ESP_LOGD(TAG, "After getClassFlowControl::GetAllAnalog");

            for (int i = 0; i < htmlinfo.size(); ++i)
            {
                if (_filename == htmlinfo[i]->filename)
                {
                    if (htmlinfo[i]->image)
                    {
                        _send = htmlinfo[i]->image;
                    }
                }

                if (_filename == htmlinfo[i]->filename_org)
                {
                    if (htmlinfo[i]->image_org)
                    {
                        _send = htmlinfo[i]->image_org;
                    }
                }
                delete htmlinfo[i];
            }
            htmlinfo.clear();
        }
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("ClassFlowControl::GetJPGStream - before send");
#endif

    if (_send)
    {
        ESP_LOGD(TAG, "Sending file: %s ...", _filename.c_str());
        set_content_type_from_file(req, _filename.c_str());
        result = _send->SendJPGtoHTTP(req);

        /* Respond with an empty chunk to signal HTTP response completion */
        httpd_resp_send_chunk(req, NULL, 0);
        ESP_LOGD(TAG, "File sending complete");

        if (_sendDelete)
        {
            delete _send;
        }

        _send = NULL;
    }

#ifdef DEBUG_DETAIL_ON
    LogFile.WriteHeapInfo("ClassFlowControl::GetJPGStream - done");
#endif

    return result;
}

string ClassFlowControl::getNumbersName()
{
    return flowpostprocessing->getNumbersName();
}

string ClassFlowControl::getJSON()
{
    return flowpostprocessing->GetJSON();
}

/**
 * @returns a vector of all current sequences
 **/
const std::vector<NumberPost *> &ClassFlowControl::getNumbers()
{
    return *flowpostprocessing->GetNumbers();
}
