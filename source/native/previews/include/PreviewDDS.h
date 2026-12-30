#pragma once

#include <DirectXTex.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace openrm
{
	namespace preview_dds
	{
		inline constexpr std::size_t ROWS = 32;  // whole BC block rows
		inline constexpr auto RGBA = DXGI_FORMAT_R8G8B8A8_UNORM;
		inline constexpr auto FLAGS = DirectX::DDS_FLAGS(DirectX::DDS_FLAGS_FORCE_RGB | DirectX::DDS_FLAGS_NO_16BPP |
			DirectX::DDS_FLAGS_EXPAND_LUMINANCE | DirectX::DDS_FLAGS_IGNORE_MIPS);
		inline constexpr auto FILTER = DirectX::TEX_FILTER_FLAGS(DirectX::TEX_FILTER_LINEAR | DirectX::TEX_FILTER_FORCE_NON_WIC);

		struct Source
		{
			std::span<const std::uint8_t> bytes;
			DirectX::TexMetadata metadata{};
			std::size_t header{}, offset{}, pitch{};
			bool compressed{};

			HRESULT Open(std::optional<std::size_t> mip)
			{
				DirectX::DDSMetaData pixel{};
				const auto flags = mip ? DirectX::DDS_FLAGS(FLAGS & ~DirectX::DDS_FLAGS_IGNORE_MIPS) : FLAGS;
				auto hr = DirectX::GetMetadataFromDDSMemoryEx(bytes.data(), bytes.size(), flags, metadata, &pixel);
				if (FAILED(hr)) return hr;
				if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.arraySize != 1 ||
					metadata.IsCubemap() || !metadata.width || !metadata.height || metadata.width > 16384 || metadata.height > 16384 ||
					metadata.mipLevels > 15 || mip.value_or(0) >= metadata.mipLevels ||
					DirectX::IsPlanar(metadata.format) || DirectX::IsPalettized(metadata.format)) return E_INVALIDARG;

				// The parser above verifies the magic, 124-byte DDS header and
				// optional DX10 extension. Paint previews also validate the whole
				// declared mip chain, but only the selected level will be decoded.
				const bool fourCC = (pixel.flags & 0x4u) != 0;
				header = fourCC && pixel.IsDX10() ? 148 : 128;
				compressed = DirectX::IsCompressed(metadata.format);
				auto layout = DirectX::CP_FLAGS_NONE;
				if (!fourCC) {
					if (pixel.flags & 0x20u) return E_INVALIDARG;  // indexed palette
					// Legacy storage can be narrower than the expanded RGB format.
					switch (pixel.RGBBitCount) {
					case 8: layout = DirectX::CP_FLAGS_8BPP; break;
					case 16: layout = DirectX::CP_FLAGS_16BPP; break;
					case 24: layout = DirectX::CP_FLAGS_24BPP; break;
					default: break;
					}
				}
				auto w = metadata.width, h = metadata.height, pos = header;
				for (std::size_t i = 0; i < metadata.mipLevels; ++i) {
					std::size_t row{}, length{};
					hr = DirectX::ComputePitch(metadata.format, w, h, row, length, layout);
					if (FAILED(hr)) return hr;
					if (!row || row > 16384 * 16 || pos > bytes.size() || length > bytes.size() - pos) return E_INVALIDARG;
					if (i == mip.value_or(0)) {
						if (w > 8192 || h > 8192) return E_INVALIDARG;
						metadata.width = w;
						metadata.height = h;
						offset = pos;
						pitch = row;
					}
					if (w == 1 && h == 1 && i + 1 < metadata.mipLevels) return E_INVALIDARG;
					pos += length;
					w = std::max<std::size_t>(1, w / 2);
					h = std::max<std::size_t>(1, h / 2);
				}
				return S_OK;
			}

			HRESULT Decode(std::size_t first, std::size_t height, DirectX::ScratchImage& rgba, std::size_t& peak) const
			{
				const auto width = metadata.width;
				if (compressed) {
					// DirectXTex takes a const Image but its pixels field is mutable.
					// Decompress reads these original blocks without copying the DDS.
					const DirectX::Image strip{ width, height, metadata.format, pitch, ((height + 3) / 4) * pitch,
						const_cast<std::uint8_t*>(bytes.data() + offset + first / 4 * pitch) };
					const auto hr = DirectX::Decompress(strip, RGBA, rgba);
					peak = std::max(peak, rgba.GetPixelsSize());
					return hr;
				}

				// Give the DDS loader only one strip. It still performs legacy
				// swizzles, alpha fill and luminance expansion, but can no longer
				// allocate an entire 8K uncompressed or floating-point image.
				const auto size = header + height * pitch;
				auto part = std::make_unique_for_overwrite<std::uint8_t[]>(size);
				std::memcpy(part.get(), bytes.data(), header);
				const auto rows = static_cast<std::uint32_t>(height);
				const auto columns = static_cast<std::uint32_t>(width);
				const auto stride = static_cast<std::uint32_t>(pitch);
				const std::uint32_t levels = 1;
				std::memcpy(part.get() + 12, &rows, sizeof(rows));      // DDS_HEADER.dwHeight
				std::memcpy(part.get() + 16, &columns, sizeof(columns));
				std::memcpy(part.get() + 20, &stride, sizeof(stride));
				std::memcpy(part.get() + 28, &levels, sizeof(levels));  // DDS_HEADER.dwMipMapCount
				std::memcpy(part.get() + header, bytes.data() + offset + first * pitch, height * pitch);
				DirectX::ScratchImage decoded;
				auto hr = DirectX::LoadFromDDSMemory(part.get(), size, FLAGS, nullptr, decoded);
				if (FAILED(hr)) return hr;
				peak = std::max(peak, size + decoded.GetPixelsSize());
				part.reset();
				if (metadata.format == RGBA) {
					rgba = std::move(decoded);
				} else {
					hr = DirectX::Convert(*decoded.GetImage(0, 0, 0), RGBA, DirectX::TEX_FILTER_FORCE_NON_WIC,
						DirectX::TEX_THRESHOLD_DEFAULT, rgba);
					peak = std::max(peak, decoded.GetPixelsSize() + rgba.GetPixelsSize());
				}
				return hr;
			}
		};

		// Non-integer scaling needs global texel centers. Rounding the output
		// height independently for each strip would add horizontal seams.
		struct Sample
		{
			std::size_t lo, hi;
			float fraction;
		};

		inline Sample Coordinate(std::size_t i, std::size_t source, std::size_t target)
		{
			const float scale = static_cast<float>(source) / static_cast<float>(target);
			const float pos = std::clamp((static_cast<float>(i) + 0.5f) * scale - 0.5f, 0.f, static_cast<float>(source - 1));
			const auto lo = static_cast<std::size_t>(pos);
			return { lo, std::min(lo + 1, source - 1), pos - static_cast<float>(lo) };
		}
	}

	// CPU-only preview fallback. Peak counts simultaneous image buffers
	// (including output), excluding the caller's DDS and filter scanlines.
	[[nodiscard]] inline HRESULT DecodePreviewDDS(std::span<const std::uint8_t> bytes, std::size_t width, std::size_t height,
		DirectX::ScratchImage& rgba, std::size_t* peakWorkspace = nullptr, std::optional<std::size_t> mip = std::nullopt)
	try {
		using namespace preview_dds;
		rgba.Release();
		if (peakWorkspace) *peakWorkspace = 0;
		if (!width || !height || width > 2048 || height > 2048 || bytes.empty()) return E_INVALIDARG;
		Source source{ bytes };
		auto hr = source.Open(mip);
		if (FAILED(hr)) return hr;
		DirectX::ScratchImage output;
		hr = output.Initialize2D(RGBA, width, height, 1, 1);
		if (FAILED(hr)) return hr;
		const auto* out = output.GetImage(0, 0, 0);
		const auto sx = source.metadata.width, sy = source.metadata.height;
		const bool aligned = sy % height == 0 && ROWS % (sy / height) == 0;
		std::array<Sample, 2048> horizontal;
		if (!aligned) {
			for (std::size_t x = 0; x < width; ++x) horizontal[x] = Coordinate(x, sx, width);
		}
		std::size_t peak{}, y{};
		for (std::size_t first = 0; first < sy && y < height; first += ROWS) {
			const auto rows = std::min(sy - first, ROWS);
			// One overlapping block row covers every cross-strip linear sample.
			const auto count = aligned ? rows : std::min(sy - first, ROWS + 4);
			DirectX::ScratchImage strip;
			hr = source.Decode(first, count, strip, peak);
			if (FAILED(hr)) return hr;
			const auto* image = strip.GetImage(0, 0, 0);
			if (aligned) {
				// Exact integral ratios (4K/8K to 2K, for example) have
				// independent strips. Use the original DirectXTex filter.
				const auto targetRows = rows / (sy / height);
				DirectX::ScratchImage resized;
				if (width != sx || targetRows != rows) {
					hr = DirectX::Resize(*image, width, targetRows, FILTER, resized);
					if (FAILED(hr)) return hr;
					peak = std::max(peak, strip.GetPixelsSize() + resized.GetPixelsSize());
					image = resized.GetImage(0, 0, 0);
				}
				for (std::size_t j = 0; j < targetRows; ++j, ++y)
					std::memcpy(out->pixels + y * out->rowPitch, image->pixels + j * image->rowPitch, width * 4);
				continue;
			}
			for (; y < height; ++y) {
				const auto v = Coordinate(y, sy, height);
				if (v.lo >= first + rows) break;
				const auto top = image->pixels + (v.lo - first) * image->rowPitch;
				const auto bottom = image->pixels + (v.hi - first) * image->rowPitch;
				auto* dst = out->pixels + y * out->rowPitch;
				for (std::size_t x = 0; x < width; ++x) {
					const auto u = horizontal[x];
					for (std::size_t c = 0; c < 4; ++c) {
						const auto a = u.lo * 4 + c, b = u.hi * 4 + c;
						const auto above = top[a] + u.fraction * (top[b] - top[a]);
						const auto below = bottom[a] + u.fraction * (bottom[b] - bottom[a]);
						*dst++ = static_cast<std::uint8_t>(above + v.fraction * (below - above) + 0.5f);
					}
				}
			}
		}
		if (y != height) return E_FAIL;
		if (peakWorkspace) *peakWorkspace = peak + output.GetPixelsSize();
		rgba = std::move(output);
		return S_OK;
	} catch (const std::bad_alloc&) {
		return E_OUTOFMEMORY;
	}
}
