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
        // Ancillary Chunks 
        // Fixed-size ones
        case acTL_Type: {
            if (actl.has_value()) {
                errList.AddError("Duplicate acTL chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!idatIndices.empty()) {
                errList.AddError("acTL chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }
            if (length != sizeof(acTL)) {
                errList.AddError("Invalid acTL chunk length: %u (expected %zu)", length, sizeof(acTL));
                break;
            }

            acTL chunk{};
            CHECK(data.Copy<acTL>(chunk_offset + 8, chunk), false, "");
            chunk.num_frames = Endian::BigToNative(chunk.num_frames);
            chunk.num_plays  = Endian::BigToNative(chunk.num_plays);

            if (chunk.num_frames == 0) {
                errList.AddError("Invalid acTL num_frames: 0 (must be >= 1)");
            }
            actl.emplace(chunk);
            break;
        }
        case cHRM_Type: {
            if (chrm.has_value()) {
                errList.AddError("Duplicate cHRM chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("cHRM chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (length != sizeof(cHRM)) {
                errList.AddError("Invalid cHRM chunk length: %u (expected %zu)", length, sizeof(cHRM));
                break;
            }

            cHRM chunk{};
            CHECK(data.Copy<cHRM>(chunk_offset + 8, chunk), false, "");
            chunk.white_point_x = Endian::BigToNative(chunk.white_point_x);
            chunk.white_point_y = Endian::BigToNative(chunk.white_point_y);
            chunk.red_x         = Endian::BigToNative(chunk.red_x);
            chunk.red_y         = Endian::BigToNative(chunk.red_y);
            chunk.green_x       = Endian::BigToNative(chunk.green_x);
            chunk.green_y       = Endian::BigToNative(chunk.green_y);
            chunk.blue_x        = Endian::BigToNative(chunk.blue_x);
            chunk.blue_y        = Endian::BigToNative(chunk.blue_y);

            chrm.emplace(chunk);
            break;
        }
        case cICP_Type: {
            if (cicp.has_value()) {
                errList.AddError("Duplicate cICP chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("cICP chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (length != sizeof(cICP)) {
                errList.AddError("Invalid cICP chunk length: %u (expected %zu)", length, sizeof(cICP));
                break;
            }

            cICP chunk{};
            CHECK(data.Copy<cICP>(chunk_offset + 8, chunk), false, "");
            if (chunk.matrix_coefficients != 0) {
                errList.AddWarning("Unexpected cICP matrix_coefficients: %u (PNG-3 expects 0 for RGB)", chunk.matrix_coefficients);
            }
            if (chunk.video_full_range_flag > 1) {
                errList.AddWarning("Invalid cICP video_full_range_flag: %u (expected 0 or 1)", chunk.video_full_range_flag);
            }
            cicp.emplace(chunk);
            break;
        }
        case cLLI_Type: {
            if (clli.has_value()) {
                errList.AddError("Duplicate cLLI chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("cLLI chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (length != sizeof(cLLI)) {
                errList.AddError("Invalid cLLI chunk length: %u (expected %zu)", length, sizeof(cLLI));
                break;
            }

            cLLI chunk{};
            CHECK(data.Copy<cLLI>(chunk_offset + 8, chunk), false, "");
            chunk.max_cll  = Endian::BigToNative(chunk.max_cll);
            chunk.max_fall = Endian::BigToNative(chunk.max_fall);

            clli.emplace(chunk);
            break;
        }
        case fcTL_Type: {
            if (length != sizeof(fcTL)) {
                errList.AddError("Invalid fcTL chunk length at offset 0x%llX: %u (expected %zu)", chunk_offset, length, sizeof(fcTL));
                break;
            }

            fcTL chunk{};
            CHECK(data.Copy<fcTL>(chunk_offset + 8, chunk), false, "");
            chunk.sequence_number = Endian::BigToNative(chunk.sequence_number);
            chunk.width           = Endian::BigToNative(chunk.width);
            chunk.height          = Endian::BigToNative(chunk.height);
            chunk.x_offset        = Endian::BigToNative(chunk.x_offset);
            chunk.y_offset        = Endian::BigToNative(chunk.y_offset);
            chunk.delay_num       = Endian::BigToNative(chunk.delay_num);
            chunk.delay_den       = Endian::BigToNative(chunk.delay_den);

            if (chunk.width == 0 || chunk.height == 0) {
                errList.AddError("Invalid fcTL dimensions at offset 0x%llX: %u x %u", chunk_offset, chunk.width, chunk.height);
            }
            if (ihdr.has_value()) {
                if (static_cast<uint64>(chunk.x_offset) + chunk.width > ihdr->width ||
                    static_cast<uint64>(chunk.y_offset) + chunk.height > ihdr->height) {
                    errList.AddError("fcTL frame region at offset 0x%llX exceeds IHDR canvas bounds", chunk_offset);
                }
            }
            if (static_cast<uint8>(chunk.dispose_op) > 2) {
                errList.AddWarning("Unknown fcTL dispose_op (%u) at offset 0x%llX", static_cast<uint8>(chunk.dispose_op), chunk_offset);
            }
            if (static_cast<uint8>(chunk.blend_op) > 1) {
                errList.AddWarning("Unknown fcTL blend_op (%u) at offset 0x%llX", static_cast<uint8>(chunk.blend_op), chunk_offset);
            }

            fctlChunks.push_back(chunk);
            break;
        }
        case gAMA_Type: {
            if (gama.has_value()) {
                errList.AddError("Duplicate gAMA chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("gAMA chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (length != sizeof(gAMA)) {
                errList.AddError("Invalid gAMA chunk length: %u (expected %zu)", length, sizeof(gAMA));
                break;
            }

            gAMA chunk{};
            CHECK(data.Copy<gAMA>(chunk_offset + 8, chunk), false, "");
            chunk.image_gamma = Endian::BigToNative(chunk.image_gamma);
            if (chunk.image_gamma == 0) {
                errList.AddWarning("gAMA chunk has gamma value of 0");
            }
            gama.emplace(chunk);
            break;
        }
        case mDCV_Type: {
            if (mdcv.has_value()) {
                errList.AddError("Duplicate mDCV chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("mDCV chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (length != sizeof(mDCV)) {
                errList.AddError("Invalid mDCV chunk length: %u (expected %zu)", length, sizeof(mDCV));
                break;
            }

            mDCV chunk{};
            CHECK(data.Copy<mDCV>(chunk_offset + 8, chunk), false, "");
            chunk.red_x         = Endian::BigToNative(chunk.red_x);
            chunk.red_y         = Endian::BigToNative(chunk.red_y);
            chunk.green_x       = Endian::BigToNative(chunk.green_x);
            chunk.green_y       = Endian::BigToNative(chunk.green_y);
            chunk.blue_x        = Endian::BigToNative(chunk.blue_x);
            chunk.blue_y        = Endian::BigToNative(chunk.blue_y);
            chunk.white_point_x = Endian::BigToNative(chunk.white_point_x);
            chunk.white_point_y = Endian::BigToNative(chunk.white_point_y);
            chunk.max_luminance = Endian::BigToNative(chunk.max_luminance);
            chunk.min_luminance = Endian::BigToNative(chunk.min_luminance);

            if (chunk.min_luminance > chunk.max_luminance) {
                errList.AddWarning("mDCV min_luminance (%u) exceeds max_luminance (%u)", chunk.min_luminance, chunk.max_luminance);
            }
            mdcv.emplace(chunk);
            break;
        }
        case pHYs_Type: {
            if (phys.has_value()) {
                errList.AddError("Duplicate pHYs chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!idatIndices.empty()) {
                errList.AddError("pHYs chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }
            if (length != sizeof(pHYs)) {
                errList.AddError("Invalid pHYs chunk length: %u (expected %zu)", length, sizeof(pHYs));
                break;
            }

            pHYs chunk{};
            CHECK(data.Copy<pHYs>(chunk_offset + 8, chunk), false, "");
            chunk.pixels_per_unit_x = Endian::BigToNative(chunk.pixels_per_unit_x);
            chunk.pixels_per_unit_y = Endian::BigToNative(chunk.pixels_per_unit_y);
            if (static_cast<uint8>(chunk.unit_specifier) > 1) {
                errList.AddWarning("Unknown pHYs unit specifier: %u", static_cast<uint8>(chunk.unit_specifier));
            }
            phys.emplace(chunk);
            break;
        }
        case sRGB_Type: {
            if (srgb.has_value()) {
                errList.AddError("Duplicate sRGB chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("sRGB chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (iccp.has_value()) {
                errList.AddWarning("Both sRGB and iCCP chunks are present");
            }
            if (length != sizeof(sRGB)) {
                errList.AddError("Invalid sRGB chunk length: %u (expected %zu)", length, sizeof(sRGB));
                break;
            }

            sRGB chunk{};
            CHECK(data.Copy<sRGB>(chunk_offset + 8, chunk), false, "");
            if (static_cast<uint8>(chunk.rendering_intent) > 3) {
                errList.AddWarning("Unknown sRGB rendering intent: %u", static_cast<uint8>(chunk.rendering_intent));
            }
            srgb.emplace(chunk);
            break;
        }
        case tIME_Type: {
            if (time.has_value()) {
                errList.AddError("Duplicate tIME chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (length != sizeof(tIME)) {
                errList.AddError("Invalid tIME chunk length: %u (expected %zu)", length, sizeof(tIME));
                break;
            }

            tIME chunk{};
            CHECK(data.Copy<tIME>(chunk_offset + 8, chunk), false, "");
            chunk.year = Endian::BigToNative(chunk.year);

            if (chunk.month < 1 || chunk.month > 12 || chunk.day < 1 || chunk.day > 31 || chunk.hour > 23 || chunk.minute > 59 ||
                chunk.second > 60) {
                errList.AddWarning(
                      "Invalid tIME timestamp: %04u-%02u-%02u %02u:%02u:%02u",
                      chunk.year,
                      chunk.month,
                      chunk.day,
                      chunk.hour,
                      chunk.minute,
                      chunk.second);
            }
            time.emplace(chunk);
            break;
        }
        // TODO: Add The rest Ancillary Chunks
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
