#pragma once

// The NEON primitives cimageresizer_simd.inl is written against; only cimageresizer_simd_neon.cpp includes this

#include "simd_support.h"

#include <arm_neon.h>

#include <array>
#include <cmath>
#include <stddef.h>
#include <stdint.h>

#define IMAGE_PROCESSING_SIMD_TARGET
#define IMAGE_PROCESSING_SIMD_INLINE IMAGE_PROCESSING_NEON_INLINE

namespace ImageProcessing::Detail::Neon
{
	// 8 consecutive floats: two RGBA pixels, or a run of channel values
	struct Floats8
	{
		float32x4_t low;
		float32x4_t high;
	};

	// One RGBA pixel
	using Floats4 = float32x4_t;
	// 8 consecutive filter weights
	using WeightBlock = Floats8;
	// 4 consecutive filter weights
	using FourWeights = float32x4_t;
	// The alpha bytes writeEightRgb32Pixels sets
	using Rgb32PixelTails = uint8x16_t;
	// 16 consecutive unsigned 16-bit sums
	struct Words16
	{
		uint16x8_t low;
		uint16x8_t high;
	};
	// 16 consecutive unsigned 32-bit sums
	struct Dwords16
	{
		uint32x4_t dwords0;
		uint32x4_t dwords1;
		uint32x4_t dwords2;
		uint32x4_t dwords3;
	};

	// The horizontal pass's accumulation chains per row, a Floats8 each
	inline constexpr size_t horizontalChainCount = 4;
	// Not interleaved: as at SSE4.1
	inline constexpr bool interleavedRowPairs = false;
	// The longest x run of 1- or 4-float pixels with a horizontal pass compiled for its length: the longest measured, still gaining on Cortex-A72
	inline constexpr size_t longestFixedXRun = 32;
	// Blocks the vertical pass filters per step: one block already has 6-8 accumulators, two registers per Floats8
	inline constexpr size_t verticalBlocksPerStep = 1;
	// Not listed: a list's load per tap costs Cortex-A72 3-7% under Clang, at any stored weight size
	inline constexpr bool verticalTapsListed = false;
	// Dest rows the vertical pass filters per step. 1: a pair needs the listed taps
	inline constexpr size_t verticalDestRowsPerStep = 1;
	// Held taps need the listed taps too
	inline constexpr bool verticalFourTapsHeld = false;
	// As at SSE4.1. On the boundary: no other start is measured at NEON
	inline constexpr size_t tempRingStartOffset = 0;
	// 4-tap x runs of 4-float pixels filtered three at a time, their shared source pixels loaded once: Cortex-A72 loads 16 bytes per cycle
	inline constexpr bool xRunTriplesFiltered = true;

	IMAGE_PROCESSING_SIMD_INLINE void leaveKernel() noexcept {}

	IMAGE_PROCESSING_SIMD_INLINE Floats8 zeroFloats8() noexcept { return { vdupq_n_f32(0.0f), vdupq_n_f32(0.0f) }; }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 zeroFloats4() noexcept { return vdupq_n_f32(0.0f); }
	IMAGE_PROCESSING_SIMD_INLINE Floats8 loadFloats8(const float* floats) noexcept { return { vld1q_f32(floats), vld1q_f32(floats + 4) }; }
	// Requires floats on a 16-byte boundary. The same load: NEON has no aligned form
	IMAGE_PROCESSING_SIMD_INLINE Floats8 loadAlignedFloats8(const float* floats) noexcept { return loadFloats8(floats); }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 loadFloats4(const float* floats) noexcept { return vld1q_f32(floats); }

	IMAGE_PROCESSING_SIMD_INLINE void storeFloats8(float* floats, Floats8 values) noexcept
	{
		vst1q_f32(floats, values.low);
		vst1q_f32(floats + 4, values.high);
	}

	IMAGE_PROCESSING_SIMD_INLINE void storeFloats4(float* floats, Floats4 values) noexcept { vst1q_f32(floats, values); }

