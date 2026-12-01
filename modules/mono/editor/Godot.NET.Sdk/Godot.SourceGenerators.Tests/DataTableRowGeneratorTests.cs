using System.Threading.Tasks;
using Xunit;

namespace Godot.SourceGenerators.Tests;

public class DataTableRowGeneratorTests
{
    [Fact]
    public async Task Item()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowItem.cs",
            "DataTableRowItem_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task NotPartial()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowNotPartial.GD0501.cs"
        );
    }
}
