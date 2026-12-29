#pragma once 

#include "GView.hpp"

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
        constexpr uint32 acTL_Type = 0x4C546361;//Unique
        constexpr uint32 cHRM_Type = 0x4D524863;//Unique
        constexpr uint32 cICP_Type = 0x50434963;//Unique
        constexpr uint32 gAMA_Type = 0x414D4167;//Unique

        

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

        struct ChunkInfo{
            uint64 file_offset;
            uint32 length;
            uint32 chunk_type;
            //Here is where the Chunk Data starts
            uint32 crc;
            // uint32 computed_crc;//i can compute it to double check, we shall see
            uint64 GetDataOffset() const{return file_offset+8;};
            uint64 ChunkSize() const{return static_cast<uint64>(length) + 12;};
            bool IsAncillary() const{return (chunk_type & 0x20)!=0;};
            bool IsPrivate() const{return ((chunk_type>>8) & 0x20)!=0;};
            bool IsReserved() const{return ((chunk_type>>16) & 0x20)!=0;};
            bool IsSafeToCopy() const{return ((chunk_type>>24) & 0x20)!=0;};
            // bool crc_is_valid() const{return crc == computed_crc;};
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

            bool respects_color_type(){
                switch(this->color_type){
                    case ColorType::GreyScale:{
                        return true;
                    };
                    case ColorType::TrueColor:{
                        if(this->bit_depth==BitDepth::Value8 || this->bit_depth==BitDepth::Value16){
                            return true;
                        }
                        return false;
                    };
                    case ColorType::IndexedColor:{
                        if(this->bit_depth==BitDepth::Value16){
                            return false;
                        }
                        return true;
                    };
                    case ColorType::GresycaleWithAlpha:{
                        if(this->bit_depth==BitDepth::Value8 || this->bit_depth==BitDepth::Value16){
                            return true;
                        }
                        return false;
                    };
                    case ColorType::TrueColorWithAlpha:{
                        if(this->bit_depth==BitDepth::Value8 || this->bit_depth==BitDepth::Value16){
                            return true;
                        }
                        return false;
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
        struct gAMA{
            uint32 image_gamma;
        };

#pragma pack(pop) // Back to default packing

        struct PLTE{//Does NOT appear for colorType 0 and 4 (Greyscale + GreyscaleWithAlpha)
            std::vector<RGB>entries;//number of entries <= 2^(bitDepth)

            bool number_of_entries_is_correct(uint8 bit_depth){
                if(entries.size() >= 1 && this->entries.size()<=(1<<bit_depth)){
                    return true;
                }
                return false;
            }
            //IF colortype==IndexedColor PLTE chunk is mandatory
        };

        struct iCCP{
            std::string name;
            //null Separator
            uint8 compression_method;
            uint64 profile_offset;
            uint64 profile_size;
        };

		// class JPGFile : public TypeInterface, public View::ImageViewer::LoadImageInterface
		// {
        //   public:
        //     Header header{};
        //     App0MarkerSegment app0MarkerSegment{};
        //     SOF0MarkerSegment sof0MarkerSegment{};

		// 	Reference<GView::Utils::SelectionZoneInterface> selectionZoneInterface;

		//   public:
        //     JPGFile();
        //     virtual ~JPGFile()
        //     {
        //     }

		// 	bool Update();

		// 	std::string_view GetTypeName() override
		// 	{
        //         return "JPG";
		// 	}
		// 	void RunCommand(std::string_view) override
		// 	{
		// 	}

		// 	bool LoadImageToObject(Image& img, uint32 index) override;

		// 	uint32 GetSelectionZonesCount() override
		// 	{
        //         CHECK(selectionZoneInterface.IsValid(), 0, "");
        //         return selectionZoneInterface->GetSelectionZonesCount();
		// 	}

		// 	TypeInterface::SelectionZone GetSelectionZone(uint32 index) override
		// 	{
        //         static auto d = TypeInterface::SelectionZone{ 0, 0 };
        //         CHECK(selectionZoneInterface.IsValid(), d, "");
        //         CHECK(index < selectionZoneInterface->GetSelectionZonesCount(), d, "");

		// 		return selectionZoneInterface->GetSelectionZone(index);
		// 	}

        //     bool UpdateKeys(KeyboardControlsInterface* interface) override
        //     {
        //         return true;
        //     }

        //     GView::Utils::JsonBuilderInterface* GetSmartAssistantContext(const std::string_view& prompt, std::string_view displayPrompt) override;
        // };
        // namespace Panels
        // {
        //     class Information : public AppCUI::Controls::TabPage
        //     {
        //         Reference<GView::Type::JPG::JPGFile> jpg;
        //         Reference<AppCUI::Controls::ListView> general;
        //         Reference<AppCUI::Controls::ListView> issues;

        //         void UpdateGeneralInformation();
        //         void UpdateIssues();
        //         void RecomputePanelsPositions();

        //       public:
        //         Information(Reference<GView::Type::JPG::JPGFile> jpg);

        //         void Update();
        //         virtual void OnAfterResize(int newWidth, int newHeight) override
        //         {
        //             RecomputePanelsPositions();
        //         }
        //     };
        // }; // namespace Panels
	}      // namespace JPG
} // namespace Type
} // namespace GView