	IMAGE_PROCESSING_SIMD_INLINE Floats8 broadcastFloats8(float value) noexcept
	{
		const float32x4_t values = vdupq_n_f32(value);
		return { values, values };
	}

	IMAGE_PROCESSING_SIMD_INLINE Floats4 broadcastFloats4(float value) noexcept { return vdupq_n_f32(value); }
	IMAGE_PROCESSING_SIMD_INLINE Floats8 add(Floats8 a, Floats8 b) noexcept { return { vaddq_f32(a.low, b.low), vaddq_f32(a.high, b.high) }; }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 add(Floats4 a, Floats4 b) noexcept { return vaddq_f32(a, b); }
	IMAGE_PROCESSING_SIMD_INLINE Floats8 mul(Floats8 a, Floats8 b) noexcept { return { vmulq_f32(a.low, b.low), vmulq_f32(a.high, b.high) }; }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 mul(Floats4 a, Floats4 b) noexcept { return vmulq_f32(a, b); }

	template <size_t Index>
	IMAGE_PROCESSING_SIMD_INLINE float lane(Floats4 values) noexcept { return vgetq_lane_f32(values, Index); }

	// a * b + accum, fused
	IMAGE_PROCESSING_SIMD_INLINE Floats8 mulAdd(Floats8 a, Floats8 b, Floats8 accum) noexcept
	{
		return { vfmaq_f32(accum.low, a.low, b.low), vfmaq_f32(accum.high, a.high, b.high) };
	}

	// accum += a * b, fused
	IMAGE_PROCESSING_SIMD_INLINE void addProduct(Floats8& accum, Floats8 a, Floats8 b) noexcept
	{
		accum.low = vfmaq_f32(accum.low, a.low, b.low);
		accum.high = vfmaq_f32(accum.high, a.high, b.high);
	}

	IMAGE_PROCESSING_SIMD_INLINE Floats4 mulAdd(Floats4 a, Floats4 b, Floats4 accum) noexcept { return vfmaq_f32(accum, a, b); }
	IMAGE_PROCESSING_SIMD_INLINE float mulAdd(float a, float b, float accum) noexcept { return std::fma(a, b, accum); }

	// The sum of the first 4 floats and the last 4
	IMAGE_PROCESSING_SIMD_INLINE Floats4 sumHalves(Floats8 values) noexcept { return vaddq_f32(values.low, values.high); }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 lowHalf(Floats8 values) noexcept { return values.low; }
	IMAGE_PROCESSING_SIMD_INLINE Floats4 highHalf(Floats8 values) noexcept { return values.high; }
	IMAGE_PROCESSING_SIMD_INLINE Floats8 addToLowHalf(Floats8 values, Floats4 addend) noexcept { return { vaddq_f32(values.low, addend), values.high }; }
	IMAGE_PROCESSING_SIMD_INLINE Floats8 joinFloats4(Floats4 low, Floats4 high) noexcept { return { low, high }; }

	// Sums a Floats4's 4 / FloatsPerPixel pixels into its first FloatsPerPixel lanes
	template <size_t FloatsPerPixel>
	IMAGE_PROCESSING_SIMD_INLINE Floats4 sumPixels(Floats4 pixels) noexcept
	{
		static_assert(FloatsPerPixel == 1 || FloatsPerPixel == 2);
		const float32x2_t pairSums = vadd_f32(vget_low_f32(pixels), vget_high_f32(pixels));
		if constexpr (FloatsPerPixel == 2)
			return vcombine_f32(pairSums, pairSums);
		else
			return vdupq_n_f32(vget_lane_f32(vpadd_f32(pairSums, pairSums), 0));
	}

	// Lane i: the sum of argument i's four lanes
	IMAGE_PROCESSING_SIMD_INLINE Floats4 sumEachOfFour(Floats4 values0, Floats4 values1, Floats4 values2, Floats4 values3) noexcept
	{
		return vpaddq_f32(vpaddq_f32(values0, values1), vpaddq_f32(values2, values3));
	}

