#include "stdafx.h"
#include "xrMp4Surface.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <algorithm>
#include <emmintrin.h>

#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

using Microsoft::WRL::ComPtr;

namespace
{
constexpr DWORD VideoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD AllStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
constexpr LONGLONG TicksPerMillisecond = 10000;

struct ComApartment
{
	const HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
	bool Ready() const { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
};

template <typename T>
T MediaFunction(HMODULE module, LPCSTR name)
{
	return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

struct VideoColors
{
	int yOffset = 16;
	int yScale = 298;
	int redV = 459;
	int greenU = 55;
	int greenV = 136;
	int blueU = 541;

	void Set(IMFMediaType* type, bool hd)
	{
		const auto matrix = MFGetAttributeUINT32(type, MF_MT_YUV_MATRIX,
			hd ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601);
		const bool full = MFGetAttributeUINT32(type, MF_MT_VIDEO_NOMINAL_RANGE,
			MFNominalRange_16_235) == MFNominalRange_0_255;
		const bool bt601 = matrix == MFVideoTransferMatrix_BT601 || (matrix == MFVideoTransferMatrix_Unknown && !hd);
		if (full)
		{
			yOffset = 0;
			yScale = 256;
		}
		redV = bt601 ? (full ? 359 : 409) : (full ? 403 : 459);
		greenU = bt601 ? (full ? 88 : 100) : (full ? 48 : 55);
		greenV = bt601 ? (full ? 183 : 208) : (full ? 120 : 136);
		blueU = bt601 ? (full ? 454 : 516) : (full ? 475 : 541);
	}
};

u32 PackPixel(int y, int red, int green, int blue, u32 redShift, u32 blueShift)
{
	const auto channel = [](int value) { return static_cast<u32>(std::min(std::max(value >> 8, 0), 255)); };
	return (channel(y + red) << redShift) | (channel(y + green) << 8) | (channel(y + blue) << blueShift) | 0xFF000000;
}

// NV12 shares one UV pair among four pixels. Convert eight luma samples per row with SSE2.
struct VideoColorVectors
{
	const __m128i zero = _mm_setzero_si128();
	const __m128i alpha = _mm_set1_epi8(-1);
	const __m128i chromaOffset = _mm_set1_epi16(128);
	const __m128i byteMask = _mm_set1_epi16(255);
	const __m128i rounding = _mm_set1_epi16(32);
	__m128i yOffset, yScale, redV, greenU, greenV, blueU;
	bool redFirst;

	VideoColorVectors(const VideoColors& colors, bool redFirst) :
		yOffset(_mm_set1_epi16(static_cast<short>(colors.yOffset))),
		yScale(Coefficient(colors.yScale)), redV(Coefficient(colors.redV)),
		greenU(Coefficient(colors.greenU)), greenV(Coefficient(colors.greenV)),
		blueU(Coefficient(colors.blueU)), redFirst(redFirst) {}

	static __m128i Coefficient(int value) { return _mm_set1_epi16(static_cast<short>((value + 2) / 4)); }

	void Convert(const BYTE* y, u32* out, const __m128i& r, const __m128i& g, const __m128i& b) const
	{
		const auto luma = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(y)), zero);
		const auto scaled = _mm_add_epi16(_mm_mullo_epi16(_mm_sub_epi16(luma, yOffset), yScale), rounding);
		const auto red = _mm_srai_epi16(_mm_adds_epi16(scaled, r), 6);
		const auto green = _mm_srai_epi16(_mm_adds_epi16(scaled, g), 6);
		const auto blue = _mm_srai_epi16(_mm_adds_epi16(scaled, b), 6);
		const auto first = _mm_packus_epi16(redFirst ? red : blue, zero);
		const auto last = _mm_packus_epi16(redFirst ? blue : red, zero);
		const auto firstPair = _mm_unpacklo_epi8(first, _mm_packus_epi16(green, zero));
		const auto lastPair = _mm_unpacklo_epi8(last, alpha);
		_mm_storeu_si128(reinterpret_cast<__m128i*>(out), _mm_unpacklo_epi16(firstPair, lastPair));
		_mm_storeu_si128(reinterpret_cast<__m128i*>(out + 4), _mm_unpackhi_epi16(firstPair, lastPair));
	}

