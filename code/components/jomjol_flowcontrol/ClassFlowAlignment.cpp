#include "ClassFlowAlignment.h"
#include "ClassFlowTakeImage.h"
#include "ClassFlow.h"
#include "MainFlowControl.h"

#include "CRotateImage.h"
#include "esp_log.h"

#include "ClassLogFile.h"
#include "psram.h"
#include "defines.h"

static const char *TAG = "ClassFlowAlignment";

// #define DEBUG_DETAIL_ON

void ClassFlowAlignment::SetInitialParameter(void)
{
    anz_ref = 0;

    initialrotate = 0.0f;
    initialflip = false;
    use_antialiasing = true;

    SaveAllFiles = false;
    namerawimage = "/sdcard/img_tmp/raw.jpg";
    FileStoreRefAlignment = "/sdcard/config/align.txt";

    ListFlowControl = NULL;
    AlignAndCutImage = NULL;

    ImageBasis = NULL;
    ImageTMP = NULL;
#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
    AlgROI = (ImageData *)malloc_psram_heap("ClassFlowAlignment->AlgROI", sizeof(ImageData), MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
#endif

    previousElement = NULL;
    SAD_criteria = 0.05f;

    disabled = false;
}

ClassFlowAlignment::ClassFlowAlignment(std::vector<ClassFlow *> *lfc)
{
    SetInitialParameter();
    ListFlowControl = lfc;

    for (int i = 0; i < ListFlowControl->size(); ++i)
    {
        if (((*ListFlowControl)[i])->name().compare("ClassFlowTakeImage") == 0)
        {
            ImageBasis = ((ClassFlowTakeImage *)(*ListFlowControl)[i])->rawImage;
        }
    }

    // the function take pictures does not exist --> must be created first ONLY FOR TEST PURPOSES
    if (!ImageBasis)
    {
        ESP_LOGD(TAG, "CImageBasis had to be created");
        ImageBasis = new CImageBasis("ImageBasis", namerawimage);
    }
}

bool ClassFlowAlignment::ReadParameter(FILE *pfile, string &aktparamgraph)
{
    aktparamgraph = trim(aktparamgraph);
    if (aktparamgraph.size() == 0)
    {
        if (!GetNextParagraph(pfile, aktparamgraph))
        {
            return false;
        }
    }

    if (toUpper(aktparamgraph).compare("[ALIGNMENT]") != 0)
    {
        // Paragraph does not fit Alignment
        return false;
    }

    int search_x = 40;
    int search_y = 40;
    float search_a = 15.0f;
    int alg_algo = 0; // default=0; 1 =HIGHACCURACY; 2= FAST; 3= OFF //add disable aligment algo |01.2023

    std::vector<string> splitted;

    while (getNextLine(pfile, &aktparamgraph) && !isNewParagraph(aktparamgraph))
    {
        splitted = SplitLine(aktparamgraph);
        if (splitted.size() > 1)
        {
            std::string _param = toUpper(splitted[0]);
            std::string _value = splitted[1];

            if (_param == "FLIPIMAGESIZE")
            {
                initialflip = alphanumericToBoolean(_value);
            }
            else if (_param == "INITIALROTATE")
            {
                if (isStringNumeric(_value))
                {
                    initialrotate = std::stod(_value);
                }
            }
            else if (_param == "SEARCHFIELDX")
            {
                if (isStringNumeric(_value))
                {
                    search_x = std::stoi(_value);
                }
            }
            else if (_param == "SEARCHFIELDY")
            {
                if (isStringNumeric(_value))
                {
                    search_y = std::stoi(_value);
                }
            }
            else if (_param == "SEARCHFIELDA")
            {
                if (isStringNumeric(_value))
                {
                    search_a = std::stof(_value);
                }
            }
            else if (_param == "ANTIALIASING")
            {
                use_antialiasing = alphanumericToBoolean(_value);
            }
            else if (_param == "SAVEALLFILES")
            {
                SaveAllFiles = alphanumericToBoolean(_value);
            }
            else if (_param == "ALIGNMENTALGO")
            {
                if (toUpper(_value) == "HIGHACCURACY")
                {
                    alg_algo = 1;
                }
                if (toUpper(_value) == "FAST")
                {
                    alg_algo = 2;
                }
                if (toUpper(_value) == "OFF")
                {
                    // no align algo if set to 3 = off => no draw ref //add disable aligment algo |01.2023
                    alg_algo = 3;
                }
            }
            else if (_param == "ALIGNMENTALGOTEST")
            {
                alg_algo_test = alphanumericToBoolean(_value);
            }
            else if ((splitted.size() == 3) && (anz_ref < 2))
            {
                if ((isStringNumeric(splitted[1])) && (isStringNumeric(splitted[2])))
                {
                    References[anz_ref].image_file = FormatFileName("/sdcard" + splitted[0]);
                    References[anz_ref].target_x = std::stod(splitted[1]);
                    References[anz_ref].target_y = std::stod(splitted[2]);
                    anz_ref++;
                }
                else
                {
                    References[anz_ref].image_file = FormatFileName("/sdcard" + splitted[0]);
                    References[anz_ref].target_x = 10;
                    References[anz_ref].target_y = 10;
                    anz_ref++;
                }
            }
        }
    }

    for (int i = 0; i < anz_ref; ++i)
    {
        References[i].search_x = search_x;
        References[i].search_y = search_y;
        References[i].search_a = search_a;
        References[i].fastalg.SAD_criteria = SAD_criteria;
        References[i].alignment_algo = alg_algo;
    }

    // no align algo if set to 3 = off => no draw ref //add disable aligment algo |01.2023
    if (References[0].alignment_algo != 3)
    {
        return LoadReferenceAlignmentValues();
    }

    return true;
}

string ClassFlowAlignment::getHTMLSingleStep(string host)
{
    string result = "<p>Rotated Image: </p> <p><img src=\"" + host + "/img_tmp/rot.jpg\"></p>\n";
    result = result + "<p>Found Alignment: </p> <p><img src=\"" + host + "/img_tmp/rot_roi.jpg\"></p>\n";
    result = result + "<p>Aligned Image: </p> <p><img src=\"" + host + "/img_tmp/alg.jpg\"></p>\n";
    return result;
}

bool ClassFlowAlignment::doFlow(string time)
{
#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
    // AlgROI needs to be allocated before ImageTMP to avoid heap fragmentation
    if (!AlgROI)
    {
        AlgROI = (ImageData *)heap_caps_realloc(AlgROI, sizeof(ImageData), MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);

        if (!AlgROI)
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Can't allocate AlgROI");
            LogFile.WriteHeapInfo("ClassFlowAlignment-doFlow");
        }
    }

    if (AlgROI)
    {
        ImageBasis->writeToMemoryAsJPG((ImageData *)AlgROI, 90);
    }
#endif

    if (!ImageTMP)
    {
        ImageTMP = new CImageBasis("tmpImage", ImageBasis); // Make sure the name does not get change, it is relevant for the PSRAM allocation!

        if (!ImageTMP)
        {
            LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Can't allocate tmpImage -> Exec this round aborted!");
            LogFile.WriteHeapInfo("ClassFlowAlignment-doFlow");
            return false;
        }
    }

    delete AlignAndCutImage;
    AlignAndCutImage = new CAlignAndCutImage("AlignAndCutImage", ImageBasis, ImageTMP);

    if (!AlignAndCutImage)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Can't allocate AlignAndCutImage -> Exec this round aborted!");
        LogFile.WriteHeapInfo("ClassFlowAlignment-doFlow");
        return false;
    }

    CRotateImage rt("rawImage", AlignAndCutImage, ImageTMP, initialflip);

    if (initialflip)
    {
        int _zw = ImageBasis->height;
        ImageBasis->height = ImageBasis->width;
        ImageBasis->width = _zw;

        _zw = ImageTMP->width;
        ImageTMP->width = ImageTMP->height;
        ImageTMP->height = _zw;
    }

    if ((initialrotate != 0) || initialflip)
    {
        if (use_antialiasing)
        {
            rt.ImageRotateAntiAliasing(initialrotate);
        }
        else
        {
            rt.ImageRotate(initialrotate);
        }

        if (SaveAllFiles)
        {
            AlignAndCutImage->ImageSaveToFile(FormatFileName("/sdcard/img_tmp/rot.jpg"));
        }
    }

    // no align algo if set to 3 = off //add disable aligment algo |01.2023
    if (References[0].alignment_algo != 3)
    {
        if (alg_algo_test)
        {
            if (!AlignAndCutImage->ImageAlignTest(&References[0], &References[1], use_antialiasing))
            {
                SaveReferenceAlignmentValues();
            }
        }
        else
        {
            if (!AlignAndCutImage->ImageAlign(&References[0], &References[1], use_antialiasing))
            {
                SaveReferenceAlignmentValues();
            }
        }
    } // no align

