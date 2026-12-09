#nullable enable

partial class DataTableRowUnsupported : global::Godot.IDataTableRow<DataTableRowUnsupported>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Id", global::Godot.DataTableRowKind.Int),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<DataTableRowUnsupported>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<DataTableRowUnsupported>.RowKeyColumn => "";

    void global::Godot.IDataTableRow<DataTableRowUnsupported>.SetRowInt(int slot, long value)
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

    void global::Godot.IDataTableRow<DataTableRowUnsupported>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowUnsupported>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowUnsupported>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<DataTableRowUnsupported>.GetRowInt(int slot)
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

    double global::Godot.IDataTableRow<DataTableRowUnsupported>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<DataTableRowUnsupported>.GetRowBool(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<DataTableRowUnsupported>.GetRowText(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return "";
    }
}