	IMAGE_PROCESSING_SIMD_INLINE WeightBlock loadWeightBlock(const float* weights) noexcept { return loadFloats8(weights); }

	// Turns a WeightBlock into the weights of taps [Part * 8 / FloatsPerPixel, (Part + 1) * 8 / FloatsPerPixel), each repeated for its pixel's floats
	template <size_t FloatsPerPixel>
	class WeightSpreader
	{
	public:
		template <size_t Part>
		IMAGE_PROCESSING_SIMD_INLINE Floats8 spread(WeightBlock weights) const noexcept
		{
			static_assert(Part < FloatsPerPixel);
			if constexpr (FloatsPerPixel == 4)
			{
				const float32x4_t fourWeights = Part < 2 ? weights.low : weights.high;
				constexpr int firstLane = (Part % 2) * 2;
				return { vdupq_laneq_f32(fourWeights, firstLane), vdupq_laneq_f32(fourWeights, firstLane + 1) };
			}
			else if constexpr (FloatsPerPixel == 2)
			{
				const float32x4_t fourWeights = Part == 0 ? weights.low : weights.high;
				return { vzip1q_f32(fourWeights, fourWeights), vzip2q_f32(fourWeights, fourWeights) };
			}
			else
				return weights;
		}
	};

	IMAGE_PROCESSING_SIMD_INLINE FourWeights loadFourWeights(const float* weights) noexcept { return vld1q_f32(weights); }

	// Weight Tap of 4 in all 8 floats
	template <size_t Tap>
	IMAGE_PROCESSING_SIMD_INLINE Floats8 weightOfTap(FourWeights fourWeights) noexcept
	{
		static_assert(Tap < 4);
		const float32x4_t weight = vdupq_laneq_f32(fourWeights, Tap);
		return { weight, weight };
	}

	// 16 bytes as 16 floats: the first 8 go to first
	IMAGE_PROCESSING_SIMD_INLINE void sixteenBytesAsFloats(uint8x16_t bytes, Floats8& first, Floats8& second) noexcept
	{
		const uint16x8_t firstWords = vmovl_u8(vget_low_u8(bytes));
		const uint16x8_t secondWords = vmovl_high_u8(bytes);
		first = { vcvtq_f32_u32(vmovl_u16(vget_low_u16(firstWords))), vcvtq_f32_u32(vmovl_high_u16(firstWords)) };
		second = { vcvtq_f32_u32(vmovl_u16(vget_low_u16(secondWords))), vcvtq_f32_u32(vmovl_high_u16(secondWords)) };
	}

	IMAGE_PROCESSING_SIMD_INLINE void loadSixteenBytesAsFloats(const uint8_t* bytes, Floats8& first, Floats8& second) noexcept
	{
		sixteenBytesAsFloats(vld1q_u8(bytes), first, second);
	}

	IMAGE_PROCESSING_SIMD_INLINE Words16 zeroWords16() noexcept { return { vdupq_n_u16(0), vdupq_n_u16(0) }; }
	IMAGE_PROCESSING_SIMD_INLINE Words16 loadWords16(const uint16_t* words) noexcept { return { vld1q_u16(words), vld1q_u16(words + 8) }; }

	IMAGE_PROCESSING_SIMD_INLINE void storeWords16(uint16_t* words, Words16 values) noexcept
	{
		vst1q_u16(words, values.low);
		vst1q_u16(words + 8, values.high);
	}

	// Each of 16 bytes added to its sum
	IMAGE_PROCESSING_SIMD_INLINE Words16 addSixteenBytes(Words16 sums, const uint8_t* bytes) noexcept
	{
		const uint8x16_t byteValues = vld1q_u8(bytes);
		return { vaddw_u8(sums.low, vget_low_u8(byteValues)), vaddw_high_u8(sums.high, byteValues) };
	}

