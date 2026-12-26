#pragma once
#include "Controls/DxUi.RichImage.h"
#include <DxUi/RichImage.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <wil/com.h>
#include <wil/resource.h>
#include <wincodec.h>
namespace RichImageTests
{
using DxUi::RichText::RichImage;
using Pixels = RichImage;
inline HRESULT Decode(IWICImagingFactory* factory, std::span<const BYTE> encoded, std::shared_ptr<const RichImage>& output)
{
    return RichImage::Decode(factory, std::as_bytes(encoded), output);
}
inline void EncodeFrame(
    IWICImagingFactory* factory, IWICBitmapEncoder* encoder, REFGUID container, std::span<BYTE> pixels, unsigned width, unsigned height, unsigned orientation)
{
    wil::com_ptr<IWICBitmapFrameEncode> frame;
    wil::com_ptr<IPropertyBag2> options;
    THROW_IF_FAILED(encoder->CreateNewFrame(frame.put(), options.put()));
    THROW_IF_FAILED(frame->Initialize(options.get()));
    THROW_IF_FAILED(frame->SetSize(width, height));
    GUID format = GUID_WICPixelFormat32bppBGRA;
    THROW_IF_FAILED(frame->SetPixelFormat(&format));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(factory->CreateBitmapFromMemory(
        width, height, GUID_WICPixelFormat32bppBGRA, width * 4u, static_cast<UINT>(pixels.size()), pixels.data(), bitmap.put()));
    wil::com_ptr<IWICPalette> palette;
    if (container == GUID_ContainerFormatGif)
    {
        THROW_IF_FAILED(factory->CreatePalette(palette.put()));
        THROW_IF_FAILED(palette->InitializeFromBitmap(bitmap.get(), 256u, FALSE));
        THROW_IF_FAILED(frame->SetPalette(palette.get()));
    }
    wil::com_ptr<IWICFormatConverter> converter;
    THROW_IF_FAILED(factory->CreateFormatConverter(converter.put()));
    THROW_IF_FAILED(converter->Initialize(bitmap.get(), format, WICBitmapDitherTypeNone, palette.get(), 0.0, WICBitmapPaletteTypeCustom));
    if (container == GUID_ContainerFormatTiff)
    {
        wil::com_ptr<IWICMetadataQueryWriter> writer;
        THROW_IF_FAILED(frame->GetMetadataQueryWriter(writer.put()));
        wil::unique_prop_variant value;
        value.vt    = VT_UI2;
        value.uiVal = static_cast<USHORT>(orientation);
        THROW_IF_FAILED(writer->SetMetadataByName(L"/ifd/{ushort=274}", &value));
    }
    THROW_IF_FAILED(frame->WriteSource(converter.get(), nullptr));
    THROW_IF_FAILED(frame->Commit());
}
// Encodes the same pixels into every frame; a GIF of more than one frame is an animated container.
inline std::vector<BYTE> Encode(
    IWICImagingFactory* factory, REFGUID container, std::span<BYTE> pixels, unsigned width, unsigned height, unsigned orientation = 1u, unsigned frames = 1u)
{
    wil::com_ptr<IStream> stream;
    THROW_IF_FAILED(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
    wil::com_ptr<IWICBitmapEncoder> encoder;
    THROW_IF_FAILED(factory->CreateEncoder(container, nullptr, encoder.put()));
    THROW_IF_FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
    for (unsigned index = 0u; index < frames; ++index)
        EncodeFrame(factory, encoder.get(), container, pixels, width, height, orientation);
    THROW_IF_FAILED(encoder->Commit());
    HGLOBAL memory{};
    THROW_IF_FAILED(GetHGlobalFromStream(stream.get(), &memory));
    auto* bytes = static_cast<const BYTE*>(GlobalLock(memory));
    if (! bytes)
        throw std::runtime_error("encoded fixture memory");
    const auto unlock = wil::scope_exit([&] noexcept { GlobalUnlock(memory); });
    STATSTG stat{};
    THROW_IF_FAILED(stream->Stat(&stat, STATFLAG_NONAME));
    return std::vector<BYTE>(bytes, bytes + stat.cbSize.QuadPart);
}
// Walk only the generated fixture's GIF blocks; never scan for a separator
// inside palette/compressed bytes. This is an independent container fixture,
// not a second image decoder.
inline std::size_t GifDescriptor(std::span<const BYTE> bytes)
{
    if (bytes.size() < 13u)
        throw std::runtime_error("short generated GIF");
    std::size_t at = 13u;
    if (bytes[10] & 0x80u)
        at += 3u * (2u << (bytes[10] & 7u));
    while (at < bytes.size() && bytes[at] == 0x21u)
    {
        at += 2u;
        while (at < bytes.size() && bytes[at])
        {
            const auto count = bytes[at];
            at += static_cast<std::size_t>(count) + 1u;
        }
        ++at;
    }
    if (at + 10u > bytes.size() || bytes[at] != 0x2cu)
        throw std::runtime_error("generated GIF image descriptor");
    return at;
}
// Image decode scenarios (performance and motion plan W7.8), shaped for reuse by the rich-typing fixture: each holds
// encoded bytes and the exact premultiplied BGRA its decode must publish.
struct DecodeScenario
{
    std::string name;
    std::vector<BYTE> encoded;
    unsigned width{}, height{};
    std::vector<BYTE> expected;
    // Size of the first frame as decoded, before GIF canvas placement or EXIF orientation.
    std::size_t frameBytes{};
    // The decode contract permits one additional decoded-size buffer only for a transposing EXIF orientation of a
    // non-square image, which cannot be applied in place.
    bool extraDecoded{};
};
// Opaque, at most 128 distinct colours, so GIF palettes reproduce it exactly.
inline std::vector<BYTE> PatternPixels(unsigned width, unsigned height)
{
    std::vector<BYTE> pixels(static_cast<std::size_t>(width) * height * 4u);
    for (unsigned y = 0u; y < height; ++y)
        for (unsigned x = 0u; x < width; ++x)
        {
            auto* pixel = pixels.data() + (static_cast<std::size_t>(y) * width + x) * 4u;
            pixel[0]    = static_cast<BYTE>((x % 8u) * 32u);
            pixel[1]    = static_cast<BYTE>((y % 8u) * 32u);
            pixel[2]    = static_cast<BYTE>(((x / 8u + y / 8u) % 2u) * 128u);
            pixel[3]    = 255u;
        }
    return pixels;
}
// EXIF orientation as an independent oracle: transpose for 5-8, then mirror columns and/or rows.
inline std::vector<BYTE> Oriented(std::span<const std::byte> pixels, unsigned width, unsigned height, unsigned orientation)
{
    const bool transpose    = orientation >= 5u;
    const bool mirrorX      = orientation == 2u || orientation == 3u || orientation == 6u || orientation == 7u;
    const bool mirrorY      = orientation == 3u || orientation == 4u || orientation == 7u || orientation == 8u;
    const unsigned outWidth = transpose ? height : width, outHeight = transpose ? width : height;
    std::vector<BYTE> output(pixels.size());
    for (unsigned y = 0u; y < height; ++y)
        for (unsigned x = 0u; x < width; ++x)
        {
            const unsigned tx = transpose ? y : x, ty = transpose ? x : y;
            const unsigned dx = mirrorX ? outWidth - 1u - tx : tx, dy = mirrorY ? outHeight - 1u - ty : ty;
            for (unsigned channel = 0u; channel < 4u; ++channel)
                output[(static_cast<std::size_t>(dy) * outWidth + dx) * 4u + channel] =
                    std::to_integer<BYTE>(pixels[(static_cast<std::size_t>(y) * width + x) * 4u + channel]);
        }
    return output;
}
inline void InsertExifOrientation(std::vector<BYTE>& jpeg, unsigned orientation)
{
    const std::array<BYTE, 36u> exif{0xffu,
                                     0xe1u,
                                     0u,
                                     0x22u,
                                     'E',
                                     'x',
                                     'i',
                                     'f',
                                     0u,
                                     0u,
                                     'I',
                                     'I',
                                     0x2au,
                                     0u,
                                     8u,
                                     0u,
                                     0u,
                                     0u,
                                     1u,
                                     0u,
                                     0x12u,
                                     1u,
                                     3u,
                                     0u,
                                     1u,
                                     0u,
                                     0u,
                                     0u,
                                     static_cast<BYTE>(orientation),
                                     0u,
                                     0u,
                                     0u,
                                     0u,
                                     0u,
                                     0u,
                                     0u};
    jpeg.insert(jpeg.begin() + 2, exif.begin(), exif.end());
}
// (a) a small PNG, (b) JPEGs with EXIF orientation, transposing and not, square and not, and (c) an animated
// two-frame GIF whose first frame covers its canvas and one whose first frame is placed inside a larger canvas.
inline std::vector<DecodeScenario> DecodeScenarios(IWICImagingFactory* factory)
{
    std::vector<DecodeScenario> scenarios;
    auto png = PatternPixels(64u, 48u);
    scenarios.push_back({"png-64x48", Encode(factory, GUID_ContainerFormatPng, png, 64u, 48u), 64u, 48u, png, png.size(), false});
    for (const auto& [orientation, width, height] : {std::array{6u, 96u, 64u}, std::array{3u, 96u, 64u}, std::array{8u, 64u, 64u}})
    {
        auto pixels = PatternPixels(width, height);
        auto jpeg   = Encode(factory, GUID_ContainerFormatJpeg, pixels, width, height);
        // The oracle orients the decoder's own unoriented pixels of the same scan data.
        std::shared_ptr<const RichImage> unoriented;
        THROW_IF_FAILED(Decode(factory, jpeg, unoriented));
        InsertExifOrientation(jpeg, orientation);
        const bool transpose = orientation >= 5u;
        scenarios.push_back({"jpeg-" + std::to_string(width) + "x" + std::to_string(height) + "-orientation-" + std::to_string(orientation),
                             std::move(jpeg),
                             transpose ? height : width,
                             transpose ? width : height,
                             Oriented(unoriented->Pixels(), width, height, orientation),
                             pixels.size(),
                             transpose && width != height});
    }
    auto frame = PatternPixels(64u, 48u);
    auto gif   = Encode(factory, GUID_ContainerFormatGif, frame, 64u, 48u, 1u, 2u);
    scenarios.push_back({"gif-64x48-two-frames", gif, 64u, 48u, frame, frame.size(), false});
    // Place the first frame at (16, 12) of an 80x60 logical screen, touching its right and bottom edges; the second
    // frame stays at the origin.
    constexpr unsigned canvasWidth = 80u, canvasHeight = 60u, left = 16u, top = 12u;
    const auto descriptor = GifDescriptor(gif);
    gif[6]                = static_cast<BYTE>(canvasWidth);
    gif[7]                = 0u;
    gif[8]                = static_cast<BYTE>(canvasHeight);
    gif[9]                = 0u;
    gif[descriptor + 1u]  = static_cast<BYTE>(left);
    gif[descriptor + 2u]  = 0u;
    gif[descriptor + 3u]  = static_cast<BYTE>(top);
    gif[descriptor + 4u]  = 0u;
    std::array<BYTE, 4u> fill{};
    if (gif[10] & 0x80u)
    {
        const auto palette = 13u + static_cast<std::size_t>(gif[11]) * 3u;
        fill               = {gif[palette + 2u], gif[palette + 1u], gif[palette], 255u};
    }
    std::vector<BYTE> canvas(static_cast<std::size_t>(canvasWidth) * canvasHeight * 4u);
    for (unsigned y = 0u; y < canvasHeight; ++y)
        for (unsigned x = 0u; x < canvasWidth; ++x)
        {
            const bool inside = x >= left && x < left + 64u && y >= top && y < top + 48u;
            const auto* pixel = inside ? frame.data() + (static_cast<std::size_t>(y - top) * 64u + (x - left)) * 4u : fill.data();
            std::memcpy(canvas.data() + (static_cast<std::size_t>(y) * canvasWidth + x) * 4u, pixel, 4u);
        }
    scenarios.push_back({"gif-80x60-canvas-two-frames", std::move(gif), canvasWidth, canvasHeight, std::move(canvas), frame.size(), false});
    return scenarios;
}
// (d) an image at the 16 MiB encoded cap: a PNG of opaque noise padded after IEND to exactly MaximumEncodedBytes.
inline DecodeScenario EncodedCapScenario(IWICImagingFactory* factory)
{
    constexpr unsigned width = 2000u, height = 2000u;
    std::vector<BYTE> pixels(static_cast<std::size_t>(width) * height * 4u);
    std::uint32_t state = 0x2545f491u;
    for (std::size_t at = 0u; at < pixels.size(); at += 4u)
    {
        state           = state * 1664525u + 1013904223u;
        pixels[at]      = static_cast<BYTE>(state >> 24u);
        pixels[at + 1u] = static_cast<BYTE>(state >> 16u);
        pixels[at + 2u] = static_cast<BYTE>(state >> 8u);
        pixels[at + 3u] = 255u;
    }
    auto encoded = Encode(factory, GUID_ContainerFormatPng, pixels, width, height);
    if (encoded.size() > RichImage::MaximumEncodedBytes)
        throw std::runtime_error("encoded-cap fixture exceeds the cap");
    encoded.resize(RichImage::MaximumEncodedBytes, 0u);
    const auto bytes = pixels.size();
    return {"png-2000x2000-at-encoded-cap", std::move(encoded), width, height, std::move(pixels), bytes, false};
}
class FileReadFixture
{
public:
    FileReadFixture() noexcept : _previous(DxUi::RichText::Detail::testRichImageFileCalls), _previousFixture(active_)
    {
        _calls.read                                    = &Read;
        active_                                        = this;
        DxUi::RichText::Detail::testRichImageFileCalls = &_calls;
    }
    ~FileReadFixture()
    {
        DxUi::RichText::Detail::testRichImageFileCalls = _previous;
        active_                                        = _previousFixture;
    }
    FileReadFixture(const FileReadFixture&)            = delete;
    FileReadFixture& operator=(const FileReadFixture&) = delete;
    std::size_t reads{}, maximumRead{};
    bool fail{}, zero{};
    std::atomic_bool* cancel{};

private:
    static BOOL WINAPI Read(HANDLE file, LPVOID bytes, DWORD count, LPDWORD read, LPOVERLAPPED overlapped)
    {
        ++active_->reads;
        active_->maximumRead = std::max(active_->maximumRead, static_cast<std::size_t>(count));
        if (active_->fail)
        {
            SetLastError(ERROR_READ_FAULT);
            return FALSE;
        }
        if (active_->zero)
        {
            *read = 0u;
            return TRUE;
        }
        const auto result = ReadFile(file, bytes, count, read, overlapped);
        if (active_->cancel)
            active_->cancel->store(true, std::memory_order_relaxed);
        return result;
    }
    DxUi::RichText::Detail::RichImageFileCalls _calls;
    const DxUi::RichText::Detail::RichImageFileCalls* _previous;
    FileReadFixture* _previousFixture;
    inline static thread_local FileReadFixture* active_{};
};
template <typename Check> inline void Files(IWICImagingFactory* factory, std::span<const BYTE> encoded, Check&& check)
{
    std::array<wchar_t, MAX_PATH> temp{};
    const auto count = GetTempPathW(static_cast<DWORD>(temp.size()), temp.data());
    check(count && count < temp.size(), "image fixture has a bounded real temporary directory");
    GUID id{};
    THROW_IF_FAILED(CoCreateGuid(&id));
    std::array<wchar_t, 40u> guid{};
    check(StringFromGUID2(id, guid.data(), static_cast<int>(guid.size())) > 0, "image fixture has unique owned file identity");
    std::wstring path(temp.data(), count);
    path.append(L"DxUi-image-\u6771\U0001f600-").append(guid.data()).append(L".png");
    bool created{};
    const auto cleanup = wil::scope_exit([&] noexcept
    {
        if (created)
            DeleteFileW(path.c_str());
    });
    wil::unique_hfile file(
        CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr));
    check(static_cast<bool>(file), "image fixture creates its own Unicode file without replacing another file");
    created = true;
    DWORD written{};
    check(WriteFile(file.get(), encoded.data(), static_cast<DWORD>(encoded.size()), &written, nullptr) && written == encoded.size(),
          "image fixture writes complete native PNG bytes");
    std::shared_ptr<const RichImage> image;
    check(RichImage::LoadFile(factory, path, image) == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) && ! image,
          "image loading refuses an existing concurrent writer");
    file.reset();
    THROW_IF_FAILED(RichImage::LoadFile(factory, path, image));
    check(image->Width() == 2u && image->Height() == 3u, "absolute supplementary-Unicode file path decodes without a process CWD");
    const auto held = image;
    check(RichImage::LoadFile(factory, L"relative.png", image) == E_INVALIDARG && image == held, "relative file loading cannot depend on CWD");
    check(RichImage::LoadFile(factory, path + L".missing", image) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) && image == held,
          "missing image preserves immutable resource");
    FileReadFixture transport;
    transport.fail = true;
    check(RichImage::LoadFile(factory, path, image) == HRESULT_FROM_WIN32(ERROR_READ_FAULT) && image == held,
          "real-file read failure publishes no partial pixels");
    transport.fail = false;
    transport.zero = true;
    check(RichImage::LoadFile(factory, path, image) == HRESULT_FROM_WIN32(ERROR_HANDLE_EOF) && image == held, "premature EOF cannot publish a partial source");
    transport.zero = false;
    file.reset(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY, nullptr));
    check(static_cast<bool>(file), "image fixture opens only its existing source for padding");
    LARGE_INTEGER padded{};
    padded.QuadPart = 131072;
    check(SetFilePointerEx(file.get(), padded, nullptr, FILE_BEGIN) && SetEndOfFile(file.get()), "image fixture provides multiple physical read chunks");
    file.reset();
    std::atomic_bool cancel{false};
    transport.cancel = &cancel;
    transport.reads  = 0u;
    check(RichImage::LoadFile(factory, path, image, &cancel) == HRESULT_FROM_WIN32(ERROR_CANCELLED) && image == held && transport.reads == 1u &&
              transport.maximumRead <= 65536u,
          "cancellation between bounded real reads stops before remaining I/O/decode/publication");
    transport.cancel = nullptr;
    file.reset(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY, nullptr));
    padded.QuadPart = static_cast<LONGLONG>(RichImage::MaximumEncodedBytes) + 1;
    check(file && SetFilePointerEx(file.get(), padded, nullptr, FILE_BEGIN) && SetEndOfFile(file.get()), "image fixture declares an oversized file");
    file.reset();
    transport.reads = 0u;
    check(RichImage::LoadFile(factory, path, image) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && image == held && ! transport.reads,
          "oversized image file is rejected before reading or decoding");
}
// The size DecodeSvg gives an image from its root element. A zero size means that the document is refused.
template <typename Check> inline void SvgRootSizes(Check&& check)
{
    struct Root
    {
        std::string attributes;
        unsigned width{}, height{};
    };
    const Root roots[] = {{"width='30' height='15'", 30u, 15u},
                          {"width='1in' height='72pt' viewBox='0 0 20 10'", 96u, 96u},
                          {"viewBox='0 0 20 10'", 20u, 10u},
                          {"width='4096' height='1024'", 2048u, 512u},
                          {"width='10%' height='10' viewBox='0 0 20 10'", 20u, 10u},
                          // Too large for a float as written, and too large only once its unit scales it.
                          {"width='1e39' height='10' viewBox='0 0 20 10'", 20u, 10u},
                          {"width='1e37in' height='10' viewBox='0 0 20 10'", 20u, 10u},
                          {"width='10' height='3e38pt' viewBox='0 0 20 10'", 20u, 10u},
                          {"width='1e38mm' height='1e38cm' viewBox='0 0 20 10'", 20u, 10u},
                          {"width='1e37in' height='10'", 0u, 0u},
                          // The four XML spaces around a length, longer padding than a length itself may be included.
                          {"width=' 100px ' height='50' viewBox='0 0 20 10'", 100u, 50u},
                          {"width=' 100px ' height='50'", 100u, 50u},
                          {"width='\t100px\r\n' height='\n 50 \t'", 100u, 50u},
                          {"width='" + std::string(60u, ' ') + "100px' height='50'", 100u, 50u},
                          {"width='   ' height='50' viewBox='0 0 20 10'", 20u, 10u},
                          {"width='100 px' height='50' viewBox='0 0 20 10'", 20u, 10u},
                          // A guard, not a corrected fault: the ASCII profile refuses U+0130 before any length is read.
                          {"width='10\xc4\xb0' height='50' viewBox='0 0 20 10'", 0u, 0u}};
    std::string failures;
    for (const auto& root : roots)
    {
        const auto svg = "<svg xmlns='http://www.w3.org/2000/svg' " + root.attributes + "/>";
        std::shared_ptr<const RichImage> image;
        const auto result = RichImage::DecodeSvg(std::as_bytes(std::span(svg)), image);
        const auto width  = image ? image->Width() : 0u;
        const auto height = image ? image->Height() : 0u;
        if (SUCCEEDED(result) == (root.width != 0u) && width == root.width && height == root.height)
            continue;
        failures += "\n  <svg " + root.attributes + "> gives " + std::to_string(width) + "x" + std::to_string(height) + ", expected " +
                    std::to_string(root.width) + "x" + std::to_string(root.height);
    }
    check(failures.empty(), ("an SVG image takes its size from its root lengths, or from its viewBox where one gives none" + failures).c_str());
}
template <typename Check> inline void Core(Check&& check)
{
    SvgRootSizes(check);
    const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    check(SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE, "image decoder initializes or borrows its caller COM apartment");
    const auto apartment = wil::scope_exit([&] noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> factory;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())));
    constexpr std::string_view svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 10 10'><rect width='10' height='10' fill='#f00'/></svg>";
    std::shared_ptr<const RichImage> vectorImage;
    check(SUCCEEDED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(svg)), vectorImage)) && vectorImage &&
              vectorImage->SvgBytes().size() == svg.size() && vectorImage->Pixels().empty(),
          "bounded SVG publishes immutable bytes without raster decoding");
    const auto retained = vectorImage;
    for (const std::string_view invalid : {"<!DOCTYPE svg [<!ENTITY x SYSTEM 'file:///x'>]><svg xmlns='http://www.w3.org/2000/svg'>&x;</svg>",
                                           "<svg xmlns='http://www.w3.org/2000/svg'><use href='#x'/></svg>",
                                           "<svg xmlns='http://www.w3.org/2000/svg'><image href='file:///x'/></svg>",
                                           "<svg xmlns='http://www.w3.org/2000/svg'><path fill='url(https://example.invalid/x)'/></svg>",
                                           "<svg xmlns='http://www.w3.org/2000/svg'><style>rect{fill:red}</style></svg>",
                                           "<svg xmlns='http://www.w3.org/2000/svg'><animate attributeName='x'/></svg>"})
        check(FAILED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(invalid)), vectorImage)) && vectorImage == retained,
              "unsafe SVG constructs are rejected without replacing the prior resource");
    std::atomic_bool svgCancelled{true};
    check(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(svg)), vectorImage, &svgCancelled) == HRESULT_FROM_WIN32(ERROR_CANCELLED) &&
              vectorImage == retained,
          "cancellation retains the previous immutable image");
    std::string oversizedSvg(RichImage::MaximumSvgBytes + 1u, 'x');
    check(FAILED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(oversizedSvg)), vectorImage)) && vectorImage == retained,
          "SVG encoded bytes are bounded before parsing");
    std::string deepSvg("<svg xmlns='http://www.w3.org/2000/svg'>");
    for (unsigned index = 0u; index < RichImage::MaximumSvgDepth; ++index)
        deepSvg += "<g>";
    for (unsigned index = 0u; index < RichImage::MaximumSvgDepth; ++index)
        deepSvg += "</g>";
    deepSvg += "</svg>";
    check(FAILED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(deepSvg)), vectorImage)) && vectorImage == retained,
          "SVG nesting has a finite admission ceiling");
    std::string pathSvg("<svg xmlns='http://www.w3.org/2000/svg'><path d='");
    pathSvg.append(RichImage::MaximumSvgPathUnits + 1u, '0');
    pathSvg += "'/></svg>";
    check(FAILED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(pathSvg)), vectorImage)) && vectorImage == retained,
          "aggregate SVG path data has a finite admission ceiling");
    std::string manySvg("<svg xmlns='http://www.w3.org/2000/svg'>");
    for (unsigned index = 0u; index < RichImage::MaximumSvgElements; ++index)
        manySvg += "<rect/>";
    manySvg += "</svg>";
    check(FAILED(RichImage::CreateSvg(10u, 10u, std::as_bytes(std::span(manySvg)), vectorImage)) && vectorImage == retained,
          "SVG element count has a finite admission ceiling");
    std::array<BYTE, 24u> source{};
    for (unsigned i = 0u; i < 6u; ++i)
    {
        source[i * 4u]      = static_cast<BYTE>((i + 1u) * 30u);
        source[i * 4u + 3u] = 255u;
    }
    std::shared_ptr<const Pixels> output;
    for (const auto& type : {GUID_ContainerFormatBmp, GUID_ContainerFormatGif, GUID_ContainerFormatTiff})
    {
        const auto encoded = Encode(factory.get(), type, source, 2u, 3u);
        THROW_IF_FAILED(Decode(factory.get(), encoded, output));
        check(output->Width() == 2u && output->Height() == 3u &&
                  std::equal(source.begin(), source.end(), output->Pixels().begin(), [](BYTE a, std::byte b) { return a == std::to_integer<BYTE>(b); }),
              "lossless built-in bitmap/GIF/TIFF decoder fixture");
    }
    constexpr unsigned expected[8][6] = {{1, 2, 3, 4, 5, 6},
                                         {2, 1, 4, 3, 6, 5},
                                         {6, 5, 4, 3, 2, 1},
                                         {5, 6, 3, 4, 1, 2},
                                         {1, 3, 5, 2, 4, 6},
                                         {5, 3, 1, 6, 4, 2},
                                         {6, 4, 2, 5, 3, 1},
                                         {2, 4, 6, 1, 3, 5}};
    for (unsigned orientation = 1u; orientation <= 8u; ++orientation)
    {
        const auto encoded = Encode(factory.get(), GUID_ContainerFormatTiff, source, 2u, 3u, orientation);
        THROW_IF_FAILED(Decode(factory.get(), encoded, output));
        check(output->Width() == (orientation >= 5u ? 3u : 2u), "TIFF metadata changes actual decoded dimensions");
        for (unsigned i = 0u; i < 6u; ++i)
            check(std::to_integer<unsigned>(output->Pixels()[i * 4u]) == expected[orientation - 1u][i] * 30u,
                  "TIFF EXIF metadata matches independent orientation pixels");
    }
    {
        auto jpeg = Encode(factory.get(), GUID_ContainerFormatJpeg, source, 2u, 3u);
        check(jpeg.size() > 2u && jpeg[0u] == 0xffu && jpeg[1u] == 0xd8u, "WIC encodes a real JPEG fixture");
        std::shared_ptr<const RichImage> unrotated;
        THROW_IF_FAILED(Decode(factory.get(), jpeg, unrotated));
        constexpr std::array<BYTE, 36u> exif{0xffu, 0xe1u, 0u,    0x22u, 'E', 'x', 'i', 'f', 0u, 0u, 'I', 'I', 0x2au, 0u, 8u, 0u, 0u, 0u,
                                             1u,    0u,    0x12u, 1u,    3u,  0u,  1u,  0u,  0u, 0u, 6u,  0u,  0u,    0u, 0u, 0u, 0u, 0u};
        jpeg.insert(jpeg.begin() + 2, exif.begin(), exif.end());
        wil::com_ptr<IWICStream> stream;
        THROW_IF_FAILED(factory->CreateStream(stream.put()));
        THROW_IF_FAILED(stream->InitializeFromMemory(jpeg.data(), static_cast<DWORD>(jpeg.size())));
        wil::com_ptr<IWICBitmapDecoder> decoder;
        THROW_IF_FAILED(factory->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()));
        wil::com_ptr<IWICBitmapFrameDecode> frame;
        THROW_IF_FAILED(decoder->GetFrame(0u, frame.put()));
        wil::com_ptr<IWICMetadataQueryReader> metadata;
        THROW_IF_FAILED(frame->GetMetadataQueryReader(metadata.put()));
        wil::unique_prop_variant value;
        THROW_IF_FAILED(metadata->GetMetadataByName(L"/app1/ifd/{ushort=274}", &value));
        check(value.vt == VT_UI2 && value.uiVal == 6u, "WIC reads the actual JPEG APP1 orientation tag");
        THROW_IF_FAILED(Decode(factory.get(), jpeg, output));
        check(unrotated->Width() == 2u && unrotated->Height() == 3u && output->Width() == 3u && output->Height() == 2u,
              "JPEG orientation six rotates the decoded dimensions");
        for (unsigned y = 0u; y < 2u; ++y)
            for (unsigned x = 0u; x < 3u; ++x)
                for (unsigned channel = 0u; channel < 4u; ++channel)
                {
                    const auto actual          = std::to_integer<int>(output->Pixels()[(y * 3u + x) * 4u + channel]);
                    const auto baselineChannel = std::to_integer<int>(unrotated->Pixels()[((2u - x) * 2u + y) * 4u + channel]);
                    check(std::abs(actual - baselineChannel) <= 2, "rotated JPEG pixels match the independently decoded unoriented baseline");
                }
    }
    {
        auto encoded = Encode(factory.get(), GUID_ContainerFormatTiff, source, 2u, 3u, 6u);
        check(encoded.size() >= 8u && encoded[0] == 'I' && encoded[1] == 'I', "metadata fixture uses little-endian TIFF");
        const auto read16 = [&](std::size_t at) { return unsigned(encoded[at]) | (unsigned(encoded[at + 1u]) << 8u); };
        const auto read32 = [&](std::size_t at) { return read16(at) | (read16(at + 2u) << 16u); };
        const auto ifd    = static_cast<std::size_t>(read32(4u));
        check(ifd + 2u <= encoded.size(), "metadata fixture has a bounded IFD");
        const auto count = read16(ifd);
        check(count <= (encoded.size() - ifd - 2u) / 12u, "metadata fixture entries fit within the encoded TIFF");
        bool changed{};
        for (std::size_t index = 0u; index < count; ++index)
        {
            const auto entry = ifd + 2u + index * 12u;
            if (read16(entry) == 274u)
            {
                check(read16(entry + 2u) == 3u && read32(entry + 4u) == 1u, "orientation starts as one unsigned SHORT");
                encoded[entry + 2u] = 8u; // TIFF SSHORT, not the EXIF unsigned SHORT.
                encoded[entry + 3u] = 0u;
                changed             = true;
                break;
            }
        }
        check(changed, "actual WIC-encoded TIFF contains an orientation entry");
        wil::com_ptr<IWICStream> stream;
        THROW_IF_FAILED(factory->CreateStream(stream.put()));
        THROW_IF_FAILED(stream->InitializeFromMemory(encoded.data(), static_cast<DWORD>(encoded.size())));
        wil::com_ptr<IWICBitmapDecoder> decoder;
        THROW_IF_FAILED(factory->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()));
        wil::com_ptr<IWICBitmapFrameDecode> frame;
        THROW_IF_FAILED(decoder->GetFrame(0u, frame.put()));
        wil::com_ptr<IWICMetadataQueryReader> metadata;
        THROW_IF_FAILED(frame->GetMetadataQueryReader(metadata.put()));
        wil::unique_prop_variant value;
        const HRESULT metadataResult = metadata->GetMetadataByName(L"/ifd/{ushort=274}", &value);
        check(FAILED(metadataResult) || (value.vt != VT_UI1 && value.vt != VT_UI2 && value.vt != VT_UI4 && value.vt != VT_BOOL),
              "actual WIC metadata returns an unsupported orientation type or metadata error");
        THROW_IF_FAILED(Decode(factory.get(), encoded, output));
        check(output->Width() == 2u && output->Height() == 3u && std::to_integer<unsigned>(output->Pixels()[0u]) == 30u &&
                  std::to_integer<unsigned>(output->Pixels()[20u]) == 180u,
              "invalid optional orientation preserves decodable unrotated TIFF pixels");
    }
    std::array<BYTE, 256u> solid{};
    for (unsigned i = 0u; i < 64u; ++i)
    {
        solid[i * 4u]      = 224u;
        solid[i * 4u + 1u] = 160u;
        solid[i * 4u + 2u] = 80u;
        solid[i * 4u + 3u] = 255u;
    }
    const auto encoded = Encode(factory.get(), GUID_ContainerFormatJpeg, solid, 8u, 8u);
    THROW_IF_FAILED(Decode(factory.get(), encoded, output));
    check(output->Width() == 8u && output->Height() == 8u, "JPEG dimensions");
    for (unsigned i = 0u; i < 64u; ++i)
        for (unsigned c = 0u; c < 4u; ++c)
            check(std::abs(int(std::to_integer<unsigned>(output->Pixels()[i * 4u + c])) - int(solid[i * 4u + c])) <= 3,
                  "known solid JPEG pixel/color tolerance");
    const auto png = Encode(factory.get(), GUID_ContainerFormatPng, source, 2u, 3u);
    THROW_IF_FAILED(Decode(factory.get(), png, output));
    check(std::equal(source.begin(), source.end(), output->Pixels().begin(), [](BYTE a, std::byte b) { return a == std::to_integer<BYTE>(b); }),
          "PNG lossless source pixels");
    source[0]        = 255u;
    source[3]        = 128u;
    const auto alpha = Encode(factory.get(), GUID_ContainerFormatPng, source, 2u, 3u);
    THROW_IF_FAILED(Decode(factory.get(), alpha, output));
    check(output->Pixels()[0] == std::byte(128u) && output->Pixels()[3] == std::byte(128u), "PNG alpha is premultiplied before publication");
    const auto held = output;
    for (std::size_t size = 1u; size < 32u; ++size)
        check(FAILED(Decode(factory.get(), std::span(png).first(std::min(size, png.size())), output)) && output == held,
              "truncated image data never replaces immutable output");
    std::atomic_bool cancelled{true};
    check(RichImage::Decode(factory.get(), std::as_bytes(std::span(png)), output, &cancelled) == HRESULT_FROM_WIN32(ERROR_CANCELLED) && output == held,
          "canceled decode preserves its prior resource");
    check(RichImage::CreatePbgra(2u, 3u, std::as_bytes(std::span(source)), output) == E_INVALIDARG && output == held,
          "non-premultiplied caller pixels are rejected");
    check(RichImage::CreatePbgra(4096u, 1025u, {}, output) == E_INVALIDARG && output == held, "decoded pixel capacity is checked before allocation");
    std::vector<std::byte> oversized(RichImage::MaximumEncodedBytes + 1u);
    check(RichImage::Decode(factory.get(), oversized, output) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && output == held,
          "encoded byte capacity is checked before decode");
    source[0]             = 30u;
    source[3]             = 255u;
    auto gif              = Encode(factory.get(), GUID_ContainerFormatGif, source, 2u, 3u);
    const auto descriptor = GifDescriptor(gif);
    gif[6]                = 4u;
    gif[7]                = 0u;
    gif[8]                = 5u;
    gif[9]                = 0u;
    gif[descriptor + 1u] = gif[descriptor + 3u] = 1u;
    gif[descriptor + 2u] = gif[descriptor + 4u] = 0u;
    THROW_IF_FAILED(Decode(factory.get(), gif, output));
    check(output->Width() == 4u && output->Height() == 5u, "partial GIF first frame uses its logical canvas and offsets");
    std::array<std::byte, 4u> fill{};
    if (gif[10] & 0x80u)
    {
        const auto palette = 13u + static_cast<std::size_t>(gif[11]) * 3u;
        check(palette + 3u <= descriptor, "generated GIF background palette lies before its descriptor");
        fill = {{std::byte(gif[palette + 2u]), std::byte(gif[palette + 1u]), std::byte(gif[palette]), std::byte(255u)}};
    }
    for (unsigned y = 0u; y < 5u; ++y)
        for (unsigned x = 0u; x < 4u; ++x)
        {
            const auto pixel = output->Pixels().subspan((static_cast<std::size_t>(y) * 4u + x) * 4u, 4u);
            if (x >= 1u && x < 3u && y >= 1u && y < 4u)
                check(std::to_integer<unsigned>(pixel[0]) == ((y - 1u) * 2u + x) * 30u && pixel[3] == std::byte(255u),
                      "partial GIF frame is composited at the declared pixel offset");
            else
                check(std::equal(fill.begin(), fill.end(), pixel.begin()), "partial GIF background matches global-palette/transparent canvas policy");
        }
    // Turn one known palette colour transparent without using the decoder to
    // construct the oracle. Both its frame pixel and uncovered canvas must be
    // transparent black after premultiplied materialization.
    auto transparentGif     = gif;
    const auto paletteStart = (gif[10] & 0x80u) ? 13u : descriptor + 10u;
    const auto paletteCount = 2u << ((gif[10] & 0x80u) ? (gif[10] & 7u) : (gif[descriptor + 9u] & 7u));
    check((gif[10] & 0x80u) || (gif[descriptor + 9u] & 0x80u), "transparent GIF fixture has an explicit palette");
    unsigned transparentIndex = paletteCount;
    for (unsigned index = 0u; index < paletteCount; ++index)
        if (gif[paletteStart + index * 3u] == 0u && gif[paletteStart + index * 3u + 1u] == 0u && gif[paletteStart + index * 3u + 2u] == 30u)
        {
            transparentIndex = index;
            break;
        }
    check(transparentIndex < paletteCount, "transparent fixture finds its independently known first colour");
    std::size_t extension = 13u + ((gif[10] & 0x80u) ? 3u * (2u << (gif[10] & 7u)) : 0u);
    bool changedControl{};
    while (extension < descriptor)
    {
        check(gif[extension] == 0x21u, "generated GIF contains only extension blocks before its first frame");
        if (gif[extension + 1u] == 0xf9u && gif[extension + 2u] == 4u)
        {
            transparentGif[extension + 3u] |= 1u;
            transparentGif[extension + 6u] = static_cast<BYTE>(transparentIndex);
            changedControl                 = true;
        }
        extension += 2u;
        while (gif[extension])
            extension += static_cast<std::size_t>(gif[extension]) + 1u;
        ++extension;
    }
    if (! changedControl)
    {
        const std::array<BYTE, 8u> control{0x21u, 0xf9u, 4u, 1u, 0u, 0u, static_cast<BYTE>(transparentIndex), 0u};
        transparentGif.insert(transparentGif.begin() + static_cast<std::ptrdiff_t>(descriptor), control.begin(), control.end());
    }
    THROW_IF_FAILED(Decode(factory.get(), transparentGif, output));
    for (unsigned y = 0u; y < 5u; ++y)
        for (unsigned x = 0u; x < 4u; ++x)
        {
            const auto pixel   = output->Pixels().subspan((static_cast<std::size_t>(y) * 4u + x) * 4u, 4u);
            const bool visible = x >= 1u && x < 3u && y >= 1u && y < 4u && (x != 1u || y != 1u);
            if (visible)
                check(std::to_integer<unsigned>(pixel[0]) == ((y - 1u) * 2u + x) * 30u && pixel[1] == std::byte{} && pixel[2] == std::byte{} &&
                          pixel[3] == std::byte(255u),
                      "transparent GIF retains every independently known opaque frame colour");
            else
                check(std::ranges::all_of(pixel, [](auto channel) { return channel == std::byte{}; }),
                      "transparent frame colour and uncovered GIF canvas materialize transparent black");
        }
    Files(factory.get(), png, check);
}
} // namespace RichImageTests
