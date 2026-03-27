#pragma once

#ifndef CLASSFLOWCONTROL_H
#define CLASSFLOWCONTROL_H

#include <string>

#include "ClassFlow.h"
#include "ClassFlowTakeImage.h"
#include "ClassFlowAlignment.h"
#include "ClassFlowCNNGeneral.h"
#include "ClassFlowPostProcessing.h"
#ifdef ENABLE_MQTT
#include "ClassFlowMQTT.h"
#endif // ENABLE_MQTT
#ifdef ENABLE_INFLUXDB
#include "ClassFlowInfluxDB.h"
#include "ClassFlowInfluxDBv2.h"
#endif // ENABLE_INFLUXDB
#ifdef ENABLE_WEBHOOK
#include "ClassFlowWebhook.h"
#endif // ENABLE_WEBHOOK
#include "ClassFlowCNNGeneral.h"

class ClassFlowControl : public ClassFlow
{
protected:
	std::vector<ClassFlow *> FlowControl;
	ClassFlowPostProcessing *flowpostprocessing = nullptr;
	ClassFlowAlignment *flowalignment = nullptr;
	ClassFlowCNNGeneral *flowanalog = nullptr;
	ClassFlowCNNGeneral *flowdigit = nullptr;
	ClassFlowTakeImage *flowtakeimage = nullptr;

	ClassFlow *CreateClassFlow(std::string _type);

	void SetInitialParameter(void);
	std::string aktstatusWithTime;
	std::string aktstatus;
	int aktRunNr = 0;

public:
	bool SetupModeActive = false;
	bool AutoStart = true;
	float AutoInterval = 5.0f;

	int sd_write_accesses = 0;

	void InitFlow(std::string config);
	bool doFlow(string time);
	void doFlowTakeImageOnly(string time);
	bool getStatusSetupModus() { return SetupModeActive; };
	string getReadout(bool _rawvalue, bool _noerror, int _number);
	string getReadoutAll(int _type);
	bool UpdatePrevalue(std::string _newvalue, std::string _numbers, bool _extern);
	string GetPrevalue(std::string _number = "");
	bool ReadParameter(FILE *pfile, string &aktparamgraph);
	string getJSON();
	const std::vector<NumberPost *> &getNumbers();
	string getNumbersName();

	string TranslateAktstatus(std::string _input);

#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
	void DigitDrawROI(CImageBasis *_zw);
	void AnalogDrawROI(CImageBasis *_zw);
#endif

	esp_err_t GetJPGStream(httpd_req_t *req, std::string _filename);
	esp_err_t SendRawJPG(httpd_req_t *req);

	std::string doSingleStep(std::string _stepname, std::string _host);

	bool getIsAutoStart();
	void setAutoStartInterval(long &_interval);

	std::string *getActStatusWithTime();
	std::string *getActStatus();
	void setActStatus(std::string _aktstatus);

	std::vector<HTMLInfo *> GetAllDigit();
	std::vector<HTMLInfo *> GetAllAnalog();

	t_CNNType GetTypeDigit();
	t_CNNType GetTypeAnalog();

#ifdef ENABLE_MQTT
	bool StartMQTTService();
#endif // ENABLE_MQTT

	int CleanTempFolder();

	string name() { return "ClassFlowControl"; };
};

#endif
