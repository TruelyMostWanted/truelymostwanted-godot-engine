#nullable enable

partial class DataTableRowKeyAndText : global::Godot.IDataTableRow<DataTableRowKeyAndText>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("ident", global::Godot.DataTableRowKind.Int),
        new global::Godot.DataTableRowSlot("Tag", global::Godot.DataTableRowKind.Text),
        new global::Godot.DataTableRowSlot("Name", global::Godot.DataTableRowKind.Text),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<DataTableRowKeyAndText>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<DataTableRowKeyAndText>.RowKeyColumn => "ident";

    void global::Godot.IDataTableRow<DataTableRowKeyAndText>.SetRowInt(int slot, long value)
    {
        switch (slot)
        {
            case 0:
                Id = unchecked((long)value);
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowKeyAndText>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowKeyAndText>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowKeyAndText>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            case 1:
                Tag = value;
                break;
            case 2:
                Name = value;
                break;
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<DataTableRowKeyAndText>.GetRowInt(int slot)
    {
        switch (slot)
        {
            case 0:
                return unchecked((long)Id);
            default:
                break;
        }
        return 0;
    }

    double global::Godot.IDataTableRow<DataTableRowKeyAndText>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<DataTableRowKeyAndText>.GetRowBool(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<DataTableRowKeyAndText>.GetRowText(int slot)
    {
        switch (slot)
        {
            case 1:
                return Tag?.ToString() ?? "";
            case 2:
                return Name?.ToString() ?? "";
            default:
                break;
        }
        return "";
    }
}
