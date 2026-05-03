#include "task.h"
#include "immintrin.h"
#include <cstdint>
#include <threadpool.h>
#include <fstream>
#include <algorithm>
#include <future>
#include <vector>

bool task::loadPNG(const char* filename) {
    FILE* fp = fopen(filename, "rb");
    if (!fp) return false;

    unsigned char header[8];
    fread(header, 1, 8, fp);
    if (png_sig_cmp(header, 0, 8)) {
        fclose(fp);
        return false;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png_create_info_struct(png);

    png_init_io(png, fp);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);

    image.width  = png_get_image_width(png, info);
    image.height = png_get_image_height(png, info);

    png_byte color_type = png_get_color_type(png, info);
    png_byte bit_depth  = png_get_bit_depth(png, info);

    if (bit_depth == 16)
        png_set_strip_16(png);

    if (color_type == PNG_COLOR_TYPE_PALETTE)
        png_set_palette_to_rgb(png);
        png_set_expand_gray_1_2_4_to_8(png);

    if (color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_GRAY_ALPHA)
        png_set_gray_to_rgb(png);

    if (!(color_type & PNG_COLOR_MASK_ALPHA))
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER); // A = 255

    png_read_update_info(png, info);

    image.row_width = image.width * 4;
    image.pixels.resize(image.row_width * image.height);

    std::vector<png_bytep> row_pointers(image.height);
    for (int y = 0; y < image.height; y++) {
        row_pointers[y] = image.pixels.data() + y * image.row_width;
    }

    png_read_image(png, row_pointers.data());
    png_read_end(png, nullptr);

    png_destroy_read_struct(&png, &info, nullptr);
    fclose(fp);

    return true;
}

  uint64_t task::simple8(){

    uint64_t sum = 0; 

    for(int i = 0; i < image.height; ++i){
        for(int j = 0; j < image.width - 1; ++j){
            for(int ch = 0; ch < 3; ++ch){
                sum += std::abs(image.pixels[(i*image.width + j)*4 + ch] - image.pixels[(i*image.width + j + 1)*4 + ch]);
            }
        }
    }

    for(int i = 0; i < image.height - 1; ++i){
        for(int j = 0; j < image.width; ++j){
            for(int ch = 0; ch < 3; ++ch){
                sum += std::abs(image.pixels[(i*image.width + j)*4 + ch] - image.pixels[((i+1)*image.width + j)*4 + ch]);
            }
        }
    }
    return sum;
  }

uint64_t task::intrinsic8() {

    const int width  = image.width;
    const int height = image.height;
    const int stride = width * 4;
    const unsigned char* data = image.pixels.data();

    uint64_t sum = 0;
    __m256i total_sum = _mm256_setzero_si256();

    //Горизонтальные разницы
    for (int y = 0; y < height; ++y) {
        const unsigned char* row = data + y * stride;

        int x = 0;
        for (; x + 8 <= width - 1; x += 8) {
        
            __m256i current = _mm256_loadu_si256((__m256i*)(row + x * 4));
            __m256i next    = _mm256_loadu_si256((__m256i*)(row + (x + 1) * 4));

            const __m256i alpha_mask = _mm256_setr_epi8(
                -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0,
                -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0
            );
            current = _mm256_and_si256(current, alpha_mask);
            next    = _mm256_and_si256(next, alpha_mask);

            __m256i sad = _mm256_sad_epu8(current, next);
            total_sum = _mm256_add_epi64(total_sum, sad);
        }

        //Хвостииик
        for (; x < width - 1; ++x) {
            const unsigned char* p1 = row + x * 4;
            const unsigned char* p2 = p1 + 4;
            for (int ch = 0; ch < 3; ++ch) {
                sum += std::abs(int(p1[ch]) - int(p2[ch]));
            }
        }
    }

    // Вертикальные разности
    for (int y = 0; y < height - 1; ++y) {
        const unsigned char* row = data + y * stride;
        const unsigned char* row_below = row + stride;

        int x = 0;
        for (; x + 8 <= width; x += 8) {
            __m256i current = _mm256_loadu_si256((__m256i*)(row + x * 4));
            __m256i under   = _mm256_loadu_si256((__m256i*)(row_below + x * 4));

            const __m256i alpha_mask = _mm256_setr_epi8(
                -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0,
                -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0, -1,-1,-1,0
            );
            current = _mm256_and_si256(current, alpha_mask);
            under   = _mm256_and_si256(under, alpha_mask);

            __m256i sad = _mm256_sad_epu8(current, under);
            total_sum = _mm256_add_epi64(total_sum, sad);
        }

        // Хвосттик
        for (; x < width; ++x) {
            const unsigned char* p1 = row + x * 4;
            const unsigned char* p2 = row_below + x * 4;
            for (int ch = 0; ch < 3; ++ch) {
                sum += std::abs(int(p1[ch]) - int(p2[ch]));
            }
        }
    }

    alignas(32) uint64_t tmp[4];
    _mm256_store_si256((__m256i*)tmp, total_sum);
    sum += tmp[0] + tmp[1] + tmp[2] + tmp[3];

    return sum; 
}

