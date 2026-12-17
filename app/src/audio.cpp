// Аудио-модуль: передача системного звука на DualShock 4.
//
// Архитектура (по DS4-Sound-Link и DS4Native, оба MIT):
//  * Общий поток захвата: WASAPI loopback устройства вывода Windows по умолчанию,
//    опрос раз в 5 мс, линейный ресамплер в 32 кГц, кольцевой буфер на 1 с.
//  * Поток BT-сессии на каждый геймпад: планировщик с высокоточным таймером раз в 16 мс
//    читает из кольца ровно 512 сэмплов (16 мс), кодирует в SBC (4 × 109 байт) и шлёт
//    отчёт 0x17 (462 байта). При нехватке данных отправляются кадры тишины — DSP геймпада
//    не должен «хлопать» от простоя (по данным DS4-Sound-Link).
//  * USB v2 (09CC): Windows сама воспроизводит звук на геймпаде; здесь только выставляется
//    маршрут feature-отчётом E0 (гнездо/динамик) и громкость в 0x05.
#include "audio.h"
#include "ds4.h"

// GUID-ы mmdeviceapi/audioclient должны определиться здесь один раз: initguid.h — строго
// после windows.h (его приносит common.h) и до заголовков COM-интерфейсов.
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiosessiontypes.h>
#include <mmreg.h>
#include <propidl.h>
#include <timeapi.h>
#include <tlhelp32.h>
#include <atomic>
#include <map>
#include <mutex>

#ifdef _MSC_VER
// Windows SDK не кладёт эти GUID в uuid.lib (и mmdevapi.lib не помогает) — LNK2019.
// Определяем их сами через __uuidof, как в MSDN «About MMDevice API»; MinGW/clang
// получает те же имена от initguid.h + заголовков mingw, поэтому блок только для MSVC.
const CLSID CLSID_MMDeviceEnumerator = __uuidof(MMDeviceEnumerator);
const IID IID_IMMDeviceEnumerator = __uuidof(IMMDeviceEnumerator);
const IID IID_IAudioClient = __uuidof(IAudioClient);
const IID IID_IAudioCaptureClient = __uuidof(IAudioCaptureClient);
#endif

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#ifndef WAVE_FORMAT_IEEE_FLOAT
#define WAVE_FORMAT_IEEE_FLOAT 0x0003
#endif
#ifndef WAVE_FORMAT_EXTENSIBLE
#define WAVE_FORMAT_EXTENSIBLE 0xFFFE
#endif

namespace {

constexpr int kRate = 32000;            // частота потока на геймпад
constexpr int kRingFrames = 1 << 16;    // кольцо захвата: 65536 стерео-фреймов, ~2 с при 32 кГц
constexpr int kChunk = 512;             // сэмплов на отправку (16 мс)

// ---------------------------------------------------------------------------
// SBC-кодировальщик: 128 стерео-сэмплов → 109 байт.
// Порт DualShock4SbcEncoder из DS4-Sound-Link (MIT): 32 кГц, 16 блоков, 8 поддиапазонов,
// joint stereo, распределение бит по SNR, битпул 48. Прототип фильтра — таблица 8.24
// спецификации Bluetooth A2DP (та же, что в DS4Native).

const double kProto80[80] = {
    0.00000000E+00,  1.56575398E-04,  3.43256425E-04,  5.54620202E-04,  8.23919506E-04,  1.13992507E-03,
    1.47640169E-03,  1.78371725E-03,  2.01182542E-03,  2.10371989E-03,  1.99454554E-03,  1.61656283E-03,
    9.02154502E-04, -1.78805361E-04, -1.64973098E-03, -3.49717454E-03,  5.65949473E-03,  8.02941163E-03,
    1.04584443E-02,  1.27472335E-02,  1.46525263E-02,  1.59045603E-02,  1.62208471E-02,  1.53184106E-02,
    1.29371806E-02,  8.85757540E-03,  2.92408442E-03, -4.91578024E-03, -1.46404076E-02, -2.61098752E-02,
   -3.90751381E-02, -5.31873032E-02,  6.79989431E-02,  8.29847578E-02,  9.75753918E-02,  1.11196689E-01,
    1.23264548E-01,  1.33264415E-01,  1.40753505E-01,  1.45389847E-01,  1.46955068E-01,  1.45389847E-01,
    1.40753505E-01,  1.33264415E-01,  1.23264548E-01,  1.11196689E-01,  9.75753918E-02,  8.29847578E-02,
   -6.79989431E-02, -5.31873032E-02, -3.90751381E-02, -2.61098752E-02, -1.46404076E-02, -4.91578024E-03,
    2.92408442E-03,  8.85757540E-03,  1.29371806E-02,  1.53184106E-02,  1.62208471E-02,  1.59045603E-02,
    1.46525263E-02,  1.27472335E-02,  1.04584443E-02,  8.02941163E-03, -5.65949473E-03, -3.49717454E-03,
   -1.64973098E-03, -1.78805361E-04,  9.02154502E-04,  1.61656283E-03,  1.99454554E-03,  2.10371989E-03,
    2.01182542E-03,  1.78371725E-03,  1.47640169E-03,  1.13992507E-03,  8.23919506E-04,  5.54620202E-04,
    3.43256425E-04,  1.56575398E-04,
};

// Матрица анализа: прототип × знак (каждый 16-й коэффициент) × косинус QMF.
struct AnalysisMatrix {
    double m[8][80];
    AnalysisMatrix() {
        for (int band = 0; band < 8; ++band)
            for (int tap = 0; tap < 80; ++tap)
                m[band][tap] = kProto80[tap] * (((tap / 16) & 1) ? -1.0 : 1.0) *
                               std::cos((band + 0.5) * (tap - 4.0) * 3.14159265358979323846 / 8.0);
    }
};
const AnalysisMatrix kMatrix;

class SbcEncoder {
public:
    static constexpr int kFrameBytes = 109;
    static constexpr int kSamples = 128;

