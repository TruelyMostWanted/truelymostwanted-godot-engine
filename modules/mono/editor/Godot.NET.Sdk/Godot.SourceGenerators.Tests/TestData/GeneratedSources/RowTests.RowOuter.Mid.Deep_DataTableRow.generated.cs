#nullable enable

namespace RowTests {

partial class RowOuter
{
partial class Mid
{
partial class Deep : global::Godot.IDataTableRow<Deep>
{
    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]
    {
        new global::Godot.DataTableRowSlot("Name", global::Godot.DataTableRowKind.Text),
    };

    static global::Godot.DataTableRowSlot[] global::Godot.IDataTableRow<Deep>.RowColumns => __DataTableRowColumns;
    static string global::Godot.IDataTableRow<Deep>.RowKeyColumn => "";

    void global::Godot.IDataTableRow<Deep>.SetRowInt(int slot, long value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<Deep>.SetRowFloat(int slot, double value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<Deep>.SetRowBool(int slot, bool value)
    {
        switch (slot)
        {
            default:
                break;
        }
    }

    void global::Godot.IDataTableRow<Deep>.SetRowText(int slot, string value)
    {
        switch (slot)
        {
            case 0:
                Name = value;
                break;
            default:
                break;
        }
    }

    long global::Godot.IDataTableRow<Deep>.GetRowInt(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0;
    }

    double global::Godot.IDataTableRow<Deep>.GetRowFloat(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return 0.0;
    }

    bool global::Godot.IDataTableRow<Deep>.GetRowBool(int slot)
    {
        switch (slot)
        {
            default:
                break;
        }
        return false;
    }

    string global::Godot.IDataTableRow<Deep>.GetRowText(int slot)
    {
        switch (slot)
        {
            case 0:
                return Name?.ToString() ?? "";
            default:
                break;
        }
        return "";
    }
}
}
}

}