uint64_t task::threads8(uint8_t parts) {
    const int width  = image.width;
    const int height = image.height;
    const int stride = width * 4;
    const uint8_t* data = image.pixels.data();

    if (width <= 0 || height <= 0) return 0;

    unsigned p = parts ? parts : 1;
    if (p > (unsigned)height) p = (unsigned)height; // больше чем строк — смысла нет

    const int chunk = (height + int(p) - 1) / int(p);

    // функция, которую будет считать каждый кусок
    auto job = [&](int y0, int y1) -> uint64_t {
        uint64_t local = 0;

        // Горизонтальные разности: для строк [y0, y1)
        for (int y = y0; y < y1; ++y) {
            const uint8_t* row = data + y * stride;
            for (int x = 0; x < width - 1; ++x) {
                const uint8_t* p1 = row + x * 4;
                const uint8_t* p2 = p1 + 4;
                for (int ch = 0; ch < 3; ++ch) {
                    local += std::abs(int(p1[ch]) - int(p2[ch]));
                }
            }
        }

        // Вертикальные разности: пары (y, y+1)
        // считаем только для y < height-1
        const int y_end = std::min(y1, height - 1);
        for (int y = y0; y < y_end; ++y) {
            const uint8_t* row       = data + y * stride;
            const uint8_t* row_below = row + stride;
            for (int x = 0; x < width; ++x) {
                const uint8_t* p1 = row + x * 4;
                const uint8_t* p2 = row_below + x * 4;
                for (int ch = 0; ch < 3; ++ch) {
                    local += std::abs(int(p1[ch]) - int(p2[ch]));
                }
            }
        }

        return local;
    };

    std::vector<std::future<uint64_t>> futs;
    futs.reserve(p);

    for (unsigned t = 0; t < p; ++t) {
        int y0 = int(t) * chunk;
        int y1 = std::min(height, y0 + chunk);
        if (y0 >= y1) break;

        auto lambda = [=]() -> uint64_t {
            return job(y0, y1);
        };

        // Т.к. dispatch_task у тебя требует <Fn, T>, указываем их явно
        futs.emplace_back(pool.dispatch_task<decltype(lambda), uint64_t>(std::move(lambda)));
    }

    uint64_t sum = 0;
    for (auto& f : futs) sum += f.get();
    return sum;
}

void task::simple11(){

    imageYUV.width = image.width;
    imageYUV.height = image.height;
    imageYUV.row_width = image.width*3;
    imageYUV.pixels.resize(imageYUV.row_width * imageYUV.height);

    for (unsigned int i = 0, k = 0; i < image.height*image.row_width; i += 4, k += 3) {

        float R = static_cast<float>(image.pixels[i]);
        float G = static_cast<float>(image.pixels[i+1]);
        float B = static_cast<float>(image.pixels[i+2]);
        
        // Формулы конвертации RGB в YUV
        imageYUV.pixels[k] =  static_cast<unsigned char>(0.299f * R + 0.587f * G + 0.114f * B); // Y
        imageYUV.pixels[k+1] = static_cast<unsigned char>(-0.169f * R - 0.331f * G + 0.500f * B + 128.0f); // U
        imageYUV.pixels[k+2] =  static_cast<unsigned char>(0.500f * R - 0.419f * G - 0.081f * B + 128.0f); // V
    }
}

