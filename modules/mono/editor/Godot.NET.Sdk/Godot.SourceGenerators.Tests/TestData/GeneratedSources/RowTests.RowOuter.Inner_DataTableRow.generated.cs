#nullable enable

namespace RowTests {

partial class RowOuter
{
partial class Inner : global::Godot.IDataTableRow<Inner>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Id", global::Godot.DataTableRowKind.Int),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<Inner>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<Inner>.RowKeyColumn => "";

    void global::Godot.IDataTableRow<Inner>.SetRowInt(int slot, long value)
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

    void global::Godot.IDataTableRow<Inner>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<Inner>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<Inner>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<Inner>.GetRowInt(int slot)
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

    double global::Godot.IDataTableRow<Inner>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<Inner>.GetRowBool(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<Inner>.GetRowText(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return "";
    }
}
}

}
