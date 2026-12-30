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

std::string FormatTextPreview(std::string_view raw, size_t maxChars = 160)
{
    std::string out;
    out.reserve(std::min(raw.size(), maxChars) + 3);
    bool lastWasSpace = false;
    for (char c : raw) {
        if (out.size() >= maxChars) {
            out.append("...");
            break;
        }
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7F) {
            if (!lastWasSpace && !out.empty()) {
                out.push_back(' ');
                lastWasSpace = true;
            }
        } else {
            out.push_back(c);
            lastWasSpace = (c == ' ');
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

bool ReadTextPayload(GView::Utils::DataCache& data, uint64 offset, uint32 size, bool compressed, std::string& out)
{
    if (size == 0) {
        out.clear();
        return true;
    }

    constexpr uint32 MAX_PAYLOAD_TO_READ = 256 * 1024;
    if (compressed && size > MAX_PAYLOAD_TO_READ) {
        return false;
    }

    const uint32 toRead = compressed ? size : std::min<uint32>(size, 512);
    auto bv             = data.Get(offset, toRead, true);
    Buffer copyBuf;
    if (!bv.IsValid()) {
        copyBuf = data.CopyToBuffer(offset, toRead, true);
        if (!copyBuf.IsValid()) {
            return false;
        }
        bv = static_cast<BufferView>(copyBuf);
    }

    if (!compressed) {
        out = FormatTextPreview(std::string_view(reinterpret_cast<const char*>(bv.GetData()), bv.GetLength()));
        if (size > toRead && !out.ends_with("...")) {
            out.append("...");
        }
        return true;
    }

    Buffer decompressed;
    String msg;
    uint64 consumed = 0;
    if (!GView::Decoding::ZLIB::DecompressStream(bv, decompressed, msg, consumed) || !decompressed.IsValid()) {
        return false;
    }

    out = FormatTextPreview(std::string_view(reinterpret_cast<const char*>(decompressed.GetData()), decompressed.GetLength()));
    return true;
}
} // namespace

Panels::Information::Information(Reference<GView::Type::PNG::PNGFile> _png) : TabPage("&Information")
{
    png     = _png;
    general = Factory::ListView::Create(this, "x:0,y:0,w:100%,h:10", { "n:Field,w:22", "n:Value,w:120" }, ListViewFlags::None);
    issues  = Factory::ListView::Create(this, "x:0,y:21,w:100%,h:10", { "n:Info,w:200" }, ListViewFlags::HideColumns);

    this->Update();
}

void Panels::Information::UpdateGeneralInformation()
{
    LocalString<256> tempStr;
    LocalString<128> keyStr;
    NumericFormatter n;

    general->DeleteAllItems();

    // File overview
    general->AddItem("File").SetType(ListViewItem::Type::Category);
    general->AddItem(
          { "Size", tempStr.Format("%s bytes", n.ToString(png->obj->GetData().GetSize(), { NumericFormatFlags::None, 10, 3, ',' }).data()) });
    general->AddItem({ "Chunks", tempStr.Format("%zu", png->chunks.size()) });

    size_t invalidCrcs = 0;
    for (const auto& c : png->chunks) {
        if (!c.crc_is_valid()) {
            invalidCrcs++;
        }
    }
    if (invalidCrcs == 0) {
        general->AddItem({ "Chunk CRCs", tempStr.Format("All valid (%zu/%zu)", png->chunks.size(), png->chunks.size()) });
    } else {
        general->AddItem(
              { "Chunk CRCs",
                tempStr.Format("%zu/%zu valid (%zu invalid)", png->chunks.size() - invalidCrcs, png->chunks.size(), invalidCrcs) });
    }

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

    // Image Header (IHDR)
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

    // Palette (PLTE / hIST)
    if (png->plte.has_value()) {
        general->AddItem("Palette (PLTE)").SetType(ListViewItem::Type::Category);
        general->AddItem({ "Entries", tempStr.Format("%zu", png->plte->entries.size()) });
        if (png->hist.has_value()) {
            general->AddItem({ "Histogram (hIST)", tempStr.Format("%zu frequency entries", png->hist->frequencies.size()) });
        }
    }

    // Color, Display & Transparency
    const bool hasColorDisplay = png->phys.has_value() || png->gama.has_value() || png->srgb.has_value() || png->iccp.has_value() ||
                                 png->chrm.has_value() || png->sbit.has_value() || png->bkgd.has_value() || png->trns.has_value() ||
                                 !png->spltChunks.empty();
    if (hasColorDisplay) {
        general->AddItem("Color & Display").SetType(ListViewItem::Type::Category);
        if (png->phys.has_value()) {
            const auto& p    = png->phys.value();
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
            general->AddItem({ "ICC Profile (iCCP)", tempStr.Format("%s (%u bytes compressed)", png->iccp->name.c_str(), png->iccp->profile_size) });
        }
        if (png->chrm.has_value()) {
            const auto& c = png->chrm.value();
            general->AddItem({ "White Point (cHRM)", tempStr.Format("(%.5f, %.5f)", c.white_point_x / 100000.0, c.white_point_y / 100000.0) });
            general->AddItem(
                  { "Primaries (cHRM)",
                    tempStr.Format(
                          "R(%.4f,%.4f) G(%.4f,%.4f) B(%.4f,%.4f)",
                          c.red_x / 100000.0,
                          c.red_y / 100000.0,
                          c.green_x / 100000.0,
                          c.green_y / 100000.0,
                          c.blue_x / 100000.0,
                          c.blue_y / 100000.0) });
        }
        if (png->sbit.has_value() && png->ihdr.has_value()) {
            const auto& s = png->sbit.value();
            switch (png->ihdr->color_type) {
            case ColorType::GreyScale:
                general->AddItem({ "Sig. Bits (sBIT)", tempStr.Format("G:%u", s.greyscale) });
                break;
            case ColorType::TrueColor:
            case ColorType::IndexedColor:
                general->AddItem({ "Sig. Bits (sBIT)", tempStr.Format("R:%u G:%u B:%u", s.red, s.green, s.blue) });
                break;
            case ColorType::GreyscaleWithAlpha:
                general->AddItem({ "Sig. Bits (sBIT)", tempStr.Format("G:%u A:%u", s.greyscale, s.alpha) });
                break;
            case ColorType::TrueColorWithAlpha:
                general->AddItem({ "Sig. Bits (sBIT)", tempStr.Format("R:%u G:%u B:%u A:%u", s.red, s.green, s.blue, s.alpha) });
                break;
            }
        }
        if (png->bkgd.has_value() && png->ihdr.has_value()) {
            const auto& b = png->bkgd.value();
            switch (png->ihdr->color_type) {
            case ColorType::IndexedColor:
                general->AddItem({ "Background (bKGD)", tempStr.Format("Palette Index #%u", b.palette_index) });
                break;
            case ColorType::GreyScale:
            case ColorType::GreyscaleWithAlpha:
                general->AddItem({ "Background (bKGD)", tempStr.Format("Grey: %u", b.greyscale) });
                break;
            case ColorType::TrueColor:
            case ColorType::TrueColorWithAlpha:
                general->AddItem({ "Background (bKGD)", tempStr.Format("RGB(%u, %u, %u)", b.red, b.green, b.blue) });
                break;
            }
        }
        if (png->trns.has_value() && png->ihdr.has_value()) {
            const auto& t = png->trns.value();
            switch (png->ihdr->color_type) {
            case ColorType::GreyScale:
                general->AddItem({ "Transparency (tRNS)", tempStr.Format("Grey: %u", t.greyscale) });
                break;
            case ColorType::TrueColor:
                general->AddItem({ "Transparency (tRNS)", tempStr.Format("RGB(%u, %u, %u)", t.red, t.green, t.blue) });
                break;
            case ColorType::IndexedColor:
                general->AddItem({ "Transparency (tRNS)", tempStr.Format("%zu palette alpha entries", t.palette_alphas.size()) });
                break;
            default:
                break;
            }
        }
        for (const auto& sp : png->spltChunks) {
            general->AddItem(
                  { "Suggested Pal. (sPLT)",
                    tempStr.Format("%s (%u-bit, %zu entries)", sp.palette_name.c_str(), sp.sample_depth, sp.entries.size()) });
        }
    }

    // PNG-3 HDR Color Metadata
    if (png->cicp.has_value() || png->clli.has_value() || png->mdcv.has_value()) {
        general->AddItem("HDR Color (PNG-3)").SetType(ListViewItem::Type::Category);
        if (png->cicp.has_value()) {
            const auto& c = png->cicp.value();
            general->AddItem(
                  { "Code Points (cICP)",
                    tempStr.Format(
                          "Primaries:%u Transfer:%u Matrix:%u FullRange:%s",
                          c.color_primaries,
                          c.transfer_function,
                          c.matrix_coefficients,
                          c.video_full_range_flag ? "Yes" : "No") });
        }
        if (png->clli.has_value()) {
            general->AddItem(
                  { "Light Levels (cLLI)",
                    tempStr.Format("MaxCLL: %.2f cd/m2, MaxFALL: %.2f cd/m2", png->clli->max_cll / 10000.0, png->clli->max_fall / 10000.0) });
        }
        if (png->mdcv.has_value()) {
            const auto& m = png->mdcv.value();
            general->AddItem(
                  { "Luminance (mDCV)",
                    tempStr.Format("Min: %.4f cd/m2, Max: %.2f cd/m2", m.min_luminance / 10000.0, m.max_luminance / 10000.0) });
            general->AddItem(
                  { "White Point (mDCV)",
                    tempStr.Format("(%.5f, %.5f)", m.white_point_x / 50000.0, m.white_point_y / 50000.0) });
            general->AddItem(
                  { "Primaries (mDCV)",
                    tempStr.Format(
                          "R(%.4f,%.4f) G(%.4f,%.4f) B(%.4f,%.4f)",
                          m.red_x / 50000.0,
                          m.red_y / 50000.0,
                          m.green_x / 50000.0,
                          m.green_y / 50000.0,
                          m.blue_x / 50000.0,
                          m.blue_y / 50000.0) });
        }
    }

    // Animation (APNG)
    if (png->actl.has_value() || !png->fctlChunks.empty() || !png->fdatChunks.empty()) {
        general->AddItem("Animation (APNG)").SetType(ListViewItem::Type::Category);
        if (png->actl.has_value()) {
            general->AddItem(
                  { "Control (acTL)",
                    tempStr.Format("%u frames, %u plays (0=infinite)", png->actl->num_frames, png->actl->num_plays) });
        }
        if (!png->fctlChunks.empty()) {
            general->AddItem({ "Frame Controls (fcTL)", tempStr.Format("%zu", png->fctlChunks.size()) });
        }
        if (!png->fdatChunks.empty()) {
            general->AddItem({ "Frame Data (fdAT)", tempStr.Format("%zu chunks", png->fdatChunks.size()) });
        }
    }

    // General Metadata (tIME / eXIf)
    if (png->time.has_value() || png->exif.has_value()) {
        general->AddItem("Metadata").SetType(ListViewItem::Type::Category);
        if (png->time.has_value()) {
            const auto& t = png->time.value();
            general->AddItem(
                  { "Modified (tIME)",
                    tempStr.Format("%04u-%02u-%02u %02u:%02u:%02u UTC", t.year, t.month, t.day, t.hour, t.minute, t.second) });
        }
        if (png->exif.has_value()) {
            general->AddItem(
                  { "EXIF (eXIf)",
                    tempStr.Format(
                          "%s bytes (offset 0x%llX)",
                          n.ToString(png->exif->data_size, { NumericFormatFlags::None, 10, 3, ',' }).data(),
                          png->exif->data_offset) });
        }
    }

    // Text Metadata (tEXt / zTXt / iTXt)
    const size_t totalText = png->textChunks.size() + png->ztxtChunks.size() + png->itxtChunks.size();
    if (totalText > 0) {
        auto& data = png->obj->GetData();
        general->AddItem("Text Metadata").SetType(ListViewItem::Type::Category);

        for (const auto& t : png->textChunks) {
            const auto preview = FormatTextPreview(t.text);
            general->AddItem({ t.keyword, preview.empty() ? std::string_view("(empty)") : std::string_view(preview) });
        }
        for (const auto& z : png->ztxtChunks) {
            keyStr.Format("%s [zTXt]", z.keyword.c_str());
            std::string decoded;
            if (z.compression_method == 0 && ReadTextPayload(data, z.text_offset, z.text_size, true, decoded)) {
                general->AddItem({ keyStr.GetText(), decoded.empty() ? "(empty)" : decoded.c_str() });
            } else {
                general->AddItem({ keyStr.GetText(), tempStr.Format("(compressed, %u bytes)", z.text_size) });
            }
        }
        for (const auto& it : png->itxtChunks) {
            if (!it.language_tag.empty()) {
                keyStr.Format("%s [%s]", it.keyword.c_str(), it.language_tag.c_str());
            } else {
                keyStr.Format("%s [iTXt]", it.keyword.c_str());
            }
            const bool isCompressed = (it.compression_flag == 1);
            std::string decoded;
            if ((!isCompressed || it.compression_method == 0) &&
                ReadTextPayload(data, it.text_offset, it.text_size, isCompressed, decoded)) {
                general->AddItem({ keyStr.GetText(), decoded.empty() ? "(empty)" : decoded.c_str() });
            } else {
                general->AddItem({ keyStr.GetText(), tempStr.Format("(compressed, %u bytes)", it.text_size) });
            }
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
