#pragma once 

#include "GView.hpp"
#include <optional>

namespace GView
{
namespace Type
{
	namespace PNG
	{	
		constexpr uint64 MAGIC_PNG = 0x0A1A0A0D474E5089;
        //Critical Chunks
        constexpr uint32 IHDR_Type = 0x52444849;//Unique
        constexpr uint32 PLTE_Type = 0x45544C50;//Unique
        constexpr uint32 IDAT_Type = 0x54414449;
        constexpr uint32 IEND_Type = 0x444E4549;//Unique
        //Ancillary
        constexpr uint32 acTL_Type = 0x4C546361;//Unique (APNG)
        constexpr uint32 bKGD_Type = 0x44474B62;//Unique
        constexpr uint32 cHRM_Type = 0x4D524863;//Unique
        constexpr uint32 cICP_Type = 0x50434963;//Unique (PNG-3 HDR)
        constexpr uint32 cLLI_Type = 0x494C4C63;//Unique (PNG-3 HDR)
        constexpr uint32 eXIf_Type = 0x66495865;//Unique (PNG-3)
        constexpr uint32 fcTL_Type = 0x4C546366;//Multiple (APNG)
        constexpr uint32 fdAT_Type = 0x54416466;//Multiple (APNG)
        constexpr uint32 gAMA_Type = 0x414D4167;//Unique
        constexpr uint32 hIST_Type = 0x54534968;//Unique
        constexpr uint32 iCCP_Type = 0x50434369;//Unique
        constexpr uint32 iTXt_Type = 0x74585469;//Multiple
        constexpr uint32 mDCV_Type = 0x5643446D;//Unique (PNG-3 HDR)
        constexpr uint32 pHYs_Type = 0x73594870;//Unique
        constexpr uint32 sBIT_Type = 0x54494273;//Unique
        constexpr uint32 sPLT_Type = 0x544C5073;//Multiple
        constexpr uint32 sRGB_Type = 0x42475273;//Unique
        constexpr uint32 tEXt_Type = 0x74584574;//Multiple
        constexpr uint32 tIME_Type = 0x454D4974;//Unique
        constexpr uint32 tRNS_Type = 0x534E5274;//Unique
        constexpr uint32 zTXt_Type = 0x7458547A;//Multiple

        

        struct RGB{
            uint8 red;
            uint8 green;
            uint8 blue;
        };

        enum class ColorType: uint8{
            GreyScale = 0,
            TrueColor = 2,
            IndexedColor = 3,
            GreyscaleWithAlpha = 4,
            TrueColorWithAlpha = 6,
        };

        enum class BitDepth: uint8{
            Value1 = 1,
            Value2 = 2,
            Value4 = 4,
            Value8 = 8,
            Value16 = 16,
        };

        enum class RenderingIntent: uint8{
            Perceptual = 0,
            RelativeColorimetric = 1,
            Saturation = 2,
            AbsoluteColorimetric = 3,
        };

        enum class PhysUnit: uint8{
            Unknown = 0,
            Meter = 1,
        };

        enum class DisposeOp: uint8{
            None = 0,
            Background = 1,
            Previous = 2,
        };

        enum class BlendOp: uint8{
            Source = 0,
            Over = 1,
        };

        struct ChunkInfo{
            uint64 file_offset;
            uint32 length;
            uint32 chunk_type;
            //Here is where the Chunk Data starts
            uint32 crc;
            uint32 computed_crc;
            uint64 GetDataOffset() const{return file_offset+8;};
            uint64 ChunkSize() const{return static_cast<uint64>(length) + 12;};
            bool IsAncillary() const{return (chunk_type & 0x20)!=0;};
            bool IsPrivate() const{return ((chunk_type>>8) & 0x20)!=0;};
            bool IsReserved() const{return ((chunk_type>>16) & 0x20)!=0;};
            bool IsSafeToCopy() const{return ((chunk_type>>24) & 0x20)!=0;};
            std::string GetTypeName() const{
                char name[4] = {
                    static_cast<char>(chunk_type & 0xFF),
                    static_cast<char>((chunk_type >> 8) & 0xFF),
                    static_cast<char>((chunk_type >> 16) & 0xFF),
                    static_cast<char>((chunk_type >> 24) & 0xFF),
                };
                return std::string(name, 4);
            }
            bool crc_is_valid() const{return crc == computed_crc;};
        };

        #pragma pack(push, 1)
        struct IHDR{
            uint32 width;//!=0
            uint32 height;//!=0
            BitDepth bit_depth;
            ColorType color_type;
            uint8 compression_method;
            uint8 filter_method;
            uint8 interlace_method;

