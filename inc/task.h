#pragma once
 
#include "png.h"
#include <iostream>
#include <vector>
#include <cstdint>
#include <threadpool.h>

struct ImageRGB {
    int width, height;
    unsigned int row_width;
    std::vector<unsigned char> pixels; // RGBA
};

struct PixelYUV {
    unsigned char Y;  
    unsigned char U;  
    unsigned char V;  
};

struct ImageYUV {
    int width, height;
    unsigned int row_width;
    std::vector<unsigned char> pixels;  
};

class task{
    private:
    ThreadPool& pool;
    public:
    explicit task(ThreadPool& i):
    pool(i)
    {}

    ImageRGB image;
    ImageYUV imageYUV;
    bool loadPNG(const char* filename);
    bool loadPNGsFromDir(const char* dirname);
    uint64_t simple8();
    uint64_t intrinsic8();
    uint64_t threads8(uint8_t);
    void simple11();
    void intrinsic11();
    void threads11(uint8_t);
    void get_image_params();
    void out_YUV();
    //посчитать сумму абсолютных разностей для пикселей изображения;
    //конвертировать изображение из RGB-формата в YUV-формат.
};