    void Reset() { memset(history_, 0, sizeof(history_)); }

    void Encode(const int16_t (*pcm)[2], uint8_t* out) {
        // Анализ: 16 блоков × 8 поддиапазонов на канал.
        for (int c = 0; c < 2; ++c) {
            for (int block = 0; block < kBlocks; ++block) {
                memmove(&history_[c][kSubbands], &history_[c][0], sizeof(double) * (kTaps - kSubbands));
                for (int i = 0; i < kSubbands; ++i) history_[c][kSubbands - 1 - i] = pcm[block * kSubbands + i][c];
                for (int band = 0; band < kSubbands; ++band) {
                    double v = 0;
                    const double* row = kMatrix.m[band];
                    for (int tap = 0; tap < kTaps; ++tap) v += row[tap] * history_[c][tap];
                    samples_[c][block * kSubbands + band] = v;
                }
            }
        }
        // Joint stereo там, где mid/side дешевле (последний поддиапазон не объединяется).
        for (int band = 0; band < kSubbands - 1; ++band) {
            double maxL = 0, maxR = 0, maxSum = 0, maxDiff = 0;
            for (int block = 0; block < kBlocks; ++block) {
                double l = samples_[0][block * kSubbands + band], r = samples_[1][block * kSubbands + band];
                maxL = std::max(maxL, std::fabs(l));
                maxR = std::max(maxR, std::fabs(r));
                maxSum = std::max(maxSum, std::fabs((l + r) * 0.5));
                maxDiff = std::max(maxDiff, std::fabs((l - r) * 0.5));
            }
            joined_[band] = ScaleFactor(maxSum) + ScaleFactor(maxDiff) < ScaleFactor(maxL) + ScaleFactor(maxR);
            if (!joined_[band]) continue;
            for (int block = 0; block < kBlocks; ++block) {
                double l = samples_[0][block * kSubbands + band], r = samples_[1][block * kSubbands + band];
                samples_[0][block * kSubbands + band] = (l + r) * 0.5;
                samples_[1][block * kSubbands + band] = (l - r) * 0.5;
            }
        }
        joined_[kSubbands - 1] = false;

        int maxNeed = 0;
        for (int c = 0; c < 2; ++c) {
            for (int band = 0; band < kSubbands; ++band) {
                double m = 0;
                for (int block = 0; block < kBlocks; ++block) m = std::max(m, std::fabs(samples_[c][block * kSubbands + band]));
                scale_[c][band] = ScaleFactor(m);
                maxNeed = std::max(maxNeed, scale_[c][band]);
            }
        }
        // Распределение бит по SNR на обоих каналах (алгоритм DS4-Sound-Link).
        int count = 0, slice = 0, bitSlice = maxNeed + 1;
        do {
            --bitSlice;
            count += slice;
            slice = 0;
            for (int c = 0; c < 2; ++c)
                for (int band = 0; band < kSubbands; ++band) {
                    int need = scale_[c][band];
                    if (need > bitSlice + 1 && need < bitSlice + 16) ++slice;
                    else if (need == bitSlice + 1) slice += 2;
                }
        } while (count + slice < kBitpool);
        if (count + slice == kBitpool) {
            count += slice;
            --bitSlice;
        }
        for (int c = 0; c < 2; ++c)
            for (int band = 0; band < kSubbands; ++band) {
                int need = scale_[c][band];
                bits_[c][band] = need < bitSlice + 2 ? 0 : std::min(need - bitSlice, 16);
            }
        for (int pass = 0; pass < 2; ++pass) {
            int c = 0, band = 0;
            while (count < kBitpool && band < kSubbands) {
                int b = bits_[c][band];
                if (pass == 0) {
                    if (b >= 2 && b < 16) {
                        ++bits_[c][band];
                        ++count;
                    } else if (scale_[c][band] == bitSlice + 1 && count + 1 < kBitpool) {
                        bits_[c][band] = 2;
                        count += 2;
                    }
                } else if (b < 16) {
                    ++bits_[c][band];
                    ++count;
                }
                if (++c == 2) {
                    c = 0;
                    ++band;
                }
            }
        }

        // Запись кадра побитово, MSB первым.
        memset(out, 0, kFrameBytes);
        int bit = 0;
        auto put = [&](unsigned value, int n) {
            for (int i = n - 1; i >= 0 && bit < kFrameBytes * 8; --i, ++bit)
                if ((value >> i) & 1) out[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7));
        };
        put(0x9C, 8);  // sync
        put(0x7F, 8);  // 32 кГц, 16 блоков, joint stereo, SNR, 8 поддиапазонов
        put(kBitpool, 8);
        put(0, 8);     // CRC — ниже
        for (int band = 0; band < kSubbands; ++band) put(joined_[band] ? 1 : 0, 1);
        for (int c = 0; c < 2; ++c)
            for (int band = 0; band < kSubbands; ++band) put(scale_[c][band], 4);
        for (int block = 0; block < kBlocks; ++block)
            for (int c = 0; c < 2; ++c)
                for (int band = 0; band < kSubbands; ++band) {
                    int b = bits_[c][band];
                    if (!b) continue;
                    unsigned levels = (1u << b) - 1;
                    double limit = (double)(1 << (scale_[c][band] + 1));
                    long long q = (long long)((samples_[c][block * kSubbands + band] / limit + 1.0) * levels * 0.5);
                    put((unsigned)std::max(0LL, std::min(q, (long long)levels)), b);
                }
        uint8_t crc = 0x0F;
        Crc(crc, out[1]);
        Crc(crc, out[2]);
        for (int i = 4; i <= 12; ++i) Crc(crc, out[i]);
        out[3] = crc;
    }

private:
    static constexpr int kSubbands = 8, kBlocks = 16, kBitpool = 48, kTaps = 80;

