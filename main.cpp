
#include <arm_neon.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <pthread.h>
#include <pthread/qos.h>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;

constexpr size_t N = 10'000'000;
constexpr int ITERATIONS = 30;
constexpr size_t ALIGNMENT = 64;
constexpr size_t CACHE_LINE = 128;   // Apple Silicon cache line
constexpr size_t CHUNK = 262'144;     // floats per work unit (1 MiB)
constexpr int SPIN_LIMIT = 20'000;   // spins before an idle worker sleeps

volatile double resultSink = 0.0;

struct AlignedDeleter {
    void operator()(float* p) const {
        std::free(p);
    }
};

using AlignedArray = std::unique_ptr<float, AlignedDeleter>;

AlignedArray allocateArray(size_t n) {
    void* p = nullptr;

    if (posix_memalign(&p, ALIGNMENT, n * sizeof(float)) != 0) {
        throw std::bad_alloc();
    }

    return AlignedArray(static_cast<float*>(p));
}

// Adds 16 floats per iteration and writes them with non-temporal pair stores
// (STNP), which keeps the destination out of the read path. DC ZVA was measured
// too and is far slower on Apple Silicon, so it is deliberately not used.
void neonAdd(const float* a, const float* b,
             float* c, size_t start, size_t end) {
    size_t i = start;

    for (; i + 16 <= end; i += 16) {
        float32x4_t r0 = vaddq_f32(vld1q_f32(a + i),      vld1q_f32(b + i));
        float32x4_t r1 = vaddq_f32(vld1q_f32(a + i + 4),  vld1q_f32(b + i + 4));
        float32x4_t r2 = vaddq_f32(vld1q_f32(a + i + 8),  vld1q_f32(b + i + 8));
        float32x4_t r3 = vaddq_f32(vld1q_f32(a + i + 12), vld1q_f32(b + i + 12));

        __asm__ volatile(
            "stnp %q0, %q1, [%4]\n\t"
            "stnp %q2, %q3, [%4, #32]"
            :
            : "w"(r0), "w"(r1), "w"(r2), "w"(r3), "r"(c + i)
            : "memory");
    }

    for (; i + 4 <= end; i += 4) {
        vst1q_f32(c + i,
            vaddq_f32(vld1q_f32(a + i),
                      vld1q_f32(b + i)));
    }

    for (; i < end; ++i) {
        c[i] = a[i] + b[i];
    }
}

inline void cpuRelax() {
    __asm__ volatile("isb");
}

// One parallel add. Threads claim fixed-size chunks from a shared cursor, so a
// thread that is slow, late or on an efficiency core never holds the rest back.
struct Job {
    const float* a;
    const float* b;
    float* c;
    size_t n;
    size_t totalChunks;

    alignas(CACHE_LINE) std::atomic<size_t> cursor{0};
    alignas(CACHE_LINE) std::atomic<size_t> done{0};

    void run() {
        size_t finished = 0;

        while (true) {
            const size_t index =
                cursor.fetch_add(1, std::memory_order_relaxed);

            if (index >= totalChunks) break;

            const size_t start = index * CHUNK;
            const size_t end = std::min(n, start + CHUNK);

            neonAdd(a, b, c, start, end);
            ++finished;
        }

        if (finished != 0) {
            done.fetch_add(finished, std::memory_order_release);
        }
    }
};

// Lock-free pool: the calling thread works too, and idle workers spin briefly
// before sleeping, so starting a job costs nanoseconds instead of a
// mutex/condition-variable wake-up.
class PersistentWorkers {
    alignas(CACHE_LINE) std::atomic<Job*> job{nullptr};
    alignas(CACHE_LINE) std::atomic<uint64_t> generation{0};
    alignas(CACHE_LINE) std::atomic<int> active{0};
    alignas(CACHE_LINE) std::atomic<bool> stopping{false};

    std::vector<std::thread> workers;

