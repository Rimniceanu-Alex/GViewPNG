#include "png.hpp"

using namespace GView::Type::PNG;

namespace
{
// Reads a null-terminated string starting at pos without crossing end and advances pos past the null terminator on success.
bool ReadNullTerminatedString(GView::Utils::DataCache& data, uint64& pos, uint64 end, std::string& out, uint32 maxLen = 0)
{
    out.clear();
    const uint64 maxScan = (maxLen > 0 && pos + static_cast<uint64>(maxLen) + 1 < end) ? (pos + static_cast<uint64>(maxLen) + 1) : end;
    while (pos < maxScan) {
        const uint32 toRead = static_cast<uint32>(std::min<uint64>(256, maxScan - pos));
        auto bv             = data.Get(pos, toRead, true);
        if (!bv.IsValid()) {
            return false;
        }
        const auto* ptr = bv.GetData();
        for (uint32 i = 0; i < toRead; i++) {
            if (ptr[i] == 0) {
                out.append(reinterpret_cast<const char*>(ptr), i);
                pos += i + 1;
                return true;
            }
        }
        out.append(reinterpret_cast<const char*>(ptr), toRead);
        pos += toRead;
    }
    return false;
}

bool ReadBytesToString(GView::Utils::DataCache& data, uint64 pos, uint32 len, std::string& out)
{
    out.clear();
    out.reserve(len);
    uint32 remaining = len;
    while (remaining > 0) {
        const uint32 toRead = std::min<uint32>(4096, remaining);
        auto bv             = data.Get(pos, toRead, true);
        if (!bv.IsValid()) {
            return false;
        }
        out.append(reinterpret_cast<const char*>(bv.GetData()), toRead);
        pos += toRead;
        remaining -= toRead;
    }
    return true;
}

bool IsAsciiLetter(uint8 ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

bool HasValidChunkTypeBytes(uint32 type)
{
    return IsAsciiLetter(static_cast<uint8>(type & 0xFF)) && IsAsciiLetter(static_cast<uint8>((type >> 8) & 0xFF)) &&
           IsAsciiLetter(static_cast<uint8>((type >> 16) & 0xFF)) && IsAsciiLetter(static_cast<uint8>((type >> 24) & 0xFF));
}

// Computes PNG's standard IEEE 802.3 CRC-32 over [Chunk Type (4B) + Chunk Data (length B)].
// GView::Hashes::CRC32 with JAMCRC uses init=0xFFFFFFFF, poly=0xEDB88320, final XOR=0xFFFFFFFF.
uint32 ComputeChunkCRC(GView::Utils::DataCache& data, uint64 typeOffset, uint32 dataLength)
{
    GView::Hashes::CRC32 hasher;
    hasher.Init(GView::Hashes::CRC32Type::JAMCRC);

    uint64 pos       = typeOffset;
    uint64 remaining = 4ULL + dataLength;
    while (remaining > 0) {
        const uint32 toRead = static_cast<uint32>(std::min<uint64>(65536, remaining));
        auto bv             = data.Get(pos, toRead, true);
        if (!bv.IsValid()) {
            break;
        }
        hasher.Update(bv);
        pos += toRead;
        remaining -= toRead;
    }

    uint32 computed = 0;
    hasher.Final(computed);
    return computed;
}
} // namespace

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

        const uint32 computed_crc = ComputeChunkCRC(data, chunk_offset + 4, length);
        const auto& chunkInfo     = chunks.emplace_back(ChunkInfo{ chunk_offset, length, type, crc, computed_crc });

        if (!HasValidChunkTypeBytes(type)) {
            errList.AddError("Chunk at offset 0x%llX has non-ASCII-letter type bytes (0x%08X)", chunk_offset, Endian::BigToNative(type));
        } else if (chunkInfo.IsReserved()) {
            errList.AddWarning("Chunk '%s' at offset 0x%llX has reserved bit set (byte 2 is lowercase)", chunkInfo.GetTypeName().c_str(), chunk_offset);
        }