    static int ScaleFactor(double maximum) {
        int f = 0;
        while (f < 15 && (1 << (f + 1)) <= maximum) ++f;
        return f;
    }

    static void Crc(uint8_t& crc, uint8_t value) {
        for (int shift = 7; shift >= 0; --shift) {
            bool high = (((value >> shift) & 1) ^ (crc >> 7)) != 0;
            crc = (uint8_t)(crc << 1);
            if (high) crc ^= 0x1D;
        }
    }

    double history_[2][kTaps] = {};
    double samples_[2][kBlocks * kSubbands] = {};
    int scale_[2][kSubbands] = {}, bits_[2][kSubbands] = {};
    bool joined_[kSubbands] = {};
};

// Мягкий лимитер (сглаженное колено, потолок 0.85): SBC-фильтр синтеза и ЦАП геймпада
// не должны переполняться от резких переходов (по данным DS4-Sound-Link).
int16_t FloatToPcm16(float value) {
    const float kCeiling = 0.85f, kKnee = 0.60f;
    const float kHeadroom = kCeiling - kKnee;
    float limited;
    if (value > kKnee) limited = kKnee + kHeadroom * std::tanh((value - kKnee) / kHeadroom);
    else if (value < -kKnee) limited = -kKnee - kHeadroom * std::tanh((-value - kKnee) / kHeadroom);
    else limited = value;
    limited = std::max(-kCeiling, std::min(kCeiling, limited));
    int sample = limited < 0 ? (int)std::lround(limited * 32768.0f) : (int)std::lround(limited * 32767.0f);
    return (int16_t)std::max(-32768, std::min(32767, sample));
}

// ---------------------------------------------------------------------------
// Захват системного звука: общий для всех геймпадов поток WASAPI loopback.

int16_t g_ring[kRingFrames][2] = {};
std::atomic<uint64_t> g_written{0};  // всего записано в кольцо (не сбрасывается)

std::mutex g_capMx;
int g_capRefs = 0;
HANDLE g_capThread = nullptr;
std::atomic<bool> g_capStop{false};

std::wstring DefaultEndpointId(IMMDeviceEnumerator* en) {
    std::wstring id;
    IMMDevice* dev = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) {
        LPWSTR s = nullptr;
        if (SUCCEEDED(dev->GetId(&s))) {
            id = s;
            CoTaskMemFree(s);
        }
        dev->Release();
    }
    return id;
}