            bool respects_color_type() const{
                switch(this->color_type){
                    case ColorType::GreyScale:{
                        return this->bit_depth == BitDepth::Value1 || this->bit_depth == BitDepth::Value2 ||
                               this->bit_depth == BitDepth::Value4 || this->bit_depth == BitDepth::Value8 ||
                               this->bit_depth == BitDepth::Value16;
                    };
                    case ColorType::TrueColor:{
                        return this->bit_depth == BitDepth::Value8 || this->bit_depth == BitDepth::Value16;
                    };
                    case ColorType::IndexedColor:{
                        return this->bit_depth == BitDepth::Value1 || this->bit_depth == BitDepth::Value2 ||
                               this->bit_depth == BitDepth::Value4 || this->bit_depth == BitDepth::Value8;
                    };
                    case ColorType::GreyscaleWithAlpha:{
                        return this->bit_depth == BitDepth::Value8 || this->bit_depth == BitDepth::Value16;
                    };
                    case ColorType::TrueColorWithAlpha:{
                        return this->bit_depth == BitDepth::Value8 || this->bit_depth == BitDepth::Value16;
                    };
                }
                return false;
            }
        };
        
        struct acTL{
            uint32 num_frames;
            uint32 num_plays;
        };
        
        struct cHRM{
            uint32 white_point_x;
            uint32 white_point_y;
            uint32 red_x;
            uint32 red_y;
            uint32 green_x;
            uint32 green_y;
            uint32 blue_x;
            uint32 blue_y;
        };

        struct cICP{
            uint8 color_primaries;
            uint8 transfer_function;
            uint8 matrix_coefficients;
            uint8 video_full_range_flag;
        };

        struct cLLI{
            uint32 max_cll;
            uint32 max_fall;
        };

        struct fcTL{
            uint32 sequence_number;
            uint32 width;
            uint32 height;
            uint32 x_offset;
            uint32 y_offset;
            uint16 delay_num;
            uint16 delay_den;
            DisposeOp dispose_op;
            BlendOp blend_op;
        };

        struct gAMA{
            uint32 image_gamma;
        };

        struct mDCV{
            uint16 red_x;
            uint16 red_y;
            uint16 green_x;
            uint16 green_y;
            uint16 blue_x;
            uint16 blue_y;
            uint16 white_point_x;
            uint16 white_point_y;
            uint32 max_luminance;
            uint32 min_luminance;
        };

        struct pHYs{
            uint32 pixels_per_unit_x;
            uint32 pixels_per_unit_y;
            PhysUnit unit_specifier;
        };

        struct sRGB{
            RenderingIntent rendering_intent;
        };

        struct tIME{
            uint16 year;
            uint8 month;//1-12
            uint8 day;//1-31
            uint8 hour;//0-23
            uint8 minute;//0-59
            uint8 second;//0-60 (60 for leap second)
        };

#pragma pack(pop) // Back to default packing

        struct PLTE{//Does NOT appear for colorType 0 and 4 (Greyscale + GreyscaleWithAlpha)
            std::vector<RGB>entries;//number of entries <= 2^(bitDepth)

            bool number_of_entries_is_correct(uint8 bit_depth) const{
                const uint32 max_entries = (bit_depth>=8) ? 256u : (1u << bit_depth);
                if(entries.size() >= 1 && entries.size() <= max_entries ){
                    return true;
                }
                return false;
            }
            //IF colortype==IndexedColor PLTE chunk is mandatory
        };

        struct bKGD{//Layout depends on IHDR color_type
            uint8 palette_index = 0;//ColorType 3
            uint16 greyscale = 0;//ColorType 0, 4 
            uint16 red = 0;//ColorType 2, 6
            uint16 green = 0;
            uint16 blue = 0;
        };

        struct eXIf{//Raw EXIF (TIFF) payload
            uint64 data_offset = 0;
            uint32 data_size = 0;
        };

        struct fdAT{//APNG frame data: 4-byte sequence_number + compressed frame data
            uint32 sequence_number = 0;
            uint64 data_offset = 0;
            uint32 data_size = 0;
        };

        struct hIST{//One uint16 frequency per PLTE entry
            std::vector<uint16> frequencies;
        };

        struct iCCP{
            std::string name;//1-79 bytes
            //null Separator
            uint8 compression_method = 0;//0 = zlib deflate
            uint64 profile_offset = 0;
            uint32 profile_size = 0;
        };

        struct iTXt{//International UTF-8 textual data
            std::string keyword;//1-79 bytes
            uint8 compression_flag = 0;//0 = uncompressed, 1 = compressed
            uint8 compression_method = 0;//0 = zlib deflate
            std::string language_tag;
            std::string translated_keyword;
            uint64 text_offset = 0;
            uint32 text_size = 0;
        };

        struct sBIT{//Significant bits; layout depends on IHDR color_type (1-4 bytes)
            uint8 greyscale = 0;//ColorType 0, 4
            uint8 red = 0;//ColorType 2, 3, 6
            uint8 green = 0;
            uint8 blue = 0;
            uint8 alpha = 0;//ColorType 4, 6
        };

        struct sPLTEntry{
            uint16 red = 0;//8-bit or 16-bit depending on sPLT::sample_depth
            uint16 green = 0;
            uint16 blue = 0;
            uint16 alpha = 0;
            uint16 frequency = 0;
        };

        struct sPLT{//Suggested palette
            std::string palette_name;//1-79 bytes
            uint8 sample_depth = 0;//8 or 16
            std::vector<sPLTEntry> entries;
        };

