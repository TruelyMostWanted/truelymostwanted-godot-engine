using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.Text;
using Xunit;

namespace Godot.SourceGenerators.Tests;

public class TestMethodAnalyzerTests
{
    // A script has the name of its class, the test data has the number of the error in its name.
    private const string ScriptFile = "TestMethod.cs";

    private static string ReadSource(string source)
        => File.ReadAllText(Path.Combine(Constants.SourceFolderPath, source));

    private static async Task Verify(params (string File, string Code)[] sources)
    {
        var verifier = CSharpAnalyzerVerifier<TestMethodAnalyzer>.MakeVerifier(Array.Empty<string>());
        verifier.TestState.Sources.AddRange(sources.Select(source => (source.File, SourceText.From(source.Code))));
        await verifier.RunAsync();
    }

    [Fact]
    public async Task TestMethodReturnTypeTest()
    {
        await Verify((ScriptFile, ReadSource("TestMethod.GD0601.cs")));
    }

    [Fact]
    public async Task TestMethodMustNotHaveParametersTest()
    {
        await Verify((ScriptFile, ReadSource("TestMethod.GD0602.cs")));
    }

    [Fact]
    public async Task TestMethodMustBeInGodotScriptTest()
    {
        await Verify((ScriptFile, ReadSource("TestMethod.GD0603.cs")));
    }

    [Fact]
    public async Task TestMethodInClassWithoutPartialTest()
    {
        await Verify((ScriptFile, """
            using Godot;

            public class TestMethod : Node
            {
                [Test]
                private bool {|GD0603:NotPartial|}() => true;
            }
            """));
    }

    [Fact]
    public async Task TestMethodInSecondFileOfScriptTest()
    {
        await Verify(
            (ScriptFile, """
                using Godot;

                public partial class TestMethod : Node
                {
                }
                """),
            ("TestMethod.Second.cs", """
                using Godot;

                public partial class TestMethod
                {
                    [Test]
                    private bool InSecondFile() => true;
                }
                """));
    }

    [Fact]
    public async Task TestMethodWithSeveralErrorsTest()
    {
        await Verify((ScriptFile, """
            using Godot;

            public class NoScript
            {
                [Test]
                private int {|GD0601:{|GD0602:{|GD0603:Wrong|}|}|}(int value) => value;
            }
            """));
    }

    [Theory]
    [InlineData("GD0601", "A method with [Test] must return bool, Error, Task<bool> or Task<Error>.")]
    [InlineData("GD0602", "A method with [Test] cannot have parameters.")]
    [InlineData("GD0603", "[Test] works only in a Godot script class.")]
    public void TestMethodMessageTest(string id, string message)
    {
        var rule = new TestMethodAnalyzer().SupportedDiagnostics.Single(d => d.Id == id);

        Assert.Equal(message, rule.MessageFormat.ToString());
        Assert.Equal(DiagnosticSeverity.Error, rule.DefaultSeverity);
    }
}
