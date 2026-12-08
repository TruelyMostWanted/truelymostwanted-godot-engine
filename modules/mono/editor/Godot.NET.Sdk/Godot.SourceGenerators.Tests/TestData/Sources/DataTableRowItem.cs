using Godot;

public enum RowRarity
{
    Common,
    Rare,
}

[DataTableRow(KeyColumn = nameof(Id))]
public partial class DataTableRowItem
{
    public long Id;
    [DataTableRowColumn("item_name")]
    public string Name = "";
    public int Level { get; set; }
    public double Weight;
    public bool Tradable;
    public RowRarity Rarity;
    [IgnoreMember]
    public int Skipped;
    public readonly int ReadOnly = 1;
    public static int Static;
}
