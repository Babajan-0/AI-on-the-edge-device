#include "CFindTemplate.h"

#include "ClassLogFile.h"
#include "Helper.h"
#include "defines.h"

#include <esp_log.h>

static const char *TAG = "CFindTemplate";

// #define DEBUG_DETAIL_ON

bool CFindTemplate::FindTemplate(RefInfo *_ref)
{
    if (file_size(_ref->image_file.c_str()) == 0)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, _ref->image_file + " is empty!");
        return false;
    }

    uint8_t *rgb_template = stbi_load(_ref->image_file.c_str(), &tpl_width, &tpl_height, &tpl_bpp, channels);
    if (rgb_template == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to load " + _ref->image_file + "! Is it corrupted?");
        return false;
    }

    //    ESP_LOGD(TAG, "FindTemplate 01");

    int ow, ow_start, ow_stop;
    int oh, oh_start, oh_stop;

    if (_ref->search_x == 0)
    {
        _ref->search_x = width;
        _ref->found_x = 0;
    }

    if (_ref->search_y == 0)
    {
        _ref->search_y = height;
        _ref->found_y = 0;
    }

    ow_start = _ref->target_x - _ref->search_x;
    ow_start = std::max(ow_start, 0);
    ow_stop = _ref->target_x + _ref->search_x;
    if ((ow_stop + tpl_width) > width)
    {
        ow_stop = width - tpl_width;
    }
    ow = ow_stop - ow_start + 1;

    oh_start = _ref->target_y - _ref->search_y;
    oh_start = std::max(oh_start, 0);
    oh_stop = _ref->target_y + _ref->search_y;
    if ((oh_stop + tpl_height) > height)
    {
        oh_stop = height - tpl_height;
    }
    oh = oh_stop - oh_start + 1;

    float avg, SAD;
    int min, max;
    bool isSimilar = false;

    //    ESP_LOGD(TAG, "FindTemplate 02");

    RGBImageLock("FindTemplate");

    if ((_ref->alignment_algo == 2) && (_ref->fastalg.x > -1) && (_ref->fastalg.y > -1))
    {
        isSimilar = CalculateSimularities(rgb_template, _ref->fastalg.x, _ref->fastalg.y, ow, oh, min, avg, max, SAD, _ref->fastalg.SAD, _ref->fastalg.SAD_criteria);
    }

    //    ESP_LOGD(TAG, "FindTemplate 03");

    if (isSimilar)
    {
#ifdef DEBUG_DETAIL_ON
        LogFile.WriteToFile(ESP_LOG_INFO, TAG, "Use FastAlignment sucessfull");
#endif
        _ref->found_x = _ref->fastalg.x;
        _ref->found_y = _ref->fastalg.y;

        RGBImageRelease("FindTemplate");
        stbi_image_free(rgb_template);

        return true;
    }

    //    ESP_LOGD(TAG, "FindTemplate 04");

    double aktSAD;
    double minSAD = pow(tpl_width * tpl_height * 255, 2);

    //    ESP_LOGD(TAG, "FindTemplate 05");
    int xouter, youter, tpl_x, tpl_y, _ch;
    int _anzchannels = channels;
    if (_ref->alignment_algo == 0)
    {
        // 0 = "Default" (nur R-Kanal)
        _anzchannels = 1;
    }

    for (xouter = ow_start; xouter <= ow_stop; xouter++)
    {
        for (youter = oh_start; youter <= oh_stop; ++youter)
        {
            aktSAD = 0;
            for (tpl_x = 0; tpl_x < tpl_width; tpl_x++)
            {
                for (tpl_y = 0; tpl_y < tpl_height; tpl_y++)
                {
                    uint8_t *p_org = rgb_image + (channels * ((youter + tpl_y) * width + (xouter + tpl_x)));
                    uint8_t *p_tpl = rgb_template + (channels * (tpl_y * tpl_width + tpl_x));
                    for (_ch = 0; _ch < _anzchannels; ++_ch)
                    {
                        aktSAD += pow(p_tpl[_ch] - p_org[_ch], 2);
                    }
                }
            }
            if (aktSAD < minSAD)
            {
                minSAD = aktSAD;
                _ref->found_x = xouter;
                _ref->found_y = youter;
            }
        }
    }

    //    ESP_LOGD(TAG, "FindTemplate 06");

    if (_ref->alignment_algo == 2)
    {
        CalculateSimularities(rgb_template, _ref->found_x, _ref->found_y, ow, oh, min, avg, max, SAD, _ref->fastalg.SAD, _ref->fastalg.SAD_criteria);
    }

    //    ESP_LOGD(TAG, "FindTemplate 07");

    _ref->fastalg.x = _ref->found_x;
    _ref->fastalg.y = _ref->found_y;
    _ref->fastalg.min = min;
    _ref->fastalg.avg = avg;
    _ref->fastalg.max = max;
    _ref->fastalg.SAD = SAD;

    RGBImageRelease("FindTemplate");
    stbi_image_free(rgb_template);

    //    ESP_LOGD(TAG, "FindTemplate 08");

    return false;
}

