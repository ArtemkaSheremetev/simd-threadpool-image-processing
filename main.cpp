#include "task.h"
#include "threadpool.h"

#include <benchmark/benchmark.h>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include <cctype>
#include <thread>
#include <algorithm>

namespace fs = std::filesystem;

static std::string SafeName(std::string s) {
    for (char& c : s) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'))
            c = '_';
    }
    return s;
}

static std::vector<fs::path> CollectPngs(const fs::path& dir) {
    std::vector<fs::path> files;
    std::error_code ec;

    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec))
        return files;

    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;

        auto ext = entry.path().extension().string();
        for (auto& ch : ext)
            ch = (char)std::tolower((unsigned char)ch);

        if (ext == ".png")
            files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());
    return files;
}

static void RegisterBenchmarksForImage(const fs::path& img_path, ThreadPool& pool, unsigned pool_threads) {
    const std::string base = SafeName(img_path.filename().string());
    const std::string full = img_path.string();

    benchmark::RegisterBenchmark(("simple8/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL; // RGBA read
                    inited = true;
                    state.ResumeTiming();
                }
                benchmark::DoNotOptimize(t->simple8());
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
        });

    benchmark::RegisterBenchmark(("intrinsic8/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL; // RGBA read
                    inited = true;
                    state.ResumeTiming();
                }
                benchmark::DoNotOptimize(t->intrinsic8());
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
        });

    benchmark::RegisterBenchmark(("simple11/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL /*read RGBA*/ + pixels * 3ULL /*write YUV*/;
                    inited = true;
                    state.ResumeTiming();
                }
                t->simple11();
                benchmark::ClobberMemory();
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
        });

    benchmark::RegisterBenchmark(("intrinsic11/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL + pixels * 3ULL; // RGBA read + YUV write
                    inited = true;
                    state.ResumeTiming();
                }
                t->intrinsic11();
                benchmark::ClobberMemory();
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
        });

    benchmark::RegisterBenchmark(("threads8/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            const uint8_t n = (uint8_t)state.range(0); // 2..6 (частей/задач)

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL;
                    inited = true;
                    state.ResumeTiming();
                }

                benchmark::DoNotOptimize(t->threads8(n));
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
            state.counters["n"] = benchmark::Counter(double(n));
        })
        ->Arg(2)->Arg(3)->Arg(4)->Arg(5)->Arg(6);

    benchmark::RegisterBenchmark(("threads11/" + base).c_str(),
        [full, &pool, pool_threads](benchmark::State& state) {
            std::unique_ptr<task> t;
            bool inited = false;
            uint64_t bytes_per_call = 0;

            const uint8_t n = (uint8_t)state.range(0); // 2..6 (частей/задач)

            for (auto _ : state) {
                if (!inited) {
                    state.PauseTiming();
                    t = std::make_unique<task>(pool);
                    if (!t->loadPNG(full.c_str())) {
                        state.SkipWithError(("Failed to load PNG: " + full).c_str());
                        state.ResumeTiming();
                        return;
                    }
                    const uint64_t pixels = uint64_t(t->image.width) * uint64_t(t->image.height);
                    bytes_per_call = pixels * 4ULL + pixels * 3ULL;
                    inited = true;
                    state.ResumeTiming();
                }

                t->threads11(n);
                benchmark::ClobberMemory();
            }

            state.SetBytesProcessed(int64_t(bytes_per_call * state.iterations()));
            state.counters["B/call"] = benchmark::Counter(double(bytes_per_call));
            state.counters["pool_threads"] = benchmark::Counter(double(pool_threads));
            state.counters["n"] = benchmark::Counter(double(n));
        })
        ->Arg(2)->Arg(3)->Arg(4)->Arg(5)->Arg(6);
}

int main(int argc, char** argv) {
    if (argc < 2 || std::string(argv[1]) == "--help") {
        std::cerr << "Использование:\n" << " " << argv[0] << " <папка_с_png>\n";
        return 1;
    }

    fs::path images_dir = argv[1];

    benchmark::Initialize(&argc, argv);

    auto pngs = CollectPngs(images_dir);
    if (pngs.empty()) {
        std::cerr << "Не найдено .png в папке: " << images_dir << "\n";
        return 1;
    }

    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const unsigned pool_threads = std::min(6u, hw);
    ThreadPool pool(pool_threads);

    std::cout << "Найдено PNG: " << pngs.size()
              << " в папке " << images_dir
              << ", pool_threads=" << pool_threads << "\n";

    for (const auto& p : pngs)
        RegisterBenchmarksForImage(p, pool, pool_threads);

    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