#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
    if (AlgROI)
    {
        // no align algo if set to 3 = off => no draw ref //add disable aligment algo |01.2023
        if (References[0].alignment_algo != 3)
        {
            DrawRef(ImageTMP);
        }

        flowctrl.DigitDrawROI(ImageTMP);
        flowctrl.AnalogDrawROI(ImageTMP);
        ImageTMP->writeToMemoryAsJPG((ImageData *)AlgROI, 90);
    }
#endif

    if (SaveAllFiles)
    {
        AlignAndCutImage->ImageSaveToFile(FormatFileName("/sdcard/img_tmp/alg.jpg"));
        ImageTMP->ImageSaveToFile(FormatFileName("/sdcard/img_tmp/alg_roi.jpg"));
    }

    // must be deleted to have memory space for loading tflite
    delete ImageTMP;
    ImageTMP = NULL;

    // no align algo if set to 3 = off => no draw ref //add disable aligment algo |01.2023
    if (References[0].alignment_algo != 3)
    {
        return LoadReferenceAlignmentValues();
    }

    return true;
}

void ClassFlowAlignment::SaveReferenceAlignmentValues()
{
    FILE *pFile = fopen(FileStoreRefAlignment.c_str(), "w");
    if (!pFile)
    {
        ESP_LOGE(TAG, "Cannot write file: %s", FileStoreRefAlignment.c_str());
        return;
    }
    flowctrl.sd_write_accesses++;

    std::string zwtime, zwvalue;

    if (strlen(zwtime.c_str()) == 0)
    {
        time_t rawtime;
        struct tm *timeinfo;
        char buffer[80];

        time(&rawtime);
        timeinfo = localtime(&rawtime);

        strftime(buffer, 80, "%Y-%m-%dT%H:%M:%S", timeinfo);
        zwtime = std::string(buffer);
    }

    fputs(zwtime.c_str(), pFile);
    fputs("\n", pFile);

    zwvalue = std::to_string(References[0].fastalg.x) + "\t" + std::to_string(References[0].fastalg.y);
    zwvalue = zwvalue + "\t" + std::to_string(References[0].fastalg.SAD) + "\t" + std::to_string(References[0].fastalg.min);
    zwvalue = zwvalue + "\t" + std::to_string(References[0].fastalg.max) + "\t" + std::to_string(References[0].fastalg.avg);
    fputs(zwvalue.c_str(), pFile);
    fputs("\n", pFile);

    zwvalue = std::to_string(References[1].fastalg.x) + "\t" + std::to_string(References[1].fastalg.y);
    zwvalue = zwvalue + "\t" + std::to_string(References[1].fastalg.SAD) + "\t" + std::to_string(References[1].fastalg.min);
    zwvalue = zwvalue + "\t" + std::to_string(References[1].fastalg.max) + "\t" + std::to_string(References[1].fastalg.avg);
    fputs(zwvalue.c_str(), pFile);
    fputs("\n", pFile);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
}