bool CFindTemplate::FindTemplateTest(RefInfo *_ref)
{
    // heap_fragmentation_check("FindTemplateTest() - start");

    if (file_size(_ref->image_file.c_str()) == 0)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, _ref->image_file + " is empty!");
        return false;
    }

    uint8_t *rgb_template = stbi_load(_ref->image_file.c_str(), &tpl_width, &tpl_height, &tpl_bpp, channels);
    if (!rgb_template)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Failed to load " + _ref->image_file + "!");
        return false;
    }

    if (_ref->search_x == 0)
    {
        _ref->search_x = width;
        _ref->found_x = 0;
    }

    if (_ref->search_y == 0)
    {
        _ref->search_y = height;
        _ref->found_y = 0;
    }

    int ow_start = std::max(_ref->target_x - _ref->search_x, 0);
    int ow_stop = std::min(_ref->target_x + _ref->search_x, width - tpl_width);

    int oh_start = std::max(_ref->target_y - _ref->search_y, 0);
    int oh_stop = std::min(_ref->target_y + _ref->search_y, height - tpl_height);

    float avg, SAD;
    int min, max;

    // --- FAST-Check ---
    if ((_ref->alignment_algo == 2) && _ref->fastalg.valid)
    {
        bool isSimilar1 = CalculateSimularitiesTest(rgb_template, _ref->fastalg.x, _ref->fastalg.y, ow_stop - ow_start, oh_stop - oh_start, min, avg, max, SAD, _ref->fastalg.SAD, _ref->fastalg.SAD_criteria);
        if (isSimilar1)
        {
            _ref->found_x = _ref->fastalg.x;
            _ref->found_y = _ref->fastalg.y;

            _ref->fastalg.min = min;
            _ref->fastalg.max = max;

            _ref->fastalg.avg = avg;
            _ref->fastalg.SAD = SAD;

            stbi_image_free(rgb_template);
            return true;
        }
    }

    RGBImageLock("FindTemplateTest");

    const int img_stride = width * channels;
    const int tpl_stride = tpl_width * channels;

    int used_channels = (_ref->alignment_algo == 0) ? 1 : channels;

    uint64_t minSAD = UINT64_MAX;

    // --- Vollsuche mit Pointer-Arithmetik und Early Exit ---
    for (int y = oh_start; y <= oh_stop; ++y)
    {
        for (int x = ow_start; x <= ow_stop; ++x)
        {
            uint64_t aktSAD = 0;
            bool earlyExit = false;

            for (int ty = 0; ty < tpl_height; ++ty)
            {
                uint8_t *p_org = rgb_image + (y + ty) * img_stride + x * channels;
                uint8_t *p_tpl = rgb_template + ty * tpl_stride;

                for (int tx = 0; tx < tpl_width; ++tx)
                {
                    // --- Pixelvergleich ---
                    if (used_channels == 1)
                    {
                        int dif0 = p_tpl[0] - p_org[0];
                        aktSAD += dif0 * dif0;
                    }
                    else
                    {
                        int dif0 = p_tpl[0] - p_org[0];
                        int dif1 = p_tpl[1] - p_org[1];
                        int dif2 = p_tpl[2] - p_org[2];
                        aktSAD += dif0 * dif0 + dif1 * dif1 + dif2 * dif2;
                    }

                    p_org += channels;
                    p_tpl += channels;

                    // --- Early Exit ---
                    if (aktSAD > minSAD)
                    {
                        earlyExit = true;
                        break;
                    }
                }

                if (earlyExit)
                {
                    break;
                }
            }

            if (!earlyExit && aktSAD < minSAD)
            {
                minSAD = aktSAD;
                _ref->found_x = x;
                _ref->found_y = y;
            }
        }
    }

    // --- Feinprüfung mit CalculateSimularities ---
    bool isSimilar2 = CalculateSimularitiesTest(rgb_template, _ref->found_x, _ref->found_y, ow_stop - ow_start, oh_stop - oh_start, min, avg, max, SAD, _ref->fastalg.SAD, _ref->fastalg.SAD_criteria);
    if (isSimilar2)
    {
        _ref->fastalg.x = _ref->found_x;
        _ref->fastalg.y = _ref->found_y;

        _ref->fastalg.min = min;
        _ref->fastalg.max = max;

        _ref->fastalg.avg = avg;
        _ref->fastalg.SAD = SAD;

        _ref->fastalg.valid = true;

        RGBImageRelease("FindTemplateTest");
        stbi_image_free(rgb_template);
        return true;
    }

    RGBImageRelease("FindTemplateTest");
    stbi_image_free(rgb_template);

    // heap_fragmentation_check("FindTemplateTest() - start");

    return false;
}

