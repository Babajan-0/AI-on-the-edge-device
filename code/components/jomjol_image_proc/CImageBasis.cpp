#include "CImageBasis.h"
#include "Helper.h"
#include "psram.h"
#include "ClassLogFile.h"
#include "server_ota.h"

#include <esp_log.h>
#include "defines.h"

#include "esp_system.h"

#include <cstring>

#include <math.h>
#include <algorithm>

using namespace std;

static const char *TAG = "CImageBasis";

bool jpgFileTooLarge = false; // JPG creation verfication

// #define DEBUG_DETAIL_ON
// #define HEAP_FRAGMENTATION_CHECK_ON

////////////////////////////////////////////////////////////////////

struct SendJPGHTTP
{
    httpd_req_t *req;
    esp_err_t res;
    char buf[HTTP_BUFFER_SENT];
    int size = 0;
};

////////////////////////////////////////////////////////////////////

uint8_t *CImageBasis::RGBImageLock(const char *_name, int _waitmaxsec)
{
    if (islocked)
    {
        TickType_t xDelay;
        xDelay = 1000 / portTICK_PERIOD_MS;
        for (int i = 0; i <= _waitmaxsec; ++i)
        {
            vTaskDelay(xDelay);
            if (!islocked)
            {
                break;
            }
        }
    }

    if (islocked)
    {
        return NULL;
    }

    islocked = true;
    return rgb_image;
}

void CImageBasis::RGBImageRelease(const char *_name)
{
    islocked = false;
}

uint8_t *CImageBasis::RGBImageGet()
{
    return rgb_image;
}

bool CImageBasis::ImageOkay()
{
    return rgb_image != NULL;
}

////////////////////////////////////////////////////////////////////

CImageBasis::CImageBasis(string _name)
{
    name = _name;

    rgb_image = NULL;

    width = 0;
    height = 0;
    channels = 0;

    islocked = false;
    externalImage = false;
    loadedFromFile = false;
}

CImageBasis::CImageBasis(string _name, std::string _image)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. CImageBasis - start");
#endif

    name = _name;
    filename = _image;

    channels = 3;

    islocked = false;
    externalImage = false;
    loadedFromFile = true;

    if (file_size(_image.c_str()) == 0)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, _image + " is empty!");
        return;
    }

    RGBImageLock("1. CImageBasis");

    if (rgb_image != NULL)
    {
        stbi_image_free(rgb_image);
        rgb_image = NULL;
    }

    rgb_image = stbi_load(_image.c_str(), &width, &height, &bpp, channels);
    if (rgb_image == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "CImageBasis-image: Failed to load " + _image + "! Is it corrupted?");
        LogFile.WriteHeapInfo("CImageBasis-image");
        RGBImageRelease("1. CImageBasis");
        return;
    }

    RGBImageRelease("1. CImageBasis");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. CImageBasis - end");
#endif
}

CImageBasis::CImageBasis(string _name, CImageBasis *_copyfrom)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. CImageBasis - start");
#endif

    name = _name;

    width = _copyfrom->width;
    height = _copyfrom->height;
    channels = _copyfrom->channels;
    bpp = _copyfrom->bpp;

    islocked = false;
    externalImage = false;
    loadedFromFile = false;

    RGBImageLock("2. CImageBasis");

    size_t newMemSize = width * height * channels;

    if (name == "tmpImage")
    {
        rgb_image = (uint8_t *)psram_reserve_shared_tmp_image_memory();
    }
    else
    {
        rgb_image = (uint8_t *)malloc_psram_heap("CImageBasis->" + name, newMemSize, MALLOC_CAP_SPIRAM);
    }

    if (rgb_image == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "CImageBasis-Copyfrom: Can't allocate enough memory: " + std::to_string(newMemSize));
        LogFile.WriteHeapInfo("CImageBasis-Copyfrom");
        RGBImageRelease("2. CImageBasis");
        return;
    }

    mem_copy(rgb_image, _copyfrom->rgb_image, newMemSize);

    memsize = newMemSize;

    RGBImageRelease("2. CImageBasis");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. CImageBasis - end");
#endif
}

