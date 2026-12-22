using Godot;

public partial class TestMethod : RefCounted
{
    // This works because the class derives from GodotObject and has the name of its file.
    [Test]
    private bool InScript() => true;

    // This raises a GD0603 diagnostic error: a nested class is no script of its own
    public partial class Nested : Node
    {
        [Test]
        private bool {|GD0603:InNestedClass|}() => true;
    }
}

// These raise a GD0603 diagnostic error: no Godot class as the base
public partial class NoGodotClass
{
    [Test]
    private bool {|GD0603:InPlainClass|}() => true;

    [Test]
    private static bool {|GD0603:StaticInPlainClass|}() => true;
}

public struct NoClass
{
    [Test]
    private bool {|GD0603:InStruct|}() => true;
}

// This raises a GD0603 diagnostic error: the class does not have the name of its file
public partial class OtherName : Node
{
    [Test]
    private bool {|GD0603:InOtherName|}() => true;
}
