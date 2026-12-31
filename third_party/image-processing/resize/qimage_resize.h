// qimage_resize.h | third_party/image-processing/resize/qimage_resize.h | rev 1.8.0
// Modified for PDF4QT to include Qt directly without cpp-template-utils warning macros.
#pragma once

// The Qt bridge for resize(). Header-only, and nothing in this library includes it: a consumer without Qt never sees it.

#include "cimageresizer.h"

#include <QImage>
#include <QPixelFormat>
#include <QRect>

#include <assert.h>
#include <optional>
#include <stdint.h>
#include <utility>

namespace ImageProcessing
{
	// Empty data when the pixel format is none of the ones below. A destination must be passed as a non-const QImage.
	template <bool ConstView, class QImageType>
	[[nodiscard]] inline ImageView<ConstView> imageView(QImageType& image)
	{
		ImageView<ConstView> view;
		view.width = static_cast<uint64_t>(image.width());
		view.height = static_cast<uint64_t>(image.height());

		// pixelStrideBytes is the format's whole pixel size: RGB32 and RGBX64 pad theirs beyond the channels they expose.
		switch (image.format())
		{
		case QImage::Format_Grayscale8:
			view.channels = 1;
			view.bytesPerChannel = 1;
			view.pixelStrideBytes = 1;
			break;
		case QImage::Format_Grayscale16:
			view.channels = 1;
			view.bytesPerChannel = 2;
			view.pixelStrideBytes = 2;
			break;
		case QImage::Format_RGB888:
			view.channels = 3;
			view.bytesPerChannel = 1;
			view.pixelStrideBytes = 3;
			break;
		case QImage::Format_RGB32:
			view.channels = 3;
			view.bytesPerChannel = 1;
			view.pixelStrideBytes = 4;
			break;
		case QImage::Format_ARGB32: [[fallthrough]];
		case QImage::Format_ARGB32_Premultiplied: [[fallthrough]];
		case QImage::Format_RGBA8888: [[fallthrough]];
		case QImage::Format_RGBA8888_Premultiplied:
			view.channels = 4;
			view.bytesPerChannel = 1;
			view.pixelStrideBytes = 4;
			break;
		case QImage::Format_RGBA64:
			view.channels = 4;
			view.bytesPerChannel = 2;
			view.pixelStrideBytes = 8;
			break;
		case QImage::Format_RGBX64:
			view.channels = 3;
			view.bytesPerChannel = 2;
			view.pixelStrideBytes = 8;
			break;
		default:
			view.data = nullptr;
			view.width = view.height = 0;
			return view;
		}

		view.alphaKind = image.pixelFormat().premultiplied() == QPixelFormat::Premultiplied ? AlphaKind::Premultiplied : AlphaKind::Straight;
		view.bytesPerLine = static_cast<size_t>(image.bytesPerLine());

		if constexpr (ConstView)
			view.data = std::as_const(image).bits(); // Never detaches, whatever the caller passed
		else
			view.data = image.bits();                // Detaches, so a resize cannot write into a buffer another QImage shares

		assert(view.bytesPerLine >= view.width * view.pixelStrideBytes);

		return view;
	}

	// The same pixel layout with premultiplied alpha, for the 8-bit straight formats the resizer handles; any other format maps to itself
	[[nodiscard]] constexpr QImage::Format premultipliedFormat(QImage::Format format) noexcept
	{
		switch (format)
		{
		case QImage::Format_ARGB32: return QImage::Format_ARGB32_Premultiplied;
		case QImage::Format_RGBA8888: return QImage::Format_RGBA8888_Premultiplied;
		default: return format;
		}
	}

	// False, dest untouched, when either format has no view, the channels are wider than a byte, or detectedSimdLevel() is empty:
	// the caller picks the fallback, QImage::scaled typically.
	// dest arrives at the target size; an empty srcRect means the whole source.
	// A straight-alpha dest is switched to premultipliedFormat(): the output is premultiplied.
	[[nodiscard]] inline bool resize(QImage& dest, const QImage& source, const QRect& srcRect = {}, const ParallelForFn& parallelFor = {},
		ResizeKernel kernel = ResizeKernel::Auto, std::optional<SimdLevel> simdCap = {})
	{
		assert(srcRect.isEmpty() || source.rect().contains(srcRect));

		const auto sourceView = imageView<true>(source);
		if (!sourceView.data || sourceView.bytesPerChannel != 1 || !detectedSimdLevel())
			return false;

		dest.reinterpretAsFormat(premultipliedFormat(dest.format()));
		auto destView = imageView<false>(dest);
		if (!destView.data)
			return false;

		const Rect rect{
			static_cast<uint64_t>(srcRect.x()),
			static_cast<uint64_t>(srcRect.y()),
			static_cast<uint64_t>(srcRect.width()),
			static_cast<uint64_t>(srcRect.height())
		};

		resize(destView, sourceView, rect, parallelFor, kernel, simdCap);
		return true;
	}

	// resize(), or QImage::scaled where resize() returns false: Qt::FastTransformation for NearestNeighbor, Qt::SmoothTransformation otherwise.
	// dest arrives at the target size; an empty srcRect means the whole source. The QImage::scaled path replaces dest with an image in the source's format.
	inline void resizeWithQtFallback(QImage& dest, const QImage& source, const QRect& srcRect = {}, const ParallelForFn& parallelFor = {},
		ResizeKernel kernel = ResizeKernel::Auto)
	{
		if (!resize(dest, source, srcRect, parallelFor, kernel))
		{
			const Qt::TransformationMode mode = kernel == ResizeKernel::NearestNeighbor ? Qt::FastTransformation : Qt::SmoothTransformation;
			dest = (srcRect.isEmpty() ? source : source.copy(srcRect)).scaled(dest.size(), Qt::IgnoreAspectRatio, mode);
		}
	}
}
