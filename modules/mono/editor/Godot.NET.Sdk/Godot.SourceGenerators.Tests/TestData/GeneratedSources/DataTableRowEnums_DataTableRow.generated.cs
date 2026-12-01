#nullable enable

partial class DataTableRowEnums : global::Godot.IDataTableRow<DataTableRowEnums>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Flags", global::Godot.DataTableRowKind.Text),
        new global::Godot.DataTableRowSlot("Big", global::Godot.DataTableRowKind.Text),
        new global::Godot.DataTableRowSlot("Small", global::Godot.DataTableRowKind.Text),
        new global::Godot.DataTableRowSlot("Empty", global::Godot.DataTableRowKind.Text),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<DataTableRowEnums>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<DataTableRowEnums>.RowKeyColumn => "";

    void global::Godot.IDataTableRow<DataTableRowEnums>.SetRowInt(int slot, long value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowEnums>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowEnums>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowEnums>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            case 0:
                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n0))
                    Flags = unchecked((global::RowFlags)n0);
                else if (string.Equals(value, "None", global::System.StringComparison.OrdinalIgnoreCase))
                    Flags = global::RowFlags.None;
                else if (string.Equals(value, "Fire", global::System.StringComparison.OrdinalIgnoreCase))
                    Flags = global::RowFlags.Fire;
                else if (string.Equals(value, "Ice", global::System.StringComparison.OrdinalIgnoreCase))
                    Flags = global::RowFlags.Ice;
                break;
            case 1:
                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n1))
                    Big = unchecked((global::RowBig)n1);
                else if (string.Equals(value, "Small", global::System.StringComparison.OrdinalIgnoreCase))
                    Big = global::RowBig.Small;
                else if (string.Equals(value, "Huge", global::System.StringComparison.OrdinalIgnoreCase))
                    Big = global::RowBig.Huge;
                break;
            case 2:
                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n2))
                    Small = unchecked((global::RowSmall)n2);
                else if (string.Equals(value, "A", global::System.StringComparison.OrdinalIgnoreCase))
                    Small = global::RowSmall.A;
                else if (string.Equals(value, "B", global::System.StringComparison.OrdinalIgnoreCase))
                    Small = global::RowSmall.B;
                break;
            case 3:
                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n3))
                    Empty = unchecked((global::RowEmpty)n3);
                break;
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<DataTableRowEnums>.GetRowInt(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0;
    }

    double global::Godot.IDataTableRow<DataTableRowEnums>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<DataTableRowEnums>.GetRowBool(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<DataTableRowEnums>.GetRowText(int slot)
    {
        switch (slot)
        {
            case 0:
                if (Flags == global::RowFlags.None)
                    return "None";
                if (Flags == global::RowFlags.Fire)
                    return "Fire";
                if (Flags == global::RowFlags.Ice)
                    return "Ice";
                return unchecked((long)Flags).ToString(global::System.Globalization.CultureInfo.InvariantCulture);
            case 1:
                if (Big == global::RowBig.Small)
                    return "Small";
                if (Big == global::RowBig.Huge)
                    return "Huge";
                return unchecked((long)Big).ToString(global::System.Globalization.CultureInfo.InvariantCulture);
            case 2:
                if (Small == global::RowSmall.A)
                    return "A";
                if (Small == global::RowSmall.B)
                    return "B";
                return unchecked((long)Small).ToString(global::System.Globalization.CultureInfo.InvariantCulture);
            case 3:
                return unchecked((long)Empty).ToString(global::System.Globalization.CultureInfo.InvariantCulture);
            default:
                break;
        }
        return "";
    }
}
