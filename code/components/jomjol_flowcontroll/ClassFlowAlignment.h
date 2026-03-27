#pragma once

#ifndef CLASSFLOWALIGNMENT_H
#define CLASSFLOWALIGNMENT_H

#include "ClassFlow.h"
#include "Helper.h"
#include "CAlignAndCutImage.h"
#include "CFindTemplate.h"

#include <string>

class ClassFlowAlignment : public ClassFlow
{
protected:
    CAlignAndCutImage *AlignAndCutImage;

    RefInfo References[2];
    int anz_ref = 0;

    float initialrotate = 0.0f;
    bool initialflip = false;
    bool use_antialiasing = true;

    bool SaveAllFiles = false;
    std::string namerawimage = "/sdcard/img_tmp/raw.jpg";
    std::string FileStoreRefAlignment = "/sdcard/config/align.txt";

    float SAD_criteria = 0.05;

    void SetInitialParameter(void);
    bool LoadReferenceAlignmentValues(void);
    void SaveReferenceAlignmentValues(void);

public:
    CImageBasis *ImageBasis, *ImageTMP;
#ifdef ALGROI_LOAD_FROM_MEM_AS_JPG
    ImageData *AlgROI;
#endif

    ClassFlowAlignment(std::vector<ClassFlow *> *lfc);

    CAlignAndCutImage *GetAlignAndCutImage() { return AlignAndCutImage; };

    void DrawRef(CImageBasis *_zw);

    bool ReadParameter(FILE *pfile, string &aktparamgraph);
    bool doFlow(string time);
    string getHTMLSingleStep(string host);

    string name() { return "ClassFlowAlignment"; };
};

#endif // CLASSFLOWALIGNMENT_H
