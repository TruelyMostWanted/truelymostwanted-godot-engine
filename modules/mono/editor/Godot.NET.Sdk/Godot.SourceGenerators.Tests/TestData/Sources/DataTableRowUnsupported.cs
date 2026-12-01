using System.Collections.Generic;
using Godot;

[DataTableRow]
public partial class DataTableRowUnsupported
{
    public long Id;
    public int? {|GD0502:Nullable|};
    public Vector2 {|GD0502:Position|} { get; set; }
    public decimal {|GD0502:Price|};
    public char {|GD0502:Letter|};
    public List<int> {|GD0502:Numbers|} = new();
    [IgnoreMember]
    public Vector2 Ignored;
    public Vector2 ReadOnly { get; } = default;
}