CImageBasis::CImageBasis(string _name, int _width, int _height, int _channels)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("3. CImageBasis - start");
#endif

    name = _name;

    width = _width;
    height = _height;
    channels = _channels;
    bpp = _channels;

    islocked = false;
    externalImage = false;
    loadedFromFile = false;

    RGBImageLock("3. CImageBasis");

    size_t newMemSize = width * height * channels;

    rgb_image = (uint8_t *)malloc_psram_heap("CImageBasis->" + name, newMemSize, MALLOC_CAP_SPIRAM);
    if (rgb_image == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "CImageBasis-width,height,ch: Can't allocate enough memory: " + std::to_string(newMemSize));
        LogFile.WriteHeapInfo("CImageBasis-width,height,ch");
        RGBImageRelease("3. CImageBasis");
        return;
    }

    memsize = newMemSize;

    RGBImageRelease("3. CImageBasis");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("3. CImageBasis - end");
#endif
}

CImageBasis::CImageBasis(string _name, uint8_t *_rgb_image, int _channels, int _width, int _height, int _bpp)
{
    name = _name;

    rgb_image = _rgb_image;

    width = _width;
    height = _height;
    channels = _channels;
    bpp = _bpp;

    islocked = false;
    externalImage = true;
    loadedFromFile = false;
}

CImageBasis::~CImageBasis()
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("~CImageBasis - start");
#endif

    RGBImageLock("~CImageBasis");

    if (!externalImage && rgb_image != nullptr)
    {
        // ---------------------------------------------------------------
        // Fall 1: temporäres Bild im Shared PSRAM ("tmpImage")
        // ---------------------------------------------------------------
        if (name == "tmpImage")
        {
            psram_free_shared_temp_image_memory();
        }
        // ---------------------------------------------------------------
        // Fall 2: Bild aus Datei geladen (stbi_load)
        // ---------------------------------------------------------------
        else if (loadedFromFile)
        {
            stbi_image_free(rgb_image);
        }
        // ---------------------------------------------------------------
        // Fall 3: Bild im normalen PSRAM (malloc_psram_heap)
        // ---------------------------------------------------------------
        else if (memsize > 0)
        {
            free_psram_heap("CImageBasis->" + name + " (" + std::to_string(memsize) + ")", rgb_image);
        }
        // ---------------------------------------------------------------
        // Sonst: kein Speicher zum Freigeben vorhanden
        // ---------------------------------------------------------------

        rgb_image = nullptr;
    }

    RGBImageRelease("~CImageBasis");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("~CImageBasis - end");
#endif
}

////////////////////////////////////////////////////////////////////

void writejpghelp(void *context, void *data, int size)
{
    ImageData *_ImageData = (ImageData *)context;

    uint8_t *void_start = _ImageData->data;
    uint8_t *data_start = (uint8_t *)data;

    if ((_ImageData->size < MAX_JPG_SIZE))
    {
        // Abort copy to prevent buffer overflow
        void_start += _ImageData->size;

        for (int i = 0; i < size; ++i)
        {
            *(void_start + i) = *(data_start + i);
        }

        _ImageData->size += size;
    }
    else
    {
        jpgFileTooLarge = true;
    }
}

ImageData *CImageBasis::writeToMemoryAsJPG(const int quality)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. writeToMemoryAsJPG - start");
#endif

    ImageData *_ImageData = new ImageData;

    RGBImageLock("writeToMemoryAsJPG");
    stbi_write_jpg_to_func(writejpghelp, _ImageData, width, height, channels, rgb_image, quality);
    RGBImageRelease("writeToMemoryAsJPG");

    if (jpgFileTooLarge)
    {
        jpgFileTooLarge = false;
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "writeToMemoryAsJPG: Creation aborted! JPG size > preallocated buffer: " + std::to_string(MAX_JPG_SIZE));
    }

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. writeToMemoryAsJPG - end");
#endif

    return _ImageData;
}

