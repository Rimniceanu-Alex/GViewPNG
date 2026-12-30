#include "png.hpp"

using namespace AppCUI;
using namespace AppCUI::Utils;
using namespace AppCUI::Application;
using namespace AppCUI::Controls;
using namespace GView::Utils;
using namespace GView::Type;
using namespace GView;
using namespace GView::View;

GVIEW_PLUGIN_ENTRY_POINTS
{
PLUGIN_EXPORT bool Validate(const AppCUI::Utils::BufferView& buf, const std::string_view& extension)
{
    if (buf.GetLength() < 8 + 12 + sizeof(PNG::IHDR)) {
        return false;
    }
    uint64 first_8_bytes = buf.GetObject<uint64>(0);
    if (first_8_bytes != PNG::MAGIC_PNG){
        return false;
    }
    uint32 ihdr_type = buf.GetObject<uint32>(12);
    if (ihdr_type != PNG::IHDR_Type){
        return false;
    }
    return true;
}

    PLUGIN_EXPORT TypeInterface* CreateInstance()
    {
        return new PNG::PNGFile;
    }

    void CreateBufferView(Reference<GView::View::WindowInterface> win, Reference<PNG::PNGFile> png)
    {
        BufferViewer::Settings settings;
        LocalString<64> label;

        const ColorPair idatColors[2]      = { ColorPair{ Color::Teal, Color::DarkBlue }, ColorPair{ Color::Yellow, Color::DarkBlue } };
        const ColorPair ancillaryColors[2] = { ColorPair{ Color::Silver, Color::DarkBlue }, ColorPair{ Color::Green, Color::DarkBlue } };

        settings.AddZone(0, 8, ColorPair{ Color::Magenta, Color::DarkBlue }, "PNG Signature");

        uint32 idatIndex      = 0;
        uint32 ancillaryIndex = 0;

        for (const auto& chunk : png->chunks) {
            const auto name = chunk.GetTypeName();
            ColorPair color{ Color::Silver, Color::DarkBlue };

            switch (chunk.chunk_type) {
            case PNG::IHDR_Type:
                color = ColorPair{ Color::Magenta, Color::DarkBlue };
                label.Set("IHDR");
                break;
            case PNG::PLTE_Type:
                color = ColorPair{ Color::Olive, Color::DarkBlue };
                label.Set("PLTE");
                break;
            case PNG::IDAT_Type:
                color = idatColors[idatIndex % 2];
                idatIndex++;
                label.Format("IDAT #%u", idatIndex);
                break;
            case PNG::IEND_Type:
                color = ColorPair{ Color::Magenta, Color::DarkBlue };
                label.Set("IEND");
                break;
            default:
                if (chunk.IsAncillary()) {
                    color = ancillaryColors[ancillaryIndex % 2];
                    ancillaryIndex++;
                    if (chunk.IsPrivate()) {
                        label.Format("%s (Private)", name.c_str());
                    } else {
                        label.Set(name);
                    }
                } else {
                    color = ColorPair{ Color::Red, Color::DarkBlue };
                    label.Format("%s (Unknown Critical)", name.c_str());
                }
                break;
            }

            settings.AddZone(chunk.file_offset, chunk.ChunkSize(), color, label.GetText());
        }

        if (png->trailingDataSize > 0) {
            settings.AddZone(png->trailingDataOffset, png->trailingDataSize, ColorPair{ Color::White, Color::DarkRed }, "Trailing Data");
        }

        png->selectionZoneInterface = win->GetSelectionZoneInterfaceFromViewerCreation(settings);
    }

    void CreateImageView(Reference<GView::View::WindowInterface> win, Reference<PNG::PNGFile> png)
    {
        GView::View::ImageViewer::Settings settings;
        settings.SetLoadImageCallback(png.ToBase<View::ImageViewer::LoadImageInterface>());
        settings.AddImage(0, png->obj->GetData().GetSize());
        win->CreateViewer(settings);
    }

    PLUGIN_EXPORT bool PopulateWindow(Reference<GView::View::WindowInterface> win)
    {
        auto png = win->GetObject()->GetContentType<PNG::PNGFile>();
        png->Update();

        // add viewer
        CreateImageView(win, png);
        CreateBufferView(win, png);

        // add panels
        win->AddPanel(Pointer<TabPage>(new PNG::Panels::Information(png)), true);
        win->AddPanel(Pointer<TabPage>(new PNG::Panels::Chunks(png, win)), true);

        return true;
    }

    PLUGIN_EXPORT void RegisterPlugin([[maybe_unused]] Reference<GView::PluginRegistry> registry)
    {
        // static metadata of the plugin: no HDF vocabulary yet (see docs/source/hdf.rst)
    }

    PLUGIN_EXPORT void UpdateSettings(IniSection sect)
    {
        sect["Pattern"]     = "magic:89 50 4E 47 0D 0A 1A 0A";
        sect["Priority"]    = 1;
        sect["Description"] = "PNG image file (*.png)";
    }
}
