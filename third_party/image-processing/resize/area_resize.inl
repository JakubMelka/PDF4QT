// Area's path for resizes that upscale no axis, written against one instruction set's primitives: see resizeAreaRows.
// A cimageresizer_simd_<level>.cpp includes it after cimageresizer_simd.inl, whose vertical pass writes the dest rows.
// Each dest row sums its source rows: the whole-covered rows are summed as integers, a block of 16 bytes at a time (16-bit sums
// of bytes, 32-bit sums of straight alpha's premultiplied values), and the partly covered head and tail rows are added by their weights as floats.
// The horizontal box then runs over that row of sums.
// A band runs in column strips, each over all the band's dest rows: one strip's rows of column values, sums and carry fit the ring budget.

#ifndef IMAGE_PROCESSING_SIMD_LEVEL
	#error "Only a cimageresizer_simd_<level>.cpp includes this file"
#endif

#include "resize_internal.h"

#include "compiler/compiler_warnings_control.h"

#include <algorithm>
#include <assert.h>
#include <span>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include <utility>

// The float equality tests are exact-zero checks by design
DISABLE_CLANG_GCC_WARNING("-Wfloat-equal")

namespace ImageProcessing::Detail::IMAGE_PROCESSING_SIMD_LEVEL
{
	namespace
	{
		// The most bytes a 16-bit sum holds without overflowing
		constexpr size_t maxRowsPerWordSum = UINT16_MAX / UINT8_MAX;
		// The most premultiplied values, below 65026 each, a 32-bit sum holds within 2^31: x64 converts it to float as signed
		constexpr size_t maxRowsPerPremultipliedSum = INT32_MAX / (UINT8_MAX * UINT8_MAX);

		// Byte channel of a straight-alpha pixel of Channels bytes, premultiplied without the division: color times alpha, alpha times 255
		template <size_t Channels>
		[[nodiscard]] IMAGE_PROCESSING_SIMD_INLINE uint32_t premultipliedValue(const uint8_t* pixel, size_t channel) noexcept
		{
			return static_cast<uint32_t>(pixel[channel]) * (channel == Channels - 1 ? UINT8_MAX : pixel[Channels - 1]);
		}

		// The most whole rows sumAreaRows reads side by side, a stream each, summed in registers; more go through a row of sums row by row
		constexpr size_t maxRowsSideBySide = 2;

		// The whole rows' sums in memory: bytes in 16 bits, premultiplied values in 32
		template <size_t PremultipliedChannels>
		using RowSum = std::conditional_t<PremultipliedChannels == 0, uint16_t, uint32_t>;

