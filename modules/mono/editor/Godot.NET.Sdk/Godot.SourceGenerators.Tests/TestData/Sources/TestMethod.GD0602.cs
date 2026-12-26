using Godot;

public partial class TestMethod : Node
{
    // This works because it has no parameters.
    [Test]
    private bool NoParameters() => true;

    // This works because it is not a test.
    private bool NoTest(int value) => value == 0;

    // These raise a GD0602 diagnostic error: parameters, or a generic method
    [Test]
    private bool {|GD0602:OneParameter|}(int value) => value == 0;

    [Test]
    private bool {|GD0602:OptionalParameter|}(int value = 0) => value == 0;

    [Test]
    private bool {|GD0602:ParamsParameter|}(params int[] values) => values.Length == 0;

    [Test]
    private bool {|GD0602:GenericMethod|}<T>() => true;
}
