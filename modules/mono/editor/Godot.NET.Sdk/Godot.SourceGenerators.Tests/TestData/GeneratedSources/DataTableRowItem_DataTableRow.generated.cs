#nullable enable

partial class DataTableRowItem : global::Godot.IDataTableRow<DataTableRowItem>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Id", global::Godot.DataTableRowKind.Int),
        new global::Godot.DataTableRowSlot("item_name", global::Godot.DataTableRowKind.Text),
        new global::Godot.DataTableRowSlot("Level", global::Godot.DataTableRowKind.Int),
        new global::Godot.DataTableRowSlot("Weight", global::Godot.DataTableRowKind.Float),
        new global::Godot.DataTableRowSlot("Tradable", global::Godot.DataTableRowKind.Bool),
        new global::Godot.DataTableRowSlot("Rarity", global::Godot.DataTableRowKind.Text),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<DataTableRowItem>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<DataTableRowItem>.RowKeyColumn => "Id";

    void global::Godot.IDataTableRow<DataTableRowItem>.SetRowInt(int slot, long value)
    {
        switch (slot)
        {
            case 0:
                Id = unchecked((long)value);
                break;
            case 2:
                Level = unchecked((int)value);
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowItem>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            case 3:
                Weight = (double)value;
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowItem>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            case 4:
                Tradable = value;
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowItem>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            case 1:
                Name = value;
                break;
            case 5:
                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n5))
                    Rarity = unchecked((global::RowRarity)n5);
                else if (string.Equals(value, "Common", global::System.StringComparison.OrdinalIgnoreCase))
                    Rarity = global::RowRarity.Common;
                else if (string.Equals(value, "Rare", global::System.StringComparison.OrdinalIgnoreCase))
                    Rarity = global::RowRarity.Rare;
                break;
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<DataTableRowItem>.GetRowInt(int slot)
    {
        switch (slot)
        {
            case 0:
                return unchecked((long)Id);
            case 2:
                return unchecked((long)Level);
            default:
                break;
        }
        return 0;
    }

    double global::Godot.IDataTableRow<DataTableRowItem>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            case 3:
                return Weight;
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<DataTableRowItem>.GetRowBool(int slot)
    {
        switch (slot)
        {
            case 4:
                return Tradable;
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<DataTableRowItem>.GetRowText(int slot)
    {
        switch (slot)
        {
            case 1:
                return Name?.ToString() ?? "";
            case 5:
                if (Rarity == global::RowRarity.Common)
                    return "Common";
                if (Rarity == global::RowRarity.Rare)
                    return "Rare";
                return unchecked((long)Rarity).ToString(global::System.Globalization.CultureInfo.InvariantCulture);
            default:
                break;
        }
        return "";
    }
}
