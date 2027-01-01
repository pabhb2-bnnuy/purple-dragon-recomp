#include "video/video_file.h"

#define NOMINMAX
#include <windows.h>
//
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

// Media Foundation, which is part of Windows.
namespace purple {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT32 kRate = 30;
constexpr LONGLONG kSecond = 10'000'000;  // in the units of Windows
constexpr UINT32 kQuality = 75;           // of 100
constexpr auto kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

void check(HRESULT result, const char* what) {
    if (SUCCEEDED(result)) return;
    char code[16];
    std::snprintf(code, sizeof code, " (%08lx)", static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(what) + code);
}

// For as long as somebody uses it, in the thread that does.
class MediaFoundation {
public:
    MediaFoundation() {
        if (!has_video_files()) throw std::runtime_error("this Windows has no videos");
        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        check(MFStartup(MF_VERSION, MFSTARTUP_LITE), "videos could not start");
    }
    ~MediaFoundation() {
        MFShutdown();
        if (com_) CoUninitialize();
    }
    MediaFoundation(const MediaFoundation&) = delete;
    MediaFoundation& operator=(const MediaFoundation&) = delete;

private:
    bool com_ = false;
};

ComPtr<IMFMediaType> make_type(const GUID& format, std::uint32_t width, std::uint32_t height) {
    ComPtr<IMFMediaType> type;
    check(MFCreateMediaType(&type), "no memory for a video");
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, format);
    type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, width, height);
    MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, kRate, 1);
    MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return type;
}

}  // namespace

bool has_video_files() {
    static const bool has = [] {
        return LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) &&
               LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    }();
    return has;
}

struct VideoWriter::Impl {
    MediaFoundation windows;
    std::uint32_t width, height;
    ComPtr<IMFSinkWriter> writer;
    DWORD stream = 0;
    LONGLONG count = 0;
};

VideoWriter::VideoWriter(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height)
    : impl_(new Impl{{}, width, height, {}, 0, 0}) {
    ComPtr<IMFAttributes> how;
    check(MFCreateAttributes(&how, 1), "no memory for a video");
    how->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    check(MFCreateSinkWriterFromURL(path.c_str(), nullptr, how.Get(), &impl_->writer), "a video cannot be written");
    const ComPtr<IMFMediaType> out = make_type(MFVideoFormat_H264, width, height);
    out->SetUINT32(MF_MT_AVG_BITRATE, 20'000'000);  // it asks for one, even if it goes by quality
    out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    check(impl_->writer->AddStream(out.Get(), &impl_->stream), "this Windows cannot write this video");
    ComPtr<IMFAttributes> encoder;
    check(MFCreateAttributes(&encoder, 3), "no memory for a video");
    encoder->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_Quality);
    encoder->SetUINT32(CODECAPI_AVEncCommonQuality, kQuality);
    encoder->SetUINT32(CODECAPI_AVEncMPVDefaultBPictureCount, 2);
    const ComPtr<IMFMediaType> in = make_type(MFVideoFormat_NV12, width, height);
    check(impl_->writer->SetInputMediaType(impl_->stream, in.Get(), encoder.Get()), "this Windows cannot write this video");
    check(impl_->writer->BeginWriting(), "a video cannot be written");
}

VideoWriter::~VideoWriter() = default;

void VideoWriter::add(const VideoPicture& picture) {
    Impl& w = *impl_;
    const std::size_t large = std::size_t{w.width} * w.height, quarter = large / 4;
    if (picture.width != w.width || picture.height != w.height || picture.y.size() != large || picture.u.size() != quarter ||
        picture.v.size() != quarter) {
        throw std::runtime_error("a picture of a video has another size");
    }
    ComPtr<IMFMediaBuffer> buffer;
    const auto size = static_cast<DWORD>(large + quarter * 2);
    check(MFCreateMemoryBuffer(size, &buffer), "no memory for a video");
    BYTE* to = nullptr;
    check(buffer->Lock(&to, nullptr, nullptr), "no memory for a video");
    std::memcpy(to, picture.y.data(), large);
    for (std::size_t i = 0; i < quarter; ++i) {
        to[large + i * 2] = picture.u[i];
        to[large + i * 2 + 1] = picture.v[i];
    }
    buffer->Unlock();
    buffer->SetCurrentLength(size);
    ComPtr<IMFSample> sample;
    check(MFCreateSample(&sample), "no memory for a video");
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(w.count * kSecond / kRate);
    sample->SetSampleDuration(kSecond / kRate);
    check(w.writer->WriteSample(w.stream, sample.Get()), "a video cannot be written");
    ++w.count;
}

