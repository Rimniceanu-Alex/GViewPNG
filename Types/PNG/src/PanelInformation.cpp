#include "png.hpp"

using namespace GView::Type::PNG;
using namespace AppCUI::Controls;

namespace
{
std::string_view ColorTypeToString(ColorType type)
{
    switch (type) {
    case ColorType::GreyScale:
        return "Greyscale (0)";
    case ColorType::TrueColor:
        return "TrueColor (2)";
    case ColorType::IndexedColor:
        return "Indexed Color (3)";
    case ColorType::GreyscaleWithAlpha:
        return "Greyscale with Alpha (4)";
    case ColorType::TrueColorWithAlpha:
        return "TrueColor with Alpha (6)";
    }
    return "Unknown";
}

std::string_view InterlaceToString(uint8 method)
{
    switch (method) {
    case 0:
        return "None (0)";
    case 1:
        return "Adam7 (1)";
    default:
        return "Unknown";
    }
}

std::string_view RenderingIntentToString(RenderingIntent intent)
{
    switch (intent) {
    case RenderingIntent::Perceptual:
        return "Perceptual (0)";
    case RenderingIntent::RelativeColorimetric:
        return "Relative Colorimetric (1)";
    case RenderingIntent::Saturation:
        return "Saturation (2)";
    case RenderingIntent::AbsoluteColorimetric:
        return "Absolute Colorimetric (3)";
    }
    return "Unknown";
}
} // namespace

Panels::Information::Information(Reference<GView::Type::PNG::PNGFile> _png) : TabPage("&Information")
{
    png     = _png;
    general = Factory::ListView::Create(this, "x:0,y:0,w:100%,h:10", { "n:Field,w:18", "n:Value,w:100" }, ListViewFlags::None);
    issues  = Factory::ListView::Create(this, "x:0,y:21,w:100%,h:10", { "n:Info,w:200" }, ListViewFlags::HideColumns);

    this->Update();
}