// Один сэмпл микса → стерео в диапазоне [-1, 1].
void ConvertFrame(const BYTE* data, UINT32 f, int channels, int bits, bool isFloat, float& l, float& r) {
    if (isFloat) {
        const float* x = (const float*)data;
        if (channels == 1) {
            l = r = x[f];
        } else if (channels == 2) {
            l = x[f * 2];
            r = x[f * 2 + 1];
        } else {
            // Центр и задние каналы — с весом 0.707, общий коэффициент 0.7 (как в DS4-Sound-Link).
            float fl = x[f * channels], fr = x[f * channels + 1];
            float fc = channels > 2 ? x[f * channels + 2] : 0;
            float sl = channels > 4 ? x[f * channels + 4] : 0;
            float sr = channels > 5 ? x[f * channels + 5] : 0;
            l = (fl + 0.7071f * fc + 0.7071f * sl) * 0.7f;
            r = (fr + 0.7071f * fc + 0.7071f * sr) * 0.7f;
        }
    } else if (bits == 16) {
        const int16_t* x = (const int16_t*)data;
        if (channels == 1) {
            l = r = x[f] / 32768.0f;
        } else if (channels == 2) {
            l = x[f * 2] / 32768.0f;
            r = x[f * 2 + 1] / 32768.0f;
        } else {
            float fl = x[f * channels], fr = x[f * channels + 1];
            float fc = channels > 2 ? (float)x[f * channels + 2] : 0.0f;
            l = (fl + 0.7071f * fc) * 0.75f / 32768.0f;
            r = (fr + 0.7071f * fc) * 0.75f / 32768.0f;
        }
    } else {  // 32-битный PCM
        const int32_t* x = (const int32_t*)data;
        if (channels == 1) {
            l = r = x[f] / 2147483648.0f;
        } else if (channels == 2) {
            l = x[f * 2] / 2147483648.0f;
            r = x[f * 2 + 1] / 2147483648.0f;
        } else {
            float fl = (float)x[f * channels], fr = (float)x[f * channels + 1];
            float fc = channels > 2 ? (float)x[f * channels + 2] : 0;
            l = (fl + 0.7071f * fc) * 0.75f / 2147483648.0f;
            r = (fr + 0.7071f * fc) * 0.75f / 2147483648.0f;
        }
    }
}

// ---------------------------------------------------------------------------
// Процессный захват (Windows 10 build 20348+ / Windows 11):
// ActivateAudioInterfaceAsync с VAD\Process_Loopback — в захват попадает звук
// только указанного процесса и его дочерних. Заголовки mingw (zig) не содержат
// этих деклараций, поэтому интерфейсы и структура объявлены вручную — ABI
// совпадает с SDK; сама функция грузится из mmdevapi.dll.

namespace proc {

std::mutex mx;
std::wstring name;  // целевой .exe; пусто = весь системный звук

struct ActivateOp {  // IActivateAudioInterfaceAsyncOperation (IID 72A22D78-…)
    virtual HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) = 0;
    virtual ULONG STDMETHODCALLTYPE AddRef() = 0;
    virtual ULONG STDMETHODCALLTYPE Release() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetActivateResult(HRESULT* activateResult, IUnknown** activatedInterface) = 0;
};

// IID_IActivateAudioInterfaceCompletionHandler = 41D949AB-…, IAgileObject = 94EA2B94-….
static const GUID kIidCompletionHandler = {0x41d949ab, 0x9862, 0x444a, {0x80, 0xf6, 0xc2, 0x61, 0x33, 0x4d, 0xa5, 0xeb}};
static const GUID kIidAgileObject = {0x94ea2b94, 0xe9cc, 0x49e0, {0xc0, 0xff, 0xee, 0x62, 0xca, 0x85, 0x0a, 0x26}};

class ActivateHandler {  // IActivateAudioInterfaceCompletionHandler + IAgileObject
public:
    explicit ActivateHandler(HANDLE evt) : evt_(evt) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, kIidCompletionHandler) ||
            IsEqualGUID(riid, kIidAgileObject)) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() { return (ULONG)InterlockedIncrement(&ref_); }
    ULONG STDMETHODCALLTYPE Release() {
        ULONG r = (ULONG)InterlockedDecrement(&ref_);
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(void* op) {
        HRESULT act = E_UNEXPECTED;
        IUnknown* unk = nullptr;
        HRESULT hr = op ? reinterpret_cast<ActivateOp*>(op)->GetActivateResult(&act, &unk) : E_POINTER;
        if (SUCCEEDED(hr) && SUCCEEDED(act) && unk) {
            hr = unk->QueryInterface(IID_IAudioClient, (void**)&client_);
            unk->Release();
        } else if (FAILED(act)) {
            hr = act;
        }
        hr_ = hr;
        SetEvent(evt_);
        return S_OK;
    }

    HRESULT hr_ = E_FAIL;
    IAudioClient* client_ = nullptr;

private:
    HANDLE evt_;
    LONG ref_ = 1;
};

typedef HRESULT(WINAPI* FnActivateAsync)(LPCWSTR, REFIID, PROPVARIANT*, void*, ActivateOp**);