    void worker() {
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

        uint64_t seen = 0;

        while (true) {
            uint64_t current;
            int spins = 0;

            while ((current = generation.load(
                        std::memory_order_acquire)) == seen) {
                if (++spins < SPIN_LIMIT) {
                    cpuRelax();
                } else {
                    generation.wait(seen);
                    spins = 0;
                }
            }

            seen = current;

            if (stopping.load()) return;

            // "active" is raised before the job pointer is read, and execute()
            // clears the pointer before it waits for "active" to reach zero,
            // so a worker can never touch a Job that has gone out of scope.
            active.fetch_add(1);

            if (Job* currentJob = job.load()) {
                currentJob->run();
            }

            active.fetch_sub(1);
        }
    }

public:
    explicit PersistentWorkers(unsigned threads) {
        for (unsigned i = 1; i < threads; ++i) {
            workers.emplace_back(&PersistentWorkers::worker, this);
        }
    }

    void execute(const float* A, const float* B,
                 float* C, size_t size) {
        Job current;
        current.a = A;
        current.b = B;
        current.c = C;
        current.n = size;
        current.totalChunks = (size + CHUNK - 1) / CHUNK;

        if (!workers.empty()) {
            job.store(&current);
            generation.fetch_add(1);
            generation.notify_all();
        }

        current.run();

        while (current.done.load(std::memory_order_acquire)
               != current.totalChunks) {
            cpuRelax();
        }

        if (!workers.empty()) {
            job.store(nullptr);

            while (active.load() != 0) {
                cpuRelax();
            }
        }
    }

    ~PersistentWorkers() {
        stopping.store(true);
        generation.fetch_add(1);
        generation.notify_all();

        for (auto& worker : workers) {
            worker.join();
        }
    }
};

double checksum(const float* c) {
    double sum = 0;

    for (size_t i = 0; i < N; ++i) {
        sum += c[i];
    }

    return sum;
}

int main() {
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);

    auto A = allocateArray(N);
    auto B = allocateArray(N);
    auto C = allocateArray(N);

    for (size_t i = 0; i < N; ++i) {
        A.get()[i] = static_cast<float>(i) * 0.5f;
        B.get()[i] = static_cast<float>(i) * 1.5f;
    }

    std::cout << "Persistent NEON benchmark\n";
    std::cout << "Elements: " << N << "\n";

    std::vector<unsigned> threadCounts = {1, 2, 4, 8};
    const unsigned cores = std::thread::hardware_concurrency();

    if (cores > 8) threadCounts.push_back(cores);

    for (unsigned threads : threadCounts) {
        PersistentWorkers pool(threads);

        // Warm-up
        for (int i = 0; i < 5; ++i) {
            pool.execute(A.get(), B.get(), C.get(), N);
        }

        std::vector<double> times;
        times.reserve(ITERATIONS);

        for (int i = 0; i < ITERATIONS; ++i) {
            auto start = Clock::now();

            pool.execute(A.get(), B.get(), C.get(), N);

            auto end = Clock::now();

            times.push_back(
                std::chrono::duration<double,
                std::micro>(end - start).count()
            );
        }

        std::sort(times.begin(), times.end());

        double median = times[times.size() / 2];
        double p95 = times[
            static_cast<size_t>(0.95 * (times.size() - 1))
        ];

        double bandwidth =
            (N * 12.0) / (median / 1e6) / 1e9;

        double sum = checksum(C.get());
        resultSink = sum;

        std::cout << "\nThreads: " << threads << "\n";
        std::cout << "Min: " << times.front() << " us\n";
        std::cout << "Median: " << median << " us\n";
        std::cout << "P95: " << p95 << " us\n";
        std::cout << "Effective bandwidth: "
                  << bandwidth << " GB/s\n";
        std::cout << "Checksum: " << std::scientific
                  << sum << std::defaultfloat << "\n";
    }

    std::cout << "\nResult sink: " << resultSink << "\n";
}
