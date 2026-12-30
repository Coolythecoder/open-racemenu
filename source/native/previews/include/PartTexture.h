#pragma once

#include "PreviewScene.h"

#include <DDSTextureLoader.h>
#include "PreviewDDS.h"
#include <algorithm>
#include <wrl/client.h>

namespace openrm
{
	inline constexpr std::size_t PART_TEXTURE_MAX_SIZE = 2048;
	inline constexpr std::size_t PART_TEXTURE_MAX_SOURCE = 16384;

	[[nodiscard]] inline HRESULT LoadPartTexture(ID3D11Device* a_device, const Bytes& a_bytes, ID3D11ShaderResourceView** a_output)
	{
		if (!a_device || !a_output) {
			return E_INVALIDARG;
		}
		*a_output = nullptr;
		DirectX::TexMetadata metadata{};
		auto                 result = DirectX::GetMetadataFromDDSMemory(a_bytes.data(), a_bytes.size(), DirectX::DDS_FLAGS_NONE, metadata);
		if (FAILED(result)) {
			return result;
		}
		if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.arraySize != 1 || metadata.IsCubemap() ||
			!metadata.width || !metadata.height || metadata.width > PART_TEXTURE_MAX_SOURCE || metadata.height > PART_TEXTURE_MAX_SOURCE) {
			return E_INVALIDARG;
		}
		if ((metadata.width <= PART_TEXTURE_MAX_SIZE && metadata.height <= PART_TEXTURE_MAX_SIZE) || metadata.mipLevels > 1) {
			result = DirectX::CreateDDSTextureFromMemory(a_device, a_bytes.data(), a_bytes.size(), nullptr, a_output, PART_TEXTURE_MAX_SIZE);
			if (SUCCEEDED(result)) {
				Microsoft::WRL::ComPtr<ID3D11Resource> resource;
				(*a_output)->GetResource(&resource);
				Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
				if (SUCCEEDED(resource.As(&texture))) {
					D3D11_TEXTURE2D_DESC desc{};
					texture->GetDesc(&desc);
					if (desc.Width <= PART_TEXTURE_MAX_SIZE && desc.Height <= PART_TEXTURE_MAX_SIZE) {
						return result;
					}
				}
				(*a_output)->Release();
				*a_output = nullptr;
			}
		}
		// No usable mip. Decode only a few block rows at a time.
		const auto largest = std::max({ PART_TEXTURE_MAX_SIZE, metadata.width, metadata.height });
		const auto width = std::max<std::size_t>(1, metadata.width * PART_TEXTURE_MAX_SIZE / largest);
		const auto height = std::max<std::size_t>(1, metadata.height * PART_TEXTURE_MAX_SIZE / largest);
		DirectX::ScratchImage resized;
		result = DecodePreviewDDS(a_bytes, width, height, resized);
		if (FAILED(result)) return result;
		return DirectX::CreateShaderResourceView(a_device, resized.GetImages(), resized.GetImageCount(), resized.GetMetadata(), a_output);
	}
}