FnActivateAsync GetActivateFn() {
    static FnActivateAsync fn = []() -> FnActivateAsync {
        HMODULE m = LoadLibraryW(L"mmdevapi.dll");
        return m ? reinterpret_cast<FnActivateAsync>(GetProcAddress(m, "ActivateAudioInterfaceAsync")) : nullptr;
    }();
    return fn;
}

DWORD ResolvePid(const std::wstring& exe) {
    if (exe.empty()) return 0;
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exe.c_str()) == 0) {
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return pid;
}

std::wstring TargetName() {
    std::lock_guard<std::mutex> lk(mx);
    return name;
}

IAudioClient* ActivateProcess(DWORD pid) {
    FnActivateAsync fn = GetActivateFn();
    if (!fn) return nullptr;
    // AUDIOCLIENT_ACTIVATION_PARAMS: type=1 (PROCESS_LOOPBACK), pid, mode=0 (INCLUDE tree).
    struct {
        DWORD type, targetPid, mode;
    } ap = {1, pid, 0};
    PROPVARIANT pv = {};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof(ap);
    pv.blob.pBlobData = (BYTE*)&ap;
    HANDLE evt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!evt) return nullptr;
    ActivateHandler* h = new ActivateHandler(evt);
    ActivateOp* op = nullptr;
    HRESULT hr = fn(L"VAD\\Process_Loopback", IID_IAudioClient, &pv, h, &op);
    IAudioClient* client = nullptr;
    if (SUCCEEDED(hr)) {
        if (WaitForSingleObject(evt, 5000) != WAIT_OBJECT_0) {
            // Системная сторона не отвечает: утекающие handler/событие безопаснее,
            // чем закрывать ресурсы под потоком, который может их ещё позвать.
            Log(L"Звук: активация процесса зависла на 5 с (PID %u)", (unsigned)pid);
            if (op) op->Release();
            return nullptr;
        }
        if (SUCCEEDED(h->hr_) && h->client_) {
            client = h->client_;
            h->client_ = nullptr;
        } else {
            Log(L"Звук: процессный захват отклонён (0x%08X)", (unsigned)h->hr_);
        }
    } else {
        Log(L"Звук: ActivateAudioInterfaceAsync недоступен (0x%08X)", (unsigned)hr);
    }
    if (op) op->Release();
    h->Release();
    CloseHandle(evt);
    return client;
}

}  // namespace proc