		// The pass of sumAreaRows that writes columnValues. Its whole rows: fullCount of them, at most maxRowsSideBySide, or with FromSums
		// the row of sums, fullRows and fullCount unused. Accumulate: adds to columnValues instead of overwriting them.
		template <size_t PremultipliedChannels, bool Head, bool HeadCarried, bool Tail, bool CarryOut, bool Accumulate, bool FromSums>
		IMAGE_PROCESSING_SIMD_INLINE void sumAreaRowsPass(float* columnValues, const uint8_t* fullRows, size_t fullCount, size_t rowStep,
			[[maybe_unused]] const uint8_t* head, float headWeight, [[maybe_unused]] const uint8_t* tail, float tailWeight,
			[[maybe_unused]] float* carry, float nextHeadWeight, [[maybe_unused]] const RowSum<PremultipliedChannels>* sums, size_t elements) noexcept
		{
			static_assert(PremultipliedChannels == 0 || PremultipliedChannels == 2 || PremultipliedChannels == 4);
			static_assert((Head || !HeadCarried) && (Tail || !CarryOut) && !(Accumulate && (Head || Tail)));
			assert(FromSums || fullCount <= maxRowsSideBySide);
			static_assert(maxRowsSideBySide == 2, "the whole rows' loads below are written out for 2");
			constexpr bool premultiplied = PremultipliedChannels != 0;
			// seeded: the sums start from the column values, the carry or the head row.
			// Otherwise they take their first term by assignment: GCC keeps an add to 0.0.
			constexpr bool seeded = Accumulate || HeadCarried || Head;

			[[maybe_unused]] const Floats8 headWeights = broadcastFloats8(headWeight);
			[[maybe_unused]] const Floats8 tailWeights = broadcastFloats8(tailWeight);
			[[maybe_unused]] const Floats8 nextHeadWeights = broadcastFloats8(nextHeadWeight);
			size_t i = 0;
			for (; i + 16 <= elements; i += 16)
			{
				Floats8 first = zeroFloats8(), second = zeroFloats8();
				if constexpr (Accumulate)
				{
					first = loadFloats8(columnValues + i);
					second = loadFloats8(columnValues + i + 8);
				}
				else if constexpr (HeadCarried)
				{
					first = loadFloats8(carry + i);
					second = loadFloats8(carry + i + 8);
				}
				else if constexpr (Head)
				{
					Floats8 headFirst, headSecond;
					if constexpr (premultiplied)
						loadSixteenPremultipliedBytesAsFloats<PremultipliedChannels>(head + i, headFirst, headSecond);
					else
						loadSixteenBytesAsFloats(head + i, headFirst, headSecond);
					first = mul(headFirst, headWeights);
					second = mul(headSecond, headWeights);
				}

				if constexpr (Tail)
				{
					Floats8 tailFirst, tailSecond;
					if constexpr (premultiplied)
						loadSixteenPremultipliedBytesAsFloats<PremultipliedChannels>(tail + i, tailFirst, tailSecond);
					else
						loadSixteenBytesAsFloats(tail + i, tailFirst, tailSecond);
					if constexpr (seeded)
					{
						first = mulAdd(tailFirst, tailWeights, first);
						second = mulAdd(tailSecond, tailWeights, second);
					}
					else
					{
						first = mul(tailFirst, tailWeights);
						second = mul(tailSecond, tailWeights);
					}
					// After the head's load: carry holds this dest row's head values until here
					if constexpr (CarryOut)
					{
						storeFloats8(carry + i, mul(tailFirst, nextHeadWeights));
						storeFloats8(carry + i + 8, mul(tailSecond, nextHeadWeights));
					}
				}

				if constexpr (FromSums)
				{
					Floats8 sumsFirst, sumsSecond;
					if constexpr (premultiplied)
						dwordsAsFloats(loadDwords16(sums + i), sumsFirst, sumsSecond);
					else
						wordsAsFloats(loadWords16(sums + i), sumsFirst, sumsSecond);
					if constexpr (seeded || Tail)
					{
						first = add(first, sumsFirst);
						second = add(second, sumsSecond);
					}
					else
					{
						first = sumsFirst;
						second = sumsSecond;
					}
				}
				else if (fullCount != 0)
				{
					// fullCount is 1 or 2, written out: a loop over them ran up to 1.4x slower at some code placements (Clang on the Pi)
					const uint8_t* const firstRow = fullRows + i;
					Floats8 sumsFirst, sumsSecond;
					if constexpr (premultiplied)
					{
						Dwords16 blockSums = addSixteenPremultipliedBytes<PremultipliedChannels>(zeroDwords16(), firstRow);
						if (fullCount == 2)
							blockSums = addSixteenPremultipliedBytes<PremultipliedChannels>(blockSums, firstRow + rowStep);

						dwordsAsFloats(blockSums, sumsFirst, sumsSecond);
					}
					else
					{
						Words16 blockSums = addSixteenBytes(zeroWords16(), firstRow);
						if (fullCount == 2)
							blockSums = addSixteenBytes(blockSums, firstRow + rowStep);

						wordsAsFloats(blockSums, sumsFirst, sumsSecond);
					}

					if constexpr (seeded || Tail)
					{
						first = add(first, sumsFirst);
						second = add(second, sumsSecond);
					}
					else
					{
						first = sumsFirst;
						second = sumsSecond;
					}
				}

				storeFloats8(columnValues + i, first);
				storeFloats8(columnValues + i + 8, second);
			}

			// 16 bytes are whole pixels: a premultiplied tail starts at a pixel's first byte
			for (; i < elements; ++i)
			{
				[[maybe_unused]] size_t channel = 0;
				if constexpr (premultiplied)
					channel = i % PremultipliedChannels;

				float value = 0.0f;
				uint64_t sum = 0;
				size_t rowOffset = i;
				[[maybe_unused]] float tailValue = 0.0f;
				if constexpr (premultiplied)
				{
					if constexpr (Head && !HeadCarried)
						value = static_cast<float>(premultipliedValue<PremultipliedChannels>(head + i - channel, channel)) * headWeight;
					if constexpr (Tail)
						tailValue = static_cast<float>(premultipliedValue<PremultipliedChannels>(tail + i - channel, channel));
					if constexpr (!FromSums)
					{
						for (size_t row = 0; row < fullCount; ++row, rowOffset += rowStep)
							sum += premultipliedValue<PremultipliedChannels>(fullRows + rowOffset - channel, channel);
					}
				}
				else
				{
					if constexpr (Head && !HeadCarried)
						value = static_cast<float>(head[i]) * headWeight;
					if constexpr (Tail)
						tailValue = static_cast<float>(tail[i]);
					if constexpr (!FromSums)
					{
						for (size_t row = 0; row < fullCount; ++row, rowOffset += rowStep)
							sum += fullRows[rowOffset];
					}
				}

				if constexpr (FromSums)
					sum = sums[i];

				if constexpr (Accumulate)
					value = columnValues[i];
				else if constexpr (HeadCarried)
					value = carry[i];
				if constexpr (Tail)
					value = mulAdd(tailValue, tailWeight, value);
				if constexpr (CarryOut)
					carry[i] = tailValue * nextHeadWeight;

				columnValues[i] = value + static_cast<float>(sum);
			}
		}