        struct tEXt{//Uncompressed Latin-1 textual data
            std::string keyword;//1-79 bytes
            std::string text;
        };

        struct tRNS{//Transparency; forbidden for ColorType 4 and 6
            uint16 greyscale = 0;//ColorType 0 (2 bytes)
            uint16 red = 0;//ColorType 2 (6 bytes total)
            uint16 green = 0;
            uint16 blue = 0;
            std::vector<uint8> palette_alphas;//ColorType 3 (1 byte per entry, <= PLTE entries)
        };

        struct zTXt{//Compressed Latin-1 textual data
            std::string keyword;//1-79 bytes
            uint8 compression_method = 0;//0 = zlib deflate
            uint64 text_offset = 0;
            uint32 text_size = 0;
        };

        inline GView::StandardPanelKeys PANEL_KEYS;

		class PNGFile : public TypeInterface, public View::ImageViewer::LoadImageInterface
		{
          public:
            std::vector<ChunkInfo> chunks;
            //Critical Chunks
            std::optional<IHDR> ihdr;
            std::optional<PLTE> plte;
            std::vector<size_t> idatIndices;
            uint64 idatTotalSize = 0;
            bool has_iend = false;
            //Ancillary Chunks (Unique)
            std::optional<acTL> actl;
            std::optional<bKGD> bkgd;
            std::optional<cHRM> chrm;
            std::optional<cICP> cicp;
            std::optional<cLLI> clli;
            std::optional<eXIf> exif;
            std::optional<gAMA> gama;
            std::optional<hIST> hist;
            std::optional<iCCP> iccp;
            std::optional<mDCV> mdcv;
            std::optional<pHYs> phys;
            std::optional<sBIT> sbit;
            std::optional<sRGB> srgb;
            std::optional<tIME> time;
            std::optional<tRNS> trns;
            //Ancillary Chunks (Vectors)
            std::vector<fcTL> fctlChunks;
            std::vector<fdAT> fdatChunks;
            std::vector<iTXt> itxtChunks;
            std::vector<sPLT> spltChunks;
            std::vector<tEXt> textChunks;
            std::vector<zTXt> ztxtChunks;

            //Trailing data (overlay) after IEND
            uint64 trailingDataOffset = 0;
            uint64 trailingDataSize   = 0;

            GView::Utils::ErrorList errList;

			Reference<GView::Utils::SelectionZoneInterface> selectionZoneInterface;

		  public:
            PNGFile();
            virtual ~PNGFile()
            {
            }

			bool Update();

			std::string_view GetTypeName() override
			{
                return "PNG";
			}
			void RunCommand(std::string_view) override
			{
			}

			bool LoadImageToObject(Image& img, uint32 index) override;

			uint32 GetSelectionZonesCount() override
			{
                CHECK(selectionZoneInterface.IsValid(), 0, "");
                return selectionZoneInterface->GetSelectionZonesCount();
			}

			TypeInterface::SelectionZone GetSelectionZone(uint32 index) override
			{
                static auto d = TypeInterface::SelectionZone{ 0, 0 };
                CHECK(selectionZoneInterface.IsValid(), d, "");
                CHECK(index < selectionZoneInterface->GetSelectionZonesCount(), d, "");

				return selectionZoneInterface->GetSelectionZone(index);
			}

            bool UpdateKeys(KeyboardControlsInterface* interface) override
            {
                PANEL_KEYS.Register(interface, true, true);
                return true;
            }

            GView::Utils::JsonBuilderInterface* GetSmartAssistantContext(const std::string_view& prompt, std::string_view displayPrompt) override;
        };
        namespace Panels
        {
            class Information : public AppCUI::Controls::TabPage
            {
                Reference<GView::Type::PNG::PNGFile> png;
                Reference<AppCUI::Controls::ListView> general;
                Reference<AppCUI::Controls::ListView> issues;

                void UpdateGeneralInformation();
                void UpdateIssues();
                void RecomputePanelsPositions();

              public:
                Information(Reference<GView::Type::PNG::PNGFile> png);

                void Update();
                virtual void OnAfterResize(int newWidth, int newHeight) override
                {
                    RecomputePanelsPositions();
                }
            };
            class Chunks : public AppCUI::Controls::TabPage
            {
                Reference<GView::Type::PNG::PNGFile> png;
                Reference<GView::View::WindowInterface> win;
                Reference<AppCUI::Controls::ListView> list;
                uint32 base;

                std::string_view ValueToString(uint64 value, NumericFormatter& n);
                void GoToSelectedChunk();
                void SelectSelectedChunk();

              public:
                Chunks(Reference<GView::Type::PNG::PNGFile> png, Reference<GView::View::WindowInterface> win);
                bool OnUpdateCommandBar(AppCUI::Application::CommandBar& commandBar) override;
                bool OnEvent(Reference<Control> ctrl, Event evnt, int controlID) override;
                void Update();
            };
        }; // namespace Panels
	}      // namespace PNG
} // namespace Type
} // namespace GView