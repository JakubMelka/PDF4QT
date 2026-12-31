#pragma once

#include <functional>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>

namespace ImageProcessing
{
	// Only 2- and 4-channel images carry alpha, always as the last channel
	[[nodiscard]] constexpr bool hasAlphaChannel(size_t channels) noexcept
	{
		return channels == 2 || channels == 4;
	}

	enum class AlphaKind : uint8_t
	{
		Straight,
		Premultiplied,
	};

	template <bool ConstView = true>
	struct ImageView
	{
		using DataPtr = std::conditional_t<ConstView, const void*, void*>;

		uint64_t width = 0;
		uint64_t height = 0;
		uint8_t channels = 0;
		AlphaKind alphaKind = AlphaKind::Straight; // Ignored without an alpha channel
		uint8_t bytesPerChannel = 0;
		uint8_t pixelStrideBytes = 0;
		size_t bytesPerLine = 0;

		DataPtr data = nullptr;

		template <class T>
		[[nodiscard]] inline auto* scanLine(uint64_t line) const noexcept
		{
			if constexpr (ConstView)
				return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(data) + static_cast<size_t>(line) * bytesPerLine);
			else
				return reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(data) + static_cast<size_t>(line) * bytesPerLine);
		}
	};

	struct Rect {
		uint64_t left = 0, top = 0;
		uint64_t w = 0, h = 0;
	};

	enum class ResizeKernel : uint8_t
	{
		Auto, // Catmull-Rom when upscaling, Lanczos3 when downscaling, chosen per axis
		CatmullRom,
		Lanczos3,
		NearestNeighbor, // Each dest pixel copies the source pixel under its centre
		Area, // A box filter weighting each source pixel by the share of it the dest pixel covers; Catmull-Rom on an axis it does not downscale
	};

	// The instruction sets of the kernels: x64 needs SSE4.1 at least, and ARM64 always has NEON.
	// The x64 levels are ordered: a lower one caps a higher one.
	enum class SimdLevel : uint8_t
	{
		Sse41,
		Avx, // Without AVX2
		Avx2, // With FMA
		Neon,
	};

	[[nodiscard]] constexpr const char* simdLevelName(SimdLevel level) noexcept
	{
		switch (level)
		{
		case SimdLevel::Sse41: return "SSE4.1";
		case SimdLevel::Avx: return "AVX";
		case SimdLevel::Avx2: return "AVX2";
		case SimdLevel::Neon: return "NEON";
		}
		return "unknown";
	}

	// This CPU's best level, except AVX on AMD's CPUs, which take SSE4.1. Empty on an x64 CPU without SSE4.1: resize() refuses to run there.
	[[nodiscard]] std::optional<SimdLevel> detectedSimdLevel() noexcept;

	// The callback must run body(0) .. body(count - 1) concurrently and must not return until all of them have completed.
	// When empty, the work runs on the calling thread; either way resize() returns only once the destination is complete.
	using ParallelForFn = std::function<void(size_t count, const std::function<void(size_t index)>& body)>;

	// Requires 1-4 one-byte channels, laid out the same in both views; release builds return on other channel counts or sizes, dest untouched.
	// Requires a source of fewer than 2^32 rows, unchecked.
	// The output is premultiplied, so an alpha destination must be marked Premultiplied; a straight source is premultiplied as it is read.
	// simdCap: the highest level to use, empty for detectedSimdLevel(); it must not exceed that level.
	void resize(ImageView<false>& dest, const ImageView<true>& source, Rect srcRect = {}, const ParallelForFn& parallelFor = {},
		ResizeKernel kernel = ResizeKernel::Auto, std::optional<SimdLevel> simdCap = {});
}