void VideoWriter::finish() { check(impl_->writer->Finalize(), "a video cannot be written"); }

struct VideoReader::Impl {
    MediaFoundation windows;
    ComPtr<IMFSourceReader> reader;
    std::uint32_t width = 0, height = 0;  // what is seen
    std::uint32_t row = 0, rows = 0;      // what there is in memory

    void read_size() {
        ComPtr<IMFMediaType> type;
        check(reader->GetCurrentMediaType(kVideo, &type), "a video cannot be read");
        UINT32 w = 0, h = 0, stride = 0;
        check(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h), "a video cannot be read");
        row = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? stride : w;
        rows = h;
        width = w;
        height = h;
        MFVideoArea area{};
        const auto bytes = reinterpret_cast<UINT8*>(&area);
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, bytes, sizeof area, nullptr))) {
            width = static_cast<std::uint32_t>(area.Area.cx);
            height = static_cast<std::uint32_t>(area.Area.cy);
        }
    }

    ComPtr<IMFSample> next() {
        while (true) {
            DWORD flags = 0;
            ComPtr<IMFSample> sample;
            check(reader->ReadSample(kVideo, 0, nullptr, &flags, nullptr, &sample), "a video cannot be read");
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) read_size();
            if (sample) return sample;
            if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) return nullptr;
        }
    }
};

VideoReader::VideoReader(const std::filesystem::path& path) : impl_(new Impl) {
    check(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &impl_->reader), "a video cannot be read");
    ComPtr<IMFMediaType> type;
    check(MFCreateMediaType(&type), "no memory for a video");
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    check(impl_->reader->SetCurrentMediaType(kVideo, nullptr, type.Get()), "this Windows cannot read this video");
    impl_->read_size();
}

VideoReader::~VideoReader() = default;

bool VideoReader::skip() { return impl_->next() != nullptr; }

bool VideoReader::read(VideoPicture& picture) {
    Impl& r = *impl_;
    const ComPtr<IMFSample> sample = r.next();
    if (!sample) return false;
    ComPtr<IMFMediaBuffer> buffer;
    check(sample->ConvertToContiguousBuffer(&buffer), "a video cannot be read");
    BYTE* from = nullptr;
    DWORD size = 0;
    check(buffer->Lock(&from, nullptr, &size), "a video cannot be read");
    const std::size_t w = r.width, h = r.height, row = r.row;
    const bool is_whole = size >= row * r.rows * 3 / 2 && row >= w;
    if (is_whole) {
        picture.width = r.width;
        picture.height = r.height;
        picture.y.resize(w * h);
        picture.u.resize(w * h / 4);
        picture.v.resize(w * h / 4);
        for (std::size_t y = 0; y < h; ++y) std::memcpy(&picture.y[y * w], from + y * row, w);
        for (std::size_t y = 0; y < h / 2; ++y) {
            const BYTE* const colours = from + (r.rows + y) * row;
            std::uint8_t *const u = &picture.u[y * w / 2], *const v = &picture.v[y * w / 2];
            for (std::size_t x = 0; x < w / 2; ++x) {
                u[x] = colours[x * 2];
                v[x] = colours[x * 2 + 1];
            }
        }
    }
    buffer->Unlock();
    if (!is_whole) throw std::runtime_error("a video cannot be read");
    return true;
}

}  // namespace purple
