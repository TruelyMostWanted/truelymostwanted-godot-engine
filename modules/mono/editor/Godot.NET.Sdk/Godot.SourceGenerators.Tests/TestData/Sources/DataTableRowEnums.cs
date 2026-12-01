using System;
using Godot;

[Flags]
public enum RowFlags : uint
{
    None = 0,
    Fire = 1,
    Ice = 2,
}

public enum RowBig : ulong
{
    Small = 1,
    Huge = 18446744073709551615,
}

public enum RowSmall : byte
{
    A,
    B,
}

public enum RowEmpty
{
}

[DataTableRow]
public partial class DataTableRowEnums
{
    public RowFlags Flags;
    public RowBig Big;
    public RowSmall Small { get; set; }
    public RowEmpty Empty;
}
