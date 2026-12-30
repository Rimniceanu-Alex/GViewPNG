#include "png.hpp"

using namespace GView::Type::PNG;
using namespace AppCUI::Controls;
using namespace AppCUI::Input;

namespace
{
constexpr int32 PNG_CHUNKS_GOTO        = 1;
constexpr int32 PNG_CHUNKS_SELECT      = 2;
constexpr int32 PNG_CHUNKS_CHANGE_BASE = 3;
} // namespace

Panels::Chunks::Chunks(Reference<GView::Type::PNG::PNGFile> _png, Reference<GView::View::WindowInterface> _win)
    : TabPage("Chun&ks"), base(16)
{
    png = _png;
    win = _win;

    list = Factory::ListView::Create(
          this,
          "d:c",
          { "n:#,a:r,w:5", "n:Type,w:8", "n:Offset,a:r,w:12", "n:Length,a:r,w:12", "n:Flags,w:22", "n:CRC,w:18" },
          ListViewFlags::None);

    Update();
}

std::string_view Panels::Chunks::ValueToString(uint64 value, NumericFormatter& n)
{
    if (base == 10) {
        return n.ToString(value, { NumericFormatFlags::None, 10, 3, ',' });
    }
    return n.ToString(value, { NumericFormatFlags::HexPrefix, 16 });
}

void Panels::Chunks::GoToSelectedChunk()
{
    const auto idx = list->GetCurrentItem().GetData(static_cast<uint64>(-1));
    if (idx < png->chunks.size()) {
        win->GetCurrentView()->GoTo(png->chunks[idx].file_offset);
    } else if (idx == png->chunks.size() && png->trailingDataSize > 0) {
        win->GetCurrentView()->GoTo(png->trailingDataOffset);
    }
}

void Panels::Chunks::SelectSelectedChunk()
{
    const auto idx = list->GetCurrentItem().GetData(static_cast<uint64>(-1));
    if (idx < png->chunks.size()) {
        win->GetCurrentView()->Select(png->chunks[idx].file_offset, png->chunks[idx].ChunkSize());
    } else if (idx == png->chunks.size() && png->trailingDataSize > 0) {
        win->GetCurrentView()->Select(png->trailingDataOffset, png->trailingDataSize);
    }
}

void Panels::Chunks::Update()
{
    LocalString<128> temp;
    LocalString<64> flagsStr;
    NumericFormatter n;

    list->DeleteAllItems();

    for (size_t i = 0; i < png->chunks.size(); i++) {
        const auto& c = png->chunks[i];

        auto item = list->AddItem(temp.Format("%zu", i));
        item.SetText(1, c.GetTypeName());
        item.SetText(2, ValueToString(c.file_offset, n));
        item.SetText(3, ValueToString(c.length, n));

        flagsStr.Set(c.IsAncillary() ? "Anc" : "Crit");
        flagsStr.Add(c.IsPrivate() ? ", Priv" : ", Pub");
        if (c.IsSafeToCopy()) {
            flagsStr.Add(", Safe");
        }
        if (c.IsReserved()) {
            flagsStr.Add(", RES!");
        }
        item.SetText(4, flagsStr.GetText());

        item.SetText(5, temp.Format("0x%08X (%s)", c.crc, c.crc_is_valid() ? "OK" : "BAD"));
        item.SetData(static_cast<uint64>(i));

        if (!c.crc_is_valid()) {
            item.SetType(ListViewItem::Type::ErrorInformation);
        } else if (c.IsReserved()) {
            item.SetType(ListViewItem::Type::WarningInformation);
        } else if (!c.IsAncillary()) {
            item.SetType(ListViewItem::Type::Emphasized_1);
        }
    }

    if (png->trailingDataSize > 0) {
        auto item = list->AddItem("-");
        item.SetText(1, "Overlay");
        item.SetText(2, ValueToString(png->trailingDataOffset, n));
        item.SetText(3, ValueToString(png->trailingDataSize, n));
        item.SetText(4, "Trailing data");
        item.SetText(5, "N/A");
        item.SetData(static_cast<uint64>(png->chunks.size()));
        item.SetType(ListViewItem::Type::WarningInformation);
    }
}

bool Panels::Chunks::OnUpdateCommandBar(AppCUI::Application::CommandBar& commandBar)
{
    commandBar.SetCommand(Key::Enter, "GoTo", PNG_CHUNKS_GOTO);
    commandBar.SetCommand(PANEL_KEYS.Select.Key, "Select", PNG_CHUNKS_SELECT);
    commandBar.SetCommand(PANEL_KEYS.ChangeBase.Key, base == 10 ? "Hex" : "Dec", PNG_CHUNKS_CHANGE_BASE);
    return true;
}

bool Panels::Chunks::OnEvent(Reference<Control> ctrl, Event evnt, int controlID)
{
    if (TabPage::OnEvent(ctrl, evnt, controlID)) {
        return true;
    }
    if (evnt == Event::ListViewItemPressed) {
        GoToSelectedChunk();
        return true;
    }
    if (evnt == Event::Command) {
        switch (controlID) {
        case PNG_CHUNKS_GOTO:
            GoToSelectedChunk();
            return true;
        case PNG_CHUNKS_SELECT:
            SelectSelectedChunk();
            return true;
        case PNG_CHUNKS_CHANGE_BASE:
            base = (base == 16) ? 10 : 16;
            Update();
            return true;
        }
    }
    return false;
}
