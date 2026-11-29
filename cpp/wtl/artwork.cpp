#include "artwork.h"
#include "theme.h"
#include <shlwapi.h>
#include <wincodec.h>
#include <charconv>
#include <fstream>
namespace api = musik::core::api;
namespace fs = std::filesystem;
namespace {
    constexpr size_t Limit = 32 * 1024 * 1024;
    fs::path CacheFile(std::string_view key) {
        uint64_t hash = 14695981039346656037ull;
        for (unsigned char byte : key) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        auto custom = _wgetenv(L"MUSIKCUBE_GUI_CONFIG");
        auto appdata = _wgetenv(L"LOCALAPPDATA");
        auto base = custom && *custom ? fs::path(custom) : fs::path(appdata ? appdata : L".") / L"musikcube-wtl";
        return base / L"artwork" / (std::to_wstring(hash) + L".image");
    }
    void Evict(const fs::path& directory) {
        std::vector<std::pair<fs::file_time_type, fs::path>> files;
        uintmax_t size = 0;
        for (auto& file : fs::directory_iterator(directory)) {
            if (file.path().extension() != L".image" || !file.is_regular_file()) {
                continue;
            }
            size += file.file_size();
            files.emplace_back(file.last_write_time(), file.path());
        }
        std::sort(files.begin(), files.end());
        for (auto& file : files) {
            if (size <= 256ull * 1024 * 1024) {
                break;
            }
            auto n = fs::file_size(file.second);
            if (fs::remove(file.second)) {
                size -= n;
            }
        }
    }
    std::unique_ptr<CImage> DecodeBytes(const std::vector<uint8_t>& bytes) {
        if (bytes.empty() || bytes.size() > Limit) {
            return {};
        }
        CComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(bytes.data(), (UINT) bytes.size()));
        CComPtr<IWICImagingFactory> factory;
        CComPtr<IWICBitmapDecoder> decoder;
        CComPtr<IWICBitmapFrameDecode> frame;
        UINT width = 0, height = 0;
        if (!stream || FAILED(factory.CoCreateInstance(CLSID_WICImagingFactory)) ||
            FAILED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) || !width || !height ||
            width > 4096 || height > 4096)
        {
            return {};
        }
        CComPtr<IWICBitmapScaler> scaler;
        auto ratio = std::min(1., 144. / std::max(width, height));
        width = std::max(1u, (UINT) (width * ratio));
        height = std::max(1u, (UINT) (height * ratio));
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(frame, width, height, WICBitmapInterpolationModeFant)))
        {
            return {};
        }
        CComPtr<IWICFormatConverter> format;
        if (FAILED(factory->CreateFormatConverter(&format)) ||
            FAILED(format->Initialize(scaler, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                WICBitmapPaletteTypeCustom)))
        {
            return {};
        }
        auto image = std::make_unique<CImage>();
        if (!image->Create(width, -(int) height, 32, CImage::createAlphaChannel)) {
            return {};
        }
        if (FAILED(format->CopyPixels(nullptr, width * 4, width * height * 4, (BYTE*) image->GetBits()))) {
            return {};
        }
        return image;
    }
}
Artwork::~Artwork() {
    for (auto& job : jobs) {
        if (job.worker.joinable()) {
            job.worker.join();
        }
    }
}
void Artwork::Clear() {
    ++revision;
    image.reset();
}
void Artwork::Decode(HWND owner, fs::path file, Bytes bytes, std::function<void()> miss) {
    // A packaged task makes its future ready before waking the UI.
    std::packaged_task<Picture()> task([file = std::move(file), bytes = std::move(bytes)]() mutable -> Picture {
        HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        struct Apartment {
            HRESULT init;
            ~Apartment() {
                if (SUCCEEDED(init)) {
                    CoUninitialize();
                }
            }
        } apartment { init };
        if (FAILED(init)) {
            return {};
        }
        bool cached = bytes.empty();
        try {
            if (cached) {
                std::ifstream input(file, std::ios::binary | std::ios::ate);
                auto size = input.tellg();
                if (size <= 0 || size > (std::streamoff) Limit) {
                    return {};
                }
                bytes.resize((size_t) size);
                input.seekg(0);
                if (!input.read((char*) bytes.data(), size)) {
                    return {};
                }
            }
            auto bitmap = DecodeBytes(bytes);
            if (!bitmap) {
                if (cached) {
                    fs::remove(file);
                }
                return {};
            }
            if (!cached) {
                std::error_code ec;
                fs::create_directories(file.parent_path(), ec);
                auto temporary = file;
                temporary += std::to_wstring(GetCurrentThreadId()) + L".tmp";
                std::ofstream out(temporary, std::ios::binary);
                out.write((char*) bytes.data(), bytes.size());
                out.close();
                if (out) {
                    MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
                fs::remove(temporary, ec);
                try {
                    Evict(file.parent_path());
                }
                catch (const fs::filesystem_error&) {
                }
            }
            return bitmap;
        }
        catch (const fs::filesystem_error&) {
            return {};
        }
    });
    auto work = task.get_future();
    jobs.push_back({ {}, revision, std::move(work), std::move(miss) });
    jobs.back().worker = std::thread([owner, task = std::move(task)]() mutable {
        task();
        PostMessageW(owner, Ready, 0, 0);
    });
}
void Artwork::Complete(HWND owner) {
    for (size_t i = 0; i < jobs.size();) {
        if (jobs[i].work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            ++i;
            continue;
        }
        jobs[i].worker.join();
        Job job = std::move(jobs[i]);
        jobs.erase(jobs.begin() + i);
        if (job.revision != revision) {
            continue;
        }
        image = job.work.get();
        if (image) {
            InvalidateRect(owner, nullptr, FALSE);
        }
        else if (job.miss) {
            job.miss();
        }
    }
}
void Artwork::Read(api::Context& context, api::Playback& playback, HWND owner, std::string source) {
    Clear();
    InvalidateRect(owner, nullptr, FALSE);
    auto track = playback.CurrentTrack();
    if (!track) {
        return;
    }
    auto origin = std::make_shared<api::Library>(track->Origin());
    api::ReadTrack(context, *track, { MC_TRACK_FIELD_THUMBNAIL_ID, MC_TRACK_FIELD_ALBUM, MC_TRACK_FIELD_ALBUM_ARTIST },
        [this, &context, owner, version = revision, origin, source](
            mc_result result, api::TrackPage page, std::string_view) {
            if (version != revision || result != MC_OK || !page.Size()) {
                return;
            }
            auto row = page.Track(0);
            auto text = row.Value(MC_TRACK_FIELD_THUMBNAIL_ID);
            int64_t cover = 0;
            if (text.empty() || std::from_chars(text.data(), text.data() + text.size(), cover).ec != std::errc() ||
                cover <= 0)
            {
                return;
            }
            auto file = CacheFile(source + "\n" + std::to_string(cover) + "\n" + std::string(row.Album()) + "\n" +
                std::string(row.AlbumArtist()));
            Decode(GetParent(owner), file, {}, [this, &context, owner, origin, version, file, cover] {
                struct Request {
                    Artwork& target;
                    HWND owner;
                    unsigned version;
                    fs::path file;
                };
                auto state = std::make_unique<Request>(Request { *this, owner, version, file });
                mc_request_id request = 0;
                auto r = mc_library_read_thumbnail_async(
                    context.Get(), origin->Get(), cover,
                    [](mc_result r, mc_byte_view data, const mc_error*, void* user) {
                        std::unique_ptr<Request> state(static_cast<Request*>(user));
                        if (r != MC_OK || state->version != state->target.revision || !data.length ||
                            data.length > Limit) {
                            return;
                        }
                        state->target.Decode(
                            GetParent(state->owner), state->file, Bytes(data.data, data.data + data.length));
                    },
                    state.get(), &request);
                if (r == MC_OK) {
                    state.release();
                }
            });
        });
}
void Artwork::Draw(HDC dc, RECT rect) {
    SetDCBrushColor(dc, Theme::Current().background);
    FillRect(dc, &rect, (HBRUSH) GetStockObject(DC_BRUSH));
    if (!image) {
        return;
    }
    int w = rect.right - rect.left, h = rect.bottom - rect.top;
    auto scale = std::min((double) w / image->GetWidth(), (double) h / image->GetHeight());
    int width = (int) (image->GetWidth() * scale), height = (int) (image->GetHeight() * scale);
    image->Draw(dc, rect.left + (w - width) / 2, rect.top + (h - height) / 2, width, height);
}