DWORD WINAPI CaptureThread(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    timeBeginPeriod(1);  // Sleep(5) реально 5 мс, а не тик 15.6 мс
    int lastState = -1;  // -1 неизвестно, 0 нет устройства, 1 работает, 2 формат, 3 ждём процесс, 4 отказ процесса
    while (!g_capStop.load()) {
        // Цель захвата: имя процесса из настроек (пусто = системный звук).
        std::wstring target = proc::TargetName();
        bool processMode = !target.empty();
        DWORD targetPid = 0;
        if (processMode) {
            targetPid = proc::ResolvePid(target);
            if (targetPid == 0) {
                if (lastState != 3) {
                    lastState = 3;
                    Log(L"Звук: процесс «%s» не запущен — на геймпаде тишина", target.c_str());
                }
                for (int i = 0; i < 10 && !g_capStop.load(); ++i) Sleep(50);
                continue;
            }
        }

        IMMDeviceEnumerator* en = nullptr;
        IMMDevice* dev = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;
        WAVEFORMATEX* mixFmt = nullptr;
        WAVEFORMATEX procFmt = {};
        WAVEFORMATEX* fmt = nullptr;
        HRESULT hr = S_OK;

        if (processMode) {
            client = proc::ActivateProcess(targetPid);
            if (!client) {
                // API недоступен или отказ (старая Windows, повышенные права игры):
                // не молчим — берём весь системный звук, как раньше.
                processMode = false;
                target.clear();
                targetPid = 0;
                if (lastState != 4) {
                    lastState = 4;
                    Log(L"Звук: процессный захват недоступен — берём весь системный звук");
                }
            }
        }

        if (processMode) {
            // Фиксированный формат (GetMixFormat на process-loopback не поддерживается).
            procFmt.wFormatTag = WAVE_FORMAT_PCM;
            procFmt.nChannels = 2;
            procFmt.nSamplesPerSec = 44100;
            procFmt.wBitsPerSample = 16;
            procFmt.nBlockAlign = 4;
            procFmt.nAvgBytesPerSec = 44100 * 4;
            fmt = &procFmt;
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                    AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                    200000, 0, &procFmt, nullptr);
        } else {
            hr = CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, IID_IMMDeviceEnumerator, (void**)&en);
            if (SUCCEEDED(hr)) hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
            if (SUCCEEDED(hr)) hr = dev->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr, (void**)&client);
            if (SUCCEEDED(hr)) hr = client->GetMixFormat(&mixFmt);
            bool isFloat = false;
            int bits = 0, channels = 0;
            if (SUCCEEDED(hr)) {
                isFloat = mixFmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
                if (mixFmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
                    isFloat = ((const WAVEFORMATEXTENSIBLE*)mixFmt)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT;
                bits = mixFmt->wBitsPerSample;
                channels = mixFmt->nChannels;
                if (channels < 1) hr = E_NOTIMPL;
                else if (isFloat && bits != 32) hr = E_NOTIMPL;
                else if (!isFloat && bits != 16 && bits != 32) hr = E_NOTIMPL;
            }
            // Loopback: слушаем, что играет Windows (устройство вывода по умолчанию).
            if (SUCCEEDED(hr)) hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, mixFmt, nullptr);
            fmt = mixFmt;
        }
        bool isFloat = fmt && (fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                               (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                                ((const WAVEFORMATEXTENSIBLE*)fmt)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT));
        int bits = fmt ? fmt->wBitsPerSample : 0;
        int channels = fmt ? fmt->nChannels : 0;

        if (SUCCEEDED(hr)) hr = client->GetService(IID_IAudioCaptureClient, (void**)&capture);
        if (SUCCEEDED(hr)) hr = client->Start();

        if (FAILED(hr)) {
            int st = processMode ? 4 : (hr == E_NOTIMPL ? 2 : 0);
            if (st != lastState) {
                lastState = st;
                if (st == 4) Log(L"Звук: не удалось открыть процессный захват (0x%08X)", (unsigned)hr);
                else if (st == 2) Log(L"Звук: формат устройства вывода не поддерживается (0x%08X)", (unsigned)hr);
                else Log(L"Звук: устройство вывода не найдено, повтор через 2 с (0x%08X)", (unsigned)hr);
            }
        } else {
            if (processMode) {
                lastState = 1;
                Log(L"Звук: захват процесса %s (PID %u)", target.c_str(), (unsigned)targetPid);
            } else if (lastState != 1) {
                lastState = 1;
                Log(L"Звук: захват системного звука запущен (%d Гц, %d каналов)", fmt->nSamplesPerSec, channels);
            }
            double step = (double)fmt->nSamplesPerSec / kRate, t = 0;
            float prev[2] = {}, cur[2] = {};
            ULONGLONG checked = GetTickCount64();
            std::wstring defaultId = processMode ? std::wstring() : DefaultEndpointId(en);
            while (!g_capStop.load()) {
                Sleep(5);
                UINT32 packet = 0;
                if (FAILED(capture->GetNextPacketSize(&packet))) break;  // устройство пропало — откроем заново
                uint64_t w = g_written.load(std::memory_order_relaxed);
                while (packet) {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                        packet = 0;
                        break;
                    }
                    bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                    for (UINT32 f = 0; f < frames; ++f) {
                        if (silent) {
                            cur[0] = cur[1] = 0;
                        } else {
                            ConvertFrame(data, f, channels, bits, isFloat, cur[0], cur[1]);
                        }
                        // Линейная интерполяция к 32 кГц: фаза сохраняется между пакетами.
                        while (t <= 1) {
                            for (int c = 0; c < 2; ++c) {
                                float v = prev[c] + (cur[c] - prev[c]) * (float)t;
                                g_ring[w & (kRingFrames - 1)][c] = FloatToPcm16(v);
                            }
                            ++w;
                            t += step;
                        }
                        t -= 1;
                        prev[0] = cur[0];
                        prev[1] = cur[1];
                    }
                    capture->ReleaseBuffer(frames);
                    if (FAILED(capture->GetNextPacketSize(&packet))) packet = 0;
                }
                g_written.store(w, std::memory_order_release);
                // Раз в 2 с: смена устройства вывода (системный режим) или смена цели-процесса.
                if (GetTickCount64() - checked > 2000) {
                    checked = GetTickCount64();
                    std::wstring nowTarget = proc::TargetName();
                    if (processMode) {
                        DWORD nowPid = nowTarget.empty() ? 0 : proc::ResolvePid(nowTarget);
                        if (nowTarget != target || nowPid != targetPid) {
                            Log(L"Звук: цель захвата изменилась — переоткрываем");
                            break;
                        }
                    } else {
                        if (!nowTarget.empty()) break;  // включили процессный режим
                        std::wstring id = DefaultEndpointId(en);
                        if (!id.empty() && id != defaultId) {
                            Log(L"Звук: устройство вывода сменилось, переоткрываем");
                            break;
                        }
                    }
                }
            }
            client->Stop();
        }

        if (mixFmt) CoTaskMemFree(mixFmt);
        if (capture) capture->Release();
        if (client) client->Release();
        if (dev) dev->Release();
        if (en) en->Release();

        // Устройство могло появиться/смениться — повторяем раз в 2 с.
        for (int i = 0; i < 40 && !g_capStop.load(); ++i) Sleep(50);
    }
    timeEndPeriod(1);
    CoUninitialize();
    return 0;
}