	// 16 words as 16 floats: the first 8 go to first
	IMAGE_PROCESSING_SIMD_INLINE void wordsAsFloats(Words16 words, Floats8& first, Floats8& second) noexcept
	{
		first = { vcvtq_f32_u32(vmovl_u16(vget_low_u16(words.low))), vcvtq_f32_u32(vmovl_high_u16(words.low)) };
		second = { vcvtq_f32_u32(vmovl_u16(vget_low_u16(words.high))), vcvtq_f32_u32(vmovl_high_u16(words.high)) };
	}

	// 16 bytes of straight-alpha pixels of Channels bytes, 2 or 4, premultiplied without the division: color times alpha, alpha times 255.
	// Each product fits 16 bits.
	template <size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE Words16 loadSixteenPremultipliedWords(const uint8_t* bytes) noexcept
	{
		static_assert(Channels == 2 || Channels == 4);
		// Each byte's multiplier: its pixel's alpha, 0 in the alpha byte (an out-of-range index reads as 0), which then takes 255
		static constexpr std::array<uint8_t, 16> alphaOfEachByte = Channels == 4
			? std::array<uint8_t, 16>{ 3, 3, 3, 0xFF, 7, 7, 7, 0xFF, 11, 11, 11, 0xFF, 15, 15, 15, 0xFF }
			: std::array<uint8_t, 16>{ 1, 0xFF, 3, 0xFF, 5, 0xFF, 7, 0xFF, 9, 0xFF, 11, 0xFF, 13, 0xFF, 15, 0xFF };
		const uint8x16_t pixels = vld1q_u8(bytes);
		const uint8x16_t alphaBytes = Channels == 4 ? vreinterpretq_u8_u32(vdupq_n_u32(0xFF000000u)) : vreinterpretq_u8_u16(vdupq_n_u16(0xFF00));
		const uint8x16_t multipliers = vorrq_u8(vqtbl1q_u8(pixels, vld1q_u8(alphaOfEachByte.data())), alphaBytes);
		return { vmull_u8(vget_low_u8(pixels), vget_low_u8(multipliers)), vmull_high_u8(pixels, multipliers) };
	}

	IMAGE_PROCESSING_SIMD_INLINE Dwords16 zeroDwords16() noexcept { return { vdupq_n_u32(0), vdupq_n_u32(0), vdupq_n_u32(0), vdupq_n_u32(0) }; }

	IMAGE_PROCESSING_SIMD_INLINE Dwords16 loadDwords16(const uint32_t* dwords) noexcept
	{
		return { vld1q_u32(dwords), vld1q_u32(dwords + 4), vld1q_u32(dwords + 8), vld1q_u32(dwords + 12) };
	}

	IMAGE_PROCESSING_SIMD_INLINE void storeDwords16(uint32_t* dwords, Dwords16 values) noexcept
	{
		vst1q_u32(dwords, values.dwords0);
		vst1q_u32(dwords + 4, values.dwords1);
		vst1q_u32(dwords + 8, values.dwords2);
		vst1q_u32(dwords + 12, values.dwords3);
	}

	// The 16 premultiplied words of loadSixteenPremultipliedWords added to their sums
	template <size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE Dwords16 addSixteenPremultipliedBytes(Dwords16 sums, const uint8_t* bytes) noexcept
	{
		const Words16 words = loadSixteenPremultipliedWords<Channels>(bytes);
		return { vaddw_u16(sums.dwords0, vget_low_u16(words.low)), vaddw_high_u16(sums.dwords1, words.low),
			vaddw_u16(sums.dwords2, vget_low_u16(words.high)), vaddw_high_u16(sums.dwords3, words.high) };
	}