	void ConvertPair(const BYTE* uv, const BYTE* y, u32* out, const BYTE* nextY, u32* nextOut) const
	{
		const auto chroma = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(uv));
		const auto uHalf = _mm_sub_epi16(_mm_and_si128(chroma, byteMask), chromaOffset);
		const auto vHalf = _mm_sub_epi16(_mm_srli_epi16(chroma, 8), chromaOffset);
		const auto u = _mm_unpacklo_epi16(uHalf, uHalf);
		const auto v = _mm_unpacklo_epi16(vHalf, vHalf);
		const auto r = _mm_mullo_epi16(v, redV);
		const auto g = _mm_sub_epi16(zero, _mm_add_epi16(_mm_mullo_epi16(u, greenU), _mm_mullo_epi16(v, greenV)));
		const auto b = _mm_mullo_epi16(u, blueU);
		Convert(y, out, r, g, b);
		Convert(nextY, nextOut, r, g, b);
	}
};
}

struct CMp4Surface::Decoder
{
	HMODULE platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	HMODULE readWrite = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	decltype(&MFShutdown) shutdown = MediaFunction<decltype(shutdown)>(platform, "MFShutdown");
	bool started = false;
	ComPtr<IMFSourceReader> reader;
	ComPtr<IMFSample> nextFrame;
	ComPtr<IMFSample> frame;
	u32 width = 0;
	u32 height = 0;
	LONGLONG firstTime = -1;
	LONGLONG nextTime = 0;
	LONGLONG endTime = 0;
	LONGLONG frameDuration = 33 * TicksPerMillisecond;
	u32 stride = 0;
	VideoColors colors;
	bool eof = false;

	~Decoder()
	{
		ComApartment apartment;
		frame.Reset();
		nextFrame.Reset();
		reader.Reset();
		if (started)
			shutdown();
		if (readWrite)
			FreeLibrary(readWrite);
		if (platform)
			FreeLibrary(platform);
	}

	HRESULT Open(LPCWSTR path)
	{
		const auto startup = MediaFunction<decltype(&MFStartup)>(platform, "MFStartup");
		const auto createType = MediaFunction<decltype(&MFCreateMediaType)>(platform, "MFCreateMediaType");
		const auto openReader = MediaFunction<decltype(&MFCreateSourceReaderFromURL)>(readWrite, "MFCreateSourceReaderFromURL");
		if (!startup || !shutdown || !createType || !openReader)
			return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);

		HRESULT result = startup(MF_VERSION, MFSTARTUP_FULL);
		started = SUCCEEDED(result);
		if (SUCCEEDED(result)) result = openReader(path, nullptr, &reader);
		if (SUCCEEDED(result)) result = reader->SetStreamSelection(AllStreams, FALSE);
		if (SUCCEEDED(result)) result = reader->SetStreamSelection(VideoStream, TRUE);

		ComPtr<IMFMediaType> type;
		if (SUCCEEDED(result)) result = createType(&type);
		if (SUCCEEDED(result)) result = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		if (SUCCEEDED(result)) result = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
		if (SUCCEEDED(result)) result = reader->SetCurrentMediaType(VideoStream, nullptr, type.Get());
		if (SUCCEEDED(result)) result = reader->GetCurrentMediaType(VideoStream, type.ReleaseAndGetAddressOf());
		if (SUCCEEDED(result)) result = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
		if (FAILED(result)) return result;
		if (!width || !height || width > 8192 || height > 8192 || ((width | height) & 1)) return E_INVALIDARG;

