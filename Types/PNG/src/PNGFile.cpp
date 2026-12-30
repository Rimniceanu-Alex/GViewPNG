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

        // TODO:Add CRC Validation

        chunks.emplace_back(ChunkInfo{ chunk_offset, length, type, crc });

        switch (type) {
        case IHDR_Type: {
            CHECK(chunks.size() == 1, false, "");//Must bee the first Chunk
            CHECK(!ihdr.has_value(), false, "");//Unique
            CHECK(length == sizeof(IHDR), false, "");

            IHDR chunk{};
            CHECK(data.Copy<IHDR>(chunk_offset + 8, chunk), false, "");
            chunk.width  = Endian::BigToNative(chunk.width);
            chunk.height = Endian::BigToNative(chunk.height);

            CHECK(chunk.width != 0, false, "Width can not be 0");
            CHECK(chunk.height != 0, false, "Height can not be 0");
            CHECK(chunk.respects_color_type(), false, "Invalid IHDR ColorType-BitDepth combination");
            CHECK(chunk.compression_method == 0, false, "Unknown IHDR compression method");
            CHECK(chunk.filter_method == 0, false, "Unknown IHDR filter method");
            CHECK ((chunk.interlace_method == 0 || chunk.interlace_method ==1), false, "Unknown IHDR interlace method");

            ihdr.emplace(std::move(chunk));
            break;
        }
        case PLTE_Type:{
            CHECK(!plte.has_value(), false, "");
            CHECK(ihdr.has_value(), false, "Malformed Datastream");
            IHDR temp_ihdr = ihdr.value();
            CHECK((temp_ihdr.color_type !=ColorType::GreyScale && temp_ihdr.color_type !=ColorType::GreyscaleWithAlpha), false, "PLTE can not appear with Greyscale");
            CHECK(idatIndices.empty(), false, "PLTE must appear before any IDAT Chunk");
            PLTE chunk{};
            uint64 data_offset = chunk_offset + 8;
            uint32 data_read = 0;
            CHECK((length >= 3 && length <= 768 && (length % 3) == 0), false, "Invalid PLTE Length");
            while(data_read<length){
                RGB entry;
                CHECK(data.Copy<RGB>(data_offset+data_read, entry), false, "");
                data_read+=sizeof(RGB);
                chunk.entries.push_back(entry);
            }
            CHECK(chunk.number_of_entries_is_correct(static_cast<uint8>(ihdr.value().bit_depth)), false, "");
            plte.emplace(std::move(chunk));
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
