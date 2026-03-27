#include "configFile.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <esp_log.h>

#include "defines.h"
#include "Helper.h"

#include "MainFlowControl.h"

static const char *TAG = "ConfigFile";

ConfigFile::ConfigFile(std::string filePath)
{
	std::string config = FormatFileName(filePath);

	pFile = fopen(config.c_str(), "r");
	if (!pFile)
	{
		ESP_LOGE(TAG, "Cannot write file: %s", config.c_str());
		return;
	}
	flowctrl.sd_write_accesses++;
}

ConfigFile::~ConfigFile()
{
	fclose(pFile);
	flowctrl.sd_write_accesses--;
}

bool ConfigFile::isNewParagraph(std::string input)
{
	if ((input[0] == '[') || ((input[0] == ';') && (input[1] == '[')))
	{
		return true;
	}
	return false;
}

bool ConfigFile::GetNextParagraph(std::string &aktparamgraph, bool &disabled, bool &eof)
{
	while (getNextLine(&aktparamgraph, disabled, eof) && !isNewParagraph(aktparamgraph))
		;

	if (isNewParagraph(aktparamgraph))
	{
		return true;
	}
	return false;
}

bool ConfigFile::getNextLine(std::string *rt, bool &disabled, bool &eof)
{
	eof = false;
	char zw[1024] = "";
	if (pFile == NULL)
	{
		*rt = "";
		return false;
	}

	if (fgets(zw, 1024, pFile))
	{
		ESP_LOGD(TAG, "%s", zw);
		if ((strlen(zw) == 0) && feof(pFile))
		{
			*rt = "";
			eof = true;
			return false;
		}
	}
	else
	{
		*rt = "";
		eof = true;
		return false;
	}
	*rt = zw;
	*rt = trim(*rt);
	while ((zw[0] == ';' || zw[0] == '#' || (rt->size() == 0)) && !(zw[1] == '['))
	{
		fgets(zw, 1024, pFile);
		ESP_LOGD(TAG, "%s", zw);
		if (feof(pFile))
		{
			*rt = "";
			eof = true;
			return false;
		}
		*rt = zw;
		*rt = trim(*rt);
	}

	disabled = ((*rt)[0] == ';');
	return true;
}