bool CaptureAcquire() {
    std::lock_guard<std::mutex> lk(g_capMx);
    if (g_capRefs == 0) {
        g_capStop.store(false);
        g_capThread = CreateThread(nullptr, 0, CaptureThread, nullptr, 0, nullptr);
        if (!g_capThread) return false;
    }
    ++g_capRefs;
    return true;
}

void CaptureRelease() {
    std::lock_guard<std::mutex> lk(g_capMx);
    if (g_capRefs == 0) return;
    if (--g_capRefs == 0) {
        g_capStop.store(true);
        if (g_capThread) {
            WaitForSingleObject(g_capThread, 3000);
            CloseHandle(g_capThread);
            g_capThread = nullptr;
        }
    }
}

// Читатель кольца для одной BT-сессии: позиция идёт с отставанием lead (старт 1536 = 48 мс),
// каждая просадка добавляет 512 (до 4096); при нехватке — тишина, пакеты не должны
// прерываться (иначе DSP геймпада «хлопает»).
struct AudioReader {
    uint64_t pos = 0, lead = 1536;
    bool started = false, playing = false;
    unsigned dropouts = 0;

    void Take(int16_t out[kChunk][2], bool mono) {
        uint64_t w = g_written.load(std::memory_order_acquire);
        if (!started || w < pos || w - pos > lead + 4096) {
            pos = w > lead ? w - lead : 0;
            started = true;
        }
        if (w - pos < (uint64_t)kChunk) {
            if (playing) {
                ++dropouts;
                lead = std::min<uint64_t>(lead + kChunk, 4096);
                pos = w > lead ? w - lead : 0;
            }
            playing = false;
            memset(out, 0, sizeof(int16_t) * 2 * kChunk);
            return;
        }
        playing = true;
        for (int i = 0; i < kChunk; ++i, ++pos) {
            out[i][0] = g_ring[pos & (kRingFrames - 1)][0];
            out[i][1] = g_ring[pos & (kRingFrames - 1)][1];
        }
        if (mono) {  // встроенный динамик моно: дублируем среднее в оба канала
            for (int i = 0; i < kChunk; ++i) {
                int16_t m = (int16_t)(((int)out[i][0] + (int)out[i][1]) / 2);
                out[i][0] = out[i][1] = m;
            }
        }
    }
};

// ---------------------------------------------------------------------------
// BT-сессия: поток, отправляющий отчёт 0x17 каждые 16 мс.

struct BtAudioSession {
    HidPad* pad = nullptr;
    std::atomic<bool> speaker{false};  // true — динамик, false — гнездо наушников
    std::atomic<bool> flush{false};    // сбросить буферы при смене цели
    HANDLE stopEvt = nullptr;
    HANDLE thread = nullptr;
    bool acquired = false;
    AudioReader reader;
    SbcEncoder sbc;
    uint16_t frameNo = 0;
    double nextMs = 0;
    double lastFailLogMs = 0;

    static DWORD WINAPI Tramp(LPVOID p) {
        ((BtAudioSession*)p)->ThreadMain();
        return 0;
    }

    void ThreadMain() {
        HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        nextMs = NowMs() + 20;  // отчёт 0x11 с включённым трактом уходит сразу после старта
        while (WaitForSingleObject(stopEvt, 0) != WAIT_OBJECT_0) {
            if (flush.exchange(false)) {
                reader.started = false;
                sbc.Reset();
                nextMs = NowMs() + 20;
            }
            double wait = nextMs - NowMs();
            if (wait > 0) {
                if (wait > 10) wait = 10;  // проснулись раньше — пересчитаем
                if (timer) {
                    LARGE_INTEGER due;
                    due.QuadPart = -(LONGLONG)(wait * 10000.0);
                    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
                    HANDLE hs[2] = {stopEvt, timer};
                    WaitForMultipleObjects(2, hs, FALSE, 50);
                } else {
                    Sleep(wait < 1 ? 1 : (DWORD)wait);
                }
                continue;
            }
            double ms = NowMs();
            SendAudio();
            nextMs += 16;
            if (ms - nextMs > 64) nextMs = ms + 16;  // отстали — выравниваем без пачек
        }
        if (timer) CloseHandle(timer);
    }

    void SendAudio() {
        int16_t pcm[kChunk][2];
        reader.Take(pcm, speaker.load());
        uint8_t frames[4][SbcEncoder::kFrameBytes];
        const uint8_t* refs[4];
        for (int i = 0; i < 4; ++i) {
            sbc.Encode(pcm + i * SbcEncoder::kSamples, frames[i]);
            refs[i] = frames[i];
        }
        uint8_t report[462];
        // poll=0 — как только звук включён (в DS4Native именно так), цель — гнездо/динамик.
        Ds4BuildAudioStreamBt(report, frameNo, speaker.load(), refs, 0);
        if (!pad->WriteAudio(report, 462)) {
            double now = NowMs();
            if (now - lastFailLogMs > 5000) {
                lastFailLogMs = now;
                Log(L"Звук: не удалось отправить отчёт 0x17");
            }
        }
        frameNo = (uint16_t)(frameNo + 4);  // счётчик кадров растёт всегда (как в DS4Native)
    }

