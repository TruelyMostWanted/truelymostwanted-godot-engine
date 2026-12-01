using Godot;

namespace RowTests;

public partial class RowOuter
{
    [DataTableRow]
    public partial class Inner
    {
        public long Id;
    }

    public partial class Mid
    {
        [DataTableRow]
        public partial class Deep
        {
            public string Name = "";
        }
    }
}
