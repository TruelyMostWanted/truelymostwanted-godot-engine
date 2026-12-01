using Godot;

[DataTableRow(KeyColumn = nameof(Id))]
public partial class DataTableRowKeyAndText
{
    [DataTableRowColumn("ident")]
    public long Id;
    public StringName Tag = "";
    public string Name = "";
    [DataTableRowColumn("NAME")]
    public string {|GD0503:Other|} = "";
}