    void Stop() {
        if (stopEvt) SetEvent(stopEvt);
        if (thread) {
            WaitForSingleObject(thread, 3000);
            CloseHandle(thread);
            thread = nullptr;
        }
        if (stopEvt) {
            CloseHandle(stopEvt);
            stopEvt = nullptr;
        }
        if (acquired) {
            CaptureRelease();
            acquired = false;
        }
    }

    ~BtAudioSession() { Stop(); }
};

std::mutex g_btMx;
std::map<HidPad*, std::unique_ptr<BtAudioSession>> g_btSessions;

}  // namespace

// ---------------------------------------------------------------------------

void SetCaptureProcess(const std::wstring& name) {
    std::lock_guard<std::mutex> lk(proc::mx);
    if (proc::name != name) proc::name = name;
}

void EnumProcessNames(std::vector<std::wstring>& out) {
    out.clear();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe = {};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            std::wstring n = pe.szExeFile;
            if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });
}

AudioLink AudioLinkOf(const PadInfo& info) {
    // Dongle: отчёты в стиле BT, но звук приходит по USB (UAC) + маршрут E0 — как у USB v2.
    if (info.dongle) return AudioLink::UsbAudio;
    if (info.bluetooth) return AudioLink::Bluetooth;  // BT-геймпад: поток SBC-кадров 0x17
    if (Ds4UsbHasAudio(info.pid)) return AudioLink::UsbAudio;  // USB v2 (09CC)
    return AudioLink::None;  // USB v1 — звук не поддерживается
}

bool PadAudioWriteUsbRoute(HidPad& pad, uint8_t route) {
    uint8_t buf[64] = {};
    buf[0] = 0xE0;  // «Set Audio Output» (PadForge #546 / DS4-Sound-Link #1)
    buf[1] = 0x00;
    buf[2] = route;
    if (pad.SetFeature(buf, 3)) return true;
    // Некоторые стеки требуют буфер во всю длину отчёта.
    DWORD fl = pad.FeatureReportLen();
    if (fl > 3 && fl <= sizeof(buf)) {
        memset(buf, 0, sizeof(buf));
        buf[0] = 0xE0;
        buf[1] = 0x00;
        buf[2] = route;
        if (pad.SetFeature(buf, fl)) return true;
    }
    return false;
}

bool PadAudioSyncBt(HidPad& pad, const Settings& s) {
    SetCaptureProcess(s.audioProcess);  // цель захвата синхронизируем при каждом обновлении настроек
    const bool wantSpeaker = s.audioRoute == kAudioRouteSpeaker;
    std::lock_guard<std::mutex> lk(g_btMx);
    auto it = g_btSessions.find(&pad);

    if (!s.audioStream) {
        if (it != g_btSessions.end()) {
            it->second->Stop();
            g_btSessions.erase(it);
            Log(L"Звук: BT-поток остановлен");
        }
        return true;
    }
    if (it != g_btSessions.end()) {
        BtAudioSession* sess = it->second.get();
        if (sess->speaker.load() != wantSpeaker) {
            sess->speaker.store(wantSpeaker);
            sess->flush.store(true);  // не смешивать звук двух назначений
            Log(L"Звук: цель переключена на %s", wantSpeaker ? L"динамик геймпада" : L"гнездо наушников");
        }
        return true;
    }

    if (!CaptureAcquire()) {
        Log(L"Звук: не удалось запустить захват системного звука");
        return false;
    }
    std::unique_ptr<BtAudioSession> sess(new BtAudioSession());
    sess->pad = &pad;
    sess->speaker.store(wantSpeaker);
    sess->acquired = true;
    sess->stopEvt = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    sess->thread = CreateThread(nullptr, 0, BtAudioSession::Tramp, sess.get(), 0, nullptr);
    if (sess->thread) SetThreadPriority(sess->thread, THREAD_PRIORITY_BELOW_NORMAL);  // ввод важнее звука
    if (!sess->stopEvt || !sess->thread) {
        Log(L"Звук: не удалось создать поток передачи (код %lu)", (unsigned long)GetLastError());
        sess->Stop();
        return false;
    }
    g_btSessions[&pad] = std::move(sess);
    Log(L"Звук: BT-поток запущен → %s", wantSpeaker ? L"динамик геймпада" : L"гнездо наушников");
    return true;
}

void PadAudioStopBt(HidPad& pad) {
    std::lock_guard<std::mutex> lk(g_btMx);
    auto it = g_btSessions.find(&pad);
    if (it == g_btSessions.end()) return;
    it->second->Stop();
    g_btSessions.erase(it);
    Log(L"Звук: BT-поток остановлен");
}
