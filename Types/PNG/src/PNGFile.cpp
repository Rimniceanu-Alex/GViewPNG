#include "png.hpp"

using namespace GView::Type::PNG;

PNGFile::PNGFile()
{
}

bool PNGFile::Update()
{
    chunks.clear();
    //Critical Chunks   
    ihdr.reset();
    plte.reset();
    idatIndices.clear();
    idatTotalSize = 0;
    has_iend = false;
    //Ancillary Chunks (Unique)
    actl.reset();
    bkgd.reset();
    chrm.reset();
    cicp.reset();
    clli.reset();
    exif.reset();
    gama.reset();
    hist.reset();
    iccp.reset();
    mdcv.reset();
    phys.reset();
    sbit.reset();
    srgb.reset();
    time.reset();
    trns.reset();
    //Ancillary Chunks (Vectors)
    fctlChunks.clear();
    fdatChunks.clear();
    itxtChunks.clear();
    spltChunks.clear();
    textChunks.clear();
    ztxtChunks.clear();
    //Trailing data (overlay) after IEND
    trailingDataOffset = 0;
    trailingDataSize   = 0;
    errList.Clear();

    auto& data = this->obj->GetData();

    uint64 first_8_bytes = 0;
    CHECK(data.Copy<uint64>(0, first_8_bytes), false, "");

    if (first_8_bytes != MAGIC_PNG) {
        errList.AddError("Invalid PNG signature");
        return false;
    }

    uint64 offset = 8;
    const uint64 dataSize = data.GetSize();
    while (offset + 12 <= dataSize) // Chunk Parsing (checking for smallest possible chunk)
    {
        uint64 chunk_offset = offset;
        uint32 length = 0;
        uint32 type = 0;
        uint32 crc = 0;

        CHECK(data.Copy<uint32>(offset, length), false, "");
        length = Endian::BigToNative(length);
        offset += sizeof(length);

        if (length > 0x7FFFFFFF || offset + static_cast<uint64>(length) + 8 > dataSize) {
            errList.AddError("Chunk at offset 0x%llX has invalid or truncated length (%u)", chunk_offset, length);
            break;
        }

        CHECK(data.Copy<uint32>(offset, type), false, "");
        offset += sizeof(type) + length;

        CHECK(data.Copy<uint32>(offset, crc), false, "");
        crc = Endian::BigToNative(crc);
        offset += sizeof(crc);

        // TODO:Add CRC Validation

        chunks.emplace_back(ChunkInfo{ chunk_offset, length, type, crc });

        switch (type) {
        //Critical Chunks
        case IHDR_Type: {
            if (chunks.size() != 1) {
                errList.AddError("IHDR must be the first chunk in the PNG datastream (found at offset 0x%llX)", chunk_offset);
            }
            if (ihdr.has_value()) {
                errList.AddError("Duplicate IHDR chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (length != sizeof(IHDR)) {
                errList.AddError("Invalid IHDR chunk length: %u (expected %zu)", length, sizeof(IHDR));
                break;
            }

            IHDR chunk{};
            CHECK(data.Copy<IHDR>(chunk_offset + 8, chunk), false, "");
            chunk.width  = Endian::BigToNative(chunk.width);
            chunk.height = Endian::BigToNative(chunk.height);

            if (chunk.width == 0 || chunk.width > 0x7FFFFFFF) {
                errList.AddError("Invalid IHDR width: %u", chunk.width);
            }
            if (chunk.height == 0 || chunk.height > 0x7FFFFFFF) {
                errList.AddError("Invalid IHDR height: %u", chunk.height);
            }
            if (!chunk.respects_color_type()) {
                errList.AddError(
                      "Invalid IHDR ColorType (%u) / BitDepth (%u) combination",
                      static_cast<uint8>(chunk.color_type),
                      static_cast<uint8>(chunk.bit_depth));
            }
            if (chunk.compression_method != 0) {
                errList.AddWarning("Unknown IHDR compression method: %u", chunk.compression_method);
            }
            if (chunk.filter_method != 0) {
                errList.AddWarning("Unknown IHDR filter method: %u", chunk.filter_method);
            }
            if (chunk.interlace_method != 0 && chunk.interlace_method != 1) {
                errList.AddWarning("Unknown IHDR interlace method: %u", chunk.interlace_method);
            }

            ihdr.emplace(chunk);
            break;
        }
        case PLTE_Type: {
            if (plte.has_value()) {
                errList.AddError("Duplicate PLTE chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!ihdr.has_value()) {
                errList.AddError("PLTE chunk at offset 0x%llX appeared before IHDR", chunk_offset);
                break;
            }
            const auto& temp_ihdr = ihdr.value();
            if (temp_ihdr.color_type == ColorType::GreyScale || temp_ihdr.color_type == ColorType::GreyscaleWithAlpha) {
                errList.AddError("PLTE chunk cannot appear with Greyscale color types");
            }
            if (!idatIndices.empty()) {
                errList.AddError("PLTE chunk must appear before any IDAT chunk");
            }
            if (length < 3 || length > 768 || (length % 3) != 0) {
                errList.AddError("Invalid PLTE chunk length: %u (must be a multiple of 3 between 3 and 768)", length);
                break;
            }

            PLTE chunk{};
            chunk.entries.reserve(length / sizeof(RGB));
            const uint64 data_offset = chunk_offset + 8;
            uint32 data_read         = 0;
            while (data_read < length) {
                RGB entry{};
                CHECK(data.Copy<RGB>(data_offset + data_read, entry), false, "");
                data_read += sizeof(RGB);
                chunk.entries.push_back(entry);
            }

            if (!chunk.number_of_entries_is_correct(static_cast<uint8>(temp_ihdr.bit_depth))) {
                errList.AddError(
                      "Invalid PLTE entry count (%zu) for bit depth %u",
                      chunk.entries.size(),
                      static_cast<uint8>(temp_ihdr.bit_depth));
            }
            plte.emplace(std::move(chunk));
            break;
        }
        case IDAT_Type: {
            const size_t index = chunks.size() - 1;
            if (!idatIndices.empty() && idatIndices.back() + 1 != index) {
                errList.AddError("Non-consecutive IDAT chunk at offset 0x%llX", chunk_offset);
            }
            idatIndices.push_back(index);
            idatTotalSize += length;
            break;
        }
        case IEND_Type: {
            if (length != 0) {
                errList.AddError("Invalid IEND chunk length: %u (expected 0)", length);
            }
            has_iend = true;
            if (offset < dataSize) {
                trailingDataOffset = offset;
                trailingDataSize   = dataSize - offset;
                errList.AddWarning(
                      "Trailing data detected after IEND: %llu bytes at offset 0x%llX",
                      trailingDataSize,
                      trailingDataOffset);
            }
            break;
        }
        //TO DO: Add The Ancillary Chunks as well
        }

        if (has_iend) {
            break;
        }
    }

    if (!has_iend && offset < dataSize) {
        errList.AddError("Truncated chunk header at offset 0x%llX (%llu bytes remaining)", offset, dataSize - offset);
    }
    if (!ihdr.has_value()) {
        errList.AddError("Missing mandatory IHDR chunk");
    }
    if (idatIndices.empty()) {
        errList.AddError("Missing mandatory IDAT chunk");
    }
    if (!has_iend) {
        errList.AddError("Missing mandatory IEND chunk");
    }
    if (ihdr.has_value() && ihdr->color_type == ColorType::IndexedColor && !plte.has_value()) {
        errList.AddError("Missing mandatory PLTE chunk for IndexedColor image");
    }

    return ihdr.has_value();
}

bool PNGFile::LoadImageToObject(Image& img, uint32 index)
{
    Buffer buf;
    auto bf = obj->GetData().GetEntireFile();
    if (bf.IsValid() == false) {
        buf = this->obj->GetData().CopyEntireFile();
        CHECK(buf.IsValid(), false, "Fail to copy Entire file");
        bf = (BufferView) buf;
    }
    CHECK(img.Create(bf), false, "");

    return true;
}

GView::Utils::JsonBuilderInterface* PNGFile::GetSmartAssistantContext(const std::string_view& prompt, std::string_view displayPrompt)
{
    auto builder = GView::Utils::JsonBuilderInterface::Create();
    builder->AddU16String("Name", obj->GetName());
    builder->AddUInt("ContentSize", obj->GetData().GetSize());
    builder->AddUInt("ChunksCount", chunks.size());
    if (ihdr.has_value()) {
        builder->AddUInt("Width", ihdr->width);
        builder->AddUInt("Height", ihdr->height);
        builder->AddUInt("BitDepth", static_cast<uint8>(ihdr->bit_depth));
        builder->AddUInt("ColorType", static_cast<uint8>(ihdr->color_type));
    }
    return builder;
}