void Panels::Information::UpdateGeneralInformation()
{
    LocalString<256> tempStr;
    NumericFormatter n;

    general->DeleteAllItems();

    // File overview
    general->AddItem("File").SetType(ListViewItem::Type::Category);
    general->AddItem(
          { "Size", tempStr.Format("%s bytes", n.ToString(png->obj->GetData().GetSize(), { NumericFormatFlags::None, 10, 3, ',' }).data()) });
    general->AddItem({ "Chunks", tempStr.Format("%zu", png->chunks.size()) });
    general->AddItem(
          { "IDAT Chunks",
            tempStr.Format(
                  "%zu (%s bytes)",
                  png->idatIndices.size(),
                  n.ToString(png->idatTotalSize, { NumericFormatFlags::None, 10, 3, ',' }).data()) });
    general->AddItem({ "IEND", png->has_iend ? "Present" : "Missing" });

    if (png->trailingDataSize > 0) {
        general->AddItem(
              { "Trailing Data",
                tempStr.Format(
                      "%s bytes (offset 0x%llX)",
                      n.ToString(png->trailingDataSize, { NumericFormatFlags::None, 10, 3, ',' }).data(),
                      png->trailingDataOffset) });
    }

    // IHDR
    if (png->ihdr.has_value()) {
        const auto& h = png->ihdr.value();
        general->AddItem("Image Header (IHDR)").SetType(ListViewItem::Type::Category);
        general->AddItem({ "Dimensions", tempStr.Format("%u x %u", h.width, h.height) });
        general->AddItem({ "Bit Depth", tempStr.Format("%u bits/sample", static_cast<uint8>(h.bit_depth)) });
        general->AddItem({ "Color Type", ColorTypeToString(h.color_type) });
        general->AddItem({ "Compression", h.compression_method == 0 ? "Deflate (0)" : tempStr.Format("Unknown (%u)", h.compression_method) });
        general->AddItem({ "Filter", h.filter_method == 0 ? "Adaptive (0)" : tempStr.Format("Unknown (%u)", h.filter_method) });
        general->AddItem({ "Interlace", InterlaceToString(h.interlace_method) });
    }

    // PLTE
    if (png->plte.has_value()) {
        general->AddItem("Palette (PLTE)").SetType(ListViewItem::Type::Category);
        general->AddItem({ "Entries", tempStr.Format("%zu", png->plte->entries.size()) });
    }

    // Ancillary summary
    const bool hasAncillarySummary = png->phys.has_value() || png->gama.has_value() || png->srgb.has_value() || png->time.has_value() ||
                                     png->iccp.has_value() || png->actl.has_value() || png->exif.has_value() || !png->textChunks.empty() ||
                                     !png->ztxtChunks.empty() || !png->itxtChunks.empty();
    if (hasAncillarySummary) {
        general->AddItem("Metadata & Ancillary").SetType(ListViewItem::Type::Category);
        if (png->phys.has_value()) {
            const auto& p = png->phys.value();
            const char* unit = (p.unit_specifier == PhysUnit::Meter) ? "px/m" : "aspect ratio";
            general->AddItem({ "Resolution (pHYs)", tempStr.Format("%u x %u (%s)", p.pixels_per_unit_x, p.pixels_per_unit_y, unit) });
        }
        if (png->gama.has_value()) {
            general->AddItem({ "Gamma (gAMA)", tempStr.Format("%.5f (%u)", png->gama->image_gamma / 100000.0, png->gama->image_gamma) });
        }
        if (png->srgb.has_value()) {
            general->AddItem({ "sRGB Intent", RenderingIntentToString(png->srgb->rendering_intent) });
        }
        if (png->iccp.has_value()) {
            general->AddItem({ "ICC Profile", tempStr.Format("%s (%u bytes)", png->iccp->name.c_str(), png->iccp->profile_size) });
        }
        if (png->time.has_value()) {
            const auto& t = png->time.value();
            general->AddItem(
                  { "Modified (tIME)",
                    tempStr.Format("%04u-%02u-%02u %02u:%02u:%02u UTC", t.year, t.month, t.day, t.hour, t.minute, t.second) });
        }
        if (png->actl.has_value()) {
            general->AddItem(
                  { "Animation (APNG)",
                    tempStr.Format("%u frames, %u plays (0=infinite)", png->actl->num_frames, png->actl->num_plays) });
        }
        if (png->exif.has_value()) {
            general->AddItem({ "EXIF (eXIf)", tempStr.Format("%u bytes", png->exif->data_size) });
        }
        const size_t totalText = png->textChunks.size() + png->ztxtChunks.size() + png->itxtChunks.size();
        if (totalText > 0) {
            general->AddItem(
                  { "Text Chunks",
                    tempStr.Format(
                          "%zu (tEXt:%zu, zTXt:%zu, iTXt:%zu)",
                          totalText,
                          png->textChunks.size(),
                          png->ztxtChunks.size(),
                          png->itxtChunks.size()) });
        }
    }
}

void Panels::Information::UpdateIssues()
{
    png->errList.PopulateListView(this->issues);
    issues->SetVisible(!png->errList.Empty());
}

void Panels::Information::RecomputePanelsPositions()
{
    int w = this->GetWidth();
    int h = this->GetHeight();

    if ((!general.IsValid()) || (!issues.IsValid())) {
        return;
    }

    if (!issues->IsVisible()) {
        general->MoveTo(0, 0);
        general->Resize(w, h);
        return;
    }

    int issuesHeight = static_cast<int>(issues->GetItemsCount()) + 2;
    if (issuesHeight > h / 3) {
        issuesHeight = h / 3;
    }
    if (issuesHeight < 4 && h >= 8) {
        issuesHeight = 4;
    }
    int generalHeight = h - issuesHeight;
    if (generalHeight < 1) {
        generalHeight = 1;
    }

    general->MoveTo(0, 0);
    general->Resize(w, generalHeight);
    issues->MoveTo(0, generalHeight);
    issues->Resize(w, h - generalHeight);
}

void Panels::Information::Update()
{
    UpdateGeneralInformation();
    UpdateIssues();
    RecomputePanelsPositions();
}