void CImageBasis::writeToMemoryAsJPG(ImageData *_Image_Data, const int quality)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. writeToMemoryAsJPG - start");
#endif

    ImageData *_ImageData = new ImageData;

    RGBImageLock("writeToMemoryAsJPG");
    stbi_write_jpg_to_func(writejpghelp, _ImageData, width, height, channels, rgb_image, quality);
    RGBImageRelease("writeToMemoryAsJPG");

    if (jpgFileTooLarge)
    {
        jpgFileTooLarge = false;
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "writeToMemoryAsJPG: Creation aborted! JPG size > preallocated buffer: " + std::to_string(MAX_JPG_SIZE));
    }
    mem_copy((uint8_t *)_Image_Data, (uint8_t *)_ImageData, sizeof(ImageData));

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. writeToMemoryAsJPG - end");
#endif

    delete _ImageData;
}

////////////////////////////////////////////////////////////////////

inline void writejpgtohttphelp(void *context, void *data, int size)
{
    SendJPGHTTP *_send = (SendJPGHTTP *)context;
    if ((_send->size + size) >= HTTP_BUFFER_SENT) // data no longer fits in buffer
    {
        if (httpd_resp_send_chunk(_send->req, _send->buf, _send->size) != ESP_OK)
        {
            ESP_LOGE(TAG, "File sending failed!");
            _send->res = ESP_FAIL;
        }
        _send->size = 0;
    }
    std::memcpy((void *)(&(_send->buf[0]) + _send->size), data, size);
    _send->size += size;
}

esp_err_t CImageBasis::SendJPGtoHTTP(httpd_req_t *_req, const int quality)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("SendJPGtoHTTP - start");
#endif

    SendJPGHTTP _send;
    _send.req = _req;
    _send.res = ESP_OK;
    _send.size = 0;

    RGBImageLock("SendJPGtoHTTP");

    stbi_write_jpg_to_func(writejpgtohttphelp, &_send, width, height, channels, rgb_image, quality);

    if (_send.size > 0)
    {
        if (httpd_resp_send_chunk(_req, (char *)_send.buf, _send.size) != ESP_OK) // still send the rest
        {
            ESP_LOGE(TAG, "File sending failed!");
            _send.res = ESP_FAIL;
        }
    }

    RGBImageRelease("SendJPGtoHTTP");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("SendJPGtoHTTP - end");
#endif

    return _send.res;
}

////////////////////////////////////////////////////////////////////

bool CImageBasis::ImageLoadFromMemory(uint8_t *_buffer, int len)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("LoadFromMemory - start");
#endif

    RGBImageLock("LoadFromMemory");

    // ---------------------------------------------------------------
    // Falls vorher schon ein Bild existiert, müssen wir es freigeben
    // ---------------------------------------------------------------
    if (rgb_image != nullptr)
    {
        if (loadedFromFile)
        {
            // Bild wurde von stbi_load oder stbi_load_from_memory geladen
            stbi_image_free(rgb_image);
        }
        else if (!externalImage && memsize > 0)
        {
            // Bild wurde im PSRAM allokiert
            free_psram_heap("CImageBasis->" + name + " (" + std::to_string(memsize) + ")", rgb_image);
        }
        rgb_image = nullptr;
    }

    // ---------------------------------------------------------------
    // Neues Bild aus Speicher laden
    // ---------------------------------------------------------------
    rgb_image = stbi_load_from_memory(_buffer, len, &width, &height, &channels, STBI_rgb);
    if (!rgb_image)
    {
        RGBImageRelease("LoadFromMemory");
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "stbi_load_from_memory failed");
        return false;
    }

    bpp = channels;
    loadedFromFile = true; // Wichtig: Jetzt weiß der Destruktor, dass er stbi_image_free benutzen muss
    externalImage = false; // Da Speicher intern von stbi_load kommt

    ESP_LOGD(TAG, "Image loaded from memory: %d, %d, %d", width, height, channels);

    if ((width * height * channels) == 0)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "Image with size 0 loaded!");
        LogFile.WriteHeapInfo("LoadFromMemory");
        RGBImageRelease("LoadFromMemory");
        return false;
    }

    RGBImageRelease("LoadFromMemory");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("LoadFromMemory - end");
#endif

    return true;
}

bool CImageBasis::CopyFromMemory(uint8_t *_source, int _size)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("CopyFromMemory - start");
#endif

    int gr = height * width * channels;
    if (gr != _size) // Size does not fit
    {
        ESP_LOGE(TAG, "Cannot copy image from memory - sizes do not match: should be %d, but is %d", _size, gr);
        return false;
    }

    RGBImageLock("CopyFromMemory");
    mem_copy(rgb_image, _source, _size);
    RGBImageRelease("CopyFromMemory");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("CopyFromMemory - end");
