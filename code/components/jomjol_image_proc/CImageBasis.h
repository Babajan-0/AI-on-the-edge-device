#pragma once

#ifndef CIMAGEBASIS_H
#define CIMAGEBASIS_H

#include <stdint.h>
#include <string>
#include <esp_http_server.h>

#include "defines.h"

#include <math.h>

#include "../stb/stb_image.h"
#include "../stb/stb_image_write.h"
#include "../stb/stb_image_resize.h"
// #include "../stb/deprecated/stb_image_resize.h" // is needed for newer versions

#include "esp_heap_caps.h"

struct ImageData
{
    uint8_t data[MAX_JPG_SIZE];
    size_t size = 0;
};

class CImageBasis
{
protected:
    bool islocked;
    bool externalImage;
    bool loadedFromFile;
    std::string filename;
    std::string name; // Just used for diagnostics
    size_t memsize = 0;

    bool isInImage(int x, int y);
    void setPixelColor(int x, int y, int r, int g, int b);

public:
    uint8_t *rgb_image = NULL;
    int width, height, channels, bpp;

    uint8_t *RGBImageLock(const char *_name, int _waitmaxsec = 2);
    void RGBImageRelease(const char *_name);
    uint8_t *RGBImageGet();

    int getWidth() { return this->width; };
    int getHeight() { return this->height; };
    int getChannels() { return this->channels; };
    void drawRect(int x, int y, int dx, int dy, int r = 255, int g = 255, int b = 255, int thickness = 1);
    void drawLine(int x1, int y1, int x2, int y2, int r, int g, int b, int thickness = 1);
    void drawCircle(int x1, int y1, int rad, int r, int g, int b, int thickness = 1);
    void drawEllipse(int x1, int y1, int radx, int rady, int r, int g, int b, int thickness = 1);

    uint8_t GetPixelColor(int x, int y, int ch);
    void Negative(void);
    void Contrast(float _contrast);
    void PrepareBrightImageEnhanced(float _gamma, float _contrast, bool _applyMedian);

    bool ImageOkay();
    bool CopyFromMemory(uint8_t *_source, int _size);

    void SetIndepended() { externalImage = false; };

    void CreateEmptyImage(int _width, int _height, int _channels);
    void EmptyImage();

    CImageBasis(std::string name);
    CImageBasis(std::string name, std::string _image);
    CImageBasis(std::string name, uint8_t *_rgb_image, int _channels, int _width, int _height, int _bpp);
    CImageBasis(std::string name, int _width, int _height, int _channels);
    CImageBasis(std::string name, CImageBasis *_copyfrom);

    void ImageResize(int _new_dx, int _new_dy);
    void ImageResize(int _new_dx, int _new_dy, CImageBasis *_target);
    void crop_image(unsigned short cropLeft, unsigned short cropRight, unsigned short cropTop, unsigned short cropBottom);

    bool ImageLoadFromMemory(uint8_t *_buffer, int len);

    ImageData *writeToMemoryAsJPG(const int quality = 90);
    void writeToMemoryAsJPG(ImageData *_Image_Data, const int quality = 90);

    esp_err_t SendJPGtoHTTP(httpd_req_t *req, const int quality = 90);

    ~CImageBasis();

    void ImageSaveToFile(std::string _imageout);
};

#endif // CIMAGEBASIS_H