		// sums[i] for i < elements: byte i of rowCount rows from rows on, rowStep bytes apart, plus sums[i] unless Initialize. rowCount: 1 or 2.
		// PremultipliedChannels: as sumAreaRows'.
		template <size_t PremultipliedChannels, bool Initialize>
		IMAGE_PROCESSING_SIMD_INLINE void addRowsToSums(RowSum<PremultipliedChannels>* sums, const uint8_t* rows, size_t rowCount, size_t rowStep, size_t elements) noexcept
		{
			assert(rowCount == 1 || rowCount == 2);
			constexpr bool premultiplied = PremultipliedChannels != 0;
			const uint8_t* const secondRow = rowCount == 2 ? rows + rowStep : nullptr;
			size_t i = 0;
			for (; i + 16 <= elements; i += 16)
			{
				if constexpr (premultiplied)
				{
					Dwords16 blockSums = Initialize ? zeroDwords16() : loadDwords16(sums + i);
					blockSums = addSixteenPremultipliedBytes<PremultipliedChannels>(blockSums, rows + i);
					if (secondRow)
						blockSums = addSixteenPremultipliedBytes<PremultipliedChannels>(blockSums, secondRow + i);
					storeDwords16(sums + i, blockSums);
				}
				else
				{
					Words16 blockSums = Initialize ? zeroWords16() : loadWords16(sums + i);
					blockSums = addSixteenBytes(blockSums, rows + i);
					if (secondRow)
						blockSums = addSixteenBytes(blockSums, secondRow + i);
					storeWords16(sums + i, blockSums);
				}
			}

			// 16 bytes are whole pixels: see sumAreaRowsPass
			for (; i < elements; ++i)
			{
				[[maybe_unused]] size_t channel = 0;
				if constexpr (premultiplied)
					channel = i % PremultipliedChannels;

				// Not a bare 0: int against uint16_t would make the conditional an int, narrowed back here
				RowSum<PremultipliedChannels> sum = Initialize ? RowSum<PremultipliedChannels>{} : sums[i];
				for (size_t row = 0; row < rowCount; ++row)
				{
					const uint8_t* const pixelRow = rows + row * rowStep;
					if constexpr (premultiplied)
						sum += premultipliedValue<PremultipliedChannels>(pixelRow + i - channel, channel);
					else
						sum = static_cast<RowSum<PremultipliedChannels>>(sum + pixelRow[i]);
				}

				sums[i] = sum;
			}
		}

