#ifdef ENABLE_WEBHOOK
#include <sstream>
#include "ClassFlowWebhook.h"
#include "Helper.h"
#include "connect_wlan.h"

#include "time_sntp.h"
#include "interface_webhook.h"

#include "ClassFlowPostProcessing.h"
#include "ClassFlowAlignment.h"
#include "esp_log.h"
#include "defines.h"

#include "ClassLogFile.h"

#include <time.h>

static const char *TAG = "ClassFlowWebhook";

void ClassFlowWebhook::SetInitialParameter(void)
{
    uri = "";
    flowpostprocessing = NULL;
    flowAlignment = NULL;
    previousElement = NULL;
    ListFlowControl = NULL;
    disabled = false;
    WebhookEnable = false;
    WebhookUploadImg = 0;
}

ClassFlowWebhook::ClassFlowWebhook()
{
    SetInitialParameter();
}

ClassFlowWebhook::ClassFlowWebhook(std::vector<ClassFlow *> *lfc)
{
    SetInitialParameter();

    ListFlowControl = lfc;
    for (int i = 0; i < ListFlowControl->size(); ++i)
    {
        if (((*ListFlowControl)[i])->name().compare("ClassFlowPostProcessing") == 0)
        {
            flowpostprocessing = (ClassFlowPostProcessing *)(*ListFlowControl)[i];
        }
        if (((*ListFlowControl)[i])->name().compare("ClassFlowAlignment") == 0)
        {
            flowAlignment = (ClassFlowAlignment *)(*ListFlowControl)[i];
        }
    }
}

ClassFlowWebhook::ClassFlowWebhook(std::vector<ClassFlow *> *lfc, ClassFlow *_prev)
{
    SetInitialParameter();

    previousElement = _prev;
    ListFlowControl = lfc;

    for (int i = 0; i < ListFlowControl->size(); ++i)
    {
        if (((*ListFlowControl)[i])->name().compare("ClassFlowPostProcessing") == 0)
        {
            flowpostprocessing = (ClassFlowPostProcessing *)(*ListFlowControl)[i];
        }
        if (((*ListFlowControl)[i])->name().compare("ClassFlowAlignment") == 0)
        {
            flowAlignment = (ClassFlowAlignment *)(*ListFlowControl)[i];
        }
    }
}

bool ClassFlowWebhook::ReadParameter(FILE *pfile, string &aktparamgraph)
{
    aktparamgraph = trim(aktparamgraph);
    if (aktparamgraph.size() == 0)
    {
        if (!GetNextParagraph(pfile, aktparamgraph))
        {
            return false;
        }
    }

    if (toUpper(aktparamgraph).compare("[WEBHOOK]") != 0)
    {
        return false;
    }

    std::vector<string> splitted;

    while (getNextLine(pfile, &aktparamgraph) && !isNewParagraph(aktparamgraph))
    {
        splitted = SplitLine(aktparamgraph);
        if (splitted.size() > 1)
        {
            std::string _param = toUpper(GetParameterName(splitted[0]));
            std::string _value = splitted[1];

            if (_param == "URI")
            {
                uri = _value;
            }
            else if (_param == "APIKEY")
            {
                apikey = _value;
            }
            else if (_param == "UPLOADIMG")
            {
                if (toUpper(_value) == "1")
                {
                    WebhookUploadImg = 1;
                }
                else if (toUpper(_value) == "2")
                {
                    WebhookUploadImg = 2;
                }
            }
        }
    }

    WebhookInit(uri, apikey);
    WebhookEnable = true;
    LogFile.WriteToFile(ESP_LOG_DEBUG, TAG, "Webhook Enabled for Uri " + uri);

    return true;
}

void ClassFlowWebhook::handleMeasurement(string _decsep, string _value)
{
    string _digit = "default";
    int _pospunkt = _decsep.find_first_of(".");

    if (_pospunkt > -1)
    {
        _digit = _decsep.substr(0, _pospunkt);
    }

    for (int j = 0; j < flowpostprocessing->NUMBERS.size(); ++j)
    {
        if ((_digit == "default") || (flowpostprocessing->NUMBERS[j]->name == _digit))
        {
            flowpostprocessing->NUMBERS[j]->MeasurementV2 = _value;
        }
    }
}

bool ClassFlowWebhook::doFlow(string zwtime)
{
    if (!WebhookEnable)
    {
        return true;
    }

    if (flowpostprocessing)
    {
        bool numbersWithError = WebhookPublish(flowpostprocessing->GetNumbers());

#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
        if ((WebhookUploadImg == 1 || (WebhookUploadImg != 0 && numbersWithError)) && flowAlignment && flowAlignment->AlgROI)
        {
            WebhookUploadPic(flowAlignment->AlgROI);
        }
#endif
    }

    return true;
}
#endif // ENABLE_WEBHOOK