#endif

    return true;
}

////////////////////////////////////////////////////////////////////

void CImageBasis::CreateEmptyImage(int _width, int _height, int _channels)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("CreateEmptyImage - start");
#endif

    bpp = _channels;
    width = _width;
    height = _height;
    channels = _channels;

    RGBImageLock("CreateEmptyImage");

    size_t newMemSize = width * height * channels;

    rgb_image = (unsigned char *)malloc_psram_heap("CImageBasis->" + name, newMemSize, MALLOC_CAP_SPIRAM);
    if (rgb_image == NULL)
    {
        LogFile.WriteToFile(ESP_LOG_ERROR, TAG, "CreateEmptyImage: Can't allocate enough memory: " + std::to_string(newMemSize));
        LogFile.WriteHeapInfo("CreateEmptyImage");
        RGBImageRelease("CreateEmptyImage");
        return;
    }

    uint8_t *p_source;

    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y)
        {
            p_source = rgb_image + (channels * (y * width + x));

            for (int _channels = 0; _channels < channels; ++_channels)
            {
                p_source[_channels] = (uint8_t)0;
            }
        }
    }

    memsize = newMemSize;

    RGBImageRelease("CreateEmptyImage");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("CreateEmptyImage - end");
#endif
}

void CImageBasis::EmptyImage()
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("EmptyImage - start");
#endif

    uint8_t *p_source;

    RGBImageLock("EmptyImage");

    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y)
        {
            p_source = rgb_image + (channels * (y * width + x));

            for (int _channels = 0; _channels < channels; ++_channels)
            {
                p_source[_channels] = (uint8_t)0;
            }
        }
    }

    RGBImageRelease("EmptyImage");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("EmptyImage - end");
#endif
}

////////////////////////////////////////////////////////////////////

void CImageBasis::ImageSaveToFile(std::string _imageout)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("SaveToFile - start");
#endif

    string typ = getFileType(_imageout);

    if ((typ == "jpg") || (typ == "JPG")) // CAUTION PROBLEMATIC IN ESP32
    {
        RGBImageLock("SaveToFile");
        stbi_write_jpg(_imageout.c_str(), width, height, channels, rgb_image, 0);
        RGBImageRelease("SaveToFile");
    }

#ifndef STBI_ONLY_JPEG
    if ((typ == "bmp") || (typ == "BMP"))
    {
        RGBImageLock("SaveToFile");
        stbi_write_bmp(_imageout.c_str(), width, height, channels, rgb_image);
        RGBImageRelease("SaveToFile");
    }
#endif

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("SaveToFile - end");
#endif
}

////////////////////////////////////////////////////////////////////

uint8_t CImageBasis::GetPixelColor(int x, int y, int ch)
{
    if (!isInImage(x, y) || ch >= channels)
    {
        return 0;
    }

    return rgb_image[(y * width + x) * channels + ch];
}

void CImageBasis::setPixelColor(int x, int y, int r, int g, int b)
{
    if (!isInImage(x, y))
    {
        return;
    }

    uint8_t *p = rgb_image + (y * width + x) * channels;
    p[0] = r;

    if (channels > 2)
    {
        p[1] = g;
        p[2] = b;
    }
}

bool CImageBasis::isInImage(int x, int y)
{
    if ((x < 0) || (x > width - 1))
    {
        return false;
    }

    if ((y < 0) || (y > height - 1))
    {
        return false;
    }

    return true;
}

void CImageBasis::ImageResize(int _new_dx, int _new_dy)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. Resize - start");
#endif

    if (width == _new_dx && height == _new_dy)
    {
        return;
    }

    size_t newMemSize = _new_dx * _new_dy * channels;

    uint8_t *newImage = (uint8_t *)malloc_psram_heap("CImageBasis->" + name, newMemSize, MALLOC_CAP_SPIRAM);
    if (!newImage)
    {
        ESP_LOGE(TAG, "Resize failed: not enough PSRAM for %zu bytes", newMemSize);
        return;
    }

    RGBImageLock("1. Resize");

    stbir_resize_uint8(rgb_image, width, height, 0, newImage, _new_dx, _new_dy, 0, channels);

    if (!externalImage && rgb_image)
    {
        free_psram_heap("CImageBasis->" + name + " (" + to_string(newMemSize) + ")", rgb_image);
    }

    rgb_image = newImage;
    width = _new_dx;
    height = _new_dy;
    memsize = newMemSize;

    RGBImageRelease("1. Resize");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("1. Resize - end");
