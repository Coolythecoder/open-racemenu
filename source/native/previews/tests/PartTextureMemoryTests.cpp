// SPDX-License-Identifier: GPL-3.0-or-later
#include "PartTexture.h"
#include "PaintPreview.h"

#include <iostream>
#include <stdexcept>

namespace
{
	using namespace DirectX;
	using openrm::Bytes;
	using openrm::DecodePreviewDDS;
	constexpr std::size_t MiB = 1024 * 1024;

	void require(bool good, const char* error)
	{
		if (!good) throw std::runtime_error(error);
	}

	Bytes fixture(DXGI_FORMAT format, std::size_t width, std::size_t height, std::size_t levels = 1, bool headerOnly = false)
	{
		TexMetadata metadata{};
		metadata.width = width;
		metadata.height = height;
		metadata.arraySize = metadata.depth = 1;
		metadata.mipLevels = levels;
		metadata.dimension = TEX_DIMENSION_TEXTURE2D;
		metadata.format = format;
		Bytes bytes(148);
		std::size_t header{};
		require(SUCCEEDED(EncodeDDSHeader(metadata, DDS_FLAGS_NONE, bytes.data(), bytes.size(), header)), "DDS fixture header");
		std::size_t size = header;
		for (std::size_t i = 0; !headerOnly && i < levels; ++i) {
			std::size_t row{}, slice{};
			require(SUCCEEDED(ComputePitch(format, width, height, row, slice)), "DDS fixture pitch");
			size += slice;
			width = std::max<std::size_t>(1, width / 2);
			height = std::max<std::size_t>(1, height / 2);
		}
		bytes.resize(size);
		std::uint32_t seed = 41;
		for (std::size_t i = header; i < bytes.size(); ++i) {
			seed = 1664525u * seed + 1013904223u;
			bytes[i] = static_cast<std::uint8_t>(seed >> 24);
			if (format == DXGI_FORMAT_BC7_UNORM && (i - header) % 16 == 0) bytes[i] = 0x40;  // mode 6
		}
		return bytes;
	}

	// The prior full-image pipeline serves as an independent pixel reference
	// for manageable sizes. Include every alpha channel and strip boundary.
	void compare(const Bytes& bytes, std::size_t width, std::size_t height, int tolerance)
	{
		ScratchImage source, converted, reference, actual;
		constexpr auto flags = DDS_FLAGS(DDS_FLAGS_FORCE_RGB | DDS_FLAGS_NO_16BPP | DDS_FLAGS_EXPAND_LUMINANCE | DDS_FLAGS_IGNORE_MIPS);
		require(SUCCEEDED(LoadFromDDSMemory(bytes.data(), bytes.size(), flags, nullptr, source)), "Reference DDS read");
		auto* image = source.GetImage(0, 0, 0);
		if (IsCompressed(image->format)) {
			require(SUCCEEDED(Decompress(*image, DXGI_FORMAT_R8G8B8A8_UNORM, converted)), "Reference BC decode");
			image = converted.GetImage(0, 0, 0);
		} else if (image->format != DXGI_FORMAT_R8G8B8A8_UNORM) {
			require(SUCCEEDED(Convert(*image, DXGI_FORMAT_R8G8B8A8_UNORM, TEX_FILTER_FORCE_NON_WIC, TEX_THRESHOLD_DEFAULT, converted)),
				"Reference RGB decode");
			image = converted.GetImage(0, 0, 0);
		}
		require(SUCCEEDED(Resize(*image, width, height, TEX_FILTER_FLAGS(TEX_FILTER_LINEAR | TEX_FILTER_FORCE_NON_WIC), reference)),
			"Reference resize");
		std::size_t workspace{};
		require(SUCCEEDED(DecodePreviewDDS(bytes, width, height, actual, &workspace)), "Strip decode");
		const auto* a = actual.GetImage(0, 0, 0);
		const auto* b = reference.GetImage(0, 0, 0);
		require(a && a->width == width && a->height == height && a->format == DXGI_FORMAT_R8G8B8A8_UNORM, "Wrong output layout");
		int difference{};
		for (std::size_t row = 0; row < height; ++row) {
			for (std::size_t i = 0; i < width * 4; ++i)
				difference = std::max(difference, std::abs(a->pixels[row * a->rowPitch + i] - b->pixels[row * b->rowPitch + i]));
		}
		require(difference <= tolerance, "Strip colors or boundaries differ from full linear resize");
		require(workspace <= actual.GetPixelsSize() + 10 * MiB, "Excess scratch image memory");
		std::cout << "Format " << source.GetMetadata().format << " at " << source.GetMetadata().width << "x" << source.GetMetadata().height
			<< " max channel difference " << difference << ", image buffers "
			<< source.GetPixelsSize() + converted.GetPixelsSize() + reference.GetPixelsSize() << " -> " << workspace << " bytes\n";
	}