bool ClassFlowAlignment::LoadReferenceAlignmentValues(void)
{
    FILE *pFile = fopen(FileStoreRefAlignment.c_str(), "r");
    if (pFile == NULL)
    {
        return false;
    }
    flowctrl.sd_write_accesses++;

    char zw[1024];

    fgets(zw, 1024, pFile);
    ESP_LOGD(TAG, "%s", zw);

    fgets(zw, 1024, pFile);

    std::vector<string> splitted;
    splitted = SplitLine(std::string(zw), " \t");
    if (splitted.size() < 6)
    {
        fclose(pFile);
        flowctrl.sd_write_accesses--;
        return false;
    }

    References[0].fastalg.x = stoi(splitted[0]);
    References[0].fastalg.y = stoi(splitted[1]);
    References[0].fastalg.SAD = stof(splitted[2]);
    References[0].fastalg.min = stoi(splitted[3]);
    References[0].fastalg.max = stoi(splitted[4]);
    References[0].fastalg.avg = stof(splitted[5]);

    fgets(zw, 1024, pFile);
    splitted = SplitLine(std::string(zw));

    if (splitted.size() < 6)
    {
        fclose(pFile);
        flowctrl.sd_write_accesses--;
        return false;
    }

    References[1].fastalg.x = stoi(splitted[0]);
    References[1].fastalg.y = stoi(splitted[1]);
    References[1].fastalg.SAD = stof(splitted[2]);
    References[1].fastalg.min = stoi(splitted[3]);
    References[1].fastalg.max = stoi(splitted[4]);
    References[1].fastalg.avg = stof(splitted[5]);

    fclose(pFile);
    flowctrl.sd_write_accesses--;
    return true;
}

void ClassFlowAlignment::DrawRef(CImageBasis *_zw)
{
    if (_zw->ImageOkay())
    {
        _zw->drawRect(References[0].target_x, References[0].target_y, References[0].width, References[0].height, 255, 0, 0, 2);
        _zw->drawRect(References[1].target_x, References[1].target_y, References[1].width, References[1].height, 255, 0, 0, 2);
    }
}