		stride = MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width);
		ComPtr<IMFMediaType> native;
		if (SUCCEEDED(reader->GetNativeMediaType(VideoStream, 0, &native)))
			colors.Set(native.Get(), height >= 720);
		UINT32 numerator = 0;
		UINT32 denominator = 0;
		if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &numerator, &denominator)) && numerator && denominator)
			frameDuration = 10000000LL * denominator / numerator;

		for (int i = 0; i < 8 && !nextFrame && !eof && SUCCEEDED(result); ++i)
			result = ReadNext();
		return SUCCEEDED(result) && !nextFrame ? E_FAIL : result;
	}

	HRESULT ReadNext()
	{
		DWORD flags = 0;
		HRESULT result = reader->ReadSample(VideoStream, 0, nullptr, &flags, &nextTime, &nextFrame);
		if (FAILED(result)) return result;
		if (flags & MF_SOURCE_READERF_ERROR) return E_FAIL;
		if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)
		{
			ComPtr<IMFMediaType> type;
			GUID format{};
			UINT32 newWidth = 0;
			UINT32 newHeight = 0;
			result = reader->GetCurrentMediaType(VideoStream, &type);
			if (SUCCEEDED(result)) result = type->GetGUID(MF_MT_SUBTYPE, &format);
			if (SUCCEEDED(result)) result = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &newWidth, &newHeight);
			if (FAILED(result) || format != MFVideoFormat_NV12 || newWidth != width || newHeight != height)
				return E_FAIL;
			stride = MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, width);
		}

		eof = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
		if (nextFrame)
		{
			// MP4 edit lists may give the first decoded frame a non-zero timestamp.
			if (firstTime < 0) firstTime = nextTime;
			nextTime = nextTime > firstTime ? nextTime - firstTime : 0;
			LONGLONG duration = 0;
			if (FAILED(nextFrame->GetSampleDuration(&duration)) || duration <= 0)
				duration = frameDuration;
			endTime = nextTime + duration;
		}
		return S_OK;
	}

	HRESULT Rewind()
	{
		nextFrame.Reset();
		eof = false;
		endTime = 0;
		PROPVARIANT position{};
		position.vt = VT_I8;
		return reader->SetCurrentPosition(GUID_NULL, position);
	}
};

CMp4Surface::CMp4Surface() : m_decoder(nullptr) {}

CMp4Surface::~CMp4Surface()
{
	xr_delete(m_decoder);
}