	void large()
	{
		ScratchImage image;
		std::size_t workspace{};
		{
			auto bc = fixture(DXGI_FORMAT_BC1_UNORM, 8192, 8192);
			require(SUCCEEDED(DecodePreviewDDS(bc, 2048, 2048, image, &workspace)), "8K BC1");
			require(image.GetPixelsSize() == 16 * MiB && workspace <= 18 * MiB, "8K BC1 exceeded the strip budget");
			std::cout << "8192x8192 BC1 image buffers " << (32 + 256 + 16) * MiB << " (prior allocation sizes) -> "
				<< workspace << " measured bytes, excluding caller DDS\n";
			bc.pop_back();
			require(FAILED(DecodePreviewDDS(bc, 2048, 2048, image, &workspace)) && !workspace && !image.GetPixels(),
				"Truncated BC mip was decoded");
		}
		{
			const auto rgba = fixture(DXGI_FORMAT_R8G8B8A8_UNORM, 8192, 1024);
			require(SUCCEEDED(DecodePreviewDDS(rgba, 2048, 256, image, &workspace)) && workspace < 5 * MiB,
				"8K uncompressed preview retained a full scratch copy");
		}
		const auto giant = fixture(DXGI_FORMAT_R32G32B32A32_FLOAT, 8192, 8192, 1, true);
		require(FAILED(DecodePreviewDDS(giant, 1024, 1024, image, &workspace)) && !workspace && !image.GetPixels(),
			"Unbacked 1 GiB image accepted");
		const auto tinyDds = fixture(DXGI_FORMAT_BC3_UNORM, 64, 64);
		require(FAILED(DecodePreviewDDS(tinyDds, 0, 1, image)) && FAILED(DecodePreviewDDS(tinyDds, 2049, 2048, image)),
			"Unsupported output dimensions accepted");
	}

	void paintMip(DXGI_FORMAT format, std::size_t width, std::size_t selected)
	{
		auto bytes = fixture(format, width, 128, selected + 2);
		ScratchImage chain, converted;
		require(SUCCEEDED(LoadFromDDSMemory(bytes.data(), bytes.size(), DDS_FLAGS_NONE, nullptr, chain)), "Paint reference read");
		const auto* ref = chain.GetImage(selected, 0, 0);
		require(ref != nullptr, "Missing paint reference mip");
		if (IsCompressed(format)) {
			require(SUCCEEDED(Decompress(*ref, DXGI_FORMAT_R8G8B8A8_UNORM, converted)), "Paint reference decompress");
			ref = converted.GetImage(0, 0, 0);
		}
		openrm::paint::Pixels paint;
		require(openrm::paint::Decode(bytes, paint) && paint.width == ref->width && paint.height == ref->height,
			"Paint preview selected wrong dimensions");
		for (std::size_t y = 0; y < ref->height; ++y)
			require(!std::memcmp(paint.rgba.data() + y * paint.width * 4, ref->pixels + y * ref->rowPitch, ref->width * 4),
				"Paint preview changed the authored mip");
		bytes.pop_back();
		require(!openrm::paint::Decode(bytes, paint), "Truncated tail mip accepted");
		bytes.resize(bytes.size() - chain.GetImage(selected + 1, 0, 0)->slicePitch);
		require(!openrm::paint::Decode(bytes, paint), "Truncated selected mip accepted");
	}

	void paintSize()
	{
		paintMip(DXGI_FORMAT_BC1_UNORM, 16384, 5);
		paintMip(DXGI_FORMAT_R8G8B8A8_UNORM, 4096, 3);
		paintMip(DXGI_FORMAT_BC7_UNORM, 2048, 2);
		openrm::paint::Pixels paint;
		for (const auto levels : { 1u, 2u })
			require(openrm::paint::Decode(fixture(DXGI_FORMAT_BC3_UNORM, 128, 8192, levels), paint) &&
				paint.width == 16 && paint.height == 1024 && paint.rgba.size() == 16 * 1024 * 4,
				"Oversized paint thumbnail or incorrect aspect ratio");
		require(openrm::paint::Decode(fixture(DXGI_FORMAT_R8G8B8A8_UNORM, 141, 91), paint) &&
			paint.width == 141 && paint.height == 91, "Small paint preview was resized");
	}

	void gpuPath()
	{
		using Microsoft::WRL::ComPtr;
		ComPtr<ID3D11Device> device;
		require(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
			D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, nullptr)), "WARP device unavailable");
		for (const auto levels : { 1u, 2u }) {
			const auto bytes = fixture(DXGI_FORMAT_BC1_UNORM, 4096, 256, levels);
			ComPtr<ID3D11ShaderResourceView> view;
			require(SUCCEEDED(openrm::LoadPartTexture(device.Get(), bytes, view.GetAddressOf())), "Preview GPU upload");
			ComPtr<ID3D11Resource> resource;
			view->GetResource(resource.GetAddressOf());
			ComPtr<ID3D11Texture2D> texture;
			require(SUCCEEDED(resource.As(&texture)), "Wrong GPU texture type");
			D3D11_TEXTURE2D_DESC desc{};
			texture->GetDesc(&desc);
			require(desc.Width == 2048 && desc.Height == 128 &&
				desc.Format == (levels == 1 ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_BC1_UNORM),
				"Mip selection, aspect ratio or fallback format changed");
		}
	}
}

int main()
try {
	compare(fixture(DXGI_FORMAT_BC1_UNORM, 4096, 256), 2048, 128, 0);
	compare(fixture(DXGI_FORMAT_BC3_UNORM, 8192, 128), 2048, 32, 0);
	compare(fixture(DXGI_FORMAT_BC5_UNORM, 3201, 147), 2048, 94, 1);
	compare(fixture(DXGI_FORMAT_BC7_UNORM, 2072, 117), 1024, 59, 1);
	compare(fixture(DXGI_FORMAT_B8G8R8A8_UNORM, 4153, 173), 2048, 85, 1);
	compare(fixture(DXGI_FORMAT_R8_UNORM, 167, 73), 1024, 1024, 1);
	compare(fixture(DXGI_FORMAT_R16_UNORM, 4096, 256), 1024, 64, 0);
	large();
	paintSize();
	gpuPath();
	std::cout << "Bounded DDS decode and WARP preview tests passed\n";
} catch (const std::exception& e) {
	std::cerr << e.what() << '\n';
	return 1;
}
