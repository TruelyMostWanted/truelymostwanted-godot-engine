using Godot;

public class DataTableRowBase
{
    public long Id;
    public string Name = "";
    public double Weight;
}

[DataTableRow]
public partial class DataTableRowInheritance : DataTableRowBase
{
    public new int Name;
    public bool Extra;
}
