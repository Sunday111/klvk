# Image decoding and PNG encoding

Link the `klvk_image` target for CPU-only image processing. The `klvk` target exports it
to renderer users. The module accepts bytes in memory and needs no Vulkan
device or window. PNG uses zlib for DEFLATE and CRC-32.

```cpp
#include <klvk/image/image_decoder.hpp>

void Inspect(std::span<const edt::u8> encoded)
{
    auto info = klvk::ReadImageInfo(encoded);
    if (!info) return;

    auto image = klvk::DecodeImage(encoded);
    if (!image) return;
    auto row_bytes = image->size.x() * std::size_t{klvk::BytesPerPixel(image->format)};
    // Row y begins at image->pixels.data() + y * row_bytes.
}
```

`ReadImageInfo` reads enough of the header to determine dimensions and output
format. A valid header does not guarantee the entire image will decode.
`DecodeImage` returns an owned image or `std::nullopt` for invalid, unsupported
or over-budget input. Allocation exceptions propagate.

## Pixel layout

Pixels are packed left to right, top to bottom, with no padding between rows.
The byte vector stores unsigned 8-bit or native-endian 16-bit samples. Use
`std::memcpy` to read a 16-bit sample into a suitably aligned integer.

| Layout | 8-bit | 16-bit |
| --- | --- | --- |
| Grayscale | `R8` | `R16` |
| Grayscale and alpha | `RG8` | `RG16` |
| Red, green, blue | `RGB8` | `RGB16` |
| Red, green, blue, alpha | `RGBA8` | `RGBA16` |

By default the decoder retains the decoded channel count and precision.

- **PNG** supports non-interlaced and Adam7 data. Packed grayscale expands to
  8-bit samples. Palette indices expand to RGB. Transparency keys and palette
  transparency add straight alpha. Sixteen-bit samples retain both bytes.
- **JPEG** supports 8-bit Huffman-coded sequential and progressive DCT images.
  Grayscale produces `R8`. Colour produces `RGB8` after chroma upsampling and
  colour conversion. The decoder does not apply EXIF orientation or ICC profiles.
- **PPM** accepts the binary P6 layout with a maximum sample value of 255
  used by diagnostic captures. It produces `RGB8`.

## Explicit conversion and limits

```cpp
auto rgba = klvk::DecodeImage(encoded, klvk::PixelFormat::RGBA8);
auto native = klvk::DecodeImage(encoded, std::nullopt, {.max_pixels = 4096ULL * 4096});
```

Conversion replicates grayscale into RGB, uses weighted RGB for grayscale,
and fills absent alpha with the maximum sample value. Dropping alpha does
not composite the image. Integer samples scale across the full target range.
`Texture::CreateFromEncoded` explicitly requests RGBA8.

The default limit is 67,108,864 pixels. Zero rejects every image. This limits
dimensions, not total memory. Decoding can also allocate scanlines, coefficient
planes, decompressed data and a separate conversion buffer.

## PNG encoding

`EncodePng` returns a complete PNG in memory. Pass an owned `DecodedImage`, or supply `ImageInfo` and a
read-only byte span for existing pixels. The encoder preserves the channel count, alpha and 8-bit or 16-bit
precision. Rows must be tightly packed and ordered from top to bottom. Zero dimensions, mismatched buffer
sizes and compression failures return `std::nullopt`.

```cpp
#include <klvk/image/image_encoder.hpp>

auto EncodeScreenshot(edt::Vec2<edt::u32> size, std::span<const edt::u8> rgb)
{
    return klvk::EncodePng({size, klvk::PixelFormat::RGB8}, rgb);
}
```

For automatic screenshots and explicit PPM output, see [framebuffer captures](diagnostics.md#framebuffer-captures).

From a YAE consumer project, run the standalone tests with
`yae run klvk_image_test`.