bool CMp4Surface::Find(string_path& path, LPCSTR name)
{
	if (!FS.exist(path, "$game_textures$", name, ".mp4"))
		return false;
	// The URL reader streams loose files without loading the complete movie into memory.
	const DWORD attributes = GetFileAttributesA(path);
	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

bool CMp4Surface::Load(LPCSTR path)
{
	ComApartment apartment;
	if (!apartment.Ready()) return false;

	wchar_t widePath[sizeof(string_path)];
	if (!MultiByteToWideChar(CP_ACP, 0, path, -1, widePath, _countof(widePath))) return false;
	m_decoder = xr_new<Decoder>();
	const HRESULT result = m_decoder->Open(widePath);
	if (FAILED(result))
	{
		Msg("! MP4: can't open %s (0x%08x)", path, static_cast<unsigned>(result));
		xr_delete(m_decoder);
		return false;
	}
	m_width = m_decoder->width;
	m_height = m_decoder->height;
	Msg("* MP4: %s (%ux%u)", path, m_width, m_height);
	return true;
}

void CMp4Surface::Play(bool looped, u32 time)
{
	m_start = time;
	m_looped = looped;
	m_playing = true;
	m_paused = false;
}

void CMp4Surface::Pause(bool state, u32 time)
{
	if (state && m_playing)
	{
		m_pauseTime = time;
		m_paused = true;
		m_playing = false;
	}
	else if (!state && m_paused)
	{
		m_start += time - m_pauseTime;
		m_paused = false;
		m_playing = true;
	}
}

void CMp4Surface::Stop()
{
	m_playing = false;
	m_paused = false;
	m_rewind = true;
}

bool CMp4Surface::Update(u32 time)
{
	if (!m_playing) return false;
	ComApartment apartment;
	if (!apartment.Ready()) return false;

	auto& decoder = *m_decoder;
	LONGLONG elapsed = static_cast<u32>(time - m_start) * TicksPerMillisecond;
	if (decoder.eof && !decoder.nextFrame && elapsed >= decoder.endTime && !m_rewind)
	{
		if (!m_looped || !decoder.endTime)
		{
			Stop();
			return false;
		}
		elapsed %= decoder.endTime;
		m_start = time - static_cast<u32>(elapsed / TicksPerMillisecond);
		m_rewind = true;
	}

	HRESULT result = S_OK;
	if (m_rewind)
	{
		result = decoder.Rewind();
		m_rewind = false;
	}

	bool redraw = false;
	// Keep one future frame and upload only the last frame due at the audio clock time.
	for (int i = 0; i < 8 && SUCCEEDED(result); ++i)
	{
		if (!decoder.nextFrame && !decoder.eof)
			result = decoder.ReadNext();
		if (FAILED(result) || (decoder.eof && !decoder.nextFrame)) break;
		if (!decoder.nextFrame) continue;
		if (decoder.nextTime > elapsed && decoder.frame) break;
		decoder.frame = std::move(decoder.nextFrame);
		redraw = true;
	}
	if (FAILED(result))
	{
		Msg("! MP4: playback failed (0x%08x)", static_cast<unsigned>(result));
		Stop();
	}
	return redraw;
}

bool CMp4Surface::CopyFrame(void* pixels, u32 pitch, bool redFirst)
{
	ComApartment apartment;
	if (!apartment.Ready() || !m_decoder->frame || pitch < m_width * 4) return false;

	ComPtr<IMFMediaBuffer> buffer;
	if (FAILED(m_decoder->frame->ConvertToContiguousBuffer(&buffer))) return false;
	BYTE* data = nullptr;
	DWORD size = 0;
	if (FAILED(buffer->Lock(&data, nullptr, &size))) return false;
	const u32 rows = m_height + m_height / 2;
	const u32 stride = m_decoder->stride;
	if (stride < m_width || stride > size / rows)
	{
		buffer->Unlock();
		return false;
	}

	const auto& colors = m_decoder->colors;
	const u32 redShift = redFirst ? 0 : 16;
	const u32 blueShift = 16 - redShift;
	const VideoColorVectors vectors(colors, redFirst);
	const BYTE* chroma = data + stride * m_height;
	for (u32 y = 0; y < m_height; y += 2)
	{
		const BYTE* luma = data + y * stride;
		const BYTE* uv = chroma + (y / 2) * stride;
		auto* out = reinterpret_cast<u32*>(static_cast<BYTE*>(pixels) + y * pitch);
		auto* next = reinterpret_cast<u32*>(static_cast<BYTE*>(pixels) + (y + 1) * pitch);
		u32 x = 0;
		for (; x + 8 <= m_width; x += 8)
			vectors.ConvertPair(uv + x, luma + x, out + x, luma + stride + x, next + x);
		for (; x < m_width; x += 2)
		{
			const int u = uv[x] - 128;
			const int v = uv[x + 1] - 128;
			const int r = colors.redV * v;
			const int g = -colors.greenU * u - colors.greenV * v;
			const int b = colors.blueU * u;
			out[x] = PackPixel((luma[x] - colors.yOffset) * colors.yScale + 128, r, g, b, redShift, blueShift);
			out[x + 1] = PackPixel((luma[x + 1] - colors.yOffset) * colors.yScale + 128, r, g, b, redShift, blueShift);
			next[x] = PackPixel((luma[stride + x] - colors.yOffset) * colors.yScale + 128, r, g, b, redShift, blueShift);
			next[x + 1] = PackPixel((luma[stride + x + 1] - colors.yOffset) * colors.yScale + 128, r, g, b, redShift, blueShift);
		}
	}
	buffer->Unlock();
	return true;
}