void task::intrinsic11() {

    imageYUV.width = image.width;
    imageYUV.height = image.height;
    imageYUV.row_width = image.width * 3;
    imageYUV.pixels.resize(imageYUV.row_width * imageYUV.height);

    const uint8_t* src = image.pixels.data();   // RGBA
    uint8_t* dst = imageYUV.pixels.data();      // YUV

    const int total_pixels = image.width * image.height;

    const __m256 kYR  = _mm256_set1_ps(0.299f);
    const __m256 kYG  = _mm256_set1_ps(0.587f);
    const __m256 kYB  = _mm256_set1_ps(0.114f);

    const __m256 kUR  = _mm256_set1_ps(-0.169f);
    const __m256 kUG  = _mm256_set1_ps(-0.331f);
    const __m256 kUB  = _mm256_set1_ps(0.500f);

    const __m256 kVR  = _mm256_set1_ps(0.500f);
    const __m256 kVG  = _mm256_set1_ps(-0.419f);
    const __m256 kVB  = _mm256_set1_ps(-0.081f);

    const __m256 k128 = _mm256_set1_ps(128.0f);
    const __m256 k0   = _mm256_set1_ps(0.0f);
    const __m256 k255 = _mm256_set1_ps(255.0f);

    // shuffle-маски для каждой 128-битной половины отдельно
    // В каждой половине лежат 4 пикселя RGBA (16 байт):
    // [R0 G0 B0 A0 R1 G1 B1 A1 R2 G2 B2 A2 R3 G3 B3 A3]
    // Нам нужны байты 0,4,8,12 для R; 1,5,9,13 для G; 2,6,10,14 для B.
    // Остальные байты выставляем в 0x80 (=-128), чтобы они стали нулями.
    
    const __m256i shufR = _mm256_setr_epi8(
        0,4,8,12,  (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80,
        0,4,8,12,  (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80
    );
    const __m256i shufG = _mm256_setr_epi8(
        1,5,9,13,  (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80,
        1,5,9,13,  (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80
    );
    const __m256i shufB = _mm256_setr_epi8(
        2,6,10,14, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80,
        2,6,10,14, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80, (char)0x80,(char)0x80,(char)0x80,(char)0x80
    );

    int i = 0;
    int k = 0;

    for (; i + 8 <= total_pixels; i += 8, k += 24) {

        // загрузка 8 пикселей
        __m256i pix = _mm256_loadu_si256((const __m256i*)(src + i * 4));

        // демул для 4 пикселей
        __m256i r_shuf = _mm256_shuffle_epi8(pix, shufR); // [R0 R1 R2 R3 0 0]
        __m256i g_shuf = _mm256_shuffle_epi8(pix, shufG); // [G0 G1 G2 G3 0 0]
        __m256i b_shuf = _mm256_shuffle_epi8(pix, shufB); // [B0 B1 B2 B3 0 0]

        // берём 4 с одной линии и с другой
        __m128i r_lo = _mm256_castsi256_si128(r_shuf);          // [R0 R1 R2 R3 ...]
        __m128i r_hi = _mm256_extracti128_si256(r_shuf, 1);     // [R4 R5 R6 R7 ...]
        __m128i g_lo = _mm256_castsi256_si128(g_shuf);
        __m128i g_hi = _mm256_extracti128_si256(g_shuf, 1);
        __m128i b_lo = _mm256_castsi256_si128(b_shuf);
        __m128i b_hi = _mm256_extracti128_si256(b_shuf, 1);

        //клей момент3000 ультра склейка
        __m128i r8 = _mm_unpacklo_epi32(r_lo, r_hi);
        __m128i g8 = _mm_unpacklo_epi32(g_lo, g_hi);
        __m128i b8 = _mm_unpacklo_epi32(b_lo, b_hi);

        // Расширяем 8 байт в 8 int32 (теперь корректно для всех 8 пикселей)
        __m256i Ri = _mm256_cvtepu8_epi32(r8);
        __m256i Gi = _mm256_cvtepu8_epi32(g8);
        __m256i Bi = _mm256_cvtepu8_epi32(b8);

        // int в float
        __m256 R = _mm256_cvtepi32_ps(Ri);
        __m256 G = _mm256_cvtepi32_ps(Gi);
        __m256 B = _mm256_cvtepi32_ps(Bi);

        // Формулы YUV
        __m256 Y = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(R, kYR), _mm256_mul_ps(G, kYG)),
                                 _mm256_mul_ps(B, kYB));

        __m256 U = _mm256_add_ps(_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(R, kUR), _mm256_mul_ps(G, kUG)),
                                               _mm256_mul_ps(B, kUB)),
                                 k128);

        __m256 V = _mm256_add_ps(_mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(R, kVR), _mm256_mul_ps(G, kVG)),
                                               _mm256_mul_ps(B, kVB)),
                                 k128);

        Y = _mm256_min_ps(_mm256_max_ps(Y, k0), k255);
        U = _mm256_min_ps(_mm256_max_ps(U, k0), k255);
        V = _mm256_min_ps(_mm256_max_ps(V, k0), k255);

        // float в int32
        __m256i Yi = _mm256_cvtps_epi32(Y);
        __m256i Ui = _mm256_cvtps_epi32(U);
        __m256i Vi = _mm256_cvtps_epi32(V);

        // в YUV
        alignas(32) int yv[8], uv[8], vv[8];
        _mm256_store_si256((__m256i*)yv, Yi);
        _mm256_store_si256((__m256i*)uv, Ui);
        _mm256_store_si256((__m256i*)vv, Vi);

        for (int j = 0; j < 8; ++j) {
            dst[k + j*3 + 0] = (uint8_t)yv[j];
            dst[k + j*3 + 1] = (uint8_t)uv[j];
            dst[k + j*3 + 2] = (uint8_t)vv[j];
        }
    }

    // хвост
    for (; i < total_pixels; ++i, k += 3) {
        float R = src[i*4 + 0];
        float G = src[i*4 + 1];
        float B = src[i*4 + 2];

        dst[k + 0] = std::clamp(int(0.299f*R + 0.587f*G + 0.114f*B + 0.5f), 0, 255);
        dst[k + 1] = std::clamp(int(-0.169f*R - 0.331f*G + 0.5f*B + 128.5f), 0, 255);
        dst[k + 2] = std::clamp(int(0.5f*R - 0.419f*G - 0.081f*B + 128.5f), 0, 255);
    }
}