		// columnValues[i] for i < elements: byte i of the head and tail rows by their weights, plus byte i of fullCount rows from fullRows on,
		// rowStep bytes apart. fullRows may be null when fullCount is 0.
		// Up to maxRowsSideBySide whole rows are read side by side; more are read two at a time into sums, a row of elements.
		// PremultipliedChannels 2 or 4: the bytes are straight-alpha pixels of that many bytes, each taken as its premultipliedValue; 0: as they are.
		// HeadCarried: the head row's values by headWeight are in carry already, from the previous dest row, whose tail row it is.
		// CarryOut: the tail row's values by nextHeadWeight go to carry, for the next dest row, whose head row it is.
		template <size_t PremultipliedChannels, bool Head, bool HeadCarried, bool Tail, bool CarryOut>
		IMAGE_PROCESSING_SIMD_INLINE void sumAreaRows(float* columnValues, const uint8_t* fullRows, size_t fullCount, size_t rowStep,
			const uint8_t* head, float headWeight, const uint8_t* tail, float tailWeight, float* carry, float nextHeadWeight,
			RowSum<PremultipliedChannels>* sums, size_t elements) noexcept
		{
			if (fullCount <= maxRowsSideBySide)
			{
				sumAreaRowsPass<PremultipliedChannels, Head, HeadCarried, Tail, CarryOut, false, false>(columnValues, fullRows, fullCount, rowStep,
					head, headWeight, tail, tailWeight, carry, nextHeadWeight, nullptr, elements);
				return;
			}

			// The sums hold a chunk of rows: more would overflow them
			constexpr size_t maxRowsPerChunk = PremultipliedChannels == 0 ? maxRowsPerWordSum : maxRowsPerPremultipliedSum;
			for (size_t chunkBegin = 0; chunkBegin < fullCount; chunkBegin += maxRowsPerChunk)
			{
				const size_t chunkRows = std::min(fullCount - chunkBegin, maxRowsPerChunk);
				const uint8_t* const chunk = fullRows + chunkBegin * rowStep;
				addRowsToSums<PremultipliedChannels, true>(sums, chunk, std::min(chunkRows, size_t{ 2 }), rowStep, elements);
				for (size_t row = 2; row < chunkRows; row += 2)
					addRowsToSums<PremultipliedChannels, false>(sums, chunk + row * rowStep, std::min(chunkRows - row, size_t{ 2 }), rowStep, elements);

				if (chunkBegin == 0)
				{
					sumAreaRowsPass<PremultipliedChannels, Head, HeadCarried, Tail, CarryOut, false, true>(columnValues, nullptr, 0, rowStep,
						head, headWeight, tail, tailWeight, carry, nextHeadWeight, sums, elements);
				}
				else
				{
					sumAreaRowsPass<PremultipliedChannels, false, false, false, false, true, true>(columnValues, nullptr, 0, rowStep,
						nullptr, 0.0f, nullptr, 0.0f, nullptr, 0.0f, sums, elements);
				}
			}
		}

