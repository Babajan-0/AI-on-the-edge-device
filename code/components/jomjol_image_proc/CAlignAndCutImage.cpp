#include "CAlignAndCutImage.h"
#include "CRotateImage.h"
#include "ClassLogFile.h"

#include <math.h>
#include <algorithm>
#include <esp_log.h>
#include "psram.h"
#include "Helper.h"

#include "../../include/defines.h"

static const char *TAG = "c_align_and_cut_image";

CAlignAndCutImage::CAlignAndCutImage(std::string _name, CImageBasis *_org, CImageBasis *_temp) : CImageBasis(_name)
{
    name = _name;
    rgb_image = _org->rgb_image;
    channels = _org->channels;
    width = _org->width;
    height = _org->height;
    bpp = _org->bpp;
    externalImage = true;
    islocked = false;
    ImageTMP = _temp;
}

bool CAlignAndCutImage::ImageAlign(RefInfo *_temp1, RefInfo *_temp2, bool _antiAlias)
{
    CFindTemplate *temp_template = new CFindTemplate("align", rgb_image, channels, width, height, bpp);

    int r0_x = _temp1->target_x;
    int r0_y = _temp1->target_y;

    ESP_LOGD(TAG, "Before ft->FindTemplate(_temp1); %s", _temp1->image_file.c_str());
    bool isSimilar1 = temp_template->FindTemplate(_temp1);

    _temp1->width = temp_template->tpl_width;
    _temp1->height = temp_template->tpl_height;

    int r1_x = _temp2->target_x;
    int r1_y = _temp2->target_y;

    ESP_LOGD(TAG, "Before ft->FindTemplate(_temp2); %s", _temp2->image_file.c_str());
    bool isSimilar2 = temp_template->FindTemplate(_temp2);

    _temp2->width = temp_template->tpl_width;
    _temp2->height = temp_template->tpl_height;

    delete temp_template;

    int dx = _temp1->target_x - _temp1->found_x;
    int dy = _temp1->target_y - _temp1->found_y;

    r0_x += dx;
    r0_y += dy;

    r1_x += dx;
    r1_y += dy;

    float w_org = fast_atan2(_temp2->found_y - _temp1->found_y, _temp2->found_x - _temp1->found_x);
    float w_ist = fast_atan2(r1_y - r0_y, r1_x - r0_x);

    float d_winkel = (w_ist - w_org) * 180 / M_PI;

    CRotateImage rt("Align", this, ImageTMP);
    rt.ImageTransform(d_winkel, _temp1->target_x, _temp1->target_y, dx, dy, _antiAlias);

    ESP_LOGD(TAG, "Alignment: dx %d - dy %d - rot %f", dx, dy, d_winkel);

    return (isSimilar1 && isSimilar2);
}

void CAlignAndCutImage::ImageCutAndSave(std::string _template1, int x1, int y1, int dx, int dy)
{
    int x2 = x1 + dx;
    int y2 = y1 + dy;
    x2 = std::min(x2, width - 1);
    y2 = std::min(y2, height - 1);

    dx = x2 - x1;
    dy = y2 - y1;

    size_t memsize = dx * dy * channels;
    uint8_t *odata = (uint8_t *)malloc_psram_heap("CAlignAndCutImage->" + name, memsize, MALLOC_CAP_SPIRAM);

    uint8_t *p_target;
    uint8_t *p_source;

    RGBImageLock("1. CutAndSave");

    for (int x = x1; x < x2; ++x)
    {
        for (int y = y1; y < y2; ++y)
        {
            p_target = odata + (channels * ((y - y1) * dx + (x - x1)));
            p_source = rgb_image + (channels * (y * width + x));

            for (int _channels = 0; _channels < channels; ++_channels)
            {
                p_target[_channels] = p_source[_channels];
            }
        }
    }

#ifdef STBI_ONLY_JPEG
    stbi_write_jpg(_template1.c_str(), dx, dy, channels, odata, 100);
#else
    stbi_write_bmp(_template1.c_str(), dx, dy, channels, odata);
#endif

    RGBImageRelease("1. CutAndSave");

    stbi_image_free(odata);
}

void CAlignAndCutImage::ImageCutAndSave(int x1, int y1, int dx, int dy, CImageBasis *_target)
{
    int x2 = x1 + dx;
    int y2 = y1 + dy;
    x2 = std::min(x2, width - 1);
    y2 = std::min(y2, height - 1);

    dx = x2 - x1;
    dy = y2 - y1;

    if ((_target->height != dy) || (_target->width != dx) || (_target->channels != channels))
    {
        ESP_LOGD(TAG, "CAlignAndCutImage::CutAndSave - Image size does not match!");
        return;
    }

    uint8_t *odata = _target->RGBImageLock("2. CutAndSave");
    RGBImageLock("2. CutAndSave");

    uint8_t *p_target;
    uint8_t *p_source;

    for (int x = x1; x < x2; ++x)
    {
        for (int y = y1; y < y2; ++y)
        {
            p_target = odata + (channels * ((y - y1) * dx + (x - x1)));
            p_source = rgb_image + (channels * (y * width + x));

            for (int _channels = 0; _channels < channels; ++_channels)
            {
                p_target[_channels] = p_source[_channels];
            }
        }
    }

    RGBImageRelease("2. CutAndSave");
    _target->RGBImageRelease("2. CutAndSave");
}

CImageBasis *CAlignAndCutImage::ImageCutAndSave(int x1, int y1, int dx, int dy)
{
    int x2 = x1 + dx;
    int y2 = y1 + dy;
    x2 = std::min(x2, width - 1);
    y2 = std::min(y2, height - 1);

    dx = x2 - x1;
    dy = y2 - y1;

    size_t memsize = dx * dy * channels;
    uint8_t *odata = (uint8_t *)malloc_psram_heap("CAlignAndCutImage->" + name, memsize, MALLOC_CAP_SPIRAM);

    uint8_t *p_target;
    uint8_t *p_source;

    RGBImageLock("3. CutAndSave");

    for (int x = x1; x < x2; ++x)
    {
        for (int y = y1; y < y2; ++y)
        {
            p_target = odata + (channels * ((y - y1) * dx + (x - x1)));
            p_source = rgb_image + (channels * (y * width + x));

            for (int _channels = 0; _channels < channels; ++_channels)
            {
                p_target[_channels] = p_source[_channels];
            }
        }
    }

    CImageBasis *rs = new CImageBasis("CutAndSave", odata, channels, dx, dy, bpp);

    RGBImageRelease("3. CutAndSave");

    rs->SetIndepended();
    return rs;
}
