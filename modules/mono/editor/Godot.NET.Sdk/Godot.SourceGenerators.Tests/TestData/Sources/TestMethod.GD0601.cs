using System.Threading.Tasks;
using Godot;

public partial class TestMethod : Node
{
    // These work because they return bool, Error, Task<bool> or Task<Error>.
    [Test]
    private bool ReturnsBool() => true;

    [Test(name: "Returns an error code")]
    public Error ReturnsError() => Error.Ok;

    [Test]
    private static bool IsStatic() => true;

    [Test]
    private async Task<bool> ReturnsTaskOfBool()
    {
        await Task.Yield();
        return true;
    }

    [Test]
    private async Task<Error> ReturnsTaskOfError()
    {
        await Task.Yield();
        return Error.Ok;
    }

    // This works because it is not a test.
    private void NoTest() { }

    // These raise a GD0601 diagnostic error: another return type
    [Test]
    private void {|GD0601:ReturnsVoid|}() { }

    [Test]
    private async void {|GD0601:ReturnsAsyncVoid|}()
    {
        await Task.Yield();
    }

    [Test]
    private int {|GD0601:ReturnsInt|}() => 0;

    [Test]
    private bool? {|GD0601:ReturnsNullableBool|}() => true;

    [Test]
    private Task {|GD0601:ReturnsTask|}() => Task.CompletedTask;

    [Test]
    private Task<int> {|GD0601:ReturnsTaskOfInt|}() => Task.FromResult(0);

    [Test]
    private Task<Task<bool>> {|GD0601:ReturnsTaskOfTask|}() => Task.FromResult(Task.FromResult(true));

    [Test]
    private ValueTask<bool> {|GD0601:ReturnsValueTask|}() => new ValueTask<bool>(true);
}