	// 16 dwords as 16 floats: the first 8 go to first
	IMAGE_PROCESSING_SIMD_INLINE void dwordsAsFloats(Dwords16 dwords, Floats8& first, Floats8& second) noexcept
	{
		first = { vcvtq_f32_u32(dwords.dwords0), vcvtq_f32_u32(dwords.dwords1) };
		second = { vcvtq_f32_u32(dwords.dwords2), vcvtq_f32_u32(dwords.dwords3) };
	}

	template <size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE void loadSixteenPremultipliedBytesAsFloats(const uint8_t* bytes, Floats8& first, Floats8& second) noexcept
	{
		wordsAsFloats(loadSixteenPremultipliedWords<Channels>(bytes), first, second);
	}

	// 4 RGB pixels as 4 floats each, the 4th 0: pixels 0 and 1 go to pixels01. Reads 16 bytes, 4 past the pixels.
	IMAGE_PROCESSING_SIMD_INLINE void loadFourRgbPixelsAsFloats(const uint8_t* pixels, Floats8& pixels01, Floats8& pixels23) noexcept
	{
		// An out-of-range index reads as 0
		static constexpr uint8_t rgbToRgb0Indices[16] = {
			0, 1, 2, 0xFF,
			3, 4, 5, 0xFF,
			6, 7, 8, 0xFF,
			9, 10, 11, 0xFF };
		sixteenBytesAsFloats(vqtbl1q_u8(vld1q_u8(pixels), vld1q_u8(rgbToRgb0Indices)), pixels01, pixels23);
	}

	// Two rows' 4 pixels each as pixel pairs: row A's pixel i in pairI's low half, row B's in its high half
	IMAGE_PROCESSING_SIMD_INLINE void pairPixels(Floats8 pixelsA01, Floats8 pixelsA23, Floats8 pixelsB01, Floats8 pixelsB23, Floats8& pair0, Floats8& pair1, Floats8& pair2, Floats8& pair3) noexcept
	{
		pair0 = { pixelsA01.low, pixelsB01.low };
		pair1 = { pixelsA01.high, pixelsB01.high };
		pair2 = { pixelsA23.low, pixelsB23.low };
		pair3 = { pixelsA23.high, pixelsB23.high };
	}

	// 4 pixels of 4 bytes from each of two rows as floats, a pixel pair per Floats8: see pairPixels
	IMAGE_PROCESSING_SIMD_INLINE void loadFourPixelPairsAsFloats(const uint8_t* pixelsA, const uint8_t* pixelsB, Floats8& pair0, Floats8& pair1, Floats8& pair2, Floats8& pair3) noexcept
	{
		Floats8 pixelsA01, pixelsA23, pixelsB01, pixelsB23;
		loadSixteenBytesAsFloats(pixelsA, pixelsA01, pixelsA23);
		loadSixteenBytesAsFloats(pixelsB, pixelsB01, pixelsB23);
		pairPixels(pixelsA01, pixelsA23, pixelsB01, pixelsB23, pair0, pair1, pair2, pair3);
	}

	// loadFourPixelPairsAsFloats of RGB pixels, the 4th float 0. Reads 16 bytes per row, 4 past the pixels.
	IMAGE_PROCESSING_SIMD_INLINE void loadFourRgbPixelPairsAsFloats(const uint8_t* pixelsA, const uint8_t* pixelsB, Floats8& pair0, Floats8& pair1, Floats8& pair2, Floats8& pair3) noexcept
	{
		Floats8 pixelsA01, pixelsA23, pixelsB01, pixelsB23;
		loadFourRgbPixelsAsFloats(pixelsA, pixelsA01, pixelsA23);
		loadFourRgbPixelsAsFloats(pixelsB, pixelsB01, pixelsB23);
		pairPixels(pixelsA01, pixelsA23, pixelsB01, pixelsB23, pair0, pair1, pair2, pair3);
	}

