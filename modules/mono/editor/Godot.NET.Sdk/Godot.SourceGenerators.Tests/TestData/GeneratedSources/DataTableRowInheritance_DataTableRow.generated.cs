#nullable enable

partial class DataTableRowInheritance : global::Godot.IDataTableRow<DataTableRowInheritance>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Id", global::Godot.DataTableRowKind.Int),
        new global::Godot.DataTableRowSlot("Weight", global::Godot.DataTableRowKind.Float),
        new global::Godot.DataTableRowSlot("Name", global::Godot.DataTableRowKind.Int),
        new global::Godot.DataTableRowSlot("Extra", global::Godot.DataTableRowKind.Bool),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<DataTableRowInheritance>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<DataTableRowInheritance>.RowKeyColumn => "";

    void global::Godot.IDataTableRow<DataTableRowInheritance>.SetRowInt(int slot, long value)
    {
        switch (slot)
        {
            case 0:
                Id = unchecked((long)value);
                break;
            case 2:
                Name = unchecked((int)value);
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowInheritance>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            case 1:
                Weight = (double)value;
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowInheritance>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            case 3:
                Extra = value;
                break;
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<DataTableRowInheritance>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<DataTableRowInheritance>.GetRowInt(int slot)
    {
        switch (slot)
        {
            case 0:
                return unchecked((long)Id);
            case 2:
                return unchecked((long)Name);
            default:
                break;
        }
        return 0;
    }

    double global::Godot.IDataTableRow<DataTableRowInheritance>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            case 1:
                return Weight;
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<DataTableRowInheritance>.GetRowBool(int slot)
    {
        switch (slot)
        {
            case 3:
                return Extra;
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<DataTableRowInheritance>.GetRowText(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return "";
    }
}