        if (!chunkInfo.crc_is_valid()) {
            errList.AddError(
                  "CRC mismatch in '%s' chunk at offset 0x%llX (stored: 0x%08X, computed: 0x%08X)",
                  chunkInfo.GetTypeName().c_str(),
                  chunk_offset,
                  crc,
                  computed_crc);
        }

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
        // (ColorType-dependent & simple variable)
        case bKGD_Type: {
            if (bkgd.has_value()) {
                errList.AddError("Duplicate bKGD chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!ihdr.has_value()) {
                errList.AddError("bKGD chunk at offset 0x%llX appeared before IHDR", chunk_offset);
                break;
            }
            if (!idatIndices.empty()) {
                errList.AddError("bKGD chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }

            bKGD chunk{};
            const uint64 data_offset = chunk_offset + 8;
            bool valid               = true;
            switch (ihdr->color_type) {
            case ColorType::IndexedColor:
                if (length != 1) {
                    errList.AddError("Invalid bKGD chunk length for IndexedColor: %u (expected 1)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint8>(data_offset, chunk.palette_index), false, "");
                if (!plte.has_value()) {
                    errList.AddError("bKGD chunk for IndexedColor must appear after PLTE");
                } else if (chunk.palette_index >= plte->entries.size()) {
                    errList.AddError(
                          "bKGD palette index (%u) exceeds PLTE entries count (%zu)",
                          chunk.palette_index,
                          plte->entries.size());
                }
                break;
            case ColorType::GreyScale:
            case ColorType::GreyscaleWithAlpha:
                if (length != 2) {
                    errList.AddError("Invalid bKGD chunk length for Greyscale: %u (expected 2)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint16>(data_offset, chunk.greyscale), false, "");
                chunk.greyscale = Endian::BigToNative(chunk.greyscale);
                break;
            case ColorType::TrueColor:
            case ColorType::TrueColorWithAlpha:
                if (length != 6) {
                    errList.AddError("Invalid bKGD chunk length for TrueColor: %u (expected 6)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint16>(data_offset, chunk.red), false, "");
                CHECK(data.Copy<uint16>(data_offset + 2, chunk.green), false, "");
                CHECK(data.Copy<uint16>(data_offset + 4, chunk.blue), false, "");
                chunk.red   = Endian::BigToNative(chunk.red);
                chunk.green = Endian::BigToNative(chunk.green);
                chunk.blue  = Endian::BigToNative(chunk.blue);
                break;
            default:
                errList.AddError("Cannot parse bKGD chunk for unknown color type (%u)", static_cast<uint8>(ihdr->color_type));
                valid = false;
                break;
            }

            if (valid) {
                bkgd.emplace(chunk);
            }
            break;
        }
        case eXIf_Type: {
            if (exif.has_value()) {
                errList.AddError("Duplicate eXIf chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (length < 8) {
                errList.AddWarning("eXIf chunk at offset 0x%llX is shorter than a TIFF header (%u bytes)", chunk_offset, length);
            } else {
                uint8 tiffHeader[4]{};
                CHECK(data.Copy<uint8[4]>(chunk_offset + 8, tiffHeader), false, "");
                const bool isLittleEndianTiff = (tiffHeader[0] == 'I' && tiffHeader[1] == 'I' && tiffHeader[2] == 0x2A && tiffHeader[3] == 0x00);
                const bool isBigEndianTiff    = (tiffHeader[0] == 'M' && tiffHeader[1] == 'M' && tiffHeader[2] == 0x00 && tiffHeader[3] == 0x2A);
                if (!isLittleEndianTiff && !isBigEndianTiff) {
                    errList.AddWarning("eXIf chunk at offset 0x%llX does not start with a valid TIFF header", chunk_offset);
                }
            }
            exif.emplace(eXIf{ chunk_offset + 8, length });
            break;
        }
        case fdAT_Type: {
            if (length < 4) {
                errList.AddError("Invalid fdAT chunk length at offset 0x%llX: %u (expected >= 4)", chunk_offset, length);
                break;
            }
            uint32 seq = 0;
            CHECK(data.Copy<uint32>(chunk_offset + 8, seq), false, "");
            seq = Endian::BigToNative(seq);
            fdatChunks.push_back(fdAT{ seq, chunk_offset + 12, length - 4 });
            break;
        }
        case hIST_Type: {
            if (hist.has_value()) {
                errList.AddError("Duplicate hIST chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!plte.has_value()) {
                errList.AddError("hIST chunk at offset 0x%llX must appear after PLTE", chunk_offset);
                break;
            }
            if (!idatIndices.empty()) {
                errList.AddError("hIST chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }
            const size_t expectedLength = plte->entries.size() * sizeof(uint16);
            if (length != expectedLength) {
                errList.AddError("Invalid hIST chunk length: %u (expected %zu for %zu PLTE entries)", length, expectedLength, plte->entries.size());
                break;
            }

            hIST chunk{};
            chunk.frequencies.reserve(plte->entries.size());
            const uint64 data_offset = chunk_offset + 8;
            for (size_t i = 0; i < plte->entries.size(); i++) {
                uint16 freq = 0;
                CHECK(data.Copy<uint16>(data_offset + i * sizeof(uint16), freq), false, "");
                chunk.frequencies.push_back(Endian::BigToNative(freq));
            }
            hist.emplace(std::move(chunk));
            break;
        }
        case sBIT_Type: {
            if (sbit.has_value()) {
                errList.AddError("Duplicate sBIT chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!ihdr.has_value()) {
                errList.AddError("sBIT chunk at offset 0x%llX appeared before IHDR", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("sBIT chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }

            sBIT chunk{};
            const uint64 data_offset = chunk_offset + 8;
            const uint8 maxBits      = (ihdr->color_type == ColorType::IndexedColor) ? 8 : static_cast<uint8>(ihdr->bit_depth);
            auto checkBits           = [&](uint8 bits, const char* channel) {
                if (bits == 0 || bits > maxBits) {
                    errList.AddWarning("Invalid sBIT %s value: %u (expected 1..%u)", channel, bits, maxBits);
                }
            };

            bool valid = true;
            switch (ihdr->color_type) {
            case ColorType::GreyScale:
                if (length != 1) {
                    errList.AddError("Invalid sBIT chunk length for Greyscale: %u (expected 1)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint8>(data_offset, chunk.greyscale), false, "");
                checkBits(chunk.greyscale, "greyscale");
                break;
            case ColorType::TrueColor:
            case ColorType::IndexedColor:
                if (length != 3) {
                    errList.AddError("Invalid sBIT chunk length: %u (expected 3)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint8>(data_offset, chunk.red), false, "");
                CHECK(data.Copy<uint8>(data_offset + 1, chunk.green), false, "");
                CHECK(data.Copy<uint8>(data_offset + 2, chunk.blue), false, "");
                checkBits(chunk.red, "red");
                checkBits(chunk.green, "green");
                checkBits(chunk.blue, "blue");
                break;
            case ColorType::GreyscaleWithAlpha:
                if (length != 2) {
                    errList.AddError("Invalid sBIT chunk length for GreyscaleWithAlpha: %u (expected 2)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint8>(data_offset, chunk.greyscale), false, "");
                CHECK(data.Copy<uint8>(data_offset + 1, chunk.alpha), false, "");
                checkBits(chunk.greyscale, "greyscale");
                checkBits(chunk.alpha, "alpha");
                break;
            case ColorType::TrueColorWithAlpha:
                if (length != 4) {
                    errList.AddError("Invalid sBIT chunk length for TrueColorWithAlpha: %u (expected 4)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint8>(data_offset, chunk.red), false, "");
                CHECK(data.Copy<uint8>(data_offset + 1, chunk.green), false, "");
                CHECK(data.Copy<uint8>(data_offset + 2, chunk.blue), false, "");
                CHECK(data.Copy<uint8>(data_offset + 3, chunk.alpha), false, "");
                checkBits(chunk.red, "red");
                checkBits(chunk.green, "green");
                checkBits(chunk.blue, "blue");
                checkBits(chunk.alpha, "alpha");
                break;
            default:
                errList.AddError("Cannot parse sBIT chunk for unknown color type (%u)", static_cast<uint8>(ihdr->color_type));
                valid = false;
                break;
            }

            if (valid) {
                sbit.emplace(chunk);
            }
            break;
        }
        case tRNS_Type: {
            if (trns.has_value()) {
                errList.AddError("Duplicate tRNS chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (!ihdr.has_value()) {
                errList.AddError("tRNS chunk at offset 0x%llX appeared before IHDR", chunk_offset);
                break;
            }
            if (!idatIndices.empty()) {
                errList.AddError("tRNS chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }

            tRNS chunk{};
            const uint64 data_offset = chunk_offset + 8;
            bool valid               = true;
            switch (ihdr->color_type) {
            case ColorType::GreyScale:
                if (length != 2) {
                    errList.AddError("Invalid tRNS chunk length for Greyscale: %u (expected 2)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint16>(data_offset, chunk.greyscale), false, "");
                chunk.greyscale = Endian::BigToNative(chunk.greyscale);
                break;
            case ColorType::TrueColor:
                if (length != 6) {
                    errList.AddError("Invalid tRNS chunk length for TrueColor: %u (expected 6)", length);
                    valid = false;
                    break;
                }
                CHECK(data.Copy<uint16>(data_offset, chunk.red), false, "");
                CHECK(data.Copy<uint16>(data_offset + 2, chunk.green), false, "");
                CHECK(data.Copy<uint16>(data_offset + 4, chunk.blue), false, "");
                chunk.red   = Endian::BigToNative(chunk.red);
                chunk.green = Endian::BigToNative(chunk.green);
                chunk.blue  = Endian::BigToNative(chunk.blue);
                break;
            case ColorType::IndexedColor:
                if (!plte.has_value()) {
                    errList.AddError("tRNS chunk for IndexedColor must appear after PLTE");
                    valid = false;
                    break;
                }
                if (length == 0 || length > plte->entries.size()) {
                    errList.AddError(
                          "Invalid tRNS chunk length for IndexedColor: %u (expected 1..%zu)",
                          length,
                          plte->entries.size());
                    valid = false;
                    break;
                }
                chunk.palette_alphas.resize(length);
                for (uint32 i = 0; i < length; i++) {
                    CHECK(data.Copy<uint8>(data_offset + i, chunk.palette_alphas[i]), false, "");
                }
                break;
            case ColorType::GreyscaleWithAlpha:
            case ColorType::TrueColorWithAlpha:
                errList.AddError("tRNS chunk is forbidden for color types with an alpha channel");
                valid = false;
                break;
            default:
                errList.AddError("Cannot parse tRNS chunk for unknown color type (%u)", static_cast<uint8>(ihdr->color_type));
                valid = false;
                break;
            }

            if (valid) {
                trns.emplace(std::move(chunk));
            }
            break;
        }
        // Null-terminated string & metadata chunks
        case iCCP_Type: {
            if (iccp.has_value()) {
                errList.AddError("Duplicate iCCP chunk at offset 0x%llX", chunk_offset);
                break;
            }
            if (plte.has_value() || !idatIndices.empty()) {
                errList.AddError("iCCP chunk at offset 0x%llX must appear before PLTE and IDAT", chunk_offset);
            }
            if (srgb.has_value()) {
                errList.AddWarning("Both iCCP and sRGB chunks are present");
            }

            uint64 pos       = chunk_offset + 8;
            const uint64 end = pos + length;
            iCCP chunk{};
            if (!ReadNullTerminatedString(data, pos, end, chunk.name, 79) || chunk.name.empty()) {
                errList.AddError("Invalid iCCP profile name at offset 0x%llX", chunk_offset);
                break;
            }
            if (pos >= end) {
                errList.AddError("Truncated iCCP chunk at offset 0x%llX (missing compression method)", chunk_offset);
                break;
            }
            CHECK(data.Copy<uint8>(pos, chunk.compression_method), false, "");
            pos++;
            if (chunk.compression_method != 0) {
                errList.AddWarning("Unknown iCCP compression method: %u", chunk.compression_method);
            }
            chunk.profile_offset = pos;
            chunk.profile_size   = static_cast<uint32>(end - pos);
            iccp.emplace(std::move(chunk));
            break;
        }
        case iTXt_Type: {
            uint64 pos       = chunk_offset + 8;
            const uint64 end = pos + length;
            iTXt chunk{};
            if (!ReadNullTerminatedString(data, pos, end, chunk.keyword, 79) || chunk.keyword.empty()) {
                errList.AddError("Invalid iTXt keyword at offset 0x%llX", chunk_offset);
                break;
            }
            if (pos + 2 > end) {
                errList.AddError("Truncated iTXt chunk at offset 0x%llX (missing compression fields)", chunk_offset);
                break;
            }
            CHECK(data.Copy<uint8>(pos, chunk.compression_flag), false, "");
            CHECK(data.Copy<uint8>(pos + 1, chunk.compression_method), false, "");
            pos += 2;
            if (chunk.compression_flag > 1) {
                errList.AddWarning("Invalid iTXt compression flag (%u) at offset 0x%llX", chunk.compression_flag, chunk_offset);
            }
            if (chunk.compression_flag == 1 && chunk.compression_method != 0) {
                errList.AddWarning("Unknown iTXt compression method (%u) at offset 0x%llX", chunk.compression_method, chunk_offset);
            }
            if (!ReadNullTerminatedString(data, pos, end, chunk.language_tag)) {
                errList.AddError("Truncated iTXt chunk at offset 0x%llX (missing language tag terminator)", chunk_offset);
                break;
            }
            if (!ReadNullTerminatedString(data, pos, end, chunk.translated_keyword)) {
                errList.AddError("Truncated iTXt chunk at offset 0x%llX (missing translated keyword terminator)", chunk_offset);
                break;
            }
            chunk.text_offset = pos;
            chunk.text_size   = static_cast<uint32>(end - pos);
            itxtChunks.push_back(std::move(chunk));
            break;
        }
        case sPLT_Type: {
            if (!idatIndices.empty()) {
                errList.AddError("sPLT chunk at offset 0x%llX must appear before IDAT", chunk_offset);
            }
            uint64 pos       = chunk_offset + 8;
            const uint64 end = pos + length;
            sPLT chunk{};
            if (!ReadNullTerminatedString(data, pos, end, chunk.palette_name, 79) || chunk.palette_name.empty()) {
                errList.AddError("Invalid sPLT palette name at offset 0x%llX", chunk_offset);
                break;
            }
            if (pos >= end) {
                errList.AddError("Truncated sPLT chunk at offset 0x%llX (missing sample depth)", chunk_offset);
                break;
            }
            CHECK(data.Copy<uint8>(pos, chunk.sample_depth), false, "");
            pos++;

            const uint64 rem = end - pos;
            if (chunk.sample_depth == 8) {
                if ((rem % 6) != 0) {
                    errList.AddError("Invalid sPLT (8-bit) payload size at offset 0x%llX: %llu bytes", chunk_offset, rem);
                    break;
                }
                const size_t count = static_cast<size_t>(rem / 6);
                chunk.entries.reserve(count);
                for (size_t i = 0; i < count; i++) {
                    uint8 rgba[4]{};
                    uint16 freq = 0;
                    CHECK(data.Copy<uint8[4]>(pos, rgba), false, "");
                    CHECK(data.Copy<uint16>(pos + 4, freq), false, "");
                    pos += 6;
                    chunk.entries.push_back(sPLTEntry{ rgba[0], rgba[1], rgba[2], rgba[3], Endian::BigToNative(freq) });
                }
            } else if (chunk.sample_depth == 16) {
                if ((rem % 10) != 0) {
                    errList.AddError("Invalid sPLT (16-bit) payload size at offset 0x%llX: %llu bytes", chunk_offset, rem);
                    break;
                }
                const size_t count = static_cast<size_t>(rem / 10);
                chunk.entries.reserve(count);
                for (size_t i = 0; i < count; i++) {
                    uint16 vals[5]{};
                    CHECK(data.Copy<uint16[5]>(pos, vals), false, "");
                    pos += 10;
                    chunk.entries.push_back(sPLTEntry{
                          Endian::BigToNative(vals[0]),
                          Endian::BigToNative(vals[1]),
                          Endian::BigToNative(vals[2]),
                          Endian::BigToNative(vals[3]),
                          Endian::BigToNative(vals[4]),
                    });
                }
            } else {
                errList.AddError("Invalid sPLT sample depth (%u) at offset 0x%llX (expected 8 or 16)", chunk.sample_depth, chunk_offset);
                break;
            }
            spltChunks.push_back(std::move(chunk));
            break;
        }
        case tEXt_Type: {
            uint64 pos       = chunk_offset + 8;
            const uint64 end = pos + length;
            tEXt chunk{};
            if (!ReadNullTerminatedString(data, pos, end, chunk.keyword, 79) || chunk.keyword.empty()) {
                errList.AddError("Invalid tEXt keyword at offset 0x%llX", chunk_offset);
                break;
            }
            constexpr uint32 MAX_TEXT_INLINE = 1024 * 1024; // cap inline copy at 1 MiB
            const uint32 rem                 = static_cast<uint32>(end - pos);
            const uint32 toCopy              = std::min<uint32>(rem, MAX_TEXT_INLINE);
            if (rem > MAX_TEXT_INLINE) {
                errList.AddWarning("tEXt chunk '%s' truncated in memory to %u bytes (actual: %u bytes)", chunk.keyword.c_str(), MAX_TEXT_INLINE, rem);
            }
            CHECK(ReadBytesToString(data, pos, toCopy, chunk.text), false, "");
            textChunks.push_back(std::move(chunk));
            break;
        }
        case zTXt_Type: {
            uint64 pos       = chunk_offset + 8;
            const uint64 end = pos + length;
            zTXt chunk{};
            if (!ReadNullTerminatedString(data, pos, end, chunk.keyword, 79) || chunk.keyword.empty()) {
                errList.AddError("Invalid zTXt keyword at offset 0x%llX", chunk_offset);
                break;
            }
            if (pos >= end) {
                errList.AddError("Truncated zTXt chunk at offset 0x%llX (missing compression method)", chunk_offset);
                break;
            }
            CHECK(data.Copy<uint8>(pos, chunk.compression_method), false, "");
            pos++;
            if (chunk.compression_method != 0) {
                errList.AddWarning("Unknown zTXt compression method (%u) at offset 0x%llX", chunk.compression_method, chunk_offset);
            }
            chunk.text_offset = pos;
            chunk.text_size   = static_cast<uint32>(end - pos);
            ztxtChunks.push_back(std::move(chunk));
            break;
        }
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