void task::threads11(uint8_t nthread) {
    imageYUV.width = image.width;
    imageYUV.height = image.height;
    imageYUV.row_width = image.width * 3;
    imageYUV.pixels.resize(imageYUV.row_width * imageYUV.height);

    const int width  = image.width;
    const int height = image.height;
    const int total_pixels = width * height;

    if (total_pixels <= 0) return;

    const uint8_t* src = image.pixels.data();      // RGBA
    uint8_t* dst = imageYUV.pixels.data();         // YUV 

    unsigned p = nthread ? nthread : 1;
    if (p > (unsigned)total_pixels) p = (unsigned)total_pixels;

    const int chunk = (total_pixels + int(p) - 1) / int(p);

    auto job = [&](int p0, int p1) -> void {
        for (int i = p0; i < p1; ++i) {

            const float R = float(src[i * 4 + 0]);
            const float G = float(src[i * 4 + 1]);
            const float B = float(src[i * 4 + 2]);

            int Y = int(0.299f * R + 0.587f * G + 0.114f * B + 0.5f);
            int U = int(-0.169f * R - 0.331f * G + 0.500f * B + 128.0f + 0.5f);
            int V = int(0.500f * R - 0.419f * G - 0.081f * B + 128.0f + 0.5f);

            Y = std::clamp(Y, 0, 255);
            U = std::clamp(U, 0, 255);
            V = std::clamp(V, 0, 255);

            const int o = i * 3;
            dst[o + 0] = (uint8_t)Y;
            dst[o + 1] = (uint8_t)U;
            dst[o + 2] = (uint8_t)V;
        }
    };

    std::vector<std::future<void>> futs;
    futs.reserve(p);

    for (unsigned t = 0; t < p; ++t) {
        const int p0 = int(t) * chunk;
        const int p1 = std::min(total_pixels, p0 + chunk);
        if (p0 >= p1) break;

        auto lambda = [=, &job]() -> void {
            job(p0, p1);
        };

        futs.emplace_back(pool.dispatch_task<decltype(lambda), void>(std::move(lambda)));
    }

    for (auto& f : futs) f.get();
}

void task::get_image_params(){
    std::cout << "Высота картинки: " << image.height << std::endl << "Ширина картинки: " << image.width << std::endl;
}

void task::out_YUV(){
    std::ofstream fs("../images/image1YUV.txt");
    for(int i = 0; i < imageYUV.height; ++i){
        for(int j = 0; j < imageYUV.width; j++){
            int idx = i * imageYUV.row_width + j * 3;
            fs << i*imageYUV.width + j << "[" << (int)imageYUV.pixels[idx] << "," << (int)imageYUV.pixels[idx+1] << "," << (int)imageYUV.pixels[idx+2] << "] "; 
        }
        fs << std::endl;
    }
}