	// Each pixel's alpha, the last of its FloatsPerPixel floats, in all of its lanes
	template <size_t FloatsPerPixel>
	IMAGE_PROCESSING_SIMD_INLINE float32x4_t pixelAlphas(float32x4_t pixels) noexcept
	{
		static_assert(FloatsPerPixel == 2 || FloatsPerPixel == 4);
		if constexpr (FloatsPerPixel == 4)
			return vdupq_laneq_f32(pixels, 3);
		else
			return vtrn2q_f32(pixels, pixels);
	}

	// Color times alpha / 255; the alpha lanes keep the source value
	template <size_t FloatsPerPixel>
	IMAGE_PROCESSING_SIMD_INLINE float32x4_t premultiplyPixels(float32x4_t pixels) noexcept
	{
		const float32x4_t alphas = pixelAlphas<FloatsPerPixel>(pixels);
		const float32x4_t premultiplied = vmulq_f32(pixels, vmulq_f32(alphas, vdupq_n_f32(1.0f / 255.0f)));
		if constexpr (FloatsPerPixel == 4)
			return vcopyq_laneq_f32(premultiplied, 3, pixels, 3);
		else
			return vtrn1q_f32(premultiplied, alphas); // Lanes 0 and 2 of alphas are the source's lanes 1 and 3
	}

	template <size_t FloatsPerPixel>
	IMAGE_PROCESSING_SIMD_INLINE Floats8 premultiplyPixels(Floats8 pixels) noexcept
	{
		return { premultiplyPixels<FloatsPerPixel>(pixels.low), premultiplyPixels<FloatsPerPixel>(pixels.high) };
	}

	// Rounds 4 floats to 4 words: truncation after adding 0.5. Below 0 saturates here, past 255 in the narrowing to bytes.
	IMAGE_PROCESSING_SIMD_INLINE uint16x4_t packFourFloatsToWords(float32x4_t values) noexcept
	{
		return vqmovun_s32(vcvtq_s32_f32(vaddq_f32(values, vdupq_n_f32(0.5f))));
	}

	IMAGE_PROCESSING_SIMD_INLINE uint16x8_t packEightFloatsToWords(Floats8 values) noexcept
	{
		return vcombine_u16(packFourFloatsToWords(values.low), packFourFloatsToWords(values.high));
	}

	IMAGE_PROCESSING_SIMD_INLINE uint8x16_t packSixteenFloatsToBytes(Floats8 first, Floats8 second) noexcept
	{
		return vcombine_u8(vqmovn_u16(packEightFloatsToWords(first)), vqmovn_u16(packEightFloatsToWords(second)));
	}

	// Color is capped at alpha: writePixelBytes caps it too
	template <size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE uint8x16_t capColorBytesAtAlpha(uint8x16_t pixels) noexcept
	{
		static_assert(Channels == 2 || Channels == 4);
		if constexpr (Channels == 4)
		{
			static constexpr uint8_t alphaOfEachByte[16] = { 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15 };
			return vminq_u8(pixels, vqtbl1q_u8(pixels, vld1q_u8(alphaOfEachByte)));
		}
		else
			return vminq_u8(pixels, vtrn2q_u8(pixels, pixels));
	}

	// The output blocks' stores, as STNP: the non-temporal hint keeps a destination written once out of the cache.
	// Cortex-A72 detects such a stream of plain stores only in some builds: a threaded upscale costs up to 1.9x where it does not.
	// A block must hint all of its stores: one plain store among them loses the bypass.
	// No intrinsic emits STNP.
	IMAGE_PROCESSING_SIMD_INLINE void storeThirtyTwoBytesNonTemporal(uint8_t* dest, uint8x16_t first, uint8x16_t second) noexcept
	{
		__asm__ volatile("stnp %q0, %q1, [%2]" : : "w"(first), "w"(second), "r"(dest) : "memory");
	}

	IMAGE_PROCESSING_SIMD_INLINE void storeSixteenBytesNonTemporal(uint8_t* dest, uint8x16_t bytes) noexcept
	{
		__asm__ volatile("stnp %d0, %d1, [%2]" : : "w"(vget_low_u8(bytes)), "w"(vget_high_u8(bytes)), "r"(dest) : "memory");
	}