		// sumAreaRows with Tail and CarryOut set from the arguments: tail is null where its weight is 0
		template <size_t PremultipliedChannels, bool Head, bool HeadCarried>
		IMAGE_PROCESSING_SIMD_INLINE void sumAreaRowsWithTail(float* columnValues, const uint8_t* fullRows, size_t fullCount, size_t rowStep,
			const uint8_t* head, float headWeight, const uint8_t* tail, float tailWeight, float* carry, bool carryOut, float nextHeadWeight,
			RowSum<PremultipliedChannels>* sums, size_t elements) noexcept
		{
			if (tail && carryOut)
				sumAreaRows<PremultipliedChannels, Head, HeadCarried, true, true>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, nextHeadWeight, sums, elements);
			else if (tail)
				sumAreaRows<PremultipliedChannels, Head, HeadCarried, true, false>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, nextHeadWeight, sums, elements);
			else
				sumAreaRows<PremultipliedChannels, Head, HeadCarried, false, false>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, nextHeadWeight, sums, elements);
		}

		// sumAreaRows with its flags set from the arguments: head and tail are null where their weights are 0.
		// headCarried and carryOut: as sumAreaRows' HeadCarried and CarryOut, ignored without a head or a tail respectively.
		// Only premultiplied values are carried: opaque bytes measured slower carried than converted twice.
		template <size_t PremultipliedChannels>
		IMAGE_PROCESSING_SIMD_INLINE void sumAreaRowsWithEdges(float* columnValues, const uint8_t* fullRows, size_t fullCount, size_t rowStep,
			const uint8_t* head, float headWeight, const uint8_t* tail, float tailWeight, float* carry, bool headCarried, bool carryOut, float nextHeadWeight,
			RowSum<PremultipliedChannels>* sums, size_t elements) noexcept
		{
			if constexpr (PremultipliedChannels == 0)
			{
				headCarried = false;
				carryOut = false;
			}

			if (head && headCarried)
				sumAreaRowsWithTail<PremultipliedChannels, true, true>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, carryOut, nextHeadWeight, sums, elements);
			else if (head)
				sumAreaRowsWithTail<PremultipliedChannels, true, false>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, carryOut, nextHeadWeight, sums, elements);
			else
				sumAreaRowsWithTail<PremultipliedChannels, false, false>(columnValues, fullRows, fullCount, rowStep, head, headWeight, tail, tailWeight, carry, carryOut, nextHeadWeight, sums, elements);
		}

		// The premultipliedValue of each channel of a pixel, by weight, added to values
		template <size_t Channels>
		IMAGE_PROCESSING_SIMD_INLINE void addPremultipliedPixel(float* values, const uint8_t* pixel, float weight) noexcept
		{
			for (size_t channel = 0; channel < Channels; ++channel)
				values[channel] = mulAdd(static_cast<float>(premultipliedValue<Channels>(pixel, channel)), weight, values[channel]);
		}

		// sumAreaRows for straight-alpha pixels of Channels bytes pixelStride apart, where the SIMD form takes no stride: one pixel at a time.
		// Writes only the channels' column values.
		template <size_t Channels>
		IMAGE_PROCESSING_SIMD_INLINE void sumStraightAreaRows(float* columnValues, const uint8_t* fullRows, size_t fullCount, size_t rowStep,
			const uint8_t* head, float headWeight, const uint8_t* tail, float tailWeight, size_t pixelCount, size_t pixelStride) noexcept
		{
			static_assert(hasAlphaChannel(Channels));
			for (size_t offset = 0, end = pixelCount * pixelStride; offset < end; offset += pixelStride)
			{
				float values[Channels]{};
				if (head)
					addPremultipliedPixel<Channels>(values, head + offset, headWeight);
				if (tail)
					addPremultipliedPixel<Channels>(values, tail + offset, tailWeight);

				size_t rowOffset = offset;
				for (size_t remaining = fullCount; remaining != 0;)
				{
					const size_t chunk = std::min(remaining, maxRowsPerPremultipliedSum);
					remaining -= chunk;
					uint32_t sums[Channels]{};
					for (size_t row = 0; row < chunk; ++row, rowOffset += rowStep)
					{
						for (size_t channel = 0; channel < Channels; ++channel)
							sums[channel] += premultipliedValue<Channels>(fullRows + rowOffset, channel);
					}

					for (size_t channel = 0; channel < Channels; ++channel)
						values[channel] += static_cast<float>(sums[channel]);
				}

				for (size_t channel = 0; channel < Channels; ++channel)
					columnValues[offset + channel] = values[channel];
			}
		}

		// A window's length: WindowTaps where the window has a horizontal stage compiled for that length, columns.taps where WindowTaps is 0
		template <size_t WindowTaps>
		[[nodiscard]] IMAGE_PROCESSING_SIMD_INLINE size_t areaWindowLength(const AreaColumnWindows& columns) noexcept
		{
			assert(WindowTaps == 0 || WindowTaps == columns.taps);
			return WindowTaps != 0 ? WindowTaps : columns.taps;
		}

		// areaWindowSum's taps written out: MSVC keeps a loop over a known count as a loop
		template <size_t... Taps>
		IMAGE_PROCESSING_SIMD_INLINE Floats4 areaWindowSumOfTaps(const float* pixelValues, const float* weights, size_t pixelStride, std::index_sequence<0, Taps...>) noexcept
		{
			Floats4 sum = mul(loadFloats4(pixelValues), broadcastFloats4(weights[0]));
			((sum = mulAdd(loadFloats4(pixelValues + Taps * pixelStride), broadcastFloats4(weights[Taps]), sum)), ...);
			return sum;
		}

		// One column window over column values of 3 or more channels, pixelStride floats a pixel, as one Floats4: a 3-float pixel's 4th lane
		// is the next pixel's first float, or areaColumnSlack's. first: the window's first pixel within the column values.
		// WindowTaps: see areaWindowLength.
		template <size_t WindowTaps>
		IMAGE_PROCESSING_SIMD_INLINE Floats4 areaWindowSum(const float* columnValues, size_t first, const float* weights, [[maybe_unused]] size_t taps, size_t pixelStride) noexcept
		{
			const float* const pixelValues = columnValues + first * pixelStride;
			if constexpr (WindowTaps != 0)
				return areaWindowSumOfTaps(pixelValues, weights, pixelStride, std::make_index_sequence<WindowTaps>{});
			else
			{
				Floats4 sum = mul(loadFloats4(pixelValues), broadcastFloats4(weights[0]));
				for (size_t tap = 1; tap < taps; ++tap)
					sum = mulAdd(loadFloats4(pixelValues + tap * pixelStride), broadcastFloats4(weights[tap]), sum);

				return sum;
			}
		}

		// destValues, Channels floats a dest pixel of columns [destBegin, destEnd): its column window of the column values by the window's weights.
		// The column values start at the source pixel columns.firsts[destBegin].
		// A 3-channel pixel stores 4 floats: the next pixel's store overwrites the 4th, or areaDestRowSlack takes it, so the pixels must be written in order.
		// WindowTaps: see areaWindowLength.
		template <size_t Channels, size_t WindowTaps>
		IMAGE_PROCESSING_SIMD_INLINE void filterAreaColumns(float* destValues, const float* columnValues, const AreaColumnWindows& columns, size_t destBegin, size_t destEnd,
			size_t pixelStride) noexcept
		{
			static_assert(WindowTaps == 0 || Channels >= 3);
			const size_t taps = areaWindowLength<WindowTaps>(columns);
			const uint32_t sourceBegin = columns.firsts[destBegin];
			const float* weights = columns.weights.data() + destBegin * taps;
			for (const uint32_t first : columns.firsts.subspan(destBegin, destEnd - destBegin))
			{
				if constexpr (Channels >= 3)
					storeFloats4(destValues, areaWindowSum<WindowTaps>(columnValues, first - sourceBegin, weights, taps, pixelStride));
				else
				{
					const float* const pixelValues = columnValues + (first - sourceBegin) * pixelStride;
					for (size_t channel = 0; channel < Channels; ++channel)
					{
						float sum = pixelValues[channel] * weights[0];
						for (size_t tap = 1; tap < taps; ++tap)
							sum = mulAdd(pixelValues[tap * pixelStride + channel], weights[tap], sum);

						destValues[channel] = sum;
					}
				}

				weights += taps;
				destValues += Channels;
			}
		}

		// filterAreaColumns and the vertical pass's writer in one, for Channels 3 or 4 in 4-byte pixels: blocks of 8 dest pixels go from their
		// window sums to bytes in registers. RGB32's 4th byte is pixelTail's, as resizeRows writes it.
		// destRow: dest column destBegin's pixel. Other parameters as filterAreaColumns'.
		template <size_t Channels, size_t WindowTaps>
		IMAGE_PROCESSING_SIMD_INLINE void filterAreaColumnsIntoRow(uint8_t* destRow, const float* columnValues, const AreaColumnWindows& columns, size_t destBegin, size_t destEnd,
			const uint8_t* pixelTail) noexcept
		{
			static_assert(Channels == 3 || Channels == 4);
			const size_t taps = areaWindowLength<WindowTaps>(columns);
			const uint32_t* const firsts = columns.firsts.data() + destBegin;
			const float* const weights = columns.weights.data() + destBegin * taps;
			const uint32_t sourceBegin = firsts[0];
			const size_t destWidth = destEnd - destBegin;
			const size_t blockedWidth = destWidth & ~size_t{ 7 };
			[[maybe_unused]] const Rgb32PixelTails pixelTails = rgb32PixelTails(pixelTail[0]);

			for (size_t pixel = 0; pixel < blockedWidth; pixel += 8)
			{
				// The sums by name: MSVC moves an array of vectors through memory
				const Floats4 sum0 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel] - sourceBegin, weights + pixel * taps, taps, 4);
				const Floats4 sum1 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 1] - sourceBegin, weights + (pixel + 1) * taps, taps, 4);
				const Floats4 sum2 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 2] - sourceBegin, weights + (pixel + 2) * taps, taps, 4);
				const Floats4 sum3 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 3] - sourceBegin, weights + (pixel + 3) * taps, taps, 4);
				const Floats4 sum4 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 4] - sourceBegin, weights + (pixel + 4) * taps, taps, 4);
				const Floats4 sum5 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 5] - sourceBegin, weights + (pixel + 5) * taps, taps, 4);
				const Floats4 sum6 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 6] - sourceBegin, weights + (pixel + 6) * taps, taps, 4);
				const Floats4 sum7 = areaWindowSum<WindowTaps>(columnValues, firsts[pixel + 7] - sourceBegin, weights + (pixel + 7) * taps, taps, 4);
				uint8_t* const blockDest = destRow + pixel * 4;
				if constexpr (Channels == 4)
					writeThirtyTwoBytesCappedAtAlpha<BlockTarget::Destination, 4>(blockDest, joinFloats4(sum0, sum1), joinFloats4(sum2, sum3), joinFloats4(sum4, sum5), joinFloats4(sum6, sum7));
				else
					writeEightRgbxPixels(blockDest, joinFloats4(sum0, sum1), joinFloats4(sum2, sum3), joinFloats4(sum4, sum5), joinFloats4(sum6, sum7), pixelTails);
			}

			for (size_t pixel = blockedWidth; pixel < destWidth; ++pixel)
			{
				alignas(16) float values[4];
				storeFloats4(values, areaWindowSum<WindowTaps>(columnValues, firsts[pixel] - sourceBegin, weights + pixel * taps, taps, 4));
				uint8_t* const destPixel = destRow + pixel * 4;
				writePixelBytes(destPixel, values, Channels);
				if constexpr (Channels == 3)
					destPixel[3] = pixelTail[0];
			}
		}

		// The horizontal stage of one dest row over columns [destBegin, destEnd), written to destRow: dest column destBegin's pixel.
		// Where filterAreaColumnsIntoRow does not serve, the vertical pass writes the row from destValues, the one tap of destValuesTap.
		// runtimePixelStride: the stride where PixelStride is 0. WindowTaps: see areaWindowLength.
		template <size_t Channels, size_t PixelStride, size_t WindowTaps>
		IMAGE_PROCESSING_SIMD_TARGET void filterAreaColumnsIntoDest(uint8_t* destRow, const float* columnValues, [[maybe_unused]] float* destValues,
			[[maybe_unused]] const ListedTaps& destValuesTap, const AreaColumnWindows& columns, size_t destBegin, size_t destEnd, const uint8_t* pixelTail,
			[[maybe_unused]] size_t runtimePixelStride) noexcept
		{
			if constexpr (Channels >= 3 && PixelStride == 4)
				filterAreaColumnsIntoRow<Channels, WindowTaps>(destRow, columnValues, columns, destBegin, destEnd, pixelTail);
			else
			{
				const size_t pixelStride = PixelStride != 0 ? PixelStride : runtimePixelStride;
				filterAreaColumns<Channels, WindowTaps>(destValues, columnValues, columns, destBegin, destEnd, pixelStride);
				filterVerticalDestRow<Channels, PixelStride>(destValuesTap, pixelTail, pixelStride, destRow, destEnd - destBegin);
			}
		}

		// filterAreaColumnsIntoDest compiled for columns.taps where that is 2 to 8 at 3 or more channels, the looped form otherwise.
		// In a loop, MSVC's AVX2 code takes the taps after the first in fours, and the rest one per pass of 7 instructions.
		// A switch, not a table of function pointers: through a table, GCC's NEON build took 8-13% longer on threaded downscales.
		template <size_t Channels, size_t PixelStride>
		IMAGE_PROCESSING_SIMD_INLINE void filterAreaColumnsIntoDestOfAnyLength(uint8_t* destRow, const float* columnValues, float* destValues, const ListedTaps& destValuesTap,
			const AreaColumnWindows& columns, size_t destBegin, size_t destEnd, const uint8_t* pixelTail, size_t runtimePixelStride) noexcept
		{
			if constexpr (Channels >= 3)
			{
				switch (columns.taps)
				{
				case 2: filterAreaColumnsIntoDest<Channels, PixelStride, 2>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 3: filterAreaColumnsIntoDest<Channels, PixelStride, 3>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 4: filterAreaColumnsIntoDest<Channels, PixelStride, 4>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 5: filterAreaColumnsIntoDest<Channels, PixelStride, 5>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 6: filterAreaColumnsIntoDest<Channels, PixelStride, 6>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 7: filterAreaColumnsIntoDest<Channels, PixelStride, 7>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				case 8: filterAreaColumnsIntoDest<Channels, PixelStride, 8>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride); return;
				default: break;
				}
			}

			filterAreaColumnsIntoDest<Channels, PixelStride, 0>(destRow, columnValues, destValues, destValuesTap, columns, destBegin, destEnd, pixelTail, runtimePixelStride);
		}
	}

	template <size_t Channels, size_t PixelStride>
	IMAGE_PROCESSING_SIMD_TARGET void resizeAreaRows(const ImageView<true>& source, Rect srcRect, ImageView<false>& dest, const AreaColumnWindows& columns,
		std::span<const AreaSpan> rows, const AreaRowScratch& scratch, size_t stripWidth, uint64_t destRowBegin, uint64_t destRowEnd)
	{
		static_assert(Channels >= 1 && Channels <= 4);
		assert(destRowBegin < destRowEnd && stripWidth > 0);
		assert(PixelStride == 0 || PixelStride == source.pixelStrideBytes);
		assert(columns.firsts.size() == dest.width && columns.weights.size() == dest.width * columns.taps && rows.size() == dest.height);

		const size_t pixelStride = PixelStride != 0 ? PixelStride : source.pixelStrideBytes;
		const size_t rowStep = source.bytesPerLine;
		const uint8_t* const firstPixel = source.scanLine<uint8_t>(srcRect.top) + srcRect.left * pixelStride;
		// Every dest pixel copies its bytes past the channels from the first source pixel, as resizeRows does
		const uint8_t* const pixelTail = firstPixel + Channels;

		const bool premultiplyAlpha = hasStraightAlpha(source);
		float* const columnValues = scratch.columnValues;
		float* const carryValues = scratch.carryValues;
		float* const destValues = scratch.destValues;

		// The row of dest values as the vertical pass's one tap: see filterAreaColumnsIntoDest
		static constexpr float unitWeight = 1.0f;
		const float* const destValuesRow = destValues;
		const ListedTaps destValuesTap{ &destValuesRow, &unitWeight, 1 };
		const size_t destWidth = static_cast<size_t>(dest.width);

		for (size_t stripBegin = 0; stripBegin < destWidth; stripBegin += stripWidth)
		{
			const size_t stripEnd = std::min(stripBegin + stripWidth, destWidth);
			const size_t sourceBegin = columns.firsts[stripBegin];
			const size_t pixelCount = columns.sourceEnd(stripEnd) - sourceBegin;
			const size_t elements = pixelCount * pixelStride;
			const uint8_t* const stripPixel = firstPixel + sourceBegin * pixelStride;

			for (uint64_t destRow = destRowBegin; destRow < destRowEnd; ++destRow)
			{
				const AreaSpan& span = rows[static_cast<size_t>(destRow)];
				const size_t fullCount = span.fullEnd - span.fullBegin;
				const uint8_t* const fullRows = fullCount != 0 ? stripPixel + span.fullBegin * rowStep : nullptr;
				const uint8_t* const head = span.headWeight != 0.0f ? stripPixel + span.head * rowStep : nullptr;
				const uint8_t* const tail = span.tailWeight != 0.0f ? stripPixel + span.tail * rowStep : nullptr;
				// A partly covered tail row is the next dest row's partly covered head row: its values are converted once, the next row's share carried
				const bool headCarried = destRow != destRowBegin;
				const bool carryOut = destRow + 1 < destRowEnd;
				const float nextHeadWeight = carryOut ? rows[static_cast<size_t>(destRow) + 1].headWeight : 0.0f;
				assert(!carryOut || (tail != nullptr) == (nextHeadWeight != 0.0f));

				bool summed = false;
				if constexpr (hasAlphaChannel(Channels))
				{
					if (premultiplyAlpha)
					{
						// The SIMD form takes tightly packed pixels only
						if constexpr (PixelStride == Channels)
							sumAreaRowsWithEdges<Channels>(columnValues, fullRows, fullCount, rowStep, head, span.headWeight, tail, span.tailWeight,
								carryValues, headCarried, carryOut, nextHeadWeight, scratch.dwordSums, elements);
						else
							sumStraightAreaRows<Channels>(columnValues, fullRows, fullCount, rowStep, head, span.headWeight, tail, span.tailWeight, pixelCount, pixelStride);
						summed = true;
					}
				}

				if (!summed)
					sumAreaRowsWithEdges<0>(columnValues, fullRows, fullCount, rowStep, head, span.headWeight, tail, span.tailWeight,
						carryValues, headCarried, carryOut, nextHeadWeight, scratch.wordSums, elements);

				uint8_t* const stripDest = dest.scanLine<uint8_t>(destRow) + stripBegin * pixelStride;
				filterAreaColumnsIntoDestOfAnyLength<Channels, PixelStride>(stripDest, columnValues, destValues, destValuesTap, columns, stripBegin, stripEnd, pixelTail, pixelStride);
			}
		}

		leaveKernel();
	}

#define IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(Channels, PixelStride) \
	template void resizeAreaRows<Channels, PixelStride>(const ImageView<true>&, Rect, ImageView<false>&, const AreaColumnWindows&, std::span<const AreaSpan>, \
		const AreaRowScratch&, size_t, uint64_t, uint64_t);

	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(1, 1)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(2, 2)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(3, 3)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(3, 4)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(4, 4)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(1, 0)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(2, 0)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(3, 0)
	IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS(4, 0)

#undef IMAGE_PROCESSING_INSTANTIATE_RESIZE_AREA_ROWS
}