bool CFindTemplate::CalculateSimularities(uint8_t *_rgb_tmpl, int _startx, int _starty, int _sizex, int _sizey, int &min, float &avg, int &max, float &SAD, float _SADold, float _SADcrit)
{
    int dif;
    int minDif = 255;
    int maxDif = -255;
    double avgDifSum = 0;
    long int anz = 0;
    double aktSAD = 0;

    int xouter, youter, _ch;

    for (xouter = 0; xouter <= _sizex; xouter++)
    {
        for (youter = 0; youter <= _sizey; ++youter)
        {
            uint8_t *p_org = rgb_image + (channels * ((youter + _starty) * width + (xouter + _startx)));
            uint8_t *p_tpl = _rgb_tmpl + (channels * (youter * tpl_width + xouter));
            for (_ch = 0; _ch < channels; ++_ch)
            {
                dif = p_tpl[_ch] - p_org[_ch];
                aktSAD += pow(p_tpl[_ch] - p_org[_ch], 2);
                if (dif < minDif)
                {
                    minDif = dif;
                }
                if (dif > maxDif)
                {
                    maxDif = dif;
                }
                avgDifSum += dif;
                anz++;
            }
        }
    }

    avg = avgDifSum / anz;
    min = minDif;
    max = maxDif;
    SAD = sqrt(aktSAD) / anz;

    float _SADdif = abs(SAD - _SADold);

    ESP_LOGD(TAG, "Anzahl %ld, avgDifSum %fd, avg %f, SAD_neu: %fd, _SAD_old: %f, _SAD_crit:%f", anz, avgDifSum, avg, SAD, _SADold, _SADdif);

    if (_SADdif <= _SADcrit)
    {
        return true;
    }

    return false;
}

bool CFindTemplate::CalculateSimularitiesTest(uint8_t *_rgb_tmpl, int _startx, int _starty, int _sizex, int _sizey, int &min, float &avg, int &max, float &SAD, float _SADold, float _SADcrit)
{
    // heap_fragmentation_check("CalculateSimularitiesTest() - start");

    int minDif = 255;
    int maxDif = -255;

    float avgDifSum = 0.0f;
    float aktSAD = 0.0f;

    const int img_stride = width * channels;
    const int tpl_stride = tpl_width * channels;

    const int pixelCount = (_sizex + 1) * (_sizey + 1) * channels;

    for (int y = 0; y <= _sizey; ++y)
    {
        uint8_t *p_org = rgb_image + ((_starty + y) * img_stride) + (_startx * channels);
        uint8_t *p_tpl = _rgb_tmpl + (y * tpl_stride);

        for (int x = 0; x <= _sizex; ++x)
        {
            for (int ch = 0; ch < channels; ++ch)
            {
                int dif = *p_tpl++ - *p_org++;

                aktSAD += dif * dif;

                if (dif < minDif)
                {
                    minDif = dif;
                }
                if (dif > maxDif)
                {
                    maxDif = dif;
                }

                avgDifSum += dif;
            }
        }
    }

    avg = avgDifSum / pixelCount;
    min = minDif;
    max = maxDif;
    SAD = sqrtf(aktSAD) / pixelCount;

    float SADdif = fabsf(SAD - _SADold);

    // heap_fragmentation_check("CalculateSimularitiesTest() - end");

    return (SADdif <= _SADcrit);
}