	IMAGE_PROCESSING_SIMD_INLINE void storeEightBytesNonTemporal(uint8_t* dest, uint8x8_t bytes) noexcept
	{
		__asm__ volatile("stnp %s0, %s1, [%2]" : : "w"(bytes), "w"(vext_u8(bytes, bytes, 4)), "r"(dest) : "memory");
	}

	template <BlockTarget Target>
	IMAGE_PROCESSING_SIMD_INLINE void storeThirtyTwoBytes(uint8_t* dest, uint8x16_t first, uint8x16_t second) noexcept
	{
		if constexpr (Target == BlockTarget::Destination)
			storeThirtyTwoBytesNonTemporal(dest, first, second);
		else
		{
			vst1q_u8(dest, first);
			vst1q_u8(dest + 16, second);
		}
	}

	template <BlockTarget Target>
	IMAGE_PROCESSING_SIMD_INLINE void writeThirtyTwoBytes(uint8_t* dest, Floats8 values0, Floats8 values1, Floats8 values2, Floats8 values3) noexcept
	{
		storeThirtyTwoBytes<Target>(dest, packSixteenFloatsToBytes(values0, values1), packSixteenFloatsToBytes(values2, values3));
	}

	// The values are pixels of Channels floats, alpha last
	template <BlockTarget Target, size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE void writeThirtyTwoBytesCappedAtAlpha(uint8_t* dest, Floats8 values0, Floats8 values1, Floats8 values2, Floats8 values3) noexcept
	{
		storeThirtyTwoBytes<Target>(dest,
			capColorBytesAtAlpha<Channels>(packSixteenFloatsToBytes(values0, values1)), capColorBytesAtAlpha<Channels>(packSixteenFloatsToBytes(values2, values3)));
	}

	template <BlockTarget Target>
	IMAGE_PROCESSING_SIMD_INLINE void writeTwentyFourBytes(uint8_t* dest, Floats8 values0, Floats8 values1, Floats8 values2) noexcept
	{
		const uint8x16_t firstSixteen = packSixteenFloatsToBytes(values0, values1);
		const uint8x8_t lastEight = vqmovn_u16(packEightFloatsToWords(values2));
		if constexpr (Target == BlockTarget::Destination)
		{
			storeSixteenBytesNonTemporal(dest, firstSixteen);
			storeEightBytesNonTemporal(dest + 16, lastEight);
		}
		else
		{
			vst1q_u8(dest, firstSixteen);
			vst1_u8(dest + 16, lastEight);
		}
	}

	IMAGE_PROCESSING_SIMD_INLINE Rgb32PixelTails rgb32PixelTails(uint8_t tailValue) noexcept
	{
		return vreinterpretq_u8_u32(vdupq_n_u32(static_cast<uint32_t>(tailValue) << 24));
	}

	// values0..3 hold 8 pixels of 4 floats; each pixel's 4th byte is its tail's, not its 4th float's. Only written to the destination.
	IMAGE_PROCESSING_SIMD_INLINE void writeEightRgbxPixels(uint8_t* dest, Floats8 values0, Floats8 values1, Floats8 values2, Floats8 values3, Rgb32PixelTails pixelTails) noexcept
	{
		const uint8x16_t colorBytes = vreinterpretq_u8_u32(vdupq_n_u32(0x00FFFFFFu));
		storeThirtyTwoBytesNonTemporal(dest, vorrq_u8(vandq_u8(packSixteenFloatsToBytes(values0, values1), colorBytes), pixelTails),
			vorrq_u8(vandq_u8(packSixteenFloatsToBytes(values2, values3), colorBytes), pixelTails));
	}

