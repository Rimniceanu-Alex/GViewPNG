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

    auto& data = this->obj->GetData();

    uint64 first_8_bytes = 0;
    CHECK(data.Copy<uint64>(0, first_8_bytes), false, "");

    if(first_8_bytes != MAGIC_PNG){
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

        CHECK(offset + static_cast<uint64>(length) + 8 <= dataSize, false, "");

        CHECK(data.Copy<uint32>(offset, type), false, "");
        offset += sizeof(type) + length;

        CHECK(data.Copy<uint32>(offset, crc), false, "");
        crc = Endian::BigToNative(crc);
        offset += sizeof(crc);

        // Add CRC Validation

        chunks.emplace_back(ChunkInfo{ chunk_offset, length, type, crc });

        switch (type) {
        case IHDR_Type: {
            CHECK(chunks.size() == 1, false, "");
            CHECK(!ihdr.has_value(), false, "");
            CHECK(length == sizeof(IHDR), false, "");

            IHDR h{};
            CHECK(data.Copy<IHDR>(chunk_offset + 8, h), false, "");
            h.width  = Endian::BigToNative(h.width);
            h.height = Endian::BigToNative(h.height);

            CHECK(h.width != 0, false, "Width can not be 0");
            CHECK(h.height != 0, false, "Height can not be 0");
            CHECK(h.respects_color_type(), false, "Invalid IHDR ColorType-BitDepth combination");
            
            CHECK(h.compression_method == 0, false, "Unknown IHDR compression method");

            CHECK(h.filter_method == 0, false, "Unknown IHDR filter method");

            CHECK ((h.interlace_method == 0 || h.interlace_method ==1), false, "Unknown IHDR interlace method");

            ihdr.emplace(h);
            break;
        }
        }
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