#endif
}

void CImageBasis::ImageResize(int _new_dx, int _new_dy, CImageBasis *_target)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. Resize - start");
#endif

    if (_target->width != _new_dx || _target->height != _new_dy || _target->channels != channels)
    {
        ESP_LOGE(TAG, "Resize - Target image size mismatch!");
        return;
    }

    RGBImageLock("2. Resize");
    stbir_resize_uint8(rgb_image, width, height, 0, _target->rgb_image, _new_dx, _new_dy, 0, channels);
    RGBImageRelease("2. Resize");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("2. Resize - end");
#endif
}

void CImageBasis::Negative(void)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("Negative - start");
#endif

    RGBImageLock("Negative");

    for (int i = 0; i < width * height * channels; i += channels)
    {
        for (int c = 0; c < channels; c++)
        {
            rgb_image[i + c] = 255 - rgb_image[i + c];
        }
    }

    RGBImageRelease("Negative");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("Negative - end");
#endif
}

// input range [-100..100]
void CImageBasis::Contrast(float _contrast)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("Contrast - start");
#endif

    float factor = (_contrast / 100.0f) + 1.0f; // convert to decimal & shift range [0..2]
    float intercept = 128.0f * (1.0f - factor);

    RGBImageLock("Contrast");

    uint8_t *p = rgb_image;
    uint8_t *end = rgb_image + width * height * channels;

    while (p < end)
    {
        int val = int(*p * factor + intercept);
        *p = (uint8_t)std::min(255, std::max(0, val));
        ++p;
    }

    RGBImageRelease("Contrast");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("Contrast - end");
#endif
}

// --- Erweiterte Bildvorbereitung für helle Bilder ---
// _gamma < 1 dunkelt helle Bereiche ab (z.B. 0.8)
// _contrast in [-20..0] reduziert leichte Überbelichtung (z.B. -10)
// _applyMedian true → leichter 3x3 Medianfilter
void CImageBasis::PrepareBrightImageEnhanced(float _gamma, float _contrast, bool _applyMedian)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("PrepareBrightImageEnhanced() - start");
#endif

    RGBImageLock("PrepareBrightImageEnhanced");

    // --- 1. Gamma & Kontrast vorberechnen ---
    float invGamma = 1.0f / _gamma;
    float factor = (_contrast / 100.0f) + 1.0f;
    float intercept = 128.0f * (1.0f - factor);

    // --- 2. Pixelwerte korrigieren (Gamma + Kontrast) ---
    for (int i = 0; i < width * height * channels; ++i)
    {
        float val = rgb_image[i] / 255.0f;
        val = powf(val, invGamma);
        int tmp = int(val * 255.0f * factor + intercept);
        rgb_image[i] = (uint8_t)std::clamp(tmp, 0, 255);
    }

    // --- 3. Histogrammstreckung / Light Stretching ---
    uint8_t minVal = 255, maxVal = 0;
    for (int i = 0; i < width * height * channels; ++i)
    {
        minVal = std::min(minVal, rgb_image[i]);
        maxVal = std::max(maxVal, rgb_image[i]);
    }

    if (maxVal > minVal)
    {
        float scale = 255.0f / (maxVal - minVal);
        for (int i = 0; i < width * height * channels; ++i)
        {
            int tmp = int((rgb_image[i] - minVal) * scale);
            rgb_image[i] = (uint8_t)std::clamp(tmp, 0, 255);
        }
    }

    // --- 4. Optional: leichter 3x3 Medianfilter für Rauschen ---
    if (_applyMedian && width > 2 && height > 2)
    {
        std::vector<uint8_t> temp(rgb_image, rgb_image + width * height * channels);
        for (int y = 1; y < height - 1; ++y)
        {
            for (int x = 1; x < width - 1; ++x)
            {
                for (int c = 0; c < channels; ++c)
                {
                    uint8_t window[9] = {
                        temp[((y - 1) * width + (x - 1)) * channels + c],
                        temp[((y - 1) * width + x) * channels + c],
                        temp[((y - 1) * width + (x + 1)) * channels + c],
                        temp[(y * width + (x - 1)) * channels + c],
                        temp[(y * width + x) * channels + c],
                        temp[(y * width + (x + 1)) * channels + c],
                        temp[((y + 1) * width + (x - 1)) * channels + c],
                        temp[((y + 1) * width + x) * channels + c],
                        temp[((y + 1) * width + (x + 1)) * channels + c]};
                    std::sort(window, window + 9);
                    rgb_image[(y * width + x) * channels + c] = window[4]; // Median
                }
            }
        }
    }

    RGBImageRelease("PrepareBrightImageEnhanced");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("PrepareBrightImageEnhanced() - end");