	// values0..2 hold the 8 pixels' 24 color floats. Only written to the destination.
	IMAGE_PROCESSING_SIMD_INLINE void writeEightRgb32Pixels(uint8_t* dest, Floats8 values0, Floats8 values1, Floats8 values2, Rgb32PixelTails pixelTails) noexcept
	{
		const uint8x16_t firstSixteenRgbBytes = packSixteenFloatsToBytes(values0, values1);
		const uint8x8_t lastEightRgbBytes = vqmovn_u16(packEightFloatsToWords(values2));
		const uint8x16_t lastTwelveRgbBytes = vextq_u8(firstSixteenRgbBytes, vcombine_u8(lastEightRgbBytes, lastEightRgbBytes), 12);
		// An out-of-range index reads as 0: the alpha bytes, set from pixelTails
		static constexpr uint8_t rgbToRgb32Indices[16] = {
			0, 1, 2, 0xFF,
			3, 4, 5, 0xFF,
			6, 7, 8, 0xFF,
			9, 10, 11, 0xFF };
		const uint8x16_t rgbToRgb32 = vld1q_u8(rgbToRgb32Indices);

		storeThirtyTwoBytesNonTemporal(dest,
			vorrq_u8(vqtbl1q_u8(firstSixteenRgbBytes, rgbToRgb32), pixelTails), vorrq_u8(vqtbl1q_u8(lastTwelveRgbBytes, rgbToRgb32), pixelTails));
	}

	// The bytes premultiplyBlock takes
	inline constexpr size_t premultiplyBlockBytes = 16;

	// premultiplyPixelsScalar of the block at source, stored at dest; dest may be source.
	// The rounding narrow of t + ((t + 128) >> 8) is t / 255 rounded to nearest for t up to 255 * 255: the scalar result, t / 255 never ending in .5.
	template <size_t Channels>
	IMAGE_PROCESSING_SIMD_INLINE void premultiplyBlock(uint8_t* dest, const uint8_t* source) noexcept
	{
		static_assert(Channels == 2 || Channels == 4);
		const uint8x16_t pixels = vld1q_u8(source);
		uint8x16_t alphas;
		uint8x16_t alphaBytes;
		if constexpr (Channels == 4)
		{
			static constexpr uint8_t alphaOfEachByte[16] = { 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15 };
			alphas = vqtbl1q_u8(pixels, vld1q_u8(alphaOfEachByte));
			alphaBytes = vreinterpretq_u8_u32(vdupq_n_u32(0xff000000u));
		}
		else
		{
			alphas = vtrn2q_u8(pixels, pixels);
			alphaBytes = vreinterpretq_u8_u16(vdupq_n_u16(0xff00u));
		}

		const uint16x8_t productsLow = vmull_u8(vget_low_u8(pixels), vget_low_u8(alphas));
		const uint16x8_t productsHigh = vmull_high_u8(pixels, alphas);
		const uint8x16_t premultiplied = vcombine_u8(vrshrn_n_u16(vrsraq_n_u16(productsLow, productsLow, 8), 8), vrshrn_n_u16(vrsraq_n_u16(productsHigh, productsHigh, 8), 8));
		vst1q_u8(dest, vbslq_u8(alphaBytes, pixels, premultiplied));
	}

	// The 4-byte pixels expandBlock writes, from one load of as many source pixels
	inline constexpr size_t expandBlockPixels = 4;
	// The selector bytes per block: a fourPixelShufflePattern
	inline constexpr size_t expandSelectorBytes = 1;

	// placesInLoad: each of the block's pixels' source pixel, counted from the block's load
	IMAGE_PROCESSING_SIMD_INLINE void writeExpandSelectors(uint8_t* selectors, const uint8_t* placesInLoad) noexcept
	{
		selectors[0] = fourPixelShufflePattern(placesInLoad);
	}

	IMAGE_PROCESSING_SIMD_INLINE void expandBlock(uint8_t* dest, const uint8_t* source, const uint8_t* selectors) noexcept
	{
		vst1q_u8(dest, vqtbl1q_u8(vld1q_u8(source), vld1q_u8(fourPixelShuffleMasks[selectors[0]].data())));
	}
}
