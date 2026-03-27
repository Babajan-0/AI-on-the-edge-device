#pragma once

#ifndef CFINDTEMPLATE_H
#define CFINDTEMPLATE_H

#include "CImageBasis.h"

struct FastAlgCache
{
    int x = -1;
    int y = -1;
    float angle = 0.0f;

    int min = -256;
    int max = -1;
    float avg = -1.0f;

    float SAD = -1.0f;
    float SAD_criteria = -1.0f;

    bool valid = false;
};

struct RefInfo
{
    std::string image_file;

    int target_x = 0;
    int target_y = 0;
    int width = 0;
    int height = 0;

    int search_x = 0;
    int search_y = 0;
    float search_a = 15.0f;

    int found_x = -1;
    int found_y = -1;
    float found_a = 0.0f;

    FastAlgCache fastalg;

    float tolerance_factor = 1.15f;

    int alignment_algo = 0; // 0 = "Default" (nur R-Kanal), 1 = "HighAccuracy" (RGB-Kanal), 2 = "Fast" (1.x RGB, dann isSimilar)
};

class CFindTemplate : public CImageBasis
{
public:
    int tpl_width, tpl_height, tpl_bpp;
    CFindTemplate(std::string name, uint8_t *_rgb_image, int _channels, int _width, int _height, int _bpp) : CImageBasis(name, _rgb_image, _channels, _width, _height, _bpp) {};

    bool FindTemplate(RefInfo *_ref);
    bool FindTemplateTest(RefInfo *_ref);

    bool CalculateSimularities(uint8_t *_rgb_tmpl, int _startx, int _starty, int _sizex, int _sizey, int &min, float &avg, int &max, float &SAD, float _SADold, float _SADcrit);
    bool CalculateSimularitiesTest(uint8_t *_rgb_tmpl, int _startx, int _starty, int _sizex, int _sizey, int &min, float &avg, int &max, float &SAD, float _SADold, float _SADcrit);
};

#endif // CFINDTEMPLATE_H