#endif
}

void CImageBasis::crop_image(unsigned short cropLeft, unsigned short cropRight, unsigned short cropTop, unsigned short cropBottom)
{
#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("crop_image - start");
#endif

    int newWidth = width - cropLeft - cropRight;
    int newHeight = height - cropTop - cropBottom;

    RGBImageLock("crop_image");

    uint8_t *pSrc = rgb_image + (cropTop * width + cropLeft) * channels;
    for (int y = 0; y < newHeight; ++y)
    {
        memmove(rgb_image + y * newWidth * channels, pSrc + y * width * channels, newWidth * channels);
    }

    width = newWidth;
    height = newHeight;

    RGBImageRelease("crop_image");

#ifdef HEAP_FRAGMENTATION_CHECK_ON
    heap_fragmentation_check("crop_image - end");
#endif
}

void CImageBasis::drawLine(int x1, int y1, int x2, int y2, int r, int g, int b, int thickness)
{
    RGBImageLock("drawLine");

    thickness = (thickness - 1) / 2;
    int dx = abs(x2 - x1), dy = abs(y2 - y1);
    int sx = x1 < x2 ? 1 : -1, sy = y1 < y2 ? 1 : -1;
    int err = dx - dy, e2;

    while (true)
    {
        for (int tx = -thickness; tx <= thickness; ++tx)
        {
            for (int ty = -thickness; ty <= thickness; ++ty)
            {
                if (isInImage(x1 + tx, y1 + ty))
                {
                    setPixelColor(x1 + tx, y1 + ty, r, g, b);
                }
            }
        }

        if (x1 == x2 && y1 == y2)
        {
            break;
        }

        e2 = 2 * err;

        if (e2 > -dy)
        {
            err -= dy;
            x1 += sx;
        }

        if (e2 < dx)
        {
            err += dx;
            y1 += sy;
        }
    }

    RGBImageRelease("drawLine");
}

void CImageBasis::drawRect(int x, int y, int dx, int dy, int r, int g, int b, int thickness)
{
    // Nutzt drawLine für die vier Kanten
    for (int t = 0; t < thickness; ++t)
    {
        drawLine(x - t, y - t, x + dx + t, y - t, r, g, b);
        drawLine(x - t, y + dy + t, x + dx + t, y + dy + t, r, g, b);
        drawLine(x - t, y - t, x - t, y + dy + t, r, g, b);
        drawLine(x + dx + t, y - t, x + dx + t, y + dy + t, r, g, b);
    }
}

void CImageBasis::drawCircle(int cx, int cy, int rad, int r, int g, int b, int thickness)
{
    drawEllipse(cx, cy, rad, rad, r, g, b, thickness);
}

void CImageBasis::drawEllipse(int cx, int cy, int radx, int rady, int r, int g, int b, int thickness)
{
    RGBImageLock("drawEllipse");

    int steps = int(2 * M_PI * std::max(radx, rady));
    for (int t = 0; t < thickness; ++t)
    {
        for (int i = 0; i <= steps; ++i)
        {
            float a = 2 * M_PI * i / steps;
            int x = int(cos(a) * (radx + t) + cx);
            int y = int(sin(a) * (rady + t) + cy);
            if (isInImage(x, y))
            {
                setPixelColor(x, y, r, g, b);
            }
        }
    }

    RGBImageRelease("drawEllipse